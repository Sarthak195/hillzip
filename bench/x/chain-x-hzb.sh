#!/bin/bash
# hzb: both paca builds on the three blind files (does 93e6b64 still corrupt the MinGW slice?), then all six codecs on
# enwik8 (paca's own second benchmark file), then the byte-level detail of the MinGW round trip for both builds.
cd ~/cmp4 || exit 1
CODECS="paca-9 pacanew-9" bash x-run.sh blindpaca /srv/fresh/wiki-enwik9-at500M /srv/fresh/linux-6.12-tar-at500M /srv/fresh/mingw-w64-gcc-tar-first50M
bash x-run.sh enwik8 /srv/ho/all/enwik8
bash x-paca-detail.sh > x-paca-detail.txt 2>&1
touch x-chain.done
