#!/bin/bash
# Laptop side (Git Bash): drive the round 6 data build on the bench VMs. Every VM builds the same files from the same
# spec, and 'check' proves the bytes are identical on all of them.
#   data-run.sh start  <train|test> <spec.json> [hosts]   copy data-build.py and the spec, start the build detached
#   data-run.sh status [hosts]                            progress on each VM (log tail, manifest rows)
#   data-run.sh check  <train|test> --spec SPEC.json|--expect N [hosts]
#                                                         compare the manifests' sha256 per file across the VMs; also fails
#                                                         when a VM's ok-row count differs from the number of entries of that
#                                                         role (the spec's, or N), or its build rc (/root/r6/build-<role>.rc)
#                                                         is not 0 or missing
#   data-run.sh sample [hosts]                            build the ~100 MB climb sample /data/c6 from /data/t6 (sample.py)
#   data-run.sh check-sample [hosts]                      compare /data/c6.manifest.jsonl across the VMs
#   data-run.sh manifest <train|test|sample> [host]       print one VM's manifest on stdout
# Default hosts: hzb hzb2 hzb3. Builds hold the scoring lock SHARED (never blocks a measurement, and waits for none):
# when a VM is mid-measurement the job ends at once with rc 75 (status shows it): run start again, it resumes.
# Specs go to /root/r6/spec-<role>.json (mode 600) and the logs to /root/r6/build-<role>.log (root-only);
# status and check never print test file names or URLs. Env: SSH_OPTS (extra ssh options); for tests only:
# DATA_ARGS (extra data-build.py options for start, e.g. "--out-root /work/x/t6 --src-root /work/x/src") and
# R6_MANIFEST (manifest path for check and manifest instead of /data/t6.manifest.jsonl etc.).
set -uo pipefail
PY=python3; python3 -c pass >/dev/null 2>&1 || PY=python     # Windows has a python3 stub that is not Python
HERE=$(cd "$(dirname "$0")" && pwd)
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15 ${SSH_OPTS:-})
cmd=${1:-}; shift || true
DEF="hzb hzb2 hzb3"
role_ok() { [ "$1" = train ] || [ "$1" = test ] || { echo "role must be train or test" >&2; exit 2; }; }

case $cmd in
start)
  role=${1:-}; spec=${2:-}; role_ok "$role"; [ -f "$spec" ] || { echo "usage: data-run.sh start <train|test> <spec.json> [hosts]" >&2; exit 2; }
  shift 2; hosts=${*:-$DEF}
  for h in $hosts; do
    "${SSH[@]}" "$h" 'mkdir -p ~/r6 && sudo mkdir -p /root/r6 && sudo chmod 700 /root/r6' || { echo "$h: unreachable" >&2; continue; }
    scp -q -o BatchMode=yes "$HERE/data-build.py" "$HERE/data-vm.sh" "$h:r6/" &&       "${SSH[@]}" "$h" 'sudo install -m 755 ~/r6/data-build.py ~/r6/data-vm.sh /root/r6/' || { echo "$h: copy failed" >&2; continue; }
    # the spec goes only into /root/r6 (mode 600), never into a world-readable place
    "${SSH[@]}" "$h" "sudo install -m 600 /dev/null /root/r6/spec-$role.json && sudo tee /root/r6/spec-$role.json > /dev/null" < "$spec" || { echo "$h: spec copy failed" >&2; continue; }
    out=$("${SSH[@]}" "$h" "sudo -n bash /root/r6/data-vm.sh launch $role ${DATA_ARGS:-}")
    sleep 3
    rc=$("${SSH[@]}" "$h" "sudo -n cat /root/r6/build-$role.rc 2>/dev/null || echo running")
    [ "$rc" = 75 ] && rc="75 (VM busy with a measurement; run start again later)"
    echo "$h: $out; rc so far: $rc"
  done ;;
status)
  for h in ${*:-$DEF}; do echo "== $h"; "${SSH[@]}" "$h" 'sudo -n bash /root/r6/data-vm.sh status' 2>&1; done ;;
