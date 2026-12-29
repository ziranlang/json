# Native JSON read measurements

Run from the SDK root with `build/libzx.a` present. Compile the same harness
against each revision of `host.c` and its pinned math dependency. Keep the
runtime, compiler, input and flags fixed. The generator emits four ASCII
fixtures in table order followed by the three writer cases. `read.c` measures only `ziran_json_host_read` on
predecoded UTF-16 with `CLOCK_MONOTONIC`. Each batch starts with a fresh
runtime and retains its results until disposal. One warmup precedes five
measured batches of 2,000 reads for small inputs or eight for large inputs.
The last result is serialized outside timing for byte comparison.

```sh
python3 modules/json/benchmarks/inputs.py > "$TMPDIR/inputs"
cc -O3 -std=gnu11 -Isrc modules/json/benchmarks/read.c modules/json/host.c src/zx/context.c build/libzx.a -lm -o "$TMPDIR/read"
"$TMPDIR/read" < "$TMPDIR/inputs" > "$TMPDIR/out"
node -e 'for(const line of require("fs").readFileSync(0,"utf8").trim().split("\n"))console.log(JSON.stringify(JSON.parse(line)))' < "$TMPDIR/inputs" > "$TMPDIR/ref"
cmp "$TMPDIR/out" "$TMPDIR/ref"
```

Local x86-64 Linux, GCC 14.2, Node 22.24.0. Median nanoseconds per read
against `e08032c`, baseline batch series followed by candidate. Both outputs
matched each other and Node. Short runs on a shared host can vary.

| Input | Bytes | Before | After | Speedup | Runtime bytes/read, both |
|---|---:|---:|---:|---:|---:|
| Weather record | 117 | 7,112 | 402 | 17.7× | 1,171 |
| 512 weather records | 61,280 | 2,921,987 | 193,341 | 15.1× | 472,593 |
| 4,096 distinct fields | 68,523 | 18,630,088 | 276,844 | 67.3× | 557,881 |
| Integer and string record | 55 | 254 | 233 | 1.09× | 954 |

The runtime counter is `allocation_bytes` divided by batch size. It excludes
stack and temporary C allocations. The decimal scratch buffer removes four
malloc/free pairs per weather record and 2,048 per array. The wide object
adds six successive temporary tables of 256 through 8,192 `size_t` slots,
freeing each before growing, for a peak of 64 KiB on this host. These temporary
counts follow from the fixture shapes and allocation sites. They are not RSS.

## Reference checks

```sh
python3 tests/runtime/json_host.py
cc -O1 -g -fsanitize=address,undefined -std=gnu11 -Isrc modules/json/tests/reference.c modules/json/host.c src/zx/context.c build/libzx.a -lm -o "$TMPDIR/reference"
node modules/json/tests/reference.mjs | "$TMPDIR/reference"
```

The generated pairs check grammar, UTF-16, numeric boundaries, nested key
replacement and error cleanup against Node. The host's finite-number and
signed-zero rules are applied explicitly. Cases avoid integer-index object
names because the host retains storage order. This first run did not measure portable
ZX parsing, language adapters, serialization speed or adversarial hash chains.

## Writer and portable reader follow-up

Against `edbe5b6`, run the two versions in before/after/after/before order.
Each run has one warmup and five measured batches. The figures below are
medians over the ten batches per version. The shared machine had substantial
scheduling and clock variation. Small differences should be treated as noise.

For host serialization add `-DJSON_WRITE` to the C command above. The writer
uses thread CPU time, with 10,000 small or 32 large writes per batch. Input
parsing and output checks are outside timing. Every fixture matched Node and
the original writer byte for byte. The final column is the unchanged runtime
allocation counter per operation. The new writer also reserves 512 bytes on
the stack and avoids a temporary heap buffer for up to 256 UTF-16 units.

