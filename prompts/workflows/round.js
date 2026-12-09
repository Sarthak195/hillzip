export const meta = {
  name: 'hillzip-round',
  description: 'One owner-approved hill-climb round for hillzip: parallel jobs on own branches, then verified per-track integration into main',
  phases: [
    { title: 'Propose', detail: 'one agent per approved job, each in its own git worktree, scored by the trusted VM scorer' },
    { title: 'Integrate', detail: 're-score claims, combine improvers, merge into main, append the climb journal' },
    { title: 'Port', detail: 'round 5 on: carry the ideas accepted on one track to another, each kept only under that track own rule' },
  ],
}

const STANDARD = { model: 'sonnet', effort: 'high' }
const HARD = { model: 'opus', effort: 'high' }
const A = args
// Round 6 on: the owner's approving request is a required field. In round 6a two jobs did no work because the latest
// message they could see was a status question, and nothing in their brief named the approval they serve.
const U = A.userRequest
if (!U || !U.quote || !U.approved || !U.when) throw new Error('args.userRequest {quote, approved, when} is required: the owner request and approval every brief serves')
const APPROVAL = `Owner approval: this round serves the owner's request "${U.quote}". The owner approved ${U.approved} (${U.when}). The latest user message you can see may be about something else, for example a status question: the main agent has already answered it, and it neither adds to nor withdraws this approval. Do the job you are given.`
const REPO = 'C:/Users/Sarthak/Documents/hillzip'
const WT = 'C:/Users/Sarthak/Documents/hillzip/local/wt'
const R = A.round
// A wave of a round (round 6 on, e.g. '6b') names its branches, worktrees and labels; the journal keeps the round number
const RT = A.roundTag || R

const RESULT = {
  type: 'object',
  properties: {
    id: { type: 'string' }, track: { type: 'string' }, branch: { type: 'string' }, commit: { type: 'string' },
    ok: { type: 'boolean' }, total_out: { type: 'number' }, c_mbps: { type: 'number' }, d_mbps: { type: 'number' },
    score_runs: { type: 'number' }, summary: { type: 'string' }, per_file: { type: 'string' },
    objective: { type: 'number' }, regress: { type: 'string' },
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
    objective: { type: 'number' }, regress: { type: 'string' },
  },
  required: ['track', 'main_commit', 'improved', 'accepted', 'rejected', 'ok', 'total_out', 'c_mbps', 'd_mbps', 'notes'],
}

