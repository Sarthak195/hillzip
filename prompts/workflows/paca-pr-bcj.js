export const meta = {
  name: 'paca-pr-bcj',
  description: 'Review the x86 BCJ fix for runablehq/paca#1 on hzp1 (two lenses), one fix round if needed, then the PR text',
  phases: [
    { title: 'Review', detail: 'two skeptical reviewers, filter correctness and format compatibility' },
    { title: 'Fix', detail: 'one fix round, only if a review raised a blocking finding' },
    { title: 'PR text', detail: 'title and body from the verified results' },
  ],
}

const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }

const ROOT = 'C:/Users/Sarthak/Documents/hillzip'
const PR = ROOT + '/local/pr'
const WT = PR + '/x86-bcj'
const SHA = 'd49c133aa4135e4f18faa2f7c0c2eee39333343d'
const LOG = ROOT + '/results/prs/1-bcj-verify.log'
const SCRIPT = 'C:/Users/Sarthak/AppData/Local/Temp/claude/s/021061151383/scratchpad/bcj-verify.sh'

const VM = (dir) => `VM: the ssh alias hzp1 is a GCP VM created for this paca PR work and assigned to you (Linux aarch64, c4a-standard-2,
Neoverse-V2, 2 vCPUs, Ubuntu 24.04, gcc 13.3, clang 18.1.3, no gdb or valgrind). Use it. Do not create, resize, snapshot,
stop or delete any cloud resource, and do not use any other VM. paca is third-party code: never build or run it on this
Windows machine, only on hzp1 as the unprivileged user hzext:
  ssh hzp1 "sudo -u hzext -H bash -s" < script.sh      (or a quoted heredoc <<'EOF')
Ship the branch: git -C ${WT} archive --format=tar fix/x86-bcj | ssh hzp1 "sudo -u hzext -H bash -c 'rm -rf ~/pr/${dir}/src && mkdir -p ~/pr/${dir}/src && tar -x -C ~/pr/${dir}/src'"
Work only under /home/hzext/pr/${dir}/. Read-only shared material: /home/hzext/pr/in/ (cxx.exe = MinGW c++.exe 3,303,828 B;
w64k = 64 KiB window that base decodes wrongly at -3..-9; hang.bin = 1 MiB on which the base encoder hangs at -3..-9;
at100M = the original 50 MB hang slice; tar50M = first 50 MB of the MinGW package tar; seq.txt; readme.md = paca's README.md;
SHA256SUMS) and /home/hzext/pr/base/ (unpatched ${SHA} built with make -j2 CC=clang, binary codec/paca). Build with
make -j2 CC=clang. Put a timeout on every paca run, keep each ssh call under 10 minutes (detach longer runs with nohup and a
log), never pkill by pattern. Another reviewer may run on hzp1 at the same time: use your own directory, and for timing
take the best of 7 runs.`

const CONTEXT = `Context: a pull request to https://github.com/runablehq/paca (main = ${SHA}, paca v4) fixing issue #1, which we filed:
the x86 BCJ filter's skip test is inverted relative to xz / LZMA SDK, giving wrong output with exit 0 at -3..-9 and an
encoder that never finishes on some x86 input. Issue as posted: ${ROOT}/results/issues/posted/1-bcj.md. Facts with line
references: ${ROOT}/results/issues/facts.md (issue 1). The fix is commit 54b899f on branch fix/x86-bcj in the worktree ${WT}
(diff: git -C ${WT} diff ${SHA}..fix/x86-bcj; commit message: git -C ${WT} log -1). Design: the encoder writes the corrected
filter under transform id 5 (PACA_TRANS_X86_BCJ); id 3 becomes PACA_TRANS_X86_BCJ_LEGACY, decode only, keeping the old test
so existing streams decode exactly as before; the retry loop stops after two passes, which the author argues changes output
only where the loop never ended.
Verification already run on hzp1 by ${SCRIPT} (log: ${LOG}): every level -1..-10 exact on w64k, cxx.exe and hang.bin
(hang.bin finishes in 0.0 to 0.5 s); at100M exact at -6/-8/-9; base streams of readme.md, seq.txt, w64k and cxx.exe at
-3/-6/-8/-9/-10 decode with the patched decoder to exactly the bytes base produces; base decoder on new streams exits 1 with
an error; patched streams slightly smaller; make test-c PASS; verify_all.sh ALL CHECKS PASSED; 0 build warnings. One
unexplained number: paca d on the -9 tar50M stream took 0.11 s with base and 0.23 s patched (one run each; base's output
was wrong).`

