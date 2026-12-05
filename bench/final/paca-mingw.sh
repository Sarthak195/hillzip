#!/bin/bash
# Re-run paca -9 on the blind MinGW slice as hzext and say how the round trip fails (exit codes, sizes, first difference).
while [ ! -f ~/cmp4/chain.done ]; do sleep 10; done
H=$(sudo -u hzext mktemp -d /home/hzext/pm.XXXX)
sudo cp /srv/fresh/mingw-w64-gcc-tar-first50M $H/in; sudo cp /home/hzext/ext-paca/paca-clang/codec/paca $H/paca; sudo chown -R hzext:hzext $H
sudo -u hzext flock -s /opt/hzbench bash -c "cd $H && ./paca -9 c < in > in.pc; echo c_rc=\$?; ./paca d < in.pc > out 2> d.err; echo d_rc=\$?; head -c 300 d.err; stat -c \"%n %s\" in in.pc out; cmp in out | head -2; cmp -l in out 2>/dev/null | wc -l | sed \"s/^/differing bytes: /\""
sudo rm -rf $H; touch ~/cmp4/paca-mingw.done
