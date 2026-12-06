set -u; cd ~/pr/spot/gcc-tbl; make -j2 > g.log 2>&1; echo "gcc build exit $? warnings $(grep -c warning: g.log) errors $(grep -c error: g.log)"
for l in 1 6 9; do timeout 60 codec/paca -$l c ~/pr/in/cxx.exe x.p; timeout 60 codec/paca d x.p x.o; echo "gcc cxx -$l d=$? diff=$(cmp -l ~/pr/in/cxx.exe x.o|wc -l)"; done
timeout 60 ~/pr/base/codec/paca -1 c ~/pr/in/cxx.exe y.p; cmp -s x.p y.p; timeout 60 codec/paca -1 c ~/pr/in/cxx.exe x1.p; echo "gcc -1 stream identical to base clang: $(cmp -s x1.p y.p && echo yes || echo NO)"