const REVIEW = {
  type: 'object',
  properties: {
    verdict: { type: 'string', enum: ['approve', 'changes'] },
    findings: { type: 'array', items: { type: 'object', properties: {
      severity: { type: 'string', enum: ['blocking', 'minor'] }, what: { type: 'string' }, where: { type: 'string' },
      evidence: { type: 'string' }, suggestion: { type: 'string' } },
      required: ['severity', 'what', 'where', 'evidence', 'suggestion'] } },
    measured: { type: 'array', items: { type: 'string' }, description: 'one line per thing you ran on hzp1, with numbers' },
  },
  required: ['verdict', 'findings', 'measured'],
}

const IMPL = {
  type: 'object',
  properties: {
    status: { type: 'string', enum: ['done', 'blocked'] }, commit: { type: 'string' },
    files: { type: 'array', items: { type: 'string' } }, summary: { type: 'string' },
    tests: { type: 'array', items: { type: 'string' } }, untested: { type: 'array', items: { type: 'string' } },
    concerns: { type: 'array', items: { type: 'string' } }, addressed: { type: 'array', items: { type: 'string' } },
  },
  required: ['status', 'commit', 'files', 'summary', 'tests', 'untested', 'concerns'],
}

const PRTEXT = {
  type: 'object',
  properties: { title: { type: 'string' }, path: { type: 'string' }, dropped: { type: 'array', items: { type: 'string' } } },
  required: ['title', 'path', 'dropped'],
}

const LENSES = [
  `filter correctness. Compare the corrected encoder and decoder with xz's x86 filter (read it with
gh api "repos/tukaani-project/xz/contents/src/liblzma/simple/x86.c?ref=59fe283691c0d18793e3aad43cdf45ea700a3972" -H "Accept: application/vnd.github.raw").
Check encoder/decoder symmetry for id 5, the two-pass cap (is it really output-neutral for every input that terminated
before, on both the legacy and the fixed path? test it, for example by comparing the legacy decoder with and without the cap
on many base streams or on a brute-force harness compiled on hzp1), and the -10 / Ultra-LZ path. Also explain the decode
time number above (best of 7 to /dev/null, base vs patched, on streams both builds decode exactly, e.g. readme-like data,
and on the tar50M -9 streams).`,
  `stream format and backward compatibility. Id-3 streams written by base decode exactly as before (including the cases base
gets wrong); id 5 is handled everywhere ids are parsed, validated, stored, packed into the 3-bit field or switched on
(codec/, and whether bindings or docs list ids); what decoders without the fix do with id 5; crafted-stream safety of the
legacy path (no hang, no out-of-bounds); the history flag (allow_hist) and BCJ run merging across blocks with mixed ids
3 and 5 (can a stream contain both? what does flush_bcj_run do at a switch?). Also check the commit message and that no em
dash or en dash characters were added.`,
]

phase('Review')
const reviews = (await parallel(LENSES.map((lens, k) => () => agent(`${CONTEXT}

You are a skeptical maintainer reviewing this change before the PR is opened: look for reasons it must not merge as is.
Do not trust the summary above; read the code and re-run what matters. Do not edit the worktree or commit.
Lens: ${lens}
Also check scope (only what #1 needs; the other open PRs touch the CRC check in paca_decompress, the aligned allocator, the
arm64 .S file and the Makefile test recipes, so this one must merge independently), portability (gcc, clang, MSVC C mode,
macOS, x86-64, PORTABLE=1: reason from the code where you cannot test) and performance.

${VM('bcj-review' + (k + 1))}

Return a verdict, at most 8 findings ("blocking" = must change before the PR is opened: a bug, a compatibility or
portability break, or a claim the PR text would rely on that does not hold; otherwise "minor"), each with what, where
(file:line), evidence (command and result, or a code quote) and a suggested change, plus one line per measurement you ran.
Keep it short.`, { ...STANDARD, label: `review:bcj${k + 1}`, phase: 'Review', schema: REVIEW })))).filter(Boolean)

