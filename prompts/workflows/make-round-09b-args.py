"""Build prompts/workflows/round-09b.args.json: round 9, wave 9b (turbo -1, L9-1: spend level 1's spare speed on size).
usage: python make-round-09b-args.py <base_commit> <scoreall-turbo1.json> <out.json>
  scoreall-turbo1.json: a bench/score-all turbo1 of a tree whose level-1 bytes equal main's (turbo -1 before the fold
  scored the same bytes; the fold, F9 in wave 9a, kept `hz c -1` byte-identical), for per-file and per-domain sizes.
Owner decision (2026-12-08, answers to the main agent's round 9 questions after "ok, start on agent ideas"): L9-1
"turbo -1 size" chosen: "turbo -1 has spare speed (compress 8% and decompress 30% above zstd -1's gates). Spend some on
size, mainly on model weights, where it is level with zstd -1." Turbo -1 was folded into turbo first (F9, "Fold into one
program"), so this job works on turbo/'s level-1 path (`hz c -1`)."""
import json, re, sys

base, s1_p, out = sys.argv[1:4]
s1 = json.load(open(s1_p))
assert s1.get('ok') and not (s1.get('regress') or {}).get('domains') and not s1.get('slow'), s1.get('err')
last = [json.loads(l) for l in open('climb/turbo.jsonl') if l.strip()][-1]
assert last.get('round') == 9, last
env = dict(re.findall(r'(TURBO1?_\w+)=(\S+?);?\s', open('bench/tracks.env').read() + ' '))
LINE, CF, DF = int(env['TURBO_LINE']), float(env['TURBO_CFLOOR']), float(env['TURBO_DFLOOR'])
L1LINE, L1CF, L1DF = int(env['TURBO1_LINE']), float(env['TURBO1_CFLOOR']), float(env['TURBO1_DFLOOR'])
# today's level 1 on main after wave 9a (turbo integrator's score-all turbo1 of the merged tree, b2aa59b)
L1 = (72144171, 498.96, 1118.43)
assert s1['total_out'] == L1[0]
OBJ = round(s1['objective']['raw'], 5)
CMIN, DMIN = round(L1CF * 1.04, 1), 950.0
R8 = json.load(open('prompts/workflows/round-08.args.json'))
zs1 = R8['perfile']['turbo1'].split('\n')[0]
sil = ', '.join(f"{f['file']} {f['out']:,}" for f in s1['files'] if f.get('set') == 'silesia')
dom = '\n'.join(f"{k}: turbo -1 {v['out']:,} vs zstd -1 {v['ref']:,} ({v['out'] / v['ref']:.4f}), turbo -1 c {v['c_mbps']:.0f} / d {v['d_mbps']:.0f} MB/s"
                for k, v in sorted(s1['per_domain'].items()))
ten = ', '.join(f"{f['file']} {f['out']:,}" for f in s1['files'] if f.get('domain') in ('tensors', 'tensors-q'))

COMMON = ("Generic methods only: no rules keyed to file names, sizes or contents of particular Silesia, c6 or t6 files. The c6 sample (/data/c6/<domain>/) and the training set (/data/t6/<domain>/, spec bench/r6/train-spec.json) are readable on every VM for experiments. "
          "Sets you cannot see (validation sets and a frozen test set) judge whether a gain carries over. Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree, and on the VMs never use sudo or read /srv or /root. "
          "Everything runs single-threaded on aarch64 Neoverse-V2 (gcc 13, -march=native): keep a portable #else path. ")

RULE = (f"Gates, for every candidate (bench/score-all turbo1): ok, total_out < {L1LINE:,} (zstd -1), regress.domains and slow empty, c_mbps >= {CMIN} (4% above zstd -1's gate {L1CF}) and d_mbps >= {DMIN} (13% above its gate {L1DF}); and no c6 domain more than 0.5% bigger than X's. "
        "Level 0 must not change: `hz c` output stays byte-identical to main's (bench/ab turbo <main> <candidate> 3: same_bytes true, Silesia c and d >= 0.99). "
        "A verified V improves on X when the gates hold and ONE of: "
        "(a) Silesia: V.total_out <= 0.998 * X.total_out, and with g = 1 - V.total_out / X.total_out, `bench/ab turbo1 <X tree> <V tree> 3` on one VM shows silesia.c >= 1 - 10 * g and silesia.d >= 1 - 20 * g (each 1% of Silesia size may cost up to 10% of compress and 20% of decompress speed); "
        "(b) c6: V.objective.raw <= X.objective.raw - 0.002 and V.total_out <= X.total_out, and the same bench/ab shows silesia.c and sets.c6.c >= 0.97 and silesia.d and sets.c6.d >= 0.95; "
        "(c) speed at the same bytes: same_bytes true and silesia.c >= 1.01 (or sets.c6.c >= 1.02) with no Silesia ratio below 0.99 and no c6 domain ratio below 0.98. ")

