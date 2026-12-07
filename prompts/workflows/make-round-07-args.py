"""Build prompts/workflows/round-07.args.json: round 7, a new 4th codec (track turbo/) that must beat zstd -3.
usage: python make-round-07-args.py <base_commit> <out.json>
Inputs (all committed): results/r5/stats-gateszstd-*.jsonl (zstd -1/-3/-6 on Silesia and the c6 domains, 3 passes on 3 VMs),
results/r5/stats-speedmap-hzb.jsonl (36 codec levels on Silesia, one pass on hzb), bench/tracks.env (TURBO_* gates),
bench/r6/base6-turbo.json (c6 reference = zstd -3), results/r5/rescore-fast.json (fast's last score-all).
Owner decisions (2026-12-07, this session): a 4th codec focused on "high compress and decompress speeds"; its target is
zstd -3; jobs T1 (fork fast/), T2 (fresh design), T3 (fast/ decoder only); rule: Silesia's gates plus the c6 domains."""
import collections, glob, json, re, sys

base, out = sys.argv[1:3]
env = dict(re.findall(r'(TURBO_\w+)=(\S+?);?\s', open('bench/tracks.env').read() + ' '))
LINE, CF, DF = int(env['TURBO_LINE']), float(env['TURBO_CFLOOR']), float(env['TURBO_DFLOOR'])
assert (LINE, CF, DF) == (66481121, 248.54, 744.3), (LINE, CF, DF)

zs = {}
for p in glob.glob('results/r5/stats-gateszstd-hzb*.jsonl'):
    for line in open(p):
        r = json.loads(line)
        if r['set'] == 'silesia' and r['who'] == 'zstd-3':
            zs[r['file']] = r['out']
assert sum(zs.values()) == LINE

agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0])
for line in open('results/r5/stats-speedmap-hzb.jsonl'):
    r = json.loads(line)
    if r['set'] == 'silesia' and r.get('ok'):
        g = agg[r['who']]; g[0] += r['in']; g[1] += r['out']; g[2] += r['c']; g[3] += sum(r['d']) / len(r['d'])


def pt(w, name=None):
    i, o, c, d = agg[w]
    cm = i / 1e6 / c
    return f"{name or w} {o / 1e6:.1f} MB at {cm:.1f} / {i / 1e6 / d:.0f} MB/s" if cm < 10 else f"{name or w} {o / 1e6:.1f} MB at {cm:.0f} / {i / 1e6 / d:.0f} MB/s"


SCALE = '; '.join([pt('zstd-1', 'zstd -1'), pt('zstd-6', 'zstd -6'), pt('zstd-9', 'zstd -9'), pt('lz4-1', 'lz4 -1'), pt('pv4-1', 'paca -1'),
                   pt('pv4-3', 'paca -3'), pt('hz-fast', 'hillzip fast')])

bt = json.load(open('bench/r6/base6-turbo.json'))
dom = collections.defaultdict(int)
for k, v in bt['files'].items():
    dom[k.rsplit('/', 1)[0]] += v['ref']
c6tab = '\n'.join(f"{d}: zstd -3 {dom[d]:,} bytes, {e['ref_c']:.0f} MB/s compress, {e['ref_d']:.0f} MB/s decompress" for d, e in sorted(bt['domains'].items()))
rf = json.load(open('results/r5/rescore-fast.json'))
FAST = (rf['total_out'], round(rf['c_mbps'], 2), round(rf['d_mbps'], 1))

TRACKS = f"""Four tracks live side by side, each in its own directory with src/ and a Makefile that builds build/hz (CLI `hz c` / `hz d`, stdin to stdout). Speeds are single-thread CPU time; gates are the competitor's own speed averaged over the three 2-core VMs, plus 3%.
- turbo/ (NEW in round 7, not on main yet): the speed codec. Beats zstd -3 (zstd 1.6.0, level 3, zstd's default) on Silesia on all three counts: smaller than {LINE:,} bytes, compress >= {CF} MB/s, decompress >= {DF} MB/s; and on the climb sample c6 no domain more than 1% bigger than zstd -3 and no domain below 95% of zstd -3's compress or decompress speed on that domain.
- fast/: beats brotli -11 (smaller than 49,564,563 bytes, compress >= 0.68 MB/s, decompress >= 365.1 MB/s). Today (round 5 score-all): {FAST[0]:,} bytes, c {FAST[1]} MB/s, d {FAST[2]} MB/s.
- max/ (beats xz -9e) and ultra/ (beats paca -10): not part of this round; do not touch them."""

SCORING = ("It builds there and round-trips every file byte-exactly through the CLI, one fresh process per file and direction (so start-up cost counts): "
           "Silesia (the gate set: 12 files, 211,938,580 bytes, /data/climb) and, for turbo, the climb sample c6 (about 100 MB of training data in 11 domains, /data/c6/<domain>/<file>, files of about 1.6 MB). "
           "It prints one JSON object: ok (round trip on every file AND Silesia's size line and two speed gates AND a baseline present), total_out, c_mbps, d_mbps (Silesia), "
           "sets, objective (raw: per c6 file its size over zstd -3's, geometric mean per domain, then over the domains; lower is better), per_domain (bytes, zstd -3's bytes, c_mbps, d_mbps per domain, keys 'c6/<domain>'), "
           "regress (files: c6 files more than 0.5% bigger than zstd -3, informational; domains: c6 domains more than 1% bigger than zstd -3), slow (c6 domains below 95% of zstd -3's speed), missing, base, err, files[]. "
           "fast has no c6 baseline: score fast with HZ_SETS=\"\" in front (Silesia only), e.g. `HZ_SETS=\"\" bench/score fast <tree>`.")

