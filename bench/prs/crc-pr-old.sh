#!/bin/bash
# Old upstream encoders (7253b5b v3, 93e6b64) -> patched/base v4 decoders; checks header orig_crc32 too.
W=~/pr/crc; IN=~/pr/in; mkdir -p $W/t; cd $W/t
head -c 3000000 $IN/tar50M > tar3M; : > empty; printf x > one
cat > crcchk.py <<'PY'
import sys,struct
T=[]
for i in range(256):
    c=i
    for _ in range(8): c=(c>>1)^0x82F63B78 if c&1 else c>>1
    T.append(c)
def crc(b):
    c=0xFFFFFFFF
    for x in b: c=T[(c^x)&0xFF]^(c>>8)
    return c^0xFFFFFFFF
s=open(sys.argv[1],'rb').read(); d=open(sys.argv[2],'rb').read()
print("ok" if s[:4]==b'PACA' and struct.unpack_from('<I',s,16)[0]==crc(d) else "MISMATCH/NA:"+repr(s[:4]))
PY
for old in 7253b5b 93e6b64; do
  if [ $old = 7253b5b ]; then OB=$W/old-$old/codec/paca; else OB=$W/old-$old/codec/paca; fi
  for f in $IN/readme.md $IN/seq.txt tar3M $IN/cxx.exe empty one; do
    for l in 1 2 3 4 5 6 7 8 9 10; do
      timeout 300 $OB -$l c $f o.p 2>/dev/null || { echo "$old $(basename $f) -$l: encoder unsupported/failed rc=$?"; continue; }
      cr=$(python3 crcchk.py o.p $f)
      for dec in base:$HOME/pr/base/codec/paca patched:$W/src/codec/paca; do
        n=${dec%%:*}; b=${dec#*:}
        timeout 300 $b d o.p o.d 2>/dev/null; rc=$?
        cmp -s o.d $f && m=same || m=DIFF
        printf "%s %s -%s hdrcrc=%s %s rc=%s %s\n" $old $(basename $f) $l "$cr" $n $rc $m
      done
    done
  done
done
