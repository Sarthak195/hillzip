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
#       ref or inc (it is left out and listed). The "domains" key that 'speeds' wrote is kept.
#   Work on the VMs lives in /root/r6/base-<tag> (root-only, also for public sets); fetch reads it with sudo and removes any
#   ~/r6/base-<tag> copy from the bench user's home. run fails at once if a set listing fails or a set has no files.
#   baseline.sh speeds <stats-jsonl-glob>... --track <t> [--inc-scoreall <json>] [--set c6] [--out-dir D]
#       per-domain speed reference for the round 6 speed rule: reads stats rows (bench/r5/stats-run.sh format) of a run over a
#       data dir, computes for every domain ref_c = sum(in)/sum(c) and ref_d = sum(in)/sum(mean of d) in MB/s (1e6 bytes) over
#       all VMs and passes for who pv4-10 (paca -10), plus inc_c/inc_d from --inc-scoreall (a score-all JSON of today's track:
#       per_domain[<c6/>domain].c_mbps/d_mbps) or else from the rows of who hz-<track>; merges them into
#       bench/r6/base6-<track>.json under "domains": {"c6/<domain>": {...}} and leaves "files" alone.
#       NOTE bench/r5/stats-inner.sh lists "ls -1S <data>/<set>/*" and does NOT recurse into domain folders (it would list
#       each domain folder's contents under a "<dir>:" header). So give it a FLAT per-domain layout: one set folder per
#       domain named c6__<domain>, filled with HARD links (ln, not ln -s: stats-inner takes the size with stat, which would give
#       the link's size) on the same file system, e.g. for d in /data/c6/*/; do n=$(basename $d); mkdir -p /data/c6flat/c6__$n;
#       ln $d* /data/c6flat/c6__$n/; done,
#       and speeds maps the set c6__<domain> back to the key c6/<domain>.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE" && git rev-parse --show-toplevel)
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15); PY=python3; python3 -c pass >/dev/null 2>&1 || PY=python     # Windows has a python3 stub that is not Python
DEF="hzb hzb2 hzb3"
cmd=${1:-}; shift || true
case $cmd in
run)
  tag=${1:?tag}; ref=${2:?gitref}; tracks=${3:?tracks}; shift 3
  [[ $tag =~ ^[A-Za-z0-9._-]+$ ]] || { echo "tag must match [A-Za-z0-9._-]+" >&2; exit 2; }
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
    # a failed listing (ssh, sudo, missing folder) or an empty set stops the run: nothing is split or started
    "${SSH[@]}" "${hosts[0]}" "sudo -n find '$d' -type f -printf '%s\t%P\n'" > "$S/ls-$n.raw" || { echo "listing of set $n ($d) on ${hosts[0]} failed" >&2; exit 1; }
    LC_ALL=C sort -t$'\t' -k2 "$S/ls-$n.raw" | awk -F'\t' -v n="$n" -v d="$d" '{print n "\t" d "\t" $2 "\t" $1}' > "$S/ls-$n.tsv"
    [ -s "$S/ls-$n.tsv" ] || { echo "set $n ($d) has no files on ${hosts[0]}" >&2; exit 1; }
    cat "$S/ls-$n.tsv" >> "$S/list.tsv"
  done
  "$PY" -I "$HERE/baseline.py" split --hosts "${hosts[@]}" --out "$S" < "$S/list.tsv" || exit 1
  cp "$S/list.tsv" "$ROOT/local/r6/base-$tag.expected.tsv"
  BD=/root/r6/base-$tag; failed=0       # root-only on the VM: the work may include private sets (file names, sizes)
  for h in "${hosts[@]}"; do
    "${SSH[@]}" "$h" "sudo -n mkdir -p /root/r6 && sudo -n chmod 700 /root/r6 && sudo -n rm -rf $BD && sudo -n install -d -m 700 $BD" || { echo "$h: unreachable" >&2; failed=1; continue; }
    cp "$S/assign-$h.tsv" "$S/assign.tsv"
    tar -C "$S" -cf - trees REV assign.tsv -C "$HERE" baseline.py baseline-vm.sh | "${SSH[@]}" "$h" "sudo -n tar -xf - -C $BD" || { echo "$h: copy failed" >&2; failed=1; continue; }
    # Only the job itself goes to the background, with every stream redirected, so ssh returns at once (as in bench/r5/stats-run.sh).
    "${SSH[@]}" "$h" "sudo -n bash -c 'cd $BD || exit 1; R6_LOCK=${R6_LOCK:-/opt/hzbench} setsid nohup bash baseline-vm.sh $tag $tracks > run.log 2>&1 < /dev/null & echo started $h'" || { echo "$h: start failed" >&2; failed=1; }
  done
  exit $failed ;;
status)
  tag=${1:?tag}; shift; for h in ${*:-$DEF}; do
    echo "$h: $("${SSH[@]}" "$h" "sudo -n bash -c 'cd /root/r6/base-$tag 2>/dev/null || { echo not started; exit; }; if [ -f out.done ]; then echo done, \$(wc -l < out.jsonl) rows; elif [ -f out.failed ]; then echo FAILED; tail -3 run.log; else echo running or waiting for the lock, files assigned \$(wc -l < assign.tsv), rows so far \$(cat /home/hzext/r6b.*/out.jsonl 2>/dev/null | wc -l); fi'")"
  done ;;
fetch)
  tag=${1:?tag}; shift; extra="$ROOT/local/r6/base6-private-$tag"
  if [ "${1:-}" = --extra-out ]; then extra=$2; shift 2; fi
  hosts=${*:-$DEF}; mkdir -p "$ROOT/local/r6"; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; files=(); notdone=0; got=()
  for h in $hosts; do
    if "${SSH[@]}" "$h" "sudo -n test -f /root/r6/base-$tag/out.done" && "${SSH[@]}" "$h" "sudo -n cat /root/r6/base-$tag/out.jsonl" > "$D/$h.jsonl" && [ -s "$D/$h.jsonl" ]; then
      files+=("$D/$h.jsonl"); got+=("$h")
    else echo "$h: not finished" >&2; notdone=1; fi
  done
  [ $notdone = 0 ] || exit 3
  "$PY" -I "$HERE/baseline.py" merge --rows "${files[@]}" --out-dir "$HERE" --extra-out "$extra" --expected "$ROOT/local/r6/base-$tag.expected.tsv"; rc=$?
  # no copies of the file lists or sizes stay in the bench user's home (old runs kept them there); the root-only folder stays
  for h in "${got[@]}"; do "${SSH[@]}" "$h" "rm -rf ~/r6/base-$tag"; done
  exit $rc ;;
speeds) "$PY" -I "$HERE/baseline.py" speeds --out-dir "$HERE" "$@" ;;
*) sed -n '2,27p' "$0" | sed 's/^# \?//'; exit 2 ;;
esac
