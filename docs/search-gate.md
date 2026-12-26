# Search-strength gate

A check that a change to search (ISMCTS UCT/PUCT/Gumbel, the alpha seat) does
not make the search weaker. It plays the current build's search (the
**candidate**) against a pinned **baseline** in a paired-seed match and fails
when the candidate is significantly weaker. Issue #76.

```sh
cmake --build build --target search_strength
python3 scripts/search_gate.py                       # the gate: config candidate, config pairs
python3 scripts/search_gate.py --candidate 'ismcts:sims=100,select=puct'
python3 scripts/search_gate.py --pairs 20            # a quick look; not the gate
```

Exit code 0 is PASS, 1 is FAIL, 2 is an error (bad config, a deck file that
no longer matches its pin, the tool failed, or more than 5% of pairs lost to
engine errors). `--raw` also prints the `search_strength` report;
`--dry-run` checks the config and prints the command. `--threads` changes the
runtime only, not the result.

## What is pinned

`configs/search_gate.json`:

| key | value | meaning |
|---|---|---|
| `baseline` | `ismcts:sims=100,select=uct,c=2,world=sampled,det=uniform` | the baseline seat; every option spelled out, so a change of a spec default cannot move it |
| `candidate` | `ismcts:sims=100` | the default candidate: the build's default ISMCTS search (today Gumbel root selection) at the same budget; `--candidate` overrides it |
| `seed` | 7601 | base seed of every game: deck pair, engine seed and both agents' seeds |
| `pairs` | 150 | pairs per run (300 games) |
| `decks` | 10 lists of `decks/`, each with its SHA-256 | the deck set; the gate refuses to run if a list's bytes change |
| `reference` | 0.833 at `5960c8dc` | the default candidate's mean pair score against the baseline on these seeds and decks (250.0/300 games, paired 95% CI [0.794, 0.872]) |
| `margin` | 0.03 | tolerated loss below the reference, in pair score |
| `game_mode` | `duel` | Mode of Play (CR 487) |

Changing any of these is re-baselining: do it in a PR of its own that says
why.

## The match

`search_strength --pairs P --decks ...` (`tools/search_strength.cpp`). Pair
`p` draws a deck pair (i, j) and an engine seed from the base seed and plays
two games on the same setup (seat 1 deck i, seat 2 deck j, same engine
seed) with the agents swapped. Each agent plays both seats and both decks of
the pair, which cancels seat and deck-pair luck. A pair's score is the
candidate's mean over its two games: 0, ¼, ½, ¾ or 1 (a draw counts half).

## The rule

The statistic is the candidate's **mean pair score** with a **paired 95%
interval**, mean ± 1.96·sd/√pairs over pairs (`summarizePairs` in
`tools/search_strength_stats.h`). The pair is the unit of the test because
its two games share a setup and are not independent. The report also gives
Wilson's interval over the games for reference; it treats the games as
independent, so it is not the one the rule reads.

> **FAIL** when the upper bound of the paired 95% interval is below
> reference − margin = 0.833 − 0.03 = 0.803. **PASS** otherwise.

In words: the candidate must not score significantly worse against the
frozen baseline than the default search did at the pinned commit. A PASS
also says whether non-inferiority was *shown* (lower bound ≥ 0.803); at the
default game count an equally strong candidate usually passes without
showing it. A gate that has to prove non-inferiority fails an equal
candidate too often to be usable at this cost per game.

Why a reference and not 0.5: the default search (Gumbel root selection)
beats the UCT baseline 0.833. Against 0.5 the default search could lose 30
points and still pass. The baseline is the fixed yardstick, and the
reference is where the default search stood on it. `--even` applies the
plain head-to-head rule instead (FAIL when the upper bound is below
0.5 − margin), for a candidate meant to be compared with UCT itself.

The margin absorbs the reference's own sampling noise. The reference and a
candidate of equal strength are two noisy measurements on the same seeds, so
their difference has a standard error of about √2·se. With margin 0.03, an
equally strong candidate fails less than 1% of the time (table below).

## Power and runtime

Measured on the gate's 150-pair reference run: per-pair standard deviation
0.244 (paired half-width 0.039), 1622 s wall on 2 threads (search_strength
`wall`) on an 8-core desktop shared with other builds, 2755 s of CPU, about
9 CPU-seconds a game. Both seats search 100 simulations, so a game costs
about twice a game against a fixed opponent.

| pairs | games | se | drop caught 50% | drop caught 80% | equal candidate fails | wall, 2 threads | CPU |
|---|---|---|---|---|---|---|---|
| 50 | 100 | 0.035 | 0.098 | 0.127 | 2.3% | 9 min | 15 min |
| 100 | 200 | 0.024 | 0.078 | 0.098 | 1.2% | 18 min | 31 min |
| **150** | **300** | **0.020** | **0.069** | **0.086** | **0.7%** | **27 min** | **46 min** |
| 300 | 600 | 0.014 | 0.058 | 0.069 | 0.2% | 54 min | 92 min |