DETAIL = (f"Round 9, wave 9b, turbo -1 (track turbo1). The owner chose this job as: 'turbo -1 has spare speed (compress 8% and decompress 30% above zstd -1's gates). Spend some on size, mainly on model weights, where it is level with zstd -1.' "
          f"Since wave 9a (job F9), turbo -1 is turbo's level 1: turbo/ builds one `hz`; `hz c` is level 0 (track turbo, beats zstd -3), `hz c -1` is level 1 (track turbo1, beats zstd -1), `hz d` decodes both. The level-1 encoder is turbo/src/enc1.c with lits_encode1 (end of lits.c) and seqs_encode1 (end of seq.c). "
          f"`bench/score turbo1 <tree>` ships turbo/ and compresses with `hz c -1` (there is no turbo1/ directory any more); `HZ_HOST=<VM> bench/ab turbo1 <treeA> <treeB> 3` compares two trees' level 1 on one VM (A = the repository root C:/Users/Sarthak/Documents/hillzip, which holds main; B = your worktree). "
          f"Level 1 today (main {base}, score-all): Silesia {L1[0]:,} bytes, compress {L1[1]} MB/s, decompress {L1[2]} MB/s, c6 objective.raw {OBJ} (per file against zstd -1). zstd -1's gates: Silesia smaller than {L1LINE:,}, compress >= {L1CF}, decompress >= {L1DF}. "
          f"Where level 1 stands against zstd -1 on c6 (bytes, ratio):\n{dom}\n"
          f"Model weights (c6 tensors and tensors-q) are where level 1 is only level with zstd -1: {ten}. "
          "Scope: encoder only, so the stream format and turbo's decoder stay as they are and level 0 is untouched: change only the level-1 path (enc1.c, lits_encode1, seqs_encode1 and helpers only they call; a shared helper may be copied into a level-1 variant). "
          "Directions, measure before relying on any: literal block boundaries and Huffman table choices on data with little match structure (the format allows a new table per block and table reuse; level 1 inherited turbo -1's reuse thresholds and caches), a cheap check that skips match search on blocks that do not pay, the hash and match-length choices of the level-1 parser, and what level 0 does better on the same data at what cost (`hz c` on the same files). Spend the speed where the size gain per % of speed is highest; the rule below prices it. "
          "Use HZ_HOST=hzb3 for bench/ab. Commit after each item that pays, with its measured numbers in the message. "
          + COMMON + "Acceptance, exact: " + RULE)

jobs = [{"id": "L9-1", "track": "turbo1", "kind": "propose", "maxRuns": 12, "idea": "turbo -1 size: spend level 1's spare speed on size, mainly on model weights", "detail": DETAIL}]

TRACKS = f"""Tracks, each in its own directory with src/ and a Makefile that builds build/hz (CLI `hz c` / `hz d`, stdin to stdout). Speeds are single-thread CPU time; gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- turbo/: level 0 (`hz c`, track turbo) beats zstd -3 (smaller than {LINE:,} bytes, compress >= {CF}, decompress >= {DF}); level 1 (`hz c -1`, track turbo1, scored from turbo/) beats zstd -1 (smaller than {L1LINE:,} bytes, compress >= {L1CF}, decompress >= {L1DF}). Today, level 1: {L1[0]:,} bytes, c {L1[1]}, d {L1[2]}.
- ultra/, max/, fast/: not part of this wave."""

SCORING = ("It builds there and round-trips every file byte-exactly through the CLI, one fresh process per file and direction: Silesia (12 files, 211,938,580 bytes, /data/climb) and the c6 sample (about 101 MB in 11 domains, /data/c6/<domain>/<file>). For track turbo1 it compresses with `hz c -1`. "
           "It prints one JSON object: ok (round trip on every file AND Silesia's size line and two speed gates AND a baseline present), total_out, c_mbps, d_mbps (Silesia), sets, objective (raw: per c6 file its size over zstd -1's, geometric mean per domain, then over the domains; lower is better), per_domain (bytes, reference bytes, c_mbps, d_mbps; keys 'c6/<domain>'), "
           "regress (files more than 0.5% and domains more than 1% bigger than zstd -1, the incumbent for turbo1), slow (domains below 95% of zstd -1's speed), missing, base, err, files[].")

args = {
    "round": 9,
    "roundTag": "9b",
    "userRequest": {
        "quote": "ok, start on agent ideas",
        "approved": "round 9 from the agents' ideas, including L9-1 (turbo -1 size: 'turbo -1 has spare speed (compress 8% and decompress 30% above zstd -1's gates). Spend some on size, mainly on model weights, where it is level with zstd -1.'), run in wave 9b after turbo -1 was folded into turbo (the owner chose 'Fold into one program')",
        "when": "answers to the main agent's plan questions in this session, 2026-12-08 evening",
    },
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "1-20 (bench/score turbo1 about 3; bench/ab about 10 to 20; score-all about 5)",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast and timings jitter by a few %; for a speed decision between two variants use one VM (HZ_HOST=...) or bench/ab",
    "tracksText": TRACKS,
    "scoringText": SCORING,
    "best": {"turbo1": {"commit": base, "total_out": L1[0], "c_mbps": L1[1], "d_mbps": L1[2], "ok": True, "objective": OBJ}},
    "jobs": jobs,
    "perfile": {"turbo1": f"Silesia, turbo -1 (level 1): {sil}\n{zs1}"},
    "tracks": ["turbo1"],
    "integratorRuns": 10,
    "integratorTier": {"turbo1": "standard"},
    "extraReturn": " Also return objective (objective.raw of that score, if any) and regress (JSON of its regress and slow fields).",
    "acceptRule": {"turbo1": "Use score-all for the gates, sizes and objective, and bench/ab on one VM (HZ_HOST=hzb3) for speed ratios. X is main at the wave's start. " + RULE +
                   "Also run `hz d` on a few truncated and bit-flipped level-1 streams (exit non-zero, never crash). At the end run `HZ_HOST=hzb3 bench/ab turbo1 <main at the wave start> <final> 3` and `HZ_HOST=hzb3 bench/ab turbo <main at the wave start> <final> 3` and report both in notes. Improved means the candidate was kept."},
    "integratorNotes": {"turbo1": "Track turbo1 is turbo/'s level 1: the merge touches turbo/src only (level-1 encoder). Journal: append to climb/turbo1.jsonl (turbo -1's journal; it continues after the fold). Check that `hz c` (level 0) output is byte-identical to main's before merging."},
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('L1', L1, 'obj', OBJ, 'cmin', CMIN, 'dmin', DMIN)
