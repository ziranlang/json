#!/bin/sh
# From the SDK root, stream only the current runner and two benchmark images.
set -eu
alpha=/mnt/storage/Projects/harmony/harmony/scripts/alpha-check
bench=modules/json/benchmarks
# Keep the executable artifacts in a private temporary directory for this job.
tar -cf - build/ziran-run build/zx-modules.so -C "$TMPDIR" "$1" "$2" | "$alpha" sh -ec '
  work=$(mktemp -d)
  trap '\''rm -rf -- "$work"'\'' EXIT
  cd "$work"
  tar -xf -
  python3 -c "$1" "$2" "$3" --input-type=module -e "$4"
' sh "$(cat "$bench/compare.py")" "$1" "$2" "$(cat "$bench/scale.mjs")"
