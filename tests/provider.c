#include "../ziran_json.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void zx_json_register(ZxRuntime *, void *);

static int text_is(ZxValue value, const uint16_t *units, size_t length) {
  return value.type == ZX_STRING && value.heap->length == length &&
         !memcmp(value.heap->text, units, length * sizeof *units);
}

int main(void) {
  ZxRuntime r = {0};
  zx_json_register(&r, NULL);
  ZxValue members = zx_native(&r, zx_utf8(&r, "json.objectMembers"));
  ZxValue input =
      zx_utf8(&r, "{\"a\\u0000b\":1e400,\"\\ud800\":false,\"a\\u0000b\":2}");
  ZxValue list = zx_call(&r, members, &input, 1);
  assert(list.type == ZX_ARRAY && list.heap->length == 3);
  uint16_t first[] = {'a', 0, 'b'}, lone[] = {0xd800};
  ZxValue name = zx_utf8(&r, "name"), text = zx_utf8(&r, "text");
  assert(text_is(zx_get(&r, list.heap->items[0], name), first, 3));
  assert(text_is(zx_get(&r, list.heap->items[1], name), lone, 1));
  assert(text_is(zx_get(&r, list.heap->items[2], name), first, 3));
  uint16_t exponent[] = {'1', 'e', '4', '0', '0'};
  assert(text_is(zx_get(&r, list.heap->items[0], text), exponent, 5));
  ZxValue select[] = {list, zx_string(&r, first, 3)};
  assert(text_is(zx_call(&r, zx_native(&r, zx_utf8(&r, "json.memberText")), select, 2),
                 exponent, 5));

  unsigned char bytes[32];
  size_t length;
  input = zx_utf8(&r, "\"a\\u0000b\\ud83d\\ude00\"");
  assert(zx_json_string_bytes(&r, input.heap, 0, bytes, sizeof bytes, &length));
  const unsigned char expected[] = {'a', 0, 'b', 0xf0, 0x9f, 0x98, 0x80};
  assert(length == sizeof expected && !memcmp(bytes, expected, length));
  assert(!zx_json_string_bytes(&r, input.heap, 0, bytes, 3, &length));
  input = zx_utf8(&r, "\"\\q\"");
  assert(!zx_json_string_bytes(&r, input.heap, 0, bytes, sizeof bytes, &length));
  zx_dispose(&r);
  puts("Native JSON provider: raw spans, duplicate names and decoded bytes passed");
  return 0;
}
