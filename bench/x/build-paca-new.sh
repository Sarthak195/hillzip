#!/bin/bash
# Build upstream paca 93e6b64 (2026-12-05, "cross-OS/cross-arch portability") as hzext, beside the old 7253b5b build,
# with one flag added (-D_GNU_SOURCE, as for the old build: -std=c11 on glibc hides posix_memalign). Prints the binary and a tiny round trip.
sudo -u hzext -H bash -c '
cd /home/hzext/ext-paca/paca && git fetch -q origin && rm -rf ../paca-new && git worktree prune &&
git worktree add -q --detach ../paca-new 93e6b64 && cd ../paca-new && make -C compiler -j4 CC="clang -D_GNU_SOURCE" > build-jit.log 2>&1; cd codec &&
{ make -j4 CC="clang -D_GNU_SOURCE" > ../build.log 2>&1 && echo built-with-clang || { make -j4 > ../build-gcc.log 2>&1 && echo built-with-default-cc; } || { echo BUILD_FAILED; tail -15 ../build.log; }; }
ls -la paca 2>&1 | cut -c1-120; printf "hello paca hello paca hello\n" | ./paca -9 c | ./paca d'
