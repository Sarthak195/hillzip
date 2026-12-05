#!/bin/bash
# hzb2: the held-out folder (15 files, enwik8 included), then paca's own corpus (built earlier by bench/x/x-corpus.py at
# 93e6b64 as hzext; train and holdout splits, run separately because they share file names).
cd ~/cmp4 || exit 1
echo 600 > v4-limit; nohup bash v4-watchdog.sh > /dev/null 2>&1 &
bash v4-run.sh heldout /srv/ho/all
bash v4-run.sh pacatrain /home/hzext/ext-paca/paca-new/corpora/train
bash v4-run.sh pacaholdout /home/hzext/ext-paca/paca-new/corpora/holdout
touch v4-chain.done
