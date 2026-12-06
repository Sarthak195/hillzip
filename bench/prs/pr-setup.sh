#!/bin/bash
# One-time setup on a PR test VM, run as hzext: shared read-only inputs and an unpatched paca v4 build.
set -u
mkdir -p ~/pr/in && cd ~/pr/in || exit 1
URL=https://repo.msys2.org/mingw/mingw64/mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst; PKG=${URL##*/}
[ -s "$PKG" ] || curl -sSfLO "$URL"
echo "a804b652af7176620c99906e9e58d90f8447838a4489b6cedc451ad8492de201  $PKG" | sha256sum -c --quiet || { echo PKG_SHA_MISMATCH; exit 1; }
zstd -dcq "$PKG" | tar -x -O mingw64/bin/c++.exe > cxx.exe
tail -c +246981 cxx.exe | head -c 65536 > w64k
zstd -dcq "$PKG" | tail -c +100000001 | head -c 1048576 > hang.bin
zstd -dcq "$PKG" | tail -c +100000001 | head -c 50000000 > at100M
zstd -dcq "$PKG" | head -c 50000000 > tar50M
seq 1 300000 > seq.txt
cat > SHA256SUMS <<'S'
0f36486da5c5e1222441926cf0b8068575e59d09c2c8f9605e389748f3f2f413  cxx.exe
bd5e510014af05fba79ee069c3599a769f912c58c29929d5090b1666903a09ed  w64k
e9d64f447e7a303da186d6094dfd700dad0485f51233a77b231d4d9d07ff5626  hang.bin
c67bbe83c76660aa5c6b7567e173ce6871a2ae8f670bb999f6c93a81e8949142  at100M
S
sha256sum -c SHA256SUMS || { echo INPUT_SHA_MISMATCH; exit 1; }
cd ~/pr && rm -rf base && git clone -q https://github.com/runablehq/paca base && git -C base checkout -q d49c133aa4135e4f18faa2f7c0c2eee39333343d
cp base/README.md in/readme.md
(cd base && make -j2 CC=clang > build.log 2>&1; echo "base build exit $? warnings $(grep -c 'warning:' build.log)")
ls -l base/codec/paca in/
chmod -R a-w in base
echo SETUP_DONE