GOAL = (f"Round 7 goal, approved by the owner: a new 4th codec whose focus is high compress AND decompress speed. Target: beat zstd -3 on Silesia on all three counts (smaller than {LINE:,} bytes, compress >= {CF} MB/s, decompress >= {DF} MB/s, averages over the three VMs) "
        "and hold up on c6 (no domain more than 1% bigger than zstd -3, none below 95% of zstd -3's speed on that domain; table below). "
        f"For scale (Silesia, one VM, CPU time): {SCALE}. zstd -3's Silesia bytes per file: " + ', '.join(f"{k} {v:,}" for k, v in sorted(zs.items())) + ". "
        f"c6 per domain (3 passes on 3 VMs; c6 files are small, so start-up cost lowers every codec's MB/s there):\n{c6tab}\n"
        "Everything runs single-threaded on aarch64 Neoverse-V2 (gcc 13, -O2 -march=native by default in each Makefile): NEON and the CRC32 instructions are available; keep a portable #else path. "
        "Generic methods only: no rules keyed to file names, sizes or contents of particular Silesia or c6 files. The c6 and training data (/data/c6, /data/t6, spec bench/r6/train-spec.json) are readable on every VM for experiments. "
        "Never read anything under C:/Users/Sarthak/Documents/hillzip/local/ except your own worktree, and on the VMs never use sudo or read /srv or /root: they hold the validation and test data. ")

TURBO_LAYOUT = ("turbo/ must be self-contained (its own src/ and Makefile; no includes from other tracks' directories), with its own 2-byte stream magic \"HT\" and a header that carries the original size and a CRC32C of the original data (checked on decode, as in the other tracks; the ARM CRC32 instructions make it cheap), "
                "a decoder that is bounds-checked on malformed input (never crashes, never reads or writes out of bounds), and inputs up to at least 4 GiB minus 16 bytes. ")

jobs = [
    {"id": "T1", "track": "turbo", "kind": "propose", "maxRuns": 10, "idea": "turbo as a fork of fast/ with a fast parser",
     "detail": GOAL + TURBO_LAYOUT + f"Create turbo/ as a copy of fast/ (fast/ itself stays unchanged): fast's format is LZ77 sequences with Huffman/FSE entropy coding and its decoder already runs at about {FAST[2]} MB/s on Silesia, but its encoder (an optimal parser over a match finder, filter trials) compresses at about {FAST[1]} MB/s, 70 times too slow. "
     "Replace the encoder with a zstd-class fast path: a single hash table (or hash plus a very short chain), greedy or lazy-1 matching with repeat-offset checks, step-ahead acceleration on incompressible data, one pass, no filter trials (or one cheap detector if it pays); simplify the entropy stage where it costs encode time (one Huffman table per block, no FSE table search loops). "
     f"The size headroom is large (fast is {FAST[0] / 1e6:.1f} MB, the line is {LINE / 1e6:.1f} MB): trade size for speed. Then lift decode to the gate: fewer, longer sequences and simpler tables usually decode faster; fast/'s round 5 decode work (climb/fast.jsonl, job F4) is a guide. Report Silesia size and both speeds per step, and the c6 domains in regress or slow."},
    {"id": "T2", "track": "turbo", "kind": "propose", "maxRuns": 10, "idea": "turbo as a fresh speed-first design",
     "detail": GOAL + TURBO_LAYOUT + "Write turbo/ from scratch, decoder first. Suggested shape: blocks of up to 128 KiB to 1 MiB; literals coded by Huffman with 4 interleaved streams (decoded in lock-step for instruction-level parallelism) or left raw when they do not compress; sequences (literal length, match length, offset) with 3 repeat offsets, coded by small table-driven tANS/FSE or Huffman codes with fast table builds; "
     "a decode loop with 16- or 32-byte wild copies (NEON), a bit reader refilled 64 bits at a time, and safe tail handling; an encoder with a hash table of 5- to 6-byte keys, greedy or lazy matching, repeat-offset checks first and skip acceleration on incompressible data. "
     "The public zstd format description (RFC 8878) and lz4's block format docs may guide the design; copy no code from any project. Measure decode first: a format that cannot decode Silesia at the gate is not worth an encoder. Report Silesia size and both speeds per step, and the c6 domains in regress or slow."},
    {"id": "T3", "track": "fast", "kind": "propose", "maxRuns": 10, "idea": "fast/ decoder speed only (format unchanged)",
     "detail": GOAL + f"This job is on fast/, not turbo/: speed up fast/'s decoder without changing its stream format or its encoder: every compressed stream must stay byte-identical (compare per_file with main's) and old streams must decode. Today fast decodes Silesia at about {FAST[2]} MB/s. "
     "Profile dec.c, huff.c, fse.c and lits.c on a VM (perf is not installed; time stages with clock_gettime in a build you do not commit), then: wider bit-reader refills, branchless sequence decode, 16/32-byte wild copies with safe tails, interleaving independent table lookups, prefetching match sources, cheaper CRC (hardware CRC32C). "
     "Score with `HZ_SETS=\"\" bench/score fast <tree>` (Silesia only: fast has no c6 baseline). fast's gates are low (decompress >= 365.1), so the aim is pure speed; if turbo ends up as a fork of fast/ (job T1), your decoder work is ported to it after the round. Report d_mbps per step and which change gave what."},
]

