#!/bin/bash
# Runs ON the bench VM. Measures the competitors exactly like the trusted scorer
# measures hz: same cputime wrapper, stdin/stdout, single thread, compress =
# fastest of up to 3 runs, decompress = fastest of up to 5 runs.
# usage: bash bench/baselines-vm.sh <corpus_dir> [jobs=4] [codec regex, e.g. 'xz-9e|brotli-11']  -> JSON lines on stdout
set -uo pipefail
CORPUS=$1; JOBS=${2:-4}; CT=/opt/hzbench/cputime; X=/opt/base/bin
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
cat >"$W/codecs" <<EOC
gzip-9|/usr/bin/gzip -9 -c|/usr/bin/gzip -d -c
brotli-11|$X/brotli -q 11 -c|$X/brotli -d -c
zstd-19|$X/zstd -19 --single-thread -q -c|$X/zstd -d -q -c
zstd-22|$X/zstd --ultra -22 --single-thread -q -c|$X/zstd -d -q -c
xz-9e|$X/xz -9e -T1 -c|$X/xz -d -T1 -c
EOC
[ -n "${3:-}" ] && { grep -E "^(${3})\|" "$W/codecs" > "$W/c2"; mv "$W/c2" "$W/codecs"; }
run() { # "name|ccmd|dcmd<TAB>file"
  IFS=$'\t' read -r l f <<<"$1"; IFS='|' read -r name cc dc <<<"$l"; o="$W/$name.$(basename "$f")"
  read -r c _ ce < <($CT "$f" "$o.z" 3 0.5 3600 $cc)
  read -r d _ de < <($CT "$o.z" "$o.out" 5 1.0 3600 $dc)
  ok=false; [ "$ce" = 0 ] && [ "$de" = 0 ] && cmp -s "$f" "$o.out" && ok=true
  jq -cn --arg codec "$name" --arg n "$(basename "$f")" --argjson in "$(stat -c %s "$f")" \
    --argjson out "$(stat -c %s "$o.z")" --argjson c "${c:--1}" --argjson d "${d:--1}" --argjson ok "$ok" \
    '{codec:$codec, file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok}'
  rm -f "$o.z" "$o.out"
}
export -f run; export W CT
while read -r line; do for f in "$CORPUS"/*; do printf '%s\t%s\n' "$line" "$f"; done; done <"$W/codecs" |
  xargs -P "$JOBS" -d '\n' -I{} bash -c 'run "$1"' _ {}
