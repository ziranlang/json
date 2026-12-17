#ifndef ZIRAN_JSON_LEX_H
#define ZIRAN_JSON_LEX_H

#include <stddef.h>
#include <stdint.h>

/* RFC 8259 lexical rules on UTF-16 code units, shared by the native JSON
 * readers. Callers keep their own values, messages and error positions. */

static inline int ziran_json_space(unsigned code) {
  return code == ' ' || code == '\n' || code == '\r' || code == '\t';
}

static inline int ziran_json_digit(unsigned code) {
  return code >= '0' && code <= '9';
}

/* The value of a hexadecimal digit, or -1. */
static inline int ziran_json_hex(unsigned code) {
  if (code >= '0' && code <= '9') {
    return (int)(code - '0');
  }
  code |= 32;
  return code >= 'a' && code <= 'f' ? (int)(code - 'a' + 10) : -1;
}

/* The unit that a single-character escape "\c" denotes, or 0 when c begins no
 * such escape. A "\u" escape is decoded by the caller. */
static inline unsigned ziran_json_escape(unsigned code) {
  switch (code) {
  case '"':
  case '\\':
  case '/':
    return code;
  case 'b':
    return '\b';
  case 'f':
    return '\f';
  case 'n':
    return '\n';
  case 'r':
    return '\r';
  case 't':
    return '\t';
  default:
    return 0;
  }
}

typedef enum {
  ZIRAN_JSON_NUMBER_OK,
  ZIRAN_JSON_NUMBER_INTEGER,
  ZIRAN_JSON_NUMBER_FRACTION,
  ZIRAN_JSON_NUMBER_EXPONENT
} ZiranJsonNumber;

/* Scans "-? int frac? exp?" from *at. A leading zero ends the integer part.
 * On success *at follows the number and *integer_end follows its integer
 * digits; on failure *at stops at the unit that lacked a required digit. */
static inline ZiranJsonNumber ziran_json_number(const uint16_t *text, size_t length,
                                                size_t *at, size_t *integer_end) {
  size_t i = *at;
  if (i < length && text[i] == '-') {
    i++;
  }
  if (i < length && text[i] == '0') {
    i++;
  } else if (i < length && ziran_json_digit(text[i])) {
    while (i < length && ziran_json_digit(text[i])) {
      i++;
    }
  } else {
    *at = i;
    return ZIRAN_JSON_NUMBER_INTEGER;
  }
  *integer_end = i;
  if (i < length && text[i] == '.') {
    i++;
    if (i == length || !ziran_json_digit(text[i])) {
      *at = i;
      return ZIRAN_JSON_NUMBER_FRACTION;
    }
    while (i < length && ziran_json_digit(text[i])) {
      i++;
    }
  }
  if (i < length && (text[i] == 'e' || text[i] == 'E')) {
    i++;
    if (i < length && (text[i] == '+' || text[i] == '-')) {
      i++;
    }
    if (i == length || !ziran_json_digit(text[i])) {
      *at = i;
      return ZIRAN_JSON_NUMBER_EXPONENT;
    }
    while (i < length && ziran_json_digit(text[i])) {
      i++;
    }
  }
  *at = i;
  return ZIRAN_JSON_NUMBER_OK;
}
#endif
