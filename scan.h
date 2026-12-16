#ifndef ZIRAN_JSON_SCAN_H
#define ZIRAN_JSON_SCAN_H

#include <ziran_value.h>

/* Portable grammar diagnostics. Offsets count UTF-16 units in the original
 * string. No values are allocated and nesting uses a bounded explicit stack.
 * Language-specific messages and character-index conversions belong to callers. */
typedef enum {
  ZX_JSON_OK,
  ZX_JSON_VALUE,
  ZX_JSON_KEY,
  ZX_JSON_COLON,
  ZX_JSON_COMMA,
  ZX_JSON_TRAILING_OBJECT_COMMA,
  ZX_JSON_TRAILING_ARRAY_COMMA,
  ZX_JSON_EXTRA,
  ZX_JSON_STRING_END,
  ZX_JSON_CONTROL,
  ZX_JSON_ESCAPE,
  ZX_JSON_UNICODE_ESCAPE,
  ZX_JSON_DEPTH
} ZxJsonCode;

typedef struct {
  ZxJsonCode code;
  double offset;
} ZxJsonDiagnostic;

static double zx_json_scan_unit(zx_value text, double at, double length) {
  return at < length ? zxv_char_code(text, at) : 0;
}

static int zx_json_scan_space(double code) {
  return code == 32 || code == 10 || code == 13 || code == 9;
}

static double zx_json_scan_skip(zx_value text, double at, double length) {
  while (at < length && zx_json_scan_space(zx_json_scan_unit(text, at, length))) {
    at++;
  }
  return at;
}

static int zx_json_scan_digit(double code) {
  return code >= 48 && code <= 57;
}

static int zx_json_scan_hex(double code) {
  return zx_json_scan_digit(code) || (code >= 65 && code <= 70) ||
         (code >= 97 && code <= 102);
}

static ZxJsonDiagnostic zx_json_scan_error(ZxJsonCode code, double offset) {
  ZxJsonDiagnostic result;
  result.code = code;
  result.offset = offset;
  return result;
}

static ZxJsonDiagnostic zx_json_scan_string_options(zx_value text, double length,
                                                    double *at, int allow_controls) {
  double start = (*at)++;
  while (*at < length) {
    double code = zx_json_scan_unit(text, (*at)++, length);
    if (code == 34) {
      return zx_json_scan_error(ZX_JSON_OK, *at);
    }
    if (code < 32 && !allow_controls) {
      return zx_json_scan_error(ZX_JSON_CONTROL, *at - 1);
    }
    if (code != 92) {
      continue;
    }
    if (*at == length) {
      break;
    }
    double escape = *at;
    code = zx_json_scan_unit(text, (*at)++, length);
    if (code == 117) {
      for (int i = 0; i < 4; i++) {
        if (*at >= length || !zx_json_scan_hex(zx_json_scan_unit(text, *at, length))) {
          return zx_json_scan_error(ZX_JSON_UNICODE_ESCAPE, escape);
        }
        ++*at;
      }
    } else if (code != 34 && code != 92 && code != 47 && code != 98 && code != 102 &&
               code != 110 && code != 114 && code != 116) {
      return zx_json_scan_error(ZX_JSON_ESCAPE, escape - 1);
    }
  }
  return zx_json_scan_error(ZX_JSON_STRING_END, start);
}

static ZxJsonDiagnostic zx_json_scan_string(zx_value text, double length, double *at) {
  return zx_json_scan_string_options(text, length, at, 0);
}

static int zx_json_scan_literal(zx_value text, double length, double *at,
                                const char *literal) {
  double cursor = *at;
  for (int i = 0; literal[i]; i++, cursor++) {
    if (cursor == length || zx_json_scan_unit(text, cursor, length) != literal[i]) {
      return 0;
    }
  }
  *at = cursor;
  return 1;
}

static int zx_json_scan_number(zx_value text, double length, double *at) {
  double cursor = *at;
  if (zx_json_scan_unit(text, cursor, length) == 45) {
    cursor++;
  }
  double code = zx_json_scan_unit(text, cursor, length);
  if (code == 48) {
    cursor++;
  } else if (code >= 49 && code <= 57) {
    do {
      cursor++;
    } while (zx_json_scan_digit(zx_json_scan_unit(text, cursor, length)));
  } else {
    return 0;
  }
  if (zx_json_scan_unit(text, cursor, length) == 46 &&
      zx_json_scan_digit(zx_json_scan_unit(text, cursor + 1, length))) {
    cursor += 2;
    while (zx_json_scan_digit(zx_json_scan_unit(text, cursor, length))) {
      cursor++;
    }
  }
  code = zx_json_scan_unit(text, cursor, length);
  if (code == 101 || code == 69) {
    double exponent = cursor + 1;
    code = zx_json_scan_unit(text, exponent, length);
    if (code == 43 || code == 45) {
      exponent++;
    }
    if (zx_json_scan_digit(zx_json_scan_unit(text, exponent, length))) {
      do {
        exponent++;
      } while (zx_json_scan_digit(zx_json_scan_unit(text, exponent, length)));
      cursor = exponent;
    }
  }
  *at = cursor;
  return 1;
}

