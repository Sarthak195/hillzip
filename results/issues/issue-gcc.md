# Linux aarch64: default gcc build fails, GNU as rejects tbl.16b in paca_turbo_arm64.S

On Linux aarch64 the default `make` uses gcc, and GNU as rejects the Apple arrangement-suffix form `tbl.16b v0, { v0 }, v1` at six lines of `codec/paca_turbo_arm64.S`. The build stops with `Error 1`. With the instruction written in the standard form `tbl v0.16b, { v0.16b }, v1.16b`, the gcc build finishes. On the three inputs tried, the gcc-built `-1` encoder then wrote streams byte-identical to those of the clang build without the change. `make CC=clang` builds today, and clang 18.1.3 accepts both forms on Linux aarch64.

## Environment

- Linux aarch64: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, kernel 7.0.0-1018-gcp
- gcc 13.3.0 and clang 18.1.3 (only these two versions were tried)
- This repository at d49c133aa4135e4f18faa2f7c0c2eee39333343d (paca v4), fresh clone
- Needs git, make, gcc (`cc` must be gcc) and clang
- Not tested: macOS, x86-64, Windows, other gcc or binutils versions, other clang versions, and the CMake build (`CMakeLists.txt` lines 60-62 compile the same `.S` file for non-MSVC aarch64, see Notes)

## Steps to reproduce

This block is condensed from the commands that were run: one worktree per build, `make -j4`, and `README.md` as the input. The 64 KiB sample and the 3.3 MB executable are not in this block (see "What was verified").

```bash
git clone https://github.com/runablehq/paca && cd paca
git checkout -q d49c133aa4135e4f18faa2f7c0c2eee39333343d
git worktree add -q --detach ../paca-gcc d49c133aa4135e4f18faa2f7c0c2eee39333343d
git worktree add -q --detach ../paca-tblclang d49c133aa4135e4f18faa2f7c0c2eee39333343d
cp README.md ../r.txt

# 1. default build (gcc) of the unchanged tree: fails
( cd ../paca-gcc && make -j4 > build.log 2>&1; echo "make exit $?"; grep -E 'Error|error:' build.log )

# 2. workaround: clang builds the unchanged tree without warnings
make -j4 CC=clang > build-clang.log 2>&1; echo "make CC=clang exit $? warnings $(grep -c 'warning:' build-clang.log)"

# 3. suggested fix, then a gcc build and a clang build of the changed file
sed -i 's/tbl\.16b v0, { v0 }, v1/tbl v0.16b, { v0.16b }, v1.16b/' ../paca-gcc/codec/paca_turbo_arm64.S
git -C ../paca-gcc diff --stat
( cd ../paca-gcc && make clean > /dev/null 2>&1; make -j4 > build2.log 2>&1; echo "patched, gcc: exit $? warnings $(grep -c 'warning:' build2.log)" )
cp ../paca-gcc/codec/paca_turbo_arm64.S ../paca-tblclang/codec/
( cd ../paca-tblclang && make -j4 CC=clang > build.log 2>&1; echo "patched, clang: exit $? warnings $(grep -c 'warning:' build.log)" )

# 4. -1 streams: unchanged clang build vs patched gcc build, and both patched builds decode the clang stream
P=$PWD/codec/paca; PG=$PWD/../paca-gcc/codec/paca; PT=$PWD/../paca-tblclang/codec/paca
"$P" -1 c < ../r.txt > ../r.u1; "$PG" -1 c < ../r.txt > ../r.g1
cmp ../r.u1 ../r.g1 && echo identical
"$PG" d < ../r.u1 | cmp - ../r.txt && echo "gcc-patched decodes ok"
"$PT" d < ../r.u1 | cmp - ../r.txt && echo "clang-patched decodes ok"

# 5. round trip at every level with the patched gcc build
for l in 1 2 3 4 5 6 7 8 9 10; do
  "$PG" -$l c < ../r.txt > ../r.p && "$PG" d < ../r.p | cmp - ../r.txt && echo "-$l ok"
done
```

## Expected

The default `make` builds `codec/paca` on Linux aarch64, as it does with `CC=clang`.

## Actual

Step 1 prints this. The same error text appears in the CI job "Linux ARM64 (Make + CMake)" of https://github.com/runablehq/paca/actions/runs/47529198965.

