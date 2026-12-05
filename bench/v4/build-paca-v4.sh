#!/bin/bash
# Build upstream paca v4 (d49c133, pushed 2026-12-05 14:05 UTC) as hzext, beside the older builds: once exactly as
# published (top-level "make all", default cc, which is gcc 13 here) and once with CC=clang (clang 18). For each build:
# make's exit code and warning count, whether the ARM64 JIT library and the Turbo assembly were built, and a small
# round trip at every level 1..10 through stdin and stdout. -D_GNU_SOURCE is added only if a build fails without it.
sudo -u hzext -H bash -s <<'IN'
set -u
cd /home/hzext/ext-paca/paca || exit 1
git fetch -q origin && git cat-file -e 'd49c133^{commit}' || { echo NO_COMMIT; exit 1; }
T=/home/hzext/v4tmp; rm -rf $T; mkdir -p $T; S=$T/sample
{ head -c 400000 /usr/bin/bash; cat /usr/share/common-licenses/GPL-3; seq 1 40000; } > $S; echo "sample $(stat -c %s $S) bytes"
for v in gcc clang; do
  d=/home/hzext/ext-paca/paca-v4-$v; rm -rf $d; git worktree prune; git worktree add -q --detach $d d49c133 || exit 1
  cd $d; cc=""; [ $v = clang ] && cc="CC=clang"
  make -j4 all $cc > build.log 2>&1; rc=$?; extra=none
  if [ $rc != 0 ]; then make clean > /dev/null 2>&1; make -j4 all $cc CPU_FLAGS="-mcpu=native -D_GNU_SOURCE" > build2.log 2>&1; rc=$?; extra=-D_GNU_SOURCE; fi
  echo "== $v: make rc=$rc extra_flags=$extra warnings=$(grep -c 'warning:' build.log) ($(${cc#CC=} --version 2>/dev/null | head -1; [ -z "$cc" ] && cc --version | head -1))"
  ls -l codec/paca compiler/libpaca_jit.a codec/paca_turbo_arm64.o 2>&1 | awk '{print "  " $5, $NF}'
  echo "  jit-related symbols in the CLI: $(nm codec/paca 2>/dev/null | grep -ciE 'jit')"
  for l in 1 2 3 4 5 6 7 8 9 10; do
    ./codec/paca -$l c < $S > $T/p 2> $T/ce; c=$?; ./codec/paca d < $T/p > $T/o 2> $T/de; dd=$?
    cmp -s $S $T/o && ok=ok || ok=FAIL; echo "  -$l c_rc=$c d_rc=$dd $(stat -c %s $T/p) $ok $(head -c 120 $T/ce $T/de | tr '\n' ' ')"
  done
  cd /home/hzext/ext-paca/paca
done
rm -rf $T
IN
