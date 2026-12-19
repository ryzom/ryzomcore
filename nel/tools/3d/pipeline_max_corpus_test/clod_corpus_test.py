#!/usr/bin/env python3
"""Tests of clod_corpus.py: the folder the export of each file writes into, one of its own for two files of one name.

  clod_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import clod_corpus


class ExportFolderTest(unittest.TestCase):
    def test_two_files_of_one_name_of_a_project_write_into_two_folders(self):
        first = clod_corpus.export_folder("out", "fauna", 3)
        second = clod_corpus.export_folder("out", "fauna", 4)
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))

    def test_the_folders_of_a_project_are_under_its_own(self):
        self.assertEqual(os.path.normcase(os.path.join("out", "fauna")), os.path.normcase(os.path.dirname(clod_corpus.export_folder("out", "fauna", 3))))
        self.assertEqual(os.path.normcase(os.path.join("out", "characters")),
                         os.path.normcase(os.path.dirname(clod_corpus.export_folder("out", "characters", 3))))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
