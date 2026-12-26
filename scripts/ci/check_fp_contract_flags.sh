#!/usr/bin/env bash
# Fails unless every compile that goes into the given Ninja targets carries
# -ffp-contract=off and no later -ffp-contract=fast|on (see CMakeLists.txt and
# docs/determinism.md). Reads `ninja -t commands`, so the build directory only
# has to be configured, not built. Works at any -march: it checks the flag that
# stops GCC fusing a*b+c into an FMA, not whether the target has FMA.
#
# usage: check_fp_contract_flags.sh BUILD_DIR TARGET...
set -euo pipefail
build_dir=$1
shift
compiles=$(ninja -C "$build_dir" -t commands "$@" | grep -E ' -c \S+\.(c|cc|cpp|cxx|c\+\+)$' || true)
total=$(printf '%s\n' "$compiles" | grep -c . || true)
if [ "$total" -eq 0 ]; then
    echo "FAIL: no compile commands found for: $*" >&2
    exit 1
fi
# The last -ffp-contract= on a line wins; it must be "off".
bad=$(printf '%s\n' "$compiles" | awk '{
    last = ""
    for (i = 1; i <= NF; i++) if ($i ~ /^-ffp-contract=/) last = $i
    if (last != "-ffp-contract=off") print $NF " (" (last == "" ? "no -ffp-contract" : last) ")"
}')
if [ -n "$bad" ]; then
    echo "FAIL: compiles without -ffp-contract=off as the last -ffp-contract flag:" >&2
    printf '%s\n' "$bad" | sed -n '1,20s/^/  /p' >&2
    echo "  ($(printf '%s\n' "$bad" | wc -l) of $total compiles)" >&2
    exit 1
fi
echo "OK: all $total compiles use -ffp-contract=off"
