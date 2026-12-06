#!/bin/bash
# Check every reproduction proposed for the paca issues before they are posted, the way a maintainer would run them:
# a fresh clone of github.com/runablehq/paca at d49c133, the MSYS2 package downloaded from repo.msys2.org, all as the
# unprivileged user hzext (paca is third-party code), under a shared lock on /opt/hzbench. Prints one log.
#   A   x86 BCJ filter: wrong output with exit 0 (64 KiB of c++.exe, all of c++.exe, levels 1..10), then the same with
#       only line 724 flipped
#   A2  encoder that never finishes (MinGW tar from byte 100,000,000): which single tar member hangs, and the fix
#   B   the original-data CRC32C in the header is never checked
#   C   default gcc build on Linux aarch64, then the tbl fix built with gcc and clang
#   D   UBSan on valid input
#   F   make test-c prints PASS when the round trip fails
# usage on the VM: bash verify-repros.sh > repros.log 2>&1
sudo -u hzext -H flock -s /opt/hzbench bash -s <<'IN'
set -u
W=$(mktemp -d /home/hzext/iss.XXXX); cd "$W" || exit 1
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
ZSTD=$(command -v zstd || echo /opt/base/bin/zstd)
T() { timeout "$@"; }
rt() {  # rt <paca binary> <level> <file>: one round trip, prints exit codes and how many bytes differ
  local b=$1 l=$2 f=$3 c d n first s e
  s=$(date +%s.%N); T 300 "$b" -"$l" c < "$f" > "$f.p" 2> c.err; c=$?; e=$(date +%s.%N)
  if [ $c = 124 ]; then echo "  -$l $(basename "$f"): compress TIMED OUT at 300 s"; return; fi
  T 300 "$b" d < "$f.p" > "$f.o" 2> d.err; d=$?
  n=$(cmp -l "$f" "$f.o" 2>/dev/null | wc -l); first=$(cmp "$f" "$f.o" 2>/dev/null | sed -n 's/.*byte \([0-9]*\).*/\1/p')
  echo "  -$l $(basename "$f"): c_exit=$c d_exit=$d in=$(stat -c %s "$f") packed=$(stat -c %s "$f.p") out=$(stat -c %s "$f.o") differing_bytes=$n first_diff=${first:-none} c_sec=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') $(head -c 100 c.err d.err 2>/dev/null | tr '\n' ' ' | sed 's/==> [a-z.]* <==//g')"
}

echo "== environment"
uname -srm; . /etc/os-release; echo "$PRETTY_NAME"; gcc --version | head -1; clang --version | head -1
lscpu | grep -m1 'Model name'; echo "zstd: $ZSTD"

echo "== clone and clang build (make CC=clang)"
git clone -q https://github.com/runablehq/paca paca && git -C paca checkout -q d49c133 && git -C paca log -1 --format='%h %ci %s' | cut -c1-80
( cd paca && make -j4 CC=clang > build-clang.log 2>&1; echo "make CC=clang exit $? warnings $(grep -c 'warning:' build-clang.log)" )
P=$W/paca/codec/paca; ls -l "$P" | awk '{print $5, $NF}'

echo "== fixed build: only line 724 flipped to LZMA's test"
git -C paca worktree add -q --detach ../paca-fix d49c133
sed -i '724s/(b != 0x00u \&\& b != 0xFFu)/(b == 0x00u || b == 0xFFu)/' paca-fix/codec/paca_transforms.c
git -C paca-fix diff --stat; git -C paca-fix diff | grep '^[-+] '
( cd paca-fix && make -j4 CC=clang > build.log 2>&1; echo "fixed build exit $?" ); PF=$W/paca-fix/codec/paca

echo "== A: input"
curl -sSfLO "$URL" || { echo "download failed"; exit 1; }
sha256sum "$PKG"; stat -c '%s bytes' "$PKG"
$ZSTD -dcq "$PKG" | tar -x mingw64/bin/c++.exe; sha256sum mingw64/bin/c++.exe
tail -c +246981 mingw64/bin/c++.exe | head -c 65536 > w64k; sha256sum w64k
echo "== A: the exact snippet from the issue"
for l in 6 8 9; do
  "$P" -$l c < w64k > w64k.paca && "$P" d < w64k.paca > w64k.out
  echo "level $l: exit $?, $(cmp -l w64k w64k.out | wc -l) bytes differ"
done
echo "== A: unpatched, every level, 64 KiB window and the whole c++.exe"
cp mingw64/bin/c++.exe cxx.exe
for l in 1 2 3 4 5 6 7 8 9 10; do rt "$P" $l w64k; rt "$P" $l cxx.exe; done
echo "== A: differing offsets in the 64 KiB window at -9 (cmp -l: 1-based offset, original octal, decoded octal)"
"$P" -9 c < w64k > w9.p; "$P" d < w9.p > w9.o; cmp -l w64k w9.o
echo "== A: fixed build, every level"
for l in 1 2 3 4 5 6 7 8 9 10; do rt "$PF" $l w64k; rt "$PF" $l cxx.exe; done