| Host write | Before ns | After ns | Speedup | Runtime bytes |
|---|---:|---:|---:|---:|
| Weather | 409.5 | 360.5 | 1.14× | 312 |
| 512 weather records | 178756 | 145497 | 1.23× | 122422 |
| 4096 fields | 158491.5 | 102685 | 1.54× | 137112 |
| Small integer/string | 235.5 | 134.5 | 1.75× | 184 |
| Microsecond timestamp event | 919.5 | 83.5 | 11.0× | 200 |
| 512 timestamp events | 327238 | 39109.5 | 8.37× | 62312 |
| Nested escapes | 154.5 | 119.5 | 1.29× | 216 |

The portable benchmark runs the compiled ZX image on Linux. It measures
monotonic elapsed time inside the program for 4,000 small or 24 large reads
per batch including the success and offset checks. Compare the three JSON
output lines across versions. Compilation, startup and serialization are
outside timing. No portable heap counter was instrumented.

```sh
./ziran build modules/json/benchmarks/portable.ts -o "$TMPDIR/portable.zx"
./ziran run "$TMPDIR/portable.zx"
./ziran build modules/json/tests/portable.ts -o "$TMPDIR/check.zx"
./ziran run "$TMPDIR/check.zx" > "$TMPDIR/cases"
node modules/json/tests/portable.mjs < "$TMPDIR/cases"
```

| Portable read | Before µs | After µs | Speedup |
|---|---:|---:|---:|
| Small integer/string | 6.75 | 4.375 | 1.54× |
| Nested escapes | 10.875 | 5 | 2.18× |
| 256 small records | 1020.8 | 833.3 | 1.23× |

The large array retains the streaming reader. Its timing difference cannot
be attributed to the small-document optimization. All three serialized
outputs matched. The separate Node test checks values and rejection, while
`validate` checks diagnostic codes and UTF-16 offsets. Depth, callbacks and
nested signed zero and overflow are asserted in the image.

## Large portable documents

Against `a34ca91` on Linux x86-64, the web interpreter profile showed
554,697 bytecode reads just to calculate the late error offset. The reader
now counts from the nearer end for Unicode and uses the byte offset for
ASCII. Compact integer arrays avoid repeated container dispatch. Number
callbacks keep the original token spelling and see the valid prefix even
when a fraction or exponent is incomplete. Consecutive escapes skip empty
copy operations.

| Document | Native before µs | Native after µs | Web bytecode reads before | After |
|---|---:|---:|---:|---:|
| 2,688 integers | 1292 | 583 | 887830 | 300088 |
| 256 nested records | 1750 | 1708 | 786659 | 785230 |
| 192 mixed records | 2542 | 2167 | 1070743 | 925344 |
| 192 escaped records | 2417 | 1875 | 1001294 | 921775 |
| Late trailing comma | 3667 | 2042 | 1623935 | 923741 |
| 128 mixed records with number callbacks | 4417 | 4625 | 819238 | 702896 |

Run from the SDK root. Build `large.ts` and `profile.ts` once per revision
with `./ziran build modules/json/benchmarks/large.ts -o "$TMPDIR/before.zx"`
and the corresponding profile and after names. Use Node 22 with reviver source support.

```sh
python3 modules/json/benchmarks/compare.py "$TMPDIR/before.zx" "$TMPDIR/after.zx"
node_modules/.bin/esbuild modules/json/benchmarks/profile.mjs --bundle --platform=node --format=esm --target=es2022 --loader:.wasm=binary --outfile="$TMPDIR/count.mjs"
node "$TMPDIR/count.mjs" "$TMPDIR/profile-after.zx" | node modules/json/benchmarks/check.mjs
```

Native results are median wall time per parse over ten batches of 12,
with one warmup batch per process and fixture, ordered before/after/after/before.
Timing includes offset accumulation and excludes fixture construction and
serialization. Whole-process peak RSS was 16,460 and 17,032 KiB before,
17,032 KiB both times after. All six output rows matched byte for byte
across revisions on each runtime and passed the Node reference checks.
The invalid offset is checked against the known comma fixture position.
Web counts use instrumented code access during one read including marker
overhead. They are independent of native wall time.

