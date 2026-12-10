#include "zx/json.h"
#include "zx/heap.h"
#include "ziran_json.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static ZxValue is_object(ZxRuntime *r, ZxValue self, const ZxValue *args,
                         size_t count) {
  (void)r;
  (void)self;
  return zx_boolean(count && args[0].type == ZX_OBJECT);
}

static ZxValue copy(ZxRuntime *r, ZxValue source) {
  ZxValue keys = zx_object_keys(r, source);
  ZxValue result = zx_object(r, NULL, NULL, 0);
  for (size_t at = 0; at < keys.heap->length; at++) {
    ZxValue key = keys.heap->items[at];
    zx_set(r, result, key, zx_get(r, source, key));
  }
  return result;
}

static ZxValue copy_object(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  return copy(r, count ? args[0] : zx_void());
}

/* TS mergeObject preserves null as a value and copies only the branches that
 * exist in both inputs. The RFC merge patch starts a new branch as needed. */
static ZxValue merge(ZxRuntime *r, ZxValue source, ZxValue patch, int deleting,
                     unsigned depth) {
  if (deleting && patch.type != ZX_OBJECT) {
    return patch;
  }
  if (depth >= 512) {
    zx_error("call depth exceeds 512");
  }
  ZxValue changed = zx_object_keys(r, patch);
  ZxValue result = zx_object(r, NULL, NULL, 0);
  if (source.type == ZX_OBJECT || !deleting) {
    ZxValue existing = zx_object_keys(r, source);
    for (size_t at = 0; at < existing.heap->length; at++) {
      ZxValue key = existing.heap->items[at];
      if (!deleting || zx_get(r, patch, key).type != ZX_NULL) {
        zx_set(r, result, key, zx_get(r, source, key));
      }
    }
  }
  for (size_t at = 0; at < changed.heap->length; at++) {
    ZxValue key = changed.heap->items[at];
    ZxValue next = zx_get(r, patch, key);
    if (deleting && next.type == ZX_NULL) {
      continue;
    }
    ZxValue previous = source.type == ZX_OBJECT ? zx_get(r, source, key) : zx_void();
    if (deleting || (previous.type == ZX_OBJECT && next.type == ZX_OBJECT)) {
      next = merge(r, previous, next, deleting, depth + 1);
    }
    zx_set(r, result, key, next);
  }
  return result;
}

static ZxValue merge_object(ZxRuntime *r, ZxValue self, const ZxValue *args,
                            size_t count) {
  (void)self;
  if (count != 2) {
    zx_error("json.mergeObject requires two values");
  }
  return merge(r, args[0], args[1], 0, 0);
}

static ZxValue merge_patch(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  return merge(r, count ? args[0] : zx_void(), count >= 2 ? args[1] : zx_void(), 1, 0);
}

static int whitespace(uint16_t code) {
  return code == ' ' || code == '\n' || code == '\r' || code == '\t';
}

size_t zx_json_skip_space(const ZxHeap *text, size_t at) {
  while (at < text->length && whitespace(text->text[at])) {
    at++;
  }
  return at;
}

static size_t string_end(const ZxHeap *text, size_t at) {
  for (size_t i = at + 1; i < text->length; i++) {
    if (text->text[i] == '\\') {
      i++;
    } else if (text->text[i] == '"') {
      return i + 1;
    }
  }
  return text->length;
}

static size_t value_end(const ZxHeap *text, size_t at) {
  size_t depth = 0;
  for (size_t i = at; i < text->length; i++) {
    uint16_t code = text->text[i];
    if (code == '"') {
      i = string_end(text, i) - 1;
      if (!depth) {
        return i + 1;
      }
    } else if (code == '{' || code == '[') {
      depth++;
    } else if (code == '}' || code == ']') {
      if (!depth) {
        return i;
      }
      if (!--depth) {
        return i + 1;
      }
    } else if (!depth && (code == ',' || whitespace(code))) {
      return i;
    }
  }
  return text->length;
}

static uint16_t unit(const ZxHeap *text, size_t at) {
  return at < text->length ? text->text[at] : 0;
}

static int decimal(uint16_t code) {
  return code >= '0' && code <= '9';
}

static int hex(uint16_t code) {
  return decimal(code) || (code >= 'a' && code <= 'f') || (code >= 'A' && code <= 'F');
}

