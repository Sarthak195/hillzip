#!/bin/bash
# Trusted scorer. Installed on the bench VM at /opt/hzbench (root-owned) by
# bench/install-vm.sh; candidates never ship their own copy.
# Run with cwd = a candidate tree (src/ + Makefile). Builds build/hz, round-trips
# every corpus file through the CLI (bytes on stdin, no file names), single thread,
# CPU time (user+sys, microseconds) from cputime: compress = fastest of up to 3 runs,
# decompress = fastest of up to 5 runs (repeats stop once 0.5 s / 1 s are summed).
# usage: bash /opt/hzbench/score-vm.sh <track: max|fast|ultra> [corpus=/data/climb] [jobs=1] [sets=''] [base=/opt/hzbench/base6-<track>.json]
# sets (round 6) = space-separated "name=/abs/dir" extra sets, measured the same way, after the corpus (the Silesia
# gate set, reported as set "silesia"). Each extra set is every regular file under its dir, recursively; its domain is
# the first path component under the dir ("-" for a file at the top); a file's name in the rows is its path below the
# domain. Rows carry set and domain, so key them by set/domain/file. The top-level total_in, total_out, ratio,
# c_mbps, d_mbps, gates and beats_line stay computed on the corpus (Silesia) ONLY; roundtrip_ok covers every file of
# every set; ok = roundtrip_ok and the Silesia gates; sets{name: files, in, out, c_cpu, d_cpu, c_mbps, d_mbps,
# roundtrip_ok} covers every set, silesia included.
# base (optional, used only when the file exists) = {"files": {"<set>/<domain>/<file>": {"ref": bytes,
# "ref_who": ..., "inc": bytes}}}: adds objective {score, raw, domains, files}, per_domain, regress, missing for the
# extra sets. r = out/ref per file; a domain's value is the geomean of max(r,0.85) (clipped) and of r (raw); score =
# equal-weight geomean over domains of the clipped values (lower is better). regress lists, in raw bytes, the files
# with out > 1.005*inc and the domains with sum(out) > 1.01*sum(inc); missing = extra-set files absent from base
# (left out of the objective).
# jobs = files measured at once; bench/score passes 1 since the VMs went to 2 cores (round 5), so every
# measurement runs alone on its core.
set -uo pipefail
TRACK=${1:?track}; CORPUS=${2:-/data/climb}; JOBS=${3:-1}; SETS=${4:-}; BASE=${5:-}
H=/opt/hzbench; CT=$H/cputime; TMO=900; MAXBIN=1048576
LINE=0; CFLOOR=1; DFLOOR=50; VS=none
[ -f $H/tracks.env ] && . $H/tracks.env
case $TRACK in
  max)  LINE=${MAX_LINE:-0};  CFLOOR=${MAX_CFLOOR:-1};  DFLOOR=${MAX_DFLOOR:-50};  VS=${MAX_VS:-none} ;;
  fast) LINE=${FAST_LINE:-0}; CFLOOR=${FAST_CFLOOR:-1}; DFLOOR=${FAST_DFLOOR:-50}; VS=${FAST_VS:-none} ;;
  ultra) LINE=${ULTRA_LINE:-0}; CFLOOR=${ULTRA_CFLOOR:-1}; DFLOOR=${ULTRA_DFLOOR:-50}; VS=${ULTRA_VS:-none} ;;
  *) echo '{"ok":false,"err":"unknown track"}'; exit 1 ;;
esac
[ -n "$BASE" ] || BASE=$H/base6-$TRACK.json
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
fail() { jq -cn --arg e "$1" --arg t "$TRACK" '{ok:false, track:$t, err:$e}'; exit 1; }

make -s clean >/dev/null 2>&1
make -s >"$W/build.log" 2>&1 || fail "build failed: $(tail -c 1500 "$W/build.log")"
[ -x build/hz ] || fail "build produced no build/hz"
cp build/hz "$W/hz" && strip "$W/hz"
BIN=$(stat -c %s "$W/hz")
[ "$BIN" -le "$MAXBIN" ] || fail "stripped binary is $BIN bytes > cap $MAXBIN"

