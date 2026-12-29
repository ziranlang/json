/* Raw RFC 8259 host data. No language callbacks or property operations. */
#include "host.h"
#include "lex.h"
#include "../math/decimal.h"
#include "zx/heap.h"
#include <math.h>
#include <float.h>
#include <fenv.h>
#include <stdlib.h>
#include <string.h>

#if defined(__x86_64__) && defined(__SSE2__) &&                                        \
    (defined(__GNUC__) || defined(__clang__)) && !defined(__TINYC__)
#include <emmintrin.h>
#define JSON_SSE2 1

/* The source and any destination must fit eight units. Commit only the
 * prefix before the first special unit, overwriting any speculative copy.
 * Parsing accepts raw surrogates. Writing must check their pairing. */
static inline unsigned plain_prefix(const uint16_t *src, uint16_t *dst, int writing) {
  __m128i words = _mm_loadu_si128((const __m128i *)src);
  if (dst) {
    _mm_storeu_si128((__m128i *)dst, words);
  }
  /* Shifting unsigned lanes by five maps just U+0000..001F to zero. */
  __m128i quotes = words, slashes = words, controls = words;
  __asm__("pcmpeqw %[quote], %[q]\n\t"
          "pcmpeqw %[slash], %[s]\n\t"
          "psrlw $5, %[c]\n\t"
          "pcmpeqw %[zero], %[c]\n\t"
          "por %[s], %[q]\n\t"
          "por %[c], %[q]"
          : [q] "+&x"(quotes), [s] "+&x"(slashes), [c] "+&x"(controls)
          : [quote] "x"(_mm_set1_epi16('"')), [slash] "x"(_mm_set1_epi16('\\')),
            [zero] "x"(_mm_setzero_si128()));
  if (writing) {
    __m128i surrogates =
        _mm_cmpeq_epi16(_mm_srli_epi16(words, 11), _mm_set1_epi16(0xd800 >> 11));
    quotes = _mm_or_si128(quotes, surrogates);
  }
  unsigned mask = _mm_movemask_epi8(quotes);
  return mask ? (unsigned)__builtin_ctz(mask) / 2 : 8;
}
#endif

enum { JSON_DEPTH_LIMIT = 512, JSON_LOCAL_FRAMES = 16 };

static const char json_depth_error[] = "JSON nesting exceeds 512";

typedef struct {
  ZxRuntime *runtime;
  const uint16_t *text;
  size_t at, length;
  const char *error;
  ZxValue keys[64];
  ZxValue pending_keys[64], pending_values[64];
  size_t pending_count;
  int finite_numbers;
} Parser;

static void *memory(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) {
    zx_error("out of memory");
  }
  return p;
}

static void skip(Parser *p) {
  while (p->at < p->length && ziran_json_space(p->text[p->at])) {
    p->at++;
  }
}

static int take(Parser *p, unsigned c) {
  if (p->at < p->length && p->text[p->at] == c) {
    p->at++;
    return 1;
  }
  return 0;
}

static ZxValue fail(Parser *p, const char *message) {
  if (!p->error) {
    p->error = message;
  }
  return zx_void();
}

static ZxValue unescaped_string(Parser *p, size_t start, size_t length, int key) {
  const uint16_t *text = p->text + start;
  if (!key || length > 32) {
    return zx_string(p->runtime, text, length);
  }
  unsigned hash = 2166136261u;
  for (size_t i = 0; i < length; i++) {
    hash = (hash ^ text[i]) * 16777619u;
  }
  ZxValue *slot = &p->keys[hash % (sizeof p->keys / sizeof p->keys[0])];
  if (slot->type == ZX_STRING && slot->heap->length == length &&
      !memcmp(slot->heap->text, text, length * sizeof *text)) {
    return *slot;
  }
  return *slot = zx_string(p->runtime, text, length);
}

/* Decode in order so errors still report the first invalid or missing unit. */
static unsigned unicode_escape(Parser *p) {
  unsigned c = 0;
  size_t count = p->length - p->at;
  if (count > 4) {
    count = 4;
  }
  for (size_t i = 0; i < count; i++) {
    int h = ziran_json_hex(p->text[p->at + i]);
    if (h < 0) {
      p->at += i + 1;
      fail(p, "invalid Unicode escape");
      return 0;
    }
    c = c * 16 + (unsigned)h;
  }
  p->at += count;
  if (count < 4) {
    fail(p, "incomplete Unicode escape");
  }
  return c;
}

