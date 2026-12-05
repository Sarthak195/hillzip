#!/bin/bash
# hzb3: the blind set (three 50 MB slices), then the two new slices that every codec finished in bench/x, then the MinGW
# slice at 100 MB that no paca build finished compressing, with a 300 s limit for paca v4 there.
cd ~/cmp4 || exit 1
echo 600 > v4-limit; nohup bash v4-watchdog.sh > /dev/null 2>&1 &
bash v4-run.sh blind /srv/fresh/wiki-enwik9-at500M /srv/fresh/linux-6.12-tar-at500M /srv/fresh/mingw-w64-gcc-tar-first50M
bash v4-run.sh newslices /srv/x/wiki-enwik9-at900M /srv/x/linux-6.12-tar-at1000M
echo 300 > v4-limit
bash v4-run.sh mingw100 /srv/x/mingw-w64-gcc-tar-at100M
touch v4-chain.done
