#ifndef ZIRAN_JSON_READER_H
#define ZIRAN_JSON_READER_H

#include "bytes.h"
#include "scan.h"
#include "strings.h"

/* Neutral extension points. Defaults accept RFC 8259 only. Object callbacks
 * receive ordered [name, value] pairs, including duplicates. Number callbacks
 * receive the original spelling and whether it uses integer grammar. Callbacks
 * execute while reading, so a later syntax error does not erase their effects.
 * A callback's thrown value propagates unchanged. */
typedef struct {
  int allow_controls;
  int retain_source; /* Optional [value, source-or-child-records] tree. */
  zx_value on_number;
  zx_value on_object;
  zx_value literal_names;
  zx_value on_literal;
} ZxJsonReadOptions;

typedef struct {
  ZxJsonDiagnostic diagnostic;
  zx_value value;
  zx_value record;
} ZxJsonRead;

typedef struct {
  int object;
  int inherited;
  zx_value value;
  zx_value pairs;
  zx_value key;
  zx_value records;
} ZxJsonReadFrame;

static ZxJsonReadOptions zx_json_read_defaults(void) {
  ZxJsonReadOptions options;
  options.allow_controls = 0;
  options.retain_source = 0;
  options.on_number = zxv_undefined();
  options.on_object = zxv_undefined();
  options.literal_names = zxv_array();
  options.on_literal = zxv_undefined();
  return options;
}

static int zx_json_read_callback(zx_value value) {
  int type = zxv_value_type(value);
  return type != ZXV_UNDEFINED && type != ZXV_NULL;
}

static ZxJsonRead zx_json_read_result(ZxJsonDiagnostic diagnostic, zx_value value) {
  ZxJsonRead result;
  result.diagnostic = diagnostic;
  result.value = value;
  result.record = zxv_undefined();
  return result;
}

static zx_value zx_json_read_object(ZxJsonReadOptions *options, zx_value pairs,
                                    zx_value value) {
  return zx_json_read_callback(options->on_object)
             ? zxv_call1(options->on_object, pairs)
             : value;
}

static int zx_json_byte_digit(unsigned code) {
  return code >= '0' && code <= '9';
}

static size_t zx_json_byte_skip(const unsigned char *bytes, size_t at) {
  for (;; at++) {
    unsigned c = bytes[at];
    if (c > ' ' || (c != ' ' && c != '\n' && c != '\r' && c != '\t')) {
      return at;
    }
  }
}

/* The integer part has already been consumed. Keep the longest valid
 * prefix so hooks still see 1 before the error in 1. or 1e+. */
static size_t zx_json_number_tail(const unsigned char *bytes, size_t at) {
  if (bytes[at] == '.' && zx_json_byte_digit(bytes[at + 1])) {
    at += 2;
    while (zx_json_byte_digit(bytes[at])) {
      at++;
    }
  }
  if ((bytes[at] | 32) == 'e') {
    size_t exponent = at + 1;
    if (bytes[exponent] == '+' || bytes[exponent] == '-') {
      exponent++;
    }
    if (zx_json_byte_digit(bytes[exponent])) {
      do {
        exponent++;
      } while (zx_json_byte_digit(bytes[exponent]));
      at = exponent;
    }
  }
  return at;
}

/* Consume consecutive integer array elements up to the first item needing
 * the general reader. Return either the closing bracket or the start of
 * the next uncommitted item, leaving all diagnostics to the main loop. */
static size_t zx_json_integer_run(const unsigned char *bytes, size_t start,
                                  zx_value holder) {
  for (;;) {
    size_t at = start + (bytes[start] == '-');
    unsigned c = bytes[at];
    if (c - '0' >= 10u) {
      return start;
    }
    double value = c - '0';
    size_t first = at;
    if (c == '0') {
      c = bytes[++at];
    } else {
      while ((c = bytes[++at]) - '0' < 10u) {
        if (at - first == 15) {
          return start;
        }
        value = value * 10 + (c - '0');
      }
    }
    if (c == ']') {
      zxv_append(holder, zxv_number(start == first ? value : -value));
      return at;
    }
    if (c != ',' || (bytes[at + 1] - '0' >= 10u && bytes[at + 1] != '-')) {
      return start;
    }
    zxv_append(holder, zxv_number(start == first ? value : -value));
    start = at + 1;
  }
}

