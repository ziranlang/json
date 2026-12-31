#include "bytes.h"
#include "pointer.h"
#include "scan.h"
#include <zx.h>

static Value validate(Value context, Value args) {
  (void)context;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    zxv_throw(zx("JSON validation requires a string"));
  }
  text = zxv_to_string(text);
  ZxJsonDiagnostic result = zx_json_scan(text);
  return zx_props("ok", zx_bool(result.code == ZX_JSON_OK), "code",
                  zx_json_scan_code(result.code), "offset", result.offset);
}

static Value pointer_tokens(Value context, Value args) {
  (void)context;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    zxv_throw(zx("JSON Pointer requires a string"));
  }
  text = zxv_to_string(text);
  ZxJsonBytes input = zx_json_bytes(text);
  if (input.form == ZX_JSON_LOOSE) {
    zx_json_bytes_settle(&input, text);
  }
  Value tokens = zxv_array();
  size_t at = 0, start, size;
  int status;
  while ((status = zx_json_pointer_next(input.bytes, input.length, &at, &start,
                                        &size)) > 0) {
    zxv_append(tokens, zx_json_range_text(input.bytes + start, size));
  }
  free(input.bytes);
  return zx_props("ok", zx_bool(status == 0), "tokens",
                  status == 0 ? tokens : zxv_array());
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const pointerTokens: (text: string) => { ok: boolean; tokens: "
      "string[]; };\n"
      "export declare const validate: (text: string) => { ok: boolean; code: "
      "string; offset: number; };\n");
  zxv_export("pointerTokens", zxv_bind(pointer_tokens, zx_null()));
  zxv_export("validate", zxv_bind(validate, zx_null()));
}
