"""Summarize compare-vm.sh / compare-multi-vm.sh JSON lines: totals, speeds and per-file wins.
usage: python summarize-compare.py <file.jsonl> [reference_codec]"""
import collections, json, sys

rows = [json.loads(l) for l in open(sys.argv[1]) if l.strip()]
order = list(dict.fromkeys(r['who'] for r in rows))
agg = collections.defaultdict(lambda: [0, 0, 0.0, 0.0, True])
files = collections.defaultdict(dict)
for r in rows:
    a = agg[r['who']]
    a[0] += r['in']; a[1] += r['out']; a[2] += r['c_cpu']; a[3] += r['d_cpu']; a[4] &= r['ok']
    files[r['file']][r['who']] = r
print(f"{'codec':12}{'bytes':>14}{'bpb':>7}{'c MB/s':>9}{'d MB/s':>9}  ok")
for k in order:
    i, o, c, d, ok = agg[k]
    print(f"{k:12}{o:>14,}{8 * o / i:7.3f}{i / 1e6 / c:9.3f}{i / 1e6 / d:9.1f}  {ok}")
ref = sys.argv[2] if len(sys.argv) > 2 else order[0]
n = len(files)
for k in order:
    if k == ref:
        continue
    fs = [f for f in files.values() if ref in f and k in f]
    print(f"{ref} vs {k}: smaller on {sum(f[ref]['out'] < f[k]['out'] for f in fs)}/{len(fs)}, "
          f"faster compress on {sum(f[ref]['c_cpu'] < f[k]['c_cpu'] for f in fs)}/{len(fs)}, "
          f"faster decompress on {sum(f[ref]['d_cpu'] < f[k]['d_cpu'] for f in fs)}/{len(fs)} files")
print('per file: bytes (d MB/s)')
print(f"{'file':28}" + ''.join(f"{k:>22}" for k in order))
for name, f in sorted(files.items()):
    cells = []
    for k in order:
        r = f.get(k)
        cells.append(f"{r['out']:>12,} ({r['in'] / 1e6 / r['d_cpu']:6.0f})" if r and r['d_cpu'] > 0 else f"{'n/a':>22}")
    print(f"{name:28}" + ''.join(f"{c:>22}" for c in cells))
