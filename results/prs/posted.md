# Pull requests opened on runablehq/paca

Opened 2026-12-06 13:52 IST from the fork https://github.com/Sarthak195/paca (owner chose "Open all five"), base main d49c133.
Bodies and titles are the files in this folder, posted unchanged.

| PR | Issue | Branch | Commit | Title |
|---|---|---|---|---|
| https://github.com/runablehq/paca/pull/7 | #1 | fix/x86-bcj | 2cd5e91 | Fix inverted x86 BCJ skip test; write corrected filter as id 5 |
| https://github.com/runablehq/paca/pull/8 | #2 | fix/crc-check | a154cc5 | Verify the stored original-data CRC32C in paca_decompress |
| https://github.com/runablehq/paca/pull/9 | #3 | fix/gcc-tbl | c5ddc89 | Use standard AArch64 tbl syntax so GNU as can build the Turbo asm |
| https://github.com/runablehq/paca/pull/10 | #4 | fix/ubsan-align | ce93844 | Allocate PACA_ALIGN cache structs with an aligned allocator |
| https://github.com/runablehq/paca/pull/11 | #6 | fix/test-c-exit | 6dc82af | Make test-c fail on errors and add a corrupted-stream check |

#5 (holdout share) has no PR: it is a benchmark design question, not a code bug.

After opening, the owner asked for a quick retest of #9 and #11, whose reviewers had only read the code:
bench/prs/retest-gcc-testc.sh, run from fresh clones of the pushed fork branches; output in retest-gcc-testc.log. Both pass.
