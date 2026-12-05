# paca v4 (d49c133), measured after the submission

Every codec, file by file, as hzext under the scoring lock: one compress run and three decompress runs, so sizes are exact and speeds rougher than in the main tables. pv4-N is paca v4 at level N (clang build, as published, no flags added), paca-9 the 7253b5b build used in the main tables, hz-max and hz-fast main's code. MB/s are input bytes per CPU second; a row marked BROKEN did not round-trip or was stopped (see the watchdog section). Scripts: bench/v4/.

### v4-silesia.jsonl: 12 files, 211,938,580 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 46,108,996 | -4.84% | -6.97% | 2.72 | 107 | all 12 files |
| hz-fast | 48,760,783 | +0.63% | -1.62% | 2.31 | 561 | all 12 files |
| pv4-1 | 92,981,856 | +91.89% | +87.60% | 429.85 | 1095 | all 12 files |
| pv4-6 | 55,393,051 | +14.32% | +11.76% | 21.58 | 663 | all 12 files |
| pv4-8 | 50,928,725 | +5.10% | +2.75% | 2.29 | 660 | all 12 files |
| pv4-9 | 48,882,035 | +0.88% | -1.38% | 3.19 | 477 | all 12 files |
| pv4-10 | 43,872,026 | -9.46% | -11.49% | 2.45 | 67 | all 12 files |
| paca-9 | 48,882,035 | +0.88% | -1.38% | 3.20 | 463 | all 12 files |
| xz-9e | 48,456,004 | +0.00% | -2.24% | 2.08 | 93 | all 12 files |
| brotli-11 | 49,564,563 | +2.29% | +0.00% | 0.63 | 337 | all 12 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | paca-9 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mozilla | 51,220,480 | 13,228,417 | 14,276,232 | 24,176,502 | 17,387,522 | 16,512,624 | 15,815,192 | 13,573,161 | 15,815,192 | 13,376,240 | 13,872,265 |
| webster | 41,458,703 | 8,256,965 | 8,428,107 | 18,450,356 | 10,264,699 | 8,763,834 | 8,218,527 | 7,023,452 | 8,218,527 | 8,368,672 | 8,428,575 |
| nci | 33,553,445 | 1,442,778 | 1,670,171 | 5,472,533 | 2,333,171 | 1,787,489 | 1,611,460 | 1,298,102 | 1,611,460 | 1,449,272 | 1,519,768 |
| samba | 21,606,400 | 3,726,614 | 3,878,575 | 7,246,952 | 4,380,014 | 4,060,784 | 4,076,403 | 3,872,091 | 4,076,403 | 3,739,524 | 3,766,340 |
| dickens | 10,192,446 | 2,799,339 | 2,833,242 | 5,638,750 | 3,303,918 | 2,927,631 | 2,683,447 | 2,432,876 | 2,683,447 | 2,831,212 | 2,827,777 |
| osdb | 10,085,684 | 2,747,839 | 2,936,879 | 4,443,830 | 3,374,812 | 3,092,995 | 2,947,532 | 2,334,167 | 2,947,532 | 2,844,556 | 2,816,278 |
| mr | 9,970,564 | 2,044,100 | 2,294,238 | 4,994,274 | 2,210,205 | 2,203,777 | 2,216,701 | 2,216,701 | 2,216,701 | 2,751,892 | 2,823,136 |
| x-ray | 8,474,240 | 3,683,997 | 3,751,981 | 7,972,092 | 3,638,905 | 3,613,222 | 3,613,222 | 3,613,222 | 3,613,222 | 4,491,264 | 4,682,753 |
| sao | 7,251,944 | 4,387,366 | 4,714,307 | 6,430,744 | 3,814,919 | 3,807,096 | 3,807,096 | 3,807,096 | 3,807,096 | 4,425,664 | 4,586,092 |
| reymont | 6,627,202 | 1,302,530 | 1,315,551 | 3,052,089 | 1,714,077 | 1,385,734 | 1,192,229 | 1,057,831 | 1,192,229 | 1,315,592 | 1,332,158 |
| ooffice | 6,152,192 | 2,059,113 | 2,201,002 | 4,004,179 | 2,426,578 | 2,295,445 | 2,238,342 | 2,193,684 | 2,238,342 | 2,427,224 | 2,478,855 |
| xml | 5,345,280 | 429,938 | 460,498 | 1,099,555 | 544,231 | 478,094 | 461,884 | 449,643 | 461,884 | 434,892 | 430,566 |

