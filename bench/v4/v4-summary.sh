#!/bin/bash
# Writes results/v4/summary.md from the files in results/v4 (run from the repo root): per data set, every codec's
# total bytes, CPU speeds and round trips, then bytes per file (bench/x/x-summary.py); then the MinGW detail, the
# compressions the watchdog stopped, the builds and the fuzz reports.
cd results/v4 || exit 1
{
echo "# paca v4 (d49c133), measured after the submission"
echo
echo "Every codec, file by file, as hzext under the scoring lock: one compress run and three decompress runs, so sizes are exact and speeds rougher than in the main tables. pv4-N is paca v4 at level N (clang build, as published, no flags added), paca-9 the 7253b5b build used in the main tables, hz-max and hz-fast main's code. MB/s are input bytes per CPU second; a row marked BROKEN did not round-trip or was stopped (see the watchdog section). Scripts: bench/v4/."
python -I ../../bench/v4/v4-summary.py v4-silesia.jsonl v4-heldout.jsonl v4-blind.jsonl v4-newslices.jsonl v4-mingw100.jsonl v4-pacatrain.jsonl v4-pacaholdout.jsonl
echo
echo "## The blind MinGW slice, paca builds and levels (v4-detail.txt)"
echo; echo '```'; cat v4-detail.txt; echo '```'
echo
echo "## Root-cause test: the x86 BCJ skip test flipped to LZMA's (v4-bcjfix.txt, bench/v4/bcjfix-test.sh)"
echo; echo '```'; cat v4-bcjfix.txt; echo '```'
echo
echo "## paca v4 compressions stopped by the watchdog (v4-paca-killed.txt)"
echo; echo '```'; cat v4-paca-killed-*.txt 2>/dev/null || echo "none"; echo '```'
echo
echo "## Builds on the VMs (build-*.txt)"
echo; echo '```'; cat build-hzb.txt; echo '```'
for f in v4-fuzz-*.txt; do
  echo; echo "## Malformed-input fuzz: $f"; echo; echo '```'; cat "$f"; echo '```'
done
} > summary.md
echo "summary.md: $(wc -l < summary.md) lines"
