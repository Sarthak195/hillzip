#!/usr/bin/env python3
"""Round 6 reference sizes. python3 standard library only. Three parts, used by baseline.sh and baseline-vm.sh:

  baseline.py split --hosts h1 h2 .. --out DIR       (laptop) stdin: set<TAB>dir<TAB>rel<TAB>size lines; writes
                                                      DIR/assign-<host>.tsv, balanced by bytes (largest first onto the
                                                      emptiest VM)
  baseline.py work --assign F --data DIR --trees DIR --tracks t1,t2 --paca BIN --rev SHA --vm NAME   (VM, as hzext, inside
                                                      the exclusive scoring lock) prints one JSON row per file:
        {vm, set, file, in, ref, ref_who, ref_c, ref_err, inc: {track: bytes|null}, inc_err: {track: msg}, rev}
      ref: the size of paca v4 -10 (`paca -10 c` then `paca d`, stdin to stdout), counted only if it round-trips
      (cmp) and finishes within 1800 s (wall clock, enforced by cputime); otherwise xz -9e -T1 (checked the same way)
      and ref_who says which one ('pv4-10' or 'xz-9e'). inc: the track built from <trees>/<track> (git archive of
      the chosen ref), each file compressed once with `hz c`, then `hz d` and cmp; null if it fails.
  baseline.py merge --rows F... --out-dir bench/r6 --extra-out PATH   (laptop) merges the rows of all VMs, checks the file
      set against --expected (optional), writes <out-dir>/base6-<track>.json for the non-secret sets (c6 and t6)
      as {"made": date, "inc_commit": sha, "files": {"<set>/<domain>/<file>": {"ref","ref_who","inc"}}} and every other
      set (test6, /srv sets) to PATH (a template with {track}, or PATH.<track>.json), never into bench/. Exit 1 if
      any file lacks a verified ref or inc (the entry is left out and listed)."""
import argparse, json, os, subprocess, sys, tempfile, time

CT = '/opt/hzbench/cputime'
TMO = 1800
PUBLIC = {'c6', 't6'}


def split(a):
    rows = [l.rstrip('\n').split('\t') for l in sys.stdin if l.strip()]
    rows.sort(key=lambda r: (-int(r[3]), r[0], r[2]))
    load = {h: 0 for h in a.hosts}
    out = {h: [] for h in a.hosts}
    for r in rows:
        h = min(a.hosts, key=lambda x: (load[x], x))
        load[h] += int(r[3]); out[h].append(r)
    os.makedirs(a.out, exist_ok=True)
    for h in a.hosts:
        with open(os.path.join(a.out, f'assign-{h}.tsv'), 'w') as f:
            for r in out[h]:
                f.write('\t'.join(r) + '\n')
    for h in a.hosts:
        print(f'{h}: {len(out[h])} files, {load[h] / 1e6:.1f} MB', file=sys.stderr)


def run_ct(inp, outp, cmd):
    """cputime: returns (cpu_seconds or None, exit status)."""
    r = subprocess.run([CT, inp, outp, '1', '0', str(TMO)] + cmd, capture_output=True, text=True)
    try:
        t, _, st = r.stdout.split()
        return float(t), int(st)
    except Exception:
        return None, -1


def roundtrip(comp, decomp, f, work):
    """-> (size, cpu_s, err). size only if it round-trips."""
    z, o = os.path.join(work, 'z'), os.path.join(work, 'o')
    for p in (z, o):
        if os.path.exists(p):
            os.unlink(p)
    t, st = run_ct(f, z, comp)
    if st != 0:
        return None, t, ('timeout (> %d s)' % TMO) if st == 142 else f'compress exit {st}'
    size = os.path.getsize(z)
    t2, st2 = run_ct(z, o, decomp)
    if st2 != 0:
        return None, t, f'decompress exit {st2}'
    r = subprocess.run(['cmp', '-s', f, o])
    if r.returncode != 0:
        return None, t, 'round trip differs'
    return size, t, None


