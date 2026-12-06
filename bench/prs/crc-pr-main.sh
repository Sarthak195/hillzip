#!/bin/bash
# Evidence for the orig_crc32 check PR. Run as hzext on hzp2. B=base binary, P=patched binary.
W=~/pr/crc; IN=~/pr/in; B=~/pr/base/codec/paca; P=$W/src/codec/paca; mkdir -p $W/e; cd $W/e
cat > crc.py <<'PY'
import sys, struct
T = []
for i in range(256):
    c = i
    for _ in range(8): c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
    T.append(c)
def crc32c(b):
    c = 0xFFFFFFFF
    for x in b: c = T[(c ^ x) & 0xFF] ^ (c >> 8)
    return c ^ 0xFFFFFFFF
mode, stream = sys.argv[1], sys.argv[2]
s = bytearray(open(stream, 'rb').read())
le = lambda o: struct.unpack_from('<I', s, o)[0]
if mode == 'tamper':
    struct.pack_into('<I', s, 16, le(16) ^ 0xFFFFFFFF)
    struct.pack_into('<I', s, 28, crc32c(s[:28]))
    open(sys.argv[3], 'wb').write(s)
elif mode == 'check':   # stored orig crc vs crc32c(file)
    d = open(sys.argv[3], 'rb').read()
    print("ok" if le(16) == crc32c(d) else "MISMATCH")
PY
echo "== 1. w64k decode (c with base encoder, d with each)"
for l in 3 4 5 6 7 8 9 10; do
  timeout 120 $B -$l c < $IN/w64k > w.p
  timeout 120 $B d < w.p > w.ob 2>/dev/null; rb=$?; cmp -s w.ob $IN/w64k && mb=same || mb=DIFF
  timeout 120 $P d < w.p > w.op 2> w.err; rp=$?; cmp -s w.op $IN/w64k && mp=same || mp=DIFF
  echo "-$l base d_exit=$rb out=$mb | patched d_exit=$rp out=$mp stderr='$(cat w.err)'"
done
echo "== 2. tampered stored CRC (header re-signed), readme.md"
for l in 2 3 6 8 9 10; do
  timeout 120 $B -$l c < $IN/readme.md > r.p; python3 crc.py tamper r.p r.t
  timeout 120 $B d < r.t > r.ob 2>/dev/null; rb=$?
  timeout 120 $P d < r.t > r.op 2> r.err; rp=$?
  echo "-$l base d_exit=$rb | patched d_exit=$rp stderr='$(cat r.err)'"
done
echo "== 2b. tampered via paca d in out file mode, -9 tar chunk"
head -c 3000000 $IN/tar50M > t3; for l in 3 9 10; do timeout 300 $B -$l c t3 t3.p; python3 crc.py tamper t3.p t3.t; timeout 120 $B d t3.t t3.ob 2>/dev/null; rb=$?; timeout 120 $P d t3.t t3.op 2>t3.err; rp=$?; echo "-$l base d_exit=$rb | patched d_exit=$rp stderr='$(cat t3.err)'"; done
echo "== 2c. -1 (PTB5): payload bit flip still rejected, no orig crc"
timeout 60 $P -1 c < $IN/readme.md > p1.p; head -c 4 p1.p; echo
echo "== 3. round trips (patched; base alongside), levels -1..-10"
: > empty; printf x > one; printf '' | head -c 0 > e2
for f in $IN/readme.md $IN/seq.txt $IN/cxx.exe empty one; do
  for l in 1 2 3 4 5 6 7 8 9 10; do
    timeout 300 $P -$l c $f f.p; ce=$?
    timeout 300 $P d f.p f.o 2>f.err; de=$?; cmp -s f.o $f && m=same || m=DIFF
    timeout 300 $B -$l c $f g.p; timeout 300 $B d g.p g.o 2>/dev/null; be=$?; cmp -s g.o $f && bm=same || bm=DIFF
    # encoder crc check on patched encoder streams
    if [ $l -ne 1 ] && [ -s $f ]; then ck=$(python3 crc.py check f.p $f); else ck=na; fi
    cmp -s f.p g.p && sp=streams_identical || sp=streams_differ
    echo "$(basename $f) -$l patched c=$ce d=$de $m | base d=$be $bm | storedcrc=$ck $sp"
  done
done
