#!/usr/bin/env python3
"""Self-tests for scripts/check_cr_citations.py (ctest: cr_citations_selftest).

Each test builds a tiny tree in a temp dir with a synthetic rules file and runs
the checker as a subprocess, so exit codes are what CI sees.
"""
import atexit, os, shutil, subprocess, sys, tempfile, unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CHECKER = os.path.join(HERE, 'check_cr_citations.py')


def rules_text(n):
    # Rule 100..(100+n-1), each with sub-rules "N.1" and "N.1.a" -> 3 defs each.
    out = []
    for i in range(n):
        r = 100 + i
        out += [f'{r}. Heading', f'{r}.1. Sub rule', f'{r}.1.a. Detail']
    return '\n'.join(out) + '\n'


class Tree:
    def __init__(self, src='', rules_n=200, tr_n=120):
        self.root = tempfile.mkdtemp(prefix='crcite_')
        atexit.register(shutil.rmtree, self.root, ignore_errors=True)
        os.makedirs(os.path.join(self.root, 'rules'))
        os.makedirs(os.path.join(self.root, 'src'))
        os.makedirs(os.path.join(self.root, 'tests'))
        self.write('rules/core-rules.md', rules_text(rules_n))
        self.write('rules/tournament-rules.md', rules_text(tr_n))
        if src: self.write('src/a.cpp', src)

    def write(self, rel, text):
        with open(os.path.join(self.root, rel), 'w', encoding='utf-8') as f: f.write(text)

    def run(self, *args):
        return subprocess.run([sys.executable, CHECKER, '--root', self.root, *args],
                              capture_output=True, text=True)


class CheckerTests(unittest.TestCase):
    def test_clean_tree_exits_0(self):
        r = Tree('// CR 105.1\n').run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn('citations=1', r.stderr)

    def test_unknown_cite_exits_1(self):
        r = Tree('// CR 999.9\n').run()
        self.assertEqual(r.returncode, 1)
        self.assertIn('unknown rule', r.stdout)

    def test_missing_rules_file_exits_2(self):
        t = Tree('// CR 105.1\n')
        r = t.run('--rules', 'rules/nope.md')
        self.assertEqual(r.returncode, 2)
        self.assertNotIn('Traceback', r.stderr)

    def test_unparseable_rules_file_exits_2(self):
        t = Tree('// CR 105.1\n')
        t.write('rules/core-rules.md', 'not a rules file\n')
        r = t.run()
        self.assertEqual(r.returncode, 2)
        self.assertIn('parse error', r.stderr)

    def test_unparseable_tournament_rules_exits_2(self):
        t = Tree('// CR 105.1\n', tr_n=2)
        self.assertEqual(t.run().returncode, 2)

    def test_nonexistent_paths_dir_exits_2(self):
        r = Tree('// CR 999.9\n').run('--paths', 'src', 'srcc')
        self.assertEqual(r.returncode, 2)
        self.assertIn('srcc', r.stderr)

    def test_todo_waives_only_the_stale_number(self):
        r = Tree('// TODO(cr-cite): CR 999.9 is stale; candidates: CR 105.1\n'
                 '// CR 999.9\n').run()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn('todo=2', r.stderr)   # the stale cite on the TODO line and the one below

    def test_todo_does_not_waive_a_bad_candidate(self):
        r = Tree('// TODO(cr-cite): CR 999.9 is stale; candidates: CR 888.8\n'
                 '// CR 999.9\n').run()
        self.assertEqual(r.returncode, 1)
        self.assertIn("unknown rule '888.8'", r.stdout)
        self.assertNotIn("unknown rule '999.9'", r.stdout)

    def test_bad_candidate_does_not_waive_a_later_cite_of_itself(self):
        r = Tree('// TODO(cr-cite): CR 999.9 is stale; candidates: CR 888.8\n'
                 '// CR 888.8\n').run()
        self.assertEqual(r.returncode, 1)
        self.assertEqual(r.stdout.count("unknown rule '888.8'"), 2)

    def test_todo_window_is_bounded(self):
        r = Tree('// TODO(cr-cite): CR 999.9 is stale\n' + '\n' * 5 + '// CR 999.9\n').run()
        self.assertEqual(r.returncode, 1)

    def test_strict_todo_turns_waiver_off(self):
        r = Tree('// TODO(cr-cite): CR 999.9 is stale\n').run('--strict-todo')
        self.assertEqual(r.returncode, 1)

    def test_csv_with_zero_cites_writes_header_only(self):
        t = Tree('int main() {}\n')
        out = os.path.join(t.root, 'out.csv')
        r = t.run('--csv', out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertNotIn('Traceback', r.stderr)
        with open(out) as f: lines = f.read().splitlines()
        self.assertEqual(lines, ['file,line,kind,raw,canon,status,fmt_ok,text'])

    def test_csv_with_cites(self):
        t = Tree('// CR 105.1\n')
        out = os.path.join(t.root, 'out.csv')
        self.assertEqual(t.run('--csv', out).returncode, 0)
        with open(out) as f: self.assertEqual(len(f.read().splitlines()), 2)


if __name__ == '__main__':
    unittest.main()