```
make exit 2
codec/paca_turbo_arm64.S:214: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
codec/paca_turbo_arm64.S:304: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
codec/paca_turbo_arm64.S:411: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
codec/paca_turbo_arm64.S:574: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
codec/paca_turbo_arm64.S:782: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
codec/paca_turbo_arm64.S:872: Error: unknown mnemonic `tbl.16b' -- `tbl.16b v0,{v0},v1'
make: *** [Makefile:74: codec/paca_turbo_arm64.o] Error 1
```

## Cause

The six lines are 214, 304, 411, 574, 782 and 872 of [`codec/paca_turbo_arm64.S`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_turbo_arm64.S#L214), for example:

```
    tbl.16b v0, { v0 }, v1
```

This is the Apple assembler form, with the arrangement as a suffix on the mnemonic. GNU as expects the arrangement on the registers.

On Darwin the top-level Makefile selects clang by default ([`Makefile:10-12`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L10-L12)) and builds the codec through `codec/Makefile` ([`Makefile:52-54`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L52-L54)). That path was not tested. On other systems the Makefile keeps the default `cc`, which is gcc on Ubuntu 24.04. There the assembly file is built on arm64 or aarch64 when `PORTABLE=0`, the default ([`Makefile:58-61`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L58-L61), [`Makefile:73-74`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L73-L74)).

## Suggested fix

Use the standard form on all six lines:

```
sed -i 's/tbl\.16b v0, { v0 }, v1/tbl v0.16b, { v0.16b }, v1.16b/' codec/paca_turbo_arm64.S
```

`git diff --stat` then reports 1 file changed, 6 insertions(+), 6 deletions(-):

```diff
-    tbl.16b v0, { v0 }, v1
+    tbl v0.16b, { v0.16b }, v1.16b
```

## What was verified

With the change applied (step 3 prints `patched, gcc: exit 0 warnings 21` and `patched, clang: exit 0 warnings 0`):

- The gcc build exits 0, and so does the clang build (0 warnings).
- On `README.md` (12,361 bytes), step 4 prints `identical`, `gcc-patched decodes ok` and `clang-patched decodes ok`.
- Step 5 round-trips `README.md` exactly at every level from `-1` to `-10`. Round trips at all levels were run on `README.md` only.

The steps above check `README.md` and the gcc build only. Two more inputs were checked separately with the same commands: a 64 KiB window and the whole 3.3 MB `mingw64/bin/c++.exe` from the MSYS2 package `mingw-w64-x86_64-gcc-16.2.0-7-any.pkg.tar.zst` (window: `tail -c +246981 mingw64/bin/c++.exe | head -c 65536`). For both, the gcc-built `-1` stream was byte-identical to the unchanged clang build's, and both patched builds decoded it exactly. Streams from levels other than `-1` were not compared between gcc and clang builds.

## Notes

- [`README.md:55`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/README.md#L55) says "PACA builds with **0 warnings** across **macOS (ARM64 & x86-64)**, **Linux (ARM64 & x86-64)**, and **Windows (x86-64 MSVC & MinGW)**". That held for clang 18.1.3 here (0 warnings), but not for the default gcc build. With the fix, gcc 13.3.0 prints 21 warnings: 19 `-Wmisleading-indentation` (6 in `codec/paca_fast_lz.c`, at lines 612, 614, 616, 1058, 1062 and 1066, and 13 in `codec/paca_lz.c`), one `-Wunused-but-set-variable` at `codec/paca_fast_lz.c:519`, and one `-Wunknown-pragmas` for `#pragma STDC FP_CONTRACT` at `codec/paca_tensor.c:2`.
- The existing CI job "Linux ARM64 (Make + CMake)" already builds with the default `cc` (gcc 13.3.0, the same version used here). In the linked run its log shows the same 21 warnings before the assembly error. They do not fail the build because `CODEC_CFLAGS` has no `-Werror` ([`Makefile:64`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L64)). Adding `-Werror` there, or adjusting the README sentence, would be options.
- [`CMakeLists.txt:60-62`](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/CMakeLists.txt#L60-L62) adds the same `codec/paca_turbo_arm64.S` for non-MSVC aarch64 builds, so a gcc CMake build on Linux aarch64 probably fails in the same way. This was not tested.
- Workaround until fixed: `make CC=clang`.
- The same CI run has two other failing jobs (Linux x86-64 `test-cpp`, Windows MSVC) that look unrelated to this issue and were not investigated.
