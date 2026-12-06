export const meta = {
  name: 'paca-issues',
  description: 'Draft six GitHub issues for runablehq/paca from VM-verified evidence, check each twice, judge blocking disputes, fix once',
  phases: [
    { title: 'Draft', detail: 'one writer per issue, from facts.md and the VM logs' },
    { title: 'Check', detail: 'per draft: a fact checker and a maintainer/repro reviewer' },
    { title: 'Judge', detail: 'one opus judge per draft, only when a check raised a blocking problem' },
    { title: 'Fix', detail: 'one fix round per draft' },
    { title: 'Consistency', detail: 'one pass over all six finals' },
  ],
}

const CHEAP = { model: 'sonnet', effort: 'medium' }
const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }

const ROOT = 'C:/Users/Sarthak/Documents/hillzip'
const SCR = 'C:/Users/Sarthak/AppData/Local/Temp/claude/s/548196222269/scratchpad'
const SHA = 'd49c133aa4135e4f18faa2f7c0c2eee39333343d'

const SOURCES = `
Evidence (read what you need; do not trust memory):
- ${ROOT}/results/issues/facts.md: curated facts with line references (start here).
- ${ROOT}/results/issues/repros.log, compat.log, more.log: raw output of the VM runs. Every number or output you
  quote must appear in these logs or in facts.md.
- ${ROOT}/bench/issues/verify-repros.sh, verify-compat.sh, verify-more.sh, holdout_share.py: the exact commands run.
- paca source at the pinned commit: local copies under ${SCR}/paca-src (partial). Fetch any other file with
  gh api "repos/runablehq/paca/contents/<path>?ref=${SHA}" -H "Accept: application/vnd.github.raw"
- xz's x86 filter for reference: ${SCR}/ref/x86.c (tukaani-project/xz at 59fe283691c0d18793e3aad43cdf45ea700a3972,
  src/liblzma/simple/x86.c).
- Upstream CI log of the failing run: ${SCR}/ci-v4.log (run https://github.com/runablehq/paca/actions/runs/47529198965).
Read files with the Read tool or Bash (cat/sed/grep). Do not run paca or any code from the paca repository on this
machine; it is third-party code and was only run on the VM.`

const STYLE = `
Rules for the issue text:
- Audience: the paca maintainers. Plain, neutral, technical English, short sentences, courteous, no hype, no blame,
  no sarcasm, no claims beyond the evidence. Say plainly what was not tested (macOS, x86-64 and Windows were not).
- Never use the em dash or en dash characters (U+2014, U+2013). Use commas, colons, parentheses or periods.
  Do not quote paca source lines that contain them; elide with "..." instead.
- Do not mention who found the problem, any other compressor project apart from standard tools (xz, LZMA SDK, zstd,
  brotli), AI tools, a take-home, or personal details. Do not copy VM paths such as /home/hzext/... or temp
  directory names from the logs; use the relative paths a maintainer would see (codec/paca, w64k, ...).
- Code references are permalinks pinned to the full commit:
  https://github.com/runablehq/paca/blob/${SHA}/<path>#L<n> (or #L<a>-L<b>). Check the line numbers.
- Steps to reproduce are one copy-paste shell block that works from an empty directory on Linux aarch64 with git,
  make, clang (or gcc where relevant), curl, zstd, python3. They must do what the VM scripts did (same URL, offsets,
  flags, levels). You may shorten loops but not change what is measured. Show the actual output from the logs.
- Use GitHub Markdown: a one-paragraph summary first, then sections such as Environment, Steps to reproduce,
  Expected, Actual, Cause, Suggested fix, Notes. Leave out sections that do not apply. Use <details> for long output.
- Refer to sibling issues only with these placeholders, which are replaced when posting: {{bcj}} x86 filter issue,
  {{crc}} original-CRC issue, {{gcc}} gcc build issue, {{ubsan}} UBSan issue, {{holdout}} holdout issue,
  {{testc}} make test-c issue.
- Title: specific, at most 90 characters, no trailing period.
- Length: as short as the evidence allows (about 300 to 600 words of prose, code blocks extra; {{bcj}} may be longer).`

const ENV = `Tested on Linux aarch64 only: GCP c4a-standard-4 (Neoverse-V2), Ubuntu 24.04.5 LTS, gcc 13.3.0, clang 18.1.3,
fresh clone of https://github.com/runablehq/paca at ${SHA} (paca v4), built with "make CC=clang" unless stated.`