static int scan_string(const ZxHeap *text, size_t *at) {
  if (unit(text, *at) != '"') {
    return 0;
  }
  for (++*at; *at < text->length;) {
    uint16_t code = unit(text, (*at)++);
    if (code == '"') {
      return 1;
    }
    if (code < 32) {
      return 0;
    }
    if (code != '\\') {
      continue;
    }
    code = unit(text, *at);
    if (!code) {
      return 0;
    }
    (*at)++;
    if (code == 'u') {
      for (size_t i = 0; i < 4; i++) {
        if (!hex(unit(text, (*at)++))) {
          return 0;
        }
      }
    } else if (code > 127 || !strchr("\"\\/bfnrt", (int)code)) {
      return 0;
    }
  }
  return 0;
}

static int scan_digits(const ZxHeap *text, size_t *at) {
  size_t first = *at;
  while (decimal(unit(text, *at))) {
    (*at)++;
  }
  return *at != first;
}

static int scan_atom(const ZxHeap *text, size_t *at) {
  uint16_t code = unit(text, *at);
  if (code == '"') {
    return scan_string(text, at);
  }
  const char *literal = code == 't'   ? "true"
                        : code == 'f' ? "false"
                        : code == 'n' ? "null"
                                      : NULL;
  if (literal) {
    for (; *literal; literal++) {
      if (unit(text, (*at)++) != (unsigned char)*literal) {
        return 0;
      }
    }
    return 1;
  }
  if (code == '-') {
    (*at)++;
  }
  if (unit(text, *at) == '0') {
    (*at)++;
  } else if (!scan_digits(text, at)) {
    return 0;
  }
  if (unit(text, *at) == '.') {
    (*at)++;
    if (!scan_digits(text, at)) {
      return 0;
    }
  }
  code = unit(text, *at);
  if (code == 'e' || code == 'E') {
    code = unit(text, ++*at);
    if (code == '+' || code == '-') {
      (*at)++;
    }
    return scan_digits(text, at);
  }
  return 1;
}

static int scan_member_key(const ZxHeap *text, size_t *at) {
  *at = zx_json_skip_space(text, *at);
  if (!scan_string(text, at)) {
    return 0;
  }
  *at = zx_json_skip_space(text, *at);
  return unit(text, (*at)++) == ':';
}

/* Validate raw spans without allocating values or growing the Wasm call stack. */
int zx_json_span_end(const ZxHeap *text, size_t at, size_t *end, unsigned depth_limit,
                     int bounded_numbers) {
  uint16_t closing[513];
  size_t depth = 0;
  for (;;) {
    if (depth > depth_limit || depth == sizeof closing / sizeof *closing) {
      return 0;
    }
    at = zx_json_skip_space(text, at);
    uint16_t code = unit(text, at);
    if (code == '{' || code == '[') {
      uint16_t close = code == '{' ? '}' : ']';
      at = zx_json_skip_space(text, at + 1);
      if (unit(text, at) != close) {
        closing[depth++] = close;
        if (close == '}' && !scan_member_key(text, &at)) {
          return 0;
        }
        continue;
      }
      at++;
    } else {
      size_t start = at;
      if (!scan_atom(text, &at)) {
        return 0;
      }
      if (bounded_numbers && (code == '-' || decimal(code))) {
        double number;
        size_t number_end;
        if (!zx_json_number_at(text, start, &number, &number_end) || number_end != at) {
          return 0;
        }
      }
    }
    while (depth) {
      at = zx_json_skip_space(text, at);
      uint16_t close = closing[depth - 1];
      code = unit(text, at++);
      if (code == close) {
        depth--;
        continue;
      }
      if (code != ',' || (close == '}' && !scan_member_key(text, &at))) {
        return 0;
      }
      break;
    }
    if (!depth) {
      *end = at;
      return 1;
    }
  }
}

static int valid_object(const ZxHeap *text, size_t at) {
  size_t end;
  return zx_json_span_end(text, at, &end, 512, 0) &&
         zx_json_skip_space(text, end) == text->length;
}

