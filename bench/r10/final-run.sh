#!/bin/bash
# Final all-codec run after round 10 (owner chose "C: full final run", 2026-12-09). Same sets, passes and method as
# final5 / the planned final8, plus turbo -1 (hz-turbo@1, turbo's level 1) and zstd -1. Run from the repo root, on main
# after round 10 and its post checks. Then: bench/r5/stats-fetch.sh final10; bench/r5/stats-fetch.sh arena10.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
export TREES="ultra=HEAD:ultra max=HEAD:max fast=HEAD:fast turbo=HEAD:turbo"
export CODECS="hz-ultra hz-max hz-fast hz-turbo hz-turbo@1 pv4-8 pv4-9 pv4-10 xz-9e brotli-11 zstd-3 zstd-1"
export PASSES=3 RD=3 TMO=300
bash bench/r5/stats-run.sh final10 silesia=/data/climb heldout=/srv/ho/all \
  blind=/srv/fresh/wiki-enwik9-at500M,/srv/fresh/linux-6.12-tar-at500M,/srv/fresh/mingw-w64-gcc-tar-first50M \
  newslices=/srv/x/wiki-enwik9-at900M,/srv/x/linux-6.12-tar-at1000M mingw100=/srv/x/mingw-w64-gcc-tar-at100M \
  pacatrain=/srv/pc/train pacaholdout=/srv/pc/holdout
sleep 20
# paca's Mac arena files (web.html and binary.macho rebuilt from Homebrew bottles); waits for final10 on each VM's lock
bash bench/r5/stats-run.sh arena10 pacatrain=/srv/pc/train-mac pacaholdout=/srv/pc/holdout-mac
sleep 20
# the frozen TEST set, scored once in this run (owner, 2026-12-09: first "Yes, 1 pass", then "no time constraint", so
# 3 passes like every other set); one set per domain folder
T=""; for d in exe genomic images incompressible records small source structured tabular tensors tensors-q text unseen; do T="$T test6__$d=/srv/test6/$d"; done
bash bench/r5/stats-run.sh test10 $T
TZ=IST-5:30 date +%H:%M