const ISSUES = [
  { id: 'bcj', brief: `Issue {{bcj}}: the x86 BCJ filter's skip test at codec/paca_transforms.c:724 is inverted relative
to the LZMA SDK / xz x86 filter. Symptoms: (1) levels -3 to -9 decode a 64 KiB slice of MinGW c++.exe (and the whole
file) to wrong bytes with exit code 0 at both ends; -1, -2 and -10 are exact on these inputs; (2) at levels -3 to -9
the encoder never finishes on the first 1 MiB of the package tar starting at byte 100,000,001 (more.log section A2;
the 50 MB slice in repros.log is the original observation). Show the corruption repro
first (the short loop over -6 -8 -9 whose exact output is in repros.log under "the exact snippet from the issue"),
then a compact all-levels result, then the hang repro. Explain the cause with the paca line and the xz lines and
xz's own comment. Report the one-line experiment (flip to b == 0x00u || b == 0xFFu: every level exact, slice
compresses in 3 to 25 s). Then the compatibility problem from compat.log: the flip changes the stream for
x86-filtered blocks and cross-decoding is silently wrong, so suggest a new transform id or format version for the
corrected filter while keeping the old one for decoding existing streams, plus a regression test using the 64 KiB
window (give its sha256). Mention that the filter is gated to level >= 3 (codec/paca_codec.c:598) and that -10 can
fall back to the v3 path (check the lines) so it may be affected on other inputs. Link {{crc}} for why it is silent.` },
  { id: 'crc', brief: `Issue {{crc}}: the header stores CRC32C of the original data at bytes 16..19 but paca_decompress
discards it ((void)hdr.orig_crc32 at codec/paca_codec.c:1860; check the Ultra branch too) and the CLI only compares
lengths, so any encoder or filter bug gives wrong output with exit 0 ({{bcj}} is a real case). Two repros, both from
repros.log: (a) the {{bcj}} 64 KiB input at -9: the stored field equals CRC32C of the input and differs from CRC32C
of the output, yet paca d exits 0; (b) flip the stored field on a stream that round-trips (paca's README.md), re-sign
the header CRC, and paca d still exits 0 with correct output, so the field is never read. Include a short python3
CRC32C helper (the one in verify-repros.sh) so maintainers can run it. -1 (PTB5) has no original-data CRC at all
(check codec/paca_turbo.c). Quote the README lines that say "CRC32C verified" (README.md:41 and :96, check them) and,
if accurate, the report line that keeps orig_crc32 for offline audit tools (codec/PACA_V1_REPORT.md around :125).
Suggest: verify the CRC in paca_decompress on every path and fail on mismatch (optionally an opt-out for speed),
add an original-data CRC to the next Turbo frame version or document its absence, and optionally a test mode.` },
  { id: 'gcc', brief: `Issue {{gcc}}: on Linux aarch64 the default "make" uses gcc, and GNU as rejects the Apple
arrangement-suffix syntax "tbl.16b v0, { v0 }, v1" at six lines of codec/paca_turbo_arm64.S. Give the exact error
output from repros.log section C (same as the upstream CI job "Linux ARM64 (Make + CMake)" in run 47529198965, link
it). Suggested fix: the standard form "tbl v0.16b, { v0.16b }, v1.16b" (a sed one-liner or a short diff). Report what
was verified: gcc and clang builds of the fix succeed, the gcc-built -1 writes byte-identical streams and decodes the
clang streams, round trips at all levels; not tested on macOS (LLVM accepts both forms, which is why CC=clang works
on Linux unpatched). Note README.md:55 claims 0 warnings on Linux ARM64; after the fix gcc still prints the warnings
listed in more.log section C (summarise briefly; suggest a gcc job in CI). Workaround until fixed: make CC=clang.
One line at most about the other jobs failing in the same CI run for unrelated reasons.` },
  { id: 'ubsan', brief: `Issue {{ubsan}}: a UBSan build (make CC="clang -fsanitize=undefined -fno-sanitize=function -g")
reports misaligned member accesses on every round trip at -3 and above, on any input (README.md, seq output). The
structs (pf_reuse_t, paca_lz_reuse_t and the tANS cache types) contain PACA_ALIGN(64) members, so they need 64-byte
alignment, but they are allocated with calloc (codec/paca_codec.c:425-427 and :442-444, check; find the decoder-side
allocations too). Show a few representative report lines and a compact summary of the distinct reports from more.log
section D. Suggest aligned allocation (aligned_alloc with the size rounded up to 64, or posix_memalign, plus memset;
_aligned_malloc on MSVC) or dropping the alignment attribute. All reports in more.log are misalignment (see facts.md
for the counts by kind, file and type); do not mention a null-pointer offset. Note that -fno-sanitize=function
is needed because without it the UBSan build cannot decode valid streams at -3, -6, -8, -9 (repros.log section D),
likely because of the JIT-emitted code. Say that no crash was observed on aarch64; the risk is undefined behaviour
that a compiler may turn into aligned vector accesses. Keep it short.` },
  { id: 'holdout', brief: `Issue {{holdout}}: paca's README labels the holdout arena "Blind Holdout (14.92 MB, 7 unseen
domains)" (README.md:20) and reports paca -10 at 1.941 bpb, -11.1% against xz -6 (README.md:29). In paca's own
codec/arena_v4_results.json, 449,925 of the 452,154 bytes -10 saves against xz -6 (99.5%) come from tabular.csv and
tensors.bin, which corpora/build_corpus.py writes with random.Random generators. Without those two files -10 is at
parity with xz -6 and brotli -11; on the four files copied from real system files it is larger than both. Give the
per-file table and the subtotals from facts.md, and the script (bench/issues/holdout_share.py) in a <details> block
so anyone can re-run it on the JSON. No code is run. Suggest showing per-file results or a subtotal without generated
files next to the headline, and labelling generated domains. This is a reporting suggestion, not a bug; keep the tone
especially neutral and short.` },
  { id: 'testc', brief: `Issue {{testc}}: the test-c target (Makefile lines 87-95) runs its commands as one shell line
joined with ";", so a failing "cmp -s" does not stop it and the final echo prints PASS and sets exit status 0. Its
banner says "Round-trip & corruption smoke test" but no corruption case runs. Repro from repros.log section F:
replace codec/paca with a two-line sh stand-in that writes "garbage" to its last argument and run make test-c; it
prints "    PASS (C CLI round-trip)" and exits 0. The repro needs no build. Suggest a fix (fail on cmp mismatch, and add
a real corruption case, for example flip one byte of out.paca and expect a non-zero exit from paca d). Short issue.` },
]

