#!/bin/bash
# Laptop side (Git Bash, from the repo root): ship a commit's max/, fast/ and ultra/ plus the check scripts to each VM and start
# its post-round checks detached (bench/r5/post-vm.sh). Results stay in ~/r5post on each VM: fuzz-<track>.txt,
# fuzz-<track>-findings.txt, port.txt; post.done marks the end.
# Env (round 6 on, passed to the VM): N (fuzz cases per seed), FUZZ_EXTRA (extra fuzz seed files on the VM), PORT_EXTRA
# (extra files for the port check).
# usage: bench/r5/post-run.sh <commit> <host>=<job>[,<job>...]...   e.g. db1c414 hzb=fuzz-ultra hzb2=fuzz-fast,port hzb3=fuzz-max
set -euo pipefail
REV=${1:?commit}; shift
cd "$(git rev-parse --show-toplevel)"
for hj in "$@"; do
  h=${hj%%=*}; jobs=${hj#*=}
  ssh -o BatchMode=yes "$h" 'rm -rf ~/r5post/tree ~/r5post/post.done && mkdir -p ~/r5post/tree'
  git archive "$REV" $(git ls-tree --name-only "$REV" max fast ultra turbo turbo1) | ssh -o BatchMode=yes "$h" 'tar -xf - -C ~/r5post/tree'
  tar -C bench -cf - fuzz-vm.sh port-vm.sh r5/post-vm.sh | ssh -o BatchMode=yes "$h" 'tar -xf - -C ~/r5post && mv ~/r5post/r5/post-vm.sh ~/r5post/ && rmdir ~/r5post/r5'
  ssh -o BatchMode=yes "$h" "cd ~/r5post || exit 1; setsid nohup env N=${N:-480} FUZZ_EXTRA='${FUZZ_EXTRA:-}' PORT_EXTRA='${PORT_EXTRA:-}' bash post-vm.sh ${jobs//,/ } > post.log 2>&1 < /dev/null & echo started $h: ${jobs//,/ }"
done
