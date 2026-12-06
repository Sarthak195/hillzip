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
