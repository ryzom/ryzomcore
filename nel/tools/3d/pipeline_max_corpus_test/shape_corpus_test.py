#!/usr/bin/env python3
"""Tests of shape_corpus.py: the folders each file exports into and what is read of them; the outputs of a name several
files of a project write, an asset error, and which of their copies is compared (the first file's shape, the last
file's material animation, as a run of the shape process leaves them in the reference); and the MRM shapes whose
collapse alone differs, which --mrm-collapse counts apart and exactly.

  shape_corpus_test.py

Builds its folders in the system's temporary folder; needs no binaries and no asset checkout. Exit 0 when every case
holds, 1 otherwise.
"""

import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import same_name
import shape_corpus


def touch(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(b"x")


class ExportFoldersTest(unittest.TestCase):
    def test_each_file_of_a_project_has_folders_of_its_own(self):
        out = os.path.join("out")
        first = shape_corpus.export_folders(out, "continents/fyros", 3)
        second = shape_corpus.export_folders(out, "continents/fyros", 4)
        self.assertEqual(3, len(set(first)))
        self.assertFalse(set(first) & set(second))

    def test_what_a_file_wrote_is_what_its_folders_hold(self):
        with tempfile.TemporaryDirectory() as out:
            outdir, coarsedir, animdir = shape_corpus.export_folders(out, "common/objects", 0)
            touch(os.path.join(outdir, "b.shape"))
            touch(os.path.join(outdir, "a.shape"))
            touch(os.path.join(outdir, "a.tga"))
            touch(os.path.join(coarsedir, "c.shape"))
            touch(os.path.join(animdir, "Node.anim"))
            # (another file's export, which ran beside it)
            other = shape_corpus.export_folders(out, "common/objects", 1)
            touch(os.path.join(other[0], "z.shape"))
            shapes, anims = shape_corpus.written_outputs(outdir, coarsedir, animdir)
            self.assertEqual([("a.shape", os.path.join(outdir, "a.shape"), False), ("b.shape", os.path.join(outdir, "b.shape"), False),
                              ("c.shape", os.path.join(coarsedir, "c.shape"), True)], shapes)
            self.assertEqual([("Node.anim", os.path.join(animdir, "Node.anim"))], anims)


class KeptOutputsTest(unittest.TestCase):
    RESULTS = [
        {"proj": "common/objects", "path": "a.max", "t3new": [("Same.shape", "f0/same.shape", False), ("one.shape", "f0/one.shape", False)],
         "animnew": [("same.anim", "f0/same.anim")]},
        {"proj": "common/objects", "path": "b.max", "t3new": [("same.shape", "f1/same.shape", False)],
         "animnew": [("same.anim", "f1/same.anim")]},
        # another project writes its own folder of the reference
        {"proj": "common/sfx", "path": "c.max", "t3new": [("same.shape", "f2/same.shape", True)], "animnew": []},
    ]

    def test_of_a_shape_two_files_of_a_project_write_the_first_files_copy_is_compared(self):
        shapes, anims, written, compared = shape_corpus.kept_outputs(self.RESULTS)
        self.assertEqual({("same.shape", False): "f0/same.shape", ("one.shape", False): "f0/one.shape"}, shapes["common/objects"])
        self.assertEqual({("same.shape", True): "f2/same.shape"}, shapes["common/sfx"])
        self.assertEqual("a.max", compared[("shape", "common/objects", "same.shape")])
        # of the animation the last file's: the export script writes it over the others
        self.assertEqual({"same.anim": "f1/same.anim"}, anims["common/objects"])
        self.assertEqual("b.max", compared[("shape_anim", "common/objects", "same.anim")])

    def test_every_output_is_written_with_its_file_and_those_of_one_name_are_the_asset_errors(self):
        shapes, anims, written, compared = shape_corpus.kept_outputs(self.RESULTS)
        self.assertEqual([("shape", "common/objects", "Same.shape", "a.max"), ("shape", "common/objects", "one.shape", "a.max"),
                          ("shape_anim", "common/objects", "same.anim", "a.max"), ("shape", "common/objects", "same.shape", "b.max"),
                          ("shape_anim", "common/objects", "same.anim", "b.max"), ("shape_coarse", "common/sfx", "same.shape", "c.max")],
                         written)
        self.assertEqual([("shape", "common/objects", "Same.shape", ["a.max", "b.max"]),
                          ("shape_anim", "common/objects", "same.anim", ["a.max", "b.max"])], same_name.find(written))

    def test_a_shape_with_a_coarse_mesh_and_one_without_of_one_name_are_both_written(self):
        # (the date test of the script is of the file of the shape, and the two go into two folders)
        shapes, anims, written, compared = shape_corpus.kept_outputs([
            {"proj": "common/objects", "path": "a.max", "t3new": [("x.shape", "f0/x.shape", True)]},
            {"proj": "common/objects", "path": "b.max", "t3new": [("x.shape", "f1/x.shape", False)]},
        ])
        self.assertEqual({("x.shape", True): "f0/x.shape", ("x.shape", False): "f1/x.shape"}, shapes["common/objects"])
        self.assertEqual([], same_name.find(written))

    def test_the_results_of_a_file_without_outputs_are_no_writer(self):
        shapes, anims, written, compared = shape_corpus.kept_outputs([
            {"proj": "common/objects", "path": "a.max"},
            {"proj": "common/objects", "path": "b.max", "t3new": [("x.shape", "f1/x.shape", False)]}])
        self.assertEqual({("x.shape", False): "f1/x.shape"}, shapes["common/objects"])
        self.assertEqual([("shape", "common/objects", "x.shape", "b.max")], written)


class MrmCollapseTest(unittest.TestCase):
    def test_the_collapse_alone_is_the_class_line_of_the_compare_mode(self):
        self.assertTrue(shape_corpus.collapse_alone("DIFF size 1 vs 2\nFINEST EQUAL, COLLAPSE DIFFERS: geomorphs\nVERDICT DIFF\n"))
        self.assertFalse(shape_corpus.collapse_alone("FINEST DIFFERS: normals only (1 of 2 vertices)\nVERDICT DIFF\n"))
        self.assertFalse(shape_corpus.collapse_alone("FINEST EQUAL, OTHER FIELDS DIFFER\nVERDICT DIFF\n"))
        self.assertFalse(shape_corpus.collapse_alone("VB: 3 vs 4 verts\nVERDICT DIFF\n"))

    def test_without_a_count_given_the_collapse_is_charged(self):
        self.assertEqual((20, None), shape_corpus.charged_shapes(10, 6, 4, 5, None))

    def test_with_a_count_given_the_collapse_is_counted_apart_and_exactly(self):
        self.assertEqual((15, None), shape_corpus.charged_shapes(10, 6, 4, 5, 5))
        charged, error = shape_corpus.charged_shapes(10, 6, 4, 4, 5)
        self.assertEqual(16, charged)
        self.assertEqual("4 MRM shapes whose collapse alone differs, 5 expected", error)
        self.assertIsNotNone(shape_corpus.charged_shapes(10, 6, 4, 6, 5)[1])


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
