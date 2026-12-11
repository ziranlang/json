# JSON

The JSON module implements object checks, copying, merging, merge patches and
ordered raw object members in C that compiles into ZX. The TypeScript entries
declare typed interfaces and `json.c.d.ts` provides editor declarations for
the C imports.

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
