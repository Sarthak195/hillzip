#!/bin/bash
# Run from the main checkout only: installs the trusted scorer on every bench VM.
# usage: bench/install-vm.sh   (VMs: HZ_HOSTS, default "hzb hzb2 hzb3")
# Each install holds the scoring lock (/opt/hzbench, see bench/score), so it never
# replaces the scorer under a running measurement. A VM that fails is reported at the end.
# Round 6: also installs every bench/r6/base6-*.json that exists (root-owned, 644) next to the scorer: the reference
# sizes and incumbent sizes that score-vm.sh reads for the per-domain objective and the regression guard.
set -uo pipefail
cd "$(dirname "$0")"
failed=""
BASES=$(ls r6/base6-*.json 2>/dev/null | tr '\n' ' ')
for h in ${HZ_HOSTS:-hzb hzb2 hzb3}; do
  echo "== $h"
  tar -cf - score-vm.sh cputime.c tracks.env $BASES | ssh -o BatchMode=yes "$h" 'set -e; sudo mkdir -p /opt/hzbench; exec 9</opt/hzbench; flock -w 900 9;
    T=$(mktemp -d); tar -xf - -C $T; sudo gcc -O2 -o /opt/hzbench/cputime $T/cputime.c;
    sudo install -m 644 $T/score-vm.sh $T/tracks.env /opt/hzbench/;
    for b in $T/r6/base6-*.json; do if [ -f "$b" ]; then sudo install -m 644 "$b" /opt/hzbench/; fi; done; sudo chown -R root:root /opt/hzbench;
    rm -rf $T; cd /opt/hzbench && sha256sum score-vm.sh tracks.env cputime base6-*.json 2>/dev/null | awk "{print substr(\$1, 1, 16), \$2}"' || failed="$failed $h"
done
[ -z "$failed" ] || { echo "NOT installed on:$failed" >&2; exit 1; }
