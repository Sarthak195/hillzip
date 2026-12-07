#!/usr/bin/env python3
"""Size vs speed map from stats rows (bench/r5/stats-inner.sh format) of one data set.

usage: speedmap.py ROWS.jsonl... [--set silesia]
Per codec: bytes out, ratio (in/out), compress MB/s = sum(in)/sum(c), decompress MB/s = sum(in)/sum(mean of d runs)
(1 MB = 1e6 bytes, single-thread CPU time). A codec is on the frontier when no other codec is at least as small AND at
least as fast to compress AND at least as fast to decompress (and better in one). Rows sorted by bytes.
"""
import argparse, collections, json


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('rows', nargs='+')
    ap.add_argument('--set', default='silesia')
    a = ap.parse_args()
    agg = collections.defaultdict(lambda: {'in': 0, 'out': 0, 'c': 0.0, 'd': 0.0, 'n': 0, 'bad': 0})
    files = collections.defaultdict(set)
    for p in a.rows:
        for line in open(p):
            r = json.loads(line)
            if r['set'] != a.set:
                continue
            g = agg[r['who']]
            if not r.get('ok'):
                g['bad'] += 1; continue
            g['in'] += r['in']; g['out'] += r['out']; g['c'] += r['c']; g['d'] += sum(r['d']) / len(r['d']); g['n'] += 1
            files[r['who']].add(r['file'])
    full = max(len(v) for v in files.values())
    rows = []
    for who, g in agg.items():
        if g['bad'] or len(files[who]) != full:
            print(f'{who}: incomplete ({g["bad"]} failed rows, {len(files[who])} of {full} files)'); continue
        rows.append((who, g['out'], g['in'] / g['out'], g['in'] / 1e6 / g['c'], g['in'] / 1e6 / g['d']))
    rows.sort(key=lambda x: x[1])

    def dominated(x):
        return any(y is not x and y[1] <= x[1] and y[3] >= x[3] and y[4] >= x[4] and (y[1] < x[1] or y[3] > x[3] or y[4] > x[4])
                   for y in rows)
    print(f'| codec | bytes | ratio | compress MB/s | decompress MB/s | frontier |')
    print(f'|---|---:|---:|---:|---:|:---:|')
    for x in rows:
        print(f'| {x[0]} | {x[1]:,} | {x[2]:.3f} | {x[3]:.2f} | {x[4]:.1f} | {"" if dominated(x) else "yes"} |')


if __name__ == '__main__':
    main()
