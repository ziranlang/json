# Portable JSON grammar diagnostics

Requests 2.32.3 needs the first JSON grammar error and its original location.
The raw-member reader needs the same grammar validation before retaining spans.
Both now use `scan.h`; language-specific messages and indexing remain outside it.

Reviewed local sources: `json.c`'s existing bounded scanner and raw-member reader,
the runtime's `src/zx/json.c` parser and `modules/python/json_strings.c`'s Python
string error mapping. The module is BSD-3-Clause. The existing portable scanner
fits ZX strings without a host dependency, preserves duplicates and original
spellings, and needs only bounded nesting storage. The runtime parser is tied to
native runtime heaps; host JSON.parse errors differ between browser engines.
The Python string adapter owns Python semantics and is not a neutral owner.

Upstream research on 2026-12-16:

- [Requests 2.32.3 Response.json](https://github.com/psf/requests/blob/v2.32.3/src/requests/models.py)
  (Apache-2.0) wraps the selected JSON decoder's message, document and position.
- [CPython 3.13.5 `_json.c`](https://github.com/python/cpython/blob/v3.13.5/Modules/_json.c)
  and [decoder.py](https://github.com/python/cpython/blob/v3.13.5/Lib/json/decoder.py)
  (PSF) specify error timing, trailing-comma distinctions, Unicode escapes and
  codepoint positions. Its C parser depends on Python objects/refcounts, so it
  cannot serve as the portable shared primitive.
- [jsmn header](https://github.com/zserge/jsmn/blob/master/jsmn.h), reviewed master
  on that date (MIT), uses caller-owned token storage and byte offsets. Its
  primitive scanner tokenizes without validating the full number/literal grammar;
  its coarse invalid/partial errors do not meet this contract. No code imported.
- [yyjson API](https://ibireme.github.io/yyjson/doc/doxygen/html/api.html) and
  [license](https://github.com/ibireme/yyjson/blob/master/LICENSE) (MIT), reviewed
  documentation 0.13.0, provide a larger allocated UTF-8 document API. Converting
  ZX UTF-16 strings and managing a second value representation adds cost here.
  No code imported and no claim of building yyjson for ZX is made.

Decision: extend the existing local scanner with neutral codes and UTF-16
offsets, then reuse it in the raw-member consumer and Requests. No upstream
implementation was copied. The public validator accepts strict JSON grammar,
retains the existing 512 pending nonempty-container limit, permits literal lone
surrogates as the previous reader did, and allocates no parsed values. NaN,
Infinity, custom hooks, nonstrict strings and arbitrary-precision numbers are
separate decoder policies, not newly claimed behavior.

Local verification on 2026-12-16:

- Managed command `031cfb257c69a79f3154dba16ff5e1f7936b` passes all six
  diagnostics and all six raw-member clients. They exercise grammar codes,
  astral UTF-16 offsets, multiline errors, literal/escaped Unicode, duplicate
  fields, number spelling and nesting boundaries. The initial packed callback
  exposed byte offsets on Lua; explicit `zxv_to_string` at the public boundary
  now decodes UTF-8 once, using the existing shared conversion contract.
- The same command compares 23 Requests malformed documents and two Unicode
  exception constructors with pinned CPython, on Linux ZX and the identical
  image in Chromium's JavaScript interpreter. Requests owns the codepoint,
  line/column, message, exception type and argument mapping.
- Managed command `3df4f450ecf20c33ee1a899d99e737fe4647` passes the six existing
  merge and six patch clients, formatting and generated-binding checks, then
  builds and verifies all four staged package entries. Its capture identifies
  local package/toolchain edits; no package publication was requested.

These are local checks, not CI, full JSON decoder conformance, or browser
verification of every frontend. Native raw-span compatibility providers remain
separate from the portable scanner and retain their existing contract.
