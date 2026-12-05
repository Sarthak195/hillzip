#!/bin/bash
# Run from the laptop after round 3 is merged: ship main's max/ and fast/ plus the check scripts to each VM and
# start that VM's chain detached (results land in ~/cmp4 on each VM; chain.done marks the end).
set -u
R=/c/Users/Sarthak/Documents/hillzip; S=$(dirname "$0")
for h in ${HOSTS:-hzb hzb2 hzb3}; do
  ssh -o BatchMode=yes $h 'rm -rf ~/cmp4 && mkdir -p ~/cmp4/t-final' || { echo "$h unreachable"; continue; }
  git -C $R archive main max fast | ssh $h 'tar -xf - -C ~/cmp4/t-final'
  tar -C $S -cf - final-run.sh fuzz-vm.sh ho-sizes-root.sh chain-$h.sh | ssh $h 'tar -xf - -C ~/cmp4'
  tar -C $R/bench -cf - compare-multi-vm.sh port-vm.sh | ssh $h 'tar -xf - -C ~/cmp4'
  ssh $h "cd ~/cmp4 && ls t-final/max/src | wc -l && (setsid nohup bash chain-$h.sh > chain.log 2>&1 < /dev/null &) && echo started $h"
done