const DRAFT = { type: 'object', properties: { title: { type: 'string' }, body: { type: 'string' } }, required: ['title', 'body'] }
const CHECK = {
  type: 'object',
  properties: {
    verdict: { type: 'string', enum: ['ok', 'fix', 'block'] },
    fixes: { type: 'array', items: { type: 'object', properties: {
      severity: { type: 'string', enum: ['blocking', 'minor'] },
      problem: { type: 'string' }, fix: { type: 'string' } }, required: ['severity', 'problem', 'fix'] } },
  },
  required: ['verdict', 'fixes'],
}
const RULING = { type: 'object', properties: { rulings: { type: 'array', items: { type: 'object', properties: {
  problem: { type: 'string' }, apply: { type: 'boolean' }, reason: { type: 'string' } }, required: ['problem', 'apply', 'reason'] } } },
  required: ['rulings'] }
const FINAL = { type: 'object', properties: { title: { type: 'string' }, body: { type: 'string' },
  changes: { type: 'array', items: { type: 'string' } }, unresolved: { type: 'array', items: { type: 'string' } } },
  required: ['title', 'body', 'changes', 'unresolved'] }
const CONSIST = { type: 'object', properties: { problems: { type: 'array', items: { type: 'object', properties: {
  issue: { type: 'string' }, problem: { type: 'string' }, fix: { type: 'string' } }, required: ['issue', 'problem', 'fix'] } } },
  required: ['problems'] }

const show = d => `TITLE: ${d.title}\n\nBODY:\n${d.body}`

