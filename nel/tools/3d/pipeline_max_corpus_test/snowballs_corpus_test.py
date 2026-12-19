#!/usr/bin/env python3
"""Tests of snowballs_corpus.py: the output folder of a run without --out, one of its own for two runs at once, and the
folder the shape export of each source writes into, one of its own for each source.

  snowballs_corpus_test.py

Needs no binaries, no snowballs sources and no reference. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import snowballs_corpus


class FoldersTest(unittest.TestCase):
    def test_two_runs_without_an_output_folder_write_into_two_folders(self):
        self.assertNotEqual(snowballs_corpus.default_out("tmp", 100), snowballs_corpus.default_out("tmp", 101))

    def test_each_source_exports_its_shapes_into_a_folder_of_its_own(self):
        first = snowballs_corpus.shape_folder("out", 3)
        second = snowballs_corpus.shape_folder("out", 4)
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertEqual(os.path.normcase(os.path.join("out", "shapes")), os.path.normcase(os.path.dirname(first)))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
