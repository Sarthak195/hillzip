#!/bin/bash
# final-run.sh <tag> <file or "canterbury">...: serial head-to-head of the final code (hz-max, hz-fast) against
# paca -9, xz -9e and brotli -11, interleaved file by file, on this VM, as user hzext (no sudo) under the exclusive
# scoring lock. Files are copied into hzext's mode-700 home only while they are used; "canterbury" copies the
# 11 Canterbury files of the blind set's folder.
set -u
TAG=$1; shift; D=~/cmp4; cd $D && rm -f fin-$TAG.done
H=$(sudo -u hzext mktemp -d /home/hzext/fin.XXXX); echo "workdir $H"
sudo mkdir -p "$H/data"
for f in "$@"; do
  if [ "$f" = canterbury ]; then sudo bash -c "cp -a /srv/fresh/canterbury/. $H/data/"; else sudo cp -a "$f" "$H/data/"; fi
done
sudo cp -r $D/t-final "$H/t"; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca "$H/paca"; sudo cp $D/compare-multi-vm.sh "$H/"
sudo chown -R hzext:hzext "$H"
sudo -u hzext bash -c "cd $H && flock /opt/hzbench env PACA=$H/paca bash compare-multi-vm.sh $H/data hz-max=$H/t/max hz-fast=$H/t/fast paca-9 xz-9e brotli-11 > out.jsonl 2> out.err"
sudo cp "$H/out.jsonl" "$D/fin-$TAG.jsonl"; sudo cp "$H/out.err" "$D/fin-$TAG.err"; sudo chown bench:bench $D/fin-$TAG.jsonl $D/fin-$TAG.err
sudo rm -rf "$H"
echo "rows $(wc -l < $D/fin-$TAG.jsonl)"; touch $D/fin-$TAG.done
