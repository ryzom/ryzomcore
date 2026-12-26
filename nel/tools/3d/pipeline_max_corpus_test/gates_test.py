#!/usr/bin/env python3
"""Tests of the judgment of the gates, each run whole on stub programs, a made-up graphics folder, workspace and reference
(gate_stubs.py): an output of the reference that is not written any more fails the gate, whatever the exit code of the
tool; so does a gate that compares fewer outputs than it did, a reference that lacks the kind among the reasons; a known
difference is excused by its name and by what differs, after the exit code of the export, and is said once it is gone; and
what an earlier run left in the folder of the outputs is no output of this run.

  gates_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import shutil
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import anim_corpus
import anim_skel_compare_test  # the bytes of a skeleton
import clod_corpus
import cmb_corpus
import gate_stubs
import gltf_corpus
import ig_corpus
import lightmap_corpus
import ligo_ig_corpus
import pacs_prim_corpus
import shape_corpus
import skel_corpus
import swt_corpus
import veget_corpus
import zone_compare_test  # the bytes of a zone
import zone_corpus


class GateTest(unittest.TestCase):
    """A gate on its own folders: gate_stubs.Gate, with an empty list of the outputs of one name."""

    def setUp(self):
        self.gate = gate_stubs.Gate()
        self.no_same_names = os.path.join(self.gate.root, "same_name_outputs.txt")
        open(self.no_same_names, "w").close()
        self.out = os.path.join(self.gate.root, "out")

    def tearDown(self):
        self.gate.close()

    def run_gate(self, module, *args):
        g = self.gate
        code, out = g.run(module, ["--graphics", g.graphics, "--workspace", g.workspace, "--bin", g.bin] + list(args))
        self.assertIn(code, (0, 1), out)
        return code, out


class Judged(object):
    """The cases every gate that compares with a reference has, over what a class of a gate says of it: its module, its
    program, the project whose process it runs, two source files, the place each writes its output to and the content of
    that output, the folder of the references and their names, and the options of its floors for the two outputs."""

    MODULE = PROGRAM = PROJECT = PROCESS = DIRECTORIES = SOURCES = PLACE = CONTENT = REFERENCE = NAMES = None
    FLOORS = ()
    ARGS = ("--t3", "--gate-t3")
    REF_OPTIONS = ("--ref",)
    REF = ""  # the folder under the reference the options name
    EARLIER = "--out"  # the option of the folder of the outputs

    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project(self.PROJECT, [self.PROCESS], self.DIRECTORIES)
        for source, name in zip(self.SOURCES, self.NAMES):
            self.source(source)
            g.writes(self.PROGRAM, source, {self.PLACE % name: self.CONTENT})
            g.reference("%s/%s" % (self.REFERENCE, name), self.CONTENT)

    def source(self, rel):
        self.gate.source(rel)

    def judge(self, *args):
        options = [a for option in self.REF_OPTIONS for a in (option, os.path.join(self.gate.ref, *self.REF.split("/")))]
        return self.run_gate(self.MODULE, *(tuple(options) + ("--same-name-list", self.no_same_names) + self.ARGS + args))

    def test_the_outputs_of_the_reference_pass(self):
        code, out = self.judge(*self.FLOORS)
        self.assertEqual(0, code, out)
        self.assertIn("references not produced: 0", out)

    def test_an_output_that_is_not_written_any_more_fails(self):
        # the tool ends well, and with nothing to export: neither says that a reference is left without an output
        for code in (0, 3):
            self.gate.writes(self.PROGRAM, self.SOURCES[1], {}, code)
            result, out = self.judge()
            self.assertEqual(1, result, "exit code %d of the tool: %s" % (code, out))
            self.assertIn("NOT PRODUCED", out)
            self.assertIn(self.NAMES[1], out[out.index("NOT PRODUCED"):])

    def test_a_source_file_the_workspace_does_not_give_any_more_fails(self):
        self.gate.project(self.PROJECT, [self.PROCESS], self.DIRECTORIES.replace("gone/", "gone/no_"))
        result, out = self.judge()
        self.assertEqual(1, result, out)
        self.assertIn("NOT PRODUCED", out)

    def test_a_reference_without_the_folders_of_the_kind_fails_the_floor(self):
        folder = os.path.join(self.gate.ref, *self.REFERENCE.split("/"))
        shutil.rmtree(folder)
        if self.REF:
            os.makedirs(folder)  # the option names the folder itself, which must be there
        result, out = self.judge(*self.FLOORS)
        self.assertEqual(1, result, out)
        self.assertIn("GATE: 0 ", out)

    def test_an_export_that_fails_fails(self):
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {self.PLACE % self.NAMES[1]: self.CONTENT}, 1, err="ERROR: not built\n")
        result, out = self.judge()
        self.assertEqual(1, result, out)

    def test_an_output_an_earlier_run_left_is_not_one_of_this_run(self):
        if not self.EARLIER:
            return
        self.assertEqual(0, self.judge(self.EARLIER, self.out)[0])
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {})
        result, out = self.judge(self.EARLIER, self.out)
        self.assertEqual(1, result, out)
        self.assertIn("NOT PRODUCED", out)


class IgGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = ig_corpus, "pipeline_max_export_ig", "continents/zz", "ig"
    DIRECTORIES = 'IgOtherSourceDirectories = [ "stuff/zz" ]\nIgLandSourceDirectories = [ "gone/zz" ]\n'
    SOURCES = ("stuff/zz/one.max", "gone/zz/two.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "x", "continents/zz/ig_static_other", ("a.ig", "b.ig")
    FLOORS = ("--min-identical", "2")
    REF_OPTIONS = ("--igref",)


class CmbGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = cmb_corpus, "pipeline_max_export_cmb", "continents/zz", "rbank"
    DIRECTORIES = 'RBankCmbSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/one.max", "gone/zz/two.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "x", "continents/zz/rbank_cmb_export", ("a.cmb", "b.cmb")
    FLOORS = ("--min-identical", "2")


class PacsPrimGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = pacs_prim_corpus, "pipeline_max_export_pacs_prim", "ecosystems/zz", "pacs_prim"
    DIRECTORIES = 'PacsPrimSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/a.max", "gone/zz/b.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}", "<x/>", "ecosystems/zz/pacs_prim", ("a.pacs_prim", "b.pacs_prim")
    FLOORS = ("--min-identical", "2")
    EARLIER = None  # each output is a file of the temporary folder named after the run, removed once it is compared

    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project(self.PROJECT, [self.PROCESS], self.DIRECTORIES)
        for source, name in zip(self.SOURCES, self.NAMES):
            g.source(source)
            g.writes(self.PROGRAM, source, {"{-1}": self.CONTENT})
            g.reference("%s/%s" % (self.REFERENCE, name), self.CONTENT)

    def test_an_output_that_is_not_written_any_more_fails(self):
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {}, 3)
        result, out = self.judge()
        self.assertEqual(1, result, out)
        self.assertIn("NOT PRODUCED ecosystems/zz/pacs_prim/b.pacs_prim", out)

    def test_an_export_that_fails_fails(self):
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {}, 1, err="ERROR: not built\n")
        self.assertEqual(1, self.judge()[0])


class VegetGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = veget_corpus, "pipeline_max_export_veget", "ecosystems/zz", "veget"
    DIRECTORIES = 'VegetSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/one.max", "gone/zz/two.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "x", "ecosystems/zz/veget", ("a.veget", "b.veget")
    FLOORS = ("--min-identical", "2")


class ClodGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = clod_corpus, "pipeline_max_export_clod", "common/zz", "clodbank"
    DIRECTORIES = 'ClodSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/one.max", "gone/zz/two.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "x", "common/zz/clod_export", ("a.clod", "b.clod")
    FLOORS = ("--min-floateq", "2")


class ShapeGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = shape_corpus, "pipeline_max_export_shape", "common/zz", "shape"
    DIRECTORIES = 'ShapeSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/one.max", "gone/zz/two.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "x", "common/zz/shape_not_optimized", ("a.shape", "b.shape")
    FLOORS = ("--min-identical", "2")

    def test_a_material_animation_that_is_not_written_any_more_fails(self):
        g = self.gate
        g.writes(self.PROGRAM, self.SOURCES[1], {"{-1}/b.shape": "x", "{--anim-out}/node.anim": "x"})
        g.reference("common/zz/shape_anim/node.anim", "x")
        code, out = self.judge("--min-anims", "1")
        self.assertEqual(0, code, out)
        self.assertEqual(1, self.judge("--min-anims", "2")[0])
        g.writes(self.PROGRAM, self.SOURCES[1], {"{-1}/b.shape": "x"})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED common/zz/shape_anim/node.anim", out)

    def test_a_shape_with_a_coarse_mesh_that_goes_to_the_other_folder_fails(self):
        # (the pipeline takes the shapes with a coarse mesh from their folder: one in the other is a lost output)
        g = self.gate
        g.writes(self.PROGRAM, self.SOURCES[1], {"{-1}/b.shape": "x", "{--coarse-out}/c.shape": "x"})
        g.reference("common/zz/shape_with_coarse_mesh/c.shape", "x")
        code, out = self.judge()
        self.assertEqual(0, code, out)
        g.writes(self.PROGRAM, self.SOURCES[1], {"{-1}/b.shape": "x", "{-1}/c.shape": "x"})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED common/zz/shape_with_coarse_mesh/c.shape", out)


class AnimGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = anim_corpus, "pipeline_max_export_anim", "common/zz", "anim"
    DIRECTORIES = 'AnimSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/a.max", "gone/zz/b.max")
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}", "x", "common/zz/anim_export", ("a.anim", "b.anim")
    FLOORS = ("--min-nonbiped", "1", "--min-biped", "1")
    REF_OPTIONS, REF, EARLIER = ("--ref-direct",), "common/zz/anim_export", "--output"
    PLACE = "{-1}%.0s"  # (the tool is given the file it writes)

    def source(self, rel):
        # b.max is a biped: both kinds are judged by the same conditions
        self.gate.source(rel, biped=rel.endswith("b.max"))

    def test_a_biped_file_with_nothing_to_export_fails(self):
        g = self.gate
        g.writes(self.PROGRAM, self.SOURCES[1], {}, 3)
        os.remove(os.path.join(g.ref, "common", "zz", "anim_export", "b.anim"))
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("T3 GATE FAIL: biped: 1 found nothing to export", out)


class SkelGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = skel_corpus, "pipeline_max_export_skel", "common/zz", "skel"
    DIRECTORIES = 'SkelSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/a.max", "gone/zz/b.max")
    PLACE, REFERENCE, NAMES = "{-1}%.0s", "common/zz/skel", ("a.skel", "b.skel")
    CONTENT = anim_skel_compare_test.skel_bytes(["Bip01", "Bone"]).decode("latin-1")
    FLOORS = ("--min", "biped-skeletons=1", "--min", "nonbiped-skeletons=1", "--min", "biped-drot=2")
    REF_OPTIONS, REF, EARLIER = ("--ref-biped", "--ref-nonbiped"), "common/zz/skel", "--output"

    def source(self, rel):
        self.gate.source(rel, biped=rel.endswith("b.max"))

    def test_a_count_of_bones_below_its_floor_fails(self):
        # (each of the two rigs has two bones equal to the bit)
        self.assertEqual(0, self.judge("--min", "biped-dpos-bit=2", "--min", "nonbiped-invbindpos-bit=2")[0])
        code, out = self.judge("--min", "biped-dpos=3")
        self.assertEqual(1, code, out)
        self.assertIn("GATE: 2 biped bones whose position is that of the reference within 0.02, at least 3 expected", out)

    def test_a_rig_without_a_biped_that_has_other_bones_fails(self):
        self.gate.writes(self.PROGRAM, self.SOURCES[0], {"{-1}": anim_skel_compare_test.skel_bytes(
            ["Bip01", "Other"], bone_map={"Bip01": 0, "Bone": 1}).decode("latin-1")})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("T3 GATE FAIL: nonbiped bone set (count and names) 100%", out)

    def test_a_floor_of_another_count_is_an_error(self):
        code, out = self.gate.run(skel_corpus, ["--min", "biped-size=3"])
        self.assertEqual(2, code, out)
        self.assertIn("--min biped-size=3", out)


class SwtGateTest(Judged, GateTest):
    MODULE, PROGRAM, PROJECT, PROCESS = swt_corpus, "pipeline_max_export_swt", "common/characters", "swt"
    DIRECTORIES = 'SwtSourceDirectories = [ "stuff/zz", "gone/zz" ]\n'
    SOURCES = ("stuff/zz/a.max", "gone/zz/b.max")
    PLACE, REFERENCE, NAMES = "{-1}%.0s", "common/characters/swt", ("a.swt", "b.swt")
    CONTENT = "SKWT\0\0\0\0\0"  # a file of no entry
    FLOORS = ("--min-equal", "2")
    ARGS, REF, EARLIER = (), "common/characters/swt", None


class Listed(object):
    """The cases of a gate with a list of known differences (EXPECTED_DIFFERENCES), on the output of the second source."""

    KEY = WORDS = OTHER = SAME_WORDS = None

    def setUp(self):
        super().setUp()
        self.MODULE.EXPECTED_DIFFERENCES = {self.KEY: self.WORDS}

    def write_second(self, content, code=0):
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {self.PLACE % self.NAMES[1]: content}, code, err="ERROR: not built\n" if code else "")

    def test_the_difference_listed_is_excused(self):
        self.write_second(self.SAME_WORDS)
        code, out = self.judge()
        self.assertEqual(0, code, out)

    def test_another_difference_of_the_same_output_fails(self):
        self.write_second(self.OTHER)
        code, out = self.judge()
        self.assertEqual(1, code, out)

    def test_a_difference_listed_that_is_gone_fails(self):
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("EXPECTED DIFFERENCE GONE", out)

    def test_an_output_listed_whose_export_fails_fails(self):
        self.write_second(self.SAME_WORDS, 1)
        self.assertEqual(1, self.judge()[0])
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {}, -1073741819)
        self.assertEqual(1, self.judge()[0])

    def test_an_output_listed_that_is_not_written_any_more_fails(self):
        self.gate.writes(self.PROGRAM, self.SOURCES[1], {})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED", out)


class LigoGateTest(Judged):
    PROJECT, PROCESS = "ecosystems/zz", "ligo"
    DIRECTORIES = 'LigoMaxSourceDirectory = "gone/zz"\n'
    SOURCES = ("gone/zz/zonematerial-a-b.max", "gone/zz/zonespecial-c.max")

    def setUp(self):
        super().setUp()
        self.gate.source("other/zz/zonematerial-other-x.max")  # (a corpus of no file is skipped, not judged)
        self.listed = self.MODULE.EXPECTED_DIFFERENCES
        self.MODULE.EXPECTED_DIFFERENCES = {}

    def tearDown(self):
        self.MODULE.EXPECTED_DIFFERENCES = self.listed
        super().tearDown()

    def test_a_source_file_the_workspace_does_not_give_any_more_fails(self):
        self.gate.project(self.PROJECT, [self.PROCESS], 'LigoMaxSourceDirectory = "other/zz"\n')
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED", out)


class LigoIgGateTest(LigoGateTest, GateTest):
    MODULE, PROGRAM = ligo_ig_corpus, "pipeline_max_export_ig"
    PLACE, CONTENT, REFERENCE, NAMES = "{--ligo}/%s", "x", "ecosystems/zz/ligo_es/igs", ("a.ig", "b.ig")
    FLOORS = ("--min-identical", "2")


class LigoIgListedTest(Listed, LigoIgGateTest):
    KEY, WORDS, SAME_WORDS, OTHER = ("zz", "b.ig"), ("DIFF y", "VERDICT DIFF"), "y", "z"
    test_the_outputs_of_the_reference_pass = test_an_output_an_earlier_run_left_is_not_one_of_this_run = None


class LigoCmbGateTest(LigoGateTest, GateTest):
    MODULE, PROGRAM = cmb_corpus, "pipeline_max_export_cmb"
    PLACE, CONTENT, REFERENCE, NAMES = "{-1}/%s", "\0" * 8, "ecosystems/zz/ligo_es/cmb", ("a.cmb", "b.cmb")
    FLOORS = ("--min-ligo-identical", "2")
    ARGS = ("--t3", "--gate-t3", "--ligo")

    def setUp(self):
        super().setUp()
        # (the direct tier has a file of its own)
        self.gate.project("continents/yy", ["rbank"], 'RBankCmbSourceDirectories = [ "stuff/yy" ]\n')
        self.gate.source("stuff/yy/direct.max")


class LigoCmbListedTest(Listed, LigoCmbGateTest):
    # (a collision mesh is a count of vertices of three floats, and a count of faces)
    KEY, WORDS = ("ecosystems/zz", "b.cmb"), "1 vertices and 0 faces, the reference 0 and 0"
    SAME_WORDS, OTHER = "\1\0\0\0" + "\0" * 16, "\2\0\0\0" + "\0" * 28
    test_the_outputs_of_the_reference_pass = test_an_output_an_earlier_run_left_is_not_one_of_this_run = None


class ZoneGateTest(LigoGateTest, GateTest):
    MODULE, PROGRAM = zone_corpus, "pipeline_max_export_zone"
    PLACE, CONTENT = "{--ligo}/zones/%s", zone_compare_test.zone_bytes(5).decode("latin-1")
    REFERENCE, NAMES = "ecosystems/zz/ligo_es/zones", ("a-b.zone", "c.zone")
    FLOORS = ("--min-equal", "2")
    EARLIER = "--workdir"

    def setUp(self):
        super().setUp()
        self.gate.reference("ecosystems/zz/smallbank/zz.smallbank", "x")
        self.gate.writes(self.PROGRAM, "other/zz/zonematerial-other-x.max", {})

    def judge(self, *args):
        return super().judge("--smallbanks", self.gate.ref, *args)

    def test_a_ligo_zone_that_is_not_written_any_more_fails(self):
        g = self.gate
        g.reference("ecosystems/zz/ligo_es/zoneligos/a-b.ligozone", "<x/>")
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED ecosystems/zz/ligo_es/zoneligos/a-b.ligozone", out)
        g.writes(self.PROGRAM, self.SOURCES[0], {self.PLACE % "a-b.zone": self.CONTENT, "{--ligo}/zoneligos/a-b.ligozone": "<x/>"})
        self.assertEqual(0, self.judge("--min-equal", "3")[0])

    def test_a_brick_of_which_nothing_is_compared_fails(self):
        # one that writes no zone and has no reference, and one whose zone the reference does not hold
        g = self.gate
        g.source("gone/zz/zonematerial-d-e.max")
        g.writes(self.PROGRAM, "zonematerial-d-e.max", {})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("FAIL zonematerial-d-e.max: no zone of it was compared (it wrote none)", out)
        g.writes(self.PROGRAM, "zonematerial-d-e.max", {self.PLACE % "d-e.zone": self.CONTENT})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("FAIL zonematerial-d-e.max: no zone of it was compared (no reference of zones/d-e.zone)", out)

    def test_a_brick_with_a_capital_in_its_first_word_is_compared(self):
        g = self.gate
        g.source("gone/zz/ZoneMaterial--g-h.max")
        g.writes(self.PROGRAM, "ZoneMaterial--g-h.max", {self.PLACE % "g-h.zone": zone_compare_test.zone_bytes(5, 5).decode("latin-1")})
        g.reference("%s/g-h.zone" % self.REFERENCE, self.CONTENT)
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("DIFF zz/zones/g-h.zone", out)


class ZoneListedTest(Listed, ZoneGateTest):
    KEY, WORDS = ("zz", "zones/c.zone"), "diff 1 bytes differ, the first at 0x30"
    SAME_WORDS, OTHER = (zone_compare_test.zone_bytes(5, n).decode("latin-1") for n in (5, 0x505))
    test_the_outputs_of_the_reference_pass = test_an_output_an_earlier_run_left_is_not_one_of_this_run = None
    test_a_ligo_zone_that_is_not_written_any_more_fails = None


def tga(value):
    """A picture of one pixel."""
    return "\0\0\2" + "\0" * 9 + "\1\0\1\0\30\0" + chr(value) * 3


def log(light):
    return "o_x_0.tga :\n\t%s (group 0, animation \"\")\n" % light


class LightmapGateTest(GateTest):
    """Two files of a project, each with a receiver of its own, and the lightmapper on the scene of each."""

    REF = "ecosystems/zz/shape_lightmap_not_optimized/"

    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project("ecosystems/zz", ["shape"], 'ShapeSourceDirectories = [ "stuff/zz" ]\n')
        for stem, node in (("one", "Wall"), ("other", "Roof")):
            g.source("stuff/zz/%s.max" % stem)
            self.scene(stem, {node: tga(9)})
            g.reference("ecosystems/zz/shape_not_optimized/%s.shape" % node.lower(), node)
            g.reference(self.REF + "o_%s_0.tga" % node.lower(), tga(9))
            g.reference(self.REF + "%s_%s.txt" % (stem, node), log("Sun"))

    def scene(self, stem, receivers, shape=None, light="Sun", code=0):
        """The export of a file and the lightmapper on its scene: {node of a receiver: its lightmap, None for one it does
        not write}."""
        g = self.gate
        shapes = dict((node, shape or node) for node in receivers)
        g.writes("pipeline_max_export_shape", stem + ".max",
                 dict([("{--lm-scene}/%s.lmscene" % stem, "x")] + [("{%d}/%s.shape" % (-3, n.lower()), "unmapped") for n in shapes]), code,
                 err="ERROR: not built\n" if code else "")
        files = dict(("{-1}/%s.shape" % n.lower(), text) for n, text in shapes.items())
        files.update(("{--lightmaps}/o_%s_0.tga" % n.lower(), picture) for n, picture in receivers.items() if picture)
        files.update(("{--lightmaps}/%s_%s.txt" % (stem, n), log(light)) for n in receivers)
        g.writes("shape_lightmapper", stem + ".lmscene", files, out="".join("RECV '%s' geom '%s' verts=3\n" % (n, n) for n in receivers))

    def judge(self, *args):
        return self.run_gate(lightmap_corpus, "--ref", self.gate.ref, "--same-name-list", self.no_same_names, "--gate", *args)

    def test_the_outputs_of_the_reference_pass(self):
        code, out = self.judge("--min-scenes", "2", "--min-receivers", "2", "--min-lightmaps", "2", "--min-logs", "2")
        self.assertEqual(0, code, out)
        self.assertIn("references not produced: 0", out)

    def test_a_lightmap_that_is_not_written_any_more_fails(self):
        self.scene("other", {"Roof": None})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("TGA MISSING o_roof_0.tga (ecosystems/zz)", out)
        self.assertIn("NOT PRODUCED ecosystems/zz/shape_lightmap_not_optimized/o_roof_0.tga", out)

    def test_a_receiver_lost_from_its_scene_fails(self):
        self.scene("other", {})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("NOT PRODUCED ecosystems/zz/shape_lightmap_not_optimized/o_roof_0.tga", out)
        self.assertIn("NOT PRODUCED ecosystems/zz/shape_lightmap_not_optimized/other_Roof.txt", out)
        self.assertIn("GATE: 1 shapes of receivers equal to their reference, at least 2 expected", self.judge("--min-receivers", "2")[1])

    def test_an_export_that_fails_is_no_file_without_receivers(self):
        g = self.gate
        g.writes("pipeline_max_export_shape", "other.max", {}, 1, err="ERROR: a light is not read\n")
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("EXPORT FAIL stuff/zz/other.max: exit code 1: ERROR: a light is not read", out)
        # one the list gives is excused, and what the file does not write is still missing
        listed = os.path.join(g.root, "expected.txt")
        with open(listed, "w") as f:
            f.write("shape:stuff/zz/other.max\n")
        code, out = self.judge("--expected-tool-failures", listed)
        self.assertEqual(1, code, out)
        self.assertNotIn("EXPORT FAIL", out)
        self.assertIn("NOT PRODUCED", out)
        self.scene("other", {"Roof": tga(9)}, code=1)
        self.assertEqual(0, self.judge("--expected-tool-failures", listed)[0])
        self.scene("other", {"Roof": tga(9)})
        code, out = self.judge("--expected-tool-failures", listed)
        self.assertEqual(1, code, out)
        self.assertIn("EXPORT DID NOT FAIL (listed without '?') stuff/zz/other.max", out)

    def test_of_a_shape_two_files_write_the_first_files_outputs_are_compared(self):
        # other.max writes the shape of one.max too, elsewhere in the light: the reference holds one.max's copies, as the
        # export script skips a shape an earlier file wrote, with its lightmaps and logs
        with open(self.no_same_names, "w") as f:
            f.write("lightmap:ecosystems/zz:o_wall_0.tga: stuff/zz/one.max; stuff/zz/other.max\n")
        self.gate.writes("pipeline_max_export_shape", "other.max", {})
        self.scene("other", {"Roof": tga(9), "Wall": tga(200)}, light="Moon")
        g = self.gate
        g.reference(self.REF + "other_Roof.txt", log("Moon"))
        code, out = self.judge("--min-lightmaps", "2")
        self.assertEqual(0, code, out)
        self.assertIn("later-copies         3\n", out)
        self.assertIn("(compared here: the copy of stuff/zz/one.max", out)
        # the first file's copy is not excused
        self.scene("one", {"Wall": tga(200)})
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("TGA DIFF o_wall_0.tga (ecosystems/zz)", out)
        self.assertIn("GATE: tga-diff 1, at most 0 expected", out)

    def test_a_shape_is_repacked_by_the_verdict_of_the_mask_alone(self):
        # (the stub's mask compares as its compare does: a shape that differs is no repacked one, whatever its details)
        self.scene("other", {"Roof": tga(9)}, shape="  VB value 0: 3 comps differ, maxAbs 5e-05\n  VB value 3: 3 comps differ, maxAbs 0.5")
        code, out = self.judge()
        self.assertEqual(1, code, out)
        self.assertIn("SHAPE DIFF roof.shape", out)


class GltfGateTest(GateTest):
    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project("continents/zz", ["shape", "ig"], 'ShapeSourceDirectories = [ "stuff/zz" ]\nIgOtherSourceDirectories = [ "stuff/zz" ]\n')
        g.source("stuff/zz/one.max")
        g.writes("pipeline_max_export_shape", "one.max", {"{-1}/a.shape": "a", "{-1}/b.shape": "b"})
        g.writes("pipeline_max_export_ig", "one.max", {"{-1}/a.ig": "a"})
        g.writes("pipeline_max_export_gltf", "one.max", {"{-1}/one.gltf": "{}"})
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a", "{-d}/b.shape": "b", "{--ig-dst}/a.ig": "a"})

    def gltf_gate(self, *args):
        return self.run_gate(gltf_corpus, "--smallbanks", self.gate.ref, "--gate", *args)

    def test_two_routes_that_write_the_same_pass(self):
        code, out = self.gltf_gate("--min-identical", "2", "--min-igs", "1")
        self.assertEqual(0, code, out)
        self.assertIn("2 byte-identical shapes + 1 byte-identical igs", out)

    def test_an_instance_group_both_routes_lose_fails_its_floor(self):
        g = self.gate
        g.writes("pipeline_max_export_ig", "one.max", {}, 3)
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a", "{-d}/b.shape": "b"})
        code, out = self.gltf_gate("--min-identical", "2", "--min-igs", "1")
        self.assertEqual(1, code, out)
        self.assertIn("GATE: 0 instance groups byte-identical by both routes, at least 1 expected", out)

    def test_a_shape_the_gltf_route_loses_fails(self):
        self.gate.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a", "{--ig-dst}/a.ig": "a"})
        code, out = self.gltf_gate()
        self.assertEqual(1, code, out)
        self.assertIn("DIRECT-ONLY continents/zz:one.max:b.shape", out)

    def test_an_output_an_earlier_run_left_is_not_one_of_this_run(self):
        g = self.gate
        # a run whose routes differ leaves its folders with --keep-diff
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "other", "{-d}/b.shape": "b", "{--ig-dst}/a.ig": "a"})
        self.assertEqual(1, self.gltf_gate("--out", self.out, "--keep-diff")[0])
        g.writes("pipeline_max_export_shape", "one.max", {"{-1}/a.shape": "a"})
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a", "{--ig-dst}/a.ig": "a"})
        code, out = self.gltf_gate("--out", self.out)
        self.assertIn("1 byte-identical shapes", out)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, warnings="ignore").result.wasSuccessful() else 1)
