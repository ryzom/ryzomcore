#!/usr/bin/env python3
"""Tests of pacs_prim_corpus.py: the path the export of each file writes into the temporary folder, one of its own for
two files of one name in two ecosystems and for two runs at once.

  pacs_prim_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import pacs_prim_corpus


class ExportPathTest(unittest.TestCase):
    def test_two_files_of_one_name_in_two_ecosystems_write_two_paths(self):
        # (the corpus is stuff/<race>/decors/vegetations of four races, the files of each folder side by side in the pool)
        first = pacs_prim_corpus.export_path("tmp", 100, 3, os.path.join("stuff", "fyros", "decors", "vegetations", "fo_s1_bigroot.max"))
        second = pacs_prim_corpus.export_path("tmp", 100, 7, os.path.join("stuff", "jungle", "decors", "vegetations", "fo_s1_bigroot.max"))
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertTrue(first.endswith("fo_s1_bigroot.pacs_prim") and second.endswith("fo_s1_bigroot.pacs_prim"))

    def test_two_runs_write_two_paths(self):
        path = os.path.join("stuff", "fyros", "decors", "vegetations", "fo_s1_bigroot.max")
        self.assertNotEqual(pacs_prim_corpus.export_path("tmp", 100, 3, path), pacs_prim_corpus.export_path("tmp", 101, 3, path))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
