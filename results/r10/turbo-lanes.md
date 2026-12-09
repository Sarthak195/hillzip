# Round 10, job T10-1: turbo byte lanes (not merged)

Branch `climb/r10-T10-1`, tip 53b1e26. Owner-approved on 2026-12-09 as "Turbo byte lanes": a format change that
splits the bytes of fixed-width values into lanes (byte k of each w-byte element into lane k) with one Huffman table
per lane, at both compression levels, stream version 2. Rule: the owner's 4x rate (a speed loss in % at most 4 times
the size gain in %) plus fixed floors (prompts/workflows/round-10.args.json, acceptRule.turbo).

## What the job built (its own report)

Stream version 2 (version 1 refused with a clear error), per-block lanes with w = 2 or 4 (w = 8 decodes), per-lane
Huffman tables at both levels, a lane-aligned parse (match lengths a multiple of w in lane blocks), an integer-only
detector, a first-block retry, and separate literal-cost handling per level. Every lane-free c6 domain stayed
byte-identical apart from the version byte; no t6 file got bigger; 9,229 malformed lane streams under ASan and UBSan,
none crashed or tripped a sanitizer.

## Sizes

| | Level 0 (`hz c`) | Level 1 (`hz c -1`) |
|---|---|---|
| Silesia bytes, main | 65,896,285 | 69,621,086 |
| Silesia bytes, T10-1 | 65,680,435 (-0.33%) | 68,350,503 (-1.82%) |
| c6 objective.raw, main | 0.98065 | 0.96776 |
| c6 objective.raw, T10-1 | 0.97144 | 0.94499 |
| c6 tensors domain | -9.57% | -9.57% |

Level 0 was re-scored by the turbo integrator with `bench/score-all` (ok, 65,680,435 B, c 314.17, d 1094.51, objective
0.97144). The level 1 numbers are the job's own score-all (ok, 68,350,503 B, c 474.21, d 1131.73, objective 0.94499);
the integrator did not re-score level 1 because the level 0 speed floors had already failed.

## Speed (bench/ab on hzb3, 3 pairs, T10-1 over main)

- Level 0, integrator: Silesia c 0.9943, d 1.0018; c6 c 0.9834, d 0.9993; c6 tensors c 0.8816 (floor 0.93),
  d 0.9579 (floor 0.97); lane-free c6 domains c 0.970 to 0.994 (floor 0.995; some of it likely jitter).
- Job's own runs: tensors c 0.888 (level 0) and 0.874 (level 1), d 0.959 and 0.946; level 1 images c 0.84, exe c 0.92,
  Silesia c 0.974 and d 0.991.

## Outcome

Rejected by the rule's speed floors (integrator, round 10, climb/turbo.jsonl). The owner was then asked whether to
leave it out, merge it anyway (waiving the floors), or speed it up later, and chose "Leave it out" (2026-12-09).
The integrator's suggested next step: keep tensor lanes but recover 4 to 5% of tensor decode and the compress cost of
the probe, or allow lanes only where the size gain is largest.
