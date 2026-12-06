# Holdout arena: 99.5% of paca -10's saving vs xz -6 comes from two generated files

## Summary

The README labels the holdout arena "Blind Holdout (14.92 MB, 7 unseen domains)" ([README.md:20](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/README.md#L20)) and reports `paca -10` at 1.941 bpb, -11.1% against `xz -6` ([README.md:29](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/README.md#L29)). In the repository's own `codec/arena_v4_results.json`, 449,925 of the 452,154 bytes that `-10` saves against `xz -6` (99.5%) come from two files, `tabular.csv` and `tensors.bin`. The 452,154 figure is a net total: it already subtracts the two files where `-10` is larger than `xz -6` (`binary.macho` and `source.code`). The two files named above are produced by seeded `random.Random` generators in `corpora/build_corpus.py`. This is a suggestion about how the result is reported, not a bug report.

## Environment

The numbers below are computed only from the committed JSON at d49c133aa4135e4f18faa2f7c0c2eee39333343d (paca v4). The JSON's own `environment` block records macOS arm64, `xz` 5.8.4 and `brotli` 1.2.1. The script reads the JSON and runs no codec. Nothing was re-measured, and nothing was tested on macOS, x86-64 or Windows (the steps below were run on Linux aarch64 with Python 3, which is enough because only the JSON is read).

## Steps to reproduce

Requires `curl` and `python3`. This is one block and works from an empty directory.

<details>
<summary>Shell block (includes holdout_share.py, which reads the JSON only and runs no codec)</summary>

```sh
cat > holdout_share.py <<'EOF'
#!/usr/bin/env python3
"""Per-file view of paca's published holdout arena (codec/arena_v4_results.json at d49c133).

Prints, for each holdout file, the bytes paca -10 (and -9) save or lose against xz -6 and brotli -11, the share of
-10's total saving that each file contributes, and the totals with and without the two generated files
(tabular.csv, tensors.bin). Reads only the JSON; runs no codec.

usage: python3 holdout_share.py path/to/arena_v4_results.json
"""
import json
import sys

GENERATED = ("tabular.csv", "tensors.bin")  # written by random.Random generators in corpora/build_corpus.py
REAL = ("binary.macho", "prose.txt", "source.code", "web.html")  # built from real installed files (one copied verbatim, the others rendered or concatenated)
# structured.json mixes real Botocore JSON with a generated JSONL telemetry log, so it is in neither tuple.
CODECS = ("paca-v4-10", "paca-v4-9", "xz-6", "brotli-11")


def main(path):
    with open(path, encoding="utf-8") as f:
        arena = json.load(f)
    codecs = arena["splits"]["holdout"]["codecs"]
    per = {c: {r["file"]: r for r in codecs[c]["files"]} for c in CODECS}
    files = list(per["xz-6"])
    raw = {n: per["xz-6"][n]["raw_bytes"] for n in files}
    size = {c: {n: per[c][n]["compressed_bytes"] for n in files} for c in CODECS}
    saved = {n: size["xz-6"][n] - size["paca-v4-10"][n] for n in files}
    total_saved = sum(saved.values())

    print(f"{'file':<18}{'raw':>10}{'xz-6':>10}{'brotli-11':>11}{'paca-9':>10}{'paca-10':>10}"
          f"{'-10 saves vs xz-6':>19}{'share':>8}")
    for n in files:
        print(f"{n:<18}{raw[n]:>10}{size['xz-6'][n]:>10}{size['brotli-11'][n]:>11}{size['paca-v4-9'][n]:>10}"
              f"{size['paca-v4-10'][n]:>10}{saved[n]:>19}{100 * saved[n] / total_saved:>7.1f}%")
    gen = sum(saved[n] for n in GENERATED)
    print(f"\n-10 saves {total_saved} bytes vs xz-6 on the holdout; {gen} of them "
          f"({100 * gen / total_saved:.1f}%) come from {' and '.join(GENERATED)}.")

    rest = [n for n in files if n not in GENERATED]
    rest_raw = sum(raw[n] for n in rest)
    print(f"\nWithout {' and '.join(GENERATED)} ({len(rest)} files, {rest_raw} bytes), bits per byte:")
    for c in CODECS:
        tot = sum(size[c][n] for n in rest)
        print(f"  {c:<11} {tot:>9} bytes  {8 * tot / rest_raw:.4f} bpb")
    for c in CODECS:
        tot_all = sum(size[c][n] for n in files)
        print(f"  all 7 files: {c:<11} {tot_all:>9} bytes  {8 * tot_all / sum(raw.values()):.4f} bpb")

    real_raw = sum(raw[n] for n in REAL)
    print(f"\nOnly the files built from real installed files ({', '.join(REAL)}; {real_raw} bytes):")
    for c in CODECS:
        tot = sum(size[c][n] for n in REAL)
        print(f"  {c:<11} {tot:>9} bytes  {8 * tot / real_raw:.4f} bpb")


if __name__ == "__main__":
    main(sys.argv[1])
EOF
curl -sSLO https://raw.githubusercontent.com/runablehq/paca/d49c133aa4135e4f18faa2f7c0c2eee39333343d/codec/arena_v4_results.json
python3 holdout_share.py arena_v4_results.json
```

</details>

## Actual

Output (sizes in bytes; "-10 saves vs xz-6" is negative where `-10` is larger):

```
file                     raw      xz-6  brotli-11    paca-9   paca-10  -10 saves vs xz-6   share
binary.macho         2338368    692008     716871    707700    707700             -15692   -3.5%
prose.txt            2097152    502092     496388    509135    498107               3985    0.9%
source.code          2097152    340488     335044    353453    350400              -9912   -2.2%
structured.json      2097152    206840     197471    200447    188909              17931    4.0%
tabular.csv          2097152    383336     390678    199436    199436             183900   40.7%
tensors.bin          2097152   1633772    1648895   1367747   1367747             266025   58.8%
web.html             2097152    313204     305834    319370    307287               5917    1.3%

-10 saves 452154 bytes vs xz-6 on the holdout; 449925 of them (99.5%) come from tabular.csv and tensors.bin.

Without tabular.csv and tensors.bin (5 files, 10726976 bytes), bits per byte:
  paca-v4-10    2052403 bytes  1.5306 bpb
  paca-v4-9     2090105 bytes  1.5588 bpb
  xz-6          2054632 bytes  1.5323 bpb
  brotli-11     2051608 bytes  1.5301 bpb
  all 7 files: paca-v4-10    3619586 bytes  1.9406 bpb
  all 7 files: paca-v4-9     3657288 bytes  1.9608 bpb
  all 7 files: xz-6          4071740 bytes  2.1831 bpb
  all 7 files: brotli-11     4091181 bytes  2.1935 bpb

Only the files built from real installed files (binary.macho, prose.txt, source.code, web.html; 8629824 bytes):
  paca-v4-10    1863494 bytes  1.7275 bpb
  paca-v4-9     1889658 bytes  1.7517 bpb
  xz-6          1847792 bytes  1.7129 bpb
  brotli-11     1854137 bytes  1.7188 bpb
```

In short:

- All 7 files: `-10` is 1.9406 bpb against 2.1831 for `xz -6` (-11.1%), which matches the README.
- Without the two generated files: `-10` is 1.5306 bpb, `xz -6` is 1.5323 and `brotli -11` is 1.5301. That is near parity (`-10` is within 0.2% of `xz -6` in bytes). This five-file subtotal still includes `structured.json`, which contains a generated JSONL log, and on which `-10` saves 17,931 bytes against `xz -6`.
- On the four files built from real installed files (binary.macho, prose.txt, source.code, web.html): `-10` is 1.7275 bpb, `xz -6` is 1.7129 and `brotli -11` is 1.7188. Here `-10` is the largest of the three.

## Cause

`tensors.bin` and `tabular.csv` are written from seeded `random.Random` generators in `corpora/build_corpus.py`:

- [`_generate_tensors`, lines 466-532](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L466-L532), called with holdout seed 9871 from [`build_tensors`, line 537](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L535-L537)
- [`_generate_tabular_holdout`, lines 594-637](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L594-L637), called with seed 8309 from [`build_tabular`, line 642](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L640-L642)

The module docstring ([lines 10-13](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L10-L13)) already describes them as "realistic deterministic scientific ML tensors (FP32/BF16) and relational tabular database records", so the generation is documented in the corpus builder. The README table does not say it. `structured.json` is a mix of real Botocore JSON and a generated JSONL log ([lines 266-374](https://github.com/runablehq/paca/blob/d49c133aa4135e4f18faa2f7c0c2eee39333343d/corpora/build_corpus.py#L266-L374)), so I left it out of both the "real" and the "generated" groups. It is included in the five-file subtotal.

## Suggested changes (reporting only)

1. Show per-file results, or a subtotal without the generated files, next to the 1.941 bpb headline.
2. Label generated domains in the README table, for example "5 real + 2 generated".
3. Optionally, say that the holdout files come from the same generator script as the training files (different seeds, and a different tabular schema and tensor distributions).

This only concerns how the headline is reported. The measurements in the JSON are not disputed. Seeded generators are a reasonable way to cover tensor and tabular data. The suggestion is that the headline should make clear how much of the gain comes from those two files.

## Notes

- This file-level view uses only the published JSON. Absolute sizes may differ for other `xz` or `brotli` builds, but I did not check that.

