#!/bin/bash
# Third follow-up: does the UBSan build report the null-pointer offset at codec/paca_lz.c:2526 (seen once in the
# earlier fuzz run, whose seed was the first 1 MiB of the MinGW package tar) on valid input? Same setup as
# verify-repros.sh: fresh clone of runablehq/paca at d49c133, as hzext.
sudo -u hzext -H flock -s /opt/hzbench bash -s <<'IN'
set -u
W=$(mktemp -d /home/hzext/nul.XXXX); cd "$W" || exit 1
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
git clone -q https://github.com/runablehq/paca paca && git -C paca checkout -q d49c133
( cd paca && make -j4 CC="clang -fsanitize=undefined -fno-sanitize=function -g" > b.log 2>&1; echo "ubsan build exit $?" )
U=$W/paca/codec/paca
curl -sSfLO "$URL"; zstd -dcq "$PKG" | head -c 1048576 > first1m; sha256sum first1m
for l in 3 6 8 9 10; do
  "$U" -$l c < first1m > u.p 2> u.c; "$U" d < u.p > u.o 2> u.d
  echo "-$l: round trip $(cmp -s first1m u.o && echo ok || echo FAIL); non-alignment reports:"
  cat u.c u.d | grep 'runtime error' | grep -v misaligned | sed -E 's/0x[0-9a-f]+/ADDR/g; s#^.*/(codec|compiler)/#\1/#' | sort | uniq -c
done
cd /; rm -rf "$W"
IN
