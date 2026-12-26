#!/usr/bin/env bash
# Standard verification: run before reporting a change as done.
#
#   scripts/verify.sh [--build-dir DIR] [--jobs N] [--ccache] [-- <extra cmake configure args>]
#
#   --build-dir DIR  build directory (default: build)
#   --jobs N         build parallelism, passed as -j and -DRIFTBOUND_BUILD_JOBS (default: 6)
#   --ccache         configure with the PCH-safe ccache launcher (scripts/ccache_pch_safe.sh)
#
# Steps, in order, with the same commands as .github/workflows/core.yml:
#   configure, build, riftbound_tests, riftbound_openspiel_tests (both gated by
#   scripts/ci/check_known_failures.py against tests/known_failures.txt), golden
#   sha256, CR citations. Prints one PASS/FAIL/SKIP line per step and exits 1
#   if any step did not pass. Each step's output is in <build-dir>/verify-logs/.
set -u

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$ROOT"

BUILD_DIR=build
JOBS=6
USE_CCACHE=0
EXTRA_CMAKE=()
GOLDEN_FILE=tests/golden/ismcts_uct_puct_a812ed9b.txt
GOLDEN_SHA256=$(sed -n 's/^ *GOLDEN_SHA256: *\([0-9a-f]\{64\}\) *$/\1/p' .github/workflows/core.yml)

usage() { sed -n '2,14p' "$0" | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR=${2:?--build-dir needs a value}; shift 2 ;;
    --build-dir=*) BUILD_DIR=${1#*=}; shift ;;
    --jobs) JOBS=${2:?--jobs needs a value}; shift 2 ;;
    --jobs=*) JOBS=${1#*=}; shift ;;
    --ccache) USE_CCACHE=1; shift ;;
    -h|--help) usage; exit 0 ;;
    --) shift; EXTRA_CMAKE=("$@"); break ;;
    *) echo "verify.sh: unknown argument: $1" >&2; usage >&2; exit 2 ;;
  esac
done

case "$BUILD_DIR" in /*) ;; *) BUILD_DIR="$ROOT/$BUILD_DIR" ;; esac
LOG_DIR="$BUILD_DIR/verify-logs"
mkdir -p "$LOG_DIR"

SUMMARY=()
FAILED=0

# run_step NAME CMD...: run CMD with output to the step's log, record PASS/FAIL.
run_step() {
  local name=$1; shift
  local log="$LOG_DIR/$name.log"
  local start=$SECONDS
  echo "==> $name"
  if "$@" >"$log" 2>&1; then
    SUMMARY+=("PASS  $name ($((SECONDS - start))s)")
    return 0
  fi
  tail -n 25 "$log" | sed 's/^/    /'
  SUMMARY+=("FAIL  $name ($((SECONDS - start))s, log: $log)")
  FAILED=1
  return 1
}

skip_step() {
  SUMMARY+=("SKIP  $1 ($2)")
  FAILED=1
}

configure() {
  local args=(-S . -B "$BUILD_DIR" -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    "-DRIFTBOUND_BUILD_JOBS=$JOBS")
  if [ "$USE_CCACHE" = 1 ]; then
    args+=("-DCMAKE_CXX_COMPILER_LAUNCHER=env;CCACHE_SLOPPINESS=pch_defines,time_macros;$ROOT/scripts/ccache_pch_safe.sh")
  fi
  cmake "${args[@]}" "${EXTRA_CMAKE[@]}"
}

build() {
  cmake --build "$BUILD_DIR" -j"$JOBS" --target riftbound_tests riftbound_openspiel_tests
}

# gtest_gated NAME RUN_DIR BINARY MIN: the CI test step for one binary. CI runs
# riftbound_tests from the build directory and the openspiel binary from the root.
gtest_gated() {
  local name=$1 run_dir=$2 bin=$3 min=$4
  local xml="$BUILD_DIR/$name.xml"
  rm -f "$xml"
  local rc
  (cd "$run_dir" && RIFTBOUND_ROOT="$ROOT" "$bin" --gtest_output=xml:"$xml")
  rc=$?
  python3 scripts/ci/check_known_failures.py --known tests/known_failures.txt \
    --name "$name" --min "$min" --exit-code "$rc" "$xml"
}

golden() {
  local actual
  actual=$(sha256sum "$GOLDEN_FILE" | cut -d' ' -f1)
  echo "expected $GOLDEN_SHA256"
  echo "actual   $actual"
  [ -n "$GOLDEN_SHA256" ] && [ "$actual" = "$GOLDEN_SHA256" ]
}

cr_citations() {
  python3 scripts/test_check_cr_citations.py &&
    python3 scripts/check_cr_citations.py --root .
}

built=0
if run_step configure configure; then
  run_step build build && built=1
else
  skip_step build "configure failed"
fi

if [ "$built" = 1 ]; then
  run_step riftbound_tests gtest_gated riftbound_tests "$BUILD_DIR" ./riftbound_tests 4000
  run_step riftbound_openspiel_tests gtest_gated riftbound_openspiel_tests "$ROOT" \
    "$BUILD_DIR/src/openspiel/riftbound_openspiel_tests" 60
else
  skip_step riftbound_tests "build did not pass"
  skip_step riftbound_openspiel_tests "build did not pass"
fi

run_step golden_sha256 golden
run_step cr_citations cr_citations

echo
echo "verify summary:"
printf '  %s\n' "${SUMMARY[@]}"
if [ "$FAILED" = 0 ]; then
  echo "verify: PASS"
else
  echo "verify: FAIL"
fi
exit "$FAILED"
