#!/bin/bash
# hzb3: three new 50 MB slices cut the same way as the blind set but at other offsets, then all six codecs on them.
cd ~/cmp4 || exit 1
SRC=/srv/fresh-src; F=/srv/x; sudo mkdir -p $F && sudo chmod 700 $F
sudo bash -c "unzip -p $SRC/enwik9.zip enwik9 | tail -c +900000001 | head -c 50000000 > $F/wiki-enwik9-at900M"
sudo bash -c "xz -dc $SRC/linux-6.12.tar.xz | tail -c +1000000001 | head -c 50000000 > $F/linux-6.12-tar-at1000M"
sudo bash -c "/opt/base/bin/zstd -dcq $SRC/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst | tail -c +100000001 | head -c 50000000 > $F/mingw-w64-gcc-tar-at100M"
sudo ls -l $F > x-slices.txt
bash x-run.sh newslices $F
touch x-chain.done