The shared host was busy and the SDK compiler was rebuilt between image
builds. Both images used the same native runner. Small differences are
inconclusive, including the 4.7% slower callback median. The callback case
streams tokens from a complete string. Chunked transport and retained
source records were not measured. None of these portable cases reached 10×.

## Chunk assembly and adapter source retention

The JSON reader accepts one complete string. `transport.ts` times joining
31-UTF-16-unit chunks of the escaped document and parsing the result. This
includes assembly but excludes splitting, networking and UTF-8 decoding.
There is no incremental feed API. The other cases use the same 128 mixed
records, either preserving a source tree through the C adapter, converting
numbers to original spellings with a callback, or doing both.

Build `modules/json/benchmarks/transport.ts` before and after as above, then run

```sh
python3 modules/json/benchmarks/compare.py "$TMPDIR/tr0.zx" "$TMPDIR/tr2.zx" modules/json/benchmarks/transport.mjs
```

Use `transport-profile.ts` with `count.mjs` for the separate web profile.
The baseline spent 53,504 bytecode accesses rescanning source spans with
retention and 66,816 in property definitions with both options. The reader
now reuses the number spelling and checks inherited fields after callbacks
so ordinary keys can be assigned directly to the value and source maps.

| Linux native runner, median µs/read | bf4b69b | After | Speedup |
|---|---:|---:|---:|
| Assemble chunks and parse | 1125 | 1167 | 0.96× |
| Retain source tree | 2042 | 1500 | 1.36× |
| Number callback | 1375 | 917 | 1.50× |
| Retain and call back | 2500 | 1542 | 1.62× |

Same alternating process order and batch sizes as above. Peak RSS was
15,416 and 15,672 KiB before and 15,672 KiB in both after runs. The chunk
case uses neither option. Its difference is half a millisecond per batch
on a shared host with a millisecond timer. All four rows matched byte for
byte. Node 22 reviver contexts supplied the independent source tree,
including raw spelling. The serialized comparison normalizes signed zero.

Web bytecode reads before and after were 922090 → 944755 for chunks,
828805 → 805006 for retention, 704961 → 728311 for callbacks and
858483 → 815401 for both. These counts exclude runtime allocation costs.
Web output rows were identical across revisions. Build `tests/retained.ts`
and pipe its output to `node modules/json/benchmarks/transport.mjs` for
272 focused comparisons. These include every split point of ten strings,
duplicate and inherited names, escapes and trailing commas. The image also
asserts signed zero, reentrancy and setter behavior before it exits.

## Physical Alpha reader scaling

From the SDK root build `modules/json/benchmarks/scale.ts` into `$TMPDIR/sc0.zx`
and `$TMPDIR/sc1.zx` at the two revisions. Run `sh modules/json/benchmarks/alpha.sh sc0.zx sc1.zx`
through desktop_run. Only the current Linux runner, provider and benchmark
images go to the temporary job directory. Node checks all eight output rows
and the harness checks byte equality across all four processes. Same ABBA
medians as above with 1,200 joins per join-only batch to resolve short times.

| Alpha native µs | 3c1dd81 | Prefix reuse |
|---|---:|---:|
| Join 31-unit pieces | 7.50 | 7.92 |
| Escaped records preassembled | 2250 | 2250 |
| Join and parse | 2208 | 2250 |
| 512 distinct escaped records | 3458 | 3417 |
| 192 mixed records | 1958 | 1917 |
| 576 mixed records | 5833 | 5667 |
| Raw NUL after 19,200 ASCII characters | 2583 | 417 |
| Lone surrogate at the same position | 3750 | 1500 |