static ZxValue string(Parser *p, int key) {
  if (!take(p, '"')) {
    return fail(p, "expected string");
  }
  size_t start = p->at;
  while (p->at < p->length) {
#ifdef JSON_SSE2
    if (p->length - p->at >= 8) {
      unsigned count = plain_prefix(p->text + p->at, NULL, 0);
      p->at += count;
      if (count == 8) {
        continue;
      }
    }
#endif
    unsigned c = p->text[p->at];
    if (c == '"') {
      size_t length = p->at++ - start;
      return unescaped_string(p, start, length, key);
    }
    if (c == '\\' || c < 32) {
      break;
    }
    p->at++;
  }
  size_t n = p->at - start;
  uint16_t local[128];
  uint16_t *text = local;
  size_t capacity = sizeof local / sizeof local[0];
  if (n >= capacity) {
    capacity = n + 1;
    text = memory(capacity * sizeof *text);
  }
  memcpy(text, p->text + start, n * sizeof *text);
  while (p->at < p->length) {
#ifdef JSON_SSE2
    if (p->length - p->at >= 8 && capacity - n >= 8 && p->text[p->at] != '\\') {
      unsigned count = plain_prefix(p->text + p->at, text + n, 0);
      p->at += count;
      n += count;
      if (count == 8) {
        continue;
      }
    }
#endif
    unsigned c = p->text[p->at++];
    if (c == '"') {
      ZxValue result = zx_string(p->runtime, text, n);
      if (text != local) {
        free(text);
      }
      return result;
    }
    if (c < 32) {
      fail(p, "unescaped control character");
      break;
    }
    if (c == '\\') {
      if (p->at == p->length) {
        break;
      }
      c = p->text[p->at++];
      if (c == 'u') {
        c = unicode_escape(p);
        if (p->error) {
          break;
        }
      } else if (!(c = ziran_json_escape(c))) {
        fail(p, "invalid string escape");
        break;
      }
    }
    if (n == capacity) {
      capacity *= 2;
      uint16_t *grown = memory(capacity * sizeof *grown);
      memcpy(grown, text, n * sizeof *grown);
      if (text != local) {
        free(text);
      }
      text = grown;
    }
    text[n++] = (uint16_t)c;
  }
  if (text != local) {
    free(text);
  }
  return fail(p, "unterminated string");
}

static ZxValue number(Parser *p) {
  size_t start = p->at, integer_end = start;
  int negative = p->text[start] == '-';
  size_t integer_start = start + (size_t)negative;
  switch (ziran_json_number(p->text, p->length, &p->at, &integer_end)) {
  case ZIRAN_JSON_NUMBER_INTEGER:
    return fail(p, "expected number");
  case ZIRAN_JSON_NUMBER_FRACTION:
    return fail(p, "expected fractional digit");
  case ZIRAN_JSON_NUMBER_EXPONENT:
    return fail(p, "expected exponent digit");
  case ZIRAN_JSON_NUMBER_OK:
    break;
  }
  if (p->at == integer_end && integer_end - integer_start <= 15) {
    uint64_t magnitude = 0;
    for (size_t i = integer_start; i < integer_end; i++) {
      magnitude = magnitude * 10 + p->text[i] - '0';
    }
    double result = (double)magnitude;
    return zx_number(negative ? -result : result);
  }
  size_t n = p->at - integer_start;
  char local[64];
  char *digits = n <= sizeof local ? local : memory(n);
  size_t count = 0;
  int point = 0;
  int64_t exponent = 0;
  size_t at = integer_start;
  for (; at < p->at && p->text[at] != 'e' && p->text[at] != 'E'; at++) {
    unsigned c = p->text[at];
    if (c == '.') {
      point = 1;
    } else {
      digits[count++] = (char)c;
      exponent -= point;
    }
  }
  if (at < p->at) {
    at++;
    int minus = p->text[at] == '-';
    if (minus || p->text[at] == '+') {
      at++;
    }
    int64_t power = 0;
    for (; at < p->at; at++) {
      if (power <= (int64_t)n + 10000) {
        power = power * 10 + p->text[at] - '0';
      }
    }
    exponent += minus ? -power : power;
  }
  double value;
#if defined(FE_TONEAREST) && FLT_EVAL_METHOD == 0 && !defined(__FAST_MATH__)
  if (fegetround() != FE_TONEAREST ||
      !ziran_decimal_short(digits, count, exponent, &value))
#endif
  {
    value = ziran_decimal(digits, count, exponent);
  }
  if (digits != local) {
    free(digits);
  }
  if (p->finite_numbers && !isfinite(value)) {
    return fail(p, "number outside binary64 range");
  }
  return zx_number(negative ? -value : value);
}

