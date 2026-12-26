---
name: verify-alpharune
description: Run alpharune's standard verification (configure, build, riftbound_tests, riftbound_openspiel_tests against tests/known_failures.txt, golden sha256, CR citations) before reporting a change as done. Use after any change to src/, tests/, CMakeLists.txt, rules/ or scripts/, and before opening or updating a PR.
---

# verify-alpharune

Run from the checkout root:

```bash
scripts/verify.sh --ccache
```

It runs the same commands as `.github/workflows/core.yml`, in this order:

1. configure (`cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DRIFTBOUND_BUILD_JOBS=<jobs>`)
2. build `riftbound_tests` and `riftbound_openspiel_tests`
3. `riftbound_tests`, gated by `scripts/ci/check_known_failures.py`
4. `riftbound_openspiel_tests`, gated the same way
5. sha256 of `tests/golden/ismcts_uct_puct_a812ed9b.txt` against `GOLDEN_SHA256` in the workflow
6. `scripts/test_check_cr_citations.py` and `scripts/check_cr_citations.py --root .`

It prints one `PASS` / `FAIL` / `SKIP` line per step, then `verify: PASS` or `verify: FAIL`, and exits non-zero if any step did not pass. A failing step's log is in `<build-dir>/verify-logs/<step>.log`, and its last lines are printed.

Options: `--build-dir DIR` (default `build`), `--jobs N` (default 6; also the `RIFTBOUND_BUILD_JOBS` cap), `--ccache` (the PCH-safe launcher `scripts/ccache_pch_safe.sh`, see CLAUDE.md), and `-- <args>` for extra cmake configure arguments. When other builds share the machine, pass a lower `--jobs`.

## Rules

- Report a change as done only after `verify: PASS`. Quote the summary lines in the report or PR.
- On `FAIL`, read the step's log and fix the cause. Do not edit `tests/known_failures.txt` to make a run pass: only JT approves changes to it.
- Do not edit the golden file or its checksum to make the golden step pass.
