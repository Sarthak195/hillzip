export const meta = {
  name: 'paca-prs',
  description: 'Write, VM-test, review and describe five fix PRs for runablehq/paca issues #1-#4 and #6 (local commits only, nothing pushed)',
  phases: [
    { title: 'Implement', detail: 'one agent per fix, edits a local worktree, tests on its own 2-core VM as hzext' },
    { title: 'Review', detail: 'independent skeptical review per fix (two lenses for the BCJ format change)' },
    { title: 'Fix', detail: 'one fix round, only when a review raised a blocking finding' },
    { title: 'PR text', detail: 'title and body per PR from the verified results' },
  ],
}

const CHEAP = { model: 'sonnet', effort: 'medium' }
const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }

const ROOT = 'C:/Users/Sarthak/Documents/hillzip'
const PR = ROOT + '/local/pr'
const SHA = 'd49c133aa4135e4f18faa2f7c0c2eee39333343d'

const AREAS = {
  bcj: 'the x86 BCJ filter in codec/paca_transforms.c, the transform id enum and the BCJ encode/decode dispatch',
  crc: 'the original-data CRC32C check in the decode paths and codec/paca_cli.c',
  gcc: 'codec/paca_turbo_arm64.S',
  ubsan: 'heap allocation and free sites of 64-byte-aligned structs and the aligned allocator helper',
  testc: 'the Makefile test recipes',
}

