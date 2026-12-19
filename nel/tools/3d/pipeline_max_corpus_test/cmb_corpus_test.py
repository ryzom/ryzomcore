#!/usr/bin/env python3
"""Tests of the report of the ligo tier of cmb_corpus.py: the counts, a line naming each .cmb that differs and the brick
that writes it, and one naming each brick whose export fails, with the last line of its error output, the collision
meshes it wrote compared as any; and of the order
of the bricks of cmb_corpus.py and ligo_ig_corpus.py, the order the ligo export reads them in, whose last writer of a
name several bricks write (an asset error) is the one whose copy a run of the export leaves in the reference; and of what
a tier of the gate counts past its budget, the files whose export fails with the collision meshes that differ.

  cmb_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import cmb_corpus
import ligo_ig_corpus
import zone_corpus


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

    def test_a_cmb_two_bricks_write_is_counted_once_as_the_last_writes_it(self):
        counts, lines = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-a-1.max", [("shared.cmb", "match")]),
            brick("jungle", "zonematerial-a-2.max", [("shared.cmb", "diff")]),
        ])
        self.assertEqual(1, counts["diff"])
        self.assertEqual(0, counts["match"])
        self.assertEqual(["    LIGO DIFF jungle/shared.cmb (zonematerial-a-2.max)"], lines)

    def test_a_cmb_of_one_name_in_two_ecosystems_is_two_files(self):
        counts, lines = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-a-1.max", [("shared.cmb", "diff")]),
            brick("desert", "zonematerial-b-1.max", [("shared.cmb", "match")]),
        ])
        self.assertEqual(1, counts["diff"])
        self.assertEqual(1, counts["match"])


class LigoOrderTest(unittest.TestCase):
    def test_the_bricks_are_in_the_order_the_export_reads_them(self):
        # getFiles lists an NTFS folder by the names in upper case: an underscore (0x5f) comes after the capitals there,
        # where in code point order it comes before the small letters; the dot comes before the underscore in both
        names = ["zonematerial-jungle-2_goo.max", "zonematerial-jungle-2.max", "zonematerial-a_b-c.max", "zonematerial-ab-c.max"]
        with tempfile.TemporaryDirectory() as graphics:
            folder = os.path.join(graphics, "landscape", "ligo", "jungle", "max")
            os.makedirs(folder)
            for name in names:
                with open(os.path.join(folder, name), "wb") as f:
                    f.write(zone_corpus.OLE_MAGIC)
            expected = ["zonematerial-ab-c.max", "zonematerial-a_b-c.max", "zonematerial-jungle-2.max",
                        "zonematerial-jungle-2_goo.max"]
            self.assertEqual(expected, [os.path.basename(p) for _, p in zone_corpus.ligo_bricks(graphics)])

    def test_the_bricks_are_the_files_named_as_the_export_takes_a_brick(self):
        # (LIGONAME::brickOf: the first part in any letter case, three, four or two parts; an OLE file)
        with tempfile.TemporaryDirectory() as graphics:
            folder = os.path.join(graphics, "landscape", "ligo", "desert", "max")
            os.makedirs(folder)
            for name, data in (("zonematerial-a-b.max", zone_corpus.OLE_MAGIC), ("zonetransition-a-b-c.max", zone_corpus.OLE_MAGIC),
                               ("zonespecial-a.max", zone_corpus.OLE_MAGIC), ("ZoneMaterial-g-h.max", zone_corpus.OLE_MAGIC),
                               ("zonematerial-a-b-c.max", zone_corpus.OLE_MAGIC), ("zonespecial-a-b.max", zone_corpus.OLE_MAGIC),
                               ("zonematerial-c-d.max", b"version https://git-lfs"), ("zonematerial-e-f.txt", zone_corpus.OLE_MAGIC)):
                with open(os.path.join(folder, name), "wb") as f:
                    f.write(data)
            self.assertEqual([("desert", "zonematerial-a-b.max"), ("desert", "ZoneMaterial-g-h.max"),
                              ("desert", "zonespecial-a.max"), ("desert", "zonetransition-a-b-c.max")],
                             [(eco, os.path.basename(p)) for eco, p in zone_corpus.ligo_bricks(graphics)])
        self.assertTrue(zone_corpus.is_ligo_brick("C:\\g\\landscape\\ligo\\jungle\\max\\zonematerial-a-b.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/zonetransition-a-b-c.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/ZoneMaterial-a-b.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/zonematerial--a-b-.max"))
        self.assertFalse(zone_corpus.is_ligo_brick("g/zonematerial-a.max"))

    def test_of_a_group_two_bricks_write_the_last_ones_copy_is_compared(self):
        last = ligo_ig_corpus.last_writers([("jungle", ["jungle-2.ig", "a.ig"]), ("jungle", ["jungle-2.ig"]),
                                            ("desert", ["a.ig"])])
        self.assertEqual({("jungle", "jungle-2.ig"): 1, ("jungle", "a.ig"): 0, ("desert", "a.ig"): 2}, last)

    def test_a_brick_whose_export_fails_is_named_with_its_last_error_line(self):
        path = os.path.join("graphics", "landscape", "ligo", "jungle", "max", "zonematerial-foret-mz_ilot_butte_new.max")
        counts, lines = cmb_corpus.ligo_report([
            {"path": path, "eco": "jungle", "exportfail": "WARNING: something\nERROR: a Boolean object is not built\n"},
            {"path": path, "eco": "jungle", "exportfail": ""},
        ])
        self.assertEqual(2, counts["exportfail"])
        self.assertEqual(["    LIGO EXPORT FAIL %s: ERROR: a Boolean object is not built" % path,
                          "    LIGO EXPORT FAIL %s: (no error output)" % path], lines)

    def test_the_groups_a_failing_brick_writes_are_compared_and_its_failure_counted_apart(self):
        # the export of a brick that fails on one group writes the collision meshes of the others (exit code 1)
        failing = brick("jungle", "zonematerial-foret-mz_ilot_butte_new.max", [("ma_hutte.cmb", "match"), ("ma_serre.cmb", "diff")])
        failing["exportfail"] = "ERROR: a Boolean object is not built\n"
        counts, lines = cmb_corpus.ligo_report([
            failing,
            brick("jungle", "zonematerial-a-1.max", [("ma_hutte.cmb", "close")]),
        ])
        self.assertEqual({"match": 0, "close": 1, "diff": 1, "noref": 0, "exportfail": 1}, counts)
        self.assertEqual(["    LIGO EXPORT FAIL %s: ERROR: a Boolean object is not built" % failing["path"],
                          "    LIGO DIFF jungle/ma_serre.cmb (zonematerial-foret-mz_ilot_butte_new.max)"], lines)


class GateTest(unittest.TestCase):
    def test_a_file_whose_export_fails_counts_against_the_budget_of_its_tier(self):
        # the direct tier with a budget of 0: one file whose export fails and no collision mesh that differs
        self.assertEqual(1, cmb_corpus.over_budget(0, 1, cmb_corpus.DIRECT_DIFF_BUDGET))
        self.assertEqual(0, cmb_corpus.over_budget(0, 0, cmb_corpus.DIRECT_DIFF_BUDGET))
        # within a budget, as the ligo tier
        self.assertEqual(0, cmb_corpus.over_budget(2, 2, 4))
        self.assertEqual(1, cmb_corpus.over_budget(3, 2, 4))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