/* Names repeat from record to record and from document to document, mostly in
 * the same order. A short ASCII name met again is the text made for it before. */
enum { ZX_JSON_NAMES = 64, ZX_JSON_NAME_ROOM = 40 };

typedef struct {
  size_t length; /* 0 for an empty slot */
  int next;      /* the slot of the name that followed it last time */
  int read;      /* the document that last asked what objects inherit */
  int inherited; /* every object already has a field of this name */
  unsigned char bytes[ZX_JSON_NAME_ROOM + 2];
} ZxJsonName;

static ZxJsonName zx_json_names[ZX_JSON_NAMES];
static zx_value zx_json_name_texts[ZX_JSON_NAMES];
static int zx_json_first_name, zx_json_reads;

typedef struct {
  size_t start, size;
  zx_value value;
} ZxJsonString;

typedef struct {
  unsigned populated;
  ZxJsonString strings[8];
  const unsigned char *bytes;
  size_t length;
  ZxJsonReadOptions *options;
  int form;
  size_t at;
  ZxJsonCode code; /* what the last string scan found */
  int unsettled;   /* it may have lost a surrogate; settle the bytes first */
} ZxJsonReader;

static int zx_json_same_bytes(const unsigned char *a, const unsigned char *b,
                              size_t length) {
  /* Two overlapping words cover the entire name without a byte tail. */
  if (length >= 4 && length <= 8) {
    return *(const uint32_t *)a == *(const uint32_t *)b &&
           *(const uint32_t *)(a + length - 4) == *(const uint32_t *)(b + length - 4);
  }
  size_t at = 0;
  for (; at + 4 <= length; at += 4) {
    if (*(const uint32_t *)(a + at) != *(const uint32_t *)(b + at)) {
      return 0;
    }
  }
  for (; at < length; at++) {
    if (a[at] != b[at]) {
      return 0;
    }
  }
  return 1;
}

/* Zero denotes an invalid byte. Store each hexadecimal digit plus one so
 * the four independent loads can share a single validity check. */
static const unsigned char zx_json_digits[256] = {
    ['0'] = 1,  ['1'] = 2,  ['2'] = 3,  ['3'] = 4,  ['4'] = 5,  ['5'] = 6,
    ['6'] = 7,  ['7'] = 8,  ['8'] = 9,  ['9'] = 10, ['a'] = 11, ['b'] = 12,
    ['c'] = 13, ['d'] = 14, ['e'] = 15, ['f'] = 16, ['A'] = 11, ['B'] = 12,
    ['C'] = 13, ['D'] = 14, ['E'] = 15, ['F'] = 16};

static int zx_json_byte_unit(const unsigned char *bytes, size_t at, size_t length) {
  if (length - at < 4) {
    return -1;
  }
  int a = zx_json_digits[bytes[at]], b = zx_json_digits[bytes[at + 1]];
  int c = zx_json_digits[bytes[at + 2]], d = zx_json_digits[bytes[at + 3]];
  return a && b && c && d ? (a << 12) + (b << 8) + (c << 4) + d - 0x1111 : -1;
}

