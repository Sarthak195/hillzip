#!/bin/bash
# Trusted scorer. Installed on the bench VM at /opt/hzbench (root-owned) by
# bench/install-vm.sh; candidates never ship their own copy.
# Run with cwd = a candidate tree (src/ + Makefile). Builds build/hz, round-trips
# every corpus file through the CLI (bytes on stdin, no file names), single thread,
# CPU time (user+sys, microseconds) from cputime: compress = fastest of up to 3 runs,
# decompress = fastest of up to 5 runs (repeats stop once 0.5 s / 1 s are summed).
# usage: bash /opt/hzbench/score-vm.sh <track: max|fast|ultra> [corpus=/data/climb] [jobs=1]
# jobs = files measured at once; bench/score passes 1 since the VMs went to 2 cores (round 5), so every
# measurement runs alone on its core.
set -uo pipefail
TRACK=${1:?track}; CORPUS=${2:-/data/climb}; JOBS=${3:-1}
H=/opt/hzbench; CT=$H/cputime; TMO=900; MAXBIN=1048576
LINE=0; CFLOOR=1; DFLOOR=50; VS=none
[ -f $H/tracks.env ] && . $H/tracks.env
case $TRACK in
  max)  LINE=${MAX_LINE:-0};  CFLOOR=${MAX_CFLOOR:-1};  DFLOOR=${MAX_DFLOOR:-50};  VS=${MAX_VS:-none} ;;
  fast) LINE=${FAST_LINE:-0}; CFLOOR=${FAST_CFLOOR:-1}; DFLOOR=${FAST_DFLOOR:-50}; VS=${FAST_VS:-none} ;;
  ultra) LINE=${ULTRA_LINE:-0}; CFLOOR=${ULTRA_CFLOOR:-1}; DFLOOR=${ULTRA_DFLOOR:-50}; VS=${ULTRA_VS:-none} ;;
  *) echo '{"ok":false,"err":"unknown track"}'; exit 1 ;;
esac
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
fail() { jq -cn --arg e "$1" --arg t "$TRACK" '{ok:false, track:$t, err:$e}'; exit 1; }

make -s clean >/dev/null 2>&1
make -s >"$W/build.log" 2>&1 || fail "build failed: $(tail -c 1500 "$W/build.log")"
[ -x build/hz ] || fail "build produced no build/hz"
cp build/hz "$W/hz" && strip "$W/hz"
BIN=$(stat -c %s "$W/hz")
[ "$BIN" -le "$MAXBIN" ] || fail "stripped binary is $BIN bytes > cap $MAXBIN"

one() { # one file -> one JSON line
  f=$1; n=$(basename "$f"); o="$W/$n"
  read -r c cr ce < <("$CT" "$f" "$o.hz" 3 0.5 "$TMO" "$W/hz" c)
  read -r d dr de < <("$CT" "$o.hz" "$o.out" 5 1.0 "$TMO" "$W/hz" d)
  [[ "$c" =~ ^[0-9.]+$ ]] || { c=-1; ce=cputime-failed; }
  [[ "$d" =~ ^[0-9.]+$ ]] || { d=-1; de=cputime-failed; }
  ok=false; [ "$ce" = 0 ] && [ "$de" = 0 ] && cmp -s "$f" "$o.out" && ok=true
  jq -cn --arg n "$n" --argjson in "$(stat -c %s "$f")" --argjson out "$(stat -c %s "$o.hz")" \
    --argjson c "$c" --argjson d "$d" --argjson ok "$ok" --arg ce "$ce" --arg de "$de" \
    '{file:$n, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok} + (if $ok then {} else {c_exit:$ce, d_exit:$de} end)'
  rm -f "$o.hz" "$o.out"
}
export -f one; export W TMO CT

ls -1S "$CORPUS"/* | xargs -P "$JOBS" -I{} bash -c 'one "$@"' _ {} >"$W/files.jsonl"
NF=$(ls -1 "$CORPUS" | wc -l)

jq -s --arg t "$TRACK" --arg vs "$VS" --argjson bin "$BIN" --argjson line "$LINE" --argjson nf "$NF" \
      --argjson df "$DFLOOR" --argjson cf "$CFLOOR" '
  (map(.in)|add) as $in | (map(.out)|add) as $out |
  (map(.c_cpu)|add) as $c | (map(.d_cpu)|add) as $d |
  (all(.ok) and length==$nf) as $rt |
  ($in/1e6/([$c,1e-9]|max)) as $cm | ($in/1e6/([$d,1e-9]|max)) as $dm |
  { ok: ($rt and $dm>=$df and $cm>=$cf), track:$t,
    roundtrip_ok:$rt, total_in:$in, total_out:$out, ratio:($in/$out),
    c_mbps:$cm, d_mbps:$dm, bin_bytes:$bin,
    gates: {vs:$vs, c_mbps:$cf, d_mbps:$df, size_line:$line},
    beats_line: ($rt and $dm>=$df and $cm>=$cf and $line>0 and $out<$line),
    err: (if $rt|not then "roundtrip failed or crashed on: \([.[]|select(.ok|not)|.file]|join(","))"
          elif $dm<$df then "decode \($dm|floor) MB/s below gate \($df)"
          elif $cm<$cf then "compress \($cm*100|floor/100) MB/s below gate \($cf)" else null end),
    files: (sort_by(.file)) }' "$W/files.jsonl"
