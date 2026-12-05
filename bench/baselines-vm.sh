#!/bin/bash
# Runs ON the bench VM. Measures standard compressors at max settings with the
# same method as score-vm.sh (CLI, stdin/stdout, single thread, user+sys CPU).
# usage: bash bench/baselines-vm.sh <corpus_dir> [jobs]  -> JSON lines on stdout
set -uo pipefail
CORPUS=$1; JOBS=${2:-1}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
# name | compress cmd | decompress cmd
cat >"$W/codecs" <<'EOF'
gzip-9|gzip -9 -c|gzip -d -c
brotli-11|brotli -q 11 -c|brotli -d -c
brotli-11-w24|brotli -q 11 -w 24 -c|brotli -d -c
zstd-19|zstd -19 -T1 -q -c|zstd -d -q -c
zstd-22|zstd --ultra -22 -T1 -q -c|zstd -d -q -c
xz-9e|xz -9e -T1 -c|xz -d -c
EOF
run() { # codec_line file
  IFS='|' read -r name c d <<<"$1"; f=$2; o="$W/$name.$(basename "$f")"
  ct=$( { /usr/bin/time -f "%U %S" bash -c "$c" <"$f" >"$o.z"; } 2>&1 >/dev/null | tail -1)
  dt=$( { /usr/bin/time -f "%U %S" bash -c "$d" <"$o.z" >"$o.out"; } 2>&1 >/dev/null | tail -1)
  ok=false; cmp -s "$f" "$o.out" && ok=true
  jq -cn --arg codec "$name" --arg n "$(basename "$f")" --argjson in "$(stat -c %s "$f")" \
    --argjson out "$(stat -c %s "$o.z")" --argjson c "$(echo "$ct" | awk '{print $1+$2}')" \
    --argjson d "$(echo "$dt" | awk '{print $1+$2}')" --argjson ok "$ok" \
    '{codec:$codec, file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok}'
  rm -f "$o.z" "$o.out"
}
export -f run; export W
while read -r line; do for f in "$CORPUS"/*; do printf '%s\t%s\n' "$line" "$f"; done; done <"$W/codecs" |
  xargs -P "$JOBS" -d '\n' -I{} bash -c 'IFS=$'"'"'\t'"'"' read -r l f <<<"$1"; run "$l" "$f"' _ {}