/* AT points to the first escape, control byte or end of input. */
static zx_value zx_json_read_rich(ZxJsonReader *in, size_t start, size_t at) {
  const unsigned char *bytes = in->bytes;
  size_t length = in->length, used = at - start, room = 1024, fault = start - 1;
  unsigned char block[1024];
  unsigned char *heap = NULL, *out = block;
  int lone = 0;
  ZxJsonCode code = ZX_JSON_STRING_END;
  zx_value text = zxv_undefined();
  if (used + 16 > room) {
    room = used * 2 + 1024;
    out = heap = zx_json_memory(NULL, room);
  }
  memcpy(out, bytes + start, used);
  for (;;) {
    if (used + 16 > room) {
      room *= 2;
      if (heap) {
        heap = zx_json_memory(heap, room);
      } else {
        heap = zx_json_memory(NULL, room);
        memcpy(heap, block, used);
      }
      out = heap;
    }
    if (bytes[at] != '\\' && bytes[at] != '"') {
      size_t limit = at + room - used - 16;
      size_t run = zx_json_text_run(bytes, at, limit < length ? limit : length);
      memcpy(out + used, bytes + at, run - at);
      used += run - at;
      at = run;
      if (used + 16 > room) {
        continue;
      }
    }
    unsigned c = bytes[at];
    if (c == '"') {
      break;
    }
    if (at == length) {
      goto done;
    }
    if (c != '\\') {
      if (c < 32 && !in->options->allow_controls) {
        fault = at;
        code = ZX_JSON_CONTROL;
        goto done;
      }
      out[used++] = (unsigned char)c;
      at++;
      continue;
    }
    if (at + 1 == length) {
      goto done;
    }
    c = bytes[at + 1];
    if (c != 'u') {
      unsigned plain = c == 'n'                            ? 10
                       : c == '"' || c == '\\' || c == '/' ? c
                       : c == 't'                          ? 9
                       : c == 'r'                          ? 13
                       : c == 'b'                          ? 8
                       : c == 'f'                          ? 12
                                                           : 0;
      if (!plain) {
        fault = at;
        code = ZX_JSON_ESCAPE;
        goto done;
      }
      out[used++] = (unsigned char)plain;
      at += 2;
      continue;
    }
    int unit = zx_json_byte_unit(bytes, at + 2, length);
    if (unit < 0) {
      fault = at + 1;
      code = ZX_JSON_UNICODE_ESCAPE;
      goto done;
    }
    at += 6;
    if (unit >= 0xd800 && unit < 0xdc00 && bytes[at] == '\\' && bytes[at + 1] == 'u') {
      int low = zx_json_byte_unit(bytes, at + 2, length);
      if (low >= 0xdc00 && low < 0xe000) {
        unit = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
        at += 6;
      }
    }
    lone |= unit >= 0xd800 && unit < 0xe000;
    used += zx_text_utf8_sequence((unsigned)unit, out + used);
  }
  code = ZX_JSON_OK;
  fault = at + 1;
  text = lone                        ? zx_json_units_text(out, used)
         : in->form == ZX_JSON_UNITS ? zx_json_range_text(out, used)
                                     : zxv_string_from_utf8(out, (unsigned)used);
  /* U+FFFD may stand for a surrogate that the runtime's encoding lost. */
  if (in->form == ZX_JSON_LOOSE && zxv_find(text, zxv_char(0xfffd), 0) >= 0) {
    in->unsettled = 1;
  }
done:
  if (heap) {
    free(heap);
  }
  in->at = fault;
  in->code = code;
  return text;
}

/* Read the string at the opening quote and move past it. */
static zx_value zx_json_read_string(ZxJsonReader *in) {
  const unsigned char *bytes = in->bytes;
  size_t start = in->at + 1, at = zx_json_text_run(bytes, start, in->length);
  if (bytes[at] != '"') {
    /* Short escaped values recur in records. Compare the original bytes,
     * including the closing quote, within this document and encoding only. */
    unsigned slot = bytes[start] & 7;
    ZxJsonString *entry = &in->strings[slot];
    if ((in->populated & (1u << slot)) && entry->size <= in->length - start &&
        zx_json_same_bytes(bytes + start, bytes + entry->start, entry->size)) {
      in->at = start + entry->size;
      in->code = ZX_JSON_OK;
      return entry->value;
    }
    zx_value value = zx_json_read_rich(in, start, at);
    if (in->code == ZX_JSON_OK && in->at - start <= 64) {
      entry->start = start;
      entry->size = in->at - start;
      entry->value = value;
      in->populated |= 1u << slot;
    }
    return value;
  }
  in->at = at + 1;
  in->code = ZX_JSON_OK;
  if (in->form == ZX_JSON_UNITS) {
    return zx_json_range_text(bytes + start, at - start);
  }
  zx_value text = zxv_string_from_utf8(bytes + start, (unsigned)(at - start));
  if (in->form == ZX_JSON_LOOSE && zxv_find(text, zxv_char(0xfffd), 0) >= 0) {
    in->unsettled = 1;
  }
  return text;
}

