#!/bin/bash
# tar50M round trips at -1..-10 (patched) and decode speed base vs patched, best of 3.
W=~/pr/crc; IN=~/pr/in; B=~/pr/base/codec/paca; P=$W/src/codec/paca; mkdir -p $W/big; cd $W/big
now() { date +%s.%N; }
for l in 1 2 3 4 5 6 7 8 9 10; do
  s=$(now); timeout 900 $P -$l c $IN/tar50M s$l.p; ce=$?; e=$(now)
  csec=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.1f",b-a}')
  s=$(now); timeout 300 $P d s$l.p s$l.o 2>s.err; de=$?; e=$(now)
  cmp -s s$l.o $IN/tar50M && m=same || m=DIFF
  echo "tar50M -$l patched c=$ce d=$de $m packed=$(stat -c %s s$l.p) csec=$csec"
  rm -f s$l.o
done
echo "== decode speed (seconds, best of 3; output to file)"
for l in 1 3 6 9 10; do
  for who in base patched; do
    bin=$B; [ $who = patched ] && bin=$P
    best=999
    for i in 1 2 3; do s=$(now); timeout 300 $bin d s$l.p o.tmp 2>/dev/null; e=$(now); t=$(awk -v a=$s -v b=$e 'BEGIN{printf "%.3f",b-a}'); best=$(awk -v a=$best -v b=$t 'BEGIN{print (b<a)?b:a}'); done
    echo "-$l $who best=$best"
  done
done
rm -f o.tmp
