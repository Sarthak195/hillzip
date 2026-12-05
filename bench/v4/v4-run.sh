#!/bin/bash
# v4-run.sh <tag> <file or dir>...: serial head-to-head on this VM, as user hzext (no sudo), under the exclusive scoring
# lock: hz-max (round 3) and hz-fast (round 4) from main, paca v4 (d49c133, clang build) at -1 -6 -8 -9 -10, xz -9e and
# brotli -11, or only the codecs in $CODECS (paca-9 is the 7253b5b build). One compress run and three decompress runs
# per codec and file (RC=1 RD=3, as in bench/x), so sizes are exact and speeds are rougher than in the main tables.
set -u
TAG=$1; shift; D=~/cmp4; cd $D && rm -f v4-$TAG.done
CODECS=${CODECS:-"hz-max hz-fast pv4-1 pv4-6 pv4-8 pv4-9 pv4-10 xz-9e brotli-11"}
H=$(sudo -u hzext mktemp -d /home/hzext/v4.XXXX); echo "workdir $H"
sudo mkdir -p "$H/data"
for f in "$@"; do if sudo test -d "$f"; then sudo bash -c "cp -a '$f'/. '$H/data/'"; else sudo cp -a "$f" "$H/data/"; fi; done
sudo cp -r $D/t-x "$H/t"; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca "$H/paca"
sudo cp /home/hzext/ext-paca/paca-v4-clang/codec/paca "$H/pacav4"; sudo cp $D/v4-compare.sh "$H/"; sudo chown -R hzext:hzext "$H"
SPECS=""; for c in $CODECS; do case $c in hz-max) SPECS+=" hz-max=$H/t/max";; hz-fast) SPECS+=" hz-fast=$H/t/fast";; *) SPECS+=" $c";; esac; done
sudo -u hzext bash -c "cd $H && flock /opt/hzbench env RC=1 RD=3 PACA=$H/paca PACAV4=$H/pacav4 bash v4-compare.sh $H/data $SPECS > out.jsonl 2> out.err"
sudo cp "$H/out.jsonl" "$D/v4-$TAG.jsonl"; sudo cp "$H/out.err" "$D/v4-$TAG.err"; sudo chown "$(id -un):$(id -gn)" $D/v4-$TAG.jsonl $D/v4-$TAG.err
sudo rm -rf "$H"; echo "v4-$TAG rows $(wc -l < $D/v4-$TAG.jsonl)"; touch $D/v4-$TAG.done