### v4-heldout.jsonl: 15 files, 160,544,790 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 39,566,796 | -0.97% | -4.01% | 2.90 | 104 | all 15 files |
| hz-fast | 41,201,279 | +3.12% | -0.05% | 1.78 | 492 | all 15 files |
| pv4-1 | 80,785,789 | +102.20% | +95.98% | 361.38 | 1110 | all 15 files |
| pv4-6 | 48,641,283 | +21.75% | +18.00% | 20.99 | 564 | all 15 files |
| pv4-8 | 44,274,190 | +10.82% | +7.41% | 1.87 | 586 | all 15 files |
| pv4-9 | 40,176,342 | +0.56% | -2.53% | 2.35 | 355 | all 15 files |
| pv4-10 | 38,042,572 | -4.78% | -7.71% | 4.28 | 48 | all 15 files |
| xz-9e | 39,952,992 | +0.00% | -3.08% | 1.80 | 97 | all 15 files |
| brotli-11 | 41,220,541 | +3.17% | +0.00% | 0.62 | 349 | all 15 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| enwik8 | 100,000,000 | 24,589,989 | 25,255,273 | 51,905,146 | 30,556,005 | 26,931,591 | 24,911,168 | 22,691,012 | 24,831,648 | 25,742,001 |
| cc1-aarch64 | 26,761,448 | 7,887,601 | 8,658,520 | 14,899,243 | 9,757,176 | 9,560,453 | 7,792,843 | 8,093,024 | 7,951,376 | 8,368,008 |
| airport-codes.csv | 8,838,817 | 2,190,304 | 2,310,375 | 4,344,581 | 2,659,572 | 2,635,438 | 2,435,740 | 2,436,064 | 2,230,136 | 2,264,451 |
| npm-react.json | 7,194,605 | 1,271,643 | 1,302,158 | 1,923,141 | 1,362,789 | 1,322,474 | 1,318,882 | 1,313,863 | 1,286,028 | 1,246,656 |
| E.coli | 4,638,690 | 1,187,664 | 1,144,489 | 2,582,376 | 1,365,968 | 1,193,699 | 1,191,755 | 1,174,983 | 1,186,180 | 1,137,858 |
| bible.txt | 4,047,392 | 879,101 | 891,602 | 1,844,288 | 1,049,142 | 917,992 | 881,153 | 774,818 | 885,680 | 889,339 |
| canterbury.cat | 2,810,784 | 478,615 | 506,266 | 1,030,584 | 617,475 | 548,492 | 533,016 | 514,110 | 483,608 | 495,643 |
| world192.txt | 2,473,400 | 476,334 | 494,147 | 1,027,522 | 564,930 | 509,592 | 497,943 | 425,375 | 484,852 | 474,913 |
| three.module.js | 1,272,972 | 199,252 | 209,798 | 422,917 | 236,169 | 215,864 | 200,168 | 209,149 | 202,236 | 200,866 |
| wiki-data-compression.html | 677,346 | 82,659 | 90,494 | 162,346 | 98,173 | 92,166 | 88,148 | 88,433 | 84,112 | 81,393 |
| d3.js | 587,043 | 113,190 | 119,676 | 225,073 | 131,698 | 122,958 | 114,870 | 119,026 | 114,088 | 113,727 |
| lodash.js | 544,098 | 75,435 | 78,280 | 159,693 | 89,566 | 80,181 | 73,272 | 71,129 | 76,232 | 74,460 |
| jquery.js | 285,314 | 71,595 | 73,760 | 128,297 | 79,990 | 74,935 | 71,639 | 68,325 | 72,580 | 69,545 |
| bootstrap.css | 281,046 | 25,577 | 27,108 | 67,370 | 31,229 | 28,342 | 27,293 | 24,839 | 25,956 | 24,501 |
| react-dom.production.min.js | 131,835 | 37,837 | 39,333 | 63,212 | 41,401 | 40,013 | 38,452 | 38,422 | 38,280 | 37,180 |

### v4-blind.jsonl: 3 files, 150,000,000 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 15,951,634 | +3.03% | -0.05% | 2.60 | 193 | all 3 files |
| hz-fast | 17,242,646 | +11.37% | +8.04% | 2.35 | 807 | all 3 files |
| pv4-1 | 45,475,130 | +193.73% | +184.93% | 587.74 | 1252 | all 3 files |
| pv4-6 | 20,578,804 | +32.92% | +28.94% | 37.35 | 865 | FAILED on 1 of 3: mingw-w64-gcc-tar-first50M |
| pv4-8 | 18,406,945 | +18.89% | +15.33% | 2.22 | 863 | FAILED on 1 of 3: mingw-w64-gcc-tar-first50M |
| pv4-9 | 19,333,387 | +24.88% | +21.14% | 4.13 | 625 | FAILED on 1 of 3: mingw-w64-gcc-tar-first50M |
| pv4-10 | 14,931,886 | -3.55% | -6.44% | 2.88 | 73 | all 3 files |
| xz-9e | 15,482,124 | +0.00% | -2.99% | 2.24 | 172 | all 3 files |
| brotli-11 | 15,959,881 | +3.09% | +0.00% | 0.72 | 634 | all 3 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| linux-6.12-tar-at500M | 50,000,000 | 505,979 | 702,944 | 6,952,858 | 1,076,743 | 731,670 | 1,000,699 | 1,048,015 | 497,548 | 609,163 |
| wiki-enwik9-at500M | 50,000,000 | 4,966,253 | 5,323,583 | 12,440,842 | 6,516,301 | 5,557,187 | 5,031,880 | 4,047,476 | 5,012,216 | 5,087,458 |
| mingw-w64-gcc-tar-first50M | 50,000,000 | 10,479,402 | 11,216,119 | 26,081,430 | 12,985,760 (BROKEN) | 12,118,088 (BROKEN) | 13,300,808 (BROKEN) | 9,836,395 | 9,972,360 | 10,263,260 |

### v4-newslices.jsonl: 2 files, 100,000,000 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 17,855,837 | -1.20% | -2.52% | 2.96 | 135 | all 2 files |
| hz-fast | 18,566,714 | +2.73% | +1.36% | 1.84 | 632 | all 2 files |
| pv4-1 | 39,239,232 | +117.12% | +114.22% | 401.69 | 1160 | all 2 files |
| pv4-6 | 21,885,806 | +21.10% | +19.48% | 23.90 | 684 | all 2 files |
| pv4-8 | 19,445,600 | +7.60% | +6.16% | 1.80 | 705 | all 2 files |
| pv4-9 | 18,272,404 | +1.11% | -0.25% | 3.13 | 403 | all 2 files |
| pv4-10 | 17,628,046 | -2.46% | -3.76% | 11.29 | 45 | all 2 files |
| xz-9e | 18,072,652 | +0.00% | -1.34% | 1.83 | 121 | all 2 files |
| brotli-11 | 18,317,530 | +1.35% | +0.00% | 0.68 | 439 | all 2 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| linux-6.12-tar-at1000M | 50,000,000 | 6,541,944 | 6,885,263 | 15,766,741 | 8,147,425 | 7,225,541 | 6,767,866 | 7,060,082 | 6,636,440 | 6,712,976 |
| wiki-enwik9-at900M | 50,000,000 | 11,313,893 | 11,681,451 | 23,472,491 | 13,738,381 | 12,220,059 | 11,504,538 | 10,567,964 | 11,436,212 | 11,604,554 |