const COMMON = `${APPROVAL}
Project: hillzip, a lossless compressor improved by an agent hill-climb. The project owner approves every job before it runs. Repo: ${REPO} (git; branch main holds the current best of every track; never push).
${A.tracksText || `Two tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz:
- max/: LZ77 + adaptive binary range coder. Goal: beat xz -9e, i.e. smaller than 48,456,004 bytes on Silesia while compressing at >= 2.28 MB/s and decompressing at >= 100 MB/s.
- fast/: brotli/zstd-class design. Goal: beat brotli -11, i.e. smaller than 49,564,563 bytes while compressing at >= 0.67 MB/s and decompressing at >= 376 MB/s.
Speeds are single-thread CPU time over the whole corpus (the gates are the competitors' own measured speeds plus 3%).`}
Scoring: \`bench/score <track> <tree>\` (Git Bash) ships <tree>/<track>/{src,Makefile} to one of three identical aarch64 bench VMs (Neoverse-V2, ${A.vmCores || 4} cores, Ubuntu 24.04, gcc 13; ssh aliases hzb, hzb2, hzb3), whichever is free. ${A.scoringText || `It builds there, round-trips all 12 Silesia files (211,938,580 bytes) byte-exactly through the CLI (\`hz c\` / \`hz d\` on stdin/stdout, no file names), and prints one JSON object: ok (round-trip AND both speed gates), total_out, c_mbps, d_mbps, err, files[].`} A run takes ${A.scoreMinutes || '0.5-4'} minutes and holds its VM alone. When all three VMs are busy it waits, and after 4 minutes of waiting it returns ok:false with an err starting \"busy\": that is not a measurement and does not count against your score runs, so run it again. Give every bench/score call a Bash timeout of 600000 ms. The scorer on the VM is root-owned and fixed; only its JSON counts. This Windows laptop has no C compiler and no jq: parse the JSON with python. For ad-hoc tests use any of the VMs, in /work/<your-own-dir>, always in this form, so they never run during a measurement: \`ssh hzb2 \"cd /work/<dir> && flock -s -n -E 75 /opt/hzbench timeout 120 bash -c '<commands>'\"\`. Exit code 75 means a measurement is running on that VM: use another VM, or wait 30 s. Keep each such command under 2 minutes.
Rules:
- One idea, done well. Keep the change focused, so it can be combined with other agents' changes.
- Generic only: no detection of specific corpus files (no file sizes, hashes, magic strings or tables tuned on Silesia content). A held-out corpus you cannot see checks that gains generalise.
- Output stays self-contained. The decoder stays bounds-checked on malformed input: it never crashes and never reads or writes out of bounds. Single-threaded C (gnu11), libc and libm only. ARM NEON intrinsics are allowed only with a portable #else path.
- Do not modify bench/. Makefile changes are limited to the CFLAGS of your own track.
- Keep speeds a few % above the gates: ${A.vmNote || 'the three VMs differ by up to about 6% and timings jitter'}, and the integrator re-measures every claim ${A.scoreAll ? 'on all three VMs and uses the averages' : 'on one fixed VM'}.
- Never touch main, other worktrees, or sudo. /srv on the VM holds the held-out corpus and is readable by root only: do not list or read it.
- Never open or edit prompts.md, anything under prompts/, or results/: they hold the owner's notes and held-out data, which must stay unseen. Never edit README.md or bench/. If you have questions for the owner, or suggestions, put them in your returned summary or notes; the main agent asks the owner.
- Git: stage explicit paths (never -A or .), use conventional commit messages, and commit after each working step. Do not use em-dashes in anything you write (code comments, commits).`

function bestLine(track) {
  const b = A.best[track]
  if (!b) return 'There is no code for this track on main yet.'
  return `total_out ${b.total_out} bytes, c ${b.c_mbps} MB/s, d ${b.d_mbps} MB/s (main ${b.commit}).`
}

function proposerPrompt(job) {
  const wt = `${WT}/r${RT}-${job.id}`
  const setup = `Setup: \`git -C ${REPO} worktree add -b climb/r${RT}-${job.id} ${wt} main\` (if git reports a lock, wait 5 s and retry; if ${wt} already exists from an earlier attempt at this job, continue in it). Work only inside ${wt}.${A.timeLimit ? ' ' + A.timeLimit : ''}`
  const ret = `Return: id ("${job.id}"), track ("${job.track}"), branch, commit (full sha of your branch tip: copy it from the output of \`git -C <your worktree> rev-parse HEAD\`, never type it from memory), ok, total_out, c_mbps, d_mbps (all from your last score of that tip), score_runs, summary (at most 3 sentences: what you changed, what moved, what you learned), ${A.perFileNote || 'per_file ("file:bytes" for all 12 files from that score, comma-separated)'}.${A.extraReturn ? ' ' + A.extraReturn : ''}`
  if (job.kind === 'feature') {
    return `${COMMON}

You are job ${job.id} in round ${RT}. The project owner approved this job as: "${job.idea}"
This is a feature, not a size improvement. It applies to ${job.track === 'both' ? 'both tracks (max/ and fast/)' : 'track ' + job.track}.
What to do: ${job.detail}
Current best on main: max: ${bestLine('max')} fast: ${bestLine('fast')}
${setup}
Score every track you changed with \`bench/score <track> ${wt}\`. ${A.growthText || `The feature may grow total_out by at most ${job.maxGrowth || 48} bytes on Silesia per track and must keep both speed gates.`} Use at most ${job.maxRuns} score runs.
${ret} Set track to "${job.track}". Report the max numbers in total_out/c_mbps/d_mbps, and put the fast numbers (total_out, c_mbps, d_mbps) in your summary.`
  }
  if (job.kind === 'seed') {
    return `${COMMON}

You are job ${job.id} in round ${RT}. The project owner approved this job as: "${job.idea}"
${setup}
${job.detail}
Measure with \`bench/score ${job.track} ${wt}\`. Iterate, using at most ${job.maxRuns} score runs.
${ret}`
  }
  return `${COMMON}

You are job ${job.id} in round ${RT}, track ${job.track}. The project owner approved this job as: "${job.idea}"
What to do: ${job.detail}
The current best for this track on main: ${bestLine(job.track)}
Per-file picture of the current best against the competitor (bytes):
${A.perfile[job.track] || 'n/a'}
Past attempts, one JSON line each: ${REPO}/climb/${(A.journalOf || {})[job.track] || job.track}.jsonl${(A.journalOf || {})[job.track] ? ` (the ${A.journalOf[job.track]} track's journal: your track started as a copy of it)` : ''}. Read it first, and do not repeat a failed idea without a concrete reason.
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

function integratorPrompt(track, cands, tag = 'merge') {
  // tag: the merge branch suffix; a port into a track whose own integrator ran in this round uses 'port' (round 10 on)
  const b = A.best[track]
  const host = A.refHost && (typeof A.refHost === 'object' ? A.refHost[track] : A.refHost)
  // this integrator's scorer: every VM at once with averages (A.scoreAll, round 5 on), else one fixed VM, else any free VM
  const SC = A.scoreAll ? 'bench/score-all' : host ? `HZ_HOST=${host} bench/score` : 'bench/score'
  // acceptRule: one string for every track (round 4), or one per track (round 5 on); a track without one uses DEFAULT_RULE
  const rule = A.acceptRule && typeof A.acceptRule === 'object' ? A.acceptRule[track] : A.acceptRule
  const cur = b ? `The current best on main: total_out ${b.total_out}, c ${b.c_mbps} MB/s, d ${b.d_mbps} MB/s, ok ${b.ok} (main ${b.commit}).` :
    `There is no ${track} code on main yet. The current best is "none": ${rule ? 'the acceptance rule below says what improves on it' : 'any verified ok candidate improves on it'}. Record whether it reaches the seed's own target: ${A.seedTarget || 'n/a'}.`
  return `${COMMON}

You integrate round ${RT} for track "${track}". ${cur}
Candidate results from this round's jobs follow. They are claims: only scores you run yourself count.
${A.integratorTimeLimit ? A.integratorTimeLimit + '\n' : ''}${A.scoreAll ? `Measure everything with \`bench/score-all\` (give it a Bash timeout of 600000 ms; it returns within about 9 minutes). If its err starts with "busy", a VM stayed busy too long: that is not a measurement, so run it again. It scores the tree on all three VMs at once and prints one JSON object: c_mbps and d_mbps are the averages over the VMs (c and d also give min and max, per_vm each VM's result), and ok needs a round trip and identical sizes on every VM and average speeds that clear the track's gates. Every comparison below uses those averages. Every score you run, in every step below, is \`${SC} ...\`. If a VM cannot be reached, stop, and report it in notes with improved false.
` : ''}${A.scoreAll && b ? `Before step 1, score main's ${track} code: \`${SC} ${track} ${REPO}\`. Its total_out must equal ${b.total_out}; if it does not, stop, and report it in notes with improved false. Use its ok, c_mbps and d_mbps as the current best's in the rule below. If its ok is false, or its c_mbps or d_mbps is more than 6% below the values above, wait 90 s and score it again, up to 3 tries in all: the VMs have short slow spells. Use the first try that is within 6%. If none is, stop, and report it in notes with improved false.
` : ''}${!A.scoreAll && host ? `Measure everything on one VM, so every comparison shares a machine: every score you run, in every step below, is \`${SC} ...\`. If that VM cannot be reached, do not switch VMs: stop, and report it in notes with improved false.
` : ''}${!A.scoreAll && host && b ? `Before step 1, score main's ${track} code on that VM: \`${SC} ${track} ${REPO}\`. Its total_out must equal ${b.total_out}; if it does not, stop, and report it in notes with improved false. Use its ok, c_mbps and d_mbps as the current best's in the rule below. If its ok is false, or its c_mbps or d_mbps is more than 6% below the values above, wait 90 s and score it again, up to 4 tries in all (busy results do not count): the VMs have short slow spells. Use the first try that is within 6%. If none is, that VM is not measuring normally: stop, and report it in notes with improved false.
` : ''}${JSON.stringify(cands, null, 1)}
${rule ? 'Acceptance rule for this round, set by the main agent for the goal the owner approved (apply it exactly). ' + rule + '\n' : DEFAULT_RULE}Steps:
1. For each candidate that claims to improve on the current best, re-score its branch tip yourself: \`${SC} ${track} <its worktree path>\`. The worktree path is ${WT}/r${RT}-<id>. If it is missing, create a fresh worktree from the branch.
2. Combine. Create a worktree ${WT}/r${RT}-${track}-${tag} on a new branch climb/r${RT}-${track}-${tag}, starting at the best verified improver's tip. Try adding each other verified improver with git merge or cherry-pick, resolving conflicts so that both ideas work. Re-score after each addition (\`${SC} ${track} ${WT}/r${RT}-${track}-${tag}\`). Keep it only if the combined result improves on the running candidate by the rule; otherwise \`git reset --hard\` back. When it is cheap, also try a non-improving candidate that complements an accepted one, for example a decoder speed-up that lets a model gain fit under the decode gate. Use at most ${A.integratorRuns || 6} score runs in this step.
Candidates with kind "feature" are owner-approved features, not size improvements. Apply each one last, on top of the combined candidate; if no candidate improved, start the merge branch at main and apply the feature alone. Keep it if the re-score is ok and total_out grew by at most the feature's maxGrowth (in its candidate entry; 48 bytes if absent) over the candidate it was applied to. A feature that fixes code another job also changed or ported (for example a fix in max/src/filter.c when fast gained a port of that file) should be applied to that port too: that counts as porting an approved job. A kept feature counts as an improvement for step 3, so it is merged even when it is the only change. A feature whose track is "both" changed max/ and fast/ on one branch: take only your track's half, as a patch: \`git diff $(git merge-base HEAD <branch>) <branch> -- ${track}/ | git apply --3way\`, resolve any conflicts so that the feature and the merged jobs both work, then commit. Never use \`git checkout <branch> -- <dir>\`: it replaces the whole directory with the branch's older files and silently drops the merged jobs.
${(A.integratorNotes || {})[track] ? 'Merge order and speed budget for this round, from the main agent: ' + A.integratorNotes[track] : ''}
Scope: combine only the approved jobs above. Porting an approved job's idea onto the merged base counts as combining when a plain merge does not apply. Do not add ideas of your own, however small; list them in notes as suggestions for the owner's next plan.
3. If the final candidate improves on the current best, merge it into main from ${REPO} (the main worktree): \`git merge --no-ff climb/r${RT}-${track}-${tag} -m "climb(${track}): round ${RT}: <short summary>"\`. The other track's integrator works at the same time and also merges into main from ${REPO}; main may have moved. That is fine: the tracks touch different directories. If a git command in ${REPO} reports index.lock or a merge in progress, wait 10 s and retry. Never force, and never rewrite history.
4. Append one JSON line per candidate to ${REPO}/climb/${track}.jsonl: {"round":${R},${A.roundTag ? `"wave":"${A.roundTag}",` : ''}"id":...,"branch":...,"commit":...,"idea":...,"claimed_total_out":...,"verified_total_out":<number or null>,"c_mbps":...,"d_mbps":...,"ok":...,"kept":<bool>,"note":"<one line>"}. Before writing, check every commit you record with \`git cat-file -t <sha>\` (it must print commit; replace a sha that does not resolve by the branch tip from \`git rev-parse <branch>\`). Then add one line {"round":${R},${A.roundTag ? `"wave":"${A.roundTag}",` : ''}"id":"merge","commit":"<sha of the merged code>","total_out":...,"c_mbps":...,"d_mbps":...,"ok":...,"merged":[ids]}. Create the file if it is missing. Commit it on main with \`git add climb/${track}.jsonl && git commit -m "journal(${track}): round ${RT}" -- climb/${track}.jsonl\`, so the commit holds only your journal.
5. Remove this round's worktrees for your track's own jobs and your merge worktree: \`git -C ${REPO} worktree remove --force <path>\`. Leave the worktrees of jobs whose track is "both": the other integrator may still use them, and the main agent removes them. The branches stay.
Return:
- track; main_commit (main HEAD after your journal commit); improved; accepted (ids); rejected ("id: reason").
- ok, total_out, c_mbps, d_mbps for the ${track} code now on main, from your own final score; ${A.integPerFileNote || 'per_file ("file:bytes", comma-separated)'}.
- notes: at most 4 sentences, including what looks most promising to try next.`
}

phase('Propose')
// A workflow runs at most 6 agents at once. To run more jobs at once, start several runs with proposeOnly (each with
// a subset of the jobs), then one run with every job and priorResults (their results joined) to integrate.
log(`Round ${R}: ${A.priorResults ? 'integrating the results of' : 'proposing'} ${A.jobs.length} approved jobs: ${A.jobs.map(j => j.id).join(', ')}`)
// A result with no score run and no size is no work product: re-dispatch that job once.
const propose = (job, again) => agent(proposerPrompt(job) + (again ? '\n\nA first attempt at this job returned without doing it. The approval at the top is the owner\'s: do the job.' : ''),
  { ...(job.tier === 'hard' ? HARD : STANDARD), label: `r${RT}:${job.id}${again ? ':retry' : ''}`, phase: 'Propose', schema: RESULT })
const results = A.priorResults || (await parallel(A.jobs.map(job => async () => {
  const r = await propose(job, false)
  if (r && (r.score_runs || r.total_out)) return r
  log(`${job.id}: no work product (score_runs ${r ? r.score_runs : 'none'}), re-dispatching once`)
  return (await propose(job, true)) || r
}))).filter(Boolean)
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
  integration[track] = await agent(integratorPrompt(track, cands), { ...((A.integratorTier || {})[track] === 'hard' ? HARD : STANDARD), label: `r${RT}:integrate-${track}`, phase: 'Integrate', schema: INTEG })
  const it = integration[track]
  if (it) log(`${track}: improved=${it.improved} total_out=${it.total_out} c=${it.c_mbps} d=${it.d_mbps} accepted=[${it.accepted.join(',')}]`)
}))