/* Read a member name; gives its place among the known names, or -1 with the name
 * in TEXT. */
static int zx_json_read_name(ZxJsonReader *in, zx_value *text) {
  const unsigned char *body = in->bytes + in->at + 1;
  size_t length = zx_json_run(in->bytes, in->at + 1, in->length) - in->at - 1;
  int known = body[length] == '"' && length > 0 && length <= ZX_JSON_NAME_ROOM;
  int slot = known ? (int)(length * 7 + body[0] * 5 + body[length - 1] * 3) &
                         (ZX_JSON_NAMES - 1)
                   : -1;
  ZxJsonName *name = &zx_json_names[known ? slot : 0];
  if (known && name->length == length &&
      zx_json_same_bytes(name->bytes, body, length)) {
    in->at += length + 2;
    in->code = ZX_JSON_OK;
    return slot;
  }
  *text = zx_json_read_string(in);
  if (known) {
    memcpy(name->bytes, body, length);
    name->bytes[length] = '"';
    name->bytes[length + 1] = ':';
    name->length = length;
    name->read = 0;
    zx_json_name_texts[slot] = *text;
  }
  return slot;
}

/* A setter, a read-only field or __proto__ may be waiting on Object.prototype
 * for a plain write, so a name found there is defined instead. */
static void zx_json_define(zx_value object, zx_value key, zx_value value) {
  zxv_define_property(object, key,
                      zxv_record("value", value, "writable", zxv_boolean(1),
                                 "enumerable", zxv_boolean(1), "configurable",
                                 zxv_boolean(1)));
}

static int zx_json_read_literal(ZxJsonReader *in, zx_value *value) {
  zx_value names = in->options->literal_names;
  double count = zxv_length(names);
  for (double i = 0; i < count; i++) {
    zx_value name = zxv_get(names, zxv_number(i));
    size_t size = (size_t)zxv_length(name), cursor = 0;
    if (!size) {
      continue;
    }
    while (cursor < size &&
           zxv_char_code(name, (double)cursor) == in->bytes[in->at + cursor]) {
      cursor++;
    }
    if (cursor == size) {
      in->at += size;
      *value = zx_json_read_callback(in->options->on_literal)
                   ? zxv_call1(in->options->on_literal, name)
                   : name;
      return 1;
    }
  }
  return 0;
}

/* The same bounded nonempty-container contract as scan.h. No recursive C calls,
 * whole-document prescan, or second encoded representation is needed. A call
 * costs as much as reading ten bytes, so the common cases stay in this loop. */
