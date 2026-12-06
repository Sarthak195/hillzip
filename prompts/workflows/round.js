export const meta = {
  name: 'hillzip-round',
  description: 'One owner-approved hill-climb round for hillzip: parallel jobs on own branches, then verified per-track integration into main',
  phases: [
    { title: 'Propose', detail: 'one agent per approved job, each in its own git worktree, scored by the trusted VM scorer' },
    { title: 'Integrate', detail: 're-score claims, combine improvers, merge into main, append the climb journal' },
  ],
}

const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }
const A = args
const REPO = 'C:/Users/Sarthak/Documents/hillzip'
const WT = 'C:/Users/Sarthak/Documents/hillzip/local/wt'
const R = A.round

const RESULT = {
  type: 'object',
  properties: {
    id: { type: 'string' }, track: { type: 'string' }, branch: { type: 'string' }, commit: { type: 'string' },
    ok: { type: 'boolean' }, total_out: { type: 'number' }, c_mbps: { type: 'number' }, d_mbps: { type: 'number' },
    score_runs: { type: 'number' }, summary: { type: 'string' }, per_file: { type: 'string' },
  },
  required: ['id', 'track', 'branch', 'commit', 'ok', 'total_out', 'c_mbps', 'd_mbps', 'summary'],
}
const INTEG = {
  type: 'object',
  properties: {
    track: { type: 'string' }, main_commit: { type: 'string' }, improved: { type: 'boolean' },
    accepted: { type: 'array', items: { type: 'string' } }, rejected: { type: 'array', items: { type: 'string' } },
    ok: { type: 'boolean' }, total_out: { type: 'number' }, c_mbps: { type: 'number' }, d_mbps: { type: 'number' },
    per_file: { type: 'string' }, notes: { type: 'string' },
  },
  required: ['track', 'main_commit', 'improved', 'accepted', 'rejected', 'ok', 'total_out', 'c_mbps', 'd_mbps', 'notes'],
}

const COMMON = `Project: hillzip, a lossless compressor improved by an agent hill-climb. The project owner approves every job before it runs. Repo: ${REPO} (git; branch main holds the current best of both tracks; never push).
Two tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz:
- max/: LZ77 + adaptive binary range coder. Goal: beat xz -9e, i.e. smaller than 48,456,004 bytes on Silesia while compressing at >= 2.28 MB/s and decompressing at >= 100 MB/s.
- fast/: brotli/zstd-class design. Goal: beat brotli -11, i.e. smaller than 49,564,563 bytes while compressing at >= 0.67 MB/s and decompressing at >= 376 MB/s.
Speeds are single-thread CPU time over the whole corpus (the gates are the competitors' own measured speeds plus 3%).
Scoring: \`bench/score <track> <tree>\` (Git Bash) ships <tree>/<track>/{src,Makefile} to one of three identical aarch64 bench VMs (Neoverse-V2, 4 cores, Ubuntu 24.04, gcc 13; ssh aliases hzb, hzb2, hzb3), whichever is free. It builds there, round-trips all 12 Silesia files (211,938,580 bytes) byte-exactly through the CLI (\`hz c\` / \`hz d\` on stdin/stdout, no file names), and prints one JSON object: ok (round-trip AND both speed gates), total_out, c_mbps, d_mbps, err, files[]. A run takes 0.5-4 minutes and holds its VM alone. When all three VMs are busy it waits, and after 4 minutes of waiting it returns ok:false with an err starting \"busy\": that is not a measurement and does not count against your score runs, so run it again. Give every bench/score call a Bash timeout of 600000 ms. The scorer on the VM is root-owned and fixed; only its JSON counts. This Windows laptop has no C compiler and no jq: parse the JSON with python. For ad-hoc tests use any of the VMs, in /work/<your-own-dir>, always in this form, so they never run during a measurement: \`ssh hzb2 \"cd /work/<dir> && flock -s -n -E 75 /opt/hzbench timeout 120 bash -c '<commands>'\"\`. Exit code 75 means a measurement is running on that VM: use another VM, or wait 30 s. Keep each such command under 2 minutes.
Rules:
- One idea, done well. Keep the change focused, so it can be combined with other agents' changes.
- Generic only: no detection of specific corpus files (no file sizes, hashes, magic strings or tables tuned on Silesia content). A held-out corpus you cannot see checks that gains generalise.
- Output stays self-contained. The decoder stays bounds-checked on malformed input: it never crashes and never reads or writes out of bounds. Single-threaded C (gnu11), libc and libm only. ARM NEON intrinsics are allowed only with a portable #else path.
- Do not modify bench/. Makefile changes are limited to the CFLAGS of your own track.
- Keep speeds a few % above the gates: the three VMs differ by up to about 6% and timings jitter, and the integrator re-measures every claim on one fixed VM.
- Never touch main, other worktrees, or sudo. /srv on the VM holds the held-out corpus and is readable by root only: do not list or read it.
- Never open or edit prompts.md, anything under prompts/, or results/: they hold the owner's notes and held-out data, which must stay unseen. Never edit README.md or bench/. If you have questions for the owner, or suggestions, put them in your returned summary or notes; the main agent asks the owner.
- Git: stage explicit paths (never -A or .), use conventional commit messages, and commit after each working step. Do not use em-dashes in anything you write (code comments, commits).`

