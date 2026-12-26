#!/usr/bin/env python3
"""Tests of the judgment of the gates, each run whole on stub programs, a made-up graphics folder, workspace and reference
(gate_stubs.py): what an earlier run left in the folder of the outputs is no output of this run.

  gates_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import cmb_corpus
import gate_stubs
import gltf_corpus
import ig_corpus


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


class IgGateTest(GateTest):
    ARGS = ("--t3", "--gate-t3")

    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project("continents/zz", ["ig"], 'IgOtherSourceDirectories = [ "stuff/zz" ]\n')
        g.source("stuff/zz/one.max")
        g.writes("pipeline_max_export_ig", "one.max", {"{-1}/a.ig": "a", "{-1}/b.ig": "b"})
        for name in ("a", "b"):
            g.reference("continents/zz/ig_static_other/%s.ig" % name, name)

    def ig_gate(self, *args):
        return self.run_gate(ig_corpus, "--igref", self.gate.ref, "--same-name-list", self.no_same_names, *(self.ARGS + args))

    def test_the_outputs_of_the_reference_pass(self):
        code, out = self.ig_gate()
        self.assertEqual(0, code, out)
        self.assertIn("2 byte-identical, 0 uninit-bytes-only, 0 differ, 0 without ref", out)

    def test_an_output_an_earlier_run_left_is_not_one_of_this_run(self):
        self.assertEqual(0, self.ig_gate("--out", self.out)[0])
        self.gate.writes("pipeline_max_export_ig", "one.max", {"{-1}/a.ig": "a"})
        code, out = self.ig_gate("--out", self.out)
        self.assertIn("1 byte-identical", out)


class CmbGateTest(GateTest):
    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project("continents/zz", ["rbank"], 'RBankCmbSourceDirectories = [ "stuff/zz" ]\n')
        g.source("stuff/zz/one.max")
        g.writes("pipeline_max_export_cmb", "one.max", {"{-1}/a.cmb": "a", "{-1}/b.cmb": "b"})
        for name in ("a", "b"):
            g.reference("continents/zz/rbank_cmb_export/%s.cmb" % name, name)

    def cmb_gate(self, *args):
        return self.run_gate(cmb_corpus, "--ref", self.gate.ref, "--same-name-list", self.no_same_names, "--t3", "--gate-t3", *args)

    def test_the_outputs_of_the_reference_pass(self):
        code, out = self.cmb_gate()
        self.assertEqual(0, code, out)
        self.assertIn("T3 direct: 2 byte-identical, 0 within float tolerance, 0 differ, 0 without ref, 0 export failures", out)

    def test_an_output_an_earlier_run_left_is_not_one_of_this_run(self):
        self.assertEqual(0, self.cmb_gate("--out", self.out)[0])
        self.gate.writes("pipeline_max_export_cmb", "one.max", {"{-1}/a.cmb": "a"})
        code, out = self.cmb_gate("--out", self.out)
        self.assertIn("T3 direct: 1 byte-identical", out)


class GltfGateTest(GateTest):
    def setUp(self):
        GateTest.setUp(self)
        g = self.gate
        g.project("continents/zz", ["shape"], 'ShapeSourceDirectories = [ "stuff/zz" ]\n')
        g.source("stuff/zz/one.max")
        g.writes("pipeline_max_export_shape", "one.max", {"{-1}/a.shape": "a", "{-1}/b.shape": "b"})
        g.writes("pipeline_max_export_gltf", "one.max", {"{-1}/one.gltf": "{}"})
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a", "{-d}/b.shape": "b"})

    def gltf_gate(self, *args):
        return self.run_gate(gltf_corpus, "--smallbanks", self.gate.ref, "--gate", *args)

    def test_two_routes_that_write_the_same_pass(self):
        code, out = self.gltf_gate()
        self.assertEqual(0, code, out)
        self.assertIn("2 byte-identical shapes", out)

    def test_an_output_an_earlier_run_left_is_not_one_of_this_run(self):
        g = self.gate
        # a run whose routes differ leaves its folders with --keep-diff
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "other", "{-d}/b.shape": "b"})
        self.assertEqual(1, self.gltf_gate("--out", self.out, "--keep-diff")[0])
        g.writes("pipeline_max_export_shape", "one.max", {"{-1}/a.shape": "a"})
        g.writes("mesh_export", "one.gltf", {"{-d}/a.shape": "a"})
        code, out = self.gltf_gate("--out", self.out)
        self.assertIn("1 byte-identical shapes", out)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, warnings="ignore").result.wasSuccessful() else 1)