echo "== B: header fields and CRC32C (field at offset 16 vs CRC32C of the original and of what paca d wrote)"
cat > crc.py <<'PY'
import sys, struct
T = []
for i in range(256):
    c = i
    for _ in range(8):
        c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
    T.append(c)
def crc32c(b):
    c = 0xFFFFFFFF
    for x in b:
        c = T[(c ^ x) & 0xFF] ^ (c >> 8)
    return c ^ 0xFFFFFFFF
mode, stream = sys.argv[1], sys.argv[2]
s = bytearray(open(stream, 'rb').read())
le = lambda o: struct.unpack_from('<I', s, o)[0]
if mode == 'show':
    for name in sys.argv[3:]:
        d = open(name, 'rb').read()
        print(f"  {stream}: magic={bytes(s[:4])} version={s[4]} header_crc_ok={le(28) == crc32c(s[:28])} "
              f"orig_crc_field={le(16):08x} crc32c({name})={crc32c(d):08x} equal={le(16) == crc32c(d)}")
elif mode == 'tamper':  # flip every bit of the stored original CRC, then re-sign the header so it still parses
    struct.pack_into('<I', s, 16, le(16) ^ 0xFFFFFFFF)
    struct.pack_into('<I', s, 28, crc32c(s[:28]))
    open(sys.argv[3], 'wb').write(s)
    print(f"  {sys.argv[3]}: orig_crc_field now {le(16):08x}, header CRC re-signed")
PY
for l in 6 8 9 10; do "$P" -$l c < w64k > b$l.p; "$P" d < b$l.p > b$l.o; echo "  -$l d_exit=$?"; python3 crc.py show b$l.p w64k b$l.o; done
echo "== B: tampered original-CRC field on a file that round-trips (paca/README.md)"
cp paca/README.md r.txt
for l in 6 8 9 10; do
  "$P" -$l c < r.txt > r$l.p; python3 crc.py tamper r$l.p r$l.t
  "$P" d < r$l.t > r$l.o; echo "  -$l tampered stream: paca d exit $?, output identical to input: $(cmp -s r.txt r$l.o && echo yes || echo no)"
done
"$P" -1 c < r.txt > r1.p; echo "  -1 frame magic: $(head -c 4 r1.p)"

echo "== A2: MinGW tar from byte 100,000,000 (50 MB)"
$ZSTD -dcq "$PKG" > pkg.tar; tail -c +100000001 pkg.tar | head -c 50000000 > at100M; sha256sum at100M
for l in 9; do s=$(date +%s); T 300 "$P" -$l c < at100M > /dev/null; echo "  unpatched -$l: exit $? after $(( $(date +%s) - s )) s (124 = killed by timeout 300)"; done
echo "== A2: which tar members overlap bytes 100,000,000..150,000,000, and which of them hang alone (-9, 60 s)"
tar -tvR -f pkg.tar 2>/dev/null | awk '{b=$2; sub(":","",b); off=b*512; sz=$5; if ($3 ~ /^-/ && off+512+sz > 100000000 && off < 150000000) print off, sz, $NF}' > members.txt
wc -l < members.txt; mkdir -p m
while read -r off sz name; do
  [ "$sz" -lt 65536 ] && continue
  [ -s hangs.txt ] && [ "$(wc -l < hangs.txt)" -ge 3 ] && { echo "  (stopped after 3 hanging members)"; break; }
  tar -xf pkg.tar -O "$name" > m/x 2>/dev/null || continue
  s=$(date +%s.%N); T 60 "$P" -9 c < m/x > m/x.p; c=$?; e=$(date +%s.%N)
  [ $c = 124 ] && { echo "  HANG -9: $name ($sz bytes, tar offset $off)"; echo "$name" >> hangs.txt; } \
    || echo "  ok -9 c_exit=$c $(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') s: $name ($sz bytes)"
done < members.txt
if [ -s hangs.txt ]; then
  h=$(head -1 hangs.txt); tar -xf pkg.tar -O "$h" > hang.bin; echo "== A2: first hanging member $h: sha256 $(sha256sum hang.bin | cut -c1-64)"
  for l in 1 2 3 4 5 6 7 8 9 10; do rt "$P" $l hang.bin; done
  echo "== A2: fixed build on it"; for l in 1 2 3 4 5 6 7 8 9 10; do rt "$PF" $l hang.bin; done
  echo "== A2: smallest prefix of it that still hangs at -9 (halving, 60 s)"
  n=$(stat -c %s hang.bin)
  while [ "$n" -gt 65536 ]; do
    half=$(( n / 2 )); head -c $half hang.bin > pre.bin
    T 60 "$P" -9 c < pre.bin > /dev/null; [ $? = 124 ] && n=$half || break
  done
  echo "  hangs with the first $n bytes"