int zx_json_number_at(const ZxHeap *text, size_t at, double *value, size_t *end) {
  int negative = unit(text, at) == '-';
  at += negative;
  double number = 0;
  if (unit(text, at) == '0') {
    at++;
    if (decimal(unit(text, at))) {
      return 0;
    }
  } else {
    if (unit(text, at) < '1' || unit(text, at) > '9') {
      return 0;
    }
    while (decimal(unit(text, at))) {
      number = number * 10 + (unit(text, at++) - '0');
    }
  }
  if (unit(text, at) == '.') {
    at++;
    if (!decimal(unit(text, at))) {
      return 0;
    }
    double scale = .1;
    while (decimal(unit(text, at))) {
      number += (unit(text, at++) - '0') * scale;
      scale *= .1;
    }
  }
  if (unit(text, at) == 'e' || unit(text, at) == 'E') {
    at++;
    int divide = unit(text, at) == '-';
    if (divide || unit(text, at) == '+') {
      at++;
    }
    if (!decimal(unit(text, at))) {
      return 0;
    }
    unsigned exponent = 0;
    while (decimal(unit(text, at))) {
      if (exponent > 30) {
        return 0;
      }
      exponent = exponent * 10 + (unit(text, at++) - '0');
      if (exponent > 308) {
        return 0;
      }
    }
    while (exponent--) {
      number = divide ? number / 10 : number * 10;
    }
  }
  if (!isfinite(number)) {
    return 0;
  }
  *value = negative ? -number : number;
  *end = at;
  return 1;
}

size_t zx_json_field_at(const ZxHeap *text, size_t at, const char *name) {
  at = zx_json_skip_space(text, at);
  if (unit(text, at) != '{') {
    return SIZE_MAX;
  }
  at = zx_json_skip_space(text, at + 1);
  while (at < text->length && unit(text, at) != '}') {
    size_t key = at + 1, after = at;
    if (!scan_string(text, &after)) {
      return SIZE_MAX;
    }
    size_t length = after - key - 1;
    int matches = strlen(name) == length;
    for (size_t i = 0; matches && i < length; i++) {
      matches = text->text[key + i] == (unsigned char)name[i];
    }
    at = zx_json_skip_space(text, after);
    if (unit(text, at) != ':') {
      return SIZE_MAX;
    }
    at = zx_json_skip_space(text, at + 1);
    if (matches) {
      return at;
    }
    if (!zx_json_span_end(text, at, &after, 512, 0)) {
      return SIZE_MAX;
    }
    at = zx_json_skip_space(text, after);
    if (unit(text, at) != ',') {
      return SIZE_MAX;
    }
    at = zx_json_skip_space(text, at + 1);
  }
  return SIZE_MAX;
}

int zx_json_array_count(const ZxHeap *text, size_t at) {
  at = zx_json_skip_space(text, at);
  if (unit(text, at) != '[') {
    return -1;
  }
  at = zx_json_skip_space(text, at + 1);
  if (unit(text, at) == ']') {
    return 0;
  }
  int count = 0;
  for (;;) {
    size_t end;
    if (count == INT_MAX || !zx_json_span_end(text, at, &end, 512, 0)) {
      return -1;
    }
    count++;
    at = zx_json_skip_space(text, end);
    if (unit(text, at) == ']') {
      return count;
    }
    if (unit(text, at) != ',') {
      return -1;
    }
    at = zx_json_skip_space(text, at + 1);
  }
}

size_t zx_json_element_at(const ZxHeap *text, size_t at, size_t index) {
  at = zx_json_skip_space(text, at);
  if (unit(text, at) != '[') {
    return SIZE_MAX;
  }
  at = zx_json_skip_space(text, at + 1);
  while (at < text->length && unit(text, at) != ']') {
    if (!index--) {
      return at;
    }
    size_t end;
    if (!zx_json_span_end(text, at, &end, 512, 0)) {
      return SIZE_MAX;
    }
    at = zx_json_skip_space(text, end);
    if (unit(text, at) != ',') {
      return SIZE_MAX;
    }
    at = zx_json_skip_space(text, at + 1);
  }
  return SIZE_MAX;
}

static ZxValue decoded_string(ZxRuntime *r, const uint16_t *text, size_t length) {
  ZxValue result = zx_json_parse(r, zx_string(r, text, length), 1);
  return zx_get(r, result, zx_utf8(r, "value"));
}

