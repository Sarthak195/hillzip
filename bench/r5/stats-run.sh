#!/bin/bash
# Laptop side (Git Bash, from the repo root): start the same stats run on every bench VM at once, detached.
# usage: bench/r5/stats-run.sh <tag> <set_name=dir_on_vm>...
#   env: CODECS (required, see stats-inner.sh), TREES (hz trees to ship, "name=gitref:trackdir ...", e.g.
#        "max=HEAD:max fast=HEAD:fast max4=9cb9446:max"; codec hz-<name> then runs that tree), PASSES=3, RD=3, TMO=600,
#        HOSTS (default "hzb hzb2 hzb3").
# Each VM writes ~/r5/stats-<tag>-<host>.jsonl; bench/r5/stats-fetch.sh <tag> copies them to results/r5/.
set -euo pipefail
TAG=${1:?tag}; shift
: "${CODECS:?set CODECS}"
cd "$(git rev-parse --show-toplevel)"
S=$(mktemp -d); trap 'rm -rf "$S"' EXIT
mkdir -p "$S/trees"
for t in ${TREES:-}; do
  name=${t%%=*}; ref=${t#*=}; rev=${ref%%:*}; dir=${ref#*:}
  mkdir -p "$S/trees/$name"
  git archive "$rev" "$dir/src" "$dir/Makefile" | tar -xf - -C "$S/trees/$name" --strip-components=1
  git rev-parse --short "$rev" > "$S/trees/$name/REV"
done
cp bench/r5/stats-vm.sh bench/r5/stats-inner.sh "$S/"
for h in ${HOSTS:-hzb hzb2 hzb3}; do
  tar -C "$S" -cf - trees stats-vm.sh stats-inner.sh | ssh -o BatchMode=yes "$h" "rm -rf ~/r5/trees && mkdir -p ~/r5 && tar -xf - -C ~/r5"
  # Only the stats job itself goes to the background, with every stream redirected, so ssh returns at once.
  ssh -o BatchMode=yes "$h" "cd ~/r5 || exit 1; CODECS='$CODECS' PASSES=${PASSES:-3} RD=${RD:-3} TMO=${TMO:-600} setsid nohup bash stats-vm.sh $TAG-$h $* > stats-$TAG-$h.log 2>&1 < /dev/null & echo started $h"
done
