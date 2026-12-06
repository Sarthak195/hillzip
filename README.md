# hillzip

Three lossless compressors that AI agents wrote and then improved in a hill-climb that I steered round by round. It is my answer to Runable's "How I use AI" take-home, which began with this Slack message:

> but interestingly I think you can just hill climb a much better compression algorithm using neon now

Each track is measured against a target and must beat it on all three counts: smaller output, faster compression and faster decompression.

| Track | Target | Design |
|---|---|---|
| **ultra** | `paca -10`, the strongest level of [paca](https://github.com/runablehq/paca), Runable's own compressor | max plus a BWT mode for text, chosen per block (added in round 5) |
| **max** | `xz -9e` | LZ77 with an optimal parse and an adaptive binary range coder |
| **fast** | `brotli -11` first; since round 4 also `paca -9`, paca's default level | Huffman literals and FSE sequences with an optimal parse, zstd-style |

## Results

Final measurement, 6 December, after round 5: eight codecs on eight data sets, 694 MB in all. Every file ran alone, timed in CPU time, 3 passes on each of three Google Cloud ARM VMs with 2 cores each, and 3 decompress runs per pass. So every speed is an average of 9 compress and 27 decompress samples, in MB of input per CPU second on one core. Every hz track round-tripped every file in every run. paca's README scores paca on four test corpora it calls arenas: Silesia, enwik8, and two sets of seven small files, Train and Holdout. Silesia and enwik8 here are paca's exact files; most files of Train and Holdout had to be rebuilt (see The data sets and Limits).

### Scorecard

| Track | Target | On Silesia, the data the climb ran on | On the 7 other data sets |
|---|---|---|---|
| **ultra** | paca -10 | **Beats it on all three:** 1.3% smaller, compresses 1.26 times as fast, decompresses 1.20 times as fast | Smaller on 4 (enwik8, the held-out folder, the new slices, the MinGW slice); decompresses faster on 5; compresses faster on 1 |
| **max** | xz -9e | **Beats it on all three:** 7.0% smaller, compresses 1.42 times as fast, decompresses 1.08 times as fast | Smaller on 6 (all but the blind set); compresses faster on 3; decompresses faster on 4 |
| **fast** | paca -9 | **Beats it on all three:** 0.25% smaller, compresses 1.04 times as fast, decompresses 1.40 times as fast | On the 5 sets where paca -9 decoded correctly: bigger on all 5 (by 1.7 to 19%), decompresses faster or level (1.00 times or more) on all 5, compresses faster on 2. On the other 2 (the blind set and the MinGW slice) paca -9 gave wrong output or stalled |
| **fast** | brotli -11 | **Beats it on all three:** 1.6% smaller, compresses 5.4 times as fast, decompresses 2.0 times as fast | Faster on both counts on all 7; smaller only on enwik8 |

### Conclusions

- **Every track meets its goal on Silesia, the data it was tuned on.** ultra is now the smallest of the eight codecs there: 43,300,873 bytes, or 1.634 bits per byte, against paca -10's 43,872,026 bytes and 1.656 bits per byte. Bits per byte (8 x compressed bytes / input bytes) is the unit paca's README uses, and 1.656 is the Silesia figure it reports for -10.
- **Off Silesia, ultra and paca -10 split the data sets.** ultra is smaller on enwik8, paca's other real-data arena (by 1.2%), on the held-out folder (4.1%), the new slices (4.6%) and the MinGW slice (1.9%), and it decompresses faster on five of the seven. It is bigger on paca's Train and Holdout arenas (6.5% and 5.6%) and on the blind set (6.7%).
  - On paca's arenas the whole gap is two generated files, a CSV table and a tensor dump: together they are bigger than the gap. Of the other ten files ultra is smaller on eight; it is bigger on the Train Mac binary (3.1%) and the Holdout JSON file (14%).
  - On the blind set, paca -10 is 12% smaller on the Wikipedia slice, where ultra's block test kept LZ instead of BWT, and 9% smaller on the MinGW package; ultra's Linux source is less than half paca's size.
  - paca -10 compresses plain text much faster: 10.0 MB/s on enwik8 against ultra's 1.9.
- **max holds up best off Silesia.** It is smaller than xz -9e on 6 of the 7 other data sets (by 2.5 to 8.8%) and bigger only on the blind set (2.9%, from the MinGW slice). Off Silesia its speeds against xz are mixed: faster compression on 3 sets, faster decompression on 4.
- **fast beats paca -9 only on Silesia.** On the five other sets where paca -9 finished, paca -9 is smaller, from 1.7% on enwik8 to 19% on its own Train arena, though fast decompresses faster or level on all five. On the blind set and the MinGW slice paca -9 failed (next point). Against brotli -11, fast compresses 4.2 to 5.9 times as fast and decompresses 1.5 to 2.0 times as fast on every set, but is smaller only on Silesia and enwik8.
- **paca -8 and -9 still lose data.** Both decoded the blind MinGW slice to wrong output with exit code 0, and both stalled on the 100 MB MinGW slice (killed at the harness's 300 s time limit), as in the earlier tests below. paca -10 round-tripped every file.
- **fast's lead is the one that depends on Silesia.** fast is smaller than paca -9 only on Silesia, and smaller than brotli -11 only there and on enwik8. ultra and max lead their targets by more on several other data sets than on Silesia, but the blind set is still the weakest case for both.

### The data sets

| Data set | Files | Bytes | What it is | Seen by the climb? |
|---|---:|---:|---|---|
| Silesia | 12 | 211,938,580 | The standard mixed corpus; one of paca's four arenas (exact files) | Yes: every round climbed on it |
| enwik8 | 1 | 100,000,000 | The first 100 MB of English Wikipedia's XML; a paca arena (exact file) | No (held out) |
| paca's Train arena, rebuilt | 7 | 10,547,538 | paca's seven domains; the CSV and tensor files are paca's exact files, the other five are rebuilt (see Limits) | No |
| paca's Holdout arena, rebuilt | 7 | 10,867,793 | The same seven domains, holdout split | No |
| Held-out folder without enwik8 | 14 | 60,544,790 | The three large Canterbury files, the 11 Canterbury files as one file, six JavaScript and CSS files, a JSON file, a CSV, an ARM64 compiler binary, an HTML page | No (held out) |
| Blind set | 3 | 150,000,000 | 50 MB slices of enwik9, the Linux 6.12 source tar and a MinGW-w64 gcc package | No; first measured blind after round 3 |
| New slices | 2 | 100,000,000 | Two more 50 MB slices of enwik9 and the Linux tar | No |
| MinGW slice at 100 MB | 1 | 50,000,000 | A second 50 MB slice of the MinGW package | No |

### Silesia, all eight codecs

Bits per byte = 8 x compressed bytes / input bytes, as paca's README reports it. Speeds: average, then (minimum to maximum) over the 9 or 27 samples. Bold: smallest.

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **43,300,873** | 1.634 | 3.17 (3.06 to 3.29) | 81.5 (78.9 to 83.9) |  |
| hz max | 45,058,932 | 1.701 | 3.19 (3.05 to 3.34) | 103.7 (100.9 to 106.4) |  |
| hz fast | 48,761,595 | 1.841 | 3.53 (3.35 to 3.72) | 693.5 (666.6 to 723.3) |  |
| paca -10 | 43,872,026 | 1.656 | 2.52 (2.42 to 2.61) | 67.9 (65.6 to 69.7) |  |
| paca -9 | 48,882,035 | 1.845 | 3.40 (3.15 to 3.66) | 495.8 (463.7 to 525.1) |  |
| paca -8 | 50,928,725 | 1.922 | 2.50 (2.27 to 2.72) | 699.0 (656.1 to 745.6) |  |
| xz -9e | 48,456,004 | 1.829 | 2.25 (2.06 to 2.48) | 96.1 (92.8 to 100.0) |  |
| brotli -11 | 49,564,563 | 1.871 | 0.65 (0.63 to 0.68) | 353.7 (331.3 to 373.8) |  |

### Every data set: bytes

Bold: the best in each row among the codecs that round-tripped every file of the set. Where hz ultra and hz max are within a few bytes (the blind set, the new slices, the MinGW slice: ultra coded those files as max does), treat the bold as a tie. "wrong output" and "stalled" are paca's failures on the MinGW files (above).

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | **43,300,873** | 45,058,932 | 48,761,595 | 43,872,026 | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 |
| enwik8 (paca arena) | **22,427,954** | 23,251,874 | 25,324,081 | 22,691,012 | 24,911,168 | 26,931,591 | 24,831,648 | 25,742,001 |
| paca's Train arena, rebuilt | 3,005,778 | 3,015,029 | 3,420,634 | **2,823,611** | 2,875,301 | 2,961,404 | 3,291,552 | 3,313,373 |
| paca's Holdout arena, rebuilt | 3,178,705 | 3,178,698 | 3,615,117 | **3,011,453** | 3,061,850 | 3,161,344 | 3,483,912 | 3,498,163 |
| Held-out folder without enwik8 | **14,716,304** | 14,744,005 | 16,039,416 | 15,351,560 | 15,265,174 | 17,342,599 | 15,121,344 | 15,478,540 |
| Blind set (3 slices of 50 MB) | 15,931,028 | 15,931,025 | 16,913,564 | **14,931,886** | wrong output | wrong output | 15,482,124 | 15,959,881 |
| New slices (2 of 50 MB) | 16,808,533 | **16,808,531** | 18,633,944 | 17,628,046 | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 |
| MinGW slice at 100 MB | 12,466,770 | **12,466,769** | 13,831,859 | 12,714,531 | stalled | stalled | 13,258,184 | 13,640,483 |

### Every data set: compression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 3.17 | 3.19 | **3.53** | 2.52 | 3.40 | 2.50 | 2.25 | 0.65 |
| enwik8 (paca arena) | 1.91 | 4.12 | 2.42 | **10.04** | 1.84 | 1.34 | 1.27 | 0.57 |
| paca's Train arena, rebuilt | 0.88 | 1.41 | 4.78 | 1.97 | **5.18** | 4.56 | 3.58 | 0.84 |
| paca's Holdout arena, rebuilt | 0.95 | 1.56 | 4.33 | 2.00 | **5.17** | 4.50 | 3.27 | 0.79 |
| Held-out folder without enwik8 | 1.98 | 2.56 | **3.71** | 2.03 | 2.93 | 2.66 | 2.83 | 0.63 |
| Blind set (3 slices of 50 MB) | 2.91 | 3.01 | **3.32** | 2.96 | wrong output | wrong output | 2.36 | 0.73 |
| New slices (2 of 50 MB) | 3.55 | 4.53 | 3.23 | **11.49** | 3.28 | 1.88 | 1.92 | 0.69 |
| MinGW slice at 100 MB | 2.80 | 2.93 | **3.13** | 1.29 | stalled | stalled | 2.94 | 0.53 |

### Every data set: decompression speed (MB/s, average)

| Data set | hz ultra | hz max | hz fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Silesia (paca arena; the climb ran on it) | 81.5 | 103.7 | 693.5 | 67.9 | 495.8 | **699.0** | 96.1 | 353.7 |
| enwik8 (paca arena) | 47.9 | 84.0 | **647.7** | 40.0 | 323.8 | 594.5 | 94.2 | 342.7 |
| paca's Train arena, rebuilt | 80.3 | 81.6 | 376.9 | 121.1 | 375.8 | **475.1** | 70.4 | 224.9 |
| paca's Holdout arena, rebuilt | 81.4 | 81.5 | 386.1 | 92.7 | 367.1 | **476.5** | 68.5 | 221.3 |
| Held-out folder without enwik8 | 82.1 | 87.3 | **505.5** | 69.2 | 334.4 | 498.3 | 87.9 | 294.0 |
| Blind set (3 slices of 50 MB) | 180.5 | 180.3 | **964.1** | 73.6 | wrong output | wrong output | 173.5 | 650.3 |
| New slices (2 of 50 MB) | 107.8 | 107.8 | **747.0** | 44.6 | 410.3 | 713.7 | 122.4 | 465.1 |
| MinGW slice at 100 MB | 94.4 | 94.3 | **528.8** | 87.1 | stalled | stalled | 83.9 | 299.6 |

### Each track against its target, per data set

Size: difference in compressed bytes; negative means the hz track is smaller. c = compression speed and d = decompression speed, each the hz speed divided by the other codec's (above 1 means hz is faster). paca -8 is shown for comparison; it is not one of the targets.

| Data set | hz ultra vs paca -10 | hz fast vs paca -9 | hz fast vs paca -8 | hz max vs xz -9e | hz fast vs brotli -11 |
|---|---|---|---|---|---|
| Silesia (paca arena; the climb ran on it) | -1.30%, c 1.26x, d 1.20x | -0.25%, c 1.04x, d 1.40x | -4.26%, c 1.41x, d 0.99x | -7.01%, c 1.42x, d 1.08x | -1.62%, c 5.41x, d 1.96x |
| enwik8 (paca arena) | -1.16%, c 0.19x, d 1.19x | +1.66%, c 1.31x, d 2.00x | -5.97%, c 1.80x, d 1.09x | -6.36%, c 3.25x, d 0.89x | -1.62%, c 4.23x, d 1.89x |
| paca's Train arena, rebuilt | +6.45%, c 0.45x, d 0.66x | +18.97%, c 0.92x, d 1.00x | +15.51%, c 1.05x, d 0.79x | -8.40%, c 0.39x, d 1.16x | +3.24%, c 5.69x, d 1.68x |
| paca's Holdout arena, rebuilt | +5.55%, c 0.48x, d 0.88x | +18.07%, c 0.84x, d 1.05x | +14.35%, c 0.96x, d 0.81x | -8.76%, c 0.48x, d 1.19x | +3.34%, c 5.48x, d 1.74x |
| Held-out folder without enwik8 | -4.14%, c 0.97x, d 1.19x | +5.07%, c 1.27x, d 1.51x | -7.51%, c 1.40x, d 1.01x | -2.50%, c 0.90x, d 0.99x | +3.62%, c 5.93x, d 1.72x |
| Blind set (3 slices of 50 MB) | +6.69%, c 0.98x, d 2.45x | paca -9: wrong output | paca -8: wrong output | +2.90%, c 1.28x, d 1.04x | +5.98%, c 4.55x, d 1.48x |
| New slices (2 of 50 MB) | -4.65%, c 0.31x, d 2.42x | +1.98%, c 0.98x, d 1.82x | -4.17%, c 1.72x, d 1.05x | -6.99%, c 2.37x, d 0.88x | +1.73%, c 4.70x, d 1.61x |
| MinGW slice at 100 MB | -1.95%, c 2.17x, d 1.08x | paca -9: stalled | paca -8: stalled | -5.97%, c 1.00x, d 1.12x | +1.40%, c 5.93x, d 1.76x |

<details>
<summary>Full table for every data set, with minimum and maximum speeds</summary>

#### Silesia (paca arena; the climb ran on it): 12 files, 211,938,580 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **43,300,873** | 1.634 | 3.17 (3.06 to 3.29) | 81.5 (78.9 to 83.9) |  |
| hz max | 45,058,932 | 1.701 | 3.19 (3.05 to 3.34) | 103.7 (100.9 to 106.4) |  |
| hz fast | 48,761,595 | 1.841 | 3.53 (3.35 to 3.72) | 693.5 (666.6 to 723.3) |  |
| paca -10 | 43,872,026 | 1.656 | 2.52 (2.42 to 2.61) | 67.9 (65.6 to 69.7) |  |
| paca -9 | 48,882,035 | 1.845 | 3.40 (3.15 to 3.66) | 495.8 (463.7 to 525.1) |  |
| paca -8 | 50,928,725 | 1.922 | 2.50 (2.27 to 2.72) | 699.0 (656.1 to 745.6) |  |
| xz -9e | 48,456,004 | 1.829 | 2.25 (2.06 to 2.48) | 96.1 (92.8 to 100.0) |  |
| brotli -11 | 49,564,563 | 1.871 | 0.65 (0.63 to 0.68) | 353.7 (331.3 to 373.8) |  |

#### enwik8 (paca arena): 1 file, 100,000,000 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **22,427,954** | 1.794 | 1.91 (1.81 to 2.05) | 47.9 (46.7 to 48.6) |  |
| hz max | 23,251,874 | 1.860 | 4.12 (3.90 to 4.41) | 84.0 (79.6 to 91.2) |  |
| hz fast | 25,324,081 | 2.026 | 2.42 (2.30 to 2.57) | 647.7 (633.0 to 672.1) |  |
| paca -10 | 22,691,012 | 1.815 | 10.04 (9.49 to 10.72) | 40.0 (39.3 to 40.3) |  |
| paca -9 | 24,911,168 | 1.993 | 1.84 (1.73 to 2.01) | 323.8 (292.4 to 360.4) |  |
| paca -8 | 26,931,591 | 2.155 | 1.34 (1.21 to 1.53) | 594.5 (553.3 to 655.6) |  |
| xz -9e | 24,831,648 | 1.987 | 1.27 (1.14 to 1.43) | 94.2 (88.3 to 103.3) |  |
| brotli -11 | 25,742,001 | 2.059 | 0.57 (0.54 to 0.61) | 342.7 (275.4 to 398.9) |  |

#### paca's Train arena, rebuilt: 7 files, 10,547,538 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | 3,005,778 | 2.280 | 0.88 (0.87 to 0.89) | 80.3 (79.5 to 81.0) |  |
| hz max | 3,015,029 | 2.287 | 1.41 (1.39 to 1.43) | 81.6 (80.8 to 82.5) |  |
| hz fast | 3,420,634 | 2.594 | 4.78 (4.68 to 4.91) | 376.9 (364.6 to 389.5) |  |
| paca -10 | **2,823,611** | 2.142 | 1.97 (1.94 to 2.01) | 121.1 (118.9 to 122.8) |  |
| paca -9 | 2,875,301 | 2.181 | 5.18 (5.04 to 5.36) | 375.8 (362.7 to 386.0) |  |
| paca -8 | 2,961,404 | 2.246 | 4.56 (4.36 to 4.78) | 475.1 (451.8 to 493.4) |  |
| xz -9e | 3,291,552 | 2.497 | 3.58 (3.38 to 3.76) | 70.4 (69.5 to 71.3) |  |
| brotli -11 | 3,313,373 | 2.513 | 0.84 (0.82 to 0.86) | 224.9 (220.0 to 229.1) |  |

#### paca's Holdout arena, rebuilt: 7 files, 10,867,793 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | 3,178,705 | 2.340 | 0.95 (0.94 to 0.97) | 81.4 (80.3 to 82.2) |  |
| hz max | 3,178,698 | 2.340 | 1.56 (1.53 to 1.58) | 81.5 (80.6 to 82.4) |  |
| hz fast | 3,615,117 | 2.661 | 4.33 (4.21 to 4.43) | 386.1 (372.8 to 398.8) |  |
| paca -10 | **3,011,453** | 2.217 | 2.00 (1.95 to 2.05) | 92.7 (91.1 to 93.6) |  |
| paca -9 | 3,061,850 | 2.254 | 5.17 (4.97 to 5.36) | 367.1 (348.8 to 378.9) |  |
| paca -8 | 3,161,344 | 2.327 | 4.50 (4.22 to 4.74) | 476.5 (452.1 to 494.8) |  |
| xz -9e | 3,483,912 | 2.565 | 3.27 (3.06 to 3.45) | 68.5 (67.6 to 69.4) |  |
| brotli -11 | 3,498,163 | 2.575 | 0.79 (0.77 to 0.81) | 221.3 (216.5 to 225.2) |  |

#### Held-out folder without enwik8: 14 files, 60,544,790 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | **14,716,304** | 1.945 | 1.98 (1.93 to 2.05) | 82.1 (80.6 to 84.0) |  |
| hz max | 14,744,005 | 1.948 | 2.56 (2.47 to 2.67) | 87.3 (85.6 to 89.2) |  |
| hz fast | 16,039,416 | 2.119 | 3.71 (3.55 to 3.92) | 505.5 (487.1 to 524.3) |  |
| paca -10 | 15,351,560 | 2.028 | 2.03 (1.95 to 2.14) | 69.2 (67.4 to 70.8) |  |
| paca -9 | 15,265,174 | 2.017 | 2.93 (2.74 to 3.24) | 334.4 (320.0 to 349.7) |  |
| paca -8 | 17,342,599 | 2.292 | 2.66 (2.45 to 2.93) | 498.3 (474.1 to 527.7) |  |
| xz -9e | 15,121,344 | 1.998 | 2.83 (2.59 to 3.19) | 87.9 (85.8 to 90.5) |  |
| brotli -11 | 15,478,540 | 2.045 | 0.63 (0.60 to 0.66) | 294.0 (279.8 to 306.9) |  |

#### Blind set (3 slices of 50 MB): 3 files, 150,000,000 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | 15,931,028 | 0.850 | 2.91 (2.83 to 3.03) | 180.5 (175.5 to 186.9) |  |
| hz max | 15,931,025 | 0.850 | 3.01 (2.92 to 3.14) | 180.3 (175.4 to 187.1) |  |
| hz fast | 16,913,564 | 0.902 | 3.32 (3.21 to 3.48) | 964.1 (911.0 to 1034.9) |  |
| paca -10 | **14,931,886** | 0.796 | 2.96 (2.85 to 3.11) | 73.6 (71.7 to 74.9) |  |
| paca -9 | 6,032,579 (2 of 3 files) | 0.483 | 7.27 (6.65 to 8.18) | 826.8 (762.6 to 895.7) | wrong output on mingw-w64-gcc-tar-first50M; the other files only |
| paca -8 | 6,288,857 (2 of 3 files) | 0.503 | 2.35 (2.26 to 2.45) | 1164.7 (1078.9 to 1282.5) | wrong output on mingw-w64-gcc-tar-first50M; the other files only |
| xz -9e | 15,482,124 | 0.826 | 2.36 (2.24 to 2.53) | 173.5 (168.0 to 182.4) |  |
| brotli -11 | 15,959,881 | 0.851 | 0.73 (0.72 to 0.75) | 650.3 (604.7 to 707.0) |  |

#### New slices (2 of 50 MB): 2 files, 100,000,000 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | 16,808,533 | 1.345 | 3.55 (3.36 to 3.78) | 107.8 (103.3 to 112.8) |  |
| hz max | **16,808,531** | 1.345 | 4.53 (4.26 to 4.83) | 107.8 (103.8 to 112.8) |  |
| hz fast | 18,633,944 | 1.491 | 3.23 (3.04 to 3.45) | 747.0 (715.5 to 788.0) |  |
| paca -10 | 17,628,046 | 1.410 | 11.49 (10.70 to 12.27) | 44.6 (43.6 to 45.4) |  |
| paca -9 | 18,272,404 | 1.462 | 3.28 (2.98 to 3.67) | 410.3 (376.4 to 446.6) |  |
| paca -8 | 19,445,600 | 1.556 | 1.88 (1.67 to 2.11) | 713.7 (648.0 to 779.5) |  |
| xz -9e | 18,072,652 | 1.446 | 1.92 (1.71 to 2.18) | 122.4 (115.8 to 132.1) |  |
| brotli -11 | 18,317,530 | 1.465 | 0.69 (0.66 to 0.72) | 465.1 (411.5 to 516.4) |  |

#### MinGW slice at 100 MB: 1 file, 50,000,000 bytes

| Codec | Bytes | Bits per byte | Compress MB/s | Decompress MB/s | Note |
|---|---:|---:|---:|---:|---|
| hz ultra | 12,466,770 | 1.995 | 2.80 (2.68 to 2.96) | 94.4 (92.0 to 97.0) |  |
| hz max | **12,466,769** | 1.995 | 2.93 (2.79 to 3.10) | 94.3 (92.1 to 97.1) |  |
| hz fast | 13,831,859 | 2.213 | 3.13 (3.02 to 3.28) | 528.8 (514.4 to 548.0) |  |
| paca -10 | 12,714,531 | 2.034 | 1.29 (1.25 to 1.35) | 87.1 (85.9 to 89.0) |  |
| paca -9 | n/a | n/a | n/a | n/a | stalled on mingw-w64-gcc-tar-at100M |
| paca -8 | n/a | n/a | n/a | n/a | stalled on mingw-w64-gcc-tar-at100M |
| xz -9e | 13,258,184 | 2.121 | 2.94 (2.69 to 3.25) | 83.9 (81.8 to 86.6) |  |
| brotli -11 | 13,640,483 | 2.182 | 0.53 (0.51 to 0.55) | 299.6 (282.2 to 315.7) |  |

</details>

The per-VM averages and every file's bytes are in [`results/r5/final-detail.md`](results/r5/final-detail.md); the raw rows (one per codec, file, pass and VM) are `results/r5/stats-final5-*.jsonl` and `results/r5/stats-arena5-*.jsonl`, and `bench/r5/final-table.py` turns them into these tables.

## Earlier results: rounds 1 to 4 and the paca v4 check

These are the measurements published with the first submission (rounds 1 to 3, then round 4) and the checks made after it. They ran on the earlier 4-core VMs with the code of that time; round 5 changed max and fast and added ultra, so for current numbers use the tables above.

The agents climbed on Silesia (12 files, 212 MB). The blind set is 150 MB that no agent or decision touched: 50 MB slices of Wikipedia (enwik9), the Linux 6.12 source tar and a MinGW-w64 gcc package. They were fixed and checksummed before any codec ran on them, and measured once after round 3, the last planned round. Each cell compares the track with its target on the same machine:

| | Silesia (climbed on, 212 MB) | Blind set (150 MB) |
|---|---|---|
| **max** vs xz -9e | **4.8% smaller**; compresses 23% faster; decompresses 15% faster | 3.0% bigger; compresses 12% faster; decompresses 15% faster |
| **fast** vs brotli -11 | **1.6% smaller**; compresses 3.9 times as fast; decompresses 1.6 times as fast | 8.0% bigger; compresses 3.3 times as fast; decompresses 28% faster |

fast's row is the code after round 4, which I asked for after the blind run to beat paca (below); its blind numbers are a second measurement. max did not change between the blind run and round 5.

**The climb overfit Silesia.** On Silesia both tracks beat their targets on all three counts. On the blind set both still compress and decompress faster than their targets, but neither is smaller. max beats xz on the Wikipedia slice (0.9% smaller) and loses on the Linux source (1.7% bigger) and the MinGW package (5.1% bigger). fast is bigger than brotli on all three files: round 3's fast, measured once, was 7.0% bigger in total and decompressed 16% slower; round 4's fast is 8.0% bigger and decompresses 28% faster. The first blind results are reported as measured, and no code changed because of them (decision 39 in [`prompts.md`](prompts.md)); round 4 aimed at paca's Silesia numbers.

### Against paca

After the first publish I asked for one more round aimed at paca -9, Runable's own compressor (round 4, decisions 45 to 47 in `prompts.md`). Then fast, paca -9 and brotli -11 ran together, file by file on one VM per file:

| | fast (after round 4) | paca -9 | brotli -11 |
|---|---|---|---|
| Silesia bytes | **48,760,783** | 48,882,035 | 49,564,563 |
| Silesia compress / decompress, MB/s | 2.60 / **583** | **3.53** / 495 | 0.67 / 365 |
| Blind set bytes | 17,242,646 | 19,333,387 (one file corrupted) | **15,959,881** |
| Blind set compress / decompress, MB/s | 2.47 / **863** | **4.46** / 622 | 0.74 / 672 |

**After round 4, fast beat paca on two of the three counts:** it is smaller (0.25% on Silesia, 10.8% on the blind set) and decompresses faster (18% and 39%), but paca compresses 1.4 to 1.8 times faster. Reaching paca's compression speed needed a cheaper encoder, which did not fit in the time left; round 5 did it (Results, above). max is smaller than paca on Silesia (5.7%) and the blind set (17.5%) but decompresses about 4 times slower; on paca's own corpus paca is smaller than both tracks (below). paca also corrupted the MinGW slice without an error, and its newest commit still does (below). paca v4, pushed after the deadline, adds a level -10 that is smaller than max on most data sets but decompresses up to 3 times slower. v4 still corrupts the MinGW slice, now at -6 and -8 too, and the cause is a reversed test in paca's x86 filter ("paca v4, pushed after the submission", below).

The record of how this was built is half the deliverable. [`prompts.md`](prompts.md) holds every prompt I typed (verbatim, typos included), every question the agent asked me with my answer, the round plans I approved, and a decision log that says who decided what.

### More data sets, after round 4

After round 4 I asked for more data sets and a re-test (decisions 48 to 52 in [`prompts.md`](prompts.md)). No code changed. Each VM ran every codec file by file as `hzext` under the scoring lock, with one compress run and three decompress runs per file (the tables above use three and five), so sizes are exact and speeds are rougher. The data:
- paca's own benchmark data: Silesia (in the tables above; here only paca's newest commit ran on it), enwik8, and the corpus its `corpora/build_corpus.py` builds. On Linux that is CSV, float tensors, source code, prose and JSON: its binaries domain needs macOS, and its HTML domain came out empty.
- The held-out folder, now head to head.
- Three new 50 MB slices, cut like the blind set at other offsets: Wikipedia at 900 MB, the Linux tar at 1,000 MB and the MinGW tar at 100 MB.

The scripts are in [`bench/x/`](bench/x/) and every row is in [`results/x/`](results/x/). "paca -9" is the 7253b5b build used everywhere above; paca's newest commit writes the same bytes on every file both builds finished. Bytes per data set, smallest in bold:

| Data set | max | fast | paca -9 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|
| enwik8 (paca benchmarks on it; 100 MB) | **24,589,989** | 25,255,273 | 24,911,168 | 24,831,648 | 25,742,001 |
| paca's own corpus, train split (5 files, 6.4 MB) | 2,381,738 | 2,573,135 | **2,093,256** | 2,498,204 | 2,505,933 |
| paca's own corpus, holdout split (5 files, 6.4 MB) | 2,352,508 | 2,546,055 | **2,006,970** | 2,477,912 | 2,475,071 |
| Held-out folder without enwik8 (14 files, 61 MB) | **14,976,807** | 15,946,006 | 15,265,174 | 15,121,344 | 15,478,540 |
| Three new 50 MB slices, cut like the blind set at other offsets | **30,299,806** | 32,275,917 | did not finish mingw-w64-gcc-tar-at100M | 31,330,836 | 31,958,013 |

Compress / decompress, MB/s of CPU time (one compress run, best of three decompress runs):

| Data set | max | fast | paca -9 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|
| enwik8 (paca benchmarks on it; 100 MB) | 2.62 / 103 | 1.32 / 551 | 1.86 / 340 | 1.32 / 96 | 0.58 / 384 |
| paca's own corpus, train split (5 files, 6.4 MB) | 1.78 / 66 | 4.13 / 308 | 8.46 / 373 | 3.45 / 57 | 0.88 / 181 |
| paca's own corpus, holdout split (5 files, 6.4 MB) | 1.72 / 69 | 4.13 / 345 | 8.67 / 369 | 2.96 / 58 | 0.84 / 182 |
| Held-out folder without enwik8 (14 files, 61 MB) | 3.20 / 93 | 3.10 / 414 | 3.23 / 330 | 3.17 / 90 | 0.65 / 299 |
| Three new 50 MB slices, cut like the blind set at other offsets | 2.91 / 117 | 2.02 / 527 | n/a | 2.12 / 104 | 0.61 / 371 |

- **paca's newest commit changes nothing measured here.** Commit 93e6b64 was pushed on 2026-12-05 ("cross-OS/cross-arch portability"). It writes byte-identical output to 7253b5b on every file both builds finished, including Silesia (48,882,035 bytes) and the blind set. It still corrupts the blind MinGW slice: both builds exit with code 0 both ways, and the output differs from the input in 100 bytes, the first at byte 349,380.
- **On its own corpus, paca wins clearly.** It is 16 to 19% smaller than xz -9e and brotli -11, and 12 to 15% smaller than max. Nearly all of that comes from the CSV (29 to 48% smaller than xz) and the float tensors (17% smaller). On the source, prose and JSON files brotli is smallest.
- **enwik8, paca's other benchmark file.** max is smallest: 0.97% under xz -9e and 1.3% under paca. fast is 1.9% under brotli -11 but 1.4% over paca, and it decompresses fastest (551 MB/s against paca's 340).
- **The held-out folder** (14 files, enwik8 left out). max is again smallest: 0.96% under xz -9e and 1.9% under paca. Then come xz, paca and brotli. fast is 3.0% over brotli and 4.5% over paca, but decompresses fastest. paca is smallest on the ARM64 binary.
- **The three new slices.** max is smallest on all three, 3.3% under xz -9e in total; on the blind set it was 3.0% bigger. fast is bigger than brotli -11 on all three, but by 1.0% in total against 8.0% on the blind set; it compresses 3.3 times as fast and decompresses 42% faster. On the two slices paca finished, max is smaller than paca (1.7% and 3.3%) and fast is bigger (1.5% and 1.7%).
- **paca stalled on the new MinGW slice.** Neither build finished compressing it. The old one was stopped after 400 s of CPU and the new one after 155 s; paca compresses each of the other 50 MB slices in 5 to 20 s. A watchdog added during the run stopped them (`bench/x/x-paca-watchdog.sh`), so paca has no size for that file.

