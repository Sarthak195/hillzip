#!/bin/bash
# Runs ON the bench VM. Builds the latest competitor releases from source with
# the VM's gcc and -march=native (each project's own release optimisation level),
# installs them to /opt/base/bin. gzip stays the distro build (reference only).
set -euxo pipefail
B=$(mktemp -d); cd $B; sudo mkdir -p /opt/base/bin
git clone -q --depth 1 --branch v1.6.0 https://github.com/facebook/zstd
make -s -j8 -C zstd/programs zstd MOREFLAGS="-march=native"
git clone -q --depth 1 --branch v1.2.1 https://github.com/google/brotli
cmake -S brotli -B brotli/out -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-march=native" >/dev/null
cmake --build brotli/out -j8 --target brotli >/dev/null
curl -fsSL -o xz.tgz https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz
tar -xzf xz.tgz && cd xz-5.8.5 && ./configure -q CFLAGS="-O2 -march=native" --disable-shared --disable-doc --disable-nls >/dev/null && make -s -j8 && cd ..
git clone -q --depth 1 --branch v1.10.0 https://github.com/lz4/lz4   # round 6: speed map
make -s -j8 -C lz4/programs lz4 MOREFLAGS="-march=native"
sudo install -m 755 zstd/programs/zstd brotli/out/brotli xz-5.8.5/src/xz/xz lz4/programs/lz4 /opt/base/bin/
for t in zstd brotli xz lz4; do /opt/base/bin/$t --version | head -1; done
rm -rf $B
