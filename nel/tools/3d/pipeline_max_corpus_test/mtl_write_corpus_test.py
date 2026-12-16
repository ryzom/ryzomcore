#!/usr/bin/env python3
"""Tests of the refusals of the edit tier of mtl_write_corpus.py: an edit the library refuses for the time its file was
saved at is counted apart, and fails the gate when the expected refusals do not list it, as an expected refusal of a
file of the run that does not happen does; and of mtl_write_expected_refusals.txt, which reads as such a list.

  mtl_write_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import mtl_write_corpus
import tool_failures

CUTE = "stuff/tryker/agents/monsters/homins_degeneres/cute/animation/anims/tr_mo_cute_a_atk_02.max"
OTHER = "stuff/fyros/agents/actors/female/animation/anims/fy_hof_co_p_mag_mix_init.max"


class RefusalTest(unittest.TestCase):
    def test_a_listed_refusal_fails_nothing(self):
        expected = {CUTE.lower(): {"on-off": False}}
        self.assertEqual([], mtl_write_corpus.refusal_failures({CUTE: {"on-off"}}, expected, [CUTE, OTHER]))

    def test_a_refusal_the_list_does_not_give_fails(self):
        failures = mtl_write_corpus.refusal_failures({OTHER: {"keys-linear-float"}}, {}, [OTHER])
        self.assertEqual([(OTHER, "refused keys-linear-float, which the expected refusals do not list")], failures)

    def test_a_listed_refusal_that_does_not_happen_fails(self):
        expected = {CUTE.lower(): {"on-off": False}}
        failures = mtl_write_corpus.refusal_failures({}, expected, [CUTE])
        self.assertEqual([(CUTE, "the expected refusal of on-off did not happen")], failures)

    def test_a_listed_refusal_of_a_file_outside_the_run_is_not_required(self):
        expected = {CUTE.lower(): {"on-off": False}}
        self.assertEqual([], mtl_write_corpus.refusal_failures({}, expected, [OTHER]))

    def test_the_list_beside_the_script_reads_and_gives_its_files(self):
        expected, error = tool_failures.read(os.path.join(HERE, "mtl_write_expected_refusals.txt"), mtl_write_corpus.EDIT_KINDS)
        self.assertIsNone(error)
        self.assertEqual({CUTE.lower(): {"on-off": False}}, dict(expected))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