check|check-sample)
  expect=
  if [ "$cmd" = check ]; then
    role=${1:-}; role_ok "$role"; shift; what=$role
    while [ $# -gt 0 ]; do case $1 in
      --spec) [ -f "${2:-}" ] || { echo "--spec: no such file" >&2; exit 2; }
              expect=$("$PY" -I -c 'import json,sys; print(sum(1 for e in json.load(open(sys.argv[1]))["entries"] if e["role"]==sys.argv[2]))' "$2" "$role") || exit 2; shift 2;;
      --expect) expect=${2:-}; shift 2;;
      *) break;; esac; done
    [[ $expect =~ ^[0-9]+$ ]] && [ "$expect" -gt 0 ] || { echo "usage: data-run.sh check <train|test> --spec SPEC.json|--expect N [hosts]  (the number of entries of the role is needed)" >&2; exit 2; }
  else what=sample; fi
  hosts=${*:-$DEF}; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; i=0; got=()
  for h in $hosts; do
    case $what in train) M=/data/t6.manifest.jsonl;; test) M=/srv/test6.manifest.jsonl;; sample) M=/data/c6.manifest.jsonl;; esac
    M=${R6_MANIFEST:-$M}
    [ "$what" = sample ] || "${SSH[@]}" "$h" "sudo -n cat /root/r6/build-$what.rc" > "$D/$h.rc" 2>/dev/null
    if "${SSH[@]}" "$h" "sudo -n cat $M" > "$D/$h.jsonl" 2>"$D/$h.err" && [ -s "$D/$h.jsonl" ]; then got+=("$h"); else echo "$h: no manifest $M" >&2; fi
  done
  "$PY" -I - "$what" "$D" "$hosts" "$expect" <<'PY'
import json, sys, os
what, d, hosts, expect = sys.argv[1], sys.argv[2], sys.argv[3].split(), sys.argv[4]
hide = what == 'test'                       # never print test file names
rows, bad = {}, 0
for h in hosts:
    p = os.path.join(d, h + '.jsonl')
    if not os.path.exists(p) or not os.path.getsize(p):
        print(f'{h}: MISSING manifest'); bad += 1; continue
    rows[h] = {(r['domain'], r['name']): r for r in map(json.loads, open(p))}
    if what != 'sample':
        n_ok = sum(1 for r in rows[h].values() if r.get('ok'))
        if n_ok != int(expect):
            print(f'{h}: {n_ok} ok rows, the spec has {expect} entries of role {what}'); bad += 1
        rcf = os.path.join(d, h + '.rc')
        rc = open(rcf).read().strip() if os.path.exists(rcf) else ''
        if rc != '0':
            print(f'{h}: build rc is {rc or "missing"}, not 0'); bad += 1
keys = sorted(set().union(*[set(v) for v in rows.values()])) if rows else []
lab = lambda i, k: f'{k[0]}/#{i}' if hide else f'{k[0]}/{k[1]}'
for i, k in enumerate(keys):
    cells = {h: rows[h].get(k) for h in rows}
    sig = set()
    for h, r in cells.items():
        if r is None:
            print(f'DIFF {lab(i, k)}: missing on {h}'); bad += 1; sig.add(None)
        elif what != 'sample' and not r.get('ok'):
            print(f'DIFF {lab(i, k)}: not ok on {h}: {str(r.get("err"))[:80] if not hide else "error row"}'); bad += 1; sig.add(None)
        else:
            sig.add((r['sha256'], r.get('bytes', r.get('length')), r.get('offset', 0)))
    if len(sig) > 1 and None not in sig:
        print(f'DIFF {lab(i, k)}: sha256 differs between VMs: ' + ', '.join(f'{h} {cells[h]["sha256"][:12]}' for h in cells)); bad += 1
print(f'{what}: {len(keys)} files, {len(rows)}/{len(hosts)} VMs with a manifest, {bad} problems')
sys.exit(1 if bad else 0)
PY
  ;;
sample)
  hosts=${*:-$DEF}
  for h in $hosts; do
    "${SSH[@]}" "$h" 'mkdir -p ~/r6' && scp -q -o BatchMode=yes "$HERE/sample.py" "$h:r6/sample.py" || { echo "$h: copy failed" >&2; continue; }
    echo "== $h"
    "${SSH[@]}" "$h" "sudo -n flock -s -n -E 75 /opt/hzbench python3 -I /home/bench/r6/sample.py" ; rc=$?
    [ $rc = 75 ] && echo "$h: busy with a measurement, run again"
  done ;;
manifest)
  what=${1:-}; h=${2:-hzb}
  case $what in train) M=/data/t6.manifest.jsonl;; test) M=/srv/test6.manifest.jsonl;; sample) M=/data/c6.manifest.jsonl;; *) echo "usage: data-run.sh manifest <train|test|sample> [host]" >&2; exit 2;; esac
  "${SSH[@]}" "$h" "sudo -n cat ${R6_MANIFEST:-$M}" ;;
*) sed -n '2,19p' "$0" | sed 's/^# \?//'; exit 2 ;;
esac