### v4-mingw100.jsonl: 1 files, 50,000,000 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 12,443,969 | -6.14% | -8.77% | 2.93 | 94 | all 1 files |
| hz-fast | 13,709,203 | +3.40% | +0.50% | 2.36 | 388 | all 1 files |
| pv4-1 | 27,043,079 | +103.97% | +98.26% | 445.80 | 1084 | all 1 files |
| pv4-6 | stopped on every file | | | | | |
| pv4-8 | stopped on every file | | | | | |
| pv4-9 | stopped on every file | | | | | |
| pv4-10 | 12,714,531 | -4.10% | -6.79% | 1.27 | 86 | all 1 files |
| xz-9e | 13,258,184 | +0.00% | -2.80% | 2.84 | 83 | all 1 files |
| brotli-11 | 13,640,483 | +2.88% | +0.00% | 0.52 | 289 | all 1 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mingw-w64-gcc-tar-at100M | 50,000,000 | 12,443,969 | 13,709,203 | 27,043,079 | stopped | stopped | stopped | 12,714,531 | 13,258,184 | 13,640,483 |

### v4-pacatrain.jsonl: 6 files, 6,411,458 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 2,381,738 | -4.66% | -4.96% | 1.78 | 67 | all 6 files |
| hz-fast | 2,573,135 | +3.00% | +2.68% | 4.13 | 308 | all 6 files |
| pv4-1 | 3,765,531 | +50.73% | +50.26% | 299.77 | 595 | all 6 files |
| pv4-6 | 2,165,290 | -13.33% | -13.59% | 29.84 | 427 | all 6 files |
| pv4-8 | 2,124,336 | -14.97% | -15.23% | 6.73 | 428 | all 6 files |
| pv4-9 | 2,093,256 | -16.21% | -16.47% | 8.43 | 375 | all 6 files |
| pv4-10 | 2,070,856 | -17.11% | -17.36% | 3.65 | 127 | all 6 files |
| xz-9e | 2,498,204 | +0.00% | -0.31% | 3.46 | 58 | all 6 files |
| brotli-11 | 2,505,933 | +0.31% | +0.00% | 0.88 | 182 | all 6 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| tabular.csv | 2,097,152 | 449,104 | 477,187 | 925,248 | 316,797 | 316,797 | 319,070 | 319,049 | 447,148 | 453,432 |
| tensors.bin | 2,097,152 | 1,506,777 | 1,653,918 | 1,999,649 | 1,355,550 | 1,355,550 | 1,338,722 | 1,338,722 | 1,621,112 | 1,634,475 |
| source.code | 1,061,228 | 193,460 | 202,833 | 384,047 | 223,777 | 208,430 | 197,521 | 197,428 | 195,984 | 190,742 |
| prose.txt | 631,638 | 156,632 | 162,186 | 284,785 | 177,136 | 166,494 | 159,708 | 147,678 | 157,840 | 153,623 |
| structured.json | 524,288 | 75,746 | 76,995 | 171,782 | 91,998 | 77,033 | 78,203 | 67,947 | 76,088 | 73,660 |
| web.html | 0 | 19 | 16 | 20 | 32 | 32 | 32 | 32 | 32 | 1 |

### v4-pacaholdout.jsonl: 6 files, 6,412,193 input bytes

| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |
|---|---:|---:|---:|---:|---:|---|
| hz-max | 2,352,508 | -5.06% | -4.95% | 1.72 | 69 | all 6 files |
| hz-fast | 2,546,055 | +2.75% | +2.87% | 4.14 | 344 | all 6 files |
| pv4-1 | 3,780,439 | +52.57% | +52.74% | 306.01 | 596 | all 6 files |
| pv4-6 | 2,064,452 | -16.69% | -16.59% | 30.50 | 427 | all 6 files |
| pv4-8 | 2,024,284 | -18.31% | -18.21% | 6.78 | 428 | all 6 files |
| pv4-9 | 2,006,970 | -19.01% | -18.91% | 8.66 | 379 | all 6 files |
| pv4-10 | 1,993,764 | -19.54% | -19.45% | 3.89 | 126 | all 6 files |
| xz-9e | 2,477,912 | +0.00% | +0.11% | 2.96 | 58 | all 6 files |
| brotli-11 | 2,475,071 | -0.11% | +0.00% | 0.84 | 182 | all 6 files |

| File | Bytes in | hz-max | hz-fast | pv4-1 | pv4-6 | pv4-8 | pv4-9 | pv4-10 | xz-9e | brotli-11 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| tabular.csv | 2,097,152 | 387,202 | 411,044 | 914,434 | 185,437 | 185,437 | 199,436 | 199,436 | 383,164 | 390,678 |
| tensors.bin | 2,097,152 | 1,533,131 | 1,685,627 | 2,022,362 | 1,381,179 | 1,381,179 | 1,367,747 | 1,367,747 | 1,658,296 | 1,658,927 |
| source.code | 1,050,730 | 208,931 | 217,891 | 400,139 | 239,024 | 222,812 | 208,679 | 211,066 | 211,480 | 206,906 |
| prose.txt | 642,871 | 149,703 | 156,707 | 276,000 | 169,425 | 159,767 | 156,350 | 149,780 | 151,084 | 146,995 |
| structured.json | 524,288 | 73,522 | 74,770 | 167,484 | 89,355 | 75,057 | 74,726 | 65,703 | 73,856 | 71,564 |
| web.html | 0 | 19 | 16 | 20 | 32 | 32 | 32 | 32 | 32 | 1 |

