#!/bin/bash
# Follow-up to verify-repros.sh: does flipping codec/paca_transforms.c:724 change the bitstream, and can each build
# decode the other's streams? Fresh clone of runablehq/paca at d49c133, unpatched and fixed clang builds, as hzext.
# For x86 input (64 KiB of MinGW c++.exe, all of c++.exe) and non-x86 input (paca's README.md, a number list):
# compressed bytes identical between builds?, fixed decoder on unpatched streams, unpatched decoder on fixed streams.
# usage on the VM: bash verify-compat.sh > compat.log 2>&1
sudo -u hzext -H flock -s /opt/hzbench bash -s <<'IN'
set -u
W=$(mktemp -d /home/hzext/cmp.XXXX); cd "$W" || exit 1
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
git clone -q https://github.com/runablehq/paca paca && git -C paca checkout -q d49c133
git -C paca worktree add -q --detach ../paca-fix d49c133
sed -i '724s/(b != 0x00u \&\& b != 0xFFu)/(b == 0x00u || b == 0xFFu)/' paca-fix/codec/paca_transforms.c
git -C paca-fix diff --stat | tail -1
( cd paca && make -j4 CC=clang > b.log 2>&1; echo "unpatched build exit $?" )
( cd paca-fix && make -j4 CC=clang > b.log 2>&1; echo "fixed build exit $?" )
U=$W/paca/codec/paca; F=$W/paca-fix/codec/paca
curl -sSfLO "$URL" && zstd -dcq "$PKG" | tar -x mingw64/bin/c++.exe
tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k; cp mingw64/bin/c++.exe cxx.exe
cp paca/README.md readme.txt; seq 1 300000 > nums.txt
nd() { cmp -l "$1" "$2" 2>/dev/null | wc -l; }
for f in w64k cxx.exe readme.txt nums.txt; do for l in 3 6 8 9; do
  "$U" -$l c < $f > u.p; "$F" -$l c < $f > f.p
  "$F" d < u.p > fu.o; a=$?; "$U" d < f.p > uf.o; b=$?; "$U" d < u.p > uu.o
  echo "$f -$l: streams identical: $(cmp -s u.p f.p && echo yes || echo no) | unpatched round trip: $(nd $f uu.o) bytes wrong | fixed decoder on unpatched stream: exit $a, $(nd $f fu.o) bytes wrong | unpatched decoder on fixed stream: exit $b, $(nd $f uf.o) bytes wrong"
done; done
cd /; rm -rf "$W"
IN
