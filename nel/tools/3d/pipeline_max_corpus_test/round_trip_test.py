#!/usr/bin/env python3
"""Tests of round_trip.py: a round trip passes only with the exit code 0 and its summary line, on stub programs that end
without the line (exit 2, as for a file that is not an OLE file, or a crash) or exit 0 without it; each tier of a run
that fails; and every corpus script runs the round trip through round_trip.py.

  round_trip_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import glob
import os
import shutil
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import round_trip

# A stub program: prints the standard output and error and exits with the code its file name gives (stub_<code>.py,
# the output in stub_<code>.out beside it).
STUB = """import os, sys
here = os.path.dirname(os.path.abspath(__file__))
name = os.path.splitext(os.path.basename(__file__))[0]
sys.stdout.write(open(os.path.join(here, name + ".out")).read())
sys.stderr.write("stub " + name + "\\n")
sys.exit(int(name.split("_")[1]))
"""

OK_LINE = "OK x.max Scene:T1=ok,T2=ok DllDirectory:T1=ok,T2=ok\n"


class Stubs(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="round_trip_test_")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def stub(self, code, out, tag=""):
        name = "stub_%d%s" % (code, tag)
        with open(os.path.join(self.tmp, name + ".py"), "w") as f:
            f.write(STUB)
        with open(os.path.join(self.tmp, name + ".out"), "w") as f:
            f.write(out)
        return [sys.executable, "-I", os.path.join(self.tmp, name + ".py")]

    def run_stub(self, code, out, parse, tag=""):
        return round_trip.run(self.stub(code, out, tag), "x.max", parse, self.tmp)

    def test_a_run_that_ends_with_2_without_output_fails_both_tiers(self):
        for parse in (False, True):
            r = self.run_stub(2, "", parse)
            self.assertFalse(r.passed)
            self.assertEqual((r.t1, r.t2), (False, False if parse else None))
            self.assertIsNone(r.summary)

    def test_a_run_that_exits_0_without_the_line_fails_both_tiers(self):
        for parse in (False, True):
            r = self.run_stub(0, "some other mode\n", parse)
            self.assertFalse(r.passed)
            self.assertEqual((r.t1, r.t2), (False, False if parse else None))

    def test_a_run_that_exits_0_with_the_ok_line_passes(self):
        r = self.run_stub(0, OK_LINE, True)
        self.assertTrue(r.passed)
        self.assertEqual((r.t1, r.t2, r.summary), (True, True, OK_LINE.strip()))

    def test_an_ok_line_with_another_exit_code_fails_both_tiers(self):
        r = self.run_stub(3, OK_LINE, True)
        self.assertFalse(r.passed)
        self.assertEqual((r.t1, r.t2), (False, False))


class TiersTest(unittest.TestCase):
    def test_a_failed_run_fails_the_tiers_its_line_writes_fail(self):
        self.assertEqual(round_trip.tiers(1, "FAIL x.max Scene:T1=ok,T2=FAIL\n", True), (True, False))
        self.assertEqual(round_trip.tiers(1, "FAIL x.max Scene:T1=FAIL,T2=ok\n", True), (False, True))
        self.assertEqual(round_trip.tiers(1, "FAIL x.max Scene:T1=FAIL\n", False), (False, None))
        self.assertEqual(round_trip.tiers(1, b"FAIL x.max Scene:T1=FAIL,T2=FAIL\r\n", True), (False, False))

    def test_the_command_line(self):
        self.assertEqual(round_trip.command("t.exe", "x.max", True, "tmp"), ["t.exe", "--temp-dir", "tmp", "--parse", "x.max"])
        self.assertEqual(round_trip.command(["py", "t.py"], "x.max", False, "tmp"), ["py", "t.py", "--temp-dir", "tmp", "x.max"])


class ScriptsTest(unittest.TestCase):
    def test_every_script_runs_the_round_trip_through_round_trip_py(self):
        # (the T2 option is written in round_trip.py alone; a script that runs the round trip imports it)
        users = ("anim_corpus.py", "clod_corpus.py", "cmb_corpus.py", "ig_corpus.py", "ligo_ig_corpus.py",
                 "pacs_prim_corpus.py", "regen_corpus.py", "shape_corpus.py", "skel_corpus.py", "snowballs_corpus.py",
                 "swt_corpus.py", "veget_corpus.py", "zone_corpus.py")
        for path in glob.glob(os.path.join(HERE, "*.py")):
            name = os.path.basename(path)
            text = open(path, encoding="utf-8").read()
            if name not in ("round_trip.py", "round_trip_test.py"):
                self.assertNotIn('"--parse"', text, name)
            if name in users:
                self.assertIn("\nimport round_trip", text.replace("\r\n", "\n"), name)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
