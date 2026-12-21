#ifndef ZIRAN_JSON_READER_H
#define ZIRAN_JSON_READER_H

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
  return !zxv_equal(value, zxv_undefined()) && !zxv_equal(value, zxv_null());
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

static int zx_json_read_literal(zx_value text, double length, double *at,
                                ZxJsonReadOptions *options, zx_value *value) {
  double count = zxv_length(options->literal_names);
  for (double i = 0; i < count; i++) {
    zx_value name = zxv_get(options->literal_names, zxv_number(i));
    double size = zxv_length(name), cursor = 0;
    if (!size) {
      continue;
    }
    while (cursor < size && *at + cursor < length &&
           zxv_char_code(name, cursor) == zxv_char_code(text, *at + cursor)) {
      cursor++;
    }
    if (cursor == size) {
      *at += size;
      *value = zx_json_read_callback(options->on_literal)
                   ? zxv_call1(options->on_literal, name)
                   : name;
      return 1;
    }
  }
  return 0;
}

/* The same bounded nonempty-container contract as scan.h. No recursive C calls,
 * whole-document prescan, or second encoded representation is needed. */
static ZxJsonRead zx_json_read(zx_value text, ZxJsonReadOptions *options) {
  double length = zxv_length(text), at = zx_json_scan_skip(text, 0, length);
  ZxJsonReadFrame frames[512];
  int depth = 0;
  zx_value value = zxv_undefined();
  zx_value record = zxv_undefined();
  ZxJsonDiagnostic diagnostic;
  for (;;) {
    double start_value = at;
    record = zxv_undefined();
    double code = zx_json_scan_unit(text, at, length);
    if (code == 123 || code == 91) {
      int object = code == 123;
      at = zx_json_scan_skip(text, at + 1, length);
      value = object ? zxv_object() : zxv_array();
      if (zx_json_scan_unit(text, at, length) == (object ? 125 : 93)) {
        at++;
        if (object) {
          value = zx_json_read_object(options, zxv_array(), value);
        }
      } else {
        if (depth == 512) {
          diagnostic = zx_json_scan_error(ZX_JSON_DEPTH, at);
          goto invalid;
        }
        ZxJsonReadFrame *frame = &frames[depth++];
        frame->object = object;
        frame->value = value;
        frame->pairs = zxv_array();
        frame->key = zxv_undefined();
        frame->records = options->retain_source ? zxv_object() : zxv_undefined();
        if (object) {
          goto member_key;
        }
        continue;
      }
    } else if (code == 34) {
      double start = at;
      diagnostic =
          zx_json_scan_string_options(text, length, &at, options->allow_controls);
      if (diagnostic.code != ZX_JSON_OK) {
        goto invalid;
      }
      value = zx_json_decode_string(text, start, at);
    } else if (zx_json_scan_literal(text, length, &at, "true")) {
      value = zxv_boolean(1);
    } else if (zx_json_scan_literal(text, length, &at, "false")) {
      value = zxv_boolean(0);
    } else if (zx_json_scan_literal(text, length, &at, "null")) {
      value = zxv_null();
    } else if (zx_json_read_literal(text, length, &at, options, &value)) {
      /* Extension spellings must precede number parsing, e.g. -Infinity. */
    } else {
      double start = at;
      if (!zx_json_scan_number(text, length, &at)) {
        diagnostic = zx_json_scan_error(ZX_JSON_VALUE, at);
        goto invalid;
      }
      zx_value raw = zx_json_span(text, start, at);
      int integer = 1;
      for (double i = start; i < at; i++) {
        double unit = zxv_char_code(text, i);
        if (unit == 46 || unit == 101 || unit == 69) {
          integer = 0;
        }
      }
      value = zx_json_read_callback(options->on_number)
                  ? zxv_call2(options->on_number, raw, zxv_boolean(integer))
                  : zxv_number(zxv_as_number(raw));
    }
    if (options->retain_source) {
      record = zxv_list(value, code == 123 || code == 91
                                   ? zxv_object()
                                   : zx_json_span(text, start_value, at));
    }
    while (depth) {
      ZxJsonReadFrame *frame = &frames[depth - 1];
      if (options->retain_source) {
        zx_value key = frame->object
                           ? frame->key
                           : zxv_to_string(zxv_number(zxv_length(frame->value)));
        zxv_define_property(frame->records, key,
                            zxv_record("value", record, "writable", zxv_boolean(1),
                                       "enumerable", zxv_boolean(1), "configurable",
                                       zxv_boolean(1)));
      }
      if (frame->object) {
        zxv_method1(frame->pairs, "push", zxv_list(frame->key, value));
        zxv_define_property(frame->value, frame->key,
                            zxv_record("value", value, "writable", zxv_boolean(1),
                                       "enumerable", zxv_boolean(1), "configurable",
                                       zxv_boolean(1)));
      } else {
        zxv_method1(frame->value, "push", value);
      }
      at = zx_json_scan_skip(text, at, length);
      double close = frame->object ? 125 : 93;
      code = zx_json_scan_unit(text, at, length);
      if (code == close) {
        at++;
        value = frame->object ? zx_json_read_object(options, frame->pairs, frame->value)
                              : frame->value;
        if (options->retain_source) {
          record = zxv_list(value, frame->records);
        }
        depth--;
        continue;
      }
      if (code != 44) {
        diagnostic = zx_json_scan_error(ZX_JSON_COMMA, at);
        goto invalid;
      }
      double comma = at;
      at = zx_json_scan_skip(text, at + 1, length);
      if (zx_json_scan_unit(text, at, length) == close) {
        diagnostic = zx_json_scan_error(frame->object ? ZX_JSON_TRAILING_OBJECT_COMMA
                                                      : ZX_JSON_TRAILING_ARRAY_COMMA,
                                        comma);
        goto invalid;
      }
      if (frame->object) {
        goto member_key;
      }
      break;
    }
    if (!depth) {
      at = zx_json_scan_skip(text, at, length);
      if (at == length) {
        ZxJsonRead result =
            zx_json_read_result(zx_json_scan_error(ZX_JSON_OK, at), value);
        result.record = record;
        return result;
      }
      diagnostic = zx_json_scan_error(ZX_JSON_EXTRA, at);
      goto invalid;
    }
    continue;

  member_key:
    if (zx_json_scan_unit(text, at, length) != 34) {
      diagnostic = zx_json_scan_error(ZX_JSON_KEY, at);
      goto invalid;
    }
    double start = at;
    diagnostic =
        zx_json_scan_string_options(text, length, &at, options->allow_controls);
    if (diagnostic.code != ZX_JSON_OK) {
      goto invalid;
    }
    frames[depth - 1].key = zx_json_decode_string(text, start, at);
    at = zx_json_scan_skip(text, at, length);
    if (zx_json_scan_unit(text, at, length) != 58) {
      diagnostic = zx_json_scan_error(ZX_JSON_COLON, at);
      goto invalid;
    }
    at = zx_json_scan_skip(text, at + 1, length);
  }

invalid:
  return zx_json_read_result(diagnostic, zxv_undefined());
}

#endif
