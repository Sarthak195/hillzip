#!/bin/bash
# Round 4 check on hzb3: the blind MinGW slice and Silesia's nci, samba, sao, ooffice and xml (new fast, paca -9, brotli -11).
cd ~/cmp4 || exit 1
bash r4-run.sh mingw /srv/fresh/mingw-w64-gcc-tar-first50M
bash r4-run.sh s3 /data/climb/nci /data/climb/samba /data/climb/sao /data/climb/ooffice /data/climb/xml
touch r4.done
