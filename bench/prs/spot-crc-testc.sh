set -u; cd ~/pr/spot; IN=~/pr/in; B=~/pr/base/codec/paca
(cd crc-check && make -j2 CC=clang >b.log 2>&1; echo "crc build $? warn $(grep -c warning: b.log)")
P=~/pr/spot/crc-check/codec/paca
for l in 6 9; do timeout 60 $B -$l c $IN/w64k w.p; timeout 60 $B d w.p w.b; bd=$?; timeout 60 $P d w.p w.o 2>w.err; pd=$?; echo "crc w64k -$l: base d=$bd diff=$(cmp -l $IN/w64k w.b|wc -l); patched d=$pd $(cat w.err)"; done
for l in 1 3 9 10; do timeout 60 $P -$l c $IN/readme.md r.p; timeout 60 $P d r.p r.o; echo "crc readme -$l d=$? diff=$(cmp -l $IN/readme.md r.o|wc -l)"; done
cd test-c-exit && make -j2 CC=clang >b.log 2>&1; make test-c; echo "testc real exit $?"
cp codec/paca codec/paca.real; printf '#!/bin/sh\nfor last; do :; done\necho garbage > "$last"\n' > codec/paca; chmod +x codec/paca
make test-c; echo "testc garbage-standin exit $?"; mv codec/paca.real codec/paca
