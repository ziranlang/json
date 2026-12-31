#ifndef ZIRAN_JSON_POINTER_H
#define ZIRAN_JSON_POINTER_H
#include <stddef.h>

/* RFC 6901 string form, after any URI fragment decoding. Start at offset 0.
 * Return 1 for a decoded token, 0 at the root/end and -1 for invalid syntax.
 * Tokens borrow the mutable input. Keep scanning through the end before using
 * a prefix as a valid reference. Input must already be encoded text. */
static inline int zx_json_pointer_next(unsigned char *text, size_t length, size_t *at,
                                       size_t *start, size_t *size) {
  size_t i = *at;
  if (i == length) {
    return 0;
  }
  if (i > length || text[i] != '/') {
    return -1;
  }
  size_t first = ++i;
  size_t out = first;
  while (i < length && text[i] != '/') {
    unsigned char c = text[i++];
    if (c == '~') {
      if (i == length || (text[i] != '0' && text[i] != '1')) {
        return -1;
      }
      c = text[i++] == '0' ? '~' : '/';
    }
    text[out++] = c;
  }
  *start = first;
  *size = out - first;
  *at = i;
  return 1;
}
#endif