Peak RSS reached 15,888 KiB on both sides. The SDK compiler was rebuilt
between builds during other frontend work. Timings use the same runner.
A same-image control had 2250 vs 2333 µs for join and parse. The earlier
small regression is within that spread. NUL and lone surrogates previously
triggered a scalar conversion of the entire document. The remaining cost
depends on the suffix after the first NUL or possible replacement.

An independent ABBA comparison against `fa32db5` measured bounded reuse of
short escaped strings within one read and table-based Unicode escape decoding.
The eight slots compare original bytes through the closing quote. Only
successful strings up to 64 bytes including that quote are retained.

| Alpha native µs | fa32db5 | With string reuse |
|---|---:|---:|
| Join only | 7.50 | 8.33 |
| Escaped preassembled | 2250 | 1000 |
| Join and parse | 2208 | 1000 |
| Distinct escaped | 3417 | 3250 |
| Mixed | 1917 | 1917 |
| Triple mixed | 5667 | 5750 |
| NUL | 333 | 333 |
| Lone surrogate | 1500 | 1542 |

Peak RSS reached 15,904 KiB on each side. The web profile of the joined
fixture went from 944,755 bytecode reads at `3c1dd81` to 561,509. The larger
gain depends on value repetition. The distinct case includes varied log text
and IDs to expose the cost of misses. All eight outputs matched. The Go
stdlib `programs/json.go` fixture also matched `go run` byte for byte.

## Distinct record strings on physical Alpha

Against `592ba91`, the long Unicode web profile spent 383,619 of 444,982
bytecode reads copying string bytes. The shared reader now scans through
UTF-8 bytes until a quote, escape or control, decoding unescaped spans
directly. After an escape, ordinary spans use bulk copies. The long case
fell to 382,593 total bytecode reads. A discarded eight-byte scan used fewer
instructions but slowed Alpha's long case from 1083 to 1333 µs.

Build `modules/json/benchmarks/distinct.ts` at each revision as `di0.zx` and
`di3.zx` under `$TMPDIR`. Run `sh modules/json/benchmarks/alpha.sh di0.zx di3.zx`
and then reverse the arguments. Use `distinct-profile.ts` with the web
profiler above. All titles and bodies vary by row. Unicode text combines
Japanese, Arabic, Latin accents and emoji. Mixed records include escapes,
nested coordinates, decimals and booleans. The small fixture uses the
separate plain tree reader.

| Alpha µs/read | ABBA before → after | BAAB before → after | Web bytecode reads before → after |
|---|---:|---:|---:|
| ASCII, 160 rows | 833 → 792 | 792 → 750 | 468703 → 448317 |
| Unicode, 160 | 1333 → 1125 | 1333 → 1167 | 619330 → 538430 |
| Long Unicode, 24 | 1083 → 1000 | 1083 → 1000 | 444982 → 382593 |
| Escaped, 256 | 1750 → 1667 | 1667 → 1750 | 801844 → 794533 |
| Mixed, 128 | 2083 → 2083 | 2083 → 2083 | 898418 → 856987 |
| Small mixed, 3 | 37.5 → 37.5 | 37.5 → 37.5 | 17855 → 17855 |

Each column uses ten timed batches per image, five per process after a
warmup batch, 12 reads per batch or 240 for small. Wall time includes
reading and summing offsets. Output checking and fixture creation are
outside timing. The escaped case reversed by one millisecond per batch
(5% slower in BAAB). Peak process RSS was identical across revisions in
each comparison, 15,544 then 15,648 KiB. Node checked all six documents.
Serialized output matched byte for byte before and after on both runtimes.
The mixed profile still spends 490,815 of 856,987 bytecode reads in the
main parser loop. Instruction counts do not measure web wall time.

### Compact objects, integer arrays and string scanning

Matched against `69cb06d` on Alpha. Run the distinct harness above in both
orders. Each process now also reports the mean of its five adjacent batches
to reduce rounding. The last column pools those four process means per image
(240 parses per large input and 4,800 small). The middle columns retain the
per-order medians in µs, before → after. Identical runner and inputs within
each comparison. Output rows matched byte for byte and passed Node.