int zx_json_string_bytes(ZxRuntime *r, const ZxHeap *text, size_t at,
                         unsigned char *out, size_t capacity, size_t *length) {
  if (!capacity || at >= text->length || unit(text, at++) != '"') {
    return 0;
  }
  size_t used = 0;
  while (at < text->length) {
    uint16_t code = unit(text, at++);
    if (code == '"') {
      out[used] = 0;
      *length = used;
      return 1;
    }
    if (code < 32) {
      return 0;
    }
    if (code != '\\') {
      if (code > 255 || used + 1 >= capacity) {
        return 0;
      }
      out[used++] = (unsigned char)code;
      continue;
    }
    size_t start = at - 1, size = unit(text, at) == 'u' ? 6 : 2;
    if (size > text->length - start) {
      return 0;
    }
    /* Let the core decoder combine surrogate pairs and reject bad escapes. */
    if (size == 6 && text->length - start >= 12 && unit(text, start + 6) == '\\' &&
        unit(text, start + 7) == 'u') {
      uint16_t high_text[8] = {'"'}, low_text[8] = {'"'};
      memcpy(high_text + 1, text->text + start, 6 * sizeof(uint16_t));
      memcpy(low_text + 1, text->text + start + 6, 6 * sizeof(uint16_t));
      high_text[7] = low_text[7] = '"';
      ZxValue high = decoded_string(r, high_text, 8);
      ZxValue low = decoded_string(r, low_text, 8);
      if (high.type == ZX_STRING && low.type == ZX_STRING && high.heap->length == 1 &&
          low.heap->length == 1 && high.heap->text[0] >= 0xd800 &&
          high.heap->text[0] <= 0xdbff && low.heap->text[0] >= 0xdc00 &&
          low.heap->text[0] <= 0xdfff) {
        size = 12;
      }
    }
    uint16_t quoted[14] = {'"'};
    memcpy(quoted + 1, text->text + start, size * sizeof(uint16_t));
    quoted[size + 1] = '"';
    ZxValue decoded = decoded_string(r, quoted, size + 2);
    if (decoded.type != ZX_STRING) {
      return 0;
    }
    char bytes[12];
    size_t byte_count = zx_encode_utf8(decoded.heap, bytes);
    if (byte_count >= capacity - used) {
      return 0;
    }
    memcpy(out + used, bytes, byte_count);
    used += byte_count;
    at = start + size;
  }
  return 0;
}

static ZxValue object_members(ZxRuntime *r, ZxValue self, const ZxValue *args,
                              size_t count) {
  (void)self;
  if (!count || args[0].type != ZX_STRING) {
    zx_error("JSON parsing requires a string");
  }
  const ZxHeap *text = args[0].heap;
  size_t at = zx_json_skip_space(text, 0);
  if (at == text->length || text->text[at] != '{') {
    return zx_void();
  }
  if (!valid_object(text, at)) {
    return zx_void();
  }
  /* Parse the raw member spans after validating the whole object. */
  ZxValue keys[] = {zx_utf8(r, "name"), zx_utf8(r, "text")};
  ZxValue members = zx_array(r, NULL, 0);
  at = zx_json_skip_space(text, at + 1);
  while (text->text[at] != '}') {
    size_t key_end = string_end(text, at);
    size_t start = zx_json_skip_space(text, zx_json_skip_space(text, key_end) + 1);
    size_t end = value_end(text, start);
    ZxValue name = zx_json_parse(r, zx_string(r, text->text + at, key_end - at), 0);
    ZxValue values[] = {name, zx_string(r, text->text + start, end - start)};
    zx_set(r, members, zx_number((double)members.heap->length),
           zx_object(r, keys, values, 2));
    at = zx_json_skip_space(text, end);
    if (text->text[at] == ',') {
      at = zx_json_skip_space(text, at + 1);
    }
  }
  return members;
}

static ZxValue member_text(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  if (count != 2 || args[0].type != ZX_ARRAY || args[1].type != ZX_STRING) {
    zx_error("json.memberText requires a member array and a string");
  }
  const ZxHeap *members = args[0].heap, *wanted = args[1].heap;
  ZxValue name_key = zx_utf8(r, "name"), text_key = zx_utf8(r, "text");
  for (size_t at = 0; at < members->length; at++) {
    ZxValue member = members->items[at];
    ZxValue name = zx_get(r, member, name_key);
    if (name.type == ZX_STRING && name.heap->length == wanted->length &&
        !memcmp(name.heap->text, wanted->text, wanted->length * sizeof(uint16_t))) {
      return zx_get(r, member, text_key);
    }
  }
  return zx_void();
}

void zx_json_register(ZxRuntime *r, void *host) {
  (void)host;
  zx_register_native(r, "json.isObject", is_object);
  zx_register_native(r, "json.copyObject", copy_object);
  zx_register_native(r, "json.mergeObject", merge_object);
  zx_register_native(r, "json.mergePatch", merge_patch);
  zx_register_native(r, "json.objectMembers", object_members);
  zx_register_native(r, "json.memberText", member_text);
}
