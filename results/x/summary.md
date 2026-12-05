# Extra data sets (after round 4)

Every codec, file by file, as hzext under the scoring lock: one compress run and three decompress runs, so sizes are exact and speeds rougher than in the main tables. paca-9 is the 7253b5b build, pacanew-9 the 93e6b64 build (2026-12-05). MB/s are input bytes per CPU second. Scripts: bench/x/.

### x-blindpaca.jsonl: 3 files, 150,000,000 input bytes

| Codec | Bytes | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---|
| paca-9 | 19,333,387 | 4.54 | 633 | FAILED on 1 of 3: mingw-w64-gcc-tar-first50M |
| pacanew-9 | 19,333,387 | 4.44 | 641 | FAILED on 1 of 3: mingw-w64-gcc-tar-first50M |

| File | Bytes in | paca-9 | pacanew-9 |
|---|---:|---:|---:|
| wiki-enwik9-at500M | 50,000,000 | 5,031,880 | 5,031,880 |
| mingw-w64-gcc-tar-first50M | 50,000,000 | 13,300,808 (BROKEN) | 13,300,808 (BROKEN) |
| linux-6.12-tar-at500M | 50,000,000 | 1,000,699 | 1,000,699 |

### x-silesia-pacanew.jsonl: 12 files, 211,938,580 input bytes

| Codec | Bytes | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---|
| pacanew-9 | 48,882,035 | 3.66 | 510 | all 12 files |

| File | Bytes in | pacanew-9 |
|---|---:|---:|
| mozilla | 51,220,480 | 15,815,192 |
| webster | 41,458,703 | 8,218,527 |
| nci | 33,553,445 | 1,611,460 |
| samba | 21,606,400 | 4,076,403 |
| dickens | 10,192,446 | 2,683,447 |
| osdb | 10,085,684 | 2,947,532 |
| mr | 9,970,564 | 2,216,701 |
| x-ray | 8,474,240 | 3,613,222 |
| sao | 7,251,944 | 3,807,096 |
| reymont | 6,627,202 | 1,192,229 |
| ooffice | 6,152,192 | 2,238,342 |
| xml | 5,345,280 | 461,884 |

### x-enwik8.jsonl: 1 files, 100,000,000 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 24,589,989 | -0.97% | -4.48% | 2.62 | 103 | all 1 files |
| hz-fast | 25,255,273 | +1.71% | -1.89% | 1.32 | 551 | all 1 files |
| paca-9 | 24,911,168 | +0.32% | -3.23% | 1.86 | 340 | all 1 files |
| pacanew-9 | 24,911,168 | +0.32% | -3.23% | 1.86 | 347 | all 1 files |
| xz-9e | 24,831,648 | +0.00% | -3.54% | 1.32 | 96 | all 1 files |
| brotli-11 | 25,742,001 | +3.67% | +0.00% | 0.58 | 384 | all 1 files |

| File | Bytes in | hz-max | hz-fast | paca-9 | pacanew-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| enwik8 | 100,000,000 | 24,589,989 | 25,255,273 | 24,911,168 | 24,911,168 | 24,831,648 | 25,742,001 |

### x-pacatrain.jsonl: 6 files, 6,411,458 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 2,381,738 | -4.66% | -4.96% | 1.78 | 66 | all 6 files |
| hz-fast | 2,573,135 | +3.00% | +2.68% | 4.13 | 308 | all 6 files |
| paca-9 | 2,093,256 | -16.21% | -16.47% | 8.46 | 373 | all 6 files |
| pacanew-9 | 2,093,256 | -16.21% | -16.47% | 8.49 | 377 | all 6 files |
| xz-9e | 2,498,204 | +0.00% | -0.31% | 3.45 | 57 | all 6 files |
| brotli-11 | 2,505,933 | +0.31% | +0.00% | 0.88 | 181 | all 6 files |

| File | Bytes in | hz-max | hz-fast | paca-9 | pacanew-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| tabular.csv | 2,097,152 | 449,104 | 477,187 | 319,070 | 319,070 | 447,148 | 453,432 |
| tensors.bin | 2,097,152 | 1,506,777 | 1,653,918 | 1,338,722 | 1,338,722 | 1,621,112 | 1,634,475 |
| source.code | 1,061,228 | 193,460 | 202,833 | 197,521 | 197,521 | 195,984 | 190,742 |
| prose.txt | 631,638 | 156,632 | 162,186 | 159,708 | 159,708 | 157,840 | 153,623 |
| structured.json | 524,288 | 75,746 | 76,995 | 78,203 | 78,203 | 76,088 | 73,660 |
| web.html | 0 | 19 | 16 | 32 | 32 | 32 | 1 |

