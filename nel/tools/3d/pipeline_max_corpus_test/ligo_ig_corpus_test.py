#!/usr/bin/env python3
"""Tests of what ligo_ig_corpus.py takes as a difference EXPECTED_DIFFERENCES lists: the lines of --compare it lists for
the group, no line more and none less; and of a listed group that no longer differs from the reference.

  ligo_ig_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import ligo_ig_corpus

LINES = ("DIFF instance 1 'one': Clusters(3 vs 2 entries)", "DIFF instance 2 'two': Clusters(3 vs 1 entries)")


class ExpectedDifferenceTest(unittest.TestCase):
    def setUp(self):
        self.listed = ligo_ig_corpus.EXPECTED_DIFFERENCES
        ligo_ig_corpus.EXPECTED_DIFFERENCES = {("desert", "a.ig"): LINES}

    def tearDown(self):
        ligo_ig_corpus.EXPECTED_DIFFERENCES = self.listed

    def test_only_the_lines_listed_for_the_group_are_expected(self):
        output = "\n".join(LINES) + "\n\n"
        self.assertTrue(ligo_ig_corpus.expected_difference("desert", "a.ig", output))
        self.assertTrue(ligo_ig_corpus.expected_difference("desert", "a.ig", output.replace("\n", "\r\n")))
        self.assertFalse(ligo_ig_corpus.expected_difference("jungle", "a.ig", output))
        self.assertFalse(ligo_ig_corpus.expected_difference("desert", "b.ig", output))
        self.assertFalse(ligo_ig_corpus.expected_difference("desert", "a.ig", LINES[0]))
        self.assertFalse(ligo_ig_corpus.expected_difference("desert", "a.ig", output + "DIFF instance 3 'three': Pos\n"))
        self.assertFalse(ligo_ig_corpus.expected_difference("desert", "b.ig", ""))

    def test_a_listed_group_that_no_longer_differs_is_gone(self):
        group = ("desert", "a.ig")
        self.assertEqual([group], ligo_ig_corpus.expected_gone([], [], True))
        self.assertEqual([], ligo_ig_corpus.expected_gone([group], [], True))
        # a listed group that differs in another way is one that differs, not one that is gone
        self.assertEqual([], ligo_ig_corpus.expected_gone([], [group], True))
        # of a run over some bricks nothing is known of the others
        self.assertEqual([], ligo_ig_corpus.expected_gone([], [], False))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
