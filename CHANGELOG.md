# Changelog

## Unreleased

- Read numeric arrays and escapes faster and avoid recounting long prefixes on syntax errors.
- Decode plain documents in bulk in the portable reader and write safe integers directly in the host serializer.
- Parse short decimals and wide objects faster in the native JSON reader.
- Reject custom number spellings that change the value or the sign of zero.
