#!/usr/bin/env python3
"""Tests of gltf_props_route.py: the folder a run works in, one of its own under the work folder it is given.

  gltf_props_route_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gltf_props_route


class RunFolderTest(unittest.TestCase):
    def test_two_runs_given_one_work_folder_work_in_two_folders_under_it(self):
        # (a run empties its folder at the start: one the two shared would be emptied under the other's feet)
        first = gltf_props_route.run_folder("X:/scratch/props", 100)
        second = gltf_props_route.run_folder("X:/scratch/props", 101)
        self.assertNotEqual(first, second)
        self.assertEqual(["X:/scratch/props"] * 2, [os.path.dirname(first), os.path.dirname(second)])


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