const FIXES = [
  { id: 'bcj', n: 1, wt: 'x86-bcj', host: 'hzp1', tier: HARD,
    title: 'issue #1, x86 BCJ filter skip test inverted (wrong output at -3..-9 and an encoder that never finishes)',
    brief: `Design (decided; deviate only with evidence and say why):
- The encoder writes the corrected filter (skip a candidate when the protected byte IS 0x00 or 0xFF, as in xz / LZMA SDK)
  under a NEW transform id: the next free value in the transform enum (codec/paca_internal.h:174 area). Find every place a
  transform id is written, stored, range-checked, switched on or packed into a bitfield, including codec/paca_codec.c around
  598-730, 957-1035, 1286, 1605, 1719, 1821, codec/paca_fast_lz.c:574, codec/paca_lz.c:582, and any table or validation that
  would reject a new id.
- The decoder keeps today's behaviour for id 3 (PACA_TRANS_X86_BCJ) so existing streams decode byte for byte as they do now,
  and decodes the new id with the corrected test.
- Check whether the legacy id-3 decode retry loop (codec/paca_transforms.c:737-745) can loop forever on a crafted or old
  stream. If it can, bound it so that output changes only for inputs that would otherwise never terminate, and say so.
- Check paca_ultra_lz.c's own x86 BCJ (ul_x86_bcj_forward_all / ul_x86_bcj_inverse_all, used by -10): does it share the
  inverted test? Report; fix only if it has the same bug and the fix stays compatible.
- Update any format documentation in the repo that lists transform ids.
Required evidence on the VM (patched = your build, base = /home/hzext/pr/base/codec/paca):
1. patched: every level -1..-10 round-trips w64k, cxx.exe and hang.bin exactly (hang.bin under timeout 60; it must finish in
   seconds); at100M at -6, -8, -9 (timeout 300) exact.
2. compat: base-encoded streams of readme.md, seq.txt, w64k and cxx.exe at -3, -6, -8, -9, -10 decode with the patched decoder
   to exactly the bytes the base decoder produces (cmp the two decoded outputs, including the cases where base is wrong).
3. new streams on the base decoder: report what happens (a clean error is the goal; silent wrong output is a concern to report).
4. packed sizes of cxx.exe and tar50M at -6 and -9, base vs patched, and compress/decompress time at -9 on tar50M, to show
   no slowdown.` },
  { id: 'crc', n: 2, wt: 'crc-check', host: 'hzp2', tier: STANDARD,
    title: 'issue #2, paca d never checks the stored original-data CRC32C, so wrong output exits 0',
    brief: `Design: every decode path that writes the output of a frame carrying orig_crc32 (the v3 path, see
(void)hdr.orig_crc32 near codec/paca_codec.c:1860; the Ultra branch near :1635; any streaming, chunked or multi-frame path)
computes CRC32C of the decoded output and returns PACA_ERROR when it differs from the header field. Use the CRC32C helpers
already in codec/paca_internal.h:323-365 (pick the fast one the encoder uses for orig_crc32). Then check what the CLI
(codec/paca_cli.c:189-203) does with PACA_ERROR: it should print an error and exit non-zero.
Before relying on the field, confirm that every encoder path at levels -2..-10 writes orig_crc32 as CRC32C of exactly the
bytes the decoder will output (empty input, tiny input, stored/raw fallback, Ultra). Also check the older upstream commits
7253b5b (v3) and 93e6b64: if v4 can decode their streams today, confirm their orig_crc32 matches too (build them on the VM
in your work dir), so the check cannot reject valid old archives. -1 (PTB5) has no original-data CRC; leave it unless a
cheap correct check exists, and say so.
Required evidence on the VM:
1. w64k at -6, -8, -9 (decoded wrongly by base because of issue #1): patched paca d exits non-zero with an error; base exits 0.
2. a stream whose stored orig_crc32 is flipped and whose header CRC is re-signed (python helper in
   ${ROOT}/bench/issues/verify-repros.sh section B): patched exits non-zero, base exits 0.
3. every level -1..-10 round-trips readme.md, seq.txt, tar50M, cxx.exe (where base round-trips), an empty file and a 1-byte
   file, exit 0.
4. decode speed: paca d on tar50M streams at -1, -3, -6, -9, -10, base vs patched, best of 3; report overhead in percent.
Run whichever binding tests that exercise decompression build on the box (make test-cpp, test-python, test-rust, test-go)
and report which ran. Do not edit the Makefile test-c recipe; if you add a regression check, put it elsewhere in the
existing test infrastructure.` },
  { id: 'gcc', n: 3, wt: 'gcc-tbl', host: 'hzp3', tier: STANDARD,
    title: 'issue #3, the default gcc build fails on Linux aarch64 because GNU as rejects tbl.16b in codec/paca_turbo_arm64.S',
    brief: `Design: GNU as rejects the Apple arrangement-suffix form "tbl.16b v0, { v0 }, v1" at six sites in
codec/paca_turbo_arm64.S (214, 304, 411, 574, 782, 872). Rewrite them in the standard AArch64 form
"tbl v0.16b, { v0.16b }, v1.16b", which GNU as and LLVM (Apple targets included) accept. Check the file for any other
Apple-only syntax that gcc would reject once these are fixed, and how CMakeLists.txt builds the .S.
Required evidence on the VM:
1. base: make (default CC, gcc) fails with the six errors; patched: make (gcc) and make CC=clang both exit 0. Report warning
   counts; the 21 gcc warnings listed in facts.md issue 3 are pre-existing and out of scope: do not fix them.
2. the machine code is unchanged: compare the instruction words in objdump -d of codec/paca_turbo_arm64.o from base clang,
   patched clang and patched gcc (ignore formatting differences).
3. Apple target: read the Makefile's Darwin branch, then assemble the file with clang --target=arm64-apple-macos11 -c (plus
   the flags the Darwin build uses) before and after the change; report both.
4. the gcc-built binary: -1 (the Turbo asm path) round-trips readme.md, cxx.exe and tar50M exactly and writes byte-identical
   streams to base clang; every level -1..-10 round-trips readme.md.
5. a CMake build with gcc if cmake is installed (report if not).` },
  { id: 'ubsan', n: 4, wt: 'ubsan-align', host: 'hzp3', tier: STANDARD,
    title: 'issue #4, UBSan misaligned accesses: 64-byte-aligned structs allocated with plain calloc',
    brief: `Design: structs containing PACA_ALIGN(64) members (codec/paca_internal.h:623, 632, 642, 657-658, 825-826,
codec/paca_fast.h:58; grep PACA_ALIGN for others, including typedefs such as PACA_ALIGN(128) in codec/paca_fast_mf.c) need
64-byte alignment, but several are heap-allocated with plain malloc/calloc/realloc (for example codec/paca_codec.c:425-427
paca_lz_reuse_t and :442-444 pf_reuse_t; the Ultra types ul_mod_t and ul_cdf16_t; paca_tans_*_cache_t;
pf_seq_tans_cache_t; paca_img2d_reuse_t; and outer structs that embed them). Allocate each such object with an aligned
allocator and free it with the matching free. The tree already has one: pf_aligned_calloc / pf_aligned_free in
codec/paca_fast_mf.c:50-70 (static; _aligned_malloc on _WIN32, posix_memalign elsewhere). Share that helper (one definition
reachable from all sites) rather than writing a second one. Every free of a converted pointer must use the matching free
(on MSVC, free() on an _aligned_malloc pointer crashes): check all exit paths, realloc sites and ownership transfers.
Find the sites by reading the code and with a UBSan build: make CC="clang -fsanitize=undefined -fno-sanitize=function -g"
(-fno-sanitize=function is needed because of the JIT, see facts.md issue 4), UBSAN_OPTIONS=print_stacktrace=1.
Required evidence on the VM:
1. UBSan build, patched: zero "runtime error" reports for readme.md, seq.txt, w64k and cxx.exe at every level -1..-10,
   compress and decompress (give base's count for comparison). List any remaining non-alignment report; do not fix it here.
2. normal clang build: compressed streams byte-identical to base for readme.md, seq.txt, cxx.exe and tar50M at -1, -3, -6,
   -9, -10, and round trips exact wherever base is exact.
3. speed: compress and decompress time on tar50M at -3, -6, -9, -10, base vs patched, best of 3; no regression beyond noise.
4. gcc still compiles the changed .c files (the full gcc build stops at the .S file because of issue #3; compile the changed
   files with gcc -c and the Makefile's flags).` },
  { id: 'testc', n: 6, wt: 'test-c-exit', host: 'hzp2', tier: STANDARD,
    title: 'issue #6, make test-c exits 0 and prints PASS even when the round trip fails',
    brief: `Design: the test-c recipe (Makefile:87-95) is one shell line joined with ';', so a failing cmp is ignored and the
final echo sets the exit status. Make it fail (a FAIL line and a non-zero exit) when paca c, paca d or cmp fails, and remove
the temp dir on both paths. The header says "Round-trip & corruption smoke test" but no corruption case runs: add the
smallest corruption case that passes on the current code (for example flip one payload byte of out.paca and require paca d
to exit non-zero; payload CRC32C is checked today, see facts.md issue 2), or change the header text if a corruption case
would not be reliable; say which and why. Check the other Makefile targets (and CMake test definitions, if any) for the same
';' pattern hiding failures and fix those the same way. Report whether scripts/verify_all.sh exits non-zero on failure;
change it only if it has the same bug. The recipe must stay POSIX sh (make runs /bin/sh, also on macOS). Leave the existing
payload text (it contains an em dash) unchanged.
Required evidence on the VM:
1. patched: make test-c prints PASS and exits 0 with the real build.
2. with codec/paca replaced by the stand-in from facts.md issue 6 (writes "garbage" to its last argument): base prints PASS
   and exits 0; patched prints FAIL and exits non-zero. Same for a stand-in that exits 1 without writing anything.
3. make test (whole suite) on base and patched; other targets may fail for unrelated reasons, report them.` },
]

