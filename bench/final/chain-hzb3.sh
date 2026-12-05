#!/bin/bash
# hzb3: blind MinGW slice plus Canterbury per file, then held-out sizes (root-only data), then its third of Silesia.
cd ~/cmp4 || exit 1
bash final-run.sh mingw /srv/fresh/mingw-w64-gcc-tar-first50M canterbury
mkdir -p bin && for t in max fast; do (cd t-final/$t && make -s clean > /dev/null && make -s) && cp t-final/$t/build/hz bin/$t-hz; done
flock /opt/hzbench sudo bash -c "mkdir -p /root/hz-ho-results && bash $HOME/cmp4/ho-sizes-root.sh $HOME/cmp4/bin > /root/hz-ho-results/final-sizes.jsonl"
bash final-run.sh s3 /data/climb/nci /data/climb/samba /data/climb/sao /data/climb/ooffice /data/climb/xml
touch chain.done