static int literal(Parser *p, const char *word) {
  size_t n = strlen(word);
  if (n > p->length - p->at) {
    return 0;
  }
  for (size_t i = 0; i < n; i++) {
    if (p->text[p->at + i] != (unsigned char)word[i]) {
      return 0;
    }
  }
  p->at += n;
  return 1;
}

typedef struct {
  ZxValue container, key;
  size_t start;
  int object;
  size_t *slots, capacity;
} ParseFrame;

static void read_key(Parser *p, ParseFrame *frame) {
  skip(p);
  frame->key = string(p, 1);
  skip(p);
  if (!take(p, ':')) {
    fail(p, "expected colon");
  }
}

static ZxValue flush_object(Parser *p, size_t start) {
  ZxValue result = zx_object(p->runtime, p->pending_keys + start,
                             p->pending_values + start, p->pending_count - start);
  p->pending_count = start;
  return result;
}

/* Only spilled records need an index. Store one-based indices so growing
 * the raw value arrays never invalidates a slot. Compare decoded UTF-16 on
 * every hash hit, including embedded zeroes and escaped names. */
static size_t member_slot(ParseFrame *frame, ZxHeap *key) {
  size_t mask = frame->capacity - 1;
  size_t slot = zx_property_hash(key) & mask;
  while (frame->slots[slot]) {
    ZxHeap *prior = frame->container.heap->keys[frame->slots[slot] - 1].heap;
    if (prior == key ||
        (prior->length == key->length &&
         !memcmp(prior->text, key->text, key->length * sizeof *key->text))) {
      break;
    }
    slot = (slot + 1) & mask;
  }
  return slot;
}

static void add_member(Parser *p, ParseFrame *frame, ZxValue item) {
  ZxValue key = frame->key;
  if (frame->container.type == ZX_VOID) {
    size_t at = frame->start;
    for (; at < p->pending_count; at++) {
      ZxHeap *prior = p->pending_keys[at].heap;
      if (prior == key.heap ||
          (prior->length == key.heap->length &&
           !memcmp(prior->text, key.heap->text, prior->length * sizeof *prior->text))) {
        p->pending_values[at] = item;
        return;
      }
    }
    if (at < sizeof p->pending_keys / sizeof p->pending_keys[0]) {
      p->pending_keys[at] = key;
      p->pending_values[at] = item;
      p->pending_count++;
      return;
    }
    frame->container = flush_object(p, frame->start);
  }
  /* Only this reader has touched the new record. Its raw slots have no index,
   * descriptors or prototype effects. Duplicate names replace the last value. */
  ZxHeap *object = frame->container.heap;
  if (object->length >= frame->capacity / 2) {
    size_t capacity = frame->capacity ? frame->capacity * 2 : 8;
    /* The initial batch contains at most 64 staged keys. */
    while (!frame->capacity && capacity <= object->length * 2) {
      capacity *= 2;
    }
    if (capacity < frame->capacity || capacity > SIZE_MAX / sizeof *frame->slots) {
      zx_error("JSON size overflow");
    }
    free(frame->slots);
    frame->capacity = capacity;
    frame->slots = calloc(capacity, sizeof *frame->slots);
    if (!frame->slots) {
      zx_error("out of memory");
    }
    for (size_t i = 0; i < object->length; i++) {
      size_t slot = member_slot(frame, object->keys[i].heap);
      frame->slots[slot] = i + 1;
    }
  }
  size_t slot = member_slot(frame, key.heap);
  if (frame->slots[slot]) {
    object->items[frame->slots[slot] - 1] = item;
    return;
  }
  size_t index = object->length;
  frame->slots[slot] = index + 1;
  zx_reserve_values(p->runtime, object, index + 1);
  object->keys[index] = key;
  object->length++;
  object->items[index] = item;
}