"Drop" is how far below the reference (0.833) the candidate's true pair
score is: a drop D is caught with 50% power when D = margin + 1.96·se and 80%
when D = margin + 2.8·se. "Equal candidate fails" is
Φ(−(1.96·se + margin)/(√2·se)). The wall time scales with games over
threads.

150 pairs is the default: it catches a drop of about 9 points with 80%
power in under half an hour on 2 threads. For scale, cutting the default
search from 100 simulations to 4 costs 15 points on this yardstick (below).
Smaller regressions need 300 pairs or more. A weaker candidate is also
cheaper to run (its own seat searches less), so a FAIL usually comes sooner.

Examples, measured with this config (see the PR for the outputs):

- the default candidate, 150 pairs: 0.833 [0.794, 0.872]: PASS.
- `--candidate ismcts:sims=4` (Gumbel at 4 simulations), 150 pairs: 0.683
  [0.638, 0.728]: FAIL, in 629 s on 2 threads. Under `--even` it would pass:
  Gumbel at 4 simulations still beats UCT at 100. That is the case for the
  reference.
- the baseline spec as the candidate (going back to the old UCT default),
  30 pairs: 0.550 [0.452, 0.648]: FAIL, in 307 s on 2 threads.

## Why the baseline is a frozen configuration of the same code

There are two ways to keep a baseline fixed: a frozen configuration run by
the code under test, or a build of a pinned commit.

A pinned-commit build cannot sit in the same match. `search_strength` plays
both seats in one process, and a seat from another commit would need a
cross-process agent protocol and an engine identical between the two builds
(any rules fix desyncs them). Without that, the two builds can only each play
a common third opponent, which compares win rates against that opponent
instead of playing candidate against baseline. That is weaker (ISMCTS
already beats `random-player` about 87% of the time, so there is little room
to see a change) and needs two builds per run.

So the baseline is a frozen spec run by the current build. A same-code
baseline only stays fixed if the code it runs is pinned. It is: the baseline
is the honest UCT ISMCTS agent, sampled worlds, uniform determinization,
c = 2. That is exactly what `IsMctsGoldenTest.UctAndPuctMatchA812ed9b`
pins byte for byte (`tests/golden/ismcts_uct_puct_a812ed9b.txt`: UCT
searches in weighted and perfect worlds, and a whole `IsMctsAgent` game with
UCT, sampled worlds, uniform determinization and c = 2),
and the core workflow checks that golden's SHA-256 and runs it on every
pull request, and again at `-march=x86-64-v3` in `fp-contract-guard`. A
change that moved the baseline's play would fail those first. So the
candidate against this baseline measures the change, not a baseline drifting
with it.

What this means for a search change:

- **A change to Gumbel, PUCT or the alpha seat, or a change of a spec
  default**: run the gate as is. The default candidate is the build's
  default search; the baseline does not run the changed code.
- **A new option**: put it behind a spec key (the repo already does this:
  `select=`, `det=`, `nonroot=`) and pass it as `--candidate`.
- **A change that moves UCT ISMCTS itself**, including the parts it shares
  with the other modes (world sampling, the live mirror, the leaf value),
  breaks the golden. Regenerating
  the golden is then a deliberate decision, made in the PR. Run the gate at
  the parent and at the change with the same `--candidate` and compare,
  then regenerate the golden and re-pin the reference here.

Engine changes (card fixes) change the games of both seats. They do not bias
the head-to-head, but they move the realised score on the pinned seeds by
sampling noise, which the margin covers. Re-pin the reference (run the gate
at the default 150 pairs on the default candidate and copy its mean pair
score, commit and CI into `configs/search_gate.json`) after a change that
moves many games, or when a deliberate strength change lands, so the next
change is measured from the new level.

## Determinism

Every game is a function of its seeds (`IsMctsAgentTest.TheSameSeedsPlayTheSameGame`),
and the per-pair summary is computed in game order, so the gate's stdout is
identical on the same commit, config and flags, at any `--threads`. Only the
wall time on stderr varies. `-ffp-contract=off` on every target (#72) and the
`fp-contract-guard` job keep a search identical across compilers and CPU
flags, so the gate should be as reproducible across 24.04 and 26.04 as the
golden is. It has been run twice here on one machine (identical stdout at 2
and at 1 threads), not yet on 26.04.

## CI

`.github/workflows/search-gate.yml` runs only on demand (`workflow_dispatch`,
inputs `candidate` and `pairs`). It builds `search_strength`, runs the gate on
4 threads, and uploads the report. It does not run on every pull request:
see the runtime above. Run it, or the local command, before you merge a
change to search, and paste the verdict lines into the PR.