def work(a):
    tracks = [t for t in a.tracks.split(',') if t]
    hz = {}
    for t in tracks:
        d = os.path.join(a.trees, t)
        subprocess.run(['make', '-s', 'clean'], cwd=d, capture_output=True)
        r = subprocess.run(['make', '-s'], cwd=d, capture_output=True, text=True)
        b = os.path.join(d, 'build', 'hz')
        if r.returncode or not os.path.exists(b):
            print(f'build of {t} failed: {r.stderr[-500:]}', file=sys.stderr); sys.exit(1)
        hz[t] = b
    work_dir = tempfile.mkdtemp(prefix='r6b.', dir=a.tmp)
    try:
        for line in open(a.assign):
            s, d, rel, sz = line.rstrip('\n').split('\t')
            f = os.path.join(a.data, s, rel)
            row = {'vm': a.vm, 'set': s, 'file': rel, 'in': os.path.getsize(f), 'ref': None, 'ref_who': None, 'ref_c': None,
                   'ref_err': None, 'inc': {}, 'inc_err': {}, 'rev': a.rev}
            size, t, err = roundtrip([a.paca, '-10', 'c'], [a.paca, 'd'], f, work_dir)
            if size is not None:
                row.update(ref=size, ref_who='pv4-10', ref_c=t)
            else:
                row['ref_err'] = 'paca: ' + str(err)
                size, t, err2 = roundtrip(['/opt/base/bin/xz', '-9e', '-T1', '-c'], ['/opt/base/bin/xz', '-d', '-T1', '-c'], f, work_dir)
                if size is not None:
                    row.update(ref=size, ref_who='xz-9e', ref_c=t)
                else:
                    row['ref_err'] += '; xz: ' + str(err2)
            for tr in tracks:
                size, t, err = roundtrip([hz[tr], 'c'], [hz[tr], 'd'], f, work_dir)
                row['inc'][tr] = size
                if size is None:
                    row['inc_err'][tr] = err
            print(json.dumps(row), flush=True)
    finally:
        subprocess.run(['rm', '-rf', work_dir])


def merge(a):
    rows = {}
    for p in a.rows:
        for line in open(p):
            if line.strip():
                r = json.loads(line)
                rows[(r['set'], r['file'])] = r
    problems = []
    if a.expected:
        for line in open(a.expected):
            s, _, rel, _ = line.rstrip('\n').split('\t')[:4]
            if (s, rel) not in rows:
                problems.append(f'{s}/{rel}: no row (VM did not finish it)')
    tracks = sorted({t for r in rows.values() for t in r['inc']})
    revs = {r['rev'] for r in rows.values()}
    if len(revs) > 1:
        problems.append(f'rows come from different git refs: {sorted(revs)}')
    rev = sorted(revs)[0] if revs else ''
    made = time.strftime('%Y-%m-%d')
    extra = a.extra_out
    for tr in tracks:
        pub, priv = {}, {}
        for (s, rel), r in sorted(rows.items()):
            key = f'{s}/{rel}'
            if r['ref'] is None:
                problems.append(f'{key}: no ref ({r["ref_err"]})'); continue
            if r['inc'].get(tr) is None:
                problems.append(f'{key}: {tr} {r["inc_err"].get(tr)}'); continue
            (pub if s in PUBLIC else priv)[key] = {'ref': r['ref'], 'ref_who': r['ref_who'], 'inc': r['inc'][tr]}
        if pub:
            p = os.path.join(a.out_dir, f'base6-{tr}.json')
            json.dump({'made': made, 'inc_commit': rev, 'files': pub}, open(p, 'w'), indent=1)
            print(f'wrote {p}: {len(pub)} files')
        if priv:
            p = extra.replace('{track}', tr) if '{track}' in extra else f'{extra}.{tr}.json'
            os.makedirs(os.path.dirname(os.path.abspath(p)), exist_ok=True)
            json.dump({'made': made, 'inc_commit': rev, 'files': priv}, open(p, 'w'), indent=1)
            print(f'wrote {p}: {len(priv)} files (not for bench/)')
    who = {}
    for r in rows.values():
        who[r['ref_who']] = who.get(r['ref_who'], 0) + 1
    print(f'rows {len(rows)}, ref from: {who}')
    for p in problems:
        print('PROBLEM', p, file=sys.stderr)
    sys.exit(1 if problems else 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('split'); s.add_argument('--hosts', nargs='+', required=True); s.add_argument('--out', required=True)
    w = sub.add_parser('work')
    for k in ('assign', 'data', 'trees', 'tracks', 'paca', 'rev', 'vm'):
        w.add_argument('--' + k, required=True)
    w.add_argument('--tmp', default=None)
    m = sub.add_parser('merge'); m.add_argument('--rows', nargs='+', required=True); m.add_argument('--out-dir', required=True)
    m.add_argument('--extra-out', required=True); m.add_argument('--expected')
    a = ap.parse_args()
    {'split': split, 'work': work, 'merge': merge}[a.cmd](a)


if __name__ == '__main__':
    main()