static ZxValue atom(Parser *p, unsigned c) {
  if (c == '"') {
    return string(p, 0);
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    return number(p);
  }
  if (literal(p, "true")) {
    return zx_boolean(1);
  }
  if (literal(p, "false")) {
    return zx_boolean(0);
  }
  if (literal(p, "null")) {
    return zx_null();
  }
  return fail(p, "unexpected token");
}

static ZxValue parse_value(Parser *p) {
  ParseFrame local[JSON_LOCAL_FRAMES], *frames = local;
  size_t depth = 0;
  ZxValue result = zx_void();
  while (!p->error) {
    skip(p);
    if (p->at == p->length) {
      result = fail(p, "expected value");
      break;
    }
    if (depth > JSON_DEPTH_LIMIT) {
      result = fail(p, json_depth_error);
      break;
    }
    unsigned c = p->text[p->at];
    if (c == '{' || c == '[') {
      int object = c == '{';
      p->at++;
      skip(p);
      if (take(p, object ? '}' : ']')) {
        result = object ? zx_object(p->runtime, NULL, NULL, 0)
                        : zx_array(p->runtime, NULL, 0);
      } else {
        if (frames == local && depth == JSON_LOCAL_FRAMES) {
          frames = memory((JSON_DEPTH_LIMIT + 1) * sizeof *frames);
          memcpy(frames, local, sizeof local);
        }
        ZxValue container = object ? zx_void() : zx_array(p->runtime, NULL, 0);
        ParseFrame *frame = &frames[depth++];
        *frame = (ParseFrame){container, zx_void(), p->pending_count, object, NULL, 0};
        if (object) {
          read_key(p, frame);
        }
        continue;
      }
    } else {
      result = atom(p, c);
      if (p->error) {
        break;
      }
    }
    while (depth) {
      ParseFrame *frame = &frames[depth - 1];
      if (frame->object) {
        add_member(p, frame, result);
      } else {
        ZxValue array = frame->container;
        zx_reserve_values(p->runtime, array.heap, array.heap->length + 1);
        array.heap->items[array.heap->length++] = result;
      }
      skip(p);
      if (!take(p, frame->object ? '}' : ']')) {
        if (!take(p, ',')) {
          fail(p, "expected comma or closing delimiter");
        } else if (frame->object) {
          read_key(p, frame);
        }
        break;
      }
      result = frame->container.type == ZX_VOID ? flush_object(p, frame->start)
                                                : frame->container;
      free(frame->slots);
      depth--;
    }
    if (!depth) {
      break;
    }
  }
  while (depth) {
    free(frames[--depth].slots);
  }
  if (frames != local) {
    free(frames);
  }
  return p->error ? zx_void() : result;
}

static ZiranJsonHostResult read_numbers(ZxRuntime *r, ZxValue input, int finite) {
  if (input.type != ZX_STRING) {
    return (ZiranJsonHostResult){zx_void(), "expected text", 0};
  }
  Parser p = {.runtime = r,
              .text = input.heap->text,
              .length = input.heap->length,
              .finite_numbers = finite};
  ZxValue result = parse_value(&p);
  skip(&p);
  if (!p.error && p.at != p.length) {
    fail(&p, "unexpected trailing input");
  }
  return (ZiranJsonHostResult){p.error ? zx_void() : result, p.error, p.at};
}

ZiranJsonHostResult ziran_json_host_read(ZxRuntime *r, ZxValue input) {
  return read_numbers(r, input, 1);
}

ZiranJsonHostResult ziran_json_host_read_binary64(ZxRuntime *r, ZxValue input) {
  return read_numbers(r, input, 0);
}

typedef struct {
  uint16_t *text;
  size_t length, capacity;
  uint16_t local[256];
  ZiranJsonHostNumberFormat number_format;
  void *number_context;
} Writer;

