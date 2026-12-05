#!/bin/bash
# The blind MinGW slice (first 50 MB of the tar in mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst), which paca 7253b5b
# and 93e6b64 -9 decoded to wrong output with exit code 0: exit codes, sizes, first differing byte and the number of
# differing bytes for the 7253b5b build at -9 and the v4 build at -1 -6 -8 -9 -10; the tar member that holds byte
# 349,380; and the same round trip on two windows that contain that byte (the first 1 MiB, and 64 KiB around it).
H=$(sudo -u hzext mktemp -d /home/hzext/pd.XXXX)
sudo cp /srv/fresh/mingw-w64-gcc-tar-first50M $H/in; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca $H/paca-7253b5b
sudo cp /home/hzext/ext-paca/paca-v4-clang/codec/paca $H/paca-v4; sudo chown -R hzext:hzext $H
sudo -u hzext flock -s /opt/hzbench bash -s "$H" <<'IN'
cd "$1"
echo "== tar members around byte 349,380 (GNU tar block numbers x 512 = header offset)"
tar -tvR -f in 2>/dev/null | awk '{b=$2; sub(":","",b); off=b*512; if (off<=349380) last=$0; else if (!shown) {print "holds it: " last; print "next:     " $0; shown=1}}'
head -c 1048576 in > w1m; tail -c +$((349380 - 32768 + 1)) in | head -c 65536 > w64k
for spec in "paca-7253b5b 9" "paca-v4 1" "paca-v4 6" "paca-v4 8" "paca-v4 9" "paca-v4 10"; do
  set -- $spec; b=$1; l=$2
  for f in in w1m w64k; do
    s=$(date +%s.%N); ./$b -$l c < $f > $f.pc 2> c.err; c=$?; e=$(date +%s.%N)
    ./$b d < $f.pc > $f.out 2> d.err; d=$?
    n=$(cmp -l $f $f.out 2>/dev/null | wc -l); first=$(cmp $f $f.out 2>/dev/null | head -1 | sed 's/.*byte \([0-9]*\).*/\1/')
    sz=$(stat -c %s $f.out); echo "$b -$l $f: c_rc=$c d_rc=$d in=$(stat -c %s $f) packed=$(stat -c %s $f.pc) out=$sz differing_bytes=$n first_diff_byte_1based=${first:-none} c_sec=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f", b-a}') $(head -c 160 c.err d.err | tr '\n' ' ')"
  done
done
IN
sudo rm -rf $H
