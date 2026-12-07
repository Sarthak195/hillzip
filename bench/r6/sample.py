#!/usr/bin/env python3
"""Round 6 climb sample: a deterministic ~100 MB sample of the TRAIN corpus (VM side, root; python3 stdlib only).

usage: sample.py [--in-root /data/t6] [--out-root /data/c6] [--manifest <out-root>.manifest.jsonl] [--prune]

Per-domain budgets in MB: text 14, source 12, structured 10, tabular 10, records 8, small 8 (whole small files),
tensors 7, tensors-q 1, images 8, genomic 10, exe 12 (a domain that is missing from the train folder is skipped and
reported; the budgets of the domains that exist are scaled up to sum to 100, and a domain is capped at what it holds;
a domain not in the table gets 4 MB and is reported). Within a domain: files are ordered by sha256 of
"domain/name" (so the pick does not depend on size or on a directory listing), as many different files as fit are
taken (at least 2 when the domain has 2 or more files), each as one slice of at least 1 MiB (the whole file when it is
smaller), starting at a 65536-aligned offset (length unaligned) near the middle of the file. Files are visited smallest first, each taking
an equal share of what is left of the budget, so a small file's unused share goes to the larger ones. The 'small'
domain takes whole files (in the hash order) while they fit. Nothing is random and nothing depends on time: the same
input tree gives the same slices and the same bytes on every VM. Output files keep the source file name.
The manifest (default /data/c6.manifest.jsonl) has one row per slice: domain, name, source, offset, length, sha256.
Files already in out-root that the plan does not name are reported and make the run fail unless --prune removes them."""
import argparse, hashlib, json, os, sys

MB = 1_000_000
MIB = 1 << 20
ALIGN = 65536
BUDGET = {'text': 14, 'source': 12, 'structured': 10, 'tabular': 10, 'records': 8, 'small': 8, 'tensors': 7,
          'tensors-q': 1, 'images': 8, 'genomic': 10, 'exe': 12}
OTHER = 4
TARGET = 100


def list_files(root):
    out = []
    for dp, dn, fn in os.walk(root):
        dn.sort()
        for f in sorted(fn):
            p = os.path.join(dp, f)
            if os.path.isfile(p) and not f.startswith('.'):
                out.append((os.path.relpath(p, root).replace(os.sep, '/'), os.path.getsize(p)))
    return out


def plan_domain(dom, files, budget):
    """files: [(relname, size)] -> [(relname, offset, length)]"""
    key = lambda f: hashlib.sha256(f'{dom}/{f[0]}'.encode()).hexdigest()
    files = sorted((f for f in files if f[1] > 0), key=key)
    picks = []
    if dom == 'small':
        left = budget
        for rel, sz in files:
            if sz <= left:
                picks.append((rel, 0, sz)); left -= sz
        if picks:
            return picks
    # how many files: as many as the budget gives 1 MiB slices to, at least 2 (when there are 2), at most all
    n = min(len(files), max(2, budget // MIB))
    chosen = sorted(files[:n], key=lambda f: (f[1], key(f)))        # smallest first; ties by hash
    left = budget
    for k, (rel, sz) in enumerate(chosen):
        share = left // (len(chosen) - k)
        if sz <= max(share, MIB):
            off, ln = 0, sz
        else:
            ln = max(MIB, share)
            off = (sz - ln) // 2 // ALIGN * ALIGN
        picks.append((rel, off, ln)); left = max(0, left - ln)
    return sorted(picks)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--in-root', default='/data/t6')
    ap.add_argument('--out-root', default='/data/c6')
    ap.add_argument('--manifest')
    ap.add_argument('--prune', action='store_true')
    a = ap.parse_args()
    man = a.manifest or a.out_root.rstrip('/') + '.manifest.jsonl'
    os.umask(0o022)
    doms = sorted(d for d in os.listdir(a.in_root) if os.path.isdir(os.path.join(a.in_root, d)))
    present = {d: list_files(os.path.join(a.in_root, d)) for d in doms}
    present = {d: f for d, f in present.items() if f}
    missing = [d for d in BUDGET if d not in present]
    unlisted = [d for d in present if d not in BUDGET]
    base = {d: BUDGET.get(d, OTHER) * MB for d in present}
    scale = TARGET * MB / sum(base.values()) if base else 1
    plans = {}
    for d in sorted(present):
        total = sum(s for _, s in present[d])
        budget = min(total, int(base[d] * scale))
        plans[d] = (budget, plan_domain(d, present[d], budget))
    # write
    rows = []
    for d in sorted(plans):
        os.makedirs(os.path.join(a.out_root, d), exist_ok=True)
        os.chmod(os.path.join(a.out_root, d), 0o755)
        for rel, off, ln in plans[d][1]:
            src = os.path.join(a.in_root, d, rel)
            with open(src, 'rb') as f:
                f.seek(off); data = f.read(ln)
            if len(data) != ln:
                sys.exit(f'short read from {src}')
            sha = hashlib.sha256(data).hexdigest()
            dst = os.path.join(a.out_root, d, rel)
            if not (os.path.isfile(dst) and os.path.getsize(dst) == ln and hashlib.sha256(open(dst, 'rb').read()).hexdigest() == sha):
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                tmp = dst + '.tmp'
                with open(tmp, 'wb') as fo:
                    fo.write(data)
                os.chmod(tmp, 0o644)
                os.replace(tmp, dst)
            rows.append({'domain': d, 'name': rel, 'source': f'{d}/{rel}', 'offset': off, 'length': ln, 'sha256': sha})
    keep = {(r['domain'], r['name']) for r in rows}
    stale = []
    if os.path.isdir(a.out_root):
        for d in sorted(os.listdir(a.out_root)):
            if os.path.isdir(os.path.join(a.out_root, d)):
                for rel, _ in list_files(os.path.join(a.out_root, d)):
                    if (d, rel) not in keep:
                        stale.append(f'{d}/{rel}')
    if stale and a.prune:
        for s in stale:
            os.unlink(os.path.join(a.out_root, s))
        stale = []
    rows.sort(key=lambda r: (r['domain'], r['name']))
    tmp = man + '.tmp'
    with open(tmp, 'w') as f:
        for r in rows:
            f.write(json.dumps(r, sort_keys=True) + '\n')
    os.chmod(tmp, 0o644); os.replace(tmp, man)
    # report
    tot = 0
    print(f'{"domain":12} {"budget MB":>9} {"files in":>8} {"picked":>6} {"MB":>8}')
    for d in sorted(plans):
        b = sum(r['length'] for r in rows if r['domain'] == d); tot += b
        print(f'{d:12} {plans[d][0] / MB:9.2f} {len(present[d]):8d} {len(plans[d][1]):6d} {b / MB:8.2f}')
    print(f'total {tot / MB:.2f} MB in {len(rows)} slices -> {a.out_root}, manifest {man}')
    if missing:
        print('MISSING domains (skipped): ' + ', '.join(missing))
    if unlisted:
        print(f'UNLISTED domains (budget {OTHER} MB each): ' + ', '.join(unlisted))
    if stale:
        print(f'STALE files in {a.out_root} not in the plan ({len(stale)}; use --prune): ' + ', '.join(stale[:10]))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