function bestLine(track) {
  const b = A.best[track]
  if (!b) return 'There is no code for this track on main yet.'
  return `total_out ${b.total_out} bytes, c ${b.c_mbps} MB/s, d ${b.d_mbps} MB/s (main ${b.commit}).`
}

function proposerPrompt(job) {
  const wt = `${WT}/r${R}-${job.id}`
  const setup = `Setup: \`git -C ${REPO} worktree add -b climb/r${R}-${job.id} ${wt} main\` (if git reports a lock, wait 5 s and retry). Work only inside ${wt}.${A.timeLimit ? ' ' + A.timeLimit : ''}`
  const ret = `Return: id ("${job.id}"), track ("${job.track}"), branch, commit (full sha of your branch tip), ok, total_out, c_mbps, d_mbps (all from your last score of that tip), score_runs, summary (at most 3 sentences: what you changed, what moved, what you learned), per_file ("file:bytes" for all 12 files from that score, comma-separated).`
  if (job.kind === 'feature') {
    return `${COMMON}

You are job ${job.id} in round ${R}. The project owner approved this job as: "${job.idea}"
This is a feature, not a size improvement. It applies to ${job.track === 'both' ? 'both tracks (max/ and fast/)' : 'track ' + job.track}.
What to do: ${job.detail}
Current best on main: max: ${bestLine('max')} fast: ${bestLine('fast')}
${setup}
Score every track you changed with \`bench/score <track> ${wt}\`. The feature may grow total_out by at most ${job.maxGrowth || 48} bytes on Silesia per track and must keep both speed gates. Use at most ${job.maxRuns} score runs.
${ret} Set track to "${job.track}". Report the max numbers in total_out/c_mbps/d_mbps, and put the fast numbers (total_out, c_mbps, d_mbps) in your summary.`
  }
  if (job.kind === 'seed') {
    return `${COMMON}

You are job ${job.id} in round ${R}. The project owner approved this job as: "${job.idea}"
${setup}
${job.detail}
Measure with \`bench/score ${job.track} ${wt}\`. Iterate, using at most ${job.maxRuns} score runs.
${ret}`
  }
  return `${COMMON}

You are job ${job.id} in round ${R}, track ${job.track}. The project owner approved this job as: "${job.idea}"
What to do: ${job.detail}
The current best for this track on main: ${bestLine(job.track)}
Per-file picture of the current best against the competitor (bytes):
${A.perfile[job.track] || 'n/a'}
Past attempts, one JSON line each: ${REPO}/climb/${job.track}.jsonl. Read it first, and do not repeat a failed idea without a concrete reason.
${setup}
Loop: implement, run \`bench/score ${job.track} ${wt}\`, adjust. Use at most ${job.maxRuns} score runs. Keep the best variant you measured committed at the branch tip, even if it does not beat the current best; the attempt is still recorded.
${ret}`
}

