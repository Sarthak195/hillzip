#!/bin/bash
# hzb: blind Wikipedia slice, then the decoder fuzz (max, max on its portable paths, fast), then its third of Silesia.
cd ~/cmp4 || exit 1
bash final-run.sh wiki /srv/fresh/wiki-enwik9-at500M
[ -d ~/fuzz-findings ] && mv ~/fuzz-findings ~/fuzz-findings.before-final
mkdir -p fz && cp -r t-final/max fz/max && cp -r t-final/max fz/maxc && cp -r t-final/fast fz/fast
flock /opt/hzbench bash -c '( bash fuzz-vm.sh ~/cmp4/fz/max 480 > fuzz-max.txt 2>&1 & bash fuzz-vm.sh ~/cmp4/fz/maxc 480 -U__aarch64__ > fuzz-maxc.txt 2>&1 & bash fuzz-vm.sh ~/cmp4/fz/fast 480 > fuzz-fast.txt 2>&1 & wait )'
ls ~/fuzz-findings 2> /dev/null | head > fuzz-findings.txt
bash final-run.sh s1 /data/climb/mozilla /data/climb/dickens /data/climb/x-ray
touch chain.done