# file list: one line per file, tab separated: index, set, domain, name, path. The corpus first (ls -1S: largest
# first, as before), then each extra set (largest first within the set).
: >"$W/list.tsv"; i=0
ls -1S "$CORPUS"/* | { i=0; while IFS= read -r f; do i=$((i+1)); printf '%s\t%s\t%s\t%s\t%s\n' $i silesia silesia "$(basename "$f")" "$f"; done; } >>"$W/list.tsv"
i=$(wc -l <"$W/list.tsv"); SEEN=" silesia "
read -r -a SETARR <<<"$SETS"
for sd in "${SETARR[@]}"; do
  [[ "$sd" =~ ^[A-Za-z0-9_]+=/[A-Za-z0-9_./+-]*$ ]] || fail "bad set spec: $sd"
  sn=${sd%%=*}; sp=${sd#*=}; sp=${sp%/}
  case "$SEEN" in *" $sn "*) fail "duplicate or reserved set name: $sn" ;; esac
  SEEN="$SEEN$sn "
  [ -d "$sp" ] || fail "set $sn: $sp is not a directory"
  find "$sp" -type f -printf '%s\t%P\n' | LC_ALL=C sort -t$'\t' -k1,1nr -k2,2 >"$W/set.$sn"
  [ -s "$W/set.$sn" ] || fail "set $sn: no files under $sp"
  while IFS=$'\t' read -r sz rel; do
    i=$((i+1)); case "$rel" in */*) dom=${rel%%/*}; nm=${rel#*/} ;; *) dom=-; nm=$rel ;; esac
    printf '%s\t%s\t%s\t%s\t%s\n' $i "$sn" "$dom" "$nm" "$sp/$rel"
  done <"$W/set.$sn" >>"$W/list.tsv"
done
awk -F'\t' '{n[$2]++} END{printf "{"; s=""; for(k in n){printf "%s\"%s\":%d", s, k, n[k]; s=","} print "}"}' "$W/list.tsv" >"$W/expect.json"

one() { # one list line (index, set, domain, name, path) -> one JSON line
  IFS=$'\t' read -r idx st dm n f <<<"$1"; o="$W/t$idx"
  read -r c cr ce < <("$CT" "$f" "$o.hz" 3 0.5 "$TMO" "$W/hz" c)
  read -r d dr de < <("$CT" "$o.hz" "$o.out" 5 1.0 "$TMO" "$W/hz" d)
  [[ "$c" =~ ^[0-9.]+$ ]] || { c=-1; ce=cputime-failed; }
  [[ "$d" =~ ^[0-9.]+$ ]] || { d=-1; de=cputime-failed; }
  ok=false; [ "$ce" = 0 ] && [ "$de" = 0 ] && cmp -s "$f" "$o.out" && ok=true
  jq -cn --arg n "$n" --arg st "$st" --arg dm "$dm" --argjson in "$(stat -c %s "$f")" --argjson out "$(stat -c %s "$o.hz")" \
    --argjson c "$c" --argjson d "$d" --argjson ok "$ok" --arg ce "$ce" --arg de "$de" \
    '{file:$n, set:$st, domain:$dm, in:$in, out:$out, c_cpu:$c, d_cpu:$d, ok:$ok} + (if $ok then {} else {c_exit:$ce, d_exit:$de} end)'
  rm -f "$o.hz" "$o.out"
}
export -f one; export W TMO CT

xargs -d '\n' -P "$JOBS" -I{} bash -c 'one "$@"' _ {} <"$W/list.tsv" >"$W/files.jsonl"

