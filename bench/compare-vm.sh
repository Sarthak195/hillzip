#!/bin/bash
# Runs ON the bench VM, while it is otherwise idle. Serial head-to-head timing of
# hz (built from a track tree) against one competitor, interleaved file by file:
# compress 3 runs and decompress 5 runs each, fastest kept (same cputime wrapper).
# usage: bash compare-vm.sh <track_tree_with_Makefile> <corpus_dir> <xz-9e|brotli-11>
# Held-out corpus is root-only: run with sudo for /srv/ho/all.
set -uo pipefail
T=$1; CORPUS=$2; COMP=$3; CT=/opt/hzbench/cputime; X=/opt/base/bin
case $COMP in
  xz-9e)     CC="$X/xz -9e -T1 -c";     DC="$X/xz -d -T1 -c" ;;
  brotli-11) CC="$X/brotli -q 11 -c";   DC="$X/brotli -d -c" ;;
  *) echo "unknown competitor $COMP" >&2; exit 2 ;;
esac
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
(cd "$T" && make -s clean >/dev/null && make -s) >&2 || exit 1
cp "$T/build/hz" "$W/hz"
for f in $(ls -1S "$CORPUS"/*); do
  for who in hz "$COMP"; do
    if [ "$who" = hz ]; then c="$W/hz c"; d="$W/hz d"; else c=$CC; d=$DC; fi
    read -r ct _ ce < <($CT "$f" "$W/z" 3 1e9 3600 $c)
    read -r dt _ de < <($CT "$W/z" "$W/o" 5 1e9 3600 $d)
    ok=false; [ "$ce" = 0 ] && [ "$de" = 0 ] && cmp -s "$f" "$W/o" && ok=true
    jq -cn --arg who "$who" --arg n "$(basename "$f")" --argjson in "$(stat -c %s "$f")" \
      --argjson out "$(stat -c %s "$W/z")" --argjson c "${ct:--1}" --argjson d "${dt:--1}" --argjson ok "$ok" \
      '{who:$who, file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok}'
  done
done
