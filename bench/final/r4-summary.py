"""python r4-summary.py <dir with r4-*.jsonl>: Silesia and blind-set totals of the round-4 fast against paca -9 and brotli -11."""
import collections, json, os, sys
D = sys.argv[1]
def load(tags): return [json.loads(l) for t in tags for l in open(os.path.join(D, f'r4-{t}.jsonl')) if l.strip()]
def show(rows, title):
    a = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, True, 0])
    for r in rows:
        x = a[r['who']]; x[0] += r['in']; x[1] += r['out']; x[2] += r['c_cpu']; x[3] += r['d_cpu']; x[4] &= r['ok']; x[5] += 1
    p = a['paca-9']
    print(f"\n### {title}\n\n| Codec | Bytes | vs paca -9 | Compress MB/s | Decompress MB/s | Round trip |\n|---|---:|---:|---:|---:|---|")
    for k in ['hz-fast', 'paca-9', 'brotli-11']:
        i, o, c, d, ok, n = a[k]
        print(f"| {k} | {o:,} | {100 * (o / p[1] - 1):+.2f}% | {i / 1e6 / c:.2f} | {i / 1e6 / d:.1f} | {'all ' + str(n) if ok else 'FAILED'} |")
    f, q = a['hz-fast'], a['paca-9']
    print(f"\nfast vs paca -9: size {100 * (f[1] / q[1] - 1):+.2f}%, compress {q[2] / f[2]:.3f}x, decompress {q[3] / f[3]:.3f}x (above 1 means fast is faster)")
    print('\n| File | hz-fast | paca-9 | brotli-11 |\n|---|---:|---:|---:|')
    for fl in sorted({r['file'] for r in rows}, key=lambda z: -max(r['in'] for r in rows if r['file'] == z)):
        cells = []
        for k in ['hz-fast', 'paca-9', 'brotli-11']:
            r = next(x for x in rows if x['file'] == fl and x['who'] == k)
            cells.append(f"{r['out']:,} ({r['in'] / 1e6 / r['c_cpu']:.2f}, {r['in'] / 1e6 / r['d_cpu']:.0f}){'' if r['ok'] else ' FAILED'}")
        print(f"| {fl} | " + ' | '.join(cells) + ' |')
show(load(['s1', 's2', 's3']), 'Silesia (12 files), round-4 fast, interleaved with paca -9 and brotli -11')
show(load(['wiki', 'linux', 'mingw']), 'Blind set, second measurement (after round 4)')