jq -s --arg t "$TRACK" --arg vs "$VS" --argjson bin "$BIN" --argjson line "$LINE" --slurpfile exp "$W/expect.json" \
      --argjson df "$DFLOOR" --argjson cf "$CFLOOR" '
  def sm(f): map(f)|add;
  (map(select(.set=="silesia"))) as $S |
  ($S|sm(.in)) as $in | ($S|sm(.out)) as $out | ($S|sm(.c_cpu)) as $c | ($S|sm(.d_cpu)) as $d |
  ($exp[0]) as $E |
  (all(.ok) and length==($E|add)) as $rt |
  ($in/1e6/([$c,1e-9]|max)) as $cm | ($in/1e6/([$d,1e-9]|max)) as $dm |
  { ok: ($rt and $dm>=$df and $cm>=$cf), track:$t,
    roundtrip_ok:$rt, total_in:$in, total_out:$out, ratio:($in/$out),
    c_mbps:$cm, d_mbps:$dm, bin_bytes:$bin,
    gates: {vs:$vs, c_mbps:$cf, d_mbps:$df, size_line:$line},
    beats_line: ($rt and $dm>=$df and $cm>=$cf and $line>0 and $out<$line),
    err: (if $rt|not then "roundtrip failed or crashed on: \([.[]|select(.ok|not)|(if .set=="silesia" then .file else "\(.set)/\(.domain)/\(.file)" end)]|join(","))"
          elif $dm<$df then "decode \($dm|floor) MB/s below gate \($df)"
          elif $cm<$cf then "compress \($cm*100|floor/100) MB/s below gate \($cf)" else null end),
    sets: (group_by(.set) | map({key: .[0].set, value: (. as $g | {files: length, in: sm(.in), out: sm(.out),
            c_cpu: sm(.c_cpu), d_cpu: sm(.d_cpu),
            c_mbps: (sm(.in)/1e6/([sm(.c_cpu),1e-9]|max)), d_mbps: (sm(.in)/1e6/([sm(.d_cpu),1e-9]|max)),
            roundtrip_ok: (all(.ok) and length==$E[$g[0].set])})}) | from_entries),
    files: (sort_by([.set, .domain, .file])) }' "$W/files.jsonl" >"$W/res.json"

if [ -f "$BASE" ] && jq -e 'any(.files[]; .set!="silesia")' "$W/res.json" >/dev/null; then
  jq --slurpfile b "$BASE" '
    def gm: if length==0 then null else ((map(log)|add)/length|exp) end;
    ($b[0].files // {}) as $B |
    [.files[] | select(.set!="silesia") | . + {key: "\(.set)/\(.domain)/\(.file)"}] as $X |
    ($X|map(.set)|unique|length) as $ns |
    [$X[] | select(($B[.key].ref|type)=="number" and $B[.key].ref>0)
      | . + {ref: $B[.key].ref, inc: $B[.key].inc, who: ($B[.key].ref_who // "?"),
             r: (.out/$B[.key].ref), dk: (if $ns>1 then "\(.set)/\(.domain)" else .domain end)}] as $Y |
    ($Y|map(.key)) as $have |
    ($Y | group_by(.dk) | map({key: .[0].dk, value: (
        map(select(.inc!=null)) as $I |
        {files: length, out: (map(.out)|add), ref: (map(.ref)|add),
         inc: (if ($I|length)>0 then ($I|map(.inc)|add) else null end),
         inc_out: (if ($I|length)>0 then ($I|map(.out)|add) else null end),
         clipped: (map([.r,0.85]|max)|gm), raw: (map([.r,1e-9]|max)|gm)})}) | from_entries) as $PD |
    . + {
      objective: {score: ($PD|[.[]|.clipped]|gm), raw: ($PD|[.[]|.raw]|gm), domains: ($PD|length), files: ($Y|length),
                  ref_who: ($Y|group_by(.who)|map({key: .[0].who, value: length})|from_entries)},
      per_domain: ($PD|map_values(del(.inc_out))),
      regress: {files: [$Y[]|select(.inc!=null and .out>1.005*.inc)|.key],
                domains: [$PD|to_entries[]|select(.value.inc!=null and .value.inc_out>1.01*.value.inc)|.key]},
      missing: ($X|map(.key) - $have)}' "$W/res.json"
else
  cat "$W/res.json"
fi
