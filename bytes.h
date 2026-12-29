#ifndef ZIRAN_JSON_BYTES_H
#define ZIRAN_JSON_BYTES_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ziran_value.h>
#include "../text/encoding.h"

/* JSON text in linear memory. One operation per character is far too slow for
 * a document, so the text crosses once and the grammar then reads plain bytes.
 * The encoding is UTF-8; a lone surrogate, which has no UTF-8 form, keeps the
 * three bytes its number would take, so no unit of the text is lost. */
typedef struct {
  unsigned char *bytes; /* ends with a zero byte */
  size_t length;
  int form;
} ZxJsonBytes;

/* What is known of the bytes: a lone surrogate may still have been replaced by
 * U+FFFD; they are the text; they hold encoded surrogates; or a reader met what
 * may be such a replacement and wants the bytes settled. */
enum { ZX_JSON_LOOSE, ZX_JSON_EXACT, ZX_JSON_UNITS, ZX_JSON_DOUBTED };

static void *zx_json_memory(void *old, size_t size) {
  void *memory = realloc(old, size ? size : 1);
  if (!memory) {
    zxv_throw(zxv_error(zxv_string("out of memory")));
  }
  return memory;
}

/* The first byte from AT that is a control, a quote, a backslash or not ASCII, or
 * END. It looks at four bytes at once, and at the end back into bytes before AT
 * rather than one by one; marks on those are dropped. A borrow can mark the byte
 * after a marked one wrongly, so the caller still tests what it gets. */
static inline size_t zx_json_run(const unsigned char *bytes, size_t at, size_t end) {
  while (at < end) {
    size_t from = at;
    if (at + 4 > end) {
      if (end < 4) {
        unsigned c = bytes[at];
        if (c < 32 || c > 126 || c == '"' || c == '\\') {
          return at;
        }
        at++;
        continue;
      }
      from = end - 4;
    }
    uint32_t four = *(const uint32_t *)(bytes + from);
    uint32_t marks =
        (four | (four - 0x20202020u) | ((four ^ 0x22222222u) - 0x01010101u) |
         ((four ^ 0x5c5c5c5cu) - 0x01010101u)) &
        0x80808080u;
    marks = marks >> (at - from) * 8;
    if (marks) {
      return at + (marks & 0x80 ? 0 : marks & 0x8000 ? 1 : marks & 0x800000 ? 2 : 3);
    }
    at = from + 4;
  }
  return at;
}

/* In a UTF-8 string the only special bytes are ASCII. A pair maps to
 * zero, or to the one-based position of its first special byte. */
static unsigned char zx_json_stops[65536];

static void zx_json_init_stops(void) {
  unsigned char row[256];
  memset(row, 0, sizeof row);
  memset(row, 1, 32);
  row['"'] = row['\\'] = 1;
  for (unsigned i = 0; i < 256; i++) {
    unsigned char *to = zx_json_stops + i * 256;
    if (row[i]) {
      memset(to, 2, 256);
      memset(to, 1, 32);
      to['"'] = to['\\'] = 1;
    } else {
      memcpy(to, row, 256);
    }
  }
}

static size_t zx_json_text_run(const unsigned char *bytes, size_t at, size_t end) {
  size_t start = at;
  const unsigned char *stops = zx_json_stops;
  if (!stops[0]) {
    zx_json_init_stops();
  }
  while (at + 8 <= end) {
    const uint16_t *p = (const uint16_t *)(bytes + at);
    unsigned a = stops[p[0]], b = stops[p[1]], c = stops[p[2]], d = stops[p[3]];
    if (a | b | c | d) {
      return at + (a ? a - 1 : b ? b + 1 : c ? c + 3 : d + 5);
    }
    at += 8;
    /* Most short strings end in the first two groups. Only run the wide
     * loop after those groups, avoiding a second scan of small values. */
    if (at - start >= 16) {
      while (at + 16 <= end) {
        const uint16_t *q = (const uint16_t *)(bytes + at);
        if (stops[q[0]] | stops[q[1]] | stops[q[2]] | stops[q[3]] | stops[q[4]] |
            stops[q[5]] | stops[q[6]] | stops[q[7]]) {
          break;
        }
        at += 16;
      }
    }
  }
  while (at < end) {
    unsigned c = bytes[at];
    if (c < 32 || c == '"' || c == '\\') {
      break;
    }
    at++;
  }
  return at;
}

