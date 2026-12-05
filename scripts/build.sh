#!/usr/bin/env bash
# One-at-a-time, memory-aware build of Alpharune with Ninja.
#
# Why: the shared dev box has 16 GB and no swap, and parallel C++ builds have
# OOM-frozen it before. This script
#   * takes an flock lock, so only one build (through this script) runs at a
#     time -- a second invocation waits its turn (or fails fast: --no-wait);
#   * picks `ninja -j` from MemAvailable (about one job per 3 GB, min 1, max 4);
#   * runs the build under `nice -n 10`;
#   * configures the build directory first when it has no build.ninja yet.
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/build.sh [--no-wait] [-h|--help] [BUILD_DIR [TARGET...]]

  BUILD_DIR   build directory (default: build, relative to the current dir).
              Configured with CMake + Ninja if it has no build.ninja yet.
  TARGET...   ninja targets (default: riftbound_tests riftbound_openspiel_tests).

Options:
  --no-wait   exit 75 at once if another build holds the lock (default: wait).
  -h, --help  show this message.

Environment:
  JOBS=N          force ninja -j N (N >= 1) instead of the MemAvailable pick.
  LOCK_FILE=PATH  lock file (default: /tmp/alpharune-build.lock).
  CMAKE_ARGS="…"  extra arguments for the configure step only.

-j rule: floor(MemAvailable / 3 GB), clamped to 1..4, unless JOBS is set.

Configure step: -G Ninja -DCMAKE_BUILD_TYPE=Release -DRIFTBOUND_OPT_LEVEL=1
  -DRIFTBOUND_USE_PCH=OFF -DRIFTBOUND_BUILD_JOBS=4 (LibTorch stays off).

Examples:
  scripts/build.sh                           # build/, both test binaries
  scripts/build.sh build riftbound_tests
  JOBS=2 scripts/build.sh --no-wait build-x riftbound_openspiel_tests
USAGE
}

wait_for_lock=1
while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help) usage; exit 0 ;;
        --no-wait) wait_for_lock=0; shift ;;
        --) shift; break ;;
        -*) echo "build.sh: unknown option: $1" >&2; usage >&2; exit 2 ;;
        *) break ;;
    esac
done

build_dir="${1:-build}"
[[ $# -gt 0 ]] && shift
targets=("$@")
[[ ${#targets[@]} -eq 0 ]] && targets=(riftbound_tests riftbound_openspiel_tests)

src_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
lock_file="${LOCK_FILE:-/tmp/alpharune-build.lock}"

for tool in flock cmake ninja nice; do
    command -v "$tool" >/dev/null 2>&1 || { echo "build.sh: '$tool' not found on PATH" >&2; exit 127; }
done

# --- lock: one build at a time -------------------------------------------------
exec 9>"$lock_file"
if ! flock -n 9; then
    if [[ $wait_for_lock -eq 0 ]]; then
        echo "build.sh: another build holds $lock_file; not waiting (--no-wait)" >&2
        exit 75
    fi
    echo "build.sh: another build holds $lock_file; waiting for it to finish..." >&2
    flock 9
fi

# --- -j from MemAvailable (read after the lock: the previous build is gone) ----
if [[ -n "${JOBS:-}" ]]; then
    if ! [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
        echo "build.sh: JOBS must be a positive integer, got '$JOBS'" >&2
        exit 2
    fi
    jobs="$JOBS"
    jobs_why="JOBS override"
else
    avail_kb="$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo 2>/dev/null || true)"
    if [[ -z "$avail_kb" ]]; then
        jobs=1
        jobs_why="MemAvailable unreadable"
    else
        jobs=$(( avail_kb / (3 * 1024 * 1024) ))
        (( jobs < 1 )) && jobs=1
        (( jobs > 4 )) && jobs=4
        jobs_why="MemAvailable $(( avail_kb / 1024 )) MiB"
    fi
fi

echo "build.sh: dir=$build_dir targets=${targets[*]} -j$jobs ($jobs_why), nice -n 10" >&2

# --- configure if needed ---------------------------------------------------------
if [[ ! -f "$build_dir/build.ninja" ]]; then
    echo "build.sh: configuring $build_dir" >&2
    # RIFTBOUND_BUILD_JOBS is the Ninja job-pool cap baked into the build; keep
    # it at the box maximum and let ninja -j do the per-run limiting.
    # shellcheck disable=SC2086
    nice -n 10 cmake -S "$src_dir" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DRIFTBOUND_OPT_LEVEL=1 \
        -DRIFTBOUND_USE_PCH=OFF \
        -DRIFTBOUND_BUILD_JOBS=4 \
        ${CMAKE_ARGS:-}
fi

# --- build -----------------------------------------------------------------------
exec nice -n 10 ninja -C "$build_dir" -j"$jobs" "${targets[@]}"