const blocking = reviews.flatMap(r => r.findings.filter(f => f.severity === 'blocking'))
const minor = reviews.flatMap(r => r.findings.filter(f => f.severity === 'minor'))
log(`reviews: ${reviews.map(r => r.verdict).join(', ')}; ${blocking.length} blocking, ${minor.length} minor`)

let final = null
if (blocking.length) {
  phase('Fix')
  final = await agent(`${CONTEXT}

Reviewers raised these findings on fix/x86-bcj:
${JSON.stringify({ blocking, minor, measured: reviews.map(r => r.measured) }, null, 1)}
This is the one fix round. Fix every blocking finding in ${WT}, or rebut it with evidence (a command and its output). Fix
minor findings when small and in scope; list the rest as known limits. Rules: minimal change in the style of the file; keep
LF line endings (core.autocrlf is false); no em dash or en dash characters anywhere you write; keep gcc, clang, MSVC and
PORTABLE=1 building. Amend the single commit on fix/x86-bcj (explicit paths with git add; never push; no Co-Authored-By;
the message keeps ending with "Fixes #1"). Then ship the amended branch and re-run the whole verification: copy ${SCRIPT}
to hzp1 as ~/pr/bcj/verify.sh (it expects the tree at ~/pr/bcj/src), run it detached and wait for "verify_all exit" in the
log, and save the log over ${LOG} (LF endings).

${VM('bcj')}

Return status, commit, files, summary (at most 120 words), tests (one line each, numbers), untested, concerns, and
"addressed": one line per finding with what you did.`, { ...HARD, label: 'fix:bcj', phase: 'Fix', schema: IMPL })
}

phase('PR text')
const pr = await agent(`${CONTEXT}

Write the pull request title and body for branch fix/x86-bcj, to be opened against runablehq/paca main (${SHA}), fixing #1.
Save the body (GitHub Markdown) to ${ROOT}/results/prs/1-bcj.md and the title (one line) to ${ROOT}/results/prs/1-bcj.title,
LF line endings. Inputs: the current diff and commit message (git -C ${WT} diff ${SHA}..fix/x86-bcj; git -C ${WT} log -1),
the posted issue, the verification log ${LOG}, the review results and the fix round below (when present, the fix round's
results supersede the earlier ones):
Reviews: ${JSON.stringify(reviews, null, 1)}
Fix round: ${JSON.stringify(final, null, 1)}
Style (same rules as the issues and the sibling PRs; see ${ROOT}/results/prs/2-crc.md and 3-gcc.md for tone and shape):
maintainers are the audience; plain, neutral, technical English, short sentences, courteous, no hype. First line "Fixes #1."
then one short paragraph on the change. Then: Change; Compatibility (state precisely: new streams use id 5 and decoders
without this change reject them with an error; id-3 streams decode exactly as before, including the existing wrong bytes,
which this change cannot recover; the two-pass cap and what it can change); Testing (Linux aarch64, GCP c4a-standard-2
Neoverse-V2, Ubuntu 24.04, clang 18.1.3; numbers only from the log and the review measurements; describe inputs as in the
issue, e.g. the 64 KiB window of MinGW c++.exe, the 1 MiB hang input, the first 50 MB of the package tar, rather than our
file names); Not tested (macOS, x86-64, Windows/MSVC, gcc unless the results show otherwise). Link #1 for the evidence and
mention that #2's fix (a separate PR) makes such errors visible. Never use the em dash or en dash characters. Do not mention
AI tools, a take-home, compressor projects other than standard tools (xz, LZMA SDK, zstd, brotli), personal details, VM
names or paths. Base code is cited with permalinks https://github.com/runablehq/paca/blob/${SHA}/<path>#L<n>; changed code
by file and function. Title at most 72 characters, imperative, no trailing period. Prose 200 to 500 words, code blocks extra.
Return the title, the body path, and any claim you left out because the evidence did not support it.`,
  { ...STANDARD, label: 'pr:bcj', phase: 'PR text', schema: PRTEXT })

return { reviews, blocking, final, pr }