static ZxJsonRead zx_json_read_bytes(zx_value text, ZxJsonBytes *source,
                                     ZxJsonReadOptions *options) {
  const unsigned char *bytes = source->bytes;
  size_t length = source->length, at = zx_json_byte_skip(bytes, 0);
  int pairs = zx_json_read_callback(options->on_object);
  int records = options->retain_source;
  int literals = zxv_length(options->literal_names) != 0;
  /* A callback can change what objects inherit while the text is read. */
  int numbers = zx_json_read_callback(options->on_number);
  int hooks = pairs || literals || numbers;
  ZxJsonReadFrame frames[512];
  ZxJsonReader in;
  in.populated = 0;
  in.bytes = bytes;
  in.length = length;
  in.options = options;
  in.form = source->form;
  in.unsettled = 0;
  in.code = ZX_JSON_OK;
  /* Never 0, which marks a name whose question is open. */
  int reads = zx_json_reads = (zx_json_reads & 0x3fffffff) + 1;
  int depth = 0, object = 0, inherited = 0, last_name = -1;
  zx_value probe = hooks ? zxv_object() : zxv_undefined();
  zx_value holder = zxv_undefined(), key = zxv_undefined();
  zx_value value = zxv_undefined(), record = zxv_undefined();
  unsigned c = bytes[at];
  ZxJsonCode code;
  for (;;) {
    size_t start_value = at;
    int container = 0;
    zx_value spelling = zxv_undefined();
    if (!literals && (c - '0' < 10u || c == '-')) {
    number:
      /* Accumulate a short integer once, including zero and negative values.
       * Longer runs go through the original text conversion for rounding. */
      if (c == '-') {
        c = bytes[++at];
      }
      if (c - '0' >= 10u) {
        at = start_value;
        code = ZX_JSON_VALUE;
        goto invalid;
      }
      size_t first = at;
      double whole = c - '0';
      if (c == '0') {
        c = bytes[++at];
      } else {
        while ((c = bytes[++at]) - '0' < 10u) {
          if (at - first == 15) {
            do {
              c = bytes[++at];
            } while (c - '0' < 10u);
            break;
          }
          whole = whole * 10 + (c - '0');
        }
      }
      size_t integer_end = at;
      if (c == '.' || (c | 32) == 'e') {
        at = zx_json_number_tail(bytes, at);
        c = bytes[at];
      }
      if (!numbers && at == integer_end && at - first <= 15) {
        value = zxv_number(first == start_value ? whole : -whole);
      } else {
        spelling =
            zxv_string_from_utf8(bytes + start_value, (unsigned)(at - start_value));
        value = numbers ? zxv_call2(options->on_number, spelling,
                                    zxv_boolean(at == integer_end))
                        : zxv_number(zxv_as_number(spelling));
      }
    } else if (c == '"') {
      in.at = at;
      value = zx_json_read_string(&in);
      at = in.at;
      if (in.code != ZX_JSON_OK) {
        code = in.code;
        goto invalid;
      }
      c = bytes[at];
    } else if (c == '{' || c == '[') {
      container = 1;
      int opened = c == '{';
      value = opened ? zxv_object() : zxv_array();
      c = bytes[++at];
      if (c <= ' ') {
        at = zx_json_byte_skip(bytes, at);
        c = bytes[at];
      }
      if (c == (opened ? '}' : ']')) {
        c = bytes[++at];
        if (opened && pairs) {
          value = zx_json_read_object(options, zxv_array(), value);
        }
      } else {
        if (depth == 512) {
          code = ZX_JSON_DEPTH;
          goto invalid;
        }
        /* A complete integer array needs no stack frame. The depth limit
         * still applies before consuming its first item. */
        if (!opened && !hooks && !records && (c - '0' < 10u || c == '-')) {
          at = zx_json_integer_run(bytes, at, value);
          c = bytes[at];
          if (c == ']') {
            c = bytes[++at];
            goto complete_value;
          }
        }
        ZxJsonReadFrame *frame = &frames[depth++];
        frame->object = object;
        frame->inherited = inherited;
        frame->value = holder;
        frame->key = key;
        if (pairs) {
          frame->pairs = zxv_array();
        }
        if (records) {
          frame->records = zxv_object();
        }
        object = opened;
        holder = value;
        if (object) {
          last_name = -1;
          goto member_key;
        }
        continue;
      }
    } else if (c == 't' && length - at >= 4 &&
               *(const uint32_t *)(bytes + at) == 0x65757274u) {
      value = zxv_boolean(1);
      c = bytes[at += 4];
    } else if (c == 'f' && length - at >= 5 &&
               *(const uint32_t *)(bytes + at) == 0x736c6166u && bytes[at + 4] == 'e') {
      value = zxv_boolean(0);
      c = bytes[at += 5];
    } else if (c == 'n' && length - at >= 4 &&
               *(const uint32_t *)(bytes + at) == 0x6c6c756eu) {
      value = zxv_null();
      c = bytes[at += 4];
    } else {
      /* Extension spellings must precede number parsing, e.g. -Infinity. */
      in.at = at;
      if (literals && zx_json_read_literal(&in, &value)) {
        at = in.at;
      } else {
        goto number;
      }
      c = bytes[at];
    }
  complete_value:
    /* With ordinary data properties a compact comma/quote pair goes
     * straight to the next member. Hooks and source maps need the full path. */
    if (object && c == ',' && bytes[at + 1] == '"' && !inherited && !hooks &&
        !records) {
      zxv_set(holder, key, value);
      c = bytes[++at];
      goto member_key;
    }
    if (records) {
      /* Only text encoded unit by unit can contain surrogate byte sequences.
       * A numeric conversion or hook may already have materialized this span. */
      if (container) {
        spelling = zxv_object();
      } else if (zxv_value_type(spelling) == ZXV_UNDEFINED) {
        spelling = source->form == ZX_JSON_UNITS
                       ? zx_json_range_text(bytes + start_value, at - start_value)
                       : zxv_string_from_utf8(bytes + start_value,
                                              (unsigned)(at - start_value));
      }
      record = zxv_list(value, spelling);
    }
    while (depth) {
      /* Hooks can install inherited setters while reading the value. Check
       * the current prototype after the hook, just before writing both maps. */
      if (object && hooks) {
        inherited = zxv_property_has(probe, key);
      }
      if (records) {
        zx_value children = frames[depth - 1].records;
        if (object && !inherited) {
          zxv_set(children, key, record);
        } else {
          zx_json_define(children, object ? key : zx_json_index(zxv_length(holder)),
                         record);
        }
      }
      if (!object) {
        zxv_append(holder, value);
      } else {
        if (pairs) {
          zxv_append(frames[depth - 1].pairs, zxv_list(key, value));
        }
        if (inherited) {
          zx_json_define(holder, key, value);
        } else {
          zxv_set(holder, key, value);
        }
      }
      if (c <= ' ') {
        at = zx_json_byte_skip(bytes, at);
        c = bytes[at];
      }
      if (c == ',') {
        size_t comma = at;
        c = bytes[++at];
        if (c <= ' ') {
          at = zx_json_byte_skip(bytes, at);
          c = bytes[at];
        }
        if (c == (object ? '}' : ']')) {
          code = object ? ZX_JSON_TRAILING_OBJECT_COMMA : ZX_JSON_TRAILING_ARRAY_COMMA;
          at = comma;
          goto invalid;
        }
        if (object) {
          goto member_key;
        }
        break;
      }
      if (c != (object ? '}' : ']')) {
        code = ZX_JSON_COMMA;
        goto invalid;
      }
      /* Consecutive objects in an array share the same parent. Commit the
       * completed object and keep its frame for the next nonempty sibling.
       * Depth is unchanged and the opening quote is already verified. */
      if (object && depth > 1 && !hooks && !records && !frames[depth - 1].object &&
          at + 3 < length && bytes[at + 1] == ',' && bytes[at + 2] == '{' &&
          bytes[at + 3] == '"') {
        zxv_append(frames[depth - 1].value, holder);
        holder = zxv_object();
        last_name = -1;
        at += 3;
        c = '"';
        goto member_key;
      }
      c = bytes[++at];
      ZxJsonReadFrame *frame = &frames[--depth];
      value =
          object && pairs ? zx_json_read_object(options, frame->pairs, holder) : holder;
      if (records) {
        record = zxv_list(value, frame->records);
      }
      object = frame->object;
      inherited = frame->inherited;
      holder = frame->value;
      key = frame->key;
    }
    if (!depth) {
      at = zx_json_byte_skip(bytes, at);
      if (at == length) {
        if (in.unsettled) {
          source->form = ZX_JSON_DOUBTED;
        }
        ZxJsonRead result = zx_json_read_result(
            zx_json_scan_error(ZX_JSON_OK, zxv_length(text)), value);
        result.record = record;
        return result;
      }
      code = ZX_JSON_EXTRA;
      goto invalid;
    }
    continue;

  member_key:
    if (c != '"') {
      code = ZX_JSON_KEY;
      goto invalid;
    }
    /* Names mostly come in the order of the last object. */
    int slot = last_name < 0 ? zx_json_first_name : zx_json_names[last_name].next;
    ZxJsonName *name = &zx_json_names[slot];
    size_t size = name->length;
    /* In compact objects, include the quote and colon in the name match. */
    if (size >= 2 && size <= 6 && at + size + 3 <= length &&
        *(const uint32_t *)name->bytes == *(const uint32_t *)(bytes + at + 1) &&
        *(const uint32_t *)(name->bytes + size - 2) ==
            *(const uint32_t *)(bytes + at + size - 1) &&
        name->read == reads && !hooks) {
      last_name = slot;
      key = zx_json_name_texts[slot];
      inherited = name->inherited;
      at += size + 3;
      c = bytes[at];
      if (c <= ' ') {
        at = zx_json_byte_skip(bytes, at);
        c = bytes[at];
      }
      continue;
    }
    if (size && at + size + 2 < length && bytes[at + 1 + size] == '"' &&
        (size == 4
             ? *(const uint32_t *)name->bytes == *(const uint32_t *)(bytes + at + 1)
             : zx_json_same_bytes(name->bytes, bytes + at + 1, size))) {
      at += size + 2;
    } else {
      in.at = at;
      slot = zx_json_read_name(&in, &key);
      at = in.at;
      if (in.code != ZX_JSON_OK) {
        code = in.code;
        goto invalid;
      }
      name = &zx_json_names[slot < 0 ? 0 : slot];
      if (slot >= 0 && last_name < 0) {
        zx_json_first_name = slot;
      } else if (slot >= 0) {
        zx_json_names[last_name].next = slot;
      }
    }
    last_name = slot;
    if (slot < 0) {
      inherited = hooks || zxv_property_has(zxv_object(), key);
    } else {
      key = zx_json_name_texts[slot];
      if (!hooks && name->read != reads) {
        name->inherited = zxv_property_has(zxv_object(), key);
        name->read = reads;
      }
      inherited = name->inherited || hooks;
    }
    c = bytes[at];
    if (c <= ' ') {
      at = zx_json_byte_skip(bytes, at);
      c = bytes[at];
    }
    if (c != ':') {
      code = ZX_JSON_COLON;
      goto invalid;
    }
    c = bytes[++at];
    if (c <= ' ') {
      at = zx_json_byte_skip(bytes, at);
      c = bytes[at];
    }
  }

invalid:
  /* The suffix and prefix together cover the original UTF-16 units, even
   * when a lone surrogate was encoded as a replacement character. */
  {
    double units = zxv_length(text);
    double offset = length == units ? (double)at
                    : at <= length / 2
                        ? zx_json_units_before(bytes, at)
                        : units - zx_json_units_before(bytes + at, length - at);
    return zx_json_read_result(zx_json_scan_error(code, offset), zxv_undefined());
  }
}

