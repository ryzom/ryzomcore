#!/usr/bin/env python3
"""Tests of workspace.py: the projects of a workspace, the processes they run and the source folders they give, on a
made-up workspace; and, given the workspace of the build pipeline (--workspace), that it gives each gate the folders the
gates listed by hand before they read it (the collision, LOD character, vegetable and PACS primitive sources) or read
with a parser of literal lines (the animation, skeleton and skeleton weight sources).

  workspace_test.py [--workspace <folder>]

The made-up cases need nothing. Exit 0 when every case holds, 1 when one fails, 77 when the cases of the made-up
workspace hold and the workspace given is not there (or none is given).
"""

import os
import re
import shutil
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import workspace

WORKSPACE = None  # the workspace of the build pipeline, from --workspace


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


class MadeUpWorkspaceTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="workspace_test_")
        self.ws = os.path.join(self.tmp, "ws")
        self.graphics = os.path.join(self.tmp, "graphics")
        # a project whose folders are made by a loop and by joining names, one in capitals as the workspace writes some
        write(os.path.join(self.ws, "continents", "zz", "directories.py"),
              'Name = "zz"\nShapeSourceDirectories = [ "stuff/Zz/Decors" ]\nShapeSourceDirectories += [ "stuff/" + Name + "/other" ]\n'
              'RBankCmbSourceDirectories = [ ]\nfor dir in ShapeSourceDirectories:\n\tRBankCmbSourceDirectories += [ dir ]\n')
        write(os.path.join(self.ws, "continents", "zz", "process.py"),
              'ProcessToComplete = [ ]\nProcessToComplete += [ "shape" ]\nProcessToComplete += [ "rbank" ]\n')
        # a project that runs no process the tests ask for, one without process.py, one whose directories.py fails
        write(os.path.join(self.ws, "common", "aa", "directories.py"), 'ShapeSourceDirectories = [ "stuff/aa" ]\n')
        write(os.path.join(self.ws, "common", "aa", "process.py"), 'ProcessToComplete = [ "map" ]\n')
        write(os.path.join(self.ws, "common", "bb", "directories.py"), 'ShapeSourceDirectories = [ "stuff/bb" ]\n')
        write(os.path.join(self.ws, "ecosystems", "cc", "directories.py"), 'ShapeSourceDirectories = [ Undefined ]\n')
        write(os.path.join(self.ws, "ecosystems", "cc", "process.py"), 'ProcessToComplete = [ "shape" ]\n')
        for folder in ("stuff/zz/decors", "stuff/zz/other", "stuff/aa", "stuff/bb"):
            os.makedirs(os.path.join(self.graphics, folder))
        write(os.path.join(self.graphics, "stuff", "zz", "decors", "b.MAX"), "")
        write(os.path.join(self.graphics, "stuff", "zz", "decors", "a.max"), "")
        write(os.path.join(self.graphics, "stuff", "zz", "decors", "c.txt"), "")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def test_the_projects_in_the_order_of_the_workspace(self):
        self.assertEqual(["common/aa", "common/bb", "continents/zz"], [p for p, ns, pns in workspace.projects(self.ws)])

    def test_the_projects_that_run_a_process(self):
        self.assertEqual(["continents/zz"], [p for p, ns, pns in workspace.projects(self.ws, "shape")])
        self.assertEqual(["common/aa"], [p for p, ns, pns in workspace.projects(self.ws, "map")])

    def test_the_folders_as_the_pipeline_executes_them_in_the_checkout(self):
        self.assertEqual([("continents/zz", "stuff/Zz/Decors", os.path.join(self.graphics, "stuff", "zz", "decors")),
                          ("continents/zz", "stuff/zz/other", os.path.join(self.graphics, "stuff", "zz", "other"))],
                         workspace.source_folders(self.graphics, self.ws, "RBankCmbSourceDirectories", "rbank"))

    def test_a_folder_that_is_not_there_is_left_out(self):
        os.rmdir(os.path.join(self.graphics, "stuff", "zz", "other"))
        self.assertEqual(["stuff/Zz/Decors"],
                         [f for p, f, path in workspace.source_folders(self.graphics, self.ws, "ShapeSourceDirectories", "shape")])

    def test_the_max_files_of_a_folder(self):
        folder = os.path.join(self.graphics, "stuff", "zz", "decors")
        self.assertEqual([os.path.join(folder, "a.max"), os.path.join(folder, "b.MAX")], workspace.max_files(folder))