const DEFAULT_RULE = `Acceptance rule (apply it exactly). A verified result V improves on X when V.ok is true and one of these holds:
- V.total_out < X.total_out;
- V.total_out <= X.total_out and (V.d_mbps >= 1.05 * X.d_mbps or V.c_mbps >= 1.05 * X.c_mbps);
- V.total_out <= 1.0001 * X.total_out and V.d_mbps >= 1.10 * X.d_mbps (a decode-speed enabler: at most 0.01% bigger, at least 10% faster to decompress).
If X.ok is false, or X is none, any ok V improves on it.
`

function integratorPrompt(track, cands) {
  const b = A.best[track]
  const host = A.refHost && (typeof A.refHost === 'object' ? A.refHost[track] : A.refHost)
  const SC = host ? `HZ_HOST=${host} bench/score` : 'bench/score'   // this integrator's scorer: one fixed VM
  const cur = b ? `The current best on main: total_out ${b.total_out}, c ${b.c_mbps} MB/s, d ${b.d_mbps} MB/s, ok ${b.ok} (main ${b.commit}).` :
    `There is no ${track} code on main yet. The current best is "none": any verified ok candidate improves on it. Record whether it reaches the seed's own target: ${A.seedTarget || 'n/a'}.`
  return `${COMMON}

You integrate round ${R} for track "${track}". ${cur}
Candidate results from this round's jobs follow. They are claims: only scores you run yourself count.
${A.integratorTimeLimit ? A.integratorTimeLimit + '\n' : ''}${host ? `Measure everything on one VM, so every comparison shares a machine: every score you run, in every step below, is \`${SC} ...\`. If that VM cannot be reached, do not switch VMs: stop, and report it in notes with improved false.
` : ''}${host && b ? `Before step 1, score main's ${track} code on that VM: \`${SC} ${track} ${REPO}\`. Its total_out must equal ${b.total_out}; if it does not, stop, and report it in notes with improved false. Use its ok, c_mbps and d_mbps as the current best's in the rule below. If its ok is false, or its c_mbps or d_mbps is more than 6% below the values above, wait 90 s and score it again, up to 4 tries in all (busy results do not count): the VMs have short slow spells. Use the first try that is within 6%. If none is, that VM is not measuring normally: stop, and report it in notes with improved false.
` : ''}${JSON.stringify(cands, null, 1)}
${A.acceptRule ? 'Acceptance rule for this round, set by the main agent for the goal the owner approved (apply it exactly). ' + A.acceptRule + '\n' : DEFAULT_RULE}Steps:
1. For each candidate that claims to improve on the current best, re-score its branch tip yourself: \`${SC} ${track} <its worktree path>\`. The worktree path is ${WT}/r${R}-<id>. If it is missing, create a fresh worktree from the branch.
2. Combine. Create a worktree ${WT}/r${R}-${track}-merge on a new branch climb/r${R}-${track}-merge, starting at the best verified improver's tip. Try adding each other verified improver with git merge or cherry-pick, resolving conflicts so that both ideas work. Re-score after each addition (\`${SC} ${track} ${WT}/r${R}-${track}-merge\`). Keep it only if the combined result improves on the running candidate by the rule; otherwise \`git reset --hard\` back. When it is cheap, also try a non-improving candidate that complements an accepted one, for example a decoder speed-up that lets a model gain fit under the decode gate. Use at most ${A.integratorRuns || 6} score runs in this step.
Candidates with kind "feature" are owner-approved features, not size improvements. Apply each one last, on top of the combined candidate; if no candidate improved, start the merge branch at main and apply the feature alone. Keep it if the re-score is ok and total_out grew by at most the feature's maxGrowth (in its candidate entry; 48 bytes if absent) over the candidate it was applied to. A feature that fixes code another job also changed or ported (for example a fix in max/src/filter.c when fast gained a port of that file) should be applied to that port too: that counts as porting an approved job. A kept feature counts as an improvement for step 3, so it is merged even when it is the only change. A feature whose track is "both" changed max/ and fast/ on one branch: take only your track's half, as a patch: \`git diff $(git merge-base HEAD <branch>) <branch> -- ${track}/ | git apply --3way\`, resolve any conflicts so that the feature and the merged jobs both work, then commit. Never use \`git checkout <branch> -- <dir>\`: it replaces the whole directory with the branch's older files and silently drops the merged jobs.
${(A.integratorNotes || {})[track] ? 'Merge order and speed budget for this round, from the main agent: ' + A.integratorNotes[track] : ''}
Scope: combine only the approved jobs above. Porting an approved job's idea onto the merged base counts as combining when a plain merge does not apply. Do not add ideas of your own, however small; list them in notes as suggestions for the owner's next plan.
3. If the final candidate improves on the current best, merge it into main from ${REPO} (the main worktree): \`git merge --no-ff climb/r${R}-${track}-merge -m "climb(${track}): round ${R}: <short summary>"\`. The other track's integrator works at the same time and also merges into main from ${REPO}; main may have moved. That is fine: the tracks touch different directories. If a git command in ${REPO} reports index.lock or a merge in progress, wait 10 s and retry. Never force, and never rewrite history.
4. Append one JSON line per candidate to ${REPO}/climb/${track}.jsonl: {"round":${R},"id":...,"branch":...,"commit":...,"idea":...,"claimed_total_out":...,"verified_total_out":<number or null>,"c_mbps":...,"d_mbps":...,"ok":...,"kept":<bool>,"note":"<one line>"}. Then add one line {"round":${R},"id":"merge","commit":"<sha of the merged code>","total_out":...,"c_mbps":...,"d_mbps":...,"ok":...,"merged":[ids]}. Create the file if it is missing. Commit it on main with \`git add climb/${track}.jsonl && git commit -m "journal(${track}): round ${R}" -- climb/${track}.jsonl\`, so the commit holds only your journal.
5. Remove this round's worktrees for your track's own jobs and your merge worktree: \`git -C ${REPO} worktree remove --force <path>\`. Leave the worktrees of jobs whose track is "both": the other integrator may still use them, and the main agent removes them. The branches stay.
Return:
- track; main_commit (main HEAD after your journal commit); improved; accepted (ids); rejected ("id: reason").
- ok, total_out, c_mbps, d_mbps for the ${track} code now on main, from your own final score; per_file ("file:bytes", comma-separated).
- notes: at most 4 sentences, including what looks most promising to try next.`
}

