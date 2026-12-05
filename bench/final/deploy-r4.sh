#!/bin/bash
# Run from the laptop after round 4 is merged: ship main's fast/ and the round-4 check scripts to each VM and start its chain detached.
set -u
R=/c/Users/Sarthak/Documents/hillzip; S=$(dirname "$0")
for h in ${HOSTS:-hzb hzb2 hzb3}; do
  ssh -o BatchMode=yes $h 'rm -rf ~/cmp4/t-r4 ~/cmp4/r4.done && mkdir -p ~/cmp4/t-r4' || { echo "$h unreachable"; continue; }
  git -C $R archive main fast | ssh $h 'tar -xf - -C ~/cmp4/t-r4'
  tar -C $S -cf - r4-run.sh chain-r4-$h.sh | ssh $h 'tar -xf - -C ~/cmp4'
  tar -C $S/../final -cf - fuzz-vm.sh | ssh $h 'tar -xf - -C ~/cmp4'
  tar -C $R/bench -cf - compare-multi-vm.sh port-vm.sh | ssh $h 'tar -xf - -C ~/cmp4'
  ssh $h "cd ~/cmp4 && ls t-r4/fast/src | wc -l && (setsid nohup bash chain-r4-$h.sh > chain-r4.log 2>&1 < /dev/null &) && echo started $h"
done
