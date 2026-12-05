#!/usr/bin/env python3
"""Riftbound Core Rules citation checker.

Checks that every "CR NNN..." / "rule NNN..." / "TR NNN..." citation in src/ and
tests/ names a rule that exists in rules/core-rules.md (or
rules/tournament-rules.md for TR cites). Run by ctest (cr_citations) and by the
core CI workflow. Based on QA's CR-citation audit prototype.

Usage: check_cr_citations.py [--root DIR] [--rules rules/core-rules.md]
         [--allowlist scripts/cr_citation_allowlist.txt] [--paths src tests]
         [--csv OUT.csv] [--strict-format] [--strict-todo] [--json]
Exit: 0 ok, 1 unmatched citations (and/or format errors with --strict-format), 2 usage/parse error.

Known-unresolved cites (TODO waiver):
  A cite we know is stale but can't renumber with confidence is marked with a
  comment line containing "TODO(cr-cite):" that names the stale number and lists
  candidate rules, e.g.
      // TODO(cr-cite): CR 337.1.c is pre-2026-10 numbering; candidates: CR 337.2, ...
      // Permanent resolution callback (CR 337.1.c)
  An unmatched cite is reported as "todo" (not a failure) only if the same
  number (same kind, CR or TR) is the FIRST cite on a TODO(cr-cite) line in the
  same file at most TODO_WINDOW lines above it (or on that line itself). Only
  that stale number is waived: the candidates listed after it are ordinary
  cites and must name real rules, and other unknown numbers near the TODO
  still fail. --strict-todo turns the waiver off.

Rule-number grammar learned from rules/core-rules.md (levels alternate):
  NNN  .D+  .[a-z]  .D+  .[a-z]        e.g. 103 / 103.3 / 103.3.a / 103.3.a.3 / 135.2.b.5.a / 170.10
A cite matches if it is a defined number or a proper prefix (parent) of one.
"""
import argparse, csv, json, os, re, sys
from collections import Counter

DEF_RE = re.compile(r'^\s*(?:[-*]\s+)?(?:#+\s+)?(\d{3}(?:\.\d+)?(?:\.[a-z])?(?:\.\d+)?(?:\.[a-z])?)\.?\s')
SRC_EXT = ('.cpp', '.h', '.hpp', '.cc', '.cxx', '.py', '.cmake', '.sh', '.txt', '.md', '.json')

NUM = r'\d{3}(?:\.[0-9]+|\.?[a-z](?![A-Za-z]))*'          # full number (also tolerates 103.3a / 355.a)
ANCHOR = re.compile(r'(?<![A-Za-z0-9_])(Tournament Rules?|TR|CRs?|(?<!Tournament )[Rr]ules?)\s*(?:§\s*)?(' + NUM + r')')
# continuation after a cite: separator then another cite token
SEP = re.compile(r'\s*(?P<sep>,\s*(?:and\s+|or\s+)?|;\s*(?:and\s+)?|\s+and\s+|\s+or\s+|\s*/\s*|\s*&\s*|\s*(?:-|–|—|->|→)\s*|\s+through\s+|\s+to\s+)(?:(?:CRs?|[Rr]ules?)\s*(?:§\s*)?)?')
FULL = re.compile(NUM)
REL = re.compile(r'(?:\.[0-9]+|\.?[a-z](?![A-Za-z]))+(?![A-Za-z0-9])')   # relative suffix like .4.a or b
TODO_MARK = 'TODO(cr-cite)'
TODO_WINDOW = 4
CSV_FIELDS = ['file', 'line', 'kind', 'raw', 'canon', 'status', 'fmt_ok', 'text']
EXIT_USAGE = 2   # usage / IO / parse error (distinct from 1 = findings)
TR_BEFORE = re.compile(r'(?:TR|Tournament Rules?|Tournament Rule)\s*$')

