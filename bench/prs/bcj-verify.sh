# Run as hzext on an aarch64 VM after shipping fix/x86-bcj to ~/pr/bcj/src (see task for the archive|ssh line).
# Long: start detached, e.g. nohup bash bcj-verify.sh > ~/pr/bcj/verify.log 2>&1 &
set -u
W=~/pr/bcj; IN=~/pr/in; B=~/pr/base/codec/paca; P=$W/src/codec/paca
cd $W/src && make -j2 CC=clang >$W/build.log 2>&1 && echo "build ok, warnings: $(grep -c warning $W/build.log)" || { echo BUILD FAILED; exit 1; }
T=$W/t; rm -rf $T; mkdir -p $T; cd $T
echo "== 1. patched round trips"
for f in w64k cxx.exe hang.bin; do for l in 1 2 3 4 5 6 7 8 9 10; do
  s=$(date +%s.%N); timeout 60 $P -$l c $IN/$f a.p; c=$?; timeout 60 $P d a.p a.o; d=$?
  echo "$f -$l c=$c d=$d $(awk -v a=$s -v b=$(date +%s.%N) 'BEGIN{printf "%.1f",b-a}')s diff=$(cmp -l $IN/$f a.o 2>/dev/null | wc -l)"
done; done
for l in 6 8 9; do timeout 300 $P -$l c $IN/at100M a.p; c=$?; timeout 300 $P d a.p a.o; echo "at100M -$l c=$c d=$? diff=$(cmp -l $IN/at100M a.o 2>/dev/null | wc -l)"; done
echo "== 2. compat: base streams, base vs patched decoder"
for f in readme.md seq.txt w64k cxx.exe; do for l in 3 6 8 9 10; do
  timeout 120 $B -$l c $IN/$f b.p; timeout 120 $B d b.p b.ob; timeout 120 $P d b.p b.op
  echo "$f -$l same_decode=$(cmp -s b.ob b.op && echo yes || echo NO) base_vs_orig_diff=$(cmp -l $IN/$f b.ob 2>/dev/null | wc -l)"
done; done
echo "== 3. new streams on base decoder"
for f in w64k cxx.exe; do for l in 3 6 8 9 10; do
  timeout 120 $P -$l c $IN/$f n.p; timeout 120 $B d n.p n.o > n.err 2>&1; d=$?
  echo "$f -$l base_d_exit=$d $(head -c 80 n.err | tr '\n' ' ') diff=$( [ -f n.o ] && cmp -l $IN/$f n.o 2>/dev/null | wc -l)"; rm -f n.o
done; done
echo "== 4. sizes and -9 time"
for f in cxx.exe tar50M; do for l in 6 9; do
  timeout 300 $B -$l c $IN/$f s.b; timeout 300 $P -$l c $IN/$f s.p; echo "$f -$l base=$(stat -c%s s.b) patched=$(stat -c%s s.p)"
done; done
for X in $B $P; do
  /usr/bin/time -f "%e s" -o tc timeout 300 $X -9 c $IN/tar50M z.p; /usr/bin/time -f "%e s" -o td timeout 300 $X d z.p z.o
  echo "$X -9 tar50M c=$(cat tc) d=$(cat td) exact=$(cmp -s $IN/tar50M z.o && echo yes || echo NO)"
done
echo "== repo checks"
cd $W/src && make test-c CC=clang; bash scripts/verify_all.sh --no-build --fuzz-cases 16 > $W/verify_all.log 2>&1; echo "verify_all exit $?"
