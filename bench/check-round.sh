#!/bin/bash
# Run on the main checkout after a round. Enforces the round rules mechanically:
# 1) no sub-agent changed the owner's log, results or the harness;
# 2) lists every non-merge commit made on the integrators' merge branches, so
#    any idea that was not an approved job is visible for review.
# usage: bench/check-round.sh <main sha before the round> <round number>
set -uo pipefail
BASE=$1; R=$2
echo "== files outside the tracks and climb/ changed since $BASE (must be empty):"
git diff --name-only "$BASE" HEAD -- . ':!max' ':!fast' ':!ultra' ':!climb'
echo "== integrator commits (non-merge) on climb/r$R-*-merge:"
for b in $(git for-each-ref --format='%(refname:short)' "refs/heads/climb/r$R-*-merge"); do
  echo "-- $b"; git log --no-merges --format='   %h %s' "$b" --not $(git for-each-ref --format='%(refname:short)' "refs/heads/climb/r$R-*" | grep -v -- '-merge$')
done
