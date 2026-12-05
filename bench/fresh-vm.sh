#!/bin/bash
# Build the fresh final test set root-only in /srv/fresh. The rules were fixed before any codec ran on it:
#   wiki  : bytes 500,000,000 to 549,999,999 of enwik9 (enwik8 is its first 100 MB)
#   linux : bytes 500,000,000 to 549,999,999 of the uncompressed linux-6.12.tar
#   mingw : the first 50,000,000 bytes of the uncompressed newest mingw-w64-x86_64-gcc package (MSYS2)
#   canterbury : the 11 Canterbury files, per file (brotli's 2015 method; not blind, held-out has them concatenated)
# usage: bash fresh-vm.sh <mingw package file name>
set -euo pipefail
MINGW=$1; F=/srv/fresh; SRC=/srv/fresh-src
sudo mkdir -p $F $SRC && sudo chmod 700 $F $SRC
echo "free MB on /srv: $(df -BM --output=avail /srv | tail -1)"
get() { sudo test -s "$SRC/$2" || sudo curl -fsSL --retry 3 --max-time 900 -o "$SRC/$2" "$1"; }
get https://mattmahoney.net/dc/enwik9.zip enwik9.zip
get https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.tar.xz linux-6.12.tar.xz
get "https://repo.msys2.org/mingw/mingw64/$MINGW" "$MINGW"
get https://corpus.canterbury.ac.nz/resources/cantrbry.tar.gz cantrbry.tar.gz
sudo bash -c "unzip -p $SRC/enwik9.zip enwik9 | tail -c +500000001 | head -c 50000000 > $F/wiki-enwik9-at500M"
sudo bash -c "xz -dc $SRC/linux-6.12.tar.xz | tail -c +500000001 | head -c 50000000 > $F/linux-6.12-tar-at500M"
sudo bash -c "/opt/base/bin/zstd -dcq $SRC/$MINGW | head -c 50000000 > $F/mingw-w64-gcc-tar-first50M"
sudo mkdir -p $F/canterbury && sudo tar -xzf $SRC/cantrbry.tar.gz -C $F/canterbury
sudo bash -c "cd $SRC && sha256sum enwik9.zip linux-6.12.tar.xz $MINGW cantrbry.tar.gz | sed 's/^/SRC /'; cd $F && find . -type f | sort | while read -r f; do echo \"OUT \$(stat -c %s \"\$f\") \$(sha256sum \"\$f\")\"; done"
echo FRESH-DONE
