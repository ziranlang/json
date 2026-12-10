# JSON

The JSON module implements object copying, merging, merge patches and ordered
raw object members in C. Its TypeScript entries declare typed native interfaces.
The same native descriptor builds for Linux, Android and WebAssembly.

`objectMembers` retains duplicate members, their order and exact value spellings.
Its names are decoded JSON strings; `memberText` selects the first matching name.

The public C interface in `ziran_json.h` supports protocols that must inspect
source spans without replacing duplicate fields or normalizing number spellings.
Validate the enclosing value with `zx_json_span_end` before reading its fields.
It returns the first position after the value; callers decide whether trailing
whitespace or other bytes are allowed. The scanner uses a bounded explicit stack.

Callers supply their nesting limit and choose whether to enforce bounded finite
decimal arithmetic with an exponent of at most 308. Ordinary `objectMembers`
retains its existing JSON syntax and nesting policy. Literal-name field lookup
compares the source spelling, so an escaped name is distinct from its unescaped
spelling. Array helpers retain source order.

`zx_json_string_bytes` implements the byte-oriented string contract used by
released protocols: literal units must fit a byte, escaped Unicode is encoded
as UTF-8, and lone surrogates become the replacement character. The caller owns
the output buffer and supplies its capacity, including a reserved terminator.
Embedded NULs retain their length. UTF-8 validation remains an explicit caller
policy; this API does not reinterpret literal bytes as Unicode code points.