args = {
    "round": 7,
    "userRequest": {
        "quote": "I thought that a new 4th codec would be built ... my main focus is having high compress and decompress speeds",
        "approved": f"a new 4th codec, track turbo/, that must beat zstd -3 on Silesia's size and both speeds plus the c6 domain rule (no domain more than 1% bigger or below 95% of zstd -3's speed), with jobs T1 (fork fast/), T2 (fresh design) and T3 (fast/ decoder only)",
        "when": "answers to the main agent's plan questions in this session, 2026-12-07 around 20:30 to 21:00 IST",
    },
    "baseCommit": base,
    "vmCores": 2,
    "scoreMinutes": "1-6",
    "scoreAll": True,
    "vmNote": "the VMs are not equally fast and timings jitter by a few %, so a single bench/score lands on whichever VM is free; when a speed decides between two variants, compare them on the same VM (HZ_HOST=hzb3 bench/score ...)",
    "tracksText": TRACKS,
    "scoringText": SCORING,
    "seedTarget": f"beat zstd -3: total_out < {LINE:,}, c_mbps >= {CF}, d_mbps >= {DF}, c6 regress.domains and slow empty",
    "best": {"fast": {"commit": base, "total_out": FAST[0], "c_mbps": FAST[1], "d_mbps": FAST[2], "ok": True}},
    "jobs": jobs,
    "perfile": {"turbo": "zstd -3 on Silesia: " + ', '.join(f"{k} {v:,}" for k, v in sorted(zs.items())) + "\nc6:\n" + c6tab,
                "fast": "fast's Silesia sizes are in climb/fast.jsonl (round 5 merge) and in your own score of main"},
    "tracks": ["turbo", "fast"],
    "port": {"from": "fast", "to": "turbo", "only": ["T3"],
             "relation": f"Track turbo was created in this round; if it is T1's fork of fast/, its decoder files started as copies of fast/'s at main {base}",
             "note": "Port T3 (fast/'s decoder speed-ups) only if the turbo code now on main is T1's fork of fast/ (the same decoder files); if turbo came from T2's fresh design, do not port: return improved false and say so in notes. Apply turbo's acceptance rule exactly."},
    "integratorRuns": 8,
    "integratorTier": {"turbo": "standard", "fast": "standard"},
    "acceptRule": {
        "turbo": (f"Use only score-all results (`bench/score-all turbo <tree>`, Silesia plus c6). The turbo candidates are different designs: do not merge two of them; pick one by this rule, then add a small piece of another only if it is cheap and the rule says it improves. "
                  f"For a verified result V let s(V) = max(V.total_out / {LINE}, {CF} / V.c_mbps, {DF} / V.d_mbps) (lower is better; below 1 means all three Silesia targets are met). V round-trips when no file row in any VM's result (per_vm) failed and the sizes agree on every VM. "
                  "V is complete when V round-trips, s(V) < 1, V.regress.domains is empty and V.slow is empty (both against zstd -3 per c6 domain; V.regress.files is informational only). "
                  "V improves on X when V round-trips and: (a) X is none; or (b) V is complete and X is not; or (c) neither is complete and s(V) < s(X); or (d) both are complete and (V.total_out < X.total_out, or V.total_out <= X.total_out and V.c_mbps >= 1.05 * X.c_mbps or V.d_mbps >= 1.05 * X.d_mbps). "
                  "A candidate that improves on none is merged to main even if it is not complete yet (it is the seed that later rounds climb from). In notes report s, Silesia total, c and d, the c6 domains in regress.domains or slow, and whether the target is met."),
        "fast": ("Use only score-all results with HZ_SETS=\"\" in front (fast has no c6 baseline): `HZ_SETS=\"\" bench/score-all fast <tree>`; this applies to every score of fast you run, including main's. "
                 "A verified result V improves on X when V.ok is true, V.total_out == X.total_out and every Silesia file's size equals X's (the format and encoder must not change), and V.d_mbps >= 1.02 * X.d_mbps or V.c_mbps >= 1.05 * X.c_mbps."),
    },
    "integratorNotes": {
        "fast": "Prefix every score you run for fast, including the first score of main, with HZ_SETS=\"\" (Silesia only), as the acceptance rule says.",
    },
}
json.dump(args, open(out, 'w', newline='\n'), indent=1)
print('jobs', [j['id'] for j in jobs], 'gates', LINE, CF, DF, 'fast', FAST)
