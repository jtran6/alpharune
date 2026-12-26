#!/usr/bin/env python3
"""Self-tests for scripts/search_gate.py (ctest: search_gate_selftest): the
pass/fail rule, the report parser, and the committed config's deck pins."""
import os, subprocess, sys, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import search_gate  # noqa: E402

REPORT = (
    'A=ismcts:sims=100 B=ismcts:sims=100,select=uct pairs=3 decided=6 errors=0 draws=0 | '
    'A score 2.0/6 = 0.333 [0.097, 0.700] | A as seat 1 0.333 (n=3), A going first 0.500 '
    '(n=2), A going second 0.250 (n=4) | µs/sim A 10.0 B 11.0 | wall 3s\n'
    'pairs: complete=3 incomplete=0 (dropped) | A pairs W-L-T 0-2-1 | A pair score 0.333, '
    'paired 95% CI [0.007, 0.660], delta vs 0.5 -0.167 | Wilson on pairs won [0.061, 0.792]\n')


def pairs(lo, hi, complete=100, incomplete=0):
    return {'complete': complete, 'incomplete': incomplete, 'lo': lo, 'hi': hi,
            'mean': (lo + hi) / 2}


class Rule(unittest.TestCase):
    def test_fails_only_when_the_upper_bound_is_below_the_threshold(self):
        self.assertEqual(search_gate.verdict(pairs(0.30, 0.479), 0.48, 0.05)[0], 'FAIL')
        self.assertEqual(search_gate.verdict(pairs(0.30, 0.480), 0.48, 0.05)[0], 'PASS')
        self.assertEqual(search_gate.verdict(pairs(0.45, 0.55), 0.48, 0.05)[0], 'PASS')

    def test_pass_says_whether_non_inferiority_was_shown(self):
        self.assertIn('not shown', search_gate.verdict(pairs(0.45, 0.55), 0.48, 0.05)[1])
        self.assertIn(') shown', search_gate.verdict(pairs(0.49, 0.60), 0.48, 0.05)[1])

    def test_too_many_dropped_pairs_is_an_error_not_a_verdict(self):
        self.assertEqual(search_gate.verdict(pairs(0.4, 0.6, 94, 6), 0.48, 0.05)[0], 'ERROR')
        self.assertEqual(search_gate.verdict(pairs(0.4, 0.6, 95, 5), 0.48, 0.05)[0], 'PASS')
        self.assertEqual(search_gate.verdict(pairs(0.0, 1.0, 1, 0), 0.48, 0.05)[0], 'ERROR')


class Parse(unittest.TestCase):
    def test_reads_the_game_and_pair_lines(self):
        games, ps = search_gate.parse_output(REPORT)
        self.assertEqual(games['decided'], 6)
        self.assertAlmostEqual(games['lo'], 0.097)
        self.assertEqual((ps['won'], ps['lost'], ps['tied']), (0, 2, 1))
        self.assertAlmostEqual(ps['hi'], 0.660)

    def test_an_unreadable_report_is_an_error(self):
        with self.assertRaises(search_gate.GateError):
            search_gate.parse_output('nothing here\n')


class Config(unittest.TestCase):
    def test_the_committed_config_and_its_deck_pins_are_valid(self):
        r = subprocess.run([sys.executable, os.path.join(HERE, 'search_gate.py'), '--dry-run'],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('--pairs', r.stdout)


if __name__ == '__main__':
    unittest.main()
