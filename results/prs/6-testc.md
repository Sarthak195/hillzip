Fixes #6.

The `test-c` recipe joined its commands with `;`, so a failing `paca c`, `paca d` or `cmp` was ignored and the recipe always ended with `PASS` and exit status 0. This change checks each step, prints a `FAIL` line and exits 1 on failure, and adds the corruption case that the recipe banner mentions.

## Change

Only the `test-c` recipe in `Makefile` changes. The original is [lines 87-95](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/Makefile#L87-L95).

- `paca c`, `paca d` and `cmp` each end in `|| { echo "    FAIL (...)"; exit 1; }`, with a distinct message per step.
- The temp dir is removed by a `trap ... EXIT`, so cleanup happens on every path. A failed `mktemp -d` also exits 1.
- New corruption case: copy `out.paca`, overwrite its last byte with `0xFF` (`printf '\377' | dd ... conv=notrunc`), and require `paca d` to exit non-zero. Otherwise the recipe prints `FAIL (C CLI accepted a corrupted stream)`.

The corruption case works because `parse_and_validate_frame` in `codec/paca_codec.c` compares the payload CRC32C in the header (`comp_crc32`) with the bytes after the 32-byte header (see [the check](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/paca_codec.c#L390)). It does not depend on the original-data CRC32C discussed in #2.

## Compatibility

No effect on the file format, the CLI or the library API. Only the behavior of `make test-c` (and so `make test`, which runs it first) changes: it can now fail. The recipe uses POSIX `sh` features only. A failing run exits with make status 2.

## Testing

Linux aarch64, GCP c4a-standard-2 (Neoverse-V2), Ubuntu 24.04, clang 18.1.3.

- `make test-c` with a real clang build: prints `PASS`, exit 0, no temp dirs left behind.
- A short `sh` stand-in for `codec/paca`, as in #6, run at the base commit and with this change:
  - writes `garbage`: base `PASS`, exit 0; patched `FAIL (C CLI round-trip)`, make exit 2.
  - exits 1: base `PASS`, exit 0; patched `FAIL (C CLI compress)`, non-zero exit.
  - exits 0 and writes nothing: base `PASS`; patched `FAIL` at the round-trip step.
  - copies input to output (accepts any stream): patched `FAIL (C CLI accepted a corrupted stream)`.
- `make test`: exit 0 at the base commit and with this change (C, C++17 and Python, 8 tests OK; Rust and Go were skipped because `cargo` and `go` are not installed).
- `scripts/verify_all.sh --no-build --fuzz-cases 16`: exit 0, 143/143 at six levels.

## Not tested

- macOS (BSD `wc` and `dd`), x86-64, and Windows/MSVC shells.
- The Rust and Go test targets.
- A gcc build (only clang was used for `test-c`).

## Known limits

- The corruption byte is a fixed `0xFF`. If the last stream byte were already `0xFF`, the write would change nothing and the recipe would report a loud `FAIL`, not a silent pass. It is currently `0x0a`.
- Any non-zero exit from `paca d` counts as rejection, including a crash.
