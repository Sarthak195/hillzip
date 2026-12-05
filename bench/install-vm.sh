#!/bin/bash
# Run from the main checkout only: installs the trusted scorer on the VM.
# usage: bench/install-vm.sh
set -euo pipefail
cd "$(dirname "$0")"
tar -cf - score-vm.sh cputime.c tracks.env | ssh hzb 'set -e; T=$(mktemp -d); tar -xf - -C $T;
  sudo mkdir -p /opt/hzbench; sudo gcc -O2 -o /opt/hzbench/cputime $T/cputime.c;
  sudo install -m 644 $T/score-vm.sh $T/tracks.env /opt/hzbench/; sudo chown -R root:root /opt/hzbench;
  rm -rf $T; ls -l /opt/hzbench'
