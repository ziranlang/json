#include "reader.h"
#include "tree.h"
#include <zx.h>

static Value read(Value context, Value args) {
  (void)context;
  Value text = zx_get(args, 0), supplied = zx_get(args, 1);
  if (!zxv_is_string(text)) {
    zxv_throw(zx("JSON reading requires a string"));
  }
  text = zxv_to_string(text);
  int defaults = zx_equal(supplied, zx_undefined()) || zx_equal(supplied, zx_null());
  /* Share the plain-tree decoder with the JS adapter. Only a complete
   * document can commit here. The reader owns diagnostics and extensions. */
  Value plain;
  /* A larger input would require a second encoding pass and a separate
   * allocation just to supply the tree scanner. Stream those directly. */
  if (defaults && zxv_length(text) <= ZX_TREE_BLOCK - 12 &&
      zx_json_tree_read(text, &plain)) {
    return zx_props("ok", zx_bool(1), "code", zx_json_scan_code(ZX_JSON_OK), "offset",
                    zxv_length(text), "value", plain);
  }
  ZxJsonReadOptions options = zx_json_read_defaults();
  if (!defaults) {
    options.allow_controls = zx_truth(zx_get(supplied, "allowControls"));
    options.on_number = zx_get(supplied, "onNumber");
    options.on_object = zx_get(supplied, "onObject");
    Value names = zx_get(supplied, "literals");
    if (zxv_is_array(names)) {
      options.literal_names = names;
    }
    options.on_literal = zx_get(supplied, "onLiteral");
  }
  ZxJsonRead result = zx_json_read(text, &options);
  return zx_props("ok", zx_bool(result.diagnostic.code == ZX_JSON_OK), "code",
                  zx_json_scan_code(result.diagnostic.code), "offset",
                  result.diagnostic.offset, "value", result.value);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export interface ReadOptions { allowControls?: boolean; onNumber?: "
      "(text: string, integer: boolean) => any; onObject?: (pairs: [ string, "
      "any ][]) => any; literals?: string[]; onLiteral?: (text: string) => any; "
      "}\n"
      "export declare const read: (text: string, options?: ReadOptions) => { "
      "ok: boolean; code: string; offset: number; value: any; };\n");
  zxv_export("read", zxv_bind(read, zx_null()));
}