static void reserve(Writer *w, size_t extra) {
  if (extra > SIZE_MAX / sizeof *w->text - w->length) {
    zx_error("JSON size overflow");
  }
  size_t needed = w->length + extra;
  if (needed > w->capacity) {
    size_t capacity = w->capacity * 2;
    if (capacity < needed || capacity > SIZE_MAX / sizeof *w->text) {
      capacity = needed;
    }
    int local = w->text == w->local;
    uint16_t *grown = realloc(local ? NULL : w->text, capacity * sizeof *w->text);
    if (!grown) {
      zx_error("out of memory");
    }
    if (local) {
      memcpy(grown, w->local, w->length * sizeof *grown);
    }
    w->text = grown;
    w->capacity = capacity;
  }
}

static void put(Writer *w, unsigned c) {
  if (w->length == w->capacity) {
    reserve(w, 1);
  }
  w->text[w->length++] = (uint16_t)c;
}

static void ascii(Writer *w, const char *text) {
  while (*text) {
    put(w, (unsigned char)*text++);
  }
}

static void quoted(Writer *w, ZxValue value) {
  static const char hex[] = "0123456789abcdef";
  const uint16_t *text = value.heap->text;
  size_t length = value.heap->length;
  put(w, '"');
  /* Copy while scanning. Nested JSON otherwise issues a separate memcpy for
   * every short run between escaped quotes. */
  reserve(w, length);
  for (size_t i = 0; i < length;) {
#ifdef JSON_SSE2
    if (length - i >= 8 && (text[i] & 0xf800) != 0xd800) {
      unsigned count = plain_prefix(text + i, w->text + w->length, 1);
      i += count;
      w->length += count;
      if (count == 8) {
        continue;
      }
    }
#endif
    unsigned c = text[i++];
    if (c >= 32 && c != '"' && c != '\\') {
      if (c < 0xd800 || c > 0xdfff) {
        w->text[w->length++] = (uint16_t)c;
        continue;
      }
      if (c <= 0xdbff && i < length && text[i] >= 0xdc00 && text[i] <= 0xdfff) {
        w->text[w->length++] = (uint16_t)c;
        w->text[w->length++] = text[i++];
        continue;
      }
    }
    /* Even a six-unit escape must leave room for the remaining input. */
    if (w->capacity - w->length < length - i + 6) {
      reserve(w, length - i + 6);
    }
    w->text[w->length++] = '\\';
    switch (c) {
    case '"':
    case '\\':
      w->text[w->length++] = (uint16_t)c;
      break;
    case '\b':
      w->text[w->length++] = 'b';
      break;
    case '\f':
      w->text[w->length++] = 'f';
      break;
    case '\n':
      w->text[w->length++] = 'n';
      break;
    case '\r':
      w->text[w->length++] = 'r';
      break;
    case '\t':
      w->text[w->length++] = 't';
      break;
    default:
      w->text[w->length++] = 'u';
      for (int shift = 12; shift >= 0; shift -= 4) {
        w->text[w->length++] = hex[(c >> shift) & 15];
      }
    }
  }
  put(w, '"');
}

/* Shortest digits that read back as the same number, spelled as JSON writers of
 * most languages do: an exponent only from 1e21 up and below 1e-6. The text does
 * not depend on the locale. Negative zero stays negative. */
static int number_text(Writer *w, double value) {
  if (w->number_format) {
    char text[128];
    size_t length = w->number_format(w->number_context, value, text, sizeof text);
    if (!length || length >= sizeof text) {
      return 0;
    }
    uint16_t units[128];
    for (size_t i = 0; i < length; i++) {
      units[i] = (unsigned char)text[i];
    }
    Parser check = {.text = units, .length = length, .finite_numbers = 1};
    ZxValue decoded = number(&check);
    if (check.error || check.at != length || decoded.number != value ||
        !!signbit(decoded.number) != !!signbit(value)) {
      return 0;
    }
    reserve(w, length);
    memcpy(w->text + w->length, units, length * sizeof *units);
    w->length += length;
    return 1;
  }
  if (signbit(value)) {
    put(w, '-');
  }
  if (value == 0) {
    put(w, '0');
    return 1;
  }
  /* Every integer in the safe range has its own exact decimal spelling,
   * with no exponent. Emit it directly, including internal and trailing zeroes. */
  double magnitude = fabs(value);
  if (magnitude < 0x1p53 && (double)(uint64_t)magnitude == magnitude) {
    uint64_t n = (uint64_t)magnitude;
    uint16_t digits[16];
    size_t at = 16;
    do {
      digits[--at] = (uint16_t)('0' + n % 10);
      n /= 10;
    } while (n);
    reserve(w, 16 - at);
    memcpy(w->text + w->length, digits + at, (16 - at) * sizeof *digits);
    w->length += 16 - at;
    return 1;
  }
  char digits[18];
  int point;
  int count = ziran_shortest_digits(fabs(value), digits, &point);
  int scientific = point > 21 || point <= -6;
  int whole = scientific ? 1 : point;
  if (whole <= 0) {
    ascii(w, "0.");
    for (int i = whole; i < 0; i++) {
      put(w, '0');
    }
  }
  for (int i = 0; i < count || i < whole; i++) {
    if (i == whole && i) {
      put(w, '.');
    }
    put(w, i < count ? (unsigned char)digits[i] : '0');
  }
  if (scientific) {
    int exponent = abs(point - 1);
    put(w, 'e');
    put(w, point > 0 ? '+' : '-');
    if (exponent >= 100) {
      put(w, (uint16_t)('0' + exponent / 100));
    }
    if (exponent >= 10) {
      put(w, (uint16_t)('0' + exponent / 10 % 10));
    }
    put(w, (uint16_t)('0' + exponent % 10));
  }
  return 1;
}

