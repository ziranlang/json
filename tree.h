#ifndef ZIRAN_JSON_TREE_H
#define ZIRAN_JSON_TREE_H

#include "bytes.h"

/* JSON text to the tree bytes of plain values, which zxv_tree_from() turns into
 * the values at once. Everything here works on bytes alone. Whatever is invalid or
 * out of the ordinary is left to zx_json_read(), which also words the errors. */
enum {
  ZX_TREE_NOTHING,
  ZX_TREE_INTEGER,
  ZX_TREE_NUMBER,
  ZX_TREE_DECIMAL,
  ZX_TREE_TEXT,
  ZX_TREE_LIST,
  ZX_TREE_RECORD,
  ZX_TREE_DEPTH = 512,
  ZX_TREE_BLOCK = 4096
};

typedef struct {
  const unsigned char *in; /* ends with a zero byte */
  unsigned char *out;
  uint32_t at, used, room;
  int owned; /* OUT came from malloc */
} ZxJsonTree;

/* Work space of the one document in hand: no program code runs before it is done. */
static ZxJsonTree zx_json_tree_state;
static unsigned char zx_json_tree_block[ZX_TREE_BLOCK], zx_json_tree_out[ZX_TREE_BLOCK];

/* Room for SIZE more bytes, or 0 without memory. */
static int zx_json_tree_room(ZxJsonTree *t, uint32_t size) {
  if (t->room - t->used >= size) {
    return 1;
  }
  uint32_t room = t->room * 2 > t->used + size ? t->room * 2 : t->used + size;
  if (room > 0x7fffffffu) {
    return 0;
  }
  unsigned char *out = realloc(t->owned ? t->out : NULL, room);
  if (!out) {
    return 0;
  }
  if (!t->owned) {
    memcpy(out, t->out, t->used);
  }
  t->out = out;
  t->room = room;
  t->owned = 1;
  return 1;
}

/* A header is one store, including for each key and primitive. */
#define ZX_JSON_TREE_PUT(out, kind, count)                                             \
  (*(uint32_t *)(out) = (kind) | ((uint32_t)(count) << 3))

static int zx_json_tree_hex(const unsigned char *in) {
  int value = 0;
  for (int i = 0; i < 4; i++) {
    unsigned c = in[i], digit = c - '0';
    if (digit > 9) {
      digit = (c | 32) - 'a';
      if (digit > 5) {
        return -1;
      }
      digit += 10;
    }
    value = value << 4 | (int)digit;
  }
  return value;
}

/* The text whose opening quote is at T->at. */
static int zx_json_tree_string(ZxJsonTree *t) {
  const unsigned char *in = t->in;
  uint32_t at = t->at + 1, head = t->used, used = head + 4, room = t->room;
  unsigned char *out = t->out;
  for (;;) {
    if (used + 16 > room) {
      /* A key may start at the very end of the output block. Reserve
       * its header before using the payload cursor as the used size. */
      t->used = used <= room ? used : head;
      if (!zx_json_tree_room(t, 256)) {
        return 0;
      }
      out = t->out;
      room = t->room;
    }
    uint32_t four = *(const uint32_t *)(in + at);
    uint32_t marks = ((four - 0x20202020u) | ((four ^ 0x22222222u) - 0x01010101u) |
                      ((four ^ 0x5c5c5c5cu) - 0x01010101u)) &
                     ~four & 0x80808080u;
    *(uint32_t *)(out + used) = four;
    if (!marks) {
      at += 4;
      used += 4;
      continue;
    }
    uint32_t skip = marks & 0x80 ? 0 : marks & 0x8000 ? 1 : marks & 0x800000 ? 2 : 3;
    at += skip;
    used += skip;
    unsigned c = in[at];
    if (c == '"') {
      break;
    }
    if (c != '\\') {
      if (c < 32) {
        return 0;
      }
      /* A borrow marked an ordinary character. */
      out[used++] = (unsigned char)c;
      at++;
      continue;
    }
    c = in[at + 1];
    at += 2;
    if (c == 'n') {
      c = '\n';
    } else if (c == 't') {
      c = '\t';
    } else if (c == 'r') {
      c = '\r';
    } else if (c == 'b') {
      c = '\b';
    } else if (c == 'f') {
      c = '\f';
    } else if (c == 'u') {
      int code = zx_json_tree_hex(in + at);
      if (code < 0) {
        return 0;
      }
      at += 4;
      if (code >= 0xd800 && code < 0xe000) {
        if (code >= 0xdc00 || in[at] != '\\' || in[at + 1] != 'u') {
          return 0;
        }
        int low = zx_json_tree_hex(in + at + 2);
        if (low < 0xdc00 || low >= 0xe000) {
          return 0;
        }
        at += 6;
        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
      }
      if (code < 0x80) {
        out[used++] = (unsigned char)code;
      } else {
        if (code < 0x800) {
          out[used++] = (unsigned char)(0xc0 | code >> 6);
        } else {
          if (code < 0x10000) {
            out[used++] = (unsigned char)(0xe0 | code >> 12);
          } else {
            out[used++] = (unsigned char)(0xf0 | code >> 18);
            out[used++] = (unsigned char)(0x80 | (code >> 12 & 63));
          }
          out[used++] = (unsigned char)(0x80 | (code >> 6 & 63));
        }
        out[used++] = (unsigned char)(0x80 | (code & 63));
      }
      continue;
    } else if (c != '"' && c != '\\' && c != '/') {
      return 0;
    }
    out[used++] = (unsigned char)c;
  }
  uint32_t size = used - head - 4;
  if (size > 0x1fffffffu) {
    return 0;
  }
  *(uint32_t *)(out + used) = 0;
  ZX_JSON_TREE_PUT(out + head, ZX_TREE_TEXT, size);
  t->used = (used + 3) & ~3u;
  t->at = at + 1;
  return 1;
}

