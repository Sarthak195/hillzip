#!/usr/bin/env python3
"""Make a round 6 baseline (base6-<track>.json) whose reference is a codec measured by a stats run over flat c6 sets.

usage: base-from-stats.py --who zstd-3 --out bench/r6/base6-turbo.json [--inc-is-ref] ROWS.jsonl...
  ROWS: bench/r5/stats-inner.sh rows of sets named c6__<domain> (one flat folder per c6 domain; see baseline.sh)
  files["c6/<domain>/<file>"] = {ref, ref_who[, inc]}; domains["c6/<domain>"] = {ref_c, ref_d[, inc_c, inc_d]} with
  ref_c = sum(in)/sum(c) and ref_d = sum(in)/sum(mean of d runs) over every VM and pass (MB/s, 1 MB = 1e6 bytes).
  --inc-is-ref also writes inc = ref (sizes and speeds), for a new track with no incumbent: score-vm.sh's regress then
  flags files more than 0.5% and domains more than 1% bigger than the reference, and its slow floor becomes
  min(0.95, 1.03) x the reference's speed = 0.95 x the reference's speed.
Exit 1 if a file's size differs between rows or a row failed.
"""
import argparse, collections, datetime, json, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--who', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--inc-is-ref', action='store_true')
    ap.add_argument('rows', nargs='+')
    a = ap.parse_args()
    size, bad = {}, []
    sp = collections.defaultdict(lambda: [0, 0.0, 0.0])
    for p in a.rows:
        for line in open(p):
            r = json.loads(line)
            if r['who'] != a.who or not r['set'].startswith('c6__'):
                continue
            key = 'c6/' + r['set'][4:] + '/' + r['file']
            if not r.get('ok'):
                bad.append(f'{key}: not ok'); continue
            if size.setdefault(key, r['out']) != r['out']:
                bad.append(f'{key}: size differs between rows')
            g = sp['c6/' + r['set'][4:]]
            g[0] += r['in']; g[1] += r['c']; g[2] += sum(r['d']) / len(r['d'])
    if bad or not size:
        print('\n'.join(bad) or 'no rows', file=sys.stderr); return 1
    files = {k: ({'ref': v, 'ref_who': a.who, 'inc': v} if a.inc_is_ref else {'ref': v, 'ref_who': a.who}) for k, v in sorted(size.items())}
    doms = {}
    for d, (b, c, dd) in sorted(sp.items()):
        e = {'ref_c': round(b / 1e6 / c, 3), 'ref_d': round(b / 1e6 / dd, 2)}
        if a.inc_is_ref:
            e.update(inc_c=e['ref_c'], inc_d=e['ref_d'])
        doms[d] = e
    doc = {'made': datetime.date.today().isoformat() + f' from {len(a.rows)} stats files, ref {a.who}' + (', inc = ref' if a.inc_is_ref else ''),
           'inc_commit': None, 'files': files, 'domains': doms}
    json.dump(doc, open(a.out, 'w', newline='\n'), indent=1, sort_keys=True)
    print(f'{a.out}: {len(files)} files, {len(doms)} domains')
    return 0


if __name__ == '__main__':
    sys.exit(main())
