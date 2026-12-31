# JSON

`pointerTokens(text)` in `diagnostics.c` decodes RFC 6901 string references.
The root returns `ok` with no tokens. `/` selects an empty key. A missing initial
slash or invalid escape returns `ok` false with no tokens. Decode URI fragments
before calling. Native callers can iterate in place with `pointer.h`.

The C99 reader has optional `retain_source` records for language adapters.
When enabled, `ZxJsonRead.record` holds `[value, original primitive source]` or
`[value, child records by decoded key]`. Repeated object keys replace the child
record as they replace the value. Default reads retain no source tree. The reader
does not invoke revivers or choose language-specific context/error behavior.

The JSON module implements object checks, copying, merging, merge patches and
ordered raw object members in C that compiles into ZX. The TypeScript entries
declare typed interfaces and `json.c.d.ts` provides editor declarations for
the C imports.

The `diagnostics` entry exports `validate(text)`. It returns
`{ok, code, offset}` without constructing a parsed value. `offset` counts UTF-16
units in the original string; on success it is the document length. Codes are
`ok`, `value`, `key`, `colon`, `comma`, `trailing-object-comma`,
`trailing-array-comma`, `extra`, `string-end`, `control`, `escape`,
`unicode-escape` and `depth`. Invalid grammar returns a diagnostic; a nonstring
argument throws. Number spelling is validated without rounding or imposing an
exponent bound. Only JSON whitespace is accepted. NaN/Infinity are rejected.
Literal UTF-16 lone surrogates are retained, matching `objectMembers`.

The shared C99 `scan.h` interface returns the same codes as `ZxJsonCode` and the
offset in `ZxJsonDiagnostic`. It is reused by `objectMembers` and Requests, where
the adapter converts offsets into Python codepoint positions and owns error
messages. The scanner uses 512 pending nonempty-container frames; an innermost
empty container needs no additional frame. It does not allocate parsed values.

The `reader` entry exports `read(text, options?)`, returning
`{ok, code, offset, value}` with the same diagnostics. Read `value` only when
`ok` is true. Defaults accept strict JSON, decode strings without a UTF-8 round
trip, convert numbers to ZX doubles and keep the last duplicate object value.
`onNumber(text, integer)` can retain exact number spelling or construct another
value before rounding. `onObject(pairs)` receives ordered `[name, value]` pairs,
including duplicates, after nested values have been read. Its return replaces
the object. Callbacks run during parsing, including on valid prefixes of a
later-invalid document, and thrown values propagate unchanged.

`allowControls` permits literal control characters inside strings. `literals`
adds exact custom spellings; `onLiteral(text)` converts them, otherwise their
spelling is the value. These extensions are opt-in and do not alter `validate`
or `objectMembers`. All offsets and spellings use original UTF-16 units. The
reader shares the scanner's 512 pending nonempty-container limit and uses an
explicit stack. The portable C99 interfaces are `reader.h` and `strings.h`.

`objectMembers` retains duplicate members, their order and exact value
spellings. Its names are decoded JSON strings; `memberText` selects the first
matching name. String escapes decode exactly like the core JSON reader: each
`\uXXXX` escape yields one UTF-16 unit, so surrogate pairs arrive as their
original two units and lone surrogates stay untouched.

`copyObject` shallow-copies a record, `mergeObject` keeps null values and only
merges branches that exist in both inputs, and `mergePatch` applies RFC 7396
with null removal and whole-array replacement. Nesting deeper than 512 throws.

The raw-span C interface in `ziran_json.h` remains as the native compatibility
provider used by C consumers such as Mesh. It is independent of the portable
TS surface. `lex.h` holds the RFC 8259 lexical rules on UTF-16 code units:
whitespace, digits, hexadecimal digits, single-character escapes and the number
grammar with a distinct status for a missing integer, fraction or exponent
digit. Both native readers, this provider and the JavaScript compatibility
adapter use it and keep their own values, messages and error positions.

`host.h` exposes the native raw-data boundary as `ziran_json_host_read` and
`ziran_json_host_write`. Both return `{value, error, offset}`; an absent error
means success. Read offsets count UTF-16 units. The caller decodes UTF-8 and
handles failures. Records preserve raw storage order and the last value for
duplicate names. Numbers must fit finite binary64. The explicit
`ziran_json_host_read_binary64` reader instead converts valid decimal overflow
to signed infinity, using the same parser and numeric core; bare Infinity and
NaN remain invalid JSON. Writing reads raw slots,
never getters or callbacks; unsupported values and cycles fail explicitly.
This interface supplies host configuration and protocol handling without
implementing any language's JSON standard library in the runner.

`ziran_json_host_write_number_format` accepts an explicit scalar formatter for
protocols that require an exact number spelling. The formatter receives the
number and a bounded byte buffer; its output must be one complete RFC number
representing that input. Invalid or oversized output fails without substitution.
The ordinary writer spells numbers as `JSON.stringify` does, for example `42`,
`0.5` and `1e+21`, and keeps the sign of negative zero (`-0`).

The native provider decodes raw member names and escaped byte strings through
this codec. Its raw-span APIs still retain number spellings independently of
binary64 conversion, including values outside the host codec's finite range.