phase('Propose')
// A workflow runs at most 6 agents at once. To run more jobs at once, start several runs with proposeOnly (each with
// a subset of the jobs), then one run with every job and priorResults (their results joined) to integrate.
log(`Round ${R}: ${A.priorResults ? 'integrating the results of' : 'proposing'} ${A.jobs.length} approved jobs: ${A.jobs.map(j => j.id).join(', ')}`)
const results = A.priorResults || (await parallel(A.jobs.map(job => () =>
  agent(proposerPrompt(job), { ...(job.tier === 'hard' ? HARD : STANDARD), label: `r${R}:${job.id}`, phase: 'Propose', schema: RESULT })
))).filter(Boolean)
const dropped = A.jobs.filter(j => !results.find(r => r.id === j.id)).map(j => j.id)
if (dropped.length) log(`No result from: ${dropped.join(', ')}`)
if (A.proposeOnly) return { round: R, results, dropped }

phase('Integrate')
const integration = {}
// Both tracks integrate at the same time (they touch different directories); the prompt covers git contention on main.
// A.tracks limits a run to some tracks, so a track whose jobs are all done can integrate while the other's still run.
await parallel((A.tracks || ['max', 'fast']).map(track => async () => {
  const cands = results.filter(r => r.track === track || r.track === 'both')
    .map(r => { const j = A.jobs.find(x => x.id === r.id) || {}; return { ...r, kind: j.kind || 'propose', maxGrowth: j.maxGrowth || 48 } })
  if (!cands.length) return
  integration[track] = await agent(integratorPrompt(track, cands), { ...((A.integratorTier || {})[track] === 'hard' ? HARD : STANDARD), label: `r${R}:integrate-${track}`, phase: 'Integrate', schema: INTEG })
  const it = integration[track]
  if (it) log(`${track}: improved=${it.improved} total_out=${it.total_out} c=${it.c_mbps} d=${it.d_mbps} accepted=[${it.accepted.join(',')}]`)
}))
return { round: R, results, dropped, integration }
