/* One JSON document per line, preloaded before timing. */
#include "../host.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void) {
  struct timespec t;
#ifdef JSON_WRITE
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
#else
  clock_gettime(CLOCK_MONOTONIC, &t);
#endif
  return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(void) {
  char *line = NULL;
  size_t capacity = 0;
  while (getline(&line, &capacity, stdin) > 0) {
    ZxRuntime source = {0};
    line[strcspn(line, "\n")] = 0;
    ZxValue text = zx_utf8(&source, line);
#ifdef JSON_WRITE
    int count = text.heap->length < 1024 ? 10000 : 32;
    ZiranJsonHostResult input = ziran_json_host_read(&source, text);
    assert(!input.error);
#else
    int count = text.heap->length < 1024 ? 2000 : 8;
#endif
    for (int trial = -1; trial < 5; trial++) {
      ZxRuntime r = {0};
      ZiranJsonHostResult parsed;
      double start = now();
      for (int i = 0; i < count; i++) {
#ifdef JSON_WRITE
        parsed = ziran_json_host_write(&r, input.value);
#else
        parsed = ziran_json_host_read(&r, text);
#endif
        assert(!parsed.error);
      }
      double elapsed = now() - start;
      if (trial >= 0) {
        fprintf(stderr, " %.0f", elapsed * 1e9 / count);
      }
      if (trial == 4) {
        fprintf(stderr, " ns/op, %zu runtime bytes/op\n", r.allocation_bytes / count);
#ifdef JSON_WRITE
        ZiranJsonHostResult out = parsed;
#else
        ZiranJsonHostResult out = ziran_json_host_write(&r, parsed.value);
#endif
        assert(!out.error);
        for (size_t i = 0; i < out.value.heap->length; i++) {
          assert(out.value.heap->text[i] < 128);
          putchar(out.value.heap->text[i]);
        }
        putchar('\n');
      }
      zx_dispose(&r);
    }
    zx_dispose(&source);
  }
  free(line);
}
