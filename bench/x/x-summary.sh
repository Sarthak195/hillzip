#!/bin/bash
# Writes results/x/summary.md from the files in results/x. usage: bash bench/x/x-summary.sh (from the repo root)
cd results/x || exit 1
{
echo "# Extra data sets (after round 4)"
echo
echo "Every codec, file by file, as hzext under the scoring lock: one compress run and three decompress runs, so sizes are exact and speeds rougher than in the main tables. paca-9 is the 7253b5b build, pacanew-9 the 93e6b64 build (2026-12-05). MB/s are input bytes per CPU second. Scripts: bench/x/."
python -I ../../bench/x/x-summary.py x-blindpaca.jsonl x-silesia-pacanew.jsonl x-enwik8.jsonl x-pacatrain.jsonl x-pacaholdout.jsonl x-heldout.jsonl x-newslices.jsonl
echo
echo "## paca on the blind MinGW slice (x-paca-detail.txt)"
echo; echo '```'; cat x-paca-detail.txt; echo '```'
echo
echo "## paca compressions stopped by the watchdog on hzb3 (x-paca-killed.txt)"
echo; echo '```'; cat x-paca-killed.txt 2>/dev/null; echo '```'
echo
echo "## paca's corpus builder on Linux (x-corpus-build.txt)"
echo; echo '```'; cat x-corpus-build.txt; echo '```'
} > summary.md
echo "summary.md: $(wc -l < summary.md) lines"
