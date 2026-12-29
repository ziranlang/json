# Native JSON read measurements

Run from the SDK root with `build/libzx.a` present. Compile the same harness
against each revision of `host.c` and its pinned math dependency. Keep the
runtime, compiler, input and flags fixed. The generator emits four ASCII
fixtures in table order. `read.c` measures only `ziran_json_host_read` on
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
names because the host retains storage order. This does not measure portable
ZX parsing, language adapters, serialization speed or adversarial hash chains.
