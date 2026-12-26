#!/usr/bin/env python3
"""Tests of the parts of lightmap_corpus.py that need no binaries and no asset checkout: the texture folders it gives the
lightmapper (those of the file's tree, then the texture folders of the graphics tree's nel.cfg), the textures the
lightmapper says it did not find, and the scratch folders of each file and of a run; and of lightmap_runs_compare.py, which
reads every line the gate prints of a file.

  lightmap_corpus_test.py

Exit 0 when every case holds, 1 otherwise.
"""

import os
import shutil
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import lightmap_corpus
import lightmap_runs_compare


class TextureFolders(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp(prefix="lightmap_corpus_test_")
        self.graphics = os.path.join(self.root, "graphics")
        self.extra = os.path.join(self.root, "elsewhere")
        for d in ("stuff/generique/decors/_textures", "stuff/tryker/decors/_textures/batiments",
                  "stuff/tryker/decors/constructions", "landscape/ligo/lacustre/max"):
            os.makedirs(os.path.join(self.graphics, *d.split("/")))
        os.makedirs(self.extra)

    def tearDown(self):
        shutil.rmtree(self.root, ignore_errors=True)

    def folder(self, rel):
        return os.path.normpath(os.path.join(self.graphics, *rel.split("/")))

    def write_cfg(self, entries):
        with open(os.path.join(self.graphics, "nel.cfg"), "w", encoding="latin-1") as f:
            f.write('Identifier = "NL_DATABASE_ROOT";\n\n// the folders\nDatabaseTextureSearchPaths = {\n')
            for e in entries:
                f.write('\t"%s",\n' % e)
            f.write("};\n")

    def test_a_landscape_file_takes_the_folders_of_nel_cfg_after_its_own(self):
        # the landscape has no textures folder of its own: the generic textures, the file's folder, then nel.cfg's
        # existing entries in their order (relative to the graphics folder, or absolute), each once
        self.write_cfg(["stuff/tryker/decors/_textures/batiments", "stuff/none", self.extra.replace("\\", "/"),
                        "stuff/generique/decors/_textures"])
        path = os.path.join(self.folder("landscape/ligo/lacustre/max"), "zonematerial-bassin-village.max")
        self.assertEqual(lightmap_corpus.texture_folders(self.graphics, path), [
            self.folder("stuff/generique/decors/_textures"),
            self.folder("landscape/ligo/lacustre/max"),
            self.folder("stuff/tryker/decors/_textures/batiments"),
            os.path.normpath(self.extra),
        ])

    def test_a_file_of_a_stuff_tree_takes_its_tree_first(self):
        self.write_cfg(["stuff/tryker/decors/_textures/batiments"])
        path = os.path.join(self.folder("stuff/tryker/decors/constructions"), "tr_saucisse.max")
        os.makedirs(self.folder("stuff/tryker/decors/_textures"), exist_ok=True)
        self.assertEqual(lightmap_corpus.texture_folders(self.graphics, path), [
            self.folder("stuff/tryker/decors/_textures"),
            self.folder("stuff/generique/decors/_textures"),
            self.folder("stuff/tryker/decors/constructions"),
            self.folder("stuff/tryker/decors/_textures/batiments"),
        ])

    def test_without_nel_cfg_the_folders_of_the_file_alone(self):
        path = os.path.join(self.folder("landscape/ligo/lacustre/max"), "zonematerial-bassin-village.max")
        self.assertEqual(lightmap_corpus.nel_cfg_texture_folders(self.graphics), [])
        self.assertEqual(lightmap_corpus.texture_folders(self.graphics, path), [
            self.folder("stuff/generique/decors/_textures"),
            self.folder("landscape/ligo/lacustre/max"),
        ])


class MissingTextures(unittest.TestCase):
    def test_each_texture_the_lightmapper_did_not_find_once_in_order(self):
        output = ("WRN  30ec texture_file.cpp 62 NL3D::CTextureFile::buildBitmapFromFile shape_lightmapper.exe : "
                  "Missing textureFile: tr-sauciss.png\n"
                  "INF  30ec path.cpp 1082 something else\n"
                  "WRN  30ec texture_file.cpp 62 NL3D::CTextureFile::buildBitmapFromFile shape_lightmapper.exe : "
                  "Missing textureFile: fo_giant_tree_branche.tga\n"
                  "WRN  30ec texture_file.cpp 62 NL3D::CTextureFile::buildBitmapFromFile shape_lightmapper.exe : "
                  "Missing textureFile: tr-sauciss.png\n")
        self.assertEqual(lightmap_corpus.missing_textures(output), ["tr-sauciss.png", "fo_giant_tree_branche.tga"])
        self.assertEqual(lightmap_corpus.missing_textures("LIGHTMAPPED 3 shapes, 0 failed\n"), [])


class SceneDump(unittest.TestCase):
    def test_the_shape_of_a_node_with_spaces_keeps_them_and_its_lightmaps_do_not(self):
        self.assertEqual(lightmap_corpus.shape_file("Tr Ponton 01"), "tr ponton 01.shape")
        self.assertEqual(lightmap_corpus.lm_node("Tr Ponton 01"), "tr_ponton_01")

    def test_the_geometries_of_each_receiver_in_order(self):
        stdout = ("LIGHT 'Sun' type=2 grp=1 anim='' pos=(0 0 0)\n"
                  "RECV 'Tr Ponton 01' geom 'Tr Ponton 01' verts=12 bbox=(0 0 0)-(1 1 1) cast=1 rcv=1\n"
                  "RECV 'Tr Ponton 01' geom 'Tr Ponton 01 LOD' verts=8 bbox=(0 0 0)-(1 1 1) cast=1 rcv=1\n"
                  "RECV 'mur' geom 'mur' verts=4 bbox=(0 0 0)-(1 1 1) cast=1 rcv=1\n")
        geoms, error = lightmap_corpus.receiver_geometries(0, stdout, "")
        self.assertIsNone(error)
        self.assertEqual(list(geoms.items()), [("Tr Ponton 01", ["Tr Ponton 01", "Tr Ponton 01 LOD"]), ("mur", ["mur"])])

    def test_a_dump_that_fails_says_why(self):
        geoms, error = lightmap_corpus.receiver_geometries(1, "", "ERROR: cannot load x.lmscene: truncated\n")
        self.assertIsNone(geoms)
        self.assertEqual(error, "the dump of the scene ended with 1: ERROR: cannot load x.lmscene: truncated")


class RunsCompare(unittest.TestCase):
    def test_every_line_of_a_file_is_read(self):
        for line, said in (
                ("SHAPE DIFF tr_ponton.shape (continents/tryker, x.max): class: CMesh vs CMesh", ("SHAPE DIFF", "continents/tryker", "tr_ponton.shape")),
                # (the file of a shape keeps the spaces of its node, lightmap_corpus.shape_file)
                ("SHAPE DIFF tr ponton 01.shape (continents/tryker, x.max): (1 2 3) vs (1 2 4)", ("SHAPE DIFF", "continents/tryker", "tr ponton 01.shape")),
                ("217: TGA DIFF z_a_0.tga (ecosystems/desert): mean 6.800", ("TGA DIFF", "ecosystems/desert", "z_a_0.tga")),
                ("LM FAIL my scene (2) (common/objects): ['ERROR']", ("LM FAIL", "common/objects", "my scene (2)")),
                ("TEXTURE MISSING a.png (common/outgame, b.max)\r\n", ("TEXTURE MISSING", "common/outgame", "a.png")),
                ("TGA MISSING z_a_1.tga (ecosystems/desert)", ("TGA MISSING", "ecosystems/desert", "z_a_1.tga")),
                ("HARNESS ERROR V:\\g\\stuff\\a b.max: Command timed out", ("HARNESS ERROR", "", "V:/g/stuff/a b.max")),
                ("217: EXPORT FAIL stuff/a.max: exit code 1: ERROR: x", ("EXPORT FAIL", "", "stuff/a.max")),
                ("    NOT PRODUCED ecosystems/desert/shape_lightmap_not_optimized/z_a_1.tga",
                 ("NOT PRODUCED", "", "ecosystems/desert/shape_lightmap_not_optimized/z_a_1.tga")),
                ("== lightmap corpus ==", None), ("tga-diff           241", None)):
            self.assertEqual(said, lightmap_runs_compare.read_line(line), line)

    def test_a_line_that_is_not_read_is_kept(self):
        line = "SHAPE DIFF a.shape (nowhere, x.max)"
        self.assertEqual(("SHAPE DIFF", None, line), lightmap_runs_compare.read_line(line))


class ScratchFolders(unittest.TestCase):
    def test_two_files_of_one_name_in_a_project_have_two_scratch_folders(self):
        # (ma_wea_batonspellcaster.max is a file of two source folders of common/objects); each file's folder is
        # emptied at its start, so a shared one would be emptied under the other file's feet
        first = lightmap_corpus.scratch_folder("scratch", "common/objects", 5)
        second = lightmap_corpus.scratch_folder("scratch", "common/objects", 6)
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertEqual(os.path.normcase(os.path.join("scratch", "common_objects")), os.path.normcase(os.path.dirname(first)))

    def test_two_runs_without_a_scratch_folder_have_two(self):
        self.assertNotEqual(lightmap_corpus.default_scratch("tmp", 100), lightmap_corpus.default_scratch("tmp", 101))


if __name__ == "__main__":
    result = unittest.main(exit=False, verbosity=2).result
    sys.exit(0 if result.wasSuccessful() else 1)
