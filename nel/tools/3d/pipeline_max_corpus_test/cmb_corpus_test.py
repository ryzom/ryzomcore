#!/usr/bin/env python3
"""Tests of the report of the ligo tier of cmb_corpus.py: the counts, a line naming each .cmb that differs and the brick
that writes it, and one naming each brick whose export fails, with the last line of its error output, the collision
meshes it wrote compared as any; and of the order
of the bricks of cmb_corpus.py and ligo_ig_corpus.py, the order the ligo export reads them in, whose last writer of a
name several bricks write (an asset error) is the one whose copy a run of the export leaves in the reference; and of the
words of the compare of a collision mesh with its reference.

  cmb_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import cmb_corpus
import ligo_ig_corpus
import zone_corpus


def ligo_workspace(root, ecosystems):
    """A workspace whose ecosystems export their bricks, as the build's do, with a continent that takes those of the first."""
    for project, eco, land in [("ecosystems/" + e, e, "") for e in ecosystems] + [("continents/zz", ecosystems[0], "zz.land")]:
        folder = os.path.join(root, project)
        os.makedirs(folder)
        with open(os.path.join(folder, "directories.py"), "w") as f:
            f.write('LigoMaxSourceDirectory = "landscape/ligo/" + "%s" + "/max"\n' % eco)
        with open(os.path.join(folder, "process.py"), "w") as f:
            f.write('ProcessToComplete = [ "ligo" ]\nLigoExportLand = "%s"\nLigoExportOnePass = 0\n' % land)
    return root


def brick(eco, name, igs):
    return {"path": os.path.join("graphics", "landscape", "ligo", eco, "max", name), "eco": eco,
            "igs": [(ig, status, "the words" if status == "diff" else "", os.path.join("ref", ig)) for ig, status in igs]}


def cmb_bytes(vertices, faces):
    """A collision mesh: its vertices, and its faces, each (three vertices, its material)."""
    out = struct.pack("<I", len(vertices)) + b"".join(struct.pack("<fff", *v) for v in vertices)
    return out + struct.pack("<I", len(faces)) + b"".join(struct.pack("<III", *f[:3]) + b"\1\1\1" + struct.pack("<ii", 0, f[3]) for f in faces)


class LigoReportTest(unittest.TestCase):
    def test_a_cmb_that_differs_is_named_with_its_brick(self):
        counts, lines, found = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-foret-18_village_a.max", [("ma_serre.cmb", "diff"), ("ma_hutte.cmb", "match")]),
            brick("desert", "zonematerial-converted-brandon.max", [("fy_fort.cmb", "close"), ("fy_tour.cmb", "noref")]),
        ])
        self.assertEqual({"match": 1, "close": 1, "diff": 1, "noref": 1, "exportfail": 0}, counts)
        self.assertEqual(["    LIGO DIFF jungle/ma_serre.cmb (zonematerial-foret-18_village_a.max): the words"], lines)
        self.assertEqual({("ecosystems/jungle", "ma_serre.cmb"): "the words"}, found)

    def test_a_cmb_two_bricks_write_is_counted_once_as_the_last_writes_it(self):
        counts, lines, found = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-a-1.max", [("shared.cmb", "match")]),
            brick("jungle", "zonematerial-a-2.max", [("shared.cmb", "diff")]),
        ])
        self.assertEqual(1, counts["diff"])
        self.assertEqual(0, counts["match"])
        self.assertEqual(["    LIGO DIFF jungle/shared.cmb (zonematerial-a-2.max): the words"], lines)

    def test_a_cmb_of_one_name_in_two_ecosystems_is_two_files(self):
        counts, lines, found = cmb_corpus.ligo_report([
            brick("jungle", "zonematerial-a-1.max", [("shared.cmb", "diff")]),
            brick("desert", "zonematerial-b-1.max", [("shared.cmb", "match")]),
        ])
        self.assertEqual(1, counts["diff"])
        self.assertEqual(1, counts["match"])


