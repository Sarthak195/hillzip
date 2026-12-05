#!/bin/bash
# Root-cause test for paca's silent corruption of the blind MinGW slice and its compression stall on the MinGW slice at
# 100 MB. The v4 code review found that the x86 BCJ filter's skip test (codec/paca_transforms.c:724) is the reverse of
# the LZMA SDK's x86 filter: paca skips a call when the checked byte is NOT 0x00/0xFF, LZMA skips when it IS. This builds
# a copy of v4 (as hzext) with only that test flipped to LZMA's, then round-trips both MinGW slices at -9 (the v3 path)
# and -6/-8 (the Fast path, which reaches the same filter), with a 300 s limit on each compression. The unpatched build
# runs the same cases where it is quick; its at-100 MB runs are in v4-mingw100.jsonl. Diagnosis only: the patched build
# is never benchmarked.
H=$(sudo -u hzext mktemp -d /home/hzext/bcj.XXXX)
sudo cp /srv/fresh/mingw-w64-gcc-tar-first50M $H/first50M; sudo cp /srv/x/mingw-w64-gcc-tar-at100M $H/at100M; sudo chown -R hzext:hzext $H
sudo -u hzext -H flock -s /opt/hzbench bash -s "$H" <<'IN'
set -u; H=$1
cd /home/hzext/ext-paca/paca || exit 1
d=/home/hzext/ext-paca/paca-v4-bcjfix; rm -rf $d; git worktree prune; git worktree add -q --detach $d d49c133 && cd $d || exit 1
OLD='if (!kMaskToAllowed\[mask\] || (b != 0x00u \&\& b != 0xFFu)) {'
NEW='if (!kMaskToAllowed[mask] || (b == 0x00u || b == 0xFFu)) {'
[ "$(grep -c "$OLD" codec/paca_transforms.c)" = 1 ] || { echo "PATTERN NOT FOUND ONCE"; exit 1; }
sed -i "s/$OLD/$NEW/" codec/paca_transforms.c; echo "== the whole patch:"; git diff
make -j4 all CC=clang > build.log 2>&1 && echo "patched build: ok" || { echo BUILD_FAILED; tail -20 build.log; exit 1; }
cp codec/paca $H/paca-fixed; cp /home/hzext/ext-paca/paca-v4-clang/codec/paca $H/paca-orig; cd $H
run() { # <binary> <level> <file>
  local s e c d
  s=$(date +%s.%N); timeout 300 ./$1 -$2 c < $3 > $3.pc 2> c.err; c=$?; e=$(date +%s.%N)
  if [ $c = 124 ]; then echo "$1 -$2 $3: compression STOPPED after 300 s"; return; fi
  ./$1 d < $3.pc > $3.out 2> d.err; d=$?
  echo "$1 -$2 $3: c_rc=$c d_rc=$d packed=$(stat -c %s $3.pc) differing_bytes=$(cmp -l $3 $3.out 2>/dev/null | wc -l) first_diff=$(cmp $3 $3.out 2>/dev/null | head -1 | sed 's/.*byte \([0-9]*\).*/\1/') c_sec=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}')"
}
for l in 9 8 6; do run paca-orig $l first50M; run paca-fixed $l first50M; done
for l in 9 8 6; do run paca-fixed $l at100M; done
IN
sudo rm -rf $H