## The blind MinGW slice, paca builds and levels (v4-detail.txt)

```
== tar members around byte 349,380 (GNU tar block numbers x 512 = header offset)
holds it: block 135: -rwxr-xr-x root/root   3303828 2026-11-13 15:20 mingw64/bin/c++.exe
next:     block 6589: -rwxr-xr-x root/root   3300756 2026-11-13 15:20 mingw64/bin/cc.exe
paca-7253b5b -9 in: c_rc=0 d_rc=0 in=50000000 packed=13300808 out=50000000 differing_bytes=100 first_diff_byte_1based=349380 c_sec=21.8 ==> c.err <==  ==> d.err <== 
paca-7253b5b -9 w1m: c_rc=0 d_rc=0 in=1048576 packed=483938 out=1048576 differing_bytes=3 first_diff_byte_1based=349380 c_sec=0.3 ==> c.err <==  ==> d.err <== 
paca-7253b5b -9 w64k: c_rc=0 d_rc=0 in=65536 packed=31070 out=65536 differing_bytes=3 first_diff_byte_1based=32768 c_sec=0.0 ==> c.err <==  ==> d.err <== 
paca-v4 -1 in: c_rc=0 d_rc=0 in=50000000 packed=26081430 out=50000000 differing_bytes=0 first_diff_byte_1based=none c_sec=0.2 ==> c.err <==  ==> d.err <== 
paca-v4 -1 w1m: c_rc=0 d_rc=0 in=1048576 packed=703862 out=1048576 differing_bytes=0 first_diff_byte_1based=none c_sec=0.0 ==> c.err <==  ==> d.err <== 
paca-v4 -1 w64k: c_rc=0 d_rc=0 in=65536 packed=44186 out=65536 differing_bytes=0 first_diff_byte_1based=none c_sec=0.0 ==> c.err <==  ==> d.err <== 
paca-v4 -6 in: c_rc=0 d_rc=0 in=50000000 packed=12985760 out=50000000 differing_bytes=90 first_diff_byte_1based=1101388 c_sec=2.8 ==> c.err <==  ==> d.err <== 
paca-v4 -6 w1m: c_rc=0 d_rc=0 in=1048576 packed=504689 out=1048576 differing_bytes=3 first_diff_byte_1based=349380 c_sec=0.1 ==> c.err <==  ==> d.err <== 
paca-v4 -6 w64k: c_rc=0 d_rc=0 in=65536 packed=31756 out=65536 differing_bytes=3 first_diff_byte_1based=32768 c_sec=0.0 ==> c.err <==  ==> d.err <== 
paca-v4 -8 in: c_rc=0 d_rc=0 in=50000000 packed=12118088 out=50000000 differing_bytes=91 first_diff_byte_1based=1101388 c_sec=24.2 ==> c.err <==  ==> d.err <== 
paca-v4 -8 w1m: c_rc=0 d_rc=0 in=1048576 packed=487668 out=1048576 differing_bytes=3 first_diff_byte_1based=349380 c_sec=0.3 ==> c.err <==  ==> d.err <== 
paca-v4 -8 w64k: c_rc=0 d_rc=0 in=65536 packed=30919 out=65536 differing_bytes=3 first_diff_byte_1based=32768 c_sec=0.1 ==> c.err <==  ==> d.err <== 
paca-v4 -9 in: c_rc=0 d_rc=0 in=50000000 packed=13300808 out=50000000 differing_bytes=100 first_diff_byte_1based=349380 c_sec=21.9 ==> c.err <==  ==> d.err <== 
paca-v4 -9 w1m: c_rc=0 d_rc=0 in=1048576 packed=483938 out=1048576 differing_bytes=3 first_diff_byte_1based=349380 c_sec=0.3 ==> c.err <==  ==> d.err <== 
paca-v4 -9 w64k: c_rc=0 d_rc=0 in=65536 packed=31070 out=65536 differing_bytes=3 first_diff_byte_1based=32768 c_sec=0.0 ==> c.err <==  ==> d.err <== 
paca-v4 -10 in: c_rc=0 d_rc=0 in=50000000 packed=9836395 out=50000000 differing_bytes=0 first_diff_byte_1based=none c_sec=45.1 ==> c.err <==  ==> d.err <== 
paca-v4 -10 w1m: c_rc=0 d_rc=0 in=1048576 packed=466806 out=1048576 differing_bytes=0 first_diff_byte_1based=none c_sec=0.4 ==> c.err <==  ==> d.err <== 
paca-v4 -10 w64k: c_rc=0 d_rc=0 in=65536 packed=30371 out=65536 differing_bytes=0 first_diff_byte_1based=none c_sec=0.0 ==> c.err <==  ==> d.err <== 
```

## Root-cause test: the x86 BCJ skip test flipped to LZMA's (v4-bcjfix.txt, bench/v4/bcjfix-test.sh)