def folders(key, process):
    """{project: [folder]} of the projects of the workspace given that run process."""
    return dict((p, list(ns.get(key) or [])) for p, ns, pns in workspace.projects(WORKSPACE, process))


def literal_folders(project, key):
    """The folders of the lines '<key> += [ "<folder>" ]' of a project's directories.py, as the animation, skeleton and
    skeleton weight gates read them before they read the workspace."""
    out = []
    with open(os.path.join(WORKSPACE, project, "directories.py")) as f:
        for line in f:
            m = re.match(r'\s*' + key + r'\s*\+=\s*\[\s*"([^"]+)"\s*\]', line)
            if m:
                out.append(m.group(1))
    return out


class TheWorkspaceTest(unittest.TestCase):
    def setUp(self):
        if not WORKSPACE or not os.path.isdir(WORKSPACE):
            self.skipTest("no workspace given (--workspace)")

    def test_the_lod_character_sources_are_those_the_gate_listed(self):
        self.assertEqual({"common/characters": ["stuff/lod_actors/lod_characters"], "common/fauna": ["stuff/lod_actors/lod_fauna"]},
                         folders("ClodSourceDirectories", "clodbank"))

    def test_the_vegetable_sources_are_those_the_gate_listed(self):
        self.assertEqual(dict(("ecosystems/" + e, ["landscape/microveget/" + e]) for e in ("desert", "jungle", "lacustre", "primes_racines")),
                         folders("VegetSourceDirectories", "veget"))

    def test_the_pacs_primitive_sources_are_those_the_gate_listed(self):
        self.assertEqual({"ecosystems/desert": ["stuff/fyros/decors/vegetations"], "ecosystems/jungle": ["stuff/jungle/decors/vegetations"],
                          "ecosystems/lacustre": ["stuff/tryker/decors/vegetations"],
                          "ecosystems/primes_racines": ["stuff/primes_racines/decors/vegetations"]},
                         folders("PacsPrimSourceDirectories", "pacs_prim"))

    def test_the_collision_sources_are_the_folders_of_the_files_the_gate_listed(self):
        # (the 16 construction files of continents/indoors, one in each folder; the other continents give no folder)
        listed = [("fyros", "fy_cn_appart_joueur"), ("fyros", "fy_cn_hall_conseil"), ("fyros", "fy_cn_hall_reunion_vitrine"),
                  ("fyros", "fy_cn_salle_npc"), ("matis", "appart_joueur"), ("matis", "hall_du_conseil"),
                  ("matis", "hall_vitrine_hall_reunion"), ("matis", "salle_npc"), ("tryker", "hall_conseil"),
                  ("tryker", "hall_vitrine_reunion"), ("tryker", "piece_npc"), ("tryker", "tr_appart"),
                  ("zorai", "appart_joueur"), ("zorai", "hall_conseil"), ("zorai", "hall_reunion_vitrine"), ("zorai", "salle_npc")]
        given = dict((p, f) for p, f in folders("RBankCmbSourceDirectories", "rbank").items() if f)
        self.assertEqual({"continents/indoors": ["stuff/%s/decors/constructions/%s" % rs for rs in listed]}, given)

    def test_the_animation_skeleton_and_weight_sources_are_those_of_the_literal_lines(self):
        for key, process, projects in (("AnimSourceDirectories", "anim", ("common/characters", "common/fauna", "common/sky")),
                                       ("SkelSourceDirectories", "skel", ("common/characters", "common/fauna")),
                                       ("SwtSourceDirectories", "swt", ("common/characters", "common/fauna"))):
            self.assertEqual(dict((p, literal_folders(p, key)) for p in projects), folders(key, process), key)


if __name__ == "__main__":
    args = sys.argv[1:]
    if "--workspace" in args:
        k = args.index("--workspace")
        WORKSPACE = args[k + 1]
        del sys.argv[1 + k:3 + k]
    result = unittest.main(exit=False).result
    if not result.wasSuccessful():
        sys.exit(1)
    if not WORKSPACE or not os.path.isdir(WORKSPACE):
        print("SKIP: the cases of the workspace of the build pipeline: no such folder: %s (--workspace)" % WORKSPACE)
        sys.exit(77)
    sys.exit(0)
