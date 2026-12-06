#!/bin/bash
# Runs ON a bench VM as hzext (no sudo), inside the exclusive scoring lock; started by stats-vm.sh.
# Every codec, every file, PASSES times. Pass-major: pass p runs every file of every data set through every codec
# once (one compress run, then RD decompress runs), so slow drift of the VM hits every codec alike. Each run is timed
# on its own (cputime with REPS=1), so the summary can take the average, minimum and maximum over runs and VMs.
# A compression that fails or runs past TMO seconds marks that codec and file "stopped" and is not retried.
# usage: bash stats-inner.sh <data_dir>   (data_dir holds one sub-folder per data set)
#   env: CODECS (hz-<tree name under ./trees> | xz-9e | brotli-11 | zstd-19 | pv4-<1..10>), PASSES, RD, TMO, VM, TAG
set -uo pipefail
DATA=$1; CT=/opt/hzbench/cputime; X=/opt/base/bin
PASSES=${PASSES:-3}; RD=${RD:-3}; TMO=${TMO:-600}
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
declare -A C D STOP; ORDER=()
for spec in $CODECS; do
  who=$spec
  case $spec in
    hz-*)      tree=trees/${spec#hz-}
               (cd "$tree" && make -s clean >/dev/null 2>&1; make -s) >&2 || { echo "build of $who failed" >&2; exit 1; }
               cp "$tree/build/hz" "$W/$who"; C[$who]="$W/$who c"; D[$who]="$W/$who d" ;;
    xz-9e)     C[$who]="$X/xz -9e -T1 -c";   D[$who]="$X/xz -d -T1 -c" ;;
    brotli-11) C[$who]="$X/brotli -q 11 -c"; D[$who]="$X/brotli -d -c" ;;
    zstd-19)   C[$who]="$X/zstd -19 --single-thread -q -c"; D[$who]="$X/zstd -d -q -c" ;;
    pv4-[1-9]|pv4-10) C[$who]="$PWD/pacav4 -${spec#pv4-} c"; D[$who]="$PWD/pacav4 d" ;;
    *) echo "unknown codec $spec" >&2; exit 2 ;;
  esac
  ORDER+=("$who")
done
for p in $(seq 1 "$PASSES"); do
  for ds in $(ls "$DATA"); do
    mapfile -t FILES < <(ls -1S "$DATA/$ds"/*)
    for f in "${FILES[@]}"; do
      n=$(basename "$f"); in=$(stat -c %s "$f")
      for who in "${ORDER[@]}"; do
        k="$who|$ds|$n"; [ -n "${STOP[$k]:-}" ] && continue
        rm -f "$W/z" "$W/o"
        read -r ct _ ce < <($CT "$f" "$W/z" 1 0 "$TMO" ${C[$who]})
        if [ "${ce:-1}" != 0 ]; then
          STOP[$k]=1
          jq -cn --arg vm "$VM" --arg tag "$TAG" --argjson pass "$p" --arg set "$ds" --arg who "$who" --arg n "$n" \
            --argjson in "$in" --arg ce "${ce:-none}" \
            '{vm:$vm, tag:$tag, pass:$pass, set:$set, who:$who, file:$n, in:$in, out:null, c:null, d:[], ok:false, stopped:true, c_exit:$ce}'
          continue
        fi
        ds_=(); bad=0
        for r in $(seq 1 "$RD"); do
          read -r dt _ de < <($CT "$W/z" "$W/o" 1 0 "$TMO" ${D[$who]})
          [ "${de:-1}" = 0 ] || bad=1
          ds_+=("${dt:--1}")
        done
        ok=false; [ $bad = 0 ] && cmp -s "$f" "$W/o" && ok=true
        jq -cn --arg vm "$VM" --arg tag "$TAG" --argjson pass "$p" --arg set "$ds" --arg who "$who" --arg n "$n" \
          --argjson in "$in" --argjson out "$(stat -c %s "$W/z")" --argjson c "$ct" \
          --argjson d "[$(IFS=,; echo "${ds_[*]}")]" --argjson ok "$ok" \
          '{vm:$vm, tag:$tag, pass:$pass, set:$set, who:$who, file:$n, in:$in, out:$out, c:$c, d:$d, ok:$ok, stopped:false}'
      done
    done
  done
done