### x-pacaholdout.jsonl: 6 files, 6,412,193 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 2,352,508 | -5.06% | -4.95% | 1.72 | 69 | all 6 files |
| hz-fast | 2,546,055 | +2.75% | +2.87% | 4.13 | 345 | all 6 files |
| paca-9 | 2,006,970 | -19.01% | -18.91% | 8.67 | 369 | all 6 files |
| pacanew-9 | 2,006,970 | -19.01% | -18.91% | 8.70 | 380 | all 6 files |
| xz-9e | 2,477,912 | +0.00% | +0.11% | 2.96 | 58 | all 6 files |
| brotli-11 | 2,475,071 | -0.11% | +0.00% | 0.84 | 182 | all 6 files |

| File | Bytes in | hz-max | hz-fast | paca-9 | pacanew-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| tabular.csv | 2,097,152 | 387,202 | 411,044 | 199,436 | 199,436 | 383,164 | 390,678 |
| tensors.bin | 2,097,152 | 1,533,131 | 1,685,627 | 1,367,747 | 1,367,747 | 1,658,296 | 1,658,927 |
| source.code | 1,050,730 | 208,931 | 217,891 | 208,679 | 208,679 | 211,480 | 206,906 |
| prose.txt | 642,871 | 149,703 | 156,707 | 156,350 | 156,350 | 151,084 | 146,995 |
| structured.json | 524,288 | 73,522 | 74,770 | 74,726 | 74,726 | 73,856 | 71,564 |
| web.html | 0 | 19 | 16 | 32 | 32 | 32 | 1 |

### x-heldout.jsonl: 14 files, 60,544,790 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 14,976,807 | -0.96% | -3.24% | 3.20 | 93 | all 14 files |
| hz-fast | 15,946,006 | +5.45% | +3.02% | 3.10 | 414 | all 14 files |
| paca-9 | 15,265,174 | +0.95% | -1.38% | 3.23 | 330 | all 14 files |
| pacanew-9 | 15,265,174 | +0.95% | -1.38% | 3.23 | 342 | all 14 files |
| xz-9e | 15,121,344 | +0.00% | -2.31% | 3.17 | 90 | all 14 files |
| brotli-11 | 15,478,540 | +2.36% | +0.00% | 0.65 | 299 | all 14 files |

| File | Bytes in | hz-max | hz-fast | paca-9 | pacanew-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| cc1-aarch64 | 26,761,448 | 7,887,601 | 8,658,520 | 7,792,843 | 7,792,843 | 7,951,376 | 8,368,008 |
| airport-codes.csv | 8,838,817 | 2,190,304 | 2,310,375 | 2,435,740 | 2,435,740 | 2,230,136 | 2,264,451 |
| npm-react.json | 7,194,605 | 1,271,643 | 1,302,158 | 1,318,882 | 1,318,882 | 1,286,028 | 1,246,656 |
| E.coli | 4,638,690 | 1,187,664 | 1,144,489 | 1,191,755 | 1,191,755 | 1,186,180 | 1,137,858 |
| bible.txt | 4,047,392 | 879,101 | 891,602 | 881,153 | 881,153 | 885,680 | 889,339 |
| canterbury.cat | 2,810,784 | 478,615 | 506,266 | 533,016 | 533,016 | 483,608 | 495,643 |
| world192.txt | 2,473,400 | 476,334 | 494,147 | 497,943 | 497,943 | 484,852 | 474,913 |
| three.module.js | 1,272,972 | 199,252 | 209,798 | 200,168 | 200,168 | 202,236 | 200,866 |
| wiki-data-compression.html | 677,346 | 82,659 | 90,494 | 88,148 | 88,148 | 84,112 | 81,393 |
| d3.js | 587,043 | 113,190 | 119,676 | 114,870 | 114,870 | 114,088 | 113,727 |
| lodash.js | 544,098 | 75,435 | 78,280 | 73,272 | 73,272 | 76,232 | 74,460 |
| jquery.js | 285,314 | 71,595 | 73,760 | 71,639 | 71,639 | 72,580 | 69,545 |
| bootstrap.css | 281,046 | 25,577 | 27,108 | 27,293 | 27,293 | 25,956 | 24,501 |
| react-dom.production.min.js | 131,835 | 37,837 | 39,333 | 38,452 | 38,452 | 38,280 | 37,180 |

