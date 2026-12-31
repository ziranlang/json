# Changelog

## Unreleased

- Decode JSON Pointer tokens and reject malformed references, including invalid escapes after a valid prefix.

- Read unescaped Unicode fields directly from the JSON input without an intermediate copy.
- Preserve the encoded prefix when reading long strings containing NUL or lone surrogates.
- Reduce portable JSON parsing overhead with number callbacks and source retention.
- Read arrays of compact objects, integer arrays and repeated escaped strings faster and avoid recounting long prefixes on syntax errors.
- Skip redundant checks when decoding small plain documents in bulk in the portable reader and write safe integers directly in the host serializer.
- Parse short decimals and wide objects faster in the native JSON reader.
- Reject custom number spellings that change the value or the sign of zero.