// Round 5 on: A.port = {from, to}. The ideas accepted on track "from" (ultra, a copy of max at the round's start) are
// ported to track "to" (max) by one more integrator, which keeps each only if "to"'s own gates and rule still pass.
// Round 10 on: A.ports = [{from, to, only, relation, note}, ...]: several ports (for example max to ultra and ultra to
// max) run at the same time, one integrator each; each target must be a different track (they touch different directories).
const PORTS = A.ports || (A.port ? [A.port] : [])
if (new Set(PORTS.map(p => p.to)).size !== PORTS.length) throw new Error('args.ports: each port needs its own target track')
const livePorts = PORTS.filter(P => { const s = integration[P.from]; return s && s.improved && s.accepted.length && A.baseCommit })
if (livePorts.length) phase('Port')
await parallel(livePorts.map(P => async () => {
  const src = integration[P.from]
  // P.only (round 6 on): port only these accepted jobs; the others stay on track "from"
  const ids = src.accepted.filter(id => (results.find(r => r.id === id) || {}).track === P.from && (!P.only || P.only.includes(id)))
  const cands = ids.map(id => { const r = results.find(x => x.id === id); const j = A.jobs.find(x => x.id === id) || {}
    return { id, branch: r.branch, commit: r.commit, idea: j.idea, claimed_on_track: P.from, claimed_total_out: r.total_out } })
  // if the target track also integrated in this run, the port starts from its new main code
  const t = integration[P.to]
  if (t && t.improved) A.best[P.to] = { commit: t.main_commit, total_out: t.total_out, c_mbps: t.c_mbps, d_mbps: t.d_mbps, ok: t.ok }
  const tag = integration[P.to] ? 'port' : 'merge'
  const rw = `sed -e 's#^diff --git a/${P.from}/\\(.*\\) b/${P.from}/#diff --git a/${P.to}/\\1 b/${P.to}/#' -e 's#^\\(---\\|+++\\) \\([ab]\\)/${P.from}/#\\1 \\2/${P.to}/#'`
  const portNote = `This step ports, it does not propose. ${P.relation || `Track "${P.from}" started round ${RT} as a copy of "${P.to}" (main ${A.baseCommit})`}; its integrator accepted these jobs and merged them into main: ${ids.join(', ')} (final merge branch climb/r${RT}-${P.from}-merge, which shows how their conflicts were resolved). Each candidate below is one of those jobs; it has no worktree for your track, so instead of step 1's re-score of a worktree, build each port yourself: in your merge worktree, apply the job's change to ${P.to}/ as a patch, \`git diff --no-renames --binary ${A.baseCommit} <its commit> -- ${P.from}/ | ${rw} | git apply --3way\`, resolve any conflict so the idea works in ${P.to}/, keep ${P.to}'s own stream magic and header, then score it. Steps 1 and 2 become: start climb/r${RT}-${P.to}-${tag} at main, port the candidates one at a time in the order ${ids.join(', ')}, and keep each port only if the result improves on the running candidate by the rule below; otherwise \`git reset --hard\` back. ${P.note || ''}`
  // the port result is kept apart, so an integrator that ran for the target track in this round keeps its report
  const portKey = integration[P.to] ? `${P.to}_port` : P.to
  if (ids.length) integration[portKey] = await agent(integratorPrompt(P.to, cands, tag).replace('Steps:\n', () => `${portNote}\nSteps:\n`),
    { ...((A.integratorTier || {})[P.to] === 'hard' ? HARD : STANDARD), label: `r${RT}:port-${P.from}-to-${P.to}`, phase: 'Port', schema: INTEG })
  const it = integration[portKey]
  if (it) log(`${P.to} (ported from ${P.from}): improved=${it.improved} total_out=${it.total_out} c=${it.c_mbps} d=${it.d_mbps} accepted=[${it.accepted.join(',')}]`)
}))
return { round: R, results, dropped, integration }