### x-newslices.jsonl: 3 files, 150,000,000 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 30,299,806 | -3.29% | -5.19% | 2.91 | 117 | all 3 files |
| hz-fast | 32,275,917 | +3.02% | +0.99% | 2.02 | 527 | all 3 files |
| paca-9 | 18,272,404 | -41.68% | -42.82% | 0.35 | 616 | FAILED on 1 of 3: mingw-w64-gcc-tar-at100M |
| pacanew-9 | 18,272,404 | -41.68% | -42.82% | 0.80 | 610 | FAILED on 1 of 3: mingw-w64-gcc-tar-at100M |
| xz-9e | 31,330,836 | +0.00% | -1.96% | 2.12 | 104 | all 3 files |
| brotli-11 | 31,958,013 | +2.00% | +0.00% | 0.61 | 371 | all 3 files |

| File | Bytes in | hz-max | hz-fast | paca-9 | pacanew-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|
| mingw-w64-gcc-tar-at100M | 50,000,000 | 12,443,969 | 13,709,203 | 0 (BROKEN) | 0 (BROKEN) | 13,258,184 | 13,640,483 |
| wiki-enwik9-at900M | 50,000,000 | 11,313,893 | 11,681,451 | 11,504,538 | 11,504,538 | 11,436,212 | 11,604,554 |
| linux-6.12-tar-at1000M | 50,000,000 | 6,541,944 | 6,885,263 | 6,767,866 | 6,767,866 | 6,636,440 | 6,712,976 |

## paca on the blind MinGW slice (x-paca-detail.txt)

```
== paca-7253b5b
c_rc=0
d_rc=0
in 50000000
in.pc 13300808
out 50000000
in out differ: byte 349380, line 1105
differing bytes: 100
== paca-93e6b64
c_rc=0
d_rc=0
in 50000000
in.pc 13300808
out 50000000
in out differ: byte 349380, line 1105
differing bytes: 100
```

## paca compressions stopped by the watchdog on hzb3 (x-paca-killed.txt)

```
2026-12-05T13:53:47Z stopped pid 2900 after 400s: /tmp/tmp.qAzZKsUmzr/paca -9 c
2026-12-05T13:56:22Z stopped pid 4373 after 155s: /tmp/tmp.qAzZKsUmzr/pacanew -9 c
```

## paca's corpus builder on Linux (x-corpus-build.txt)

```
FAILED build_binaries FileNotFoundError Could not find libgio-2.0*.dylib in /opt/homebrew/Cellar/glib
ok build_prose
ok build_source_code
ok build_structured_json
ok build_tabular
ok build_tensors
ok build_web_html
corpora/holdout:
total 6264
-rw-rw-r-- 1 hzext hzext  642871 Dec  5 13:43 prose.txt
-rw-rw-r-- 1 hzext hzext 1050730 Dec  5 13:43 source.code
-rw-rw-r-- 1 hzext hzext  524288 Dec  5 13:43 structured.json
-rw-rw-r-- 1 hzext hzext 2097152 Dec  5 13:43 tabular.csv
-rw-rw-r-- 1 hzext hzext 2097152 Dec  5 13:43 tensors.bin
-rw-rw-r-- 1 hzext hzext       0 Dec  5 13:43 web.html

corpora/train:
total 6268
-rw-rw-r-- 1 hzext hzext  631638 Dec  5 13:43 prose.txt
-rw-rw-r-- 1 hzext hzext 1061228 Dec  5 13:43 source.code
-rw-rw-r-- 1 hzext hzext  524288 Dec  5 13:43 structured.json
-rw-rw-r-- 1 hzext hzext 2097152 Dec  5 13:43 tabular.csv
-rw-rw-r-- 1 hzext hzext 2097152 Dec  5 13:43 tensors.bin
-rw-rw-r-- 1 hzext hzext       0 Dec  5 13:43 web.html
```
