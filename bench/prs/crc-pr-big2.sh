#!/bin/bash
# tar50M: base vs patched, with and without the issue #1 one-line filter fix (basefix/patchfix), so -3..-9 decode correctly.
W=~/pr/crc; IN=~/pr/in; B=~/pr/base/codec/paca; P=$W/src/codec/paca; BF=$W/basefix/codec/paca; PF=$W/patchfix/codec/paca
mkdir -p $W/big2; cd $W/big2
now() { date +%s.%N; }
echo "== unfixed base: does tar50M round-trip?"
for l in 1 3 6 9 10; do timeout 900 $B -$l c $IN/tar50M b$l.p; timeout 300 $B d b$l.p b.o; cmp -s b.o $IN/tar50M && echo "-$l base same" || echo "-$l base DIFF (d_exit=0)"; cmp -s b$l.p ../big/s$l.p && echo "   base stream == patched-encoder stream" ; done
echo "== with issue #1 filter fix: round trips (patchfix) and stream equality with basefix"
for l in 1 2 3 4 5 6 7 8 9 10; do
  timeout 900 $PF -$l c $IN/tar50M s$l.p; ce=$?
  timeout 300 $PF d s$l.p s.o 2>s.err; de=$?; cmp -s s.o $IN/tar50M && m=same || m=DIFF
  timeout 300 $BF d s$l.p sb.o 2>/dev/null; be=$?; cmp -s sb.o $IN/tar50M && bm=same || bm=DIFF
  echo "tar50M -$l patchfix c=$ce d=$de $m | basefix d=$be $bm | packed=$(stat -c %s s$l.p)"
done
rm -f s.o sb.o b.o
spd() { # bin stream
  local best=999 t s e; for i in 1 2 3 4 5; do s=$(now); timeout 300 $1 d $2 /dev/null 2>/dev/null; e=$(now); t=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.3f",b-a}'); best=$(awk -v a=$best -v b=$t 'BEGIN{print (b<a)?b:a}'); done; echo $best; }
echo "== decode speed, output /dev/null, best of 5, streams from fixed encoder (all decode correctly)"
for l in 1 3 6 9 10; do
  b=$(spd $BF s$l.p); p=$(spd $PF s$l.p)
  echo "-$l basefix=$b patchfix=$p overhead_pct=$(awk -v a=$b -v c=$p 'BEGIN{printf "%.1f",(c-a)/a*100}')"
done
echo "== decode speed, unfixed binaries (patched rejects -3..-9 streams after full decode), output /dev/null, best of 5"
for l in 1 3 6 9 10; do
  b=$(spd $B ../big/s$l.p); p=$(spd $P ../big/s$l.p)
  echo "-$l base=$b patched=$p overhead_pct=$(awk -v a=$b -v c=$p 'BEGIN{printf "%.1f",(c-a)/a*100}')"
done
