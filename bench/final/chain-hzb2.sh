#!/bin/bash
# hzb2: blind Linux source slice, then the ARM vs x86-64 (qemu) portability check, then its third of Silesia.
cd ~/cmp4 || exit 1
bash final-run.sh linux /srv/fresh/linux-6.12-tar-at500M
mkdir -p pt && cp -r t-final/max t-final/fast pt/ && head -c 1048576 /dev/urandom > pt/edge-rand && printf a > pt/edge-1 && : > pt/edge-empty
flock /opt/hzbench bash port-vm.sh ~/cmp4/pt /data/climb/xml /data/climb/ooffice /data/climb/x-ray /data/climb/mr /data/climb/sao /data/climb/reymont ~/cmp4/pt/edge-rand ~/cmp4/pt/edge-1 ~/cmp4/pt/edge-empty > port.txt 2> port.err
bash final-run.sh s2 /data/climb/webster /data/climb/osdb /data/climb/mr /data/climb/reymont
touch chain.done
