#!/bin/bash
# hzb2: paca's own corpus (corpora/build_corpus.py at 93e6b64, run as hzext; train and holdout splits), the new paca on
# Silesia (paca's first benchmark corpus; the other codecs' Silesia numbers are in results/r3 and results/r4), then the
# held-out folder without enwik8 (which hzb runs).
cd ~/cmp4 || exit 1
sudo cp x-corpus.py /home/hzext/x-corpus.py && sudo chown hzext:hzext /home/hzext/x-corpus.py
sudo -u hzext -H bash -c 'cd /home/hzext/ext-paca/paca-new && rm -rf corpora/train corpora/holdout && timeout 600 python3 -I /home/hzext/x-corpus.py corpora/build_corpus.py; ls -l corpora/train corpora/holdout' > x-corpus-build.txt 2>&1
bash x-run.sh pacatrain /home/hzext/ext-paca/paca-new/corpora/train
bash x-run.sh pacaholdout /home/hzext/ext-paca/paca-new/corpora/holdout
CODECS="pacanew-9" bash x-run.sh silesia-pacanew /data/climb
bash x-run.sh heldout $(sudo find /srv/ho/all -maxdepth 1 -type f ! -name enwik8 | sort)
touch x-chain.done
