#include <math.h>
#include <ziran_value.h>

/* The exported functions mirror the historical native bindings one to one:
   same validation, same merge semantics, same raw member spans with duplicate
   members, their order and exact value spellings retained. */

/* Building strings appends through a binary counter so repeated
   concatenation stays balanced on runners that store flat strings. */
#define ROPE_LEVELS 32

typedef struct {
  zx_value value;
  int set;
} RopeLevel;

typedef struct {
  RopeLevel levels[ROPE_LEVELS];
  int used;
} Rope;

static void rope_init(Rope *rope) {
  for (int level = 0; level < ROPE_LEVELS; level++) {
    rope->levels[level].value = __zxv_empty_string();
    rope->levels[level].set = 0;
  }
  rope->used = 0;
}

static void rope_append(Rope *rope, zx_value piece) {
  int level = 0;
  while (level < ROPE_LEVELS && rope->levels[level].set) {
    piece = zxv_concat(rope->levels[level].value, piece);
    rope->levels[level].value = __zxv_empty_string();
    rope->levels[level].set = 0;
    level++;
  }
  if (level == ROPE_LEVELS) {
    level = ROPE_LEVELS - 1;
    piece = zxv_concat(rope->levels[level].value, piece);
    rope->levels[level].value = __zxv_empty_string();
    rope->levels[level].set = 0;
  }
  rope->levels[level].value = piece;
  rope->levels[level].set = 1;
  if (level + 1 > rope->used) {
    rope->used = level + 1;
  }
}

static zx_value rope_build(Rope *rope) {
  zx_value result = __zxv_empty_string();
  for (int level = rope->used - 1; level >= 0; level--) {
    if (rope->levels[level].set) {
      result = zxv_concat(result, rope->levels[level].value);
      rope->levels[level].value = __zxv_empty_string();
      rope->levels[level].set = 0;
    }
  }
  rope->used = 0;
  return result;
}

static double unit(zx_value text, double at, double length) {
  return at < length ? zxv_char_code(text, at) : 0;
}

/* A plain object, exactly like the historical ZX_OBJECT check: arrays are
 * excluded, and every runner treats object literals this way. */
static int is_plain_object(zx_value value) {
  return !zxv_equal(value, zxv_null()) &&
         zxv_equal(zxv_typeof(value), zxv_string("object")) && !zxv_is_array(value);
}

zx_value zx_json_is_object(zx_value value) {
  return zxv_boolean(is_plain_object(value));
}

static zx_value copy_object(zx_value source) {
  zx_value keys = zxv_keys(source);
  zx_value result = zxv_object();
  double count = zxv_length(keys);
  for (double at = 0; at < count; at++) {
    zx_value key = zxv_get(keys, zxv_number(at));
    zxv_set(result, key, zxv_get(source, key));
  }
  return result;
}

zx_value zx_json_copy_object(zx_value source) {
  return copy_object(source);
}

/* TS mergeObject preserves null as a value and copies only the branches that
 * exist in both inputs. The RFC merge patch starts a new branch as needed.
 * Nested work uses an explicit stack so the 512-level contract is enforced
 * before the runner's own call stack can overflow. */
#define MERGE_DEPTH 512

typedef struct {
  zx_value source;
  zx_value patch;
  zx_value result;
  zx_value existing;
  zx_value changed;
  zx_value target;
  zx_value key;
  double existing_at;
  double changed_at;
  int deleting;
  int copying;
} MergeFrame;

static void merge_frame_init(MergeFrame *frame) {
  frame->source = zxv_undefined();
  frame->patch = zxv_undefined();
  frame->result = zxv_undefined();
  frame->existing = zxv_array();
  frame->changed = zxv_array();
  frame->target = zxv_undefined();
  frame->key = zxv_undefined();
  frame->existing_at = 0;
  frame->changed_at = 0;
  frame->deleting = 0;
  frame->copying = 1;
}

