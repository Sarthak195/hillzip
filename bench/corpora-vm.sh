#!/bin/bash
# Runs ON the bench VM (sudo). Fetches the corpora and writes sha256 manifests.
#   /data/climb : Silesia corpus (12 files, 211,938,580 bytes). The climb scores here.
#   /srv/ho     : held-out set, root-only. Never shown to the climbing agents;
#                 scored only at checkpoints to check that gains generalise.
set -uo pipefail
dl() { curl -fsSL --retry 3 -o "$2" "$1" || echo "WARN: failed $1" >&2; }
T=$(mktemp -d); cd "$T"

mkdir -p /data/climb
if [ ! -f /data/climb/dickens ]; then
  dl http://sun.aei.polsl.pl/~sdeor/corpus/silesia.zip silesia.zip
  [ -s silesia.zip ] || dl https://mattmahoney.net/dc/silesia.zip silesia.zip
  unzip -q -o silesia.zip -d /data/climb
fi
(cd /data/climb && sha256sum * > /data/climb.sha256)

H=/srv/ho; mkdir -p $H/text $H/web $H/bin $H/data
dl https://mattmahoney.net/dc/enwik8.zip enwik8.zip && unzip -q -o enwik8.zip -d $H/text
dl https://corpus.canterbury.ac.nz/resources/large.tar.gz large.tgz && tar -xzf large.tgz -C $H/text
dl https://corpus.canterbury.ac.nz/resources/cantrbry.tar.gz cant.tgz && mkdir -p cant && tar -xzf cant.tgz -C cant \
  && cat cant/* > $H/text/canterbury.cat     # 11 tiny files, concatenated so per-file overhead does not dominate
for u in jquery@3.7.1/dist/jquery.js lodash@4.17.21/lodash.js d3@7.9.0/dist/d3.js \
         react-dom@18.3.1/umd/react-dom.production.min.js bootstrap@5.3.3/dist/css/bootstrap.css \
         three@0.160.0/build/three.module.js; do
  dl "https://unpkg.com/$u" "$H/web/$(basename "$u")"
done
dl https://registry.npmjs.org/react $H/web/npm-react.json
dl https://en.wikipedia.org/wiki/Data_compression $H/web/wiki-data-compression.html
dl https://raw.githubusercontent.com/datasets/airport-codes/main/data/airport-codes.csv $H/data/airport-codes.csv
cp /usr/libexec/gcc/aarch64-linux-gnu/13/cc1 $H/bin/cc1-aarch64
# flatten into one dir for scoring
mkdir -p $H/all && find $H -mindepth 2 -type f ! -path "$H/all/*" -exec cp {} $H/all/ \;
(cd $H/all && sha256sum * > $H.sha256)
chown -R root:root $H && chmod -R go-rwx $H && chmod 755 /data /data/climb && chmod 644 /data/climb/*
mkdir -p /work && chown bench:bench /work
ls -l /data/climb; echo; ls -l $H/all; rm -rf "$T"
