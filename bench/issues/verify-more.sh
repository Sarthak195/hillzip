#!/bin/bash
# Second follow-up to verify-repros.sh, same setup (fresh clone of runablehq/paca at d49c133, as hzext):
#   A2  smallest prefix (1 MiB steps) of the MinGW tar slice from byte 100,000,000 that still makes -9 run past 60 s,
#       which levels hang on it, and the fixed build on it. paca's x86 filter uses the absolute block offset as its
#       base address, so only prefixes (same offsets) are tried, never shifted windows.
#   C   the full warning list of the gcc build once the tbl syntax is fixed
#   D   every distinct UBSan report on valid input, without truncation
# usage on the VM: bash verify-more.sh > more.log 2>&1
sudo -u hzext -H flock -s /opt/hzbench bash -s <<'IN'
set -u
W=$(mktemp -d /home/hzext/more.XXXX); cd "$W" || exit 1
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
git clone -q https://github.com/runablehq/paca paca && git -C paca checkout -q d49c133
for t in fix gcc ub; do git -C paca worktree add -q --detach ../paca-$t d49c133; done
sed -i '724s/(b != 0x00u \&\& b != 0xFFu)/(b == 0x00u || b == 0xFFu)/' paca-fix/codec/paca_transforms.c
sed -i 's/tbl\.16b v0, { v0 }, v1/tbl v0.16b, { v0.16b }, v1.16b/' paca-gcc/codec/paca_turbo_arm64.S
( cd paca && make -j4 CC=clang > b.log 2>&1; echo "unpatched clang build exit $?" )
( cd paca-fix && make -j4 CC=clang > b.log 2>&1; echo "fixed clang build exit $?" )
( cd paca-gcc && make -j4 > b.log 2>&1; echo "tbl-fixed gcc build exit $?" )
( cd paca-ub && make -j4 CC="clang -fsanitize=undefined -fno-sanitize=function -g" > b.log 2>&1; echo "ubsan build exit $?" )
P=$W/paca/codec/paca; PF=$W/paca-fix/codec/paca; U=$W/paca-ub/codec/paca

echo "== C: gcc warnings after the tbl fix (file:line: [flag] count)"
grep 'warning:' paca-gcc/b.log | sed -E 's/^([^:]+:[0-9]+):[0-9]+: warning: .*\[(-W[^]]+)\]$/\1 [\2]/' | sort | uniq -c | sort -k2

echo "== A2: prefix search"
curl -sSfLO "$URL"; zstd -dcq "$PKG" | tail -c +100000001 | head -c 50000000 > at100M; sha256sum at100M
hangs() { head -c $(( $1 * 1048576 )) at100M > pre.bin; timeout 60 "$P" -9 c < pre.bin > /dev/null; [ $? = 124 ]; }
lo=0; hi=48   # hi: 48 MiB > 50,000,000 bytes, i.e. the whole slice, which hung at -9 in verify-repros.sh
if hangs $hi; then
  while [ $(( hi - lo )) -gt 1 ]; do mid=$(( (lo + hi) / 2 )); if hangs $mid; then hi=$mid; else lo=$mid; fi; echo "  lo=$lo hi=$hi"; done
  echo "  smallest hanging prefix: $hi MiB ($(( hi * 1048576 )) bytes); $lo MiB does not hang"
  head -c $(( hi * 1048576 )) at100M > hang.bin; sha256sum hang.bin
  echo "== A2: every level on it, unpatched (60 s limit)"
  for l in 1 2 3 4 5 6 7 8 9 10; do s=$(date +%s.%N); timeout 60 "$P" -$l c < hang.bin > h.p; c=$?; e=$(date +%s.%N)
    if [ $c = 124 ]; then echo "  -$l: still running at 60 s (killed)"; else "$P" d < h.p > h.o; echo "  -$l: c_exit=$c d_exit=$? $(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') s, $(cmp -l hang.bin h.o | wc -l) bytes differ"; fi
  done
  echo "== A2: fixed build on it"
  for l in 1 2 3 4 5 6 7 8 9 10; do s=$(date +%s.%N); timeout 60 "$PF" -$l c < hang.bin > h.p; c=$?; e=$(date +%s.%N)
    "$PF" d < h.p > h.o; echo "  -$l: c_exit=$c d_exit=$? $(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') s, $(cmp -l hang.bin h.o | wc -l) bytes differ"; done
  echo "== A2: where the unpatched -9 encoder spins (gdb backtrace after 20 s)"
  "$P" -9 c < hang.bin > /dev/null & pid=$!; sleep 20
  if command -v gdb > /dev/null; then gdb -p $pid -batch -ex 'thread apply all bt 8' 2>/dev/null | grep -E '^#|^Thread' | head -30; else echo "  gdb not installed"; fi
  kill $pid 2>/dev/null; wait $pid 2>/dev/null
else
  echo "  the whole slice did not hang within 60 s this time"
fi

echo "== D: every distinct UBSan report (location: kind), count over all runs"
zstd -dcq "$PKG" | tar -x mingw64/bin/c++.exe
tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k; cp paca/README.md r.txt; seq 1 300000 > nums.txt
for f in r.txt nums.txt w64k; do for l in 1 2 3 4 5 6 7 8 9 10; do
  "$U" -$l c < $f > u.p 2> u.c; "$U" d < u.p > /dev/null 2> u.d
  cat u.c | grep 'runtime error' | sed 's/^/c /' >> ub.txt; cat u.d | grep 'runtime error' | sed 's/^/d /' >> ub.txt
done; done
sed -E 's/0x[0-9a-f]+/ADDR/g; s#^(.) .*/(codec|compiler)/#\1 \2/#; s/, which requires.*//' ub.txt | sort | uniq -c | sort -k3
echo "  (c = during compression, d = during decompression)"
echo "== done"; cd /; rm -rf "$W"
IN
