#include "../host.h"
#include "zx/heap.h"
#include "zx/builtin_ids.h"
#include <assert.h>
#include <math.h>
#include <fenv.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static unsigned calls;

static ZxValue callback(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  calls++;
  return zx_number(123);
}

static ZxValue read_text(ZxRuntime *r, const char *text) {
  ZiranJsonHostResult result = ziran_json_host_read(r, zx_utf8(r, text));
  assert(!result.error);
  return result.value;
}

static void same_number(ZxRuntime *r, double number) {
  ZiranJsonHostResult written = ziran_json_host_write(r, zx_number(number));
  assert(!written.error);
  ZiranJsonHostResult read = ziran_json_host_read(r, written.value);
  assert(!read.error && read.value.type == ZX_NUMBER);
  uint64_t expected, actual;
  memcpy(&expected, &number, sizeof expected);
  memcpy(&actual, &read.value.number, sizeof actual);
  assert(expected == actual);
}

static void spelled(ZxRuntime *r, double number, const char *text) {
  ZiranJsonHostResult written = ziran_json_host_write(r, zx_number(number));
  assert(!written.error && zx_same_value(written.value, zx_utf8(r, text)));
}

static size_t fixture_number(void *context, double number, char *text,
                             size_t capacity) {
  assert(number == 1000 || number == 0);
  const char *spelling = context;
  size_t length = strlen(spelling);
  if (length >= capacity) {
    return capacity;
  }
  memcpy(text, spelling, length);
  return length;
}