/* A number that starts at T->at. */
static int zx_json_tree_number(ZxJsonTree *t) {
  const unsigned char *in = t->in;
  uint32_t start = t->at, at = start + (in[start] == '-'), first = at;
  uint32_t whole = 0;
  if (in[at] == '0') {
    at++;
  } else {
    while (in[at] - '0' < 10u) {
      whole = whole * 10 + (in[at++] - '0');
    }
    if (at == first) {
      return 0;
    }
  }
  uint32_t digits = at - first;
  int plain = 1;
  if (in[at] == '.') {
    plain = 0;
    uint32_t point = ++at;
    while (in[at] - '0' < 10u) {
      at++;
    }
    if (at == point) {
      return 0;
    }
  }
  if ((in[at] | 32) == 'e') {
    plain = 0;
    at++;
    if (in[at] == '+' || in[at] == '-') {
      at++;
    }
    uint32_t power = at;
    while (in[at] - '0' < 10u) {
      at++;
    }
    if (at == power) {
      return 0;
    }
  }
  t->at = at;
  uint32_t size = at - start;
  if (size + 16 > t->room - t->used && !zx_json_tree_room(t, size + 16)) {
    return 0;
  }
  unsigned char *out = t->out + t->used;
  if (plain && digits < 9 && (whole || first == start)) {
    ZX_JSON_TREE_PUT(out, ZX_TREE_INTEGER, first == start ? whole : 0u - whole);
    t->used += 4;
    return 1;
  }
  ZX_JSON_TREE_PUT(out, ZX_TREE_DECIMAL, size);
  for (uint32_t i = 0; i < size; i += 4) {
    *(uint32_t *)(out + 4 + i) = *(const uint32_t *)(in + start + i);
  }
  t->used += 4 + ((size + 3) & ~3u);
  return 1;
}

static uint32_t zx_json_tree_space(const unsigned char *in, uint32_t at) {
  while (in[at] <= ' ' &&
         (in[at] == ' ' || in[at] == '\n' || in[at] == '\r' || in[at] == '\t')) {
    at++;
  }
  return at;
}

/* A member name and its colon. */
static int zx_json_tree_name(ZxJsonTree *t) {
  if (t->in[t->at] <= ' ') {
    t->at = zx_json_tree_space(t->in, t->at);
  }
  if (t->in[t->at] != '"' || !zx_json_tree_string(t)) {
    return 0;
  }
  if (t->in[t->at] <= ' ') {
    t->at = zx_json_tree_space(t->in, t->at);
  }
  return t->in[t->at++] == ':';
}