const others = f => FIXES.filter(g => g.id !== f.id).map(g => AREAS[g.id]).join('; ')

const vmRules = (f, dir) => `Running code: paca is third-party code. Never build or run anything from the paca tree on this Windows machine. Build
and test only on your Linux aarch64 VM, ssh alias ${f.host} (GCP c4a-standard-2, Neoverse-V2, 2 vCPUs, Ubuntu 24.04,
gcc 13.3, clang 18.1.3, no gdb or valgrind), and only as the unprivileged user hzext:
  ssh ${f.host} "sudo -u hzext -H bash -s" < script.sh      (or a quoted heredoc <<'EOF')
Ship a committed tree with:
  git -C ${PR}/${f.wt} archive --format=tar <rev> | ssh ${f.host} "sudo -u hzext -H bash -c 'rm -rf ~/pr/${dir}/src && mkdir -p ~/pr/${dir}/src && tar -x -C ~/pr/${dir}/src'"
Work only under /home/hzext/pr/${dir}/ on the VM. Read-only shared material there:
  /home/hzext/pr/in/: cxx.exe (MinGW c++.exe, 3,303,828 B), w64k (64 KiB window; base decodes it wrongly at -3..-9),
    hang.bin (1 MiB; base encoder hangs at -3..-9), at100M (50 MB tar slice, the original hang), tar50M (first 50 MB of the
    MinGW package tar), seq.txt (seq 1 300000), readme.md (paca's README.md), the .pkg.tar.zst, SHA256SUMS.
  /home/hzext/pr/base/: unpatched ${SHA} clone built with make -j2 CC=clang; binary /home/hzext/pr/base/codec/paca.
Another agent may share the VM: use make -j2, put a timeout on every paca run (timeout 120 unless you are testing a hang),
keep each ssh call under 10 minutes (start longer runs detached with nohup and a log, then poll), and never pkill by pattern
(pkill -f inside an ssh one-liner kills its own shell). Build with make CC=clang unless the fix is about gcc. CLI:
paca -<level> c <in> <out>, paca d <in> <out>, or stdin/stdout (paca -9 c < in > out).`