const results = await pipeline(
  ISSUES,
  it => agent(`Draft one GitHub issue for https://github.com/runablehq/paca.\n\n${it.brief}\n\n${ENV}\n${SOURCES}\n${STYLE}\n
Return the title and the Markdown body. Read the evidence before writing; copy outputs verbatim from the logs.`,
    { ...STANDARD, label: `draft:${it.id}`, phase: 'Draft', schema: DRAFT }),
  async (draft, it) => {
    if (!draft) return null
    const checks = await parallel([
      () => agent(`You are a fact checker. Try to find every claim in this draft GitHub issue that is wrong, unsupported or
overstated. Check each number and quoted output against the logs and facts.md (verbatim), each code claim and permalink
line number against the paca source at the pinned commit (fetch the file and look at the exact lines), and the xz
comparison against the xz source. Flag statements about platforms or levels that were not tested. When unsure, flag it.
Blocking = factually wrong, misleading, or a claim nobody verified; minor = wording or precision.
${SOURCES}\n\nThe brief the writer had:\n${it.brief}\n\n${show(draft)}`,
        { ...STANDARD, label: `facts:${it.id}`, phase: 'Check', schema: CHECK }),
      () => agent(`Review this draft GitHub issue as a paca maintainer who has never seen it, and as someone who will paste
the reproduction steps into a fresh Linux aarch64 shell. Check: the steps run from an empty directory and match what the
VM scripts actually ran (compare commands, URLs, offsets, flags with bench/issues/*.sh); prerequisites are stated;
expected vs actual is unambiguous; the suggested fix is correct and minimal; the tone is neutral and courteous; the
title is specific; no em dash or en dash characters anywhere (search for U+2014 and U+2013); no mention of other
compressor projects, AI, a take-home or personal details; placeholders only of the form {{bcj}} {{crc}} {{gcc}}
{{ubsan}} {{holdout}} {{testc}}; length is reasonable. Blocking = steps that would not reproduce or contradict the
logs, missing critical information, or tone that could read as hostile; minor = polish.
${SOURCES}\n${STYLE}\n\n${show(draft)}`,
        { ...STANDARD, label: `repro:${it.id}`, phase: 'Check', schema: CHECK }),
    ])
    return { draft, checks: checks.filter(Boolean) }
  },
  async (r, it) => {
    if (!r) return null
    const blocking = r.checks.flatMap(c => c.fixes).filter(f => f.severity === 'blocking')
    if (!blocking.length) return { ...r, rulings: null }
    const rulings = await agent(`Two reviewers raised blocking problems with a draft GitHub issue for runablehq/paca. For
each blocking problem decide, by checking the evidence yourself (logs, facts.md, paca source at the pinned commit, xz
source), whether it is real and the proposed fix should be applied. Reject problems that are wrong or that would make
the issue less accurate. Be precise; this text will be public.
${SOURCES}\n\nBlocking problems:\n${JSON.stringify(blocking, null, 1)}\n\n${show(r.draft)}`,
      { ...HARD, label: `judge:${it.id}`, phase: 'Judge', schema: RULING })
    return { ...r, rulings }
  },
  async (r, it) => {
    if (!r) return null
    const minor = r.checks.flatMap(c => c.fixes).filter(f => f.severity === 'minor')
    const approved = r.rulings ? r.rulings.rulings.filter(x => x.apply) : []
    const rejected = r.rulings ? r.rulings.rulings.filter(x => !x.apply) : []
    if (!minor.length && !approved.length) return { id: it.id, title: r.draft.title, body: r.draft.body, changes: [], unresolved: [], checks: r.checks, rulings: r.rulings }
    const fin = await agent(`Apply review fixes to this draft GitHub issue for runablehq/paca and return the final title and
body. Apply every approved blocking fix. Apply minor fixes you can confirm against the evidence; skip any that would make
the text less accurate and list them under unresolved with the reason. Do not apply the rejected ones. Keep the style
rules. List each change you made in one short line.
${SOURCES}\n${STYLE}\n\nApproved blocking fixes:\n${JSON.stringify(approved, null, 1)}\n\nRejected (do not apply):
${JSON.stringify(rejected, null, 1)}\n\nMinor fixes:\n${JSON.stringify(minor, null, 1)}\n\n${show(r.draft)}`,
      { ...STANDARD, label: `fix:${it.id}`, phase: 'Fix', schema: FINAL })
    return fin ? { id: it.id, ...fin, checks: r.checks, rulings: r.rulings } : { id: it.id, title: r.draft.title, body: r.draft.body, changes: [], unresolved: ['fix agent failed'], checks: r.checks, rulings: r.rulings }
  },
)

const finals = results.filter(Boolean)
log(`${finals.length} of ${ISSUES.length} issues drafted, checked and fixed`)
phase('Consistency')
const consistency = await agent(`Here are the final texts of ${finals.length} GitHub issues that will be posted together on
runablehq/paca. Find problems across them: the same fact stated with different numbers, contradictions, duplicated
explanations that belong in only one issue, wrong or missing placeholders ({{bcj}} {{crc}} {{gcc}} {{ubsan}} {{holdout}}
{{testc}}), inconsistent environment descriptions, any em dash or en dash character, any mention of other compressor
projects, AI or personal details. Check numbers against ${ROOT}/results/issues/facts.md when in doubt. Return only real
problems, each with the issue id and an exact fix.\n\n${finals.map(f => `=== ${f.id}\n${show(f)}`).join('\n\n')}`,
  { ...STANDARD, label: 'consistency', phase: 'Consistency', schema: CONSIST })

return { finals: finals.map(f => ({ id: f.id, title: f.title, body: f.body, changes: f.changes, unresolved: f.unresolved,
  checks: f.checks, rulings: f.rulings })), consistency }