```
== the whole patch:
diff --git a/codec/paca_transforms.c b/codec/paca_transforms.c
index bc4d063..2184710 100644
--- a/codec/paca_transforms.c
+++ b/codec/paca_transforms.c
@@ -721,7 +721,7 @@ static void x86_bcj_lzma_exact(uint8_t *data, size_t size, uint32_t ip, int enco
             mask = (mask << (d - 1u)) & 7u;
             if (mask != 0u) {
                 uint8_t b = data[pos + 4u - kMaskToBitNum[mask]];
-                if (!kMaskToAllowed[mask] || (b != 0x00u && b != 0xFFu)) {
+                if (!kMaskToAllowed[mask] || (b == 0x00u || b == 0xFFu)) {
                     prev_pos = pos;
                     mask = (mask << 1) | 1u;
                     pos++;
patched build: ok
paca-orig -9 first50M: c_rc=0 d_rc=0 packed=13300808 differing_bytes=100 first_diff=349380 c_sec=21.4
paca-fixed -9 first50M: c_rc=0 d_rc=0 packed=13269828 differing_bytes=0 first_diff= c_sec=21.0
paca-orig -8 first50M: c_rc=0 d_rc=0 packed=12118088 differing_bytes=91 first_diff=1101388 c_sec=23.7
paca-fixed -8 first50M: c_rc=0 d_rc=0 packed=12087086 differing_bytes=0 first_diff= c_sec=23.5
paca-orig -6 first50M: c_rc=0 d_rc=0 packed=12985760 differing_bytes=90 first_diff=1101388 c_sec=2.7
paca-fixed -6 first50M: c_rc=0 d_rc=0 packed=12954590 differing_bytes=0 first_diff= c_sec=2.7
paca-fixed -9 at100M: c_rc=0 d_rc=0 packed=14753309 differing_bytes=0 first_diff= c_sec=25.8
paca-fixed -8 at100M: c_rc=0 d_rc=0 packed=14990303 differing_bytes=0 first_diff= c_sec=24.3
paca-fixed -6 at100M: c_rc=0 d_rc=0 packed=17570988 differing_bytes=0 first_diff= c_sec=3.2
```

## paca v4 compressions stopped by the watchdog (v4-paca-killed.txt)

```
2026-12-05T17:59:08Z stopped pid 168749 after 303s (limit 300): /tmp/tmp.ZIuEdZK6fT/pacav4 -6 c
2026-12-05T18:04:13Z stopped pid 169638 after 305s (limit 300): /tmp/tmp.ZIuEdZK6fT/pacav4 -8 c
2026-12-05T18:09:19Z stopped pid 170622 after 305s (limit 300): /tmp/tmp.ZIuEdZK6fT/pacav4 -9 c
```

## Builds on the VMs (build-*.txt)

```
sample 664043 bytes
== gcc: make rc=2 extra_flags=-D_GNU_SOURCE warnings=21 (cc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0)
  No directory
  No directory
  93290 compiler/libpaca_jit.a
  jit-related symbols in the CLI: 0
  -1 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -2 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -3 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -4 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -5 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -6 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -7 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -8 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -9 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
  -10 c_rc=127 d_rc=127 0 FAIL ==> /home/hzext/v4tmp/ce <== bash: line 15: ./codec/paca: No such file or directory  ==> /home/hzext/v4tmp/de <== bash: line 15: ./codec/paca: No such file or directory 
== clang: make rc=0 extra_flags=none warnings=0 (Ubuntu clang version 18.1.3 (1ubuntu1))
  625968 codec/paca
  7032 codec/paca_turbo_arm64.o
  100002 compiler/libpaca_jit.a
  jit-related symbols in the CLI: 19
  -1 c_rc=0 d_rc=0 354121 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -2 c_rc=0 d_rc=0 285938 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -3 c_rc=0 d_rc=0 238728 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -4 c_rc=0 d_rc=0 238728 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -5 c_rc=0 d_rc=0 238728 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -6 c_rc=0 d_rc=0 224623 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -7 c_rc=0 d_rc=0 209717 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -8 c_rc=0 d_rc=0 220088 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -9 c_rc=0 d_rc=0 207806 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
  -10 c_rc=0 d_rc=0 154384 ok ==> /home/hzext/v4tmp/ce <==  ==> /home/hzext/v4tmp/de <== 
```

## Malformed-input fuzz: v4-fuzz-L1-L6.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
crcfix does NOT reproduce the CRCs of s1 -1: no fix cases for it
WARN: UBSan build does not round-trip s1 -6
crcfix does NOT reproduce the CRCs of s2 -1: no fix cases for it
WARN: UBSan build does not round-trip s2 -6
crcfix does NOT reproduce the CRCs of s3 -1: no fix cases for it
WARN: UBSan build does not round-trip s3 -6
crcfix does NOT reproduce the CRCs of s4 -1: no fix cases for it
WARN: UBSan build does not round-trip s4 -6
crcfix does NOT reproduce the CRCs of s5 -1: no fix cases for it
crcfix does NOT reproduce the CRCs of s6 -1: no fix cases for it
crcfix does NOT reproduce the CRCs of s8 -1: no fix cases for it
WARN: UBSan build does not round-trip s8 -6
crcfix does NOT reproduce the CRCs of s9 -1: no fix cases for it
WARN: UBSan build does not round-trip s9 -6
crcfix does NOT reproduce the CRCs of sm -1: no fix cases for it
WARN: ASan build does not round-trip sm -6
WARN: portable ASan build does not round-trip sm -6
WARN: UBSan build does not round-trip sm -6
crcfix reproduces the CRCs of 11 of 20 valid streams
undefined behaviour on VALID streams (count, site):
     10 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:99:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:98:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:97:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:96:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:101:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_fast_lz.c:101:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     10 codec/paca_fast_lz.c:100:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:225:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:225:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o15_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:224:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:223:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:222:19: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:221:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:221:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:221:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:220:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:220:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:220:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:219:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:218:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:217:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:216:43: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:216:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:216:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:215:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:215:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:215:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:214:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:214:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:214:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:213:48: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     10 codec/paca_codec.c:213:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:213:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     10 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     10 codec/paca_codec.c:212:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_fast_lz.c:365:33: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:364:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:363:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:362:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_fast_lz.c:362:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1065:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1061:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1057:55: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_tans.c:1458:39: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      3 codec/paca_tans.c:1456:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:722:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:721:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:720:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      3 codec/paca_fast_lz.c:720:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:703:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1031:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      2 codec/paca_img2d.c:787:63: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      2 codec/paca_codec.c:1697:78: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_tans.c:1517:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:1516:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:1515:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      1 codec/paca_tans.c:1515:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      1 codec/paca_fast_lz.c:1036:63: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
