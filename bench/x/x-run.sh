#!/bin/bash
# x-run.sh <tag> <file or dir>...: serial head-to-head on this VM, as user hzext (no sudo), under the exclusive scoring
# lock: hz-max and hz-fast (main's code: max as of round 3, fast as of round 4), paca -9 built from 7253b5b (paca-9) and
# from 93e6b64 (pacanew-9), xz -9e and brotli -11, or only the codecs in $CODECS. One compress run and three decompress
# runs per codec and file (RC=1 RD=3; the earlier tables used 3 and 5), so speeds are rougher than there; sizes are exact.
set -u
TAG=$1; shift; D=~/cmp4; cd $D && rm -f x-$TAG.done
CODECS=${CODECS:-"hz-max hz-fast paca-9 pacanew-9 xz-9e brotli-11"}
H=$(sudo -u hzext mktemp -d /home/hzext/x.XXXX); echo "workdir $H"
sudo mkdir -p "$H/data"
for f in "$@"; do if sudo test -d "$f"; then sudo bash -c "cp -a '$f'/. '$H/data/'"; else sudo cp -a "$f" "$H/data/"; fi; done
sudo cp -r $D/t-x "$H/t"; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca "$H/paca"
sudo cp /home/hzext/ext-paca/paca-new/codec/paca "$H/pacanew"; sudo cp $D/x-compare.sh "$H/"; sudo chown -R hzext:hzext "$H"
SPECS=""; for c in $CODECS; do case $c in hz-max) SPECS+=" hz-max=$H/t/max";; hz-fast) SPECS+=" hz-fast=$H/t/fast";; *) SPECS+=" $c";; esac; done
sudo -u hzext bash -c "cd $H && flock /opt/hzbench env RC=1 RD=3 PACA=$H/paca PACANEW=$H/pacanew bash x-compare.sh $H/data $SPECS > out.jsonl 2> out.err"
sudo cp "$H/out.jsonl" "$D/x-$TAG.jsonl"; sudo cp "$H/out.err" "$D/x-$TAG.err"; sudo chown "$(id -un):$(id -gn)" $D/x-$TAG.jsonl $D/x-$TAG.err
sudo rm -rf "$H"; echo "x-$TAG rows $(wc -l < $D/x-$TAG.jsonl)"; touch $D/x-$TAG.done
