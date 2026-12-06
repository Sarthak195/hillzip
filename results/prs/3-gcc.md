Fixes #3.

`codec/paca_turbo_arm64.S` writes six table lookups in the Apple form `tbl.16b v0, { v0 }, v1`, with the arrangement as a suffix on the mnemonic. GNU as rejects this, so the default gcc build on Linux aarch64 stops at `codec/paca_turbo_arm64.o`. This change writes them in the standard form `tbl v0.16b, { v0.16b }, v1.16b`, which GNU as and LLVM both accept. The encoded instructions are unchanged.

## Change

Six lines in `codec/paca_turbo_arm64.S` change, in the same places as in the [base file](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_turbo_arm64.S#L214) (lines 214, 304, 411, 574, 782 and 872):

```diff
-    tbl.16b v0, { v0 }, v1
+    tbl v0.16b, { v0.16b }, v1.16b
```

Nothing else changes. The file already guards its symbol prefix with `#ifdef __APPLE__`, and I found no other Apple-only syntax in it.

## Compatibility

There is no format or API effect. `objdump -d` shows the same 718 instruction words for `paca_turbo_arm64.o` from the base clang build, the patched clang build and the patched gcc build, and `.text` is 2872 bytes in all three.

## Testing

Linux aarch64: GCP c4a-standard-2 (Neoverse-V2), Ubuntu 24.04, gcc 13.3.0, clang 18.1.3.

- Base `make` with gcc exits 2 with exactly the six `unknown mnemonic` errors. Patched `make` with gcc exits 0 (21 warnings, the ones already present). Patched `make CC=clang` exits 0 with 0 warnings.
- CMake 3.28.3 with gcc: the patched tree builds, and the base tree fails with the same six errors.
- On paca's README.md, MinGW `c++.exe` (3,303,828 bytes, from #1) and the first 50 MB of the MinGW package tar, the gcc-built `-1` streams (7,701, 2,105,264 and 26,081,430 bytes) are byte-identical to those of the base clang and patched clang builds. The gcc binary decodes the base streams exactly and round-trips all three. It also round-trips README.md at every level from `-1` to `-10`.
- `make test-c` with the gcc build passes. `verify_all.sh --no-build --fuzz-cases 16` passes all 858 oracle checks, with the C++ and Python bindings included. Rust and Go were skipped because they are not installed.
- Cross-assembly with `clang --target=arm64-apple-macos11` (the Makefile flags, also with `-mcpu=apple-m1`) accepts both the base and the patched file, and the two objects are byte-identical.

## Not tested

- A real macOS toolchain or a link on macOS. Only the cross-assembly above was run.
- x86-64, Windows and MSVC. The file is guarded to aarch64, and CMake skips it on MSVC.
- Other gcc, binutils or clang versions.

## Notes

- `turbo_lab/turbo_dec_arm64.S` has the same six `tbl.16b` lines and is not changed here. It looks like a Darwin-only lab copy: `turbo_lab/Makefile` sets `CC := clang` and `-mcpu=apple-m4`, and I did not find it in the top-level Makefile, CMake or CI.
- No test is added. The CI job "Linux ARM64 (Make + CMake)" already builds with gcc and covers this.
- The 21 gcc warnings are outside this change.