### paca v4, pushed after the submission

paca's authors pushed v4 (commit d49c133, "PACA v4: 100% 4-Arena Pareto Sweep") at 19:35 IST on 2026-12-05, after the deadline and after the checks above. It adds levels -1 to -10 and four new engines; -9 is still the default and runs the same encoder as before. At 22:46 I asked for it to be checked (section 3 of [`prompts.md`](prompts.md), decisions 53 to 61). The agent did four things:
- a read-only code review by a workflow of readers, skeptics and judges (`prompts/workflows/paca-v4-review.js`, `results/v4/review.json`);
- a build on the same VMs, as `hzext`, with `make all CC=clang` and no other change. paca's default `make` (gcc 13) fails on Linux because its new Turbo assembly uses Apple-only syntax (`tbl.16b`). This build runs paca's ARM64 JIT;
- every codec on seven data sets, file by file as in the section above;
- a malformed-input fuzz of all the new decoders.

Scripts are in [`bench/v4/`](bench/v4/), and every row is in [`results/v4/`](results/v4/) (`summary.md` has the per-file tables). There is one compress run and three decompress runs per file, so speeds are rougher than in the main tables. Bytes, smallest in bold:

| Data set | max | fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Silesia (12 files, 212 MB) | 46,108,996 | 48,760,783 | **43,872,026** | 48,882,035 | 50,928,725 | 48,456,004 | 49,564,563 |
| Held-out folder (15 files with enwik8, 161 MB) | 39,566,796 | 41,201,279 | **38,042,572** | 40,176,342 | 44,274,190 | 39,952,992 | 41,220,541 |
| Blind set (3 slices, 150 MB) | 15,951,634 | 17,242,646 | **14,931,886** | corrupted one file | corrupted one file | 15,482,124 | 15,959,881 |
| Wikipedia and Linux slices at 900 / 1,000 MB | 17,855,837 | 18,566,714 | **17,628,046** | 18,272,404 | 19,445,600 | 18,072,652 | 18,317,530 |
| MinGW slice at 100 MB | **12,443,969** | 13,709,203 | 12,714,531 | stopped at 300 s | stopped at 300 s | 13,258,184 | 13,640,483 |
| paca's own corpus, train split | 2,381,738 | 2,573,135 | **2,070,856** | 2,093,256 | 2,124,336 | 2,498,204 | 2,505,933 |
| paca's own corpus, holdout split | 2,352,508 | 2,546,055 | **1,993,764** | 2,006,970 | 2,024,284 | 2,477,912 | 2,475,071 |