9000 cases
crcfix applied to 3000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-174059
paca-asan L1 raw reject-block: 2276 cases
paca-asan L1 raw reject-frame: 721 cases
paca-asan L1 raw same: 3 cases
paca-asan L6 fix WRONG: 734 cases
paca-asan L6 fix reject-block: 1776 cases
paca-asan L6 fix reject-frame: 458 cases
paca-asan L6 fix same: 32 cases
paca-asan L6 raw reject-frame: 2992 cases
paca-asan L6 raw same: 8 cases
paca-asan-port L1 raw reject-block: 2276 cases
paca-asan-port L1 raw reject-frame: 721 cases
paca-asan-port L1 raw same: 3 cases
paca-asan-port L6 fix WRONG: 734 cases
paca-asan-port L6 fix reject-block: 1776 cases
paca-asan-port L6 fix reject-frame: 458 cases
paca-asan-port L6 fix same: 32 cases
paca-asan-port L6 raw reject-frame: 2992 cases
paca-asan-port L6 raw same: 8 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```

## Malformed-input fuzz: v4-fuzz-L10.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
WARN: UBSan build does not round-trip s2 -10
WARN: UBSan build does not round-trip s4 -10
WARN: UBSan build does not round-trip s9 -10
crcfix reproduces the CRCs of 10 of 10 valid streams
undefined behaviour on VALID streams (count, site):
      6 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:99:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:98:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:97:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:96:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:101:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_fast_lz.c:101:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      6 codec/paca_fast_lz.c:100:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:225:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:225:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o15_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:224:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:223:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:222:19: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:221:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:221:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:221:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:220:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:220:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:220:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:219:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:218:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:217:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:216:43: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:216:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:216:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:215:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:215:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:215:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:214:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:214:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:214:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:213:48: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_codec.c:213:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:213:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      6 codec/paca_codec.c:212:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_ultra_lz.c:305:24: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:304:43: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:297:74: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:297:40: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:279:24: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:278:43: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:271:74: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:271:40: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:228:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:227:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:222:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:221:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:211:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:210:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:205:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:204:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:198:32: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:197:32: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:192:39: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1766:26: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1766:21: runtime error: store to misaligned address NxN for type 'uint32_t *' (aka 'unsigned int *'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1718:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1715:90: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1714:101: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1711:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1708:86: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1700:86: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1699:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1692:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1690:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1680:92: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1678:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1674:54: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1665:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1661:83: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1654:57: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1647:58: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1635:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1633:80: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:72: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:59: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:46: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:33: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:28: runtime error: load of misaligned address NxN for type 'uint32_t' (aka 'unsigned int'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:8: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:5: runtime error: store to misaligned address NxN for type 'uint32_t' (aka 'unsigned int'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:53: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:38: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:23: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1257:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1256:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1255:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1254:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1253:51: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1251:55: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1250:29: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1249:27: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1248:27: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1246:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1245:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1244:56: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1244:100: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1243:37: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1242:37: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1241:68: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      2 codec/paca_tans.c:1458:39: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      2 codec/paca_tans.c:1456:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      2 codec/paca_img2d.c:787:63: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      2 codec/paca_codec.c:1697:78: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1765:42: runtime error: load of misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1765:37: runtime error: store to misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1594:29: runtime error: load of misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1594:20: runtime error: store to misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
6000 cases
crcfix applied to 3000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-174301
paca-asan L10 fix WRONG: 660 cases
paca-asan L10 fix reject-block: 1994 cases
paca-asan L10 fix reject-frame: 248 cases
paca-asan L10 fix reject-other: 64 cases
paca-asan L10 fix same: 34 cases
paca-asan L10 raw reject-frame: 2988 cases
paca-asan L10 raw same: 12 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```

## Malformed-input fuzz: v4-fuzz-L8-L9.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
WARN: UBSan build does not round-trip s1 -8
WARN: UBSan build does not round-trip s1 -9
WARN: UBSan build does not round-trip s2 -8
WARN: UBSan build does not round-trip s2 -9
WARN: UBSan build does not round-trip s3 -8
WARN: UBSan build does not round-trip s3 -9
WARN: UBSan build does not round-trip s4 -8
WARN: UBSan build does not round-trip s4 -9
WARN: UBSan build does not round-trip s8 -8
WARN: UBSan build does not round-trip s8 -9
WARN: UBSan build does not round-trip s9 -8
WARN: UBSan build does not round-trip s9 -9
WARN: ASan build does not round-trip sm -8
WARN: portable ASan build does not round-trip sm -8
WARN: UBSan build does not round-trip sm -8
WARN: ASan build does not round-trip sm -9
WARN: UBSan build does not round-trip sm -9
crcfix reproduces the CRCs of 20 of 20 valid streams
undefined behaviour on VALID streams (count, site):
     20 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:99:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:225:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:225:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o15_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:224:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:223:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:222:19: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:221:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:221:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:221:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:220:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:220:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:220:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:219:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:218:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:217:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:216:43: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:216:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:216:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:215:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:215:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:215:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:214:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:214:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:214:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:213:48: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:213:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:213:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:212:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      5 codec/paca_tans.c:1458:39: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      5 codec/paca_tans.c:1456:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1088:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1087:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1086:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_tans.c:1086:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1068:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_img2d.c:787:63: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      4 codec/paca_codec.c:1697:78: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:365:33: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:364:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:363:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:362:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      3 codec/paca_fast_lz.c:362:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1065:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1061:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1057:55: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:1031:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2394:52: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:1583:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_fast_lz.c:722:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      2 codec/paca_fast_lz.c:721:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      2 codec/paca_fast_lz.c:720:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      2 codec/paca_fast_lz.c:720:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      2 codec/paca_fast_lz.c:703:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2452:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2417:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:1637:67: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_fast_lz.c:1036:63: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