const common = f => `Context: we are opening pull requests against https://github.com/runablehq/paca to fix issues we filed there on
2026-12-06 (#1 to #6, from VM-verified evidence). Upstream main is ${SHA} (paca v4); there are no newer commits. Each fix is
its own PR from its own branch off ${SHA}, so the PRs must merge cleanly in any order: change only the lines the fix needs,
no reformatting, no drive-by cleanups.

Your fix: ${f.title}.
Issue text as posted: ${ROOT}/results/issues/posted/${f.n}-${f.id}.md (read it fully). Curated facts with line references:
${ROOT}/results/issues/facts.md (issue ${f.n} section). Raw VM logs: ${ROOT}/results/issues/*.log. Earlier repro scripts:
${ROOT}/bench/issues/*.sh.

Local worktree (edit here): ${PR}/${f.wt}, branch fix/${f.wt}, starting at ${SHA}. Unmodified reference tree: ${PR}/paca.
Files use LF line endings and core.autocrlf is false: keep LF (Python on Windows writes CRLF unless open(..., newline='\\n')).
Commit on fix/${f.wt} when done: explicit paths with git add (never git add -A, git add . or git commit -a), one tidy commit
(amending is fine, nothing is pushed), a clear subject of at most 72 characters and a body that says what and why and ends
with "Fixes #${f.n}". Never push. No Co-Authored-By trailers.

${vmRules(f, f.id)}

Code rules: the minimal root-cause fix, in the style of the surrounding code; reuse helpers already in the tree before
writing new ones; keep gcc, clang and MSVC builds working (see how the tree already handles _WIN32 / _MSC_VER and PORTABLE=1
builds); no new dependencies. Never write the em dash or en dash characters (U+2014, U+2013) in code, comments, commit
messages or anything else; leave existing ones in paca's files alone.

Tests: prove the fix on the VM with before/after runs against the base binary, and run the repo's own checks that apply
(make test-c; bash scripts/verify_all.sh --no-build --fuzz-cases 16 if it runs on this box; note anything that also fails
on base). Add at most one small regression check to the repo's existing test infrastructure, and only if it needs no
third-party binaries (the MinGW files are GPL-licensed and must not be added to the repo); otherwise describe the manual
check so the PR text can give it.

Other PRs own these areas; do not edit them: ${others(f)}.

${f.brief}`

const IMPL = {
  type: 'object',
  properties: {
    status: { type: 'string', enum: ['done', 'blocked'] },
    commit: { type: 'string' },
    files: { type: 'array', items: { type: 'string' } },
    summary: { type: 'string', description: 'the change and why, at most 120 words' },
    tests: { type: 'array', items: { type: 'string' }, description: 'one line each: what ran, the numbers' },
    untested: { type: 'array', items: { type: 'string' } },
    concerns: { type: 'array', items: { type: 'string' } },
    addressed: { type: 'array', items: { type: 'string' }, description: 'fix round only: finding and what was done' },
  },
  required: ['status', 'commit', 'files', 'summary', 'tests', 'untested', 'concerns'],
}

