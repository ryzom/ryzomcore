#!/usr/bin/env python3
"""Tests of the refusals of the edit tier of mtl_write_corpus.py: an edit the library refuses for the time its file was
saved at is counted apart, and fails the gate when the expected refusals do not list it, as an expected refusal of a
file of the run that does not happen does; of mtl_write_expected_refusals.txt, which reads as such a list; and of the
pool the tiers run in, which gives the results of each tier in the order of the files and starts the files of a tier
without waiting for the tier before it.

  mtl_write_corpus_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import threading
import time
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


class PoolTest(unittest.TestCase):
    def test_the_results_of_each_mode_come_in_the_order_of_the_files(self):
        def run(mode, f):
            time.sleep(0.02 * (5 - f))  # the later files end first
            return mode, f

        got = list(mtl_write_corpus.pooled(4, ["--a", "--b"], [1, 2, 3, 4], run))
        self.assertEqual([("--a", [("--a", f) for f in (1, 2, 3, 4)]), ("--b", [("--b", f) for f in (1, 2, 3, 4)])], got)

    def test_a_mode_does_not_wait_for_the_mode_before_it(self):
        # the first file of the first mode ends once a file of the second mode has started, which a pool that waits
        # for the end of a mode before it starts the next never does (the wait then gives up, False)
        started = threading.Event()

        def run(mode, f):
            if mode == "--b":
                started.set()
                return True
            return started.wait(30) if f == 1 else True

        self.assertEqual([("--a", [True, True]), ("--b", [True, True])], list(mtl_write_corpus.pooled(2, ["--a", "--b"], [1, 2], run)))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