12000 cases
crcfix applied to 6000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-174645
paca-asan L8 fix WRONG: 796 cases
paca-asan L8 fix reject-block: 1705 cases
paca-asan L8 fix reject-frame: 466 cases
paca-asan L8 fix same: 33 cases
paca-asan L8 raw reject-frame: 2995 cases
paca-asan L8 raw same: 5 cases
paca-asan L9 fix WRONG: 790 cases
paca-asan L9 fix reject-block: 1716 cases
paca-asan L9 fix reject-frame: 461 cases
paca-asan L9 fix same: 33 cases
paca-asan L9 raw WRONG: 1 cases
paca-asan L9 raw reject-frame: 2997 cases
paca-asan L9 raw same: 2 cases
paca-asan-port L8 fix WRONG: 796 cases
paca-asan-port L8 fix reject-block: 1705 cases
paca-asan-port L8 fix reject-frame: 466 cases
paca-asan-port L8 fix same: 33 cases
paca-asan-port L8 raw reject-frame: 2995 cases
paca-asan-port L8 raw same: 5 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```

## Malformed-input fuzz: v4-fuzz-r2-L1.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
crcfix reproduces the CRCs of 10 of 10 valid streams
undefined behaviour on VALID streams (count, site):
12000 cases
crcfix applied to 6000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-181913
paca-asan L1 fix WRONG: 2071 cases
paca-asan L1 fix reject-block: 3498 cases
paca-asan L1 fix reject-frame: 358 cases
paca-asan L1 fix same: 73 cases
paca-asan L1 raw reject-block: 4549 cases
paca-asan L1 raw reject-frame: 1434 cases
paca-asan L1 raw same: 17 cases
paca-asan-port L1 fix WRONG: 2071 cases
paca-asan-port L1 fix reject-block: 3498 cases
paca-asan-port L1 fix reject-frame: 358 cases
paca-asan-port L1 fix same: 73 cases
paca-asan-port L1 raw reject-block: 4549 cases
paca-asan-port L1 raw reject-frame: 1434 cases
paca-asan-port L1 raw same: 17 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```

## Malformed-input fuzz: v4-fuzz-r2-L6-L8.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
WARN: ASan build does not round-trip sm -6
WARN: portable ASan build does not round-trip sm -6
WARN: UBSan build does not round-trip sm -6
WARN: ASan build does not round-trip sm -8
WARN: portable ASan build does not round-trip sm -8
WARN: UBSan build does not round-trip sm -8
crcfix reproduces the CRCs of 20 of 20 valid streams
undefined behaviour on VALID streams (count, site):
     20 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:99:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:98:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:97:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:96:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_fast_lz.c:101:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     20 codec/paca_fast_lz.c:100:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:225:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:225:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o15_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:224:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:223:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:222:19: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:221:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:221:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:221:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:220:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:220:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:220:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:219:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:218:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:217:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:216:43: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:216:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:216:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:215:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:215:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:215:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:214:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:214:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:214:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:213:48: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     20 codec/paca_codec.c:213:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:213:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     20 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     20 codec/paca_codec.c:212:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      8 codec/paca_fast_lz.c:365:33: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:364:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:363:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:362:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      8 codec/paca_fast_lz.c:362:16: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1065:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1061:48: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1057:55: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1054:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1053:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1052:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      8 codec/paca_fast_lz.c:1031:59: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
      7 codec/paca_fast_lz.c:722:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      7 codec/paca_fast_lz.c:721:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      7 codec/paca_fast_lz.c:720:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      7 codec/paca_fast_lz.c:720:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      7 codec/paca_fast_lz.c:703:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      6 codec/paca_tans.c:1517:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_tans.c:1516:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_tans.c:1515:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      6 codec/paca_tans.c:1515:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_tans.c:1458:39: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      6 codec/paca_tans.c:1456:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_img2d.c:787:63: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:334:33: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:331:76: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:331:47: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:331:31: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
      4 codec/paca_fast_lz.c:331:31: runtime error: load of misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_codec.c:1697:78: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:707:28: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:706:47: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:706:31: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      3 codec/paca_fast_lz.c:706:31: runtime error: load of misaligned address NxN for type 'bool', which requires N byte alignment
      2 codec/paca_fast_lz.c:1036:63: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