| Fixture | ABBA | BAAB | Mean µs before → after |
|---|---:|---:|---:|
| ASCII | 750 → 667 | 833 → 667 | 792 → 688 |
| Unicode | 1083 → 1000 | 1167 → 1000 | 1129 → 996 |
| Long Unicode | 1000 → 833 | 1000 → 833 | 979 → 863 |
| Escaped | 1667 → 1500 | 1708 → 1500 | 1692 → 1479 |
| Mixed | 2083 → 1708 | 2167 → 1750 | 2163 → 1717 |
| Small mixed | 37.50 → 37.50 | 37.50 → 35.42 | 36.88 → 36.25 |

The streaming reader uses a 64 KiB byte-pair table initialized on first
string scan, outside warmed timings. Whole-process peak RSS reached 15,520
KiB for both images in ABBA and 15,604 KiB for both in BAAB. This measurement
cannot resolve the table's storage cost. Compact keys include the closing
quote and colon in two word comparisons. Complete integer arrays avoid a
frame after the depth check. Web bytecode reads fell from 382,593 to 186,807
for long Unicode and 856,987 to 562,705 for mixed. Small inputs still use
the separate tree reader and showed no consistent improvement.

### Small tree decoder

The small path now writes headers directly and skips whitespace helpers
and capacity checks when the current byte and available room permit it.
With the same ABBA and BAAB procedure against `69cb06d`, small mixed input
fell from 33.75 to 28.75 µs on average, 33.33 to 29.17 µs by median in
both orders. Web bytecode reads fell from 17,855 to 16,299. Native peak RSS
matched at 15,660 and 15,584 KiB respectively. In this repeat the larger
Unicode case averaged 1033 → 942 µs (8.9% reduction), long Unicode 971 → 850,
and mixed 1879 → 1579. The large inputs use the preceding streaming change.

### Adjacent objects and combined results

For compact adjacent objects the streaming reader now appends the completed
object to its parent array and reuses the frame for the next sibling. Hooks
and retained records keep their existing traversal.

On physical Alpha, compare `distinct.ts` images built at `69cb06d` (di0.zx)
and with all three changes (di7.zx) in `$TMPDIR`. From the SDK root run
`sh modules/json/benchmarks/alpha.sh di0.zx di7.zx` and repeat with the
arguments reversed. Both orders used the same Linux runner. Each process
warmed up once and timed five batches of 12 reads (240 for small mixed)
with a monotonic millisecond clock, including offset accumulation. Input
construction and output checks were outside the timer. Means combine four
processes per version. Medians show each order separately, all in µs/read.

| Input | Mean | Time saved | ABBA median | BAAB median |
| --- | ---: | ---: | ---: | ---: |
| ASCII | 683.33 → 525.00 | 23.2% | 667 → 500 | 667 → 500 |
| Unicode | 1041.67 → 854.17 | 18.0% | 1000 → 833 | 1083 → 833 |
| Long Unicode | 958.33 → 795.83 | 17.0% | 917 → 833 | 1000 → 750 |
| Escaped | 1416.67 → 1016.67 | 28.2% | 1417 → 1000 | 1417 → 1000 |
| Mixed | 1875.00 → 1433.33 | 23.6% | 1875 → 1417 | 1833 → 1500 |
| Small mixed | 34.375 → 29.167 | 15.2% | 33.33 → 29.17 | 33.33 → 29.17 |

Mean time fell by over 10% in each order on every fixture. The long Unicode
ABBA median fell by only 9.1%. Maximum process RSS matched across versions
at 15,676 KiB in ABBA and 15,712 KiB in BAAB. Cold table initialization is
excluded. Full outputs matched Node and were byte-identical across versions
on native and web. Web timing was not measured in this comparison.
