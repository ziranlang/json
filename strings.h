#ifndef ZIRAN_JSON_STRINGS_H
#define ZIRAN_JSON_STRINGS_H

#include "../text/rope.h"
#include <ziran_value.h>
#include <stdint.h>

/* Decimal spelling of a nonnegative integral sequence offset. This formats
 * an index supplied by the reader, without a dynamic value conversion. */
static zx_value zx_json_index(double index) {
  uint64_t value = (uint64_t)index;
  char digits[20];
  unsigned at = sizeof digits;
  do {
    digits[--at] = (char)('0' + value % 10);
    value /= 10;
  } while (value);
  return zxv_string_from_utf8(digits + at, sizeof digits - at);
}

static zx_value zx_json_span(zx_value text, double start, double end) {
  ZxRope rope;
  zx_rope_init(&rope);
  for (double at = start; at < end; at++) {
    zx_rope_append(&rope, zxv_char((unsigned int)zxv_char_code(text, at)));
  }
  return zx_rope_build(&rope);
}

static unsigned zx_json_hex_value(unsigned code) {
  return code <= '9' ? code - '0' : code >= 'a' ? code - 'a' + 10 : code - 'A' + 10;
}

/* The caller validates this quoted span first. Escapes retain UTF-16 units,
 * including paired and lone surrogates, without a UTF-8 round trip. */
static zx_value zx_json_decode_string(zx_value text, double start, double end) {
  ZxRope out;
  zx_rope_init(&out);
  for (double at = start + 1; at < end - 1; at++) {
    unsigned code = (unsigned)zxv_char_code(text, at);
    if (code == '\\') {
      code = (unsigned)zxv_char_code(text, ++at);
      if (code == 'u') {
        unsigned unit = 0;
        for (int j = 0; j < 4; j++) {
          unit = unit * 16 + zx_json_hex_value((unsigned)zxv_char_code(text, ++at));
        }
        code = unit;
      } else if (code == 'b') {
        code = 8;
      } else if (code == 'f') {
        code = 12;
      } else if (code == 'n') {
        code = 10;
      } else if (code == 'r') {
        code = 13;
      } else if (code == 't') {
        code = 9;
      }
    }
    zx_rope_append(&out, zxv_char(code));
  }
  return zx_rope_build(&out);
}

#endif