6000 cases
crcfix applied to 3000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-181851
paca-asan L6 fix WRONG: 370 cases
paca-asan L6 fix reject-block: 895 cases
paca-asan L6 fix reject-frame: 220 cases
paca-asan L6 fix same: 15 cases
paca-asan L6 raw reject-frame: 1493 cases
paca-asan L6 raw same: 7 cases
paca-asan L8 fix WRONG: 380 cases
paca-asan L8 fix reject-block: 880 cases
paca-asan L8 fix reject-frame: 224 cases
paca-asan L8 fix same: 16 cases
paca-asan L8 raw reject-frame: 1497 cases
paca-asan L8 raw same: 3 cases
paca-asan-port L6 fix WRONG: 370 cases
paca-asan-port L6 fix reject-block: 895 cases
paca-asan-port L6 fix reject-frame: 220 cases
paca-asan-port L6 fix same: 15 cases
paca-asan-port L6 raw reject-frame: 1493 cases
paca-asan-port L6 raw same: 7 cases
paca-asan-port L8 fix WRONG: 380 cases
paca-asan-port L8 fix reject-block: 880 cases
paca-asan-port L8 fix reject-frame: 224 cases
paca-asan-port L8 fix same: 16 cases
paca-asan-port L8 raw reject-frame: 1497 cases
paca-asan-port L8 raw same: 3 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```

## Malformed-input fuzz: v4-fuzz-r2-L9-L10.txt

```
seed sm: first 1 MiB of /home/hzext/v4fuzz/seed-mingw
ASan positive control: heap overflow caught (exit 99)
WARN: ASan build does not round-trip sm -9
WARN: UBSan build does not round-trip sm -9
crcfix reproduces the CRCs of 20 of 20 valid streams
undefined behaviour on VALID streams (count, site):
     16 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:99:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:99:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:98:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:98:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:97:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:97:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:96:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:96:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:101:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:101:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_fast_lz.c:101:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_seq_tans_cache_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:100:8: runtime error: member access within misaligned address NxN for type 'pf_reuse_t', which requires N byte alignment
     16 codec/paca_fast_lz.c:100:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:225:8: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:225:21: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:225:14: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o15_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:224:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:224:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:223:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:223:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:222:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:222:19: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:221:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:221:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:221:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:220:52: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:220:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:220:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:219:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:219:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:218:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:218:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:217:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:217:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:216:43: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:216:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:216:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:215:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:215:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:215:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:214:42: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:214:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:214:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:213:48: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
     16 codec/paca_codec.c:213:36: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:213:33: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
     16 codec/paca_codec.c:212:8: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
     16 codec/paca_codec.c:212:15: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_ultra_lz.c:305:24: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:304:43: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:297:74: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:297:40: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:279:24: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:278:43: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:271:74: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:271:40: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:228:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:227:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:222:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:221:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:211:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:210:5: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:205:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:204:20: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:198:32: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:197:32: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:192:39: runtime error: member access within misaligned address NxN for type 'ul_cdf16_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1766:26: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1766:21: runtime error: store to misaligned address NxN for type 'uint32_t *' (aka 'unsigned int *'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1718:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1715:90: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1714:101: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1711:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1708:86: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1700:86: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1699:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1692:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1690:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1680:92: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1678:88: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1674:54: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1665:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1661:83: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1654:57: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1647:58: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1635:84: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1633:80: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:72: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:59: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:46: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:33: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1626:28: runtime error: load of misaligned address NxN for type 'uint32_t' (aka 'unsigned int'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:8: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:5: runtime error: store to misaligned address NxN for type 'uint32_t' (aka 'unsigned int'), which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:53: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:38: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1258:23: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1257:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1256:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1255:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1254:25: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1253:51: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1251:55: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1250:29: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1249:27: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1248:27: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1246:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1245:52: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1244:56: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1244:100: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1243:37: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1242:37: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_ultra_lz.c:1241:68: runtime error: member access within misaligned address NxN for type 'ul_mod_t', which requires N byte alignment
      4 codec/paca_tans.c:1517:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1516:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1515:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_tans.c:1515:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1458:39: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1456:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o1_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1088:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1087:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1086:20: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_tans.c:1086:20: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1072:28: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1071:47: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1071:31: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_tans.c:1071:31: runtime error: load of misaligned address NxN for type 'bool', which requires N byte alignment
      4 codec/paca_tans.c:1068:36: runtime error: member access within misaligned address NxN for type 'paca_tans_o0_cache_t', which requires N byte alignment
      4 codec/paca_img2d.c:787:63: runtime error: member access within misaligned address NxN for type 'paca_img2d_reuse_t', which requires N byte alignment
      4 codec/paca_codec.c:1697:78: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_lz.c:1651:67: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_lz.c:1644:67: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_lz.c:1637:67: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      3 codec/paca_lz.c:1583:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2513:60: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2509:56: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2506:56: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2503:56: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:2394:52: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:1661:60: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      2 codec/paca_lz.c:1657:67: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1765:42: runtime error: load of misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1765:37: runtime error: store to misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1594:29: runtime error: load of misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_ultra_lz.c:1594:20: runtime error: store to misaligned address NxN for type 'ul_mod_t *', which requires N byte alignment
      1 codec/paca_tans.c:2952:16: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2951:16: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2950:16: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2949:16: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2948:16: runtime error: store to misaligned address NxN for type 'bool', which requires N byte alignment
      1 codec/paca_tans.c:2948:16: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2941:68: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2936:71: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2924:24: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2923:24: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2916:23: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2915:93: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2915:52: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_tans.c:2905:84: runtime error: member access within misaligned address NxN for type 'paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2526:55: runtime error: applying non-zero offset N to null pointer
      1 codec/paca_lz.c:2459:60: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2452:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2427:73: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2421:73: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2417:63: runtime error: member access within misaligned address NxN for type 'paca_lz_reuse_t', which requires N byte alignment
      1 codec/paca_lz.c:2183:45: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2182:45: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2181:45: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2180:45: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2160:41: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2159:27: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2158:18: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2157:41: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
      1 codec/paca_lz.c:2155:36: runtime error: member access within misaligned address NxN for type 'const paca_tans_gram_cache_t', which requires N byte alignment
6000 cases
crcfix applied to 3000 fix cases
findings in /home/hzext/fuzz-findings/run-20261205-181858
paca-asan L10 fix WRONG: 337 cases
paca-asan L10 fix reject-block: 997 cases
paca-asan L10 fix reject-frame: 115 cases
paca-asan L10 fix reject-other: 35 cases
paca-asan L10 fix same: 16 cases
paca-asan L10 raw reject-frame: 1495 cases
paca-asan L10 raw same: 5 cases
paca-asan L9 fix WRONG: 365 cases
paca-asan L9 fix reject-block: 893 cases
paca-asan L9 fix reject-frame: 224 cases
paca-asan L9 fix same: 18 cases
paca-asan L9 raw reject-frame: 1498 cases
paca-asan L9 raw same: 2 cases
distinct ASan reports (count, summary):
undefined behaviour on MALFORMED cases at sites never hit by valid streams (count, family and site):
```
