#!/usr/bin/env python3
"""Decide whether a gtest run is acceptable given tests/known_failures.txt.

usage: check_known_failures.py --known FILE --name LABEL --exit-code N XML

Exit 0 only when the binary ran to completion (its XML report exists, parses
and holds at least one executed test) and every failed test is listed in the
known-failures file. Anything else exits 1:
  * XML missing or unparseable  (binary crashed, was killed, or never started)
  * no tests executed
  * a failed test that is not listed
  * an exit code other than 0 or 1 (signal, abort, timeout)
  * the binary exited non-zero although the XML shows no failure (crash after
    the report was written, a failure outside any test, a bad flag, ...)
A listed test that now passes (or was not run) only prints a notice.
"""
import argparse
import sys
import xml.etree.ElementTree as ET


def load_known(path):
    names = set()
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                names.add(line)
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--known", required=True)
    ap.add_argument("--name", required=True)
    ap.add_argument("--exit-code", type=int, required=True)
    ap.add_argument("xml")
    a = ap.parse_args()

    known = load_known(a.known)
    problems = []

    try:
        root = ET.parse(a.xml).getroot()
    except (OSError, ET.ParseError) as e:
        print(f"[{a.name}] FAIL: no usable gtest XML report ({e}); "
              f"binary exit code {a.exit_code}. Crash or did not run.")
        return 1

    ran, failed, passed = 0, set(), set()
    for case in root.iter("testcase"):
        if case.get("status") == "notrun":
            continue
        # gtest marks DISABLED_ tests status="notrun"; skipped ones carry <skipped>.
        if case.find("skipped") is not None:
            continue
        name = f'{case.get("classname")}.{case.get("name")}'
        ran += 1
        if case.find("failure") is not None or case.find("error") is not None:
            failed.add(name)
        else:
            passed.add(name)

    print(f"[{a.name}] executed={ran} passed={len(passed)} failed={len(failed)} "
          f"exit_code={a.exit_code}")
    if ran == 0:
        problems.append("no tests executed")

    unexpected = sorted(failed - known)
    tolerated = sorted(failed & known)
    for n in tolerated:
        print(f"[{a.name}] known failure (tests/known_failures.txt): {n}")
    for n in unexpected:
        problems.append(f"unexpected failure: {n}")
    for n in sorted(known & passed):
        print(f"[{a.name}] NOTICE: {n} is in known_failures.txt but passed; "
              "ask JT to remove the line.")

    if a.exit_code != 0 and not failed:
        problems.append(f"binary exited {a.exit_code} but the report lists no failed test "
                        "(crash, timeout or failure outside a test)")
    if a.exit_code not in (0, 1):
        problems.append(f"binary exit code {a.exit_code} is neither 0 nor 1 "
                        "(gtest exits 1 on test failures; anything else is a crash or kill)")
    if a.exit_code == 0 and failed:
        problems.append("binary exited 0 but the report lists failures")

    if problems:
        for p in problems:
            print(f"[{a.name}] FAIL: {p}")
        return 1
    print(f"[{a.name}] OK ({len(tolerated)} known failure(s) tolerated)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
