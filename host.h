#ifndef ZIRAN_JSON_HOST_H
#define ZIRAN_JSON_HOST_H
#include "zx/runtime.h"

/* Raw RFC 8259 host data only. Input strings use counted UTF-16 units; callers
 * decode protocol UTF-8 before reading. Objects preserve storage order and last
 * duplicate values. Numbers use finite binary64, preserving negative zero.
 * Writing reads raw slots and never invokes accessors, callbacks, language
 * conversions or prototype lookup. Unsupported values and cycles are errors.
 * An error leaves value undefined; offset counts UTF-16 units for read errors.
 * The caller owns diagnostics and failure handling. Allocation failures use
 * the runtime's allocator failure contract. */
typedef struct {
  ZxValue value;
  const char *error;
  size_t offset;
} ZiranJsonHostResult;

/* A protocol may select its number spelling through this scalar formatter.
 * Return the byte count without a terminator, or zero on failure. The output
 * must fit capacity and contain exactly one RFC 8259 number representing the
 * input. No replacement text is used on failure. */
typedef size_t (*ZiranJsonHostNumberFormat)(void *context, double number, char *text,
                                            size_t capacity);

ZiranJsonHostResult ziran_json_host_write_number_format(ZxRuntime *, ZxValue data,
                                                        ZiranJsonHostNumberFormat,
                                                        void *context);

ZiranJsonHostResult ziran_json_host_read(ZxRuntime *, ZxValue text);
/* The same raw reader with full IEEE 754 conversion: valid decimal overflow
 * produces signed infinity. Bare Infinity and NaN remain invalid RFC tokens. */
ZiranJsonHostResult ziran_json_host_read_binary64(ZxRuntime *, ZxValue text);
ZiranJsonHostResult ziran_json_host_write(ZxRuntime *, ZxValue data);
#endif
