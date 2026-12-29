/* Read source/expected pairs from reference.mjs. A blank expectation means
 * rejection. JSON strings in the corpus escape line terminators. */
#include "../host.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
  char *src = NULL, *want = NULL;
  size_t a = 0, b = 0, cases = 0;
  while (getline(&src, &a, stdin) > 0) {
    ZxRuntime r = {0};
    assert(getline(&want, &b, stdin) > 0);
    src[strlen(src) - 1] = 0;
    want[strlen(want) - 1] = 0;
    ZiranJsonHostResult read = ziran_json_host_read(&r, zx_utf8(&r, src));
    int ok = read.error && !*want;
    if (!read.error && *want) {
      ZiranJsonHostResult out = ziran_json_host_write(&r, read.value);
      ok = !out.error && zx_same_value(out.value, zx_utf8(&r, want));
    }
    if (!ok) {
      fprintf(stderr, "Mismatch at case %zu: %.100s\n", cases + 1, src);
      return 1;
    }
    zx_dispose(&r);
    cases++;
  }
  free(src);
  free(want);
  assert(cases > 0);
  printf("%zu Node JSON reference cases passed\n", cases);
}