def parse_rules(path, minimum=500):
    defined = set()
    try:
        with open(path, encoding='utf-8') as f:
            for l in f:
                m = DEF_RE.match(l)
                if m: defined.add(m.group(1))
    except OSError as e:
        print(f'error: cannot read rules file {path}: {e}', file=sys.stderr)
        sys.exit(EXIT_USAGE)
    if len(defined) < minimum:
        print(f'parse error: only {len(defined)} rules parsed from {path} (expected at least {minimum})', file=sys.stderr)
        sys.exit(EXIT_USAGE)
    prefixes = set()
    for d in defined:
        parts = d.split('.')
        for i in range(1, len(parts)): prefixes.add('.'.join(parts[:i]))
    return defined, prefixes

def canon(tok):
    """Normalize '103.3a' / '103.3.A' / '355.a' -> '103.3.a' form; returns (canonical, was_canonical_format)."""
    raw = tok
    t = re.sub(r'(?<=\d)(?=[a-z])', '.', tok)           # 103.3a -> 103.3.a ; 103.3.1a -> 103.3.1.a
    t = re.sub(r'\.\.+', '.', t).rstrip('.')
    return t, (t == raw)

def split_rel(prev, rel):
    """Resolve '.4.a' or 'b' relative to prev cite (sibling at the level of the first element)."""
    rel_parts = [p for p in re.sub(r'(?<=\d)(?=[a-z])|(?<=[a-z])(?=\d)', '.', rel).strip('.').split('.') if p]
    pp = prev.split('.')
    first = rel_parts[0]
    want_letter = first.isalpha()
    # find deepest level of prev with same kind (letter/digit) as first
    idx = None
    for i in range(len(pp) - 1, 0, -1):
        if pp[i].isalpha() == want_letter: idx = i; break
    if idx is None: return None
    return '.'.join(pp[:idx] + rel_parts)

def extract(text_lines):
    """Yield (lineno, kind, raw, canonical, canonical_format_ok, rangeflag)."""
    n = len(text_lines)
    for i, line in enumerate(text_lines):
        nxt = ''
        if i + 1 < n:
            nxt = re.sub(r'^\s*(?://+!?|\*+|#+|/\*+)\s*', '', text_lines[i + 1])
        ext = line + ' ' + nxt
        for m in ANCHOR.finditer(line):
            kind = 'TR' if m.group(1).startswith(('Tournament', 'TR')) else ('CR' if m.group(1).startswith('CR') else 'rule')
            cites = [(m.group(2), False)]
            end = m.end(2)
            # follow continuations
            while True:
                s = SEP.match(ext, end)
                if not s: break
                p = s.end()
                sep = s.group('sep').strip()
                f = FULL.match(ext, p)
                if f and not re.match(r'\d{4}', ext[p:p+4]):
                    tok = f.group(0); end = f.end()
                    cites.append((tok, sep in ('-', '–', '—', 'through', 'to')))
                    continue
                if sep in ('/', '&', 'and', 'or', ',', '-', '–') or sep.startswith(('and','or')):
                    r = REL.match(ext, p)
                    if r and (sep == '/' or r.group(0).startswith('.') or (sep in ('-', '–') and r.group(0).isalpha())) and len(r.group(0)) <= 8:
                        cites.append(('~' + r.group(0), sep in ('-', '–'))); end = r.end(); continue
                break
            prev = None
            for tok, isrange in cites:
                if tok.startswith('~'):
                    c = split_rel(prev, tok[1:])
                    if c is None: continue
                    yield (i + 1, kind, tok[1:], c, True, isrange, m.start())
                    prev = c
                else:
                    c, ok = canon(tok)
                    yield (i + 1, kind, tok, c, ok, isrange, m.start())
                    prev = c

