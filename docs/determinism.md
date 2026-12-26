# Floating-point determinism of search

Search output (UCT, PUCT, Gumbel, ISMCTS, PUCT self-play) is pinned byte for byte by
`tests/golden/ismcts_uct_puct_a812ed9b.txt`. That works only if the same seed gives the same
doubles on every machine CI or a developer uses. Two things can change those doubles without any
source change. This page says how each one is handled, and records the decision on issue #82.

## 1. Contraction (compile time)

GCC defaults to `-ffp-contract=fast`. On a target with FMA (`-march=x86-64-v3`, the default
`g++` on Ubuntu 26.04 amd64v3), it then fuses `a*b+c` into one FMA, which rounds once instead
of twice. The Dirichlet blend in `IsMctsSearch` and libstdc++'s `std::gamma_distribution` (a
header template, so it is compiled into our objects) move in the last digit, and the golden
diverges at line 49.

Handled by `-ffp-contract=off` on every C++ target (`CMakeLists.txt`, #72). Two CI checks keep
it in place:

- `scripts/ci/check_fp_contract_flags.sh` (core job, step "Every compile uses
  -ffp-contract=off") reads `ninja -t commands` and fails if any compile line for the test
  binaries lacks `-ffp-contract=off` as its last `-ffp-contract=` flag. It covers every
  translation unit, OpenSpiel's included, not only the code the golden reaches, and does not
  depend on `-march`.
- The golden test itself, built at `-march=x86-64-v3` (the `fp-contract-guard` job, or the
  26.04 `core` job once #83 lands). Removing the flag fails it at line 49 (#72, #83).

**Why not "fail if the default `-march` enables FMA"** (the guard #82 first proposed): FMA in the
target is harmless while contraction is off. Hand-written `std::fma` aside (there is none in
`src/`), GCC emits an FMA instruction only by contracting. The ubuntu-26.04 runner that #83
adopts has FMA on by default, and #83 relies on that so that its golden run doubles as the
contraction guard. A `-march` guard would fail that runner while adding nothing that the flag
check does not already cover.

## 2. libm dispatch (load time)

glibc's x86-64 `libm` ships more than one build of `exp`, `log`, `pow` (and `sin`, `cos`, ...):
an FMA build and an SSE2 build of the same C source. An ifunc picks one when the program
starts, from what the CPU reports. Compile flags do not affect this: a binary built with
`-ffp-contract=off` at baseline `-march=x86-64` still gets the FMA build on an FMA CPU. The two
builds round differently on a small fraction of inputs, so the same binary and seed can produce
different search on an FMA and a non-FMA machine (pre-Haswell x86, or a VM or emulator that
hides FMA).

Measured on an i7-9700K, `g++ -O2 -ffp-contract=off`, switching builds with
`GLIBC_TUNABLES=glibc.cpu.hwcaps=-FMA,-AVX2` (probe source in the #82 PR):

| input | FMA vs SSE2 build disagree |
|---|---|
| `log(u)`, u uniform in (0,1) | 26 of 200,000 (0.013%) |
| Gumbel `-log(-log(u))` (`gumbelFromBits`) | 164 of 1,000,000 (0.016%) |
| `std::gamma_distribution(0.3, 1)` (Dirichlet, alpha 0.3) | 638 of 1,000,000 (0.064%) |

The 0.06% of gamma draws mentioned in #82 matches the third row: these come from the FMA and
SSE2 builds disagreeing. The glibc version does not cause them (next table).

The golden happens to avoid every disagreeing draw. It makes about 30,000 libm calls (counted
with an `LD_PRELOAD` shim: log 26,744, exp 2,224, pow 1,247), including 382 Dirichlet gamma
draws in the searched decisions and more in its PUCT self-play game, and it is byte-identical
with either build. `riftbound_openspiel_tests` gives the same
results with either build (65 of 66 pass, the known `MctsAgentTest.PlaysAFullGameAsEitherSeat`
failure in both). At 0.064% per draw, 382 draws all avoid a disagreement only about 78% of the
time (fewer with the self-play draws), so a regenerated golden cannot be assumed to do the same.

Ubuntu 26.04's `amd64v3` glibc (the package variant the GitHub ubuntu-26.04 runner installs)
is built for x86-64-v3 and contains only the FMA build. On it the tunable below changes nothing,
and its `log()` output matches the FMA build of baseline glibc 2.43 (checked in an
`ubuntu:26.04` container with libc6 reinstalled from the amd64v3 variant). Such a machine cannot
take the non-FMA path at all, but baseline-amd64 glibc on a machine without FMA does take it.

Guarded by `scripts/ci/check_libm_dispatch.sh` (core job, step "Golden holds with non-FMA
libm"). It reruns the golden tests with libm forced onto its SSE2 build
(`GLIBC_TUNABLES=glibc.cpu.hwcaps=-FMA,-AVX2`). First it checks that the tunable really changes
`log()` results, using perl's `log`, which calls the same libm. If the host libm has no non-FMA
path, as on the amd64v3 runner, the script runs the same test binary in a baseline-amd64
`ubuntu:26.04` container (`LIBM_BASELINE_IMAGE`), with its libraries other than glibc's copied
in, and repeats the check there. It fails instead of passing without testing anything when
neither works, for example with no docker. If this step fails after a golden change, the new
golden depends on the CPU. Pick another seed or scenario, or revisit section 3.

## 3. Decision on correctly rounded math (`det_math`): not adopted

Proposal (#82): use correctly rounded `log`/`pow`/`exp` (for example CORE-MATH) plus a copy of
libstdc++'s gamma algorithm that calls them, so that results no longer depend on the libm.

Not adopted, for these reasons:

- **The glibc version does not change these results.** The same probe binary, run against
  glibc 2.35 (Ubuntu 22.04), 2.36 (Debian 12), 2.39 (Ubuntu 24.04) and 2.44 (Arch), gave
  bit-identical hashes over 2,000,000 inputs each for `log`, `exp`, `pow`, Gumbel noise and
  `gamma_distribution` at alpha 0.3 and 1. This held for the FMA build and for the SSE2 build.
  glibc has used the same implementation of these functions (from ARM's
  optimized-routines) since 2.28. The
  remaining variation is the CPU dispatch above, which section 2 now guards.
- **It would very likely move the golden.** glibc is not correctly rounded: compared with MPFR,
  0.08% of `log`, `exp` and `pow` results on search-shaped inputs differ from the correctly
  rounded value (log 1,613, exp 1,595, pow 1,690 of 2,000,000). Switching libraries changes
  those draws and, with high probability, at least one of the golden's gamma draws. The
  golden may not be regenerated without JT's approval (`IsMctsGoldenFileTest`). Recorded
  self-play and checkpoints would also stop reproducing.
- **It costs more code than it saves.** CORE-MATH's binary64 `exp`, `log` and `pow` are a few
  thousand lines of C to vendor and keep up to date. libstdc++'s `gamma_distribution` and
  `normal_distribution` call `std::log`/`std::pow` from inside the header, so the gamma and
  normal samplers would have to be copied as well. Speed is not the obstacle: the golden run
  spends about 0.3 ms of 4 s in libm (30,000 calls at 5 to 16 ns), so even a much slower
  correctly rounded library would not be noticed.

Revisit if any of these become true: goldens must reproduce on a non-glibc libm (macOS, musl,
MSVC) or on a non-x86 target; the non-FMA golden step fails and a CPU-independent golden is
wanted instead of a new seed; or a toolchain change makes the cross-glibc check above disagree.
