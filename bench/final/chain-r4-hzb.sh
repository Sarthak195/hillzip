#!/bin/bash
# Round 4 check on hzb: the blind Wikipedia slice and Silesia's mozilla, dickens and x-ray (new fast, paca -9, brotli -11), then the fast decoder fuzz.
cd ~/cmp4 || exit 1
bash r4-run.sh wiki /srv/fresh/wiki-enwik9-at500M
bash r4-run.sh s1 /data/climb/mozilla /data/climb/dickens /data/climb/x-ray
rm -rf fzr4 && mkdir -p fzr4 && cp -r t-r4/fast fzr4/fast
[ -d ~/fuzz-findings ] && mv ~/fuzz-findings ~/fuzz-findings.before-r4
flock /opt/hzbench bash fuzz-vm.sh ~/cmp4/fzr4/fast 480 > r4-fuzz-fast.txt 2>&1
ls ~/fuzz-findings 2> /dev/null | head > r4-fuzz-findings.txt
touch r4.done
