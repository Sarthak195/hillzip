#!/bin/bash
# Runs after this VM's benchmark chain (waits for v4-chain.done): the paca v4 malformed-input fuzz
# (fuzz-paca-v4-vm.sh) as hzext for the levels given, holding the scoring lock so nothing else runs meanwhile.
# The tenth seed is the first 1 MiB of the blind MinGW slice, which holds the byte where paca's -9 output first went wrong.
# usage: bash chain-v4-fuzz.sh "<levels>" [cases per family, seed and level] [round tag for the output names]
cd ~/cmp4 || exit 1
while [ ! -f v4-chain.done ]; do sleep 20; done
F=/home/hzext/v4fuzz; sudo rm -rf $F; sudo mkdir -p $F; sudo cp fuzz-paca-v4-vm.sh $F/
sudo bash -c "head -c 1048576 /srv/fresh/mingw-w64-gcc-tar-first50M > $F/seed-mingw"; sudo chown -R hzext:hzext $F
sudo -u hzext -H bash -c "cd $F && flock /opt/hzbench env SEED_MINGW=$F/seed-mingw bash fuzz-paca-v4-vm.sh /home/hzext/ext-paca/paca-v4-clang ${2:-300} '$1'" > v4-fuzz${3:+-$3}.txt 2>&1
touch v4-fuzz${3:+-$3}.done
