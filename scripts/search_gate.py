#!/usr/bin/env python3
"""Search-strength gate: the current build's search (the candidate) against a
pinned baseline configuration, in a paired-seed match (docs/search-gate.md).

    python3 scripts/search_gate.py                         # the gate, config defaults
    python3 scripts/search_gate.py --candidate 'ismcts:sims=100,select=puct'
    python3 scripts/search_gate.py --pairs 20              # a quick look, not the gate

Reads configs/search_gate.json (baseline spec, default candidate spec, seed,
pairs, deck set with SHA-256 pins, reference score, margin), runs
build/search_strength in --pairs mode (each seed/deck pair played twice with
the agents swapped) and applies the rule:

    FAIL  when the upper bound of the paired 95% CI on the candidate's mean
          pair score is below reference - margin, where reference is the
          score the default search made against the baseline at the pinned
          commit (with --even: 0.5, plain non-inferiority to the baseline);
    PASS  otherwise.

Exit codes: 0 PASS, 1 FAIL, 2 error (bad config, a deck file that no longer
matches its pin, the tool failed, too many games ended in an engine error).
Everything on stdout is a function of the commit, the config and the flags;
the wall time goes to stderr.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_CONFIG = os.path.join(ROOT, 'configs', 'search_gate.json')
DEFAULT_BINARY = os.path.join(ROOT, 'build', 'search_strength')

GAMES_RE = re.compile(
    r'decided=(?P<decided>\d+) errors=(?P<errors>\d+) draws=(?P<draws>\d+) \| '
    r'A score (?P<score>[\d.]+)/(?P<n>\d+) = (?P<rate>[\d.]+) '
    r'\[(?P<lo>[\d.]+), (?P<hi>[\d.]+)\]')
PAIRS_RE = re.compile(
    r'^pairs: complete=(?P<complete>\d+) incomplete=(?P<incomplete>\d+) \(dropped\) \| '
    r'A pairs W-L-T (?P<won>\d+)-(?P<lost>\d+)-(?P<tied>\d+) \| '
    r'A pair score (?P<mean>[\d.]+), paired 95% CI \[(?P<lo>[\d.]+), (?P<hi>[\d.]+)\]',
    re.M)


class GateError(Exception):
    pass


def load_config(path):
    with open(path) as f:
        cfg = json.load(f)
    for key in ('baseline', 'candidate', 'seed', 'pairs', 'game_mode', 'margin',
                'max_incomplete_fraction', 'reference', 'decks'):
        if key not in cfg:
            raise GateError(f'{path}: missing "{key}"')
    if len(cfg['decks']) < 2:
        raise GateError(f'{path}: needs at least two decks')
    return cfg


def check_decks(cfg):
    """Deck paths relative to the checkout root; each must match its pin."""
    paths = []
    for d in cfg['decks']:
        p = os.path.join(ROOT, d['path'])
        if not os.path.isfile(p):
            raise GateError(f'deck {d["path"]} is missing')
        with open(p, 'rb') as f:
            actual = hashlib.sha256(f.read()).hexdigest()
        if actual != d['sha256']:
            raise GateError(f'deck {d["path"]} changed (sha256 {actual}, pinned '
                            f'{d["sha256"]}): re-pin it in the config on purpose')
        paths.append(d['path'])
    return paths


def parse_output(text):
    g = GAMES_RE.search(text)
    p = PAIRS_RE.search(text)
    if not g or not p:
        raise GateError('could not read the search_strength report:\n' + text)
    games = {k: float(v) for k, v in g.groupdict().items()}
    pairs = {k: float(v) for k, v in p.groupdict().items()}
    return games, pairs


def verdict(pairs, threshold, max_incomplete_fraction):
    """'PASS', 'FAIL' or 'ERROR' (with a reason) from the per-pair summary:
    FAIL when the paired CI's upper bound is below `threshold`."""
    complete, incomplete = int(pairs['complete']), int(pairs['incomplete'])
    total = complete + incomplete
    if complete < 2:
        return 'ERROR', 'fewer than two complete pairs'
    if total and incomplete / total > max_incomplete_fraction:
        return 'ERROR', (f'{incomplete} of {total} pairs dropped for an engine error '
                         f'(limit {max_incomplete_fraction:.0%})')
    if pairs['hi'] < threshold:
        return 'FAIL', (f'the candidate is significantly weaker: CI upper bound '
                        f'{pairs["hi"]:.3f} < {threshold:.3f}')
    shown = 'shown' if pairs['lo'] >= threshold else 'not shown at this game count'
    return 'PASS', (f'CI upper bound {pairs["hi"]:.3f} >= {threshold:.3f}; '
                    f'non-inferiority (lower bound >= {threshold:.3f}) {shown}')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--config', default=DEFAULT_CONFIG)
    ap.add_argument('--binary', default=DEFAULT_BINARY, help='search_strength binary')
    ap.add_argument('--candidate', help='candidate agent spec (default: the config\'s)')
    ap.add_argument('--pairs', type=int,
                    help='pairs to play (default: the config\'s; fewer is not the gate)')
    ap.add_argument('--even', action='store_true',
                    help='compare to 0.5 (no weaker than the baseline) instead of the '
                         'pinned reference score')
    ap.add_argument('--threads', type=int, default=2,
                    help='worker threads (runtime only; the result does not depend on it)')
    ap.add_argument('--raw', action='store_true', help='also print the search_strength report')
    ap.add_argument('--dry-run', action='store_true',
                    help='check the config and deck pins, print the command, play nothing')
    args = ap.parse_args(argv)

    try:
        cfg = load_config(args.config)
        decks = check_decks(cfg)
    except (GateError, OSError, ValueError) as e:
        print(f'search_gate: {e}', file=sys.stderr)
        return 2
    candidate = args.candidate or cfg['candidate']
    pairs = args.pairs if args.pairs is not None else cfg['pairs']
    if pairs < 2:
        print('search_gate: --pairs must be >= 2', file=sys.stderr)
        return 2
    cmd = [args.binary, '--a', candidate, '--b', cfg['baseline'],
           '--pairs', str(pairs), '--seed', str(cfg['seed']),
           '--threads', str(args.threads), '--game-mode', cfg['game_mode'],
           '--decks', ','.join(decks)]
    if args.dry_run:
        print(' '.join(cmd))
        return 0
    if not os.access(args.binary, os.X_OK):
        print(f'search_gate: no binary {args.binary} '
              '(cmake --build build --target search_strength)', file=sys.stderr)
        return 2

    env = dict(os.environ, RIFTBOUND_ROOT=ROOT)
    t0 = time.monotonic()
    run = subprocess.run(cmd, cwd=ROOT, env=env, capture_output=True, text=True)
    wall = time.monotonic() - t0
    if run.returncode != 0:
        print(f'search_gate: search_strength exited {run.returncode}\n{run.stderr}{run.stdout}',
              file=sys.stderr)
        return 2
    try:
        games, ps = parse_output(run.stdout)
    except GateError as e:
        print(f'search_gate: {e}', file=sys.stderr)
        return 2
    ref = cfg['reference']
    if args.even:
        bar, bar_name = 0.5, 'even (0.5)'
    else:
        bar = ref['score']
        bar_name = (f'reference {bar:.3f} ({ref["spec"]} v the baseline at {ref["commit"]}, '
                    f'{ref["pairs"]} pairs)')
    threshold = bar - cfg['margin']
    result, reason = verdict(ps, threshold, cfg['max_incomplete_fraction'])

    reduced = '' if pairs == cfg['pairs'] else f' (config: {cfg["pairs"]}; a reduced run is not the gate)'
    print(f'search gate: {os.path.relpath(args.config, ROOT)}')
    print(f'baseline:  {cfg["baseline"]}')
    print(f'candidate: {candidate}')
    print(f'seed {cfg["seed"]}, {len(decks)} pinned decks (sha256 ok), game mode '
          f'{cfg["game_mode"]}, pairs {pairs}{reduced} = {2 * pairs} games')
    print(f'games: decided {int(games["decided"])} errors {int(games["errors"])} '
          f'draws {int(games["draws"])} | candidate score {games["score"]:.1f}/{int(games["n"])} '
          f'= {games["rate"]:.3f}, Wilson 95% [{games["lo"]:.3f}, {games["hi"]:.3f}]')
    print(f'pairs: complete {int(ps["complete"])} incomplete {int(ps["incomplete"])} | '
          f'candidate W-L-T {int(ps["won"])}-{int(ps["lost"])}-{int(ps["tied"])} | '
          f'mean pair score {ps["mean"]:.3f}, paired 95% CI [{ps["lo"]:.3f}, {ps["hi"]:.3f}]')
    print(f'rule: FAIL if the paired CI upper bound < {bar_name} - margin {cfg["margin"]} '
          f'= {threshold:.3f}')
    print(f'verdict: {result} ({reason})')
    if args.raw:
        print(run.stdout, end='')
    print(f'search_gate: wall {wall:.0f}s on {args.threads} threads', file=sys.stderr)
    return {'PASS': 0, 'FAIL': 1}.get(result, 2)


if __name__ == '__main__':
    sys.exit(main())
