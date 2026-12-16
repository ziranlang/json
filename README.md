# JSON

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
TS surface; a later shared extraction can replace the two implementations
without changing either caller contract.
