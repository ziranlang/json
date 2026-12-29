#include "../reader.h"
#include <zx.h>

/* Exercise the language-adapter interface without exposing it on read(). */
static Value retained(Value context, Value args) {
  (void)context;
  ZxJsonReadOptions options = zx_json_read_defaults();
  options.retain_source = 1;
  options.on_number = zx_get(args, 1);
  ZxJsonRead result = zx_json_read(zx_get(args, 0), &options);
  return zx_props("code", zx_json_scan_code(result.diagnostic.code), "offset",
                  result.diagnostic.offset, "record", result.record);
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const retained: (text: string, callback?: (s: string, integer: "
      "boolean) => any) => { code: string; offset: number; record: any; };\n");
  zxv_export("retained", zxv_bind(retained, zx_null()));
}
