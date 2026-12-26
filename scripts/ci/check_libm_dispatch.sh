#!/usr/bin/env bash
# Runs the UCT/PUCT golden tests with glibc's libm forced onto its non-FMA
# code paths. glibc picks the FMA or the SSE2 build of exp/log/pow (and so of
# std::gamma_distribution and the Gumbel noise) at load time from the CPU,
# whatever -march and -ffp-contract the program was built with; the two
# builds disagree on about 0.06% of gamma(0.3) draws (docs/determinism.md).
# Every CI runner has FMA, so without this step a golden that only holds on
# FMA hardware would pass. The tunable is checked first: if this glibc
# ignores it, the step fails instead of passing without testing anything.
#
# usage: check_libm_dispatch.sh OPENSPIEL_TEST_BINARY
set -euo pipefail
binary=$1
tunable=glibc.cpu.hwcaps=-FMA,-AVX2

probe='import math, random, hashlib
r = random.Random(1)
print(hashlib.sha256(b"".join(math.log(r.random()).hex().encode() for _ in range(200000))).hexdigest())'
default_hash=$(python3 -c "$probe")
forced_hash=$(GLIBC_TUNABLES=$tunable python3 -c "$probe")
if [ "$default_hash" = "$forced_hash" ]; then
    echo "FAIL: GLIBC_TUNABLES=$tunable did not change libm log() results." >&2
    echo "  Either this CPU has no FMA (then the default run already used the non-FMA" >&2
    echo "  paths) or this glibc ignores the tunable; the check below would test nothing." >&2
    grep -m1 -o -w fma /proc/cpuinfo >/dev/null && echo "  CPU reports fma." >&2
    ldd --version | head -1 >&2
    exit 1
fi
echo "libm dispatch: default log() hash ${default_hash:0:16}, with $tunable ${forced_hash:0:16}"

GLIBC_TUNABLES=$tunable "$binary" \
    --gtest_filter='IsMctsGoldenFileTest.*:IsMctsGoldenTest.UctAndPuctMatchA812ed9b'