fi
echo "== A2: fixed build on the 50 MB slice"; for l in 6 8 9; do rt "$PF" $l at100M; done

echo "== C: default build (gcc) on a second worktree"
git -C paca worktree add -q --detach ../paca-gcc d49c133
( cd paca-gcc && make -j4 > build.log 2>&1; echo "make (gcc) exit $?"; grep -E 'Error|error:' build.log | head -10 )
echo "== C: proposed fix (standard tbl syntax), built with gcc and with clang"
sed -i 's/tbl\.16b v0, { v0 }, v1/tbl v0.16b, { v0.16b }, v1.16b/' paca-gcc/codec/paca_turbo_arm64.S
git -C paca-gcc diff --stat
( cd paca-gcc && make clean > /dev/null 2>&1; make -j4 > build2.log 2>&1; echo "patched, gcc: exit $? warnings $(grep -c 'warning:' build2.log)" )
git -C paca worktree add -q --detach ../paca-tblclang d49c133; cp paca-gcc/codec/paca_turbo_arm64.S paca-tblclang/codec/
( cd paca-tblclang && make -j4 CC=clang > build.log 2>&1; echo "patched, clang: exit $? warnings $(grep -c 'warning:' build.log)" )
PG=$W/paca-gcc/codec/paca; PT=$W/paca-tblclang/codec/paca
for f in w64k r.txt cxx.exe; do
  "$P" -1 c < $f > $f.u1; "$PG" -1 c < $f > $f.g1
  echo "  $f -1: clang-unpatched vs gcc-patched compressed bytes identical: $(cmp -s $f.u1 $f.g1 && echo yes || echo no);" \
       "gcc-patched decodes the clang stream: $("$PG" d < $f.u1 | cmp -s - $f && echo ok || echo FAIL);" \
       "clang-patched decodes it: $("$PT" d < $f.u1 | cmp -s - $f && echo ok || echo FAIL)"
done
for l in 1 2 3 4 5 6 7 8 9 10; do rt "$PG" $l r.txt; done

echo "== D: UBSan build, make CC=\"clang -fsanitize=undefined -fno-sanitize=function -g\""
git -C paca worktree add -q --detach ../paca-ub d49c133
( cd paca-ub && make -j4 CC="clang -fsanitize=undefined -fno-sanitize=function -g" > build.log 2>&1; echo "ubsan build exit $?" )
U=$W/paca-ub/codec/paca; seq 1 300000 > nums.txt
for f in r.txt nums.txt w64k cxx.exe; do for l in 1 3 6 8 9 10; do
  "$U" -$l c < $f > u.p 2> u.c; "$U" d < u.p > u.o 2> u.d; ok=$(cmp -s $f u.o && echo ok || echo FAIL)
  echo "  $f -$l round trip $ok; compress: $(grep -c 'runtime error' u.c) reports; decompress: $(grep -c 'runtime error' u.d) reports"
  cat u.c u.d | grep 'runtime error' | sed -E 's/0x[0-9a-f]+/ADDR/g; s/^.*codec\//codec\//; s/^.*compiler\//compiler\//' >> ub-all.txt
done; done
echo "== D: distinct reports (location: kind), with count"
sed -E "s/for type '([^']*)'.*/for type '\1'/" ub-all.txt | sort | uniq -c | sort -rn | head -40
echo "== D: the same build without -fno-sanitize=function"
git -C paca worktree add -q --detach ../paca-ubf d49c133
( cd paca-ubf && make -j4 CC="clang -fsanitize=undefined -g" > build.log 2>&1; echo "build exit $?" )
for l in 3 6 8 9; do "$W/paca-ubf/codec/paca" -$l c < r.txt > f.p 2> f.c; c=$?; "$W/paca-ubf/codec/paca" d < f.p > f.o 2> f.d; echo "  -$l c_exit=$c d_exit=$? round trip $(cmp -s r.txt f.o && echo ok || echo FAIL); $(grep -m1 'runtime error' f.c f.d | sed -E 's/0x[0-9a-f]+/ADDR/g' | cut -c1-160)"; done

echo "== F: make test-c with a codec/paca that writes garbage"
git -C paca worktree add -q --detach ../paca-tc d49c133
printf '#!/bin/sh\n# stand-in for a broken codec: writes the same garbage for c and d\nfor last; do :; done\necho garbage > "$last"\n' > paca-tc/codec/paca; chmod +x paca-tc/codec/paca
( cd paca-tc && make test-c; echo "make test-c exit $?" )

echo "== done"; cd /; rm -rf "$W"
IN
