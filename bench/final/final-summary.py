"""Summarize the final fresh-set head-to-heads: python final-summary.py <fin-*.jsonl>...
Totals over the three 50 MB blind files, the Canterbury files on their own (geometric mean of the per-file
compression ratio, as the brotli authors' 2015 study reports it), and per-file rows."""
import collections, json, math, sys
rows = [json.loads(l) for p in sys.argv[1:] for l in open(p) if l.strip()]
big = sorted({r['file'] for r in rows if r['in'] >= 10_000_000})
order = list(dict.fromkeys(r['who'] for r in rows))
def table(sel, title):
    agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, True, 0])
    for r in rows:
        if sel(r):
            a = agg[r['who']]; a[0] += r['in']; a[1] += r['out']; a[2] += r['c_cpu']; a[3] += r['d_cpu']; a[4] &= r['ok']; a[5] += 1
    xz, br = agg['xz-9e'][1], agg['brotli-11'][1]
    print(f"\n### {title}\n\n| Codec | Bytes | vs xz -9e | vs brotli -11 | Compress MB/s | Decompress MB/s | Round trip |\n|---|---:|---:|---:|---:|---:|---|")
    for k in order:
        i, o, c, d, ok, n = agg[k]
        print(f"| {k} | {o:,} | {100 * (o / xz - 1):+.2f}% | {100 * (o / br - 1):+.2f}% | {i / 1e6 / c:.3f} | {i / 1e6 / d:.1f} | {'all ' + str(n) + ' files' if ok else 'FAILED'} |")
    print(f"\n{agg[order[0]][5]} files, {agg[order[0]][0]:,} input bytes")
table(lambda r: r['file'] in big, 'Fresh blind set: ' + ', '.join(big))
cant = [r for r in rows if r['file'] not in big]
if cant:
    table(lambda r: r['file'] not in big, 'Canterbury (11 files; not blind: the held-out set holds them concatenated)')
    print('\nGeometric mean of the per-file compression ratio (input / output), Canterbury:')
    for k in order:
        rs = [r['in'] / r['out'] for r in cant if r['who'] == k]
        print(f"- {k}: {math.exp(sum(map(math.log, rs)) / len(rs)):.3f} over {len(rs)} files")
print('\nPer file: bytes (compress MB/s, decompress MB/s)')
files = sorted({r['file'] for r in rows}, key=lambda f: -max(r['in'] for r in rows if r['file'] == f))
print('| File | ' + ' | '.join(order) + ' |\n|---|' + '---:|' * len(order))
for f in files:
    cells = []
    for k in order:
        r = next((x for x in rows if x['file'] == f and x['who'] == k), None)
        cells.append(f"{r['out']:,} ({r['in'] / 1e6 / r['c_cpu']:.2f}, {r['in'] / 1e6 / r['d_cpu']:.0f})" if r and r['c_cpu'] > 0 and r['d_cpu'] > 0 else 'n/a')
    print(f"| {f} | " + ' | '.join(cells) + ' |')
