# Portable JSON grammar diagnostics

## Pointer tokens

A schema walker needs the first two reference tokens and a document viewer
needs the full path. Both must reject an invalid suffix and retain empty keys.
The BSD-3-Clause JSON module already supplies length-aware conversions in
`bytes.h`. Merge patch implements RFC 7396 and has no path tokenizer.
[json-c 0.18](https://github.com/json-c/json-c/blob/json-c-0.18-20240915/json_pointer.c)
(MIT) resolves NUL-terminated paths against json_object. `jsonptr` 0.7.1
(MIT or Apache-2.0) needs Rust. Use the syntax of [RFC 6901](https://www.rfc-editor.org/rfc/rfc6901.html)
directly in a C99 iterator with constant extra storage and no tree dependency.
Only the value adapter collects an array. No third-party implementation was copied.

## Optional source records

The JavaScript adapter needs primitive spellings and the last parsed member's
record after duplicate keys. Reuse the existing bounded reader and UTF-16 span
builder; retain an optional parallel record tree during the same traversal.
The earlier upstream/license review below still applies. No parser or external
implementation is copied, and no reviver policy enters the shared reader.
The default option remains disabled. SDK `tests/zx-image/js_json_adapter.py`
compares the consuming adapter on native and web with Node, including source
contexts, duplicate keys, mutations, escapes and callback ordering.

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

## Reader and callback extension (research before implementation)

Requests currently discards all `Response.json` arguments. Rechecked the tagged
Requests 2.32.3 `models.py`, CPython 3.13.5 `Lib/json/decoder.py` and
`Modules/_json.c`: number callbacks receive original spellings, object-pair
callbacks retain duplicates and precede object hooks, and callbacks on a valid
prefix can run before a later grammar error. The same PSF/Apache licensing
assessment applies; the Python object dependencies still prevent direct C99
reuse. The earlier jsmn/yyjson MIT review remains applicable: a second UTF-8
DOM or weaker grammar does not improve this existing UTF-16 primitive.

Reuse `scan.h`'s grammar helpers/diagnostics and `json.c`'s rope-backed string
decoding. Extract the latter once for both raw-member and value readers.
Provide a neutral reader with bounded explicit frames, raw-number and ordered
member callbacks, configurable literal spellings and raw-control acceptance.
Its defaults stay strict. It must process callbacks during parsing rather
than validating the whole document first. Requests keeps Python keywords,
callback defaults, tuple/dict conversion, exception mapping and nonfinite
policy. No source is imported from an external implementation.

Coordination grants this module, Requests, new typed entry, six clients, API
docs and both pins to the Requests/NumPy task. The coordinator owns generic
compiler/value boundary changes: existing JSON-result conversion loses Map,
tuple and custom class results, and C99 currently lacks a public Map factory.
Those behaviors require their own verification; reader success alone does not
establish complete Requests callback semantics or arbitrary-precision numbers.

Reader verification on 2026-12-16:

- Managed `a68ad3f9f09d26957d58639460e4876334a9` passes the reader's six
  frontend clients after correcting reserved object keys. The reader now
  defines enumerable own data properties, so `__proto__` does not invoke
  an inherited setter. Assertions retain duplicate-key replacement and
  ordinary `constructor` and `$type` members. This is a reader fix; no
  runtime property-assignment semantics were changed.
- Managed `995a6dc97d14c514b823c2cc88c5372b78ad` passes all 30 cells for
  `json`, `members`, `patch`, `diagnostics` and the new `reader`, across C99,
  TypeScript, JavaScript, Lua, Python and Java. Evidence is
  `/tmp/ziran-json-reader-throws/results.json`. New reader assertions cover
  raw integer/float spellings before rounding, duplicate ordered pairs,
  nested and empty objects, literal and escaped astral text, lone-surrogate
  UTF-16 length, strict/default grammar, opt-in controls and literal extensions,
  callback effects before later invalid input, thrown number/object/literal
  callbacks, and the 512/513 pending-container boundaries.
- The same command builds `examples/core/json.ts` and compares that exact image
  on Linux ZX and Chromium. It reports the trailing-comma offset, merges the
  valid settings object and retains a 21-digit identifier as raw number text.
  This is one TypeScript image on both hosts, not browser evidence for all six
  frontends. Generated binding checks pass.
- Initial reader evidence `/tmp/ziran-json-reader-second` retained two failed
  clients: the Lua test used its UTF-8 byte-length operator for a UTF-16 claim,
  and Java's compiler accepted only zero/one callback parameters. The test now
  reads the generic value's length property. The coordinator fixed Java
  multiargument lambdas and verified independent JDK/Linux/Chromium fixtures;
  no JSON algorithm was moved into a binding or compiler.

These remain local source checks, not CI, arbitrary-precision default numbers,
unbounded nesting, complete Requests decoder semantics or package publication.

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

## Raw host data codec

The native runtime JSON parser/writer was reviewed again for the runtime-neutral
extraction. Reuse its strict UTF-16 grammar, bounded iterative container traversal,
string escape decoder, key cache and known-text SIMD scanning in `host.c`. Remove
reviver/source-record handling, raw JSON branding, JavaScript exception selection,
toJSON/replacer dispatch, getter-aware reads, enumeration rules and conversion.
The existing BSD-3-Clause implementation stays in its owning JSON module. No
external source is imported; the upstream assessments above remain applicable.

The host adapter uses counted runtime strings and raw record/array slots. It
returns value/error/offset rather than selecting a source-language error class.
Callers decode protocol bytes and choose diagnostics and failure behavior.
Duplicate names retain their first storage position and final value. Finite
binary64 numbers round through the existing value-free math decimal/digit cores;
scientific notation avoids host locale and source-language formatting thresholds.
Unsupported values, nonfinite numbers, non-text member names, cycles and excessive
nesting return errors rather than omission, conversion or callback execution.
`tests/host.c` exercises storage and callback isolation, grammar/error boundaries,
large records, counted strings, nesting limits and binary64 round trips. This
host adapter is separate from the portable JavaScript compatibility API, whose
native and web consumers execute the same C99 ZX bodies.

## Native decimal and wide-record parsing

Reuse the BSD-licensed Ziran math decimal core and the runtime's existing
immutable string hash. Short decimal conversion uses exact binary64 operands
under nearest-even rounding. Other inputs retain the exact integer conversion.
A temporary index belongs to each spilled object because runtime property
assignment can invoke inherited setters and treat `__proto__` specially.
No external code or new library dependency is involved.
