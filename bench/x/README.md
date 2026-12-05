# Extra data sets (after round 4)

One more measurement pass, run after the last round with no code change, on more data and on paca's newest commit.
The results are in [`results/x/`](../../results/x/).

- `build-paca-new.sh`: builds upstream paca at 93e6b64 (2026-12-05) as `hzext`, beside the old 7253b5b build, adding
  only `-D_GNU_SOURCE` (without it, `-std=c11` on glibc hides `posix_memalign` and the build stops).
- `x-compare.sh`: `bench/compare-multi-vm.sh` with run counts from `RC`/`RD` and a second paca build (`pacanew-N`).
- `x-run.sh <tag> <file or dir>...`: hz-max and hz-fast (main's code), paca -9 (both builds), xz -9e and brotli -11, or
  the codecs in `CODECS`, interleaved file by file as `hzext` under the scoring lock. One compress run and three
  decompress runs (the main tables use three and five), so sizes are exact and speeds are rougher.
- `x-corpus.py`: runs each `build_*` function of paca's `corpora/build_corpus.py` on its own, so the domains that need
  macOS fail alone.
- `x-paca-detail.sh`: exit codes, sizes and differing bytes of both paca builds' round trip on the blind MinGW slice.
- `chain-x-hzb.sh`, `chain-x-hzb2.sh`, `chain-x-hzb3.sh`: what each VM ran, in order.
- `x-summary.py`: the tables in `results/x/summary.md`.
- `x-paca-watchdog.sh`: added on hzb3 during the run. It stops any paca compression that runs past 150 s, because paca
  was still compressing the MinGW slice at 100 MB after 400 s of CPU, and logs what it stopped.
- `x-summary.sh`: writes `results/x/summary.md` (run from the repo root).
