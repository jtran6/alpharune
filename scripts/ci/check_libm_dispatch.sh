#!/usr/bin/env bash
# Runs the UCT/PUCT golden tests with glibc's libm on its non-FMA code paths.
# Baseline (amd64) glibc ships an FMA and an SSE2 build of exp/log/pow and picks
# one at load time from the CPU, whatever -march and -ffp-contract the program
# was built with; the two disagree on about 0.06% of gamma(0.3) draws
# (docs/determinism.md). Every CI runner has FMA, so without this step a golden
# that only holds on FMA hardware would pass.
#
# Where the host libm has a non-FMA path, the tests run on the host with
# GLIBC_TUNABLES set. Ubuntu 26.04's amd64v3 glibc (the GitHub ubuntu-26.04
# runner) is built for x86-64-v3 and has no non-FMA path: the tunable changes
# nothing. Then the same binary runs in a baseline-amd64 container
# ($LIBM_BASELINE_IMAGE) with its non-glibc libraries copied in. In both cases
# the tunable is checked first, so the step fails rather than passing without
# testing anything.
#
# usage: check_libm_dispatch.sh [--no-container] OPENSPIEL_TEST_BINARY
set -euo pipefail
allow_container=1
if [ "${1:-}" = "--no-container" ]; then
    allow_container=0
    shift
fi
binary=$1
tunable=glibc.cpu.hwcaps=-FMA,-AVX2
image=${LIBM_BASELINE_IMAGE:-ubuntu:26.04}

# perl's log() calls libm's log(); perl-base is in every Ubuntu image.
libm_sum() { perl -e 'srand(1); printf qq(%a\n), log(rand()) for 1 .. 200000' | cksum; }
default_sum=$(libm_sum)
forced_sum=$(GLIBC_TUNABLES=$tunable libm_sum)
ldd --version | head -1
echo "libm log() checksum: default [$default_sum], with $tunable [$forced_sum]"

if [ "$default_sum" != "$forced_sum" ]; then
    GLIBC_TUNABLES=$tunable "$binary" \
        --gtest_filter='IsMctsGoldenFileTest.*:IsMctsGoldenTest.UctAndPuctMatchA812ed9b'
    exit
fi

echo "This libm has no non-FMA path for $tunable to select (x86-64-v3 glibc build, a CPU" >&2
echo "without FMA, or a glibc that ignores the tunable)." >&2
if grep -q -m1 -w fma /proc/cpuinfo; then echo "CPU reports fma." >&2; fi
if [ "$allow_container" = 0 ]; then
    echo "FAIL: cannot test the non-FMA libm path here." >&2
    exit 1
fi
if ! command -v docker >/dev/null; then
    echo "FAIL: no docker to run the test against a baseline glibc ($image)." >&2
    exit 1
fi

echo "Rerunning in $image (baseline amd64 glibc)."
binary=$(realpath "$binary")
script=$(realpath "$0")
workspace=$(realpath "${RIFTBOUND_ROOT:-$PWD}")
libdir=$(mktemp -d)
trap 'rm -rf "$libdir"' EXIT
# Every shared library except glibc's own: the container must use its libc/libm.
ldd "$binary" | awk '$2 == "=>" && $3 ~ /^\// { print $3 }' \
    | grep -vE '/(libc|libm|libmvec|ld-linux[^/]*)\.so' \
    | xargs -r cp -L -t "$libdir"
echo "libraries copied in: $(ls "$libdir" | tr '\n' ' ')"
docker run --rm \
    -v "$workspace:$workspace:ro" -v "$binary:$binary:ro" -v "$script:$script:ro" \
    -v "$libdir:/riftbound-libs:ro" \
    -e RIFTBOUND_ROOT="$workspace" -e LD_LIBRARY_PATH=/riftbound-libs \
    -w "$workspace" "$image" \
    bash "$script" --no-container "$binary"
