Every file ran alone, timed in CPU time, 3 passes on each of 3 VMs (hillzip-bench, hillzip-bench2, hillzip-bench3): compress = all files of a set in one pass on one VM, decompress = one of 3 runs per pass. Speeds are MB/s (1e6 bytes) of input per CPU second: average, then (minimum to maximum) over those samples. Bits per byte = 8 x compressed / input bytes, as paca's README reports it. A codec that failed or timed out on a file is left out of that set's totals and noted.


### Silesia (paca arena; the climb ran on it): 12 files, 211,938,580 bytes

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

### enwik8 (paca arena): 1 file, 100,000,000 bytes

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

### paca's Train arena, rebuilt: 7 files, 10,547,538 bytes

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

### paca's Holdout arena, rebuilt: 7 files, 10,867,793 bytes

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

### Held-out folder without enwik8: 14 files, 60,544,790 bytes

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

### Blind set (3 slices of 50 MB): 3 files, 150,000,000 bytes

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

### New slices (2 of 50 MB): 2 files, 100,000,000 bytes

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

### MinGW slice at 100 MB: 1 file, 50,000,000 bytes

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

### Bytes, all data sets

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

### Compress MB/s, average, all data sets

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

### Decompress MB/s, average, all data sets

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

### Scorecard

Silesia: size difference (negative = the hz track is smaller) and speed ratios (hz / target; above 1 = hz is faster). Other data sets: on how many of the data sets where both finished every file the hz track wins that count.

| Track vs target | Silesia: size | Silesia: compress | Silesia: decompress | Other sets: smaller | Other sets: faster compress | Other sets: faster decompress |
|---|---:|---:|---:|---:|---:|---:|
| hz ultra vs paca -10 | -1.30% | 1.26x | 1.20x | 4 of 7 | 1 of 7 | 5 of 7 |
| hz fast vs paca -9 | -0.25% | 1.04x | 1.40x | 0 of 5 | 2 of 5 | 5 of 5 |
| hz fast vs paca -8 | -4.26% | 1.41x | 0.99x | 3 of 5 | 4 of 5 | 3 of 5 |
| hz max vs xz -9e | -7.01% | 1.42x | 1.08x | 6 of 7 | 3 of 7 | 4 of 7 |
| hz fast vs brotli -11 | -1.62% | 5.41x | 1.96x | 1 of 7 | 7 of 7 | 7 of 7 |

### Each track against its target

Size: negative = the hz track is smaller. Speed: hz speed / target speed (above 1 = hz is faster).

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
