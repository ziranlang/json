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

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const validate: (text: string) => { ok: boolean; code: "
      "string; offset: number; };\n");
  zxv_export("validate", zxv_bind(validate, zx_null()));
}