const REVIEW = {
  type: 'object',
  properties: {
    verdict: { type: 'string', enum: ['approve', 'changes'] },
    findings: {
      type: 'array',
      items: {
        type: 'object',
        properties: {
          severity: { type: 'string', enum: ['blocking', 'minor'] },
          what: { type: 'string' },
          where: { type: 'string' },
          evidence: { type: 'string' },
          suggestion: { type: 'string' },
        },
        required: ['severity', 'what', 'where', 'evidence', 'suggestion'],
      },
    },
  },
  required: ['verdict', 'findings'],
}

const PRTEXT = {
  type: 'object',
  properties: {
    title: { type: 'string' },
    path: { type: 'string' },
    dropped: { type: 'array', items: { type: 'string' }, description: 'claims left out because the evidence did not support them' },
  },
  required: ['title', 'path', 'dropped'],
}

const LENSES = {
  bcj: [
    `filter correctness: compare the corrected encoder and decoder with xz's x86 filter (read it with
gh api "repos/tukaani-project/xz/contents/src/liblzma/simple/x86.c?ref=59fe283691c0d18793e3aad43cdf45ea700a3972" -H "Accept: application/vnd.github.raw"),
encoder/decoder symmetry for the new id, termination of the retry loop on both sides, and the -10 / Ultra-LZ path.`,
    `stream format and backward compatibility: id-3 streams written by base decode exactly as before (including the cases
base gets wrong), the new id is handled everywhere ids are parsed, validated, stored or switched on, what an old decoder does
with a new stream, and crafted-stream safety of the legacy path (no hang, no out-of-bounds).`,
  ],
}

const reviewPrompt = (f, impl, lens, k) => `You are reviewing a pull request before it is opened against https://github.com/runablehq/paca
(main = ${SHA}). Be a skeptical maintainer: look for reasons it must not merge as it is. Do not trust the author's claims:
read the code and re-run what matters on the VM.
Issue it fixes (as posted): ${ROOT}/results/issues/posted/${f.n}-${f.id}.md. Facts: ${ROOT}/results/issues/facts.md.
Diff: git -C ${PR}/${f.wt} diff ${SHA}..fix/${f.wt} (read the surrounding code in ${PR}/${f.wt}; unmodified tree ${PR}/paca).
Do not edit files in the worktree and do not commit.
The author's report (verify the claims that matter):
${JSON.stringify(impl, null, 1)}
Lens: ${lens}
Also check: the root cause is fixed on every path that reaches it; compatibility with existing streams and the public API;
portability (gcc, clang, MSVC / _WIN32, macOS, x86-64, PORTABLE=1; reason from the code where you cannot test); performance;
scope (only what the issue needs, mergeable independently of the PRs that own ${others(f)}); style consistent with the file;
no em dash or en dash characters added; commit message quality.

${vmRules(f, f.id + '-review' + k)}
(Ship the branch with git archive fix/${f.wt}.)

Return a verdict and at most 8 findings. "blocking" means it must change before the PR is opened: a bug, a compatibility or
portability break, or a claim the PR text would rely on that does not hold. Everything else is "minor". Each finding gives
what, where (file:line), evidence (a command and its result, or a code quote) and a suggested change. Keep it short.`

const fixPrompt = (f, impl, findings) => `${common(f)}

The fix is already implemented and committed on fix/${f.wt}. Report from that step:
${JSON.stringify(impl, null, 1)}
Reviewers raised these findings:
${JSON.stringify(findings, null, 1)}
This is the one fix round. Fix every blocking finding, or rebut it with evidence (a command and its output). Fix minor
findings when they are small and in scope; list the rest under concerns as known limits. Re-run the affected evidence on
the VM, amend the commit on fix/${f.wt}, and return the full report again (status, commit, files, summary, tests, untested,
concerns) plus "addressed": one line per finding with what you did.`