static zx_value merge(zx_value source, zx_value patch, int deleting) {
  MergeFrame stack[MERGE_DEPTH];
  int depth = 0;
  if (deleting && !is_plain_object(patch)) {
    return patch;
  }
  merge_frame_init(&stack[depth]);
  stack[depth].source = source;
  stack[depth].patch = patch;
  stack[depth].result = zxv_object();
  stack[depth].deleting = deleting;
  if (is_plain_object(source)) {
    stack[depth].existing = zxv_keys(source);
  }
  stack[depth].changed = zxv_keys(patch);
  depth++;
  while (depth) {
    MergeFrame *frame = &stack[depth - 1];
    if (frame->copying) {
      double count = zxv_length(frame->existing);
      while (frame->existing_at < count) {
        zx_value key = zxv_get(frame->existing, zxv_number(frame->existing_at));
        frame->existing_at++;
        if (!frame->deleting || !zxv_equal(zxv_get(frame->patch, key), zxv_null())) {
          zxv_set(frame->result, key, zxv_get(frame->source, key));
        }
      }
      frame->copying = 0;
    }
    int descended = 0;
    double count = zxv_length(frame->changed);
    while (frame->changed_at < count) {
      zx_value key = zxv_get(frame->changed, zxv_number(frame->changed_at));
      frame->changed_at++;
      zx_value next = zxv_get(frame->patch, key);
      if (frame->deleting && zxv_equal(next, zxv_null())) {
        continue;
      }
      zx_value previous = is_plain_object(frame->source) ? zxv_get(frame->source, key)
                                                         : zxv_undefined();
      if (frame->deleting && !is_plain_object(next)) {
        zxv_set(frame->result, key, next);
        continue;
      }
      if (frame->deleting || (is_plain_object(previous) && is_plain_object(next))) {
        if (depth >= MERGE_DEPTH) {
          zxv_throw(zxv_string("call depth exceeds 512"));
        }
        MergeFrame *child = &stack[depth];
        merge_frame_init(child);
        child->source = previous;
        child->patch = next;
        child->result = zxv_object();
        child->deleting = frame->deleting;
        if (is_plain_object(previous)) {
          child->existing = zxv_keys(previous);
        }
        child->changed = zxv_keys(next);
        child->target = frame->result;
        child->key = key;
        depth++;
        descended = 1;
        break;
      }
      zxv_set(frame->result, key, next);
    }
    if (descended) {
      continue;
    }
    zx_value result = frame->result;
    zx_value target = frame->target;
    zx_value key = frame->key;
    depth--;
    if (!depth) {
      return result;
    }
    zxv_set(target, key, result);
  }
  zxv_throw(zxv_string("merge ended without a result"));
  return zxv_undefined();
}

zx_value zx_json_merge_object(zx_value before, zx_value patch) {
  return merge(before, patch, 0);
}

zx_value zx_json_merge_patch(zx_value before, zx_value patch) {
  return merge(before, patch, 1);
}

static int whitespace(double code) {
  return code == 32 || code == 10 || code == 13 || code == 9;
}

static double skip_space(zx_value text, double at, double length) {
  while (at < length && whitespace(unit(text, at, length))) {
    at++;
  }
  return at;
}

static double string_end(zx_value text, double length, double at) {
  for (double i = at + 1; i < length; i++) {
    double code = unit(text, i, length);
    if (code == 92) {
      i++;
    } else if (code == 34) {
      return i + 1;
    }
  }
  return length;
}

static double value_end(zx_value text, double length, double at) {
  double depth = 0;
  for (double i = at; i < length; i++) {
    double code = unit(text, i, length);
    if (code == 34) {
      i = string_end(text, length, i) - 1;
      if (!depth) {
        return i + 1;
      }
    } else if (code == 123 || code == 91) {
      depth++;
    } else if (code == 125 || code == 93) {
      if (!depth) {
        return i;
      }
      if (!--depth) {
        return i + 1;
      }
    } else if (!depth && (code == 44 || whitespace(code))) {
      return i;
    }
  }
  return length;
}