typedef struct {
  zx_value text;
  ZxJsonBytes source;
  ZxJsonReadOptions *options;
  ZxJsonRead result;
} ZxJsonReadCall;

static zx_value zx_json_read_protected(zx_value state, zx_value unused) {
  (void)unused;
  ZxJsonReadCall *call = (ZxJsonReadCall *)(uintptr_t)zxv_as_number(state);
  call->result = zx_json_read_bytes(call->text, &call->source, call->options);
  return zxv_undefined();
}

static ZxJsonRead zx_json_read(zx_value text, ZxJsonReadOptions *options) {
  ZxJsonReadCall call;
  call.text = text;
  call.source = zx_json_bytes(text);
  call.options = options;
  if (zx_json_read_callback(options->on_number) ||
      zx_json_read_callback(options->on_object) ||
      zx_json_read_callback(options->on_literal)) {
    /* Callbacks run once, so nothing may be read twice. */
    if (call.source.form == ZX_JSON_LOOSE) {
      zx_json_bytes_settle(&call.source, text);
    }
    /* A callback may throw past this call, which still has to free the bytes. */
    zx_value outcome = zxv_protect(
        zxv_bind(zx_json_read_protected, zxv_number((double)(uintptr_t)&call)));
    free(call.source.bytes);
    if (!zxv_truth(zxv_get(outcome, zxv_number(0)))) {
      zxv_throw(zxv_get(outcome, zxv_number(1)));
    }
    return call.result;
  }
  call.result = zx_json_read_bytes(text, &call.source, options);
  if (call.source.form == ZX_JSON_DOUBTED) {
    zx_json_bytes_settle(&call.source, text);
    call.result = zx_json_read_bytes(text, &call.source, options);
  }
  free(call.source.bytes);
  return call.result;
}

#endif
