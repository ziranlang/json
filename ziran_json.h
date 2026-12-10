#ifndef ZIRAN_JSON_H
#define ZIRAN_JSON_H

#include "zx/runtime.h"

/* Raw spans retain duplicate members and literal field-name spellings.
 * Call span_end once to validate an enclosing document before reading fields.
 * Bounded numbers retain the released decimal arithmetic and exponent cap. */
size_t zx_json_skip_space(const ZxHeap *, size_t);
int zx_json_span_end(const ZxHeap *, size_t, size_t *end, unsigned depth_limit,
                     int bounded_numbers);
int zx_json_number_at(const ZxHeap *, size_t, double *value, size_t *end);
size_t zx_json_field_at(const ZxHeap *, size_t, const char *literal_name);
int zx_json_array_count(const ZxHeap *, size_t);
size_t zx_json_element_at(const ZxHeap *, size_t, size_t index);

/* Decode an original byte-oriented JSON string into caller-owned storage.
 * Literal units must fit a byte; escapes use the core JSON/UTF-8 conversion.
 * The capacity includes a reserved terminator. Embedded NULs retain their size.
 * UTF-8 validity is a separate caller policy. */
int zx_json_string_bytes(ZxRuntime *, const ZxHeap *, size_t, unsigned char *,
                         size_t capacity, size_t *length);

#endif