int main(void) {
  ZxRuntime r = {0};
  ZiranJsonHostResult wide =
      ziran_json_host_read_binary64(&r, zx_utf8(&r, "[1e400,-1e400,-0,1e-4000]"));
  assert(!wide.error && wide.value.type == ZX_ARRAY && wide.value.heap->length == 4);
  ZxValue *numbers = wide.value.heap->items;
  assert(isinf(numbers[0].number) && !signbit(numbers[0].number));
  assert(isinf(numbers[1].number) && signbit(numbers[1].number));
  assert(numbers[2].number == 0 && signbit(numbers[2].number));
  assert(numbers[3].number == 0 && !signbit(numbers[3].number));
  assert(ziran_json_host_read(&r, zx_utf8(&r, "[1e400]")).error);
  const char *bad_wide[] = {"Infinity", "-Infinity", "NaN", "1e400x", "[1e400,]"};
  for (size_t i = 0; i < sizeof bad_wide / sizeof *bad_wide; i++) {
    assert(ziran_json_host_read_binary64(&r, zx_utf8(&r, bad_wide[i])).error);
  }
  ZiranJsonHostResult formatted = ziran_json_host_write_number_format(
      &r, zx_number(1000), fixture_number, "1000.0");
  assert(!formatted.error && formatted.value.heap->length == 6);
  assert(read_text(&r, "1000.0").number == 1000);
  assert(ziran_json_host_read(&r, formatted.value).value.number == 1000);

  const struct {
    double number;
    const char *text;
  } spellings[] = {
      {42, "42"},
      {120, "120"},
      {0.5, "0.5"},
      {-1.25, "-1.25"},
      {0, "0"},
      {-0.0, "-0"},
      {1e20, "100000000000000000000"},
      {1e21, "1e+21"},
      {1.5e300, "1.5e+300"},
      {1e-6, "0.000001"},
      {1e-7, "1e-7"},
      {-1.25e-10, "-1.25e-10"},
      {5e-324, "5e-324"},
      {9007199254740992.0, "9007199254740992"},
      {123456.789, "123456.789"},
      {0.1 + 0.2, "0.30000000000000004"},
  };

  for (size_t i = 0; i < sizeof spellings / sizeof *spellings; i++) {
    spelled(&r, spellings[i].number, spellings[i].text);
  }
  const char *bad_format[] = {"",   "NaN", "1 0", " 1",  "1 ",    "1,0",
                              "01", "+1",  "1e",  "999", "1e400", "-1000"};
  for (size_t i = 0; i < sizeof bad_format / sizeof *bad_format; i++) {
    formatted = ziran_json_host_write_number_format(&r, zx_number(1000), fixture_number,
                                                    (void *)bad_format[i]);
    assert(formatted.error && formatted.value.type == ZX_VOID);
  }
  assert(ziran_json_host_write_number_format(&r, zx_number(-0.0), fixture_number, "0")
             .error);
  assert(
      !ziran_json_host_write_number_format(&r, zx_number(-0.0), fixture_number, "-0.0")
           .error);
#ifdef FE_UPWARD
  int saved = fegetround();
  assert(fesetround(FE_UPWARD) == 0);
  assert(read_text(&r, "0.3").number == 0.3);
  assert(fesetround(saved) == 0);
#endif
  char oversized[129];
  memset(oversized, '1', sizeof oversized - 1);
  oversized[sizeof oversized - 1] = 0;
  assert(ziran_json_host_write_number_format(&r, zx_number(1000), fixture_number,
                                             oversized)
             .error);
  ZxValue data = read_text(&r, "{\"a\":1,\"nested\":[true,false,null,\"a\\u0000b\"],"
                               "\"__proto__\":4,\"a\":2,\"constructor\":5}");
  assert(data.type == ZX_OBJECT && data.heap->length == 4);
  assert(data.heap->items[0].number == 2);
  assert(data.heap->items[2].number == 4);
  assert(data.heap->items[3].number == 5);
  assert(data.heap->data == NULL);
  ZxValue nested = data.heap->items[1];
  assert(nested.type == ZX_ARRAY && nested.heap->length == 4);
  assert(nested.heap->items[3].heap->length == 3);
  assert(nested.heap->items[3].heap->text[1] == 0);
  ZiranJsonHostResult encoded = ziran_json_host_write(&r, data);
  assert(!encoded.error);
  assert(!ziran_json_host_read(&r, encoded.value).error);

  /* Cross the reader's small-object staging limit, then replace duplicates. */
  char large[4096];
  size_t at = 0;
  large[at++] = '{';
  for (int i = 0; i < 150; i++) {
    at += (size_t)snprintf(large + at, sizeof large - at, "%s\"k%d\":%d", i ? "," : "",
                           i, i);
  }
  at += (size_t)snprintf(large + at, sizeof large - at, ",\"k1\":-1,\"k149\":-149}");
  data = read_text(&r, large);
  assert(data.heap->length == 150 && data.heap->data == NULL);
  assert(data.heap->items[1].number == -1);
  assert(data.heap->items[149].number == -149);

  large[at - 1] = 0;
  assert(ziran_json_host_read(&r, zx_utf8(&r, large)).error);
  const char *invalid[] = {"",          " ",   "[1,]",     "{\"a\":}", "01",
                           "1.",        "1e",  "1e+",      "-",        "true false",
                           "\"\\u12\"", "NaN", "Infinity", "1e400",    "\"a\nb\""};
  for (size_t i = 0; i < sizeof invalid / sizeof *invalid; i++) {
    ZiranJsonHostResult bad = ziran_json_host_read(&r, zx_utf8(&r, invalid[i]));
    assert(bad.error && bad.value.type == ZX_VOID);
    assert(bad.offset <= strlen(invalid[i]));
  }
  assert(ziran_json_host_read(&r, zx_number(1)).error);
  uint16_t trailing_nul[] = {'0', 0};
  assert(ziran_json_host_read(&r, zx_string(&r, trailing_nul, 2)).error);
  const uint16_t units[] = {0xd800, 'x', 0xd83d, 0xde00, 0xdc00, 0};
  encoded = ziran_json_host_write(&r, zx_string(&r, units, 6));
  assert(!encoded.error);
  data = ziran_json_host_read(&r, encoded.value).value;
  assert(data.heap->length == 6 && !memcmp(data.heap->text, units, sizeof units));

  /* Raw storage traversal must not dispatch callable names or substitute
   * JavaScript's omission/null rules for unsupported values. */
  ZxValue fn = zx_native_closure(&r, callback, NULL, 0);
  ZxValue key = zx_utf8(&r, "toJSON");
  data = zx_object(&r, &key, &fn, 1);
  assert(ziran_json_host_write(&r, data).error && calls == 0);
  ZxValue accessor = zx_object(&r, NULL, NULL, 0);
  ZxValue descriptor_key = zx_utf8(&r, "get");
  ZxValue descriptor = zx_object(&r, &descriptor_key, &fn, 1);
  ZxValue define_args[] = {accessor, zx_utf8(&r, "field"), descriptor};
  assert(zx_truth(
      zx_call(&r, zx_builtin(&r, ZX_BUILTIN_PROPERTY_DEFINE), define_args, 3)));
  assert(ziran_json_host_write(&r, accessor).error && calls == 0);
  data.heap->items[0] = data;
  assert(ziran_json_host_write(&r, data).error);
  data = zx_array(&r, &fn, 1);
  assert(ziran_json_host_write(&r, data).error && calls == 0);
  data.heap->items[0] = zx_void();
  assert(ziran_json_host_write(&r, data).error);
  assert(ziran_json_host_write(&r, zx_void()).error);
  assert(ziran_json_host_write(&r, zx_number(NAN)).error);
  assert(ziran_json_host_write(&r, zx_number(INFINITY)).error);
  key = zx_number(1);
  ZxValue item = zx_number(2);
  assert(ziran_json_host_write(&r, zx_object(&r, &key, &item, 1)).error);

  double edges[] = {0,         -0.0,
                    1,         -1,
                    1e-6,      1e21,
                    0x1p-1074, 0x1.fffffffffffffp1023,
                    0x1p-1022, 9007199254740991.0};
  for (size_t i = 0; i < sizeof edges / sizeof *edges; i++) {
    same_number(&r, edges[i]);
  }
  uint64_t bits = 123456789;
  for (unsigned i = 0; i < 20000; i++) {
    bits = bits * UINT64_C(6364136223846793005) + 1;
    double number;
    memcpy(&number, &bits, sizeof number);
    if (isfinite(number)) {
      same_number(&r, number);
    }
    if (!(i % 128)) {
      zx_collect(&r);
    }
  }
  char deep[1028];
  memset(deep, '[', 512);
  deep[512] = '0';
  memset(deep + 513, ']', 512);
  deep[1025] = 0;
  data = read_text(&r, deep);
  assert(!ziran_json_host_write(&r, data).error);
  memmove(deep + 1, deep, 1026);
  deep[0] = '[';
  deep[1026] = ']';
  deep[1027] = 0;
  assert(ziran_json_host_read(&r, zx_utf8(&r, deep)).error);
  item = zx_number(0);
  for (unsigned i = 0; i < 513; i++) {
    item = zx_array(&r, &item, 1);
  }
  assert(ziran_json_host_write(&r, item).error);
  zx_dispose(&r);
  puts("Raw JSON host codec: grammar, storage, callbacks, cycles, depth, 20000 "
       "binary64 round trips passed");
  return 0;
}
