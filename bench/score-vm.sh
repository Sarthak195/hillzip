#!/bin/bash
# Runs ON the bench VM inside an unpacked source tree. Builds hz, round-trips
# every file of a corpus through the CLI, prints one JSON object on stdout.
# usage: bash bench/score-vm.sh [corpus_dir] [jobs]
# The compressor only sees bytes on stdin (no file names), single thread,
# CPU time (user+sys) per operation from /usr/bin/time.
set -uo pipefail
CORPUS=${1:-/data/climb}
JOBS=${2:-4}
DFLOOR=${DFLOOR:-50}     # decode MB/s floor (CPU time)
CFLOOR=${CFLOOR:-1}      # compress MB/s floor (CPU time)
MAXBIN=${MAXBIN:-1048576} # stripped binary size cap, bytes (no smuggled corpus data)
TMO=${TMO:-900}          # per-operation timeout, seconds
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

fail() { jq -cn --arg e "$1" '{ok:false, err:$e}'; exit 1; }

make -s clean >/dev/null 2>&1
if ! make -s >"$W/build.log" 2>&1; then fail "build failed: $(tail -c 1500 "$W/build.log")"; fi
[ -x build/hz ] || fail "build produced no build/hz"
cp build/hz "$W/hz" && strip "$W/hz"
BIN=$(stat -c %s "$W/hz")
[ "$BIN" -le "$MAXBIN" ] || fail "stripped binary is $BIN bytes > cap $MAXBIN"

one() { # one file -> one JSON line
  f=$1; n=$(basename "$f"); o="$W/$n"
  ct=$( { /usr/bin/time -f "%U %S" timeout "$TMO" "$W/hz" c <"$f" >"$o.hz"; } 2>&1 >/dev/null | tail -1)
  dt=$( { /usr/bin/time -f "%U %S" timeout "$TMO" "$W/hz" d <"$o.hz" >"$o.out"; } 2>&1 >/dev/null | tail -1)
  ok=false; cmp -s "$f" "$o.out" && ok=true
  in=$(stat -c %s "$f"); out=$(stat -c %s "$o.hz")
  c=$(echo "$ct" | awk '{print $1+$2}'); d=$(echo "$dt" | awk '{print $1+$2}')
  [[ "$c" =~ ^[0-9.]+$ ]] || c=-1; [[ "$d" =~ ^[0-9.]+$ ]] || d=-1
  rm -f "$o.hz" "$o.out"
  jq -cn --arg n "$n" --argjson in "$in" --argjson out "$out" --argjson c "$c" --argjson d "$d" --argjson ok "$ok" \
    '{file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok}'
}
export -f one; export W TMO

ls -1S "$CORPUS"/* | xargs -P "$JOBS" -I{} bash -c 'one "$@"' _ {} >"$W/files.jsonl"

jq -s --argjson bin "$BIN" --argjson df "$DFLOOR" --argjson cf "$CFLOOR" '
  (map(.in)|add) as $in | (map(.out)|add) as $out |
  (map(.c_cpu)|add) as $c | (map(.d_cpu)|add) as $d |
  (all(.ok) and all(.c_cpu>=0) and all(.d_cpu>=0)) as $rt |
  ($in/1e6/([$c,1e-9]|max)) as $cm | ($in/1e6/([$d,1e-9]|max)) as $dm |
  { ok: ($rt and $dm>=$df and $cm>=$cf),
    roundtrip_ok: $rt, total_in:$in, total_out:$out,
    ratio: ($in/$out), c_mbps: $cm, d_mbps: $dm,
    floors: {d_mbps:$df, c_mbps:$cf}, bin_bytes:$bin,
    err: (if $rt|not then "roundtrip failed or crashed on: \([.[]|select(.ok|not)|.file]|join(","))"
          elif $dm<$df then "decode \($dm) MB/s below floor \($df)"
          elif $cm<$cf then "compress \($cm) MB/s below floor \($cf)" else null end),
    files: (sort_by(.file)) }' "$W/files.jsonl"
