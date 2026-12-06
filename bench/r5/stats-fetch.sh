#!/bin/bash
# Laptop side: show progress of a stats run on every VM and copy finished results to results/r5/.
# usage: bench/r5/stats-fetch.sh <tag>   (HOSTS as in stats-run.sh)
set -uo pipefail
TAG=${1:?tag}; cd "$(git rev-parse --show-toplevel)"; mkdir -p results/r5
for h in ${HOSTS:-hzb hzb2 hzb3}; do
  st=$(ssh -o BatchMode=yes "$h" "cd ~/r5 && if [ -f stats-$TAG-$h.done ]; then echo done; elif [ -f stats-$TAG-$h.failed ]; then echo FAILED, see ~/r5/stats-$TAG-$h.err; else echo running, rows so far:; sudo -n sh -c 'for f in /home/hzext/r5.*/out.jsonl; do [ -f \"\$f\" ] && wc -l < \"\$f\"; done' || true; fi")
  echo "$h: $(echo $st | tr '\n' ' ')"
  case $st in done*)
    scp -q "$h:r5/stats-$TAG-$h.jsonl" "$h:r5/stats-$TAG-$h.err" results/r5/ && echo "  copied results/r5/stats-$TAG-$h.jsonl ($(wc -l < results/r5/stats-$TAG-$h.jsonl) rows)";;
  esac
done