class LigoOrderTest(unittest.TestCase):
    def test_the_bricks_are_in_the_order_the_export_reads_them(self):
        # getFiles lists an NTFS folder by the names in upper case: an underscore (0x5f) comes after the capitals there,
        # where in code point order it comes before the small letters; the dot comes before the underscore in both. The
        # script goes over the files for the materials, then for the transitions, then for the specials
        names = ["zonematerial-jungle-2_goo.max", "zonematerial-jungle-2.max", "zonematerial-a_b-c.max", "zonematerial-ab-c.max",
                 "zonespecial-a.max", "zonetransition-a-b-c.max"]
        with tempfile.TemporaryDirectory() as graphics:
            folder = os.path.join(graphics, "landscape", "ligo", "jungle", "max")
            os.makedirs(folder)
            for name in names:
                with open(os.path.join(folder, name), "wb") as f:
                    f.write(zone_corpus.OLE_MAGIC)
            expected = ["zonematerial-ab-c.max", "zonematerial-a_b-c.max", "zonematerial-jungle-2.max",
                        "zonematerial-jungle-2_goo.max", "zonetransition-a-b-c.max", "zonespecial-a.max"]
            ws = ligo_workspace(os.path.join(graphics, "ws"), ["jungle"])
            self.assertEqual(expected, [os.path.basename(p) for _, p in zone_corpus.ligo_bricks(graphics, ws)])

    def test_the_bricks_are_the_files_named_as_the_export_takes_a_brick(self):
        # (LIGONAME::brickOf: the first part in any letter case, three, four or two parts; an OLE file)
        with tempfile.TemporaryDirectory() as graphics:
            folder = os.path.join(graphics, "landscape", "ligo", "desert", "max")
            os.makedirs(folder)
            for name, data in (("zonematerial-a-b.max", zone_corpus.OLE_MAGIC), ("zonetransition-a-b-c.max", zone_corpus.OLE_MAGIC),
                               ("zonespecial-a.max", zone_corpus.OLE_MAGIC), ("ZoneMaterial-g-h.MAX", zone_corpus.OLE_MAGIC),
                               ("zonematerial-a-b-c.max", zone_corpus.OLE_MAGIC), ("zonespecial-a-b.max", zone_corpus.OLE_MAGIC),
                               ("zonematerial-c-d.max", b"version https://git-lfs"), ("zonematerial-e-f.txt", zone_corpus.OLE_MAGIC)):
                with open(os.path.join(folder, name), "wb") as f:
                    f.write(data)
            ws = ligo_workspace(os.path.join(graphics, "ws"), ["desert"])
            self.assertEqual([("desert", "zonematerial-a-b.max"), ("desert", "ZoneMaterial-g-h.MAX"),
                              ("desert", "zonetransition-a-b-c.max"), ("desert", "zonespecial-a.max")],
                             [(eco, os.path.basename(p)) for eco, p in zone_corpus.ligo_bricks(graphics, ws)])
            # the pointer git-lfs left in the place of a brick is no brick of the corpus and is known as one
            self.assertEqual(["zonematerial-c-d.max"],
                             sorted(set(os.path.basename(p) for eco, p in zone_corpus.brick_files(graphics, ws))
                                    - set(os.path.basename(p) for eco, p in zone_corpus.ligo_bricks(graphics, ws))))
        self.assertTrue(zone_corpus.is_ligo_brick("C:\\g\\landscape\\ligo\\jungle\\max\\zonematerial-a-b.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/zonetransition-a-b-c.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/ZoneMaterial-a-b.max"))
        self.assertTrue(zone_corpus.is_ligo_brick("g/zonematerial--a-b-.max"))
        self.assertFalse(zone_corpus.is_ligo_brick("g/zonematerial-a.max"))

    def test_the_ecosystems_are_those_the_workspace_exports(self):
        # (each ecosystem once: a continent that names its land takes the bricks of its ecosystem and exports none)
        with tempfile.TemporaryDirectory() as graphics:
            for eco in ("fifth", "jungle"):
                folder = os.path.join(graphics, "landscape", "ligo", eco, "max")
                os.makedirs(folder)
                with open(os.path.join(folder, "zonematerial-a-b.max"), "wb") as f:
                    f.write(zone_corpus.OLE_MAGIC)
            ws = ligo_workspace(os.path.join(graphics, "ws"), ["fifth", "jungle"])
            self.assertEqual(["fifth", "jungle"], [eco for eco, p in zone_corpus.ligo_bricks(graphics, ws)])

    def test_the_zones_of_a_brick_are_named_as_the_export_names_them(self):
        # by the words the brick is taken by: the first in any letter case, an empty one dropped
        self.assertEqual(["g-h"], zone_corpus.brick_names("g/ZoneMaterial-g-h.max"))
        self.assertEqual(["a-b"], zone_corpus.brick_names("g/zonematerial--a-b-.max"))
        self.assertEqual(["a"], zone_corpus.brick_names("g/zonespecial-a.max"))
        self.assertEqual(["A-b-c-%d" % z for z in range(9)], zone_corpus.brick_names("g/zonetransition-A-b-c.max"))

    def test_of_a_group_two_bricks_write_the_last_ones_copy_is_compared(self):
        last = ligo_ig_corpus.last_writers([("jungle", ["jungle-2.ig", "a.ig"]), ("jungle", ["jungle-2.ig"]),
                                            ("desert", ["a.ig"])])
        self.assertEqual({("jungle", "jungle-2.ig"): 1, ("jungle", "a.ig"): 0, ("desert", "a.ig"): 2}, last)

    def test_a_brick_whose_export_fails_is_named_with_its_last_error_line(self):
        path = os.path.join("graphics", "landscape", "ligo", "jungle", "max", "zonematerial-foret-mz_ilot_butte_new.max")
        counts, lines, found = cmb_corpus.ligo_report([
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
        counts, lines, found = cmb_corpus.ligo_report([
            failing,
            brick("jungle", "zonematerial-a-1.max", [("ma_hutte.cmb", "close")]),
        ])
        self.assertEqual({"match": 0, "close": 1, "diff": 1, "noref": 0, "exportfail": 1}, counts)
        self.assertEqual(["    LIGO EXPORT FAIL %s: ERROR: a Boolean object is not built" % failing["path"],
                          "    LIGO DIFF jungle/ma_serre.cmb (zonematerial-foret-mz_ilot_butte_new.max): the words"], lines)

    def test_what_the_instance_group_compare_says_is_taken_by_its_lines(self):
        self.assertEqual(("DIFF one", "DIFF two"), ligo_ig_corpus.compared_lines("DIFF one\r\n\r\n  DIFF two\n"))


class CompareTest(unittest.TestCase):
    VERTICES = [(0.0, 0.0, 0.0), (10.0, 0.0, 0.0), (0.0, 10.0, 0.0), (0.0, 0.0, 10.0)]
    FACES = [(0, 1, 2, 0), (0, 1, 3, 0)]

    def compare(self, vertices, faces):
        with tempfile.TemporaryDirectory() as folder:
            paths = [os.path.join(folder, n) for n in ("ours.cmb", "ref.cmb")]
            for path, data in zip(paths, (cmb_bytes(vertices, faces), cmb_bytes(self.VERTICES, self.FACES))):
                with open(path, "wb") as f:
                    f.write(data)
            return cmb_corpus.compare_cmb(*paths)

    def test_the_words_say_what_differs(self):
        self.assertEqual(("match", ""), self.compare(self.VERTICES, self.FACES))
        self.assertEqual(("close", ""), self.compare(self.VERTICES[:3] + [(0.0, 0.0, 10.000001)], self.FACES))
        self.assertEqual(("diff", "3 vertices and 1 faces, the reference 4 and 2"), self.compare(self.VERTICES[:3], self.FACES[:1]))
        self.assertEqual(("diff", "1 of 2 faces differ"), self.compare(self.VERTICES, [(0, 1, 2, 0), (0, 1, 3, 7)]))
        self.assertEqual(("diff", "1 of 4 vertices differ, by up to 0.5"), self.compare(self.VERTICES[:3] + [(0.0, 0.0, 10.5)], self.FACES))
        self.assertEqual("diff", self.compare(self.VERTICES[:3] + [(0.0, 0.0, float("nan"))], self.FACES)[0])

    def test_a_file_without_a_reference_is_one(self):
        self.assertEqual(("noref", ""), cmb_corpus.compare_cmb(__file__, os.path.join(HERE, "no.cmb")))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
