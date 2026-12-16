#!/usr/bin/env python3
"""Tests of corpus_folders.py and of the folders the corpus scripts are told: the smallbanks, and a reference folder that
is not there, which every gate script refuses with exit code 2 and a line naming the folder and its option; and of the
option --ps-path, which no script takes any longer.

  corpus_folders_test.py

Builds its folders in the system's temporary folder; needs no binaries and no asset checkout. Exit 0 when every case
holds, 1 otherwise.
"""

import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import corpus_folders


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)


class CorpusFoldersTest(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory(prefix="corpus_folders_test_")
        self.root = self._dir.name
        self.graphics = os.path.join(self.root, "graphics")
        self.workspace = os.path.join(self.root, "workspace")
        os.makedirs(os.path.join(self.graphics, "sfx", "magic"))
        os.makedirs(os.path.join(self.graphics, "primitive_microlife", "fyros"))
        write(os.path.join(self.workspace, "common", "sfx", "directories.py"),
              'PsSourceDirectories = [ ]\nPsSourceDirectories += [ "sfx/magic" ]\nPsSourceDirectories += [ "sfx/teaser" ]\n')
        write(os.path.join(self.workspace, "continents", "fyros", "directories.py"),
              'ContinentName = "fyros"\nPsSourceDirectories = [ ]\nPsSourceDirectories += [ "primitive_microlife/" + ContinentName ]\n'
              'PsSourceDirectories += [ "sfx/magic" ]\n')
        # a project whose configuration needs the build site lists no particles
        write(os.path.join(self.workspace, "shard", "data_shard", "directories.py"), "import buildsite\n")

    def tearDown(self):
        self._dir.cleanup()

    def test_the_instance_group_scripts_take_no_particle_folder(self):
        # the export reads the file of a particle system where the system stores it: the option is an unknown argument
        given = os.path.join(self.root, "ps")
        os.makedirs(given)
        g, w = self.graphics, self.workspace
        for script in ("ig_corpus.py", "ligo_ig_corpus.py", "gltf_corpus.py"):
            r = subprocess.run([sys.executable, "-I", os.path.join(HERE, script), "--graphics", g, "--workspace", w,
                                "--ps-path", given, "--bin", given], capture_output=True, text=True)
            self.assertEqual(r.returncode, 2, "%s: exit %d, %s" % (script, r.returncode, (r.stdout + r.stderr)[-400:]))
            self.assertIn("unrecognized arguments: --ps-path", r.stderr, script)

    def test_smallbanks_are_where_the_option_says(self):
        inputs = os.path.join(self.root, "export", "_inputs")
        write(os.path.join(inputs, "ecosystems", "desert", "smallbank", "desert.smallbank"), "x")
        banks = corpus_folders.require_smallbanks(inputs, ["desert"])
        self.assertEqual(banks["desert"], os.path.join(inputs, "ecosystems", "desert", "smallbank", "desert.smallbank"))
        with self.assertRaises(corpus_folders.FolderError) as cm:
            corpus_folders.require_smallbanks(os.path.join(self.root, "export"), ["desert"])
        self.assertIn(os.path.join(self.root, "export", "ecosystems", "desert", "smallbank", "desert.smallbank"), str(cm.exception))
        self.assertIn("--smallbanks", str(cm.exception))

    def test_every_gate_script_refuses_a_reference_folder_that_is_not_there(self):
        missing = os.path.join(self.root, "no_reference")
        g, w = self.graphics, self.workspace
        runs = [
            ("shape_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("veget_corpus.py", ["--t3", "--graphics", g, "--ref", missing], "--ref"),
            ("clod_corpus.py", ["--t3", "--graphics", g, "--ref", missing], "--ref"),
            ("lightmap_corpus.py", ["--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("skel_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref-biped", missing, "--ref-nonbiped", missing],
             "--ref-biped"),
            ("swt_corpus.py", ["--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("anim_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref-direct", missing, "--ref-optimized"],
             "--ref-direct"),
            ("ig_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--igref", missing], "--igref"),
            ("ligo_ig_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("zone_corpus.py", ["--t3", "--graphics", g, "--ref", missing], "--ref"),
            ("pacs_prim_corpus.py", ["--t3", "--graphics", g, "--ref", missing], "--ref"),
            ("cmb_corpus.py", ["--t3", "--graphics", g, "--ref", missing], "--ref"),
        ]
        for script, args, option in runs:
            r = subprocess.run([sys.executable, "-I", os.path.join(HERE, script)] + args + ["--bin", missing],
                               capture_output=True, text=True)
            out = r.stdout + r.stderr
            self.assertEqual(r.returncode, 2, "%s: exit %d, %s" % (script, r.returncode, out[-400:]))
            self.assertIn(missing, out, script)
            self.assertIn(option, out, script)

    def test_zone_script_refuses_a_smallbank_that_is_not_there(self):
        ref = os.path.join(self.root, "export")
        os.makedirs(ref)
        brick = os.path.join(self.graphics, "landscape", "ligo", "desert", "max", "zonematerial-desert-1.max")
        os.makedirs(os.path.dirname(brick))
        with open(brick, "wb") as f:
            f.write(b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "zone_corpus.py"), "--t3", "--graphics", self.graphics,
                            "--ref", ref, "--smallbanks", ref, "--bin", ref], capture_output=True, text=True)
        out = r.stdout + r.stderr
        self.assertEqual(r.returncode, 2, out[-400:])
        self.assertIn(os.path.join(ref, "ecosystems", "desert", "smallbank", "desert.smallbank"), out)
        self.assertIn("--smallbanks", out)


if __name__ == "__main__":
    unittest.main()
