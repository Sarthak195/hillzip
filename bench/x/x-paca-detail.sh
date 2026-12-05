#!/bin/bash
# How each paca build handles the blind MinGW slice: exit codes, sizes, and how many bytes differ after the round trip.
H=$(sudo -u hzext mktemp -d /home/hzext/pd.XXXX)
sudo cp /srv/fresh/mingw-w64-gcc-tar-first50M $H/in; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca $H/paca-7253b5b
sudo cp /home/hzext/ext-paca/paca-new/codec/paca $H/paca-93e6b64; sudo chown -R hzext:hzext $H
for b in paca-7253b5b paca-93e6b64; do echo "== $b"
sudo -u hzext flock -s /opt/hzbench bash -c "cd $H && ./$b -9 c < in > in.pc; echo c_rc=\$?; ./$b d < in.pc > out 2> d.err; echo d_rc=\$?; head -c 300 d.err; stat -c \"%n %s\" in in.pc out; cmp in out | head -2; cmp -l in out 2>/dev/null | wc -l | sed \"s/^/differing bytes: /\""
done; sudo rm -rf $H
