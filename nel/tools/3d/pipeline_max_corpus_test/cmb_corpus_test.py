#!/usr/bin/env python3
"""Tests of the report of the ligo tier of cmb_corpus.py: the counts, a line naming each .cmb that differs and the brick
that writes it, and one naming each brick whose export fails, with the last line of its error output.

  cmb_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import cmb_corpus


def brick(eco, name, igs):
    return {"path": os.path.join("graphics", "landscape", "ligo", eco, "max", name), "eco": eco, "igs": igs}


class LigoReportTest(unittest.TestCase):
    def test_a_cmb_that_differs_is_named_with_its_brick(self):
        counts, lines = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-foret-18_village_a.max", [("ma_serre.cmb", "diff"), ("ma_hutte.cmb", "match")]),
            brick("desert", "zonematerial-converted-brandon.max", [("fy_fort.cmb", "close"), ("fy_tour.cmb", "noref")]),
        ])
        self.assertEqual({"match": 1, "close": 1, "diff": 1, "noref": 1, "exportfail": 0}, counts)
        self.assertEqual(["    LIGO DIFF jungle/ma_serre.cmb (zonematerial-foret-18_village_a.max)"], lines)

    def test_a_cmb_two_bricks_write_is_counted_and_named_once(self):
        counts, lines = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-a-1.max", [("shared.cmb", "diff")]),
            brick("jungle", "zonematerial-a-2.max", [("shared.cmb", "match")]),
        ])
        self.assertEqual(1, counts["diff"])
        self.assertEqual(0, counts["match"])
        self.assertEqual(["    LIGO DIFF jungle/shared.cmb (zonematerial-a-1.max)"], lines)

    def test_a_brick_whose_export_fails_is_named_with_its_last_error_line(self):
        path = os.path.join("graphics", "landscape", "ligo", "jungle", "max", "zonematerial-foret-mz_ilot_butte_new.max")
        counts, lines = cmb_corpus.ligo_report([
            {"path": path, "eco": "jungle", "exportfail": "WARNING: something\nERROR: a Boolean object is not built\n"},
            {"path": path, "eco": "jungle", "exportfail": ""},
        ])
        self.assertEqual(2, counts["exportfail"])
        self.assertEqual(["    LIGO EXPORT FAIL %s: ERROR: a Boolean object is not built" % path,
                          "    LIGO EXPORT FAIL %s: (no error output)" % path], lines)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