/* The whole document, or 0 if it is not valid or not plain. */
static int zx_json_tree_scan(ZxJsonTree *t) {
  uint32_t heads[ZX_TREE_DEPTH], counts[ZX_TREE_DEPTH];
  int depth = 0;
  const unsigned char *in = t->in;
  for (;;) {
    if (in[t->at] <= ' ') {
      t->at = zx_json_tree_space(in, t->at);
    }
    unsigned c = in[t->at];
    if (t->room - t->used < 64 && !zx_json_tree_room(t, 256)) {
      return 0;
    }
    if (c == '"') {
      if (!zx_json_tree_string(t)) {
        return 0;
      }
    } else if (c == '-' || c - '0' < 10u) {
      if (!zx_json_tree_number(t)) {
        return 0;
      }
    } else if (c == '{' || c == '[') {
      if (depth == ZX_TREE_DEPTH) {
        return 0;
      }
      heads[depth] = t->used;
      counts[depth] = 0;
      ZX_JSON_TREE_PUT(t->out + t->used, c == '{' ? ZX_TREE_RECORD : ZX_TREE_LIST, 0);
      t->used += 4;
      t->at++;
      if (in[t->at] <= ' ') {
        t->at = zx_json_tree_space(in, t->at);
      }
      if (in[t->at] != c + 2) {
        depth++;
        if (c == '{' && !zx_json_tree_name(t)) {
          return 0;
        }
        continue;
      }
      t->at++;
    } else {
      uint32_t word = *(const uint32_t *)(in + t->at), value;
      if (word == 0x6c6c756eu) { /* null */
        value = 1;
      } else if (word == 0x65757274u) { /* true */
        value = 3;
      } else if (word == 0x736c6166u && in[t->at + 4] == 'e') { /* false */
        value = 2;
        t->at++;
      } else {
        return 0;
      }
      t->at += 4;
      ZX_JSON_TREE_PUT(t->out + t->used, ZX_TREE_NOTHING, value);
      t->used += 4;
    }
    for (;;) {
      if (in[t->at] <= ' ') {
        t->at = zx_json_tree_space(in, t->at);
      }
      c = in[t->at];
      if (!depth) {
        return c == 0;
      }
      uint32_t *head = (uint32_t *)(t->out + heads[depth - 1]);
      uint32_t count = ++counts[depth - 1];
      int record = (*head & 7) == ZX_TREE_RECORD;
      t->at++;
      if (c == ',') {
        if (record && !zx_json_tree_name(t)) {
          return 0;
        }
        break;
      }
      if (c != (record ? '}' : ']') || count > 0x1fffffffu) {
        return 0;
      }
      *head |= count << 3;
      depth--;
    }
  }
}

#undef ZX_JSON_TREE_PUT

/* The SIZE tree bytes of VALUE in memory of their own, with room for a zero. */
static unsigned char *zx_json_tree_large(zx_value value, int size) {
  unsigned char *bytes = size > 0x3fffffff ? NULL : malloc((size_t)size + 8);
  if (bytes) {
    zxv_tree_data(value, bytes, (unsigned)size);
  }
  return bytes;
}

/* A text is itself a plain value: BYTES are four of its size, then the text. A zero
 * character would look like the end, so the whole length must have been read. */
static int zx_json_tree_parse(ZxJsonTree *t, unsigned char *bytes, uint32_t size) {
  uint32_t length = *(uint32_t *)bytes >> 3;
  *(uint32_t *)(bytes + size) = 0;
  t->in = bytes + 4;
  t->out = zx_json_tree_out;
  t->at = t->used = 0;
  t->room = ZX_TREE_BLOCK;
  t->owned = 0;
  return (length < 1000 || zx_json_tree_room(t, length + length / 4)) &&
         zx_json_tree_scan(t) && t->at == length;
}

/* The value of the JSON text TEXT in *VALUE, or 0 to let zx_json_read() decide. */
static int zx_json_tree_read(zx_value text, zx_value *value) {
  unsigned char *bytes = zx_json_tree_block;
  int size = zxv_tree_data(text, bytes, ZX_TREE_BLOCK - 8);
  if (size < 0) {
    return 0;
  }
  if (size > ZX_TREE_BLOCK - 8) {
    bytes = zx_json_tree_large(text, size);
    if (!bytes) {
      return 0;
    }
  }
  int done = zx_json_tree_parse(&zx_json_tree_state, bytes, (uint32_t)size);
  if (bytes != zx_json_tree_block) {
    free(bytes);
  }
  if (done) {
    *value = zxv_tree_from(zx_json_tree_state.out, zx_json_tree_state.used);
  }
  if (zx_json_tree_state.owned) {
    free(zx_json_tree_state.out);
  }
  return done;
}

#endif
