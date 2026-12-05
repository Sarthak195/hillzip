#!/bin/bash
# hzb: Silesia (paca's first benchmark corpus) with every codec plus the 7253b5b build at -9 in the same run, then the
# MinGW detail.
cd ~/cmp4 || exit 1
echo 600 > v4-limit; nohup bash v4-watchdog.sh > /dev/null 2>&1 &
CODECS="hz-max hz-fast pv4-1 pv4-6 pv4-8 pv4-9 pv4-10 paca-9 xz-9e brotli-11" bash v4-run.sh silesia /data/climb
bash v4-detail.sh > v4-detail.txt 2>&1
touch v4-chain.done
