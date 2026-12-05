#!/bin/bash
# Round 4 check on hzb2: the blind Linux slice and Silesia's webster, osdb, mr and reymont, then the x86-64 portability check of the new fast.
cd ~/cmp4 || exit 1
bash r4-run.sh linux /srv/fresh/linux-6.12-tar-at500M
bash r4-run.sh s2 /data/climb/webster /data/climb/osdb /data/climb/mr /data/climb/reymont
rm -rf ptr4 && mkdir -p ptr4 && cp -r t-r4/fast ptr4/ && cp -r t-final/max ptr4/ && head -c 1048576 /dev/urandom > ptr4/edge-rand && printf a > ptr4/edge-1 && : > ptr4/edge-empty
flock /opt/hzbench bash port-vm.sh ~/cmp4/ptr4 /data/climb/xml /data/climb/ooffice /data/climb/x-ray /data/climb/mr /data/climb/sao /data/climb/reymont ~/cmp4/ptr4/edge-rand ~/cmp4/ptr4/edge-1 ~/cmp4/ptr4/edge-empty > r4-port.txt 2> r4-port.err
touch r4.done
