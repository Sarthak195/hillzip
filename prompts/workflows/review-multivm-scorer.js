export const meta = {
  name: 'review-multivm-scorer',
  description: 'Two-lens review of the multi-VM scorer, its install script and the round prompt changes',
  phases: [{ title: 'Review', detail: 'two independent reviewers, different lenses' }],
}
const STANDARD = { model: 'sonnet', effort: 'high' }
const FINDINGS = {
  type: 'object',
  properties: {
    findings: { type: 'array', items: { type: 'object', properties: {
      severity: { type: 'string', enum: ['high', 'medium', 'low'] }, file: { type: 'string' }, line: { type: 'number' },
      issue: { type: 'string' }, failure_scenario: { type: 'string' }, fix: { type: 'string' } },
      required: ['severity', 'file', 'issue', 'failure_scenario', 'fix'] } },
    checked_ok: { type: 'string' },
  },
  required: ['findings', 'checked_ok'],
}
const CONTEXT = `Repo: C:/Users/Sarthak/Documents/hillzip (git; read-only for you: do not edit, commit or run bench/score, do not ssh anywhere). Do not open prompts.md or anything under results/.
hillzip is a compressor improved by a hill-climb: up to 10 Claude sub-agents work at once, each in its own git worktree, and call \`bench/score <track> <tree>\` from Git Bash on Windows. bench/score tars <tree>/<track>/{src,Makefile}, ships it over ssh (user bench) to an Ubuntu 24.04 aarch64 bench VM, where the root-owned trusted scorer /opt/hzbench/score-vm.sh builds it, round-trips 12 files and prints one JSON object (exit 0 = it ran; ok/err are in the JSON). It used to target one 8-core VM (alias hzb); it now targets three 4-core VMs (aliases hzb, hzb2, hzb3) and must give each measurement a VM to itself. Third-party code (a competitor codec) runs on the VMs only as a second user, hzext, without sudo, and also takes the lock for its timing runs.
Facts already verified on the VMs: fs.protected_regular = 2 (so a lock FILE in /tmp created by one user cannot be opened with O_CREAT by another; that is why the lock is the directory /opt/hzbench, root:root 755); util-linux flock accepts a directory; with hzext holding \`flock /opt/hzbench\`, user bench gets exit 75 from both \`flock -n -E 75 /opt/hzbench true\` and \`flock -s -n -E 75 /opt/hzbench true\`; \`exec 9</opt/hzbench\` works in bash; four calibration runs with HZ_HOST pinned printed "bench/score: measured on <host>" and valid JSON. The Bash tool the sub-agents use has a default timeout of 2 minutes and a maximum of 10 minutes; a score run takes 0.5-4 minutes once it has a VM.
Changed files (see \`git -C C:/Users/Sarthak/Documents/hillzip diff HEAD -- bench/score bench/install-vm.sh prompts/workflows/round.js\`): bench/score (multi-host choice, per-VM exclusive lock, wait loop), bench/install-vm.sh (all VMs, under the lock), prompts/workflows/round.js (only the scoring paragraph and one rule in the COMMON text, and one inserted line in integratorPrompt that pins the integrator to args.refHost and re-scores main first). Also read bench/score-vm.sh to know its exit codes.
Report only real defects with a concrete failure scenario (inputs or timing -> wrong result, hang, lost measurement, a measurement sharing a VM, an agent misled). No style notes. If something is fine, say so in checked_ok in one or two sentences. Use no em-dashes.`
const LENSES = [
  { key: 'concurrency', text: 'Your lens: correctness, concurrency and failure modes of bench/score and bench/install-vm.sh. Check exit-code handling (75 busy, 255 ssh failure, the scorer\'s own codes, signals), what happens on a dropped connection mid-run (is the lock held, is the result lost or duplicated), quoting of REMOTE inside bash -c with single quotes, set -e/-u/pipefail interactions, the wait loop and its 1-hour cap, fairness or starvation between 10 concurrent callers and shared-lock ad-hoc users, and whether install can replace the scorer under a running measurement.' },
  { key: 'trust-and-prompts', text: 'Your lens: the trust boundary and the agent-facing instructions. Can a candidate tree, or an agent following the round.js text, influence which VM measures it, hold or break the lock, or make two measurements share a VM? Is the round.js scoring paragraph unambiguous for an agent (the ad-hoc flock wrapper and its exit 75, the 10-minute Bash cap while waiting for a VM, background runs)? Does the integrator line (HZ_HOST pin, scoring main at the main checkout path, using its ok/c/d as the current best) behave correctly when the current best is missing, when main has moved because the other track merged first, and when the pinned VM is busy or unreachable? Render the integrator text mentally with args.refHost = "hzb3".' },
]
phase('Review')
const out = await parallel(LENSES.map(l => () =>
  agent(`${CONTEXT}\n\n${l.text}`, { ...STANDARD, label: `review:${l.key}`, phase: 'Review', schema: FINDINGS })))
return LENSES.map((l, i) => ({ lens: l.key, result: out[i] }))
