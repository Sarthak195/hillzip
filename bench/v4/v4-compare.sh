#!/bin/bash
# Runs ON the bench VM while it is otherwise idle. Serial head-to-head of several codecs, interleaved file by file, same
# cputime wrapper (user+sys CPU time of the whole process, stdin to stdout) for every codec; every output is compared
# byte for byte with its input.
# v4-compare.sh: bench/x/x-compare.sh plus paca v4 (d49c133) at any level 1..10 as pv4-N (PACAV4=<binary>).
# usage: bash v4-compare.sh <corpus_dir> <codec>...
#   codec: hz-<name>=<track_tree_with_Makefile> | xz-9e | brotli-11 | zstd-19 | paca-<1..9> (PACA=, the 7253b5b build)
#          | pv4-<1..10> (PACAV4=). Run counts from RC/RD (default 3/5).
set -uo pipefail
CORPUS=$1; shift; CT=/opt/hzbench/cputime; X=/opt/base/bin
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
declare -A C D; ORDER=()
for spec in "$@"; do
  case $spec in
    hz-*=*) who=${spec%%=*}; tree=${spec#*=}
            (cd "$tree" && make -s clean >/dev/null && make -s) >&2 || exit 1
            cp "$tree/build/hz" "$W/$who"; C[$who]="$W/$who c"; D[$who]="$W/$who d" ;;
    xz-9e)      who=$spec; C[$who]="$X/xz -9e -T1 -c";   D[$who]="$X/xz -d -T1 -c" ;;
    brotli-11)  who=$spec; C[$who]="$X/brotli -q 11 -c"; D[$who]="$X/brotli -d -c" ;;
    zstd-19)    who=$spec; C[$who]="$X/zstd -19 -q -c";  D[$who]="$X/zstd -d -q -c" ;;
    paca-[1-9]) who=$spec; cp "${PACA:?set PACA to the paca binary}" "$W/paca"
                C[$who]="$W/paca -${spec#paca-} c"; D[$who]="$W/paca d" ;;
    pacanew-[1-9]) who=$spec; cp "${PACANEW:?set PACANEW to the new paca binary}" "$W/pacanew"
                C[$who]="$W/pacanew -${spec#pacanew-} c"; D[$who]="$W/pacanew d" ;;
    pv4-[1-9]|pv4-10) who=$spec; cp "${PACAV4:?set PACAV4 to the paca v4 binary}" "$W/pacav4"
                C[$who]="$W/pacav4 -${spec#pv4-} c"; D[$who]="$W/pacav4 d" ;;
    *) echo "unknown codec $spec" >&2; exit 2 ;;
  esac
  ORDER+=("$who")
done
for f in $(ls -1S "$CORPUS"/*); do
  for who in "${ORDER[@]}"; do
    read -r ct _ ce < <($CT "$f" "$W/z" ${RC:-3} 1e9 3600 ${C[$who]})
    read -r dt _ de < <($CT "$W/z" "$W/o" ${RD:-5} 1e9 3600 ${D[$who]})
    ok=false; [ "$ce" = 0 ] && [ "$de" = 0 ] && cmp -s "$f" "$W/o" && ok=true
    jq -cn --arg who "$who" --arg n "$(basename "$f")" --argjson in "$(stat -c %s "$f")" \
      --argjson out "$(stat -c %s "$W/z")" --argjson c "${ct:--1}" --argjson d "${dt:--1}" --argjson ok "$ok" \
      '{who:$who, file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok}'
  done
done