Compress / decompress, MB/s of CPU time:

| Data set | max | fast | paca -10 | paca -9 | paca -8 | xz -9e | brotli -11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Silesia | 2.72 / 107 | 2.31 / 561 | 2.45 / 67 | 3.19 / 477 | 2.29 / 660 | 2.08 / 93 | 0.63 / 337 |
| Held-out folder | 2.90 / 104 | 1.78 / 492 | 4.28 / 48 | 2.35 / 355 | 1.87 / 586 | 1.80 / 97 | 0.62 / 349 |
| Blind set | 2.60 / 193 | 2.35 / 807 | 2.88 / 73 | n/a | n/a | 2.24 / 172 | 0.72 / 634 |
| Wikipedia and Linux slices | 2.96 / 135 | 1.84 / 632 | 11.29 / 45 | 3.13 / 403 | 1.80 / 705 | 1.83 / 121 | 0.68 / 439 |
| MinGW slice at 100 MB | 2.93 / 94 | 2.36 / 388 | 1.27 / 86 | n/a | n/a | 2.84 / 83 | 0.52 / 289 |

- **paca -10 is now smaller than max on most data.** It is 4.85% smaller on Silesia, 3.85% on the held-out folder, 6.39% on the blind set and 1.28% on the two slices. Over the five data sets that are not paca's own, -10 is 3.6% smaller than max, and max is 2.4% smaller than xz -9e. max decompresses 1.1 to 3.0 times faster than -10. max is still smaller on the MinGW slice at 100 MB (by 2.2%), on both Linux source slices (-10 is twice max's size on one), on 5 of the 12 Silesia files (mozilla, mr, ooffice, samba, xml) and on 8 of the 15 held-out files.
- **fast against v4.** fast is smaller than paca -8 (4.3 to 6.9%), the new level paca's README pitches against zstd -19, on Silesia, the held-out folder, the blind set and the two slices, at about the same compression speed; -8 decompresses 7 to 19% faster. On paca's own corpus -8 is smaller. Against -9, the level round 4 aimed at, nothing changed: v4 -9 writes the same bytes as 7253b5b at the same speeds (3.19 / 477 against 3.20 / 463 on Silesia in the same run), so the comparison in "Against paca" still holds.
- **The MinGW bug is still there in v4, now at more levels, and the cause is found.** -9, and the new Fast engine at -6 and -8, decode the blind MinGW slice to wrong output with exit code 0 (100, 90 and 91 bytes differ). None of them finishes compressing the MinGW slice at 100 MB in 300 s. -1 and -10 round-trip both slices. The first wrong byte is inside `mingw64/bin/c++.exe`, and a 64 KiB window around it is enough to reproduce the error (`results/v4/v4-detail.txt`). The code review traced it to paca's x86 branch filter. `codec/paca_transforms.c:724` skips a call when the checked byte is *not* 0x00 or 0xFF, the reverse of the LZMA SDK filter it is modelled on. So the decoder skips calls the encoder converted, and the encoder's retry loop can cycle forever. A build with only that test flipped round-trips both MinGW slices at -6, -8 and -9 and compresses the 100 MB slice in 3 to 26 s (`bench/v4/bcjfix-test.sh`, `results/v4/v4-bcjfix.txt`). The same test is in all three paca commits we tested. paca still never checks the stored CRC32C of the original data, so nothing reports the error.
- **Reported to paca (6 Dec).** Each reproduction was re-run from a fresh clone on a VM, then six issues were raised on [runablehq/paca](https://github.com/runablehq/paca/issues) (#1 to #6). The re-run sharpened the x86 filter bug. It hits every level from -3 to -9, and the first 1 MiB of the 100 MB slice is enough to hang the encoder. The plain one-line fix would make existing x86 archives decode wrong, so issue #1 proposes a versioned fix. The other issues: the unchecked CRC; the gcc build failure; the UBSan alignment reports; how the holdout result is reported; and a `make test-c` that always passes. Scripts and logs are in `bench/issues/` and `results/issues/`.
- **Malformed input.** 51,000 corrupted v4 streams over the five levels (two rounds; 24,000 of them with paca's checksums recomputed so they reach the block decoders) gave no AddressSanitizer report, crash or hang, through the normal build and, for -1, -6 and -8, an ASan build of paca's portable C path, which ASan can fully see (`results/v4/v4-fuzz-*.txt`, `bench/v4/fuzz-paca-v4-vm.sh`). UndefinedBehaviorSanitizer found only misaligned struct accesses and one null-pointer offset on valid streams, as in the older builds, and nothing new on corrupted ones. Many repaired cases decode to wrong output with exit code 0, which is expected: paca does not check the decoded data.
- **paca's own corpus and its holdout claim.** -10 wins on paca's corpus, as -9 did, from the generated CSV and float-tensor files. The review recomputed paca's published holdout arena: 99.5% of the bytes -10 saves against xz -6 there come from those two generated files. On the other five files -10 is level with xz -6 and brotli -11.

### Blind set, per file (the one blind measurement; fast as of round 3)

Bytes, then compress / decompress speed in MB/s. One VM per file, all five codecs interleaved on it:

| File | hz max | hz fast | xz -9e | brotli -11 | paca -9 |
|---|---:|---:|---:|---:|---:|
| Wikipedia, enwik9 bytes 500M to 550M | **4,966,253** (2.67 / 204) | 5,227,092 (1.17 / 565) | 5,012,216 (2.01 / 176) | 5,087,458 (0.69 / 705) | 5,031,880 (5.51 / 643) |
| Linux 6.12 source tar, same range | 505,979 (2.45 / 704) | 669,655 (1.76 / 1075) | **497,548** (2.27 / 449) | 609,163 (0.87 / 1631) | 1,000,699 (10.70 / 1117) |
| MinGW-w64 gcc 16.2.0 package, first 50 MB | 10,479,402 (2.88 / 114) | 11,179,743 (1.32 / 365) | **9,972,360** (3.02 / 105) | 10,263,260 (0.67 / 394) | 13,300,808 (2.38 / 412), **round trip failed** |
| **Total** (150,000,000 B) | 15,951,634 (2.65 / 198) | 17,076,490 (1.38 / 552) | **15,482,124** (2.36 / 173) | 15,959,881 (0.73 / 657) | 19,333,387 |

**paca -9 corrupted the MinGW slice without an error.** It compressed and decompressed it with exit code 0 both times, but the output differs from the input in 100 bytes, the first at byte 349,380. A separate re-run reproduced this (`bench/final/paca-mingw.sh`). paca checks a CRC32C of the compressed stream; it also stores a CRC32C of the original data but never checks it (`codec/paca_codec.c:1180`, see `results/paca/NOTES.md`), so nothing reported the error. This is paca at commit 7253b5b, built with clang and a local patch so it builds on Linux (decision 26). paca's newest commit, 93e6b64 (pushed on 2026-12-05), built with only `-D_GNU_SOURCE` added, writes the same bytes and fails the same way (`results/x/x-paca-detail.txt`). The cause, found after the submission, is a reversed test in paca's x86 branch filter; see "paca v4, pushed after the submission".

### Silesia

All 12 files, each on one VM with the five codecs interleaved on it (mozilla, dickens and x-ray on hzb; webster, osdb, mr and reymont on hzb2; the other five on hzb3). Speeds are totals over the files, so they mix the three VMs in the same way for every codec:

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s |
|---|---:|---:|---:|---:|---:|
| hz max | 46,108,996 | -4.84% | -6.97% | 2.92 | 112.4 |
| hz fast (round 3) | 48,560,452 | +0.22% | -2.03% | 1.54 | 395.5 |
| xz -9e | 48,456,004 | +0.00% | -2.24% | 2.36 | 97.5 |
| brotli -11 | 49,564,563 | +2.29% | +0.00% | 0.66 | 359.2 |
| paca -9 | 48,882,035 | +0.88% | -1.38% | 3.48 | 490.5 |

### Canterbury, scored the way brotli's authors scored it

Brotli's 2015 comparison used the 11 Canterbury files and the geometric mean of the per-file compression ratios. Canterbury is not blind: the held-out set holds the same files concatenated.

| Codec | Geometric mean ratio | Total bytes |
|---|---:|---:|
| brotli -11 | **4.394** | 490,662 |
| hz max | 4.326 | **483,335** |
| xz -9e | 4.216 | 493,080 |
| hz fast | 4.124 | 500,526 |
| paca -9 | 3.830 | 503,308 |

max is the smallest in total, but brotli wins brotli's own score: it is the smallest on 8 of the 11 files (the four plain-text files and the HTML, C, Lisp and man-page files). max is the smallest on the spreadsheet and the fax image, xz on the SPARC binary.

### Held-out set, sizes only

The head-to-head on this folder, with paca and speeds, is in "More data sets, after round 4" above.

15 files the climbing agents could never read: enwik8, Canterbury as one file, the three files of the large Canterbury corpus, a CSV, a JSON file, six JavaScript and CSS files, an HTML page and an ARM64 binary. It is not blind (its file list was readable, and it was used once to diagnose a regression), so it backs no claim on its own. Sizes of the final code, which round-trips every file:

- **max**: 39,566,796 B, 0.97% smaller than xz -9e (39,952,992 B) and smaller on 14 of the 15 files. After round 2 it was 0.11% smaller, on 4 files.
- **fast**: 40,999,790 B, 0.54% smaller than brotli -11 (41,220,541 B), but only because enwik8, most of the set's bytes, is 2.2% smaller. It is bigger on the other 14 files.

## How I used AI

I worked with one main agent, Claude Opus in Claude Code. It ran sub-agents for planning, coding, merging and review, mostly Sonnet, with Opus for the hardest jobs. My part was to set the goals and the limits, choose what ran, and question the results:

- **The goal.** I would not fix a size target (*"i cant stick to a target"*) and asked for *"best of both world- good speed and low time and greater compression"*. That became two tracks (a third, ultra, came in round 5), each gated on its competitor's own measured speeds, so no candidate can win on size by being slower (decisions 7 and 9 in `prompts.md`).
- **Every round's plan.** Planner sub-agents proposed jobs from the per-file gaps against the competitor; I picked which ran (decisions 10, 13, 18 and 23). When an integrator added an idea nobody approved, I decided whether to keep it (decision 17).
- **Questions that changed the work.** *"have we tested against the dataset used by brotli themselves"* led to a research workflow on brotli's own benchmark data, then to Canterbury measured file by file. *"test it against ours https://github.com/runablehq/paca"* led to a code review, head-to-heads and a sanitizer fuzz of Runable's own compressor, and *"I wanted to beat paca, can we do that"* led to round 4, which made fast smaller than paca and faster to decompress. After the deadline, *"paca seems to have an update, check that"* led to the v4 review, benchmarks and fuzz, and to the one-line cause of paca's MinGW corruption.
- **The final test.** When I asked to wrap up (*"try to start wrap up"*), I chose one more full round and then a fresh blind test set over reusing the held-out data. That set is what showed the overfit above.
- **Round 5, after the submission.** *"try working on making hz better than paca, run up all 3 vms ... to find average, max, and min values too"* led to round 5. From the agent's options I chose a new third track, ultra, aimed at paca -10, rather than spending max's speed lead, so max stays the xz-beater. I also picked all eight jobs (four ultra ideas, including BWT and a word transform, and four fast jobs aimed at paca -9, three for speed and one for size), and set *"make the 3 vms 2 core, dont make more vms"*. *"have we tried on paca's test set?"* led to checking our copy of paca's benchmark corpus against its published checksums and rebuilding the domains that differed.
- **Limits.** The machines (a Google Cloud ARM VM, later *"only use 3 4 core vms, honor the 12 core limit"*, and in round 5 three 2-core VMs) and the deadline (*"Submission is 8 pm today"*).

The agent's part: it designed the harness (a trusted scorer the candidates cannot change, test data they cannot read), wrote the planner menus and the briefs, set the acceptance rule, and checked every round (scope, sanitizer fuzz, x86-64 portability, held-out data, review panels in which skeptic agents try to refute each finding). When it caught its own mistakes, such as a fuzz run that silently skipped a step, a lock that failed across users, or timings mixed from different runs, it logged them in `prompts.md` with the fix.

## How it was built

```mermaid
flowchart LR
  G["Per-file gaps<br/>against the competitor"] --> P["Planner agents<br/>propose jobs"]
  P --> Q{"I choose<br/>the jobs"}
  Q --> J["One agent per job:<br/>own branch, trusted scorer"]
  J --> I["Integrator re-scores every claim<br/>and merges only what passes"]
  I --> C["Main agent checks: scope, fuzz,<br/>x86-64, held-out, review panel"]
  C --> G
```

The agent wrote a plain seed (LZ77 plus a binary range coder), then the climb ran in five rounds of 4 to 10 parallel jobs. Silesia bytes, then compress / decompress in MB/s, from the trusted scorer after each round:

| | ultra | max | fast |
|---|---|---|---|
| Seed | | 55,508,642 (3.36 / 101.4) | |
| Round 1 | | 48,280,261 (2.44 / 115.2) | 59,567,107 (3.66 / 561.7), a new seed |
| Round 2 | | 46,612,419 (3.49 / 112.8) | 51,508,211 (2.00 / 429.8) |
| Round 3 | | 46,108,996 (2.77 / 109.3) | 48,560,452 (1.46 / 402.3) |
| Round 4 | | (no max jobs) | 48,760,783 (2.43 / 590.4), aimed at paca -9 |
| Round 5 (2-core VMs) | started as a copy of max: 46,108,996 (2.86 / 110.6) | 46,108,996 (2.86 / 110.6) before the round | 48,760,783 (2.47 / 575.2) before the round |
| Round 5 result | **43,300,873 (3.15 / 81.5)** | **45,058,932 (3.15 / 103.8)** | **48,761,595 (3.50 / 712.7)** |
| Target, 4-core VMs (rounds 1 to 4) | | xz -9e: 48,456,004 (2.21 / 97.1) | brotli -11: 49,564,563 (0.65 / 365.1) |
| Target, 2-core VMs (round 5) | paca -10: 43,872,026 (2.52 / 68.1) | xz -9e: 48,456,004 (2.25 / 96.2) | paca -9: 48,882,035 (3.39 / 500.1) |

Round 5 moved to three 2-core VMs, so its speeds are not comparable with the rows above it: every round 5 number, the targets included, was measured again there and is the average over the three VMs.

What each round kept (job names as in `prompts.md` for rounds 1 to 4; round 5's are in `prompts/workflows/round-05.args.json` and `climb/*.jsonl`):

- **Round 1.** max: optimal parsing (M1), literals coded against the byte at the last match distance (M2), a faster decoder (M3). fast: a new zstd-style seed (F0).
- **Round 2.** max: faster compression (M4), smarter probability adaptation (M5), filters for x86 code and 16-bit samples (M6), a CRC32C (X1). fast: optimal parsing (F1), tANS for lengths and offsets (F3), a CRC32C (X1).
- **Round 3.** max: per-file literal contexts (M9), per-file model tuning (M8), a deeper match search (M7), stored chunks for incompressible data (X3), the review's fixes (X2). fast: a faster decoder (DEC), max's filters (FL), context-selected literal tables (F2R, lite variant), a parser priced with the real codes (PR), stored blocks (X3), the review's fixes (X2).
- **Round 4**, after the first publish, aimed at paca -9. fast: a faster decoder with the same output (P2) and a faster encoder for 0.4% more bytes (P1).
- **Round 5**, after the submission, aimed at paca -10 (new track ultra) and paca -9 (fast). ultra: a BWT mode for text (U1), filters for records, numeric arrays and delimited text (U3), a word transform for text that no BWT block covers (U2). max: U3 and U2 ported from ultra; BWT decoded too slowly for max's gate. fast: encoder stage cuts with 8 interleaved tree walks (F2), 2D predictors for 16-bit images (F3), decoder speed-ups (F4). Not kept: an order-2/3 literal model for ultra (U4: on top of BWT it saved 47 KB and pushed compression below the gate) and a second lockstep match finder for fast (F1, the same idea as F2 but slower in the merge).

Jobs that did not pay are kept too: `climb/*.jsonl` has every candidate with its claimed and verified numbers, including round 3's bold bet M10, which found no speed in splitting the stream and stopped by its own rule.

## What keeps the numbers honest

- **The scorer is not the candidate's.** `bench/score` ships only a track's `src/` and `Makefile` to a bench VM. A root-owned scorer there builds it, round-trips all 12 Silesia files byte for byte through the command line, and times them in CPU time, so a candidate cannot change how it is measured. A candidate counts only if it also clears the speed gates: the competitor's own speeds plus 3%.
- **The test data is not the agents'.** The held-out and blind sets are readable only by root on the VMs, and agents were told never to look. Decision 36 in `prompts.md` records what agents could still learn about the held-out set, which is why the final claim rests on the blind set.
- **Claims are re-measured.** Integrators re-score every job's claim on one fixed VM before merging, and the main agent re-scores `main` after every round. In round 5 every score ran on all three VMs at once and counted as their average (`bench/score-all`), because one VM was faster than the other two for every codec: by 5 to 16% on compression and 2 to 7% on decompression of Silesia.
- **Agents never edit the record.** Sub-agents may not touch `bench/`, `results/`, `prompts.md` or `prompts/`; `bench/check-round.sh` checks this after every round, together with the list of everything each integrator added.

## Inside the compressors

### ultra

ultra began round 5 as a copy of max, so it shares max's filters, LZ path and range coder (below). What it adds:

- **Container.** Magic "HU", version 5, u64 size, CRC32C, filter description, word-transform description, then a mode byte: one LZ stream, or blocks of up to 64 MiB, each LZ or BWT.
- **Block choice.** Each block is tried both ways, LZ and BWT: a block of 2 MiB or more on a 1 MiB sample from its middle, a smaller one whole (blocks under 4 KiB stay LZ). BWT is kept only if it saves more than 1.5 MB per second of extra decode time, from a decode-time model measured on the bench core. On Silesia that picks dickens, webster, reymont and osdb.
- **BWT.** Suffix array by SA-IS, which stays linear on long runs and periodic data. The BWT output is coded directly with the binary range coder: a run flag, otherwise the symbol through a binary tree, each under two contexts whose probabilities are averaged. The decoder stores each symbol straight into its bucket (the symbol counts are in the stream) and walks the inverse transform in 32 independent chains, so their cache misses overlap.
- **Word transform.** Only for text with no BWT block, because this BWT coder does better on raw text. Frequent words (runs of letters; lower, Capitalized and UPPER share one entry) become 1- to 3-byte codes made from byte values the input never uses, so no escape is needed. The dictionary sits at the head of the transformed text, where LZ compresses it too.
- **Where the decode time goes.** BWT blocks decode at about 50 to 65 MB/s, so ultra decodes slower than max and xz. Its gate is paca -10's speed, not xz's.

### max

- **Container.** Magic "HZ", version 5, u64 size, CRC32C, filter description, word-transform description, range-coded body.
- **Filters.** Per 256 KiB block, kept only if a trial compression wins: x86 BCJ, byte planes plus delta (strides 1 to 8), 16-bit sample prediction (mono, stereo, image edge predictor). Round 5 added fixed-length records (column delta against the previous record, columns no model compresses moved to the end of each record), 32- and 64-bit numeric deltas (integers, or floats mapped to ordered integers) split into byte planes, and delimited text split into one stream per column.
- **Word transform.** Round 5 added ultra's word transform for text (above).
- **Match finder and parser.** Binary tree over 3- and 4-byte hashes, depth 512, nice length 273, 64 MiB window. Optimal parse, 4096-node windows.
- **Symbols.** Flags coded under the last three symbol kinds. Four rep distances, a one-byte short rep, and literals after a match coded against the byte at rep0.
- **Literal contexts.** Default: top 5 bits of the previous byte plus 2 position bits. The encoder tries 12 context settings on a sample, switching for a 0.5% gain.
- **Entropy coder.** Binary range coder, 16-bit contexts (14-bit probability, 2-bit use count), shifts 2, 3, 4, 5 by use count. Per file, each of four model groups picks one of eight ladders.
- **Stored mode.** A 64 KiB chunk is stored raw if coding expands it by 1.25% or more.

### fast

- **Container.** Magic "HF", version 3, u64 size, CRC32C, filter description (max's round 4 filters, plus a family of 2D predictors for 16-bit images), then blocks of up to 128 KiB.
- **Match finder.** Binary tree over 3- and 4-byte hashes, depth 32, nice length 128, 64 MiB window, three rep offsets. Eight positions' tree walks run interleaved, so their cache misses overlap (same output as one at a time).
- **Parser.** Per block, a price-based DP with a small penalty per sequence and per literal, so it prefers fewer, longer sequences that decode faster. A second pass, priced with the first pass's real code costs, runs only when those costs come out at least 3% below the DP's estimate. The smaller result wins.
- **Sequences.** FSE (tANS) with four interleaved states (literal length, match length, offset, low 3 bits of far offsets) in one backward bitstream. Tables are context-selected, log 5 to 8 (at most 7 for lengths) so they stay in L1, and reusable across blocks.
- **Literals.** One Huffman table (codes up to 11 bits, 4 streams), or up to 4 context tables (up to 9 bits) picked by the previous byte, if 1.5% smaller. The full search for a context plan runs every 8th block; the others refit the last plan.
- **Decode loop.** 128 sequences at a time, with prefetched match sources, 16-byte wild copies (32 bytes per step for long far matches) and the literal bit reader kept in registers. Table entries carry the next table's context bits, so picking a table needs no compares, and the 16-bit image filter decodes four rows at once. On Linux, big input and output buffers use huge pages, which removes most first-touch page faults.
- **Stored mode.** A block is stored raw if coding saves under 32 bytes.

ultra is smallest on text because a BWT block sorts every byte by what follows it, so a simple adaptive model sees long runs of the same symbol; the price is a decoder that walks the whole block through cache misses. max is smaller than fast because it codes every bit with an adaptive context under an optimal parse, but its decoder runs a serial multiply, compare and update per bit. fast sends per-block Huffman and FSE tables, so one lookup yields a symbol, interleaved streams overlap work, and nothing adapts while decoding.

## Build and run

```sh
cd ultra && make      # or: cd max && make, cd fast && make
./build/hz c < input > input.hz
./build/hz d < input.hz > input.out
```

Plain C (gnu11), libc and libm only, built with gcc or clang. On aarch64, max and ultra use NEON and a little inline assembly, and all three use the CRC32 instructions. Elsewhere they use portable C paths, and an x86-64 build writes byte-identical streams. The Makefiles build with `-march=native`, so build on the machine that runs it.

## Reproduce the measurements

The bench VMs were Google Cloud `c4a-standard-4` (Axion, Neoverse-V2, rounds 1 to 4), then `c4a-standard-2` (round 5), with Ubuntu 24.04 and gcc 13. On such a VM:

1. `bench/build-baselines-vm.sh` builds the competitors from source (xz 5.8.5, brotli 1.2.1, zstd) into `/opt/base/bin`.
2. `bench/corpora-vm.sh` fetches Silesia and the held-out set and writes SHA-256 manifests; `bench/fresh-vm.sh` builds the blind set and prints the SHA-256 of each file.
3. `bench/install-vm.sh`, run from the checkout, installs the trusted scorer in `/opt/hzbench`.

Then `bench/score max .` (or `fast`, `ultra`) from the checkout scores a tree on one VM, and `bench/score-all ultra .` scores it on all three and averages. Round 5's final tables come from `bench/r5/`: `stats-run.sh` starts the same run on every VM (every file alone, 3 passes, 3 decompress runs each), `stats-fetch.sh` collects it, and `final-table.py` makes the tables; `post-run.sh` runs the fuzz and portability checks. `bench/final/` holds the scripts of the first submission's final run and `final-summary.py`, which made the tables of that run.

## Repository

- `ultra/`, `max/`, `fast/`: the three compressors.
- `bench/`: the harness. `score` is the client agents call; `score-vm.sh` and `cputime.c` are the trusted scorer; `tracks.env` holds the gates; `baselines-vm.sh` and `compare-multi-vm.sh` measure competitors and run serial head-to-heads; `fuzz-vm.sh` and `port-vm.sh` fuzz the decoders and check x86-64; `corpora-vm.sh` and `fresh-vm.sh` build the data sets; `check-round.sh` is the scope check; `score-all` scores on every VM; `final/` is the first submission's final run and `r5/` is round 5's.
- `climb/`: one JSON line per candidate per round, with claimed and verified size and speeds and whether it was kept.
- `prompts.md`, `prompts/`: my prompts, the agent's questions and my answers, the decision log, the agent-written briefs and the workflow scripts that generated them.
- `results/`: raw measurements per round, the paca study, the research on brotli's own benchmark data, the first submission's final run, and round 5's final tables (`results/r5/`).

## Limits

- **Tuned on Silesia.** Every round, round 5 included, climbed on Silesia alone. The other data sets show how much carries over; see Results.
- **Rounds 4 and 5 came after the blind run.** They were planned after the blind results were in, so the blind-set numbers of the current code are a later measurement, not a blind one.
- **paca's Train and Holdout arenas are rebuilt.** paca's corpus builder collects most files from its author's Mac. Of the 7 files per split, only the generated CSV and tensor files are byte-identical to paca's published checksums. Prose, source code and JSON come from the same builder run on Linux, and the HTML and Mac binary files follow its recipe on Homebrew's public macOS packages. Silesia and enwik8 are paca's exact files.
- **One check traded for speed.** Round 4's decoder speed-up removed a check added in round 3: a malformed fast stream that selects an unused table now decodes to garbage within bounds, which the checksum then rejects.
- **Some earlier measurements were run once.** In the earlier results, each speed on the extra data sets and in the paca v4 check comes from one compress run. Round 5's tables use 9 compress and 27 decompress samples per codec and data set.
- **Speeds come from cloud VMs.** In round 5 one of the three 2-core VMs was faster than the other two for every codec (by 5 to 16% on compression and 2 to 7% on decompression of Silesia), which is why the tables average all three and give the range. Earlier, two 4-core VMs differed by up to about 6% and one drifted 5 to 7% between runs. Compare numbers within one table only.
- **Whole-file compressors.** They read the whole input into memory: no streaming, inputs under 4 GiB, one thread.
- **No stable format.** The stream formats changed every round.
- **Robustness is tested, not proven.** The decoders are bounds-checked and survived thousands of corrupted streams under AddressSanitizer and UndefinedBehaviorSanitizer (in round 5: 5,280 per track, plus a review of every new decoder path by agents told to find a forged input that breaks it), but no long-running coverage-guided fuzzer was run.

*This README was written by the main agent from the measurements in `results/`. The decisions it describes are mine: rounds 1 to 4 and the paca checks are logged in `prompts.md`, and round 5's approved plan is `prompts/workflows/round-05.args.json`.*
