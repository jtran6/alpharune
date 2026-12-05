#!/usr/bin/env python3
"""Decide whether a gtest run is acceptable given tests/known_failures.txt.

usage: check_known_failures.py --known FILE --name BINARY [--min N] --exit-code N XML

Exit 0 only when the binary ran to completion (its XML report exists, parses
and holds at least one executed test) and all of the following hold:
  * every failed test is listed for this binary in the known-failures file
  * every listed entry for this binary appears as a failure in this report
    (a listed test that passes, is skipped, is disabled, or is missing fails)
  * the executed-test count is at least the per-binary floor
Anything else exits 1:
  * XML missing or unparseable  (binary crashed, was killed, or never started)
  * no tests executed
  * executed count below the floor
  * a failed test that is not listed for this binary
  * a listed entry that did not fail in this binary's report
  * an exit code other than 0 or 1 (signal, abort, timeout)
  * the binary exited non-zero although the XML shows no failure (crash after
    the report was written, a failure outside any test, a bad flag, ...)
  * the binary exited 0 but the report lists failures

Known-file format: one `<binary>: <Suite.Test>` per line. Blank lines and
lines starting with '#' are ignored.
"""
import argparse
import sys
import xml.etree.ElementTree as ET

# Floors used when --min is omitted. The workflow also passes --min explicitly.
DEFAULT_MIN = {
    "riftbound_tests": 4000,
    "riftbound_openspiel_tests": 60,
}


def load_known(path, binary):
    """Return the set of Suite.Test names listed for `binary`."""
    names = set()
    with open(path, encoding="utf-8") as f:
        for lineno, raw in enumerate(f, 1):
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            if ":" not in line:
                raise ValueError(
                    f"{path}:{lineno}: expected '<binary>: <Suite.Test>', got {line!r}"
                )
            listed_binary, test = line.split(":", 1)
            listed_binary = listed_binary.strip()
            test = test.strip()
            if not listed_binary or not test:
                raise ValueError(
                    f"{path}:{lineno}: expected '<binary>: <Suite.Test>', got {line!r}"
                )
            if listed_binary == binary:
                names.add(test)
    return names


def classify(case):
    """Return (name, bucket) where bucket is disabled, skipped, failed, or passed."""
    name = f'{case.get("classname")}.{case.get("name")}'
    if case.get("status") == "notrun":
        return name, "disabled"
    if case.find("skipped") is not None:
        return name, "skipped"
    if case.find("failure") is not None or case.find("error") is not None:
        return name, "failed"
    return name, "passed"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--known", required=True)
    ap.add_argument("--name", required=True, help="binary name, used to select known entries")
    ap.add_argument("--min", type=int, default=None,
                    help="minimum executed tests (default: per-binary floor)")
    ap.add_argument("--exit-code", type=int, required=True)
    ap.add_argument("xml")
    a = ap.parse_args()

    min_count = a.min if a.min is not None else DEFAULT_MIN.get(a.name)
    if min_count is None:
        print(f"[{a.name}] FAIL: no minimum test-count floor (pass --min N)")
        return 1

    try:
        known = load_known(a.known, a.name)
    except OSError as e:
        print(f"[{a.name}] FAIL: cannot read known-failures file {a.known}: {e}")
        return 1
    except ValueError as e:
        print(f"[{a.name}] FAIL: {e}")
        return 1

    problems = []

    try:
        root = ET.parse(a.xml).getroot()
    except (OSError, ET.ParseError) as e:
        print(f"[{a.name}] FAIL: no usable gtest XML report ({e}); "
              f"binary exit code {a.exit_code}. Crash or did not run.")
        return 1

    buckets = {"passed": set(), "failed": set(), "disabled": set(), "skipped": set()}
    present = set()
    for case in root.iter("testcase"):
        name, bucket = classify(case)
        present.add(name)
        buckets[bucket].add(name)

    ran = len(buckets["passed"]) + len(buckets["failed"])
    print(f"[{a.name}] executed={ran} passed={len(buckets['passed'])} "
          f"failed={len(buckets['failed'])} disabled={len(buckets['disabled'])} "
          f"skipped={len(buckets['skipped'])} exit_code={a.exit_code}")

    if ran == 0:
        problems.append("no tests executed")
    if ran < min_count:
        problems.append(f"executed {ran} tests, below the minimum floor of {min_count}")

    unexpected = sorted(buckets["failed"] - known)
    tolerated = sorted(buckets["failed"] & known)
    for n in tolerated:
        print(f"[{a.name}] known failure (tests/known_failures.txt): {n}")
    for n in unexpected:
        problems.append(f"unexpected failure: {n}")

    for n in sorted(known):
        if n in buckets["failed"]:
            continue
        if n in buckets["passed"]:
            problems.append(f"known failure listed but passed: {n}")
        elif n in buckets["skipped"]:
            problems.append(f"known failure listed but skipped: {n}")
        elif n in buckets["disabled"]:
            problems.append(f"known failure listed but disabled: {n}")
        else:
            problems.append(f"known failure listed but not present in this report: {n}")

    if a.exit_code not in (0, 1):
        problems.append(f"binary exit code {a.exit_code} is neither 0 nor 1 "
                        "(gtest exits 1 on test failures; anything else is a crash or kill)")
    if a.exit_code != 0 and not buckets["failed"]:
        problems.append(f"binary exited {a.exit_code} but the report lists no failed test "
                        "(crash, timeout or failure outside a test)")
    if a.exit_code == 0 and buckets["failed"]:
        problems.append("binary exited 0 but the report lists failures")

    if problems:
        for p in problems:
            print(f"[{a.name}] FAIL: {p}")
        return 1
    print(f"[{a.name}] OK ({len(tolerated)} known failure(s) tolerated)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
