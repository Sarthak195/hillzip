#!/bin/bash
# Laptop side (Git Bash, from anywhere in the repo): reference sizes for the round 6 objective.
#   baseline.sh run <tag> <gitref> <tracks> <set=dir>... [hosts]
#       tracks: comma list, e.g. ultra or ultra,max,fast. set=dir: a folder on the VMs, e.g. c6=/data/c6 t6=/data/t6
#       test6=/srv/test6 (words without '=' after the sets are the hosts; default hzb hzb2 hzb3). Files are split over
#       the VMs by bytes, the incumbent trees are shipped with git archive <gitref>, and each VM runs detached:
#       paca v4 -10 (round trip + 1800 s, else xz -9e) and the incumbent track, under the EXCLUSIVE scoring lock.
#   baseline.sh status <tag> [hosts]         progress per VM
#   baseline.sh fetch <tag> [--extra-out PATH] [hosts]
#       merges the rows and writes bench/r6/base6-<track>.json ({"made","inc_commit","files":{"<set>/<domain>/<file>":
#       {"ref","ref_who","inc"}}}) for the sets c6 and t6 only. Every other set (test6, /srv/...) goes to PATH (default
#       local/r6/base6-private-<tag>.<track>.json, gitignored), never into bench/. Exits 1 if any file has no verified
#       ref or inc (it is left out and listed).
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE" && git rev-parse --show-toplevel)
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15); PY=python3; python3 -c pass >/dev/null 2>&1 || PY=python     # Windows has a python3 stub that is not Python
DEF="hzb hzb2 hzb3"
cmd=${1:-}; shift || true
case $cmd in
run)
  tag=${1:?tag}; ref=${2:?gitref}; tracks=${3:?tracks}; shift 3
  sets=(); hosts=()
  for w in "$@"; do case $w in *=*) sets+=("$w");; *) hosts+=("$w");; esac; done
  [ ${#sets[@]} -gt 0 ] || { echo "no set=dir given" >&2; exit 2; }
  [ ${#hosts[@]} -gt 0 ] || read -r -a hosts <<< "$DEF"
  rev=$(git -C "$ROOT" rev-parse --verify "$ref^{commit}") || exit 2
  S=$(mktemp -d); trap 'rm -rf "$S"' EXIT; mkdir -p "$ROOT/local/r6"
  for t in ${tracks//,/ }; do
    mkdir -p "$S/trees/$t"; git -C "$ROOT" archive "$rev" "$t/src" "$t/Makefile" | tar -xf - -C "$S/trees/$t" --strip-components=1 || exit 1
  done
  echo "$rev" > "$S/REV"
  : > "$S/list.tsv"
  for a in "${sets[@]}"; do
    n=${a%%=*}; d=${a#*=}
    "${SSH[@]}" "${hosts[0]}" "sudo -n find '$d' -type f -printf '%s\t%P\n'" | LC_ALL=C sort -k2 | awk -F'\t' -v n="$n" -v d="$d" '{print n "\t" d "\t" $2 "\t" $1}' >> "$S/list.tsv"
  done
  [ -s "$S/list.tsv" ] || { echo "no files found under the given sets on ${hosts[0]}" >&2; exit 1; }
  "$PY" -I "$HERE/baseline.py" split --hosts "${hosts[@]}" --out "$S" < "$S/list.tsv" || exit 1
  cp "$S/list.tsv" "$ROOT/local/r6/base-$tag.expected.tsv"
  for h in "${hosts[@]}"; do
    "${SSH[@]}" "$h" "rm -rf ~/r6/base-$tag && mkdir -p ~/r6/base-$tag && chmod 700 ~/r6 ~/r6/base-$tag" || { echo "$h: unreachable" >&2; continue; }
    cp "$S/assign-$h.tsv" "$S/assign.tsv"
    tar -C "$S" -cf - trees REV assign.tsv -C "$HERE" baseline.py baseline-vm.sh | "${SSH[@]}" "$h" "tar -xf - -C ~/r6/base-$tag"
    "${SSH[@]}" "$h" "cd ~/r6/base-$tag && setsid nohup bash baseline-vm.sh $tag $tracks > run.log 2>&1 < /dev/null & echo started $h"
  done ;;
status)
  tag=${1:?tag}; shift; for h in ${*:-$DEF}; do
    echo "$h: $("${SSH[@]}" "$h" "cd ~/r6/base-$tag 2>/dev/null || { echo 'not started'; exit; }; if [ -f out.done ]; then echo done, \$(wc -l < out.jsonl) rows; elif [ -f out.failed ]; then echo FAILED; tail -3 run.log; else echo running or waiting for the lock, files assigned \$(wc -l < assign.tsv), rows so far \$(sudo -n sh -c 'cat /home/hzext/r6b.*/out.jsonl 2>/dev/null | wc -l'); fi")"
  done ;;
fetch)
  tag=${1:?tag}; shift; extra="$ROOT/local/r6/base6-private-$tag"
  if [ "${1:-}" = --extra-out ]; then extra=$2; shift 2; fi
  hosts=${*:-$DEF}; mkdir -p "$ROOT/local/r6"; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; files=(); notdone=0
  for h in $hosts; do
    if "${SSH[@]}" "$h" "test -f ~/r6/base-$tag/out.done" && scp -q "$h:r6/base-$tag/out.jsonl" "$D/$h.jsonl"; then files+=("$D/$h.jsonl"); else echo "$h: not finished" >&2; notdone=1; fi
  done
  [ $notdone = 0 ] || exit 3
  "$PY" -I "$HERE/baseline.py" merge --rows "${files[@]}" --out-dir "$HERE" --extra-out "$extra" --expected "$ROOT/local/r6/base-$tag.expected.tsv" ;;
*) sed -n '2,14p' "$0" | sed 's/^# \?//'; exit 2 ;;
esac
