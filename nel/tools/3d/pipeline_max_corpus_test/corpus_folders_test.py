#!/usr/bin/env python3
"""Tests of corpus_folders.py and of the folders the corpus scripts are told: the smallbanks, and a reference folder that
is not there, which every gate script refuses with exit code 2 and a line naming the folder and its option; of the
defaults a script run by hand takes, one rule for every script; of the folders a run writes into; and of the option
--ps-path, which no script takes any longer.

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
            ("veget_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("clod_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("lightmap_corpus.py", ["--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("skel_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref-biped", missing, "--ref-nonbiped", missing],
             "--ref-biped"),
            ("swt_corpus.py", ["--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("anim_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref-direct", missing, "--ref-optimized"],
             "--ref-direct"),
            ("ig_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--igref", missing], "--igref"),
            ("ligo_ig_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("zone_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("pacs_prim_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
            ("cmb_corpus.py", ["--t3", "--graphics", g, "--workspace", w, "--ref", missing], "--ref"),
        ]
        for script, args, option in runs:
            r = subprocess.run([sys.executable, "-I", os.path.join(HERE, script)] + args + ["--bin", missing],
                               capture_output=True, text=True)
            out = r.stdout + r.stderr
            self.assertEqual(r.returncode, 2, "%s: exit %d, %s" % (script, r.returncode, out[-400:]))
            self.assertIn(missing, out, script)
            self.assertIn(option, out, script)

    def run_script(self, script, args, env=None):
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, script)] + args, capture_output=True, text=True, env=env)
        return r.returncode, r.stdout + r.stderr

    def test_a_folder_names_its_option_and_the_cache_variable_the_gates_give_it_from(self):
        self.assertEqual(corpus_folders.given_by("--graphics"),
                         "--graphics; the ctest gates give it from the CMake cache variable NEL_CORPUS_GRAPHICS, a run without "
                         "the option takes the environment variable NEL_GRAPHICS_DIR")
        self.assertIn("NEL_CORPUS_WORKSPACE", corpus_folders.given_by("--workspace"))
        self.assertIn("NEL_CORPUS_REFERENCE", corpus_folders.given_by("--igref"))
        self.assertIn("NEL_CORPUS_SMALLBANKS", corpus_folders.given_by("--smallbanks"))
        self.assertIn("NEL_CORPUS_BIPED_REGEN", corpus_folders.given_by("--regen"))
        self.assertIn("NEL_CORPUS_SNOWBALLS", corpus_folders.given_by("--snowballs"))
        # an option the gates do not give, or one a script says they do not give, is named alone
        self.assertEqual(corpus_folders.given_by("--ps-path"), "--ps-path")
        self.assertEqual(corpus_folders.given_by("--ref", ""), "--ref")
        missing = os.path.join(self.root, "nope")
        self.assertIsNone(corpus_folders.skip_missing_folders([(self.graphics, "--graphics")]))
        line = corpus_folders.skip_missing_folders([(self.graphics, "--graphics"), (missing, "--workspace")])
        self.assertTrue(line.startswith("SKIP: "), line)
        self.assertIn(missing, line)
        self.assertIn("NEL_CORPUS_WORKSPACE", line)
        self.assertNotIn(self.graphics, line)
        line = corpus_folders.skip_missing_file(self.graphics, "--graphics", "stuff/a.max")
        self.assertIn(os.path.join(self.graphics, "stuff", "a.max"), line)
        self.assertIn("NEL_CORPUS_GRAPHICS", line)
        line = corpus_folders.skip_missing_programs([os.path.join(missing, "tool.exe")])
        self.assertIn(os.path.join(missing, "tool.exe"), line)
        self.assertIn("--bin", line)

    def test_every_gate_script_skips_a_graphics_folder_that_is_not_there_naming_its_option_and_cache_variable(self):
        missing = os.path.join(self.root, "no_graphics")
        w, scratch = self.workspace, os.path.join(self.root, "scratch")
        runs = [
            ("shape_corpus.py", ["--t3", "--workspace", w]),
            ("gltf_corpus.py", ["--workspace", w]),
            ("ig_corpus.py", ["--t3", "--workspace", w]),
            ("lightmap_corpus.py", ["--workspace", w]),
            ("ligo_ig_corpus.py", ["--t3", "--workspace", w]),
            ("zone_corpus.py", ["--t3", "--workspace", w]),
            ("veget_corpus.py", ["--t3", "--workspace", w]),
            ("pacs_prim_corpus.py", ["--t3", "--workspace", w]),
            ("cmb_corpus.py", ["--t3", "--workspace", w]),
            ("clod_corpus.py", ["--t3", "--workspace", w]),
            ("skel_corpus.py", ["--t3", "--workspace", w]),
            ("swt_corpus.py", ["--workspace", w]),
            ("anim_corpus.py", ["--t3", "--workspace", w, "--ref-direct", w, "--ref-optimized"]),
            ("rpo_paint_corpus.py", []),
            ("pm_encode_corpus.py", []),
            ("materials_sidecar_test.py", []),
            ("gltf_skins_test.py", []),
            ("gltf_anim_channels_test.py", []),
            ("gltf_morph_targets_test.py", []),
            ("export_nodes_test.py", ["--scratch", scratch]),
            ("mtl_census.py", []),
            ("mtl_write_corpus.py", ["--scratch", scratch]),
        ]
        for script, args in runs:
            code, out = self.run_script(script, args + ["--graphics", missing, "--bin", os.path.join(self.root, "no_bin")])
            self.assertEqual(code, 77, "%s: exit %d, %s" % (script, code, out[-400:]))
            skip = [l for l in out.splitlines() if l.startswith("SKIP")]
            self.assertTrue(skip, "%s: no skip line: %s" % (script, out[-400:]))
            self.assertIn(missing, skip[0], script)
            self.assertIn("--graphics", skip[0], script)
            self.assertIn("NEL_CORPUS_GRAPHICS", skip[0], script)
            self.assertNotIn("set NEL_GRAPHICS_DIR", out, script)

    def test_a_gate_script_skips_a_workspace_that_is_not_there_naming_its_option_and_cache_variable(self):
        missing = os.path.join(self.root, "no_workspace")
        for script in ("shape_corpus.py", "gltf_corpus.py", "ig_corpus.py", "ligo_ig_corpus.py", "zone_corpus.py",
                       "lightmap_corpus.py", "skel_corpus.py", "swt_corpus.py", "anim_corpus.py"):
            code, out = self.run_script(script, ["--graphics", self.graphics, "--workspace", missing, "--bin", missing])
            self.assertEqual(code, 77, "%s: exit %d, %s" % (script, code, out[-400:]))
            self.assertIn(missing, out, script)
            self.assertIn("NEL_CORPUS_WORKSPACE", out, script)
            self.assertNotIn(self.graphics + " (", out, script)  # the graphics folder is there: not named as missing

    def test_the_skeleton_weight_script_skips_a_workspace_without_the_project_of_the_characters(self):
        # the workspace of the test has no common/characters/directories.py; the programs are there (files that are never
        # started), so that the script comes to the folders of its sources
        ref = os.path.join(self.root, "ref")
        os.makedirs(ref)
        bin_dir = os.path.join(self.root, "bin")
        suffix = ".exe" if os.name == "nt" else ""
        write(os.path.join(bin_dir, "pipeline_max_corpus_test" + suffix), "")
        write(os.path.join(bin_dir, "pipeline_max_export_swt" + suffix), "")
        code, out = self.run_script("swt_corpus.py", ["--graphics", self.graphics, "--workspace", self.workspace, "--ref", ref, "--bin", bin_dir])
        self.assertEqual(code, 77, out[-400:])
        self.assertIn(os.path.join(self.workspace, "common", "characters", "directories.py"), out)
        self.assertIn("NEL_CORPUS_WORKSPACE", out)
        self.assertNotIn("Traceback", out)

    def test_every_script_run_without_graphics_option_reads_the_environment_and_says_so(self):
        # one rule for every script (corpus_folders.DEFAULT_GRAPHICS), so that a floor checked by hand is that of the
        # folder the gates of the tree read
        bin_missing = os.path.join(self.root, "no_bin")
        scratch = os.path.join(self.root, "scratch")
        ref = os.path.join(self.root, "ref")
        os.makedirs(ref)
        w = ["--workspace", self.workspace]
        for script, args in (("export_nodes_test.py", ["--scratch", scratch]), ("mtl_census.py", []),
                             ("mtl_write_corpus.py", ["--scratch", scratch]), ("nel_census.py", ["--out", scratch]),
                             ("time_census.py", []), ("rpo_paint_corpus.py", []), ("pm_encode_corpus.py", []),
                             ("shape_corpus.py", ["--t3", "--ref", ref] + w), ("ig_corpus.py", ["--t3", "--igref", ref] + w),
                             ("ligo_ig_corpus.py", ["--t3", "--ref", ref] + w), ("cmb_corpus.py", ["--t3", "--ref", ref] + w),
                             ("clod_corpus.py", ["--t3", "--ref", ref] + w), ("veget_corpus.py", ["--t3", "--ref", ref] + w),
                             ("pacs_prim_corpus.py", ["--t3", "--ref", ref] + w), ("lightmap_corpus.py", ["--ref", ref] + w),
                             ("skel_corpus.py", ["--t3", "--ref-biped", ref, "--ref-nonbiped", ref] + w),
                             ("anim_corpus.py", ["--t3", "--ref-direct", ref] + w), ("swt_corpus.py", ["--ref", ref] + w),
                             ("gltf_corpus.py", w)):
            env = dict(os.environ)
            env["NEL_GRAPHICS_DIR"] = os.path.join(self.root, "no_graphics")
            code, out = self.run_script(script, args + ["--bin", bin_missing], env)
            self.assertEqual(code, 77, "%s: %s" % (script, out[-400:]))
            self.assertIn(env["NEL_GRAPHICS_DIR"], out, script)
            self.assertIn("NEL_GRAPHICS_DIR", out.replace(env["NEL_GRAPHICS_DIR"], ""), script)
            # the folder the environment names is read: the script goes on to its programs, which are not built, or to its
            # sources, which it has none of
            env["NEL_GRAPHICS_DIR"] = self.graphics
            code, out = self.run_script(script, args + ["--bin", bin_missing], env)
            self.assertNotIn("no such folder", out, script)
            self.assertNotIn("Traceback", out, script)

    def test_the_snowballs_sources_are_read_only_where_their_folder_is_given(self):
        # (not because a folder of that name is in the home folder: the files would count in no floor and hide nothing,
        # but the gate would cover other files on another machine)
        home = os.path.join(self.root, "home")
        os.makedirs(os.path.join(home, "snowballs_source"))
        env = dict(os.environ, USERPROFILE=home, HOME=home)
        bin_dir = os.path.join(self.root, "bin")
        write(os.path.join(bin_dir, "pipeline_max_corpus_test" + (".exe" if os.name == "nt" else "")), "")
        for script in ("rpo_paint_corpus.py", "pm_encode_corpus.py"):
            code, out = self.run_script(script, ["--graphics", self.graphics, "--bin", bin_dir], env)
            self.assertEqual(code, 77, "%s: %s" % (script, out[-400:]))  # no .max file in the graphics folder
            self.assertIn("snowballs: not read (no --snowballs)", out, script)
            missing = os.path.join(self.root, "no_snowballs")
            code, out = self.run_script(script, ["--graphics", self.graphics, "--bin", bin_dir, "--snowballs", missing], env)
            self.assertEqual(code, 2, "%s: %s" % (script, out[-400:]))
            self.assertIn(missing, out, script)
            self.assertIn("--snowballs", out, script)

    def test_the_regeneration_script_names_the_option_and_the_cache_variable_of_its_folder(self):
        missing = os.path.join(self.root, "no_regen")
        code, out = self.run_script("regen_corpus.py", ["--regen", missing])
        self.assertEqual(code, 77, out[-400:])
        self.assertIn(missing, out)
        self.assertIn("--regen", out)
        self.assertIn("NEL_CORPUS_BIPED_REGEN", out)

    def test_a_fresh_folder_holds_nothing_an_earlier_run_left(self):
        folder = os.path.join(self.root, "out", "f3")
        self.assertEqual(corpus_folders.fresh_folder(folder), folder)
        write(os.path.join(folder, "sub", "lost.ig"), "x")
        corpus_folders.fresh_folder(folder)
        self.assertEqual(os.listdir(folder), [])

    def test_the_folder_of_a_run_is_kept_where_it_is_given_and_removed_at_the_end_otherwise(self):
        given = os.path.join(self.root, "given")
        temp = os.path.join(self.root, "temp")
        os.makedirs(temp)
        text = ("import os, sys\nsys.path.insert(0, %r)\nimport corpus_folders\n"
                "own = corpus_folders.run_folder(None, 'x_out')\ngiven = corpus_folders.run_folder(%r, 'x_out')\n"
                "open(os.path.join(own, 'a'), 'w').close()\nopen(os.path.join(given, 'a'), 'w').close()\n"
                "print(own)\n" % (HERE, given))
        script = os.path.join(self.root, "run_folder.py")
        write(script, text)
        env = dict(os.environ, TEMP=temp, TMP=temp, TMPDIR=temp)
        r = subprocess.run([sys.executable, "-I", script], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(os.path.normcase(os.path.dirname(r.stdout.strip())), os.path.normcase(temp))
        self.assertEqual(os.listdir(temp), [])
        self.assertEqual(os.listdir(given), ["a"])

    def test_zone_script_refuses_a_smallbank_that_is_not_there(self):
        ref = os.path.join(self.root, "export")
        os.makedirs(ref)
        brick = os.path.join(self.graphics, "landscape", "ligo", "desert", "max", "zonematerial-desert-1.max")
        os.makedirs(os.path.dirname(brick))
        with open(brick, "wb") as f:
            f.write(b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")
        write(os.path.join(self.workspace, "ecosystems", "desert", "directories.py"), 'LigoMaxSourceDirectory = "landscape/ligo/desert/max"\n')
        write(os.path.join(self.workspace, "ecosystems", "desert", "process.py"), 'ProcessToComplete = [ "ligo" ]\nLigoExportLand = ""\n')
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "zone_corpus.py"), "--t3", "--graphics", self.graphics,
                            "--workspace", self.workspace, "--ref", ref, "--smallbanks", ref, "--bin", ref], capture_output=True, text=True)
        out = r.stdout + r.stderr
        self.assertEqual(r.returncode, 2, out[-400:])
        self.assertIn(os.path.join(ref, "ecosystems", "desert", "smallbank", "desert.smallbank"), out)
        self.assertIn("--smallbanks", out)


if __name__ == "__main__":
    unittest.main()