static int decimal(double code) {
  return code >= 48 && code <= 57;
}

static int hex_digit(double code) {
  return decimal(code) || (code >= 97 && code <= 102) || (code >= 65 && code <= 70);
}

static int scan_string(zx_value text, double length, double *at) {
  if (unit(text, *at, length) != 34) {
    return 0;
  }
  ++*at;
  while (*at < length) {
    double code = unit(text, (*at)++, length);
    if (code == 34) {
      return 1;
    }
    if (code < 32) {
      return 0;
    }
    if (code != 92) {
      continue;
    }
    code = unit(text, *at, length);
    if (!code) {
      return 0;
    }
    ++*at;
    if (code == 117) {
      for (int i = 0; i < 4; i++) {
        if (!hex_digit(unit(text, (*at)++, length))) {
          return 0;
        }
      }
    } else if (code > 127 ||
               (code != 34 && code != 92 && code != 47 && code != 98 && code != 102 &&
                code != 110 && code != 114 && code != 116)) {
      return 0;
    }
  }
  return 0;
}

static int scan_digits(zx_value text, double length, double *at) {
  double first = *at;
  while (decimal(unit(text, *at, length))) {
    ++*at;
  }
  return *at != first;
}

static int scan_atom(zx_value text, double length, double *at) {
  double code = unit(text, *at, length);
  if (code == 34) {
    return scan_string(text, length, at);
  }
  if (code == 116) {
    const double literal[4] = {114, 117, 101};
    for (int i = 0; i < 3; i++) {
      if (unit(text, ++*at, length) != literal[i]) {
        return 0;
      }
    }
    ++*at;
    return 1;
  }
  if (code == 102) {
    const double literal[4] = {97, 108, 115, 101};
    for (int i = 0; i < 4; i++) {
      if (unit(text, ++*at, length) != literal[i]) {
        return 0;
      }
    }
    ++*at;
    return 1;
  }
  if (code == 110) {
    const double literal[3] = {117, 108, 108};
    for (int i = 0; i < 3; i++) {
      if (unit(text, ++*at, length) != literal[i]) {
        return 0;
      }
    }
    ++*at;
    return 1;
  }
  if (code == 45) {
    ++*at;
  }
  if (unit(text, *at, length) == 48) {
    ++*at;
  } else if (!scan_digits(text, length, at)) {
    return 0;
  }
  if (unit(text, *at, length) == 46) {
    ++*at;
    if (!scan_digits(text, length, at)) {
      return 0;
    }
  }
  code = unit(text, *at, length);
  if (code == 101 || code == 69) {
    code = unit(text, ++*at, length);
    if (code == 43 || code == 45) {
      ++*at;
    }
    return scan_digits(text, length, at);
  }
  return 1;
}

static int scan_member_key(zx_value text, double length, double *at) {
  *at = skip_space(text, *at, length);
  if (!scan_string(text, length, at)) {
    return 0;
  }
  *at = skip_space(text, *at, length);
  int colon = unit(text, *at, length) == 58;
  ++*at;
  return colon;
}