/* Settle LOOSE bytes of TEXT. */
static void zx_json_bytes_settle(ZxJsonBytes *source, zx_value text) {
  size_t count = (size_t)zxv_length(text), used = 0;
  double at = 0;
  if (!zxv_is_bytes(text)) {
    zx_value decoded = zxv_string_from_utf8(source->bytes, (unsigned)source->length);
    if (zxv_same(decoded, text)) {
      source->form = ZX_JSON_EXACT;
      return;
    }
    /* The C view stopped at a zero or replaced a lone surrogate. Everything
     * before the first possible replacement is still usable. Keep byte and
     * UTF-16 positions separate when that prefix contains non-ASCII text. */
    double replacement = zxv_find(decoded, zxv_char(0xfffd), 0);
    if (replacement < 0) {
      at = zxv_length(decoded);
      used = source->length;
    } else if (replacement > 0) {
      at = replacement;
      /* A single replacement accounts for two extra UTF-8 bytes. */
      if (source->length == zxv_length(decoded) + 2) {
        used = (size_t)at;
      } else {
        char *prefix = zxv_utf8(zxv_units(decoded, 0, at));
        if (!prefix) {
          zxv_throw(zxv_error(zxv_string("out of memory")));
        }
        used = strlen(prefix);
        free(prefix);
      }
    }
  }
  unsigned char *out = zx_json_memory(source->bytes, count * 3 + 1);
  while (at < count) {
    used += zx_text_utf8_sequence(zx_text_scalar(text, &at, (double)count), out + used);
  }
  out[used] = 0;
  source->bytes = out;
  source->length = used;
  source->form = ZX_JSON_UNITS;
}

/* The text as the runtime encodes it, LOOSE unless it is all ASCII. A zero
 * character would cut it short, and a byte string is no text: both are settled. */
static ZxJsonBytes zx_json_bytes(zx_value text) {
  ZxJsonBytes result;
  result.bytes = (unsigned char *)zxv_utf8(text);
  result.length = strlen((const char *)result.bytes);
  result.form = result.length == zxv_length(text) ? ZX_JSON_EXACT : ZX_JSON_LOOSE;
  if (zxv_find(text, zxv_char(0), 0) >= 0 ||
      (result.form == ZX_JSON_LOOSE && zxv_is_bytes(text))) {
    zx_json_bytes_settle(&result, text);
  }
  return result;
}

/* UTF-16 units before the byte offset AT. */
static double zx_json_units_before(const unsigned char *bytes, size_t at) {
  double units = 0;
  for (size_t i = 0; i < at; i++) {
    units += ((bytes[i] & 0xc0) != 0x80) + (bytes[i] >= 0xf0);
  }
  return units;
}

/* The text of a range that may hold encoded surrogates. */
static zx_value zx_json_units_text(const unsigned char *bytes, size_t length) {
  uint16_t *units = zx_json_memory(NULL, length * 2 + 2);
  unsigned used = 0;
  for (size_t i = 0; i < length;) {
    unsigned c = bytes[i];
    if (c < 0x80) {
      units[used++] = (uint16_t)c;
      i++;
    } else if (c < 0xe0) {
      units[used++] = (uint16_t)((c & 31) << 6 | (bytes[i + 1] & 63));
      i += 2;
    } else if (c < 0xf0) {
      units[used++] =
          (uint16_t)((c & 15) << 12 | (bytes[i + 1] & 63) << 6 | (bytes[i + 2] & 63));
      i += 3;
    } else {
      unsigned code = (c & 7) << 18 | (bytes[i + 1] & 63) << 12 |
                      (bytes[i + 2] & 63) << 6 | (bytes[i + 3] & 63);
      units[used++] = (uint16_t)(0xd7c0 + (code >> 10));
      units[used++] = (uint16_t)(0xdc00 | (code & 0x3ff));
      i += 4;
    }
  }
  zx_value text = zxv_units_from(units, used);
  free(units);
  return text;
}

static zx_value zx_json_range_text(const unsigned char *bytes, size_t length) {
  for (size_t i = 0; i + 1 < length; i++) {
    if (bytes[i] == 0xed && bytes[i + 1] >= 0xa0) {
      return zx_json_units_text(bytes, length);
    }
  }
  return zxv_string_from_utf8(bytes, (unsigned)length);
}

#endif
