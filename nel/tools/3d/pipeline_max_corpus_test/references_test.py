#!/usr/bin/env python3
"""Tests of references.py: the reference files no output was compared with, the differences a gate knows by the output and
by the words of the compare, and the floors.

  references_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import references

LINES = ("DIFF instance 1 'one': Clusters(3 vs 2 entries)", "DIFF instance 2 'two': Clusters(3 vs 1 entries)")


class NotProducedTest(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory(prefix="references_test_[1]_")  # (a folder name is no pattern)
        self.ref = self._dir.name
        for rel in ("common/a/igs/One.ig", "common/a/igs/two.ig", "common/a/igs/two.tag", "continents/b/igs/three.IG", "continents/b/other/four.ig"):
            path = os.path.join(self.ref, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w").close()

    def tearDown(self):
        self._dir.cleanup()

    def test_the_files_of_the_folders_of_every_project(self):
        self.assertEqual(["common/a/igs/One.ig", "common/a/igs/two.ig", "continents/b/igs/three.IG"],
                         list(references.reference_files(self.ref, [("*/*/igs", ".ig")]).values()))
        # the folder of the reference itself, for a gate that is told it
        self.assertEqual(["One.ig", "two.ig"],
                         list(references.reference_files(os.path.join(self.ref, "common", "a", "igs"), [(".", ".ig")]).values()))
        self.assertEqual({}, references.reference_files(self.ref, [("*/*/none", ".ig")]))

    def test_a_reference_no_output_was_compared_with_is_not_produced(self):
        files = references.reference_files(self.ref, [("*/*/igs", ".ig")])
        compared = [os.path.join(self.ref, "common", "a", "igs", "One.ig"), None, os.path.join(self.ref, "continents", "b", "igs", "three.IG")]
        self.assertEqual(["common/a/igs/two.ig"], references.not_produced(files, compared))
        self.assertEqual([], references.not_produced(files, compared + [os.path.join(self.ref, "common", "a", "..", "a", "igs", "two.ig")]))

    def test_the_lines_name_them(self):
        self.assertEqual(["references not produced: 1", "NOT PRODUCED a.ig"], references.not_produced_lines(["a.ig"], True))
        lines = references.not_produced_lines(["%d.ig" % n for n in range(references.SHOWN + 2)], True)
        self.assertEqual("... and 2 more", lines[-1])
        self.assertEqual(references.SHOWN + 2, len(lines))
        # of a run over some of the files nothing is known of the others
        self.assertEqual(["references not produced: not known (the run is not over the whole corpus)"],
                         references.not_produced_lines(["a.ig"], False))


class ListedDifferencesTest(unittest.TestCase):
    GROUP = ("desert", "a.ig")
    LISTED = {GROUP: LINES}

    def test_only_what_is_listed_for_the_output_is_expected(self):
        def judged(found):
            return references.listed_differences(found, self.LISTED, True)
        self.assertEqual(([self.GROUP], [], []), judged({self.GROUP: LINES}))
        self.assertEqual(([], [self.GROUP], []), judged({self.GROUP: LINES[:1]}))
        self.assertEqual(([], [self.GROUP], []), judged({self.GROUP: LINES + ("DIFF instance 3 'three': Pos",)}))
        self.assertEqual(([self.GROUP], [("desert", "b.ig"), ("jungle", "a.ig")], []),
                         judged({self.GROUP: LINES, ("jungle", "a.ig"): LINES, ("desert", "b.ig"): ()}))

    def test_a_listed_output_that_no_longer_differs_is_gone(self):
        self.assertEqual(([], [], [self.GROUP]), references.listed_differences({}, self.LISTED, True))
        # one that differs in another way is one that differs, not one that is gone
        self.assertEqual([], references.listed_differences({self.GROUP: ()}, self.LISTED, True)[2])
        # of a run over some of the files nothing is known of the others
        self.assertEqual(([], [], []), references.listed_differences({}, self.LISTED, False))


class FloorTest(unittest.TestCase):
    def test_a_count_below_its_floor_is_said(self):
        self.assertIsNone(references.below_floor("groups", 3, 3))
        self.assertEqual("GATE: 2 groups, at least 3 expected", references.below_floor("groups", 2, 3))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