/* Validate one complete RFC 8259 document. The existing raw-member contract
 * permits 512 pending nonempty containers; an innermost empty one adds no frame.
 * The original UTF-16 spelling (including lone surrogates) stays untouched. */
static ZxJsonDiagnostic zx_json_scan(zx_value text) {
  double length = zxv_length(text), at = zx_json_scan_skip(text, 0, length);
  double closing[512];
  int depth = 0;
  for (;;) {
    double code = zx_json_scan_unit(text, at, length);
    if (code == 123 || code == 91) {
      double close = code == 123 ? 125 : 93;
      at = zx_json_scan_skip(text, at + 1, length);
      if (zx_json_scan_unit(text, at, length) == close) {
        at++;
      } else {
        if (depth == 512) {
          return zx_json_scan_error(ZX_JSON_DEPTH, at);
        }
        closing[depth++] = close;
        if (close == 125) {
          goto member_key;
        }
        continue;
      }
    } else if (code == 34) {
      ZxJsonDiagnostic string = zx_json_scan_string(text, length, &at);
      if (string.code != ZX_JSON_OK) {
        return string;
      }
    } else if (!zx_json_scan_literal(text, length, &at, "true") &&
               !zx_json_scan_literal(text, length, &at, "false") &&
               !zx_json_scan_literal(text, length, &at, "null") &&
               !zx_json_scan_number(text, length, &at)) {
      return zx_json_scan_error(ZX_JSON_VALUE, at);
    }
    while (depth) {
      at = zx_json_scan_skip(text, at, length);
      double close = closing[depth - 1];
      code = zx_json_scan_unit(text, at, length);
      if (code == close) {
        at++;
        depth--;
        continue;
      }
      if (code != 44) {
        return zx_json_scan_error(ZX_JSON_COMMA, at);
      }
      double comma = at;
      at = zx_json_scan_skip(text, at + 1, length);
      if (zx_json_scan_unit(text, at, length) == close) {
        return zx_json_scan_error(close == 125 ? ZX_JSON_TRAILING_OBJECT_COMMA
                                               : ZX_JSON_TRAILING_ARRAY_COMMA,
                                  comma);
      }
      if (close == 125) {
        goto member_key;
      }
      break;
    }
    if (!depth) {
      at = zx_json_scan_skip(text, at, length);
      return zx_json_scan_error(at == length ? ZX_JSON_OK : ZX_JSON_EXTRA, at);
    }
    continue;

  member_key:
    if (zx_json_scan_unit(text, at, length) != 34) {
      return zx_json_scan_error(ZX_JSON_KEY, at);
    }
    ZxJsonDiagnostic key = zx_json_scan_string(text, length, &at);
    if (key.code != ZX_JSON_OK) {
      return key;
    }
    at = zx_json_scan_skip(text, at, length);
    if (zx_json_scan_unit(text, at, length) != 58) {
      return zx_json_scan_error(ZX_JSON_COLON, at);
    }
    at = zx_json_scan_skip(text, at + 1, length);
  }
}

static const char *zx_json_scan_code(ZxJsonCode code) {
  switch (code) {
  case ZX_JSON_OK:
    return "ok";
  case ZX_JSON_VALUE:
    return "value";
  case ZX_JSON_KEY:
    return "key";
  case ZX_JSON_COLON:
    return "colon";
  case ZX_JSON_COMMA:
    return "comma";
  case ZX_JSON_TRAILING_OBJECT_COMMA:
    return "trailing-object-comma";
  case ZX_JSON_TRAILING_ARRAY_COMMA:
    return "trailing-array-comma";
  case ZX_JSON_EXTRA:
    return "extra";
  case ZX_JSON_STRING_END:
    return "string-end";
  case ZX_JSON_CONTROL:
    return "control";
  case ZX_JSON_ESCAPE:
    return "escape";
  case ZX_JSON_UNICODE_ESCAPE:
    return "unicode-escape";
  case ZX_JSON_DEPTH:
    return "depth";
  }
  return "unknown";
}

#endif
