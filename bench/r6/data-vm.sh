#!/bin/bash
# Runs ON a bench VM as root (via sudo from data-run.sh, which installs this file and data-build.py in /root/r6).
#   data-vm.sh launch <train|test> [data-build.py options]   start the build detached (no-op if one is running); returns
#                                    at once. Extra options (--out-root, --src-root, --only, --err-file) are passed on; for tests.
#   data-vm.sh run <train|test> [opts]   the detached job itself: scoring lock shared and non-blocking (rc 75 = busy)
#   data-vm.sh status                free disk, and per role: running or finished, rc, manifest rows, log tail
# Files in /root/r6: spec-<role>.json, build-<role>.log/.rc/.pid, build-test.errors (full test error text). The test log has no
# file names or URLs. data-build.py takes an flock on <download path>.lock around each download, so train and test builds
# started together (they share the scoring lock shared) never write one .part file together.
set -u
R=/root/r6
cmd=${1:-}; role=${2:-}; [ $# -ge 2 ] && shift 2; EXTRA=("$@")
case $cmd in
launch)
  L=$R/build-$role.log; P=$R/build-$role.pid
  if [ -f "$P" ] && kill -0 "$(cat "$P")" 2>/dev/null; then echo "already running (pid $(cat "$P"))"; exit 0; fi
  [ -s "$R/spec-$role.json" ] || { echo "no $R/spec-$role.json"; exit 1; }
  rm -f "$R/build-$role.rc"
  M=/data/t6; [ "$role" = test ] && M=/srv/test6
  for ((i = 0; i < ${#EXTRA[@]}; i++)); do [ "${EXTRA[i]}" = --out-root ] && M=${EXTRA[i+1]}; done
  echo "${M%/}.manifest.jsonl" > "$R/build-$role.manifest"
  setsid nohup bash "$R/data-vm.sh" run "$role" "${EXTRA[@]}" > /dev/null 2>&1 < /dev/null &
  echo $! > "$P"; echo started ;;
run)
  L=$R/build-$role.log; umask 077; [ "$role" = train ] && umask 022
  flock -s -n -E 75 /opt/hzbench python3 -I "$R/data-build.py" --spec "$R/spec-$role.json" --role "$role" "${EXTRA[@]}" > "$L" 2>&1
  echo $? > "$R/build-$role.rc" ;;
status)
  echo "free on /srv: $(df -BG --output=avail /srv | tail -1 | tr -d ' ')"
  for r in train test; do
    case $r in train) M=/data/t6.manifest.jsonl;; test) M=/srv/test6.manifest.jsonl;; esac
    [ -f "$R/build-$r.manifest" ] && M=$(cat "$R/build-$r.manifest")
    L=$R/build-$r.log; P=$R/build-$r.pid
    [ -f "$L" ] || { echo "$r: no build started"; continue; }
    st=finished; [ -f "$P" ] && kill -0 "$(cat "$P")" 2>/dev/null && st=RUNNING
    rows=0; ok=0; [ -f $M ] && { rows=$(wc -l < $M); ok=$(grep -c '"ok": true' $M); }
    echo "$r: $st, rc $(cat $R/build-$r.rc 2>/dev/null || echo -), manifest rows $rows (ok $ok)"
    tail -n 4 "$L" | cut -c1-200 | sed 's/^/    /'
  done ;;
*) echo "usage: data-vm.sh launch|run <role> | status" >&2; exit 2 ;;
esac