const prPrompt = (f, impl, reviews) => `Write the pull request title and body for branch fix/${f.wt}, to be opened against
runablehq/paca main (${SHA}), fixing #${f.n}.
Save the body (GitHub Markdown) to ${ROOT}/results/prs/${f.n}-${f.id}.md and the title (one line) to
${ROOT}/results/prs/${f.n}-${f.id}.title, both with LF line endings (create the folder if needed).
Inputs: the diff and commit (git -C ${PR}/${f.wt} diff ${SHA}..fix/${f.wt}; git -C ${PR}/${f.wt} log -1), the posted issue
${ROOT}/results/issues/posted/${f.n}-${f.id}.md, and these results, which were verified on the VM:
${JSON.stringify(impl, null, 1)}
Review outcome: ${JSON.stringify(reviews.map(r => r && { verdict: r.verdict, minor_open: (r.findings || []).filter(x => x.severity === 'minor').map(x => x.what) }), null, 1)}
Style (same rules as the issues): the audience is the paca maintainers; plain, neutral, technical English, short sentences,
courteous, no hype. First line "Fixes #${f.n}." then one short paragraph on the change. Then sections as they apply:
Change, Compatibility (format or API effects, stated precisely), Testing (what was run and where: Linux aarch64, GCP
c4a-standard-2 Neoverse-V2, Ubuntu 24.04, gcc 13.3.0, clang 18.1.3; numbers only from the results above), Not tested
(macOS, x86-64 and Windows/MSVC unless the results show otherwise). Link the issue rather than repeating its evidence. No
claim beyond the evidence. Never use the em dash or en dash characters. Do not mention AI tools, a take-home, any compressor
project other than standard tools (xz, LZMA SDK, zstd, brotli), or personal details, and no VM paths such as /home/hzext.
Code at the base commit is cited with permalinks https://github.com/runablehq/paca/blob/${SHA}/<path>#L<n>; changed code is
cited by file and function name. Title: at most 72 characters, imperative mood, no trailing period. Prose 150 to 450 words
(code blocks extra).
Return the title, the body path, and any claim you left out because the evidence did not support it.`

const results = await pipeline(
  FIXES,
  f => agent(common(f) + `

Return: status, commit sha, files changed, a summary (at most 120 words), the tests you ran with one-line results (with
numbers), what you could not test, and anything a reviewer should look at. Keep it short.`,
    { ...f.tier, label: `impl:${f.id}`, phase: 'Implement', schema: IMPL }),
  async (impl, f) => {
    if (!impl || impl.status !== 'done') return { impl, reviews: [] }
    const lenses = LENSES[f.id] || ['general: correctness, completeness and minimality of the fix for this issue.']
    const reviews = await parallel(lenses.map((lens, k) => () =>
      agent(reviewPrompt(f, impl, lens, k), { ...STANDARD, label: `review:${f.id}${lenses.length > 1 ? k + 1 : ''}`, phase: 'Review', schema: REVIEW })))
    return { impl, reviews }
  },
  async (r, f) => {
    if (!r.impl || r.impl.status !== 'done') return r
    const blocking = r.reviews.filter(Boolean).flatMap(v => v.findings.filter(x => x.severity === 'blocking'))
    if (!blocking.length) return { ...r, final: r.impl, fixed: false }
    const minor = r.reviews.filter(Boolean).flatMap(v => v.findings.filter(x => x.severity === 'minor'))
    const final = await agent(fixPrompt(f, r.impl, { blocking, minor }), { ...f.tier, label: `fix:${f.id}`, phase: 'Fix', schema: IMPL })
    return { ...r, final: final || r.impl, fixed: !!final, blocking }
  },
  async (r, f) => {
    if (!r.final || r.final.status !== 'done') return { id: f.id, n: f.n, ...r }
    const pr = await agent(prPrompt(f, r.final, r.reviews), { ...STANDARD, label: `pr:${f.id}`, phase: 'PR text', schema: PRTEXT })
    return { id: f.id, n: f.n, ...r, pr }
  },
)

return results.map((r, i) => r ? {
  id: FIXES[i].id, n: FIXES[i].n,
  status: r.final ? r.final.status : (r.impl ? r.impl.status : 'failed'),
  commit: r.final && r.final.commit, files: r.final && r.final.files,
  summary: r.final && r.final.summary, tests: r.final && r.final.tests,
  untested: r.final && r.final.untested, concerns: r.final && r.final.concerns,
  addressed: r.final && r.final.addressed,
  review: (r.reviews || []).map(v => v && { verdict: v.verdict, findings: v.findings.map(x => `${x.severity}: ${x.what} (${x.where})`) }),
  fixed: r.fixed, pr: r.pr,
} : { id: FIXES[i].id, status: 'failed' })