/* Validate raw spans without allocating values or growing the call stack. */
static int span_end(zx_value text, double length, double at, double *end) {
  double closing[513];
  int depth = 0;
  for (;;) {
    if (depth > 512 || depth == 513) {
      return 0;
    }
    at = skip_space(text, at, length);
    double code = unit(text, at, length);
    if (code == 123 || code == 91) {
      double close = code == 123 ? 125 : 93;
      at = skip_space(text, at + 1, length);
      if (unit(text, at, length) != close) {
        closing[depth++] = close;
        if (close == 125 && !scan_member_key(text, length, &at)) {
          return 0;
        }
        continue;
      }
      at++;
    } else {
      if (!scan_atom(text, length, &at)) {
        return 0;
      }
    }
    while (depth) {
      at = skip_space(text, at, length);
      double close = closing[depth - 1];
      code = unit(text, at, length);
      at++;
      if (code == close) {
        depth--;
        continue;
      }
      if (code != 44 || (close == 125 && !scan_member_key(text, length, &at))) {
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

static int valid_object(zx_value text, double length, double at) {
  double end;
  return span_end(text, length, at, &end) && skip_space(text, end, length) == length;
}

static double hex_value(double code) {
  if (decimal(code)) {
    return code - 48;
  }
  if (code >= 97 && code <= 102) {
    return code - 87;
  }
  return code - 55;
}

/* Decode the quoted span exactly like the core JSON string reader: each
 * \uXXXX escape yields one UTF-16 unit, so surrogate pairs arrive as their
 * original two units and lone surrogates stay untouched. */
static zx_value decode_string(zx_value text, double length, double start, double end) {
  Rope out;
  rope_init(&out);
  double closing = end - 1;
  double at = start + 1;
  while (at < closing) {
    double code = unit(text, at, length);
    if (code != 92) {
      rope_append(&out, zxv_char((unsigned int)code));
      at++;
      continue;
    }
    at++;
    double escape = unit(text, at, length);
    at++;
    if (escape == 117) {
      double value = 0;
      for (int i = 0; i < 4; i++) {
        value = value * 16 + hex_value(unit(text, at, length));
        at++;
      }
      rope_append(&out, zxv_char((unsigned int)value));
    } else if (escape == 98) {
      rope_append(&out, zxv_char(8));
    } else if (escape == 102) {
      rope_append(&out, zxv_char(12));
    } else if (escape == 110) {
      rope_append(&out, zxv_char(10));
    } else if (escape == 114) {
      rope_append(&out, zxv_char(13));
    } else if (escape == 116) {
      rope_append(&out, zxv_char(9));
    } else {
      rope_append(&out, zxv_char((unsigned int)escape));
    }
  }
  return rope_build(&out);
}

static zx_value span_string(zx_value text, double start, double end) {
  Rope rope;
  rope_init(&rope);
  for (double at = start; at < end; at++) {
    rope_append(&rope, zxv_char((unsigned int)zxv_char_code(text, at)));
  }
  return rope_build(&rope);
}

zx_value zx_json_object_members(zx_value text) {
  if (!zxv_is_string(text)) {
    zxv_throw(zxv_string("JSON parsing requires a string"));
  }
  double length = zxv_length(text);
  double at = skip_space(text, 0, length);
  if (at == length || unit(text, at, length) != 123) {
    return zxv_undefined();
  }
  if (!valid_object(text, length, at)) {
    return zxv_undefined();
  }
  /* Parse the raw member spans after validating the whole object. */
  zx_value members = zxv_array();
  at = skip_space(text, at + 1, length);
  while (at < length && unit(text, at, length) != 125) {
    double key_end = string_end(text, length, at);
    double start = skip_space(text, skip_space(text, key_end, length) + 1, length);
    double end = value_end(text, length, start);
    zx_value member = zxv_object();
    zxv_set(member, zxv_string("name"), decode_string(text, length, at, key_end));
    zxv_set(member, zxv_string("text"), span_string(text, start, end));
    zxv_set(members, zxv_number(zxv_length(members)), member);
    at = skip_space(text, end, length);
    if (unit(text, at, length) == 44) {
      at = skip_space(text, at + 1, length);
    }
  }
  return members;
}

zx_value zx_json_member_text(zx_value members, zx_value wanted) {
  if (!zxv_is_array(members) || !zxv_is_string(wanted)) {
    zxv_throw(zxv_string("json.memberText requires a member array and a string"));
  }
  zx_value name_key = zxv_string("name");
  zx_value text_key = zxv_string("text");
  double count = zxv_length(members);
  for (double at = 0; at < count; at++) {
    zx_value member = zxv_get(members, zxv_number(at));
    zx_value name = zxv_get(member, name_key);
    if (zxv_is_string(name) && zxv_equal(name, wanted)) {
      return zxv_get(member, text_key);
    }
  }
  return zxv_undefined();
}