typedef struct {
  ZxValue container;
  size_t next;
} WriteFrame;

ZiranJsonHostResult
ziran_json_host_write_number_format(ZxRuntime *r, ZxValue input,
                                    ZiranJsonHostNumberFormat format, void *context) {
  Writer w;
  w.text = w.local;
  w.length = 0;
  w.capacity = sizeof w.local / sizeof *w.local;
  w.number_format = format;
  w.number_context = context;
  WriteFrame frames[JSON_DEPTH_LIMIT + 1];
  size_t depth = 0;
  const char *error = NULL;
  ZxValue value = input;
  for (;;) {
    if (value.type == ZX_ARRAY || value.type == ZX_OBJECT) {
      if (depth == sizeof frames / sizeof *frames) {
        error = json_depth_error;
        break;
      }
      for (size_t i = 0; i < depth; i++) {
        if (frames[i].container.heap == value.heap) {
          error = "cyclic JSON data";
          break;
        }
      }
      if (error) {
        break;
      }
      if (value.heap->length && depth == JSON_DEPTH_LIMIT) {
        error = json_depth_error;
        break;
      }
      put(&w, value.type == ZX_OBJECT ? '{' : '[');
      if (!value.heap->length) {
        put(&w, value.type == ZX_OBJECT ? '}' : ']');
      } else {
        frames[depth++] = (WriteFrame){value, 0};
      }
    } else if (value.type == ZX_STRING) {
      quoted(&w, value);
    } else if (value.type == ZX_NUMBER && isfinite(value.number)) {
      if (!number_text(&w, value.number)) {
        error = "number formatter did not produce one RFC 8259 number";
        break;
      }
    } else if (value.type == ZX_BOOLEAN) {
      ascii(&w, value.number ? "true" : "false");
    } else if (value.type == ZX_NULL) {
      ascii(&w, "null");
    } else {
      error = "value has no RFC 8259 data representation";
      break;
    }
    int next = 0;
    while (depth) {
      WriteFrame *frame = &frames[depth - 1];
      ZxValue container = frame->container;
      if (frame->next == container.heap->length) {
        put(&w, container.type == ZX_OBJECT ? '}' : ']');
        depth--;
        continue;
      }
      size_t index = frame->next++;
      if (index) {
        put(&w, ',');
      }
      if (container.type == ZX_OBJECT) {
        ZxValue key = container.heap->keys[index];
        if (key.type != ZX_STRING) {
          error = "JSON data member names must be text";
          break;
        }
        quoted(&w, key);
        put(&w, ':');
      }
      value = container.heap->items[index];
      next = 1;
      break;
    }
    if (error || !next) {
      break;
    }
  }
  ZxValue result = error ? zx_void() : zx_string(r, w.text, w.length);
  if (w.text != w.local) {
    free(w.text);
  }
  return (ZiranJsonHostResult){result, error, 0};
}

ZiranJsonHostResult ziran_json_host_write(ZxRuntime *r, ZxValue input) {
  return ziran_json_host_write_number_format(r, input, NULL, NULL);
}