def load_allow(path):
    s = set()
    if path and os.path.exists(path):
        for l in open(path, encoding='utf-8'):
            l = l.split('#')[0].strip()
            if l: s.add(l)
    return s

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default='.')
    ap.add_argument('--rules', default='rules/core-rules.md')
    ap.add_argument('--tr-rules', default='rules/tournament-rules.md')
    ap.add_argument('--allowlist', default='scripts/cr_citation_allowlist.txt')
    ap.add_argument('--paths', nargs='*', default=['src', 'tests'])
    ap.add_argument('--csv'); ap.add_argument('--json', action='store_true')
    ap.add_argument('--strict-format', action='store_true')
    ap.add_argument('--strict-todo', action='store_true', help='fail on TODO(cr-cite)-waived cites too')
    a = ap.parse_args()
    root = a.root
    missing = [p for p in a.paths if not os.path.isdir(os.path.join(root, p))]
    if missing:
        print('error: --paths not a directory under ' + root + ': ' + ', '.join(missing), file=sys.stderr)
        return EXIT_USAGE
    defined, prefixes = parse_rules(os.path.join(root, a.rules))
    tr_def, tr_pre = parse_rules(os.path.join(root, a.tr_rules), 300)
    allow = load_allow(os.path.join(root, a.allowlist))
    rows = []; stats = Counter(); fmt_bad = []
    for p in a.paths:
        for dp, dn, fn in os.walk(os.path.join(root, p)):
            dn.sort()
            for f in sorted(fn):
                if not f.endswith(SRC_EXT): continue
                full = os.path.join(dp, f); rel = os.path.relpath(full, root)
                try: lines = open(full, encoding='utf-8', errors='replace').read().split('\n')
                except OSError: continue
                cites = list(extract(lines))
                # The stale number of each TODO(cr-cite) line (its first cite
                # after the marker): line number -> (kind, canonical number).
                # Candidates after it are not waived; they are validated.
                todo_at = {}
                for ln, kind, raw, c, fmt_ok, isrange, col in cites:
                    mark = lines[ln - 1].find(TODO_MARK)
                    if mark >= 0 and col >= mark and ln not in todo_at: todo_at[ln] = (kind, c)
                for ln, kind, raw, c, fmt_ok, isrange, col in cites:
                    ok = (c in tr_def or c in tr_pre) if kind == 'TR' else (c in defined or c in prefixes)
                    status = 'ok' if ok else ('allow' if (kind + ' ' + c) in allow or c in allow else 'UNMATCHED')
                    if status == 'UNMATCHED' and not a.strict_todo and any(
                            todo_at.get(t) == (kind, c) for t in range(ln - TODO_WINDOW, ln + 1)):
                        status = 'todo'
                    stats['total'] += 1; stats[status] += 1
                    rows.append(dict(file=rel, line=ln, kind=kind, raw=raw, canon=c, status=status, fmt_ok=fmt_ok,
                                     text=lines[ln - 1].strip()[:200]))
                    if not fmt_ok: fmt_bad.append(rows[-1])
    bad = [r for r in rows if r['status'] == 'UNMATCHED']
    if a.csv:
        with open(a.csv, 'w', newline='', encoding='utf-8') as fh:
            w = csv.DictWriter(fh, fieldnames=CSV_FIELDS); w.writeheader(); w.writerows(rows)
    if a.json:
        print(json.dumps(dict(stats=stats, unmatched=bad, format=fmt_bad), indent=1))
    else:
        for r in bad: print(f"{r['file']}:{r['line']}: unknown rule '{r['canon']}' (cited as '{r['raw']}'): {r['text'][:100]}")
        for r in fmt_bad: print(f"{r['file']}:{r['line']}: format: '{r['raw']}' -> '{r['canon']}'")
        print(f"citations={stats['total']} distinct={len({r['canon'] for r in rows})} ok={stats['ok']} allowlisted={stats['allow']} todo={stats['todo']} "
              f"unmatched={stats['UNMATCHED']} nonCanonicalFormat={len(fmt_bad)}  (rules defined={len(defined)})", file=sys.stderr)
    return 1 if bad or (a.strict_format and fmt_bad) else 0

if __name__ == '__main__':
    sys.exit(main())
