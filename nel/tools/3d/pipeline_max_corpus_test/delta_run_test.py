#!/usr/bin/env python3
"""Tests of delta_run.py: the comparison of two folders of outputs, of the exit codes and of the messages of two runs, a
run of each input with two folders of stub programs, whole runs (one that exports nothing proves nothing), and the
command line each kind takes from its gate, as the glTF scripts do.

  delta_run_test.py

Needs no binaries and no asset checkout. Exit 0 when every case holds, 1 otherwise.
"""

import argparse
import contextlib
import inspect
import io
import os
import shutil
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import anim_corpus, clod_corpus, cmb_corpus, ig_corpus, ligo_ig_corpus, pacs_prim_corpus, shape_corpus, skel_corpus
import swt_corpus, veget_corpus, zone_corpus
import delta_run
import gate_stubs

# A stub program: writes its first argument's folder full of what the file "content" beside it says, prints the path of
# its own folder, and exits with the code the file "code" beside it says.
STUB = """import os, sys
here = os.path.dirname(os.path.abspath(__file__))
folder = sys.argv[1]
content = open(os.path.join(here, "content"), "rb").read()
open(os.path.join(folder, "out.bin"), "wb").write(content)
if content == b"extra":
    open(os.path.join(folder, "extra.bin"), "wb").write(b"x")
print("written by " + here)
sys.stderr.write("into " + folder + "\\n")
sys.exit(int(open(os.path.join(here, "code")).read()))
"""

STUB_KIND = delta_run.Kind("stub.py", lambda roots: [],
                           lambda program, path, extra, folder, roots: [sys.executable, "-I", program, folder])


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


class Folders(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="delta_run_test_")

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)


class CompareTreesTest(Folders):
    def test_the_same_files_give_nothing(self):
        for side in ("a", "b"):
            write(os.path.join(self.tmp, side, "x.shape"), b"123")
            write(os.path.join(self.tmp, side, "sub", "y.anim"), b"45")
        self.assertEqual(delta_run.compare_trees(os.path.join(self.tmp, "a"), os.path.join(self.tmp, "b")), [])

    def test_a_byte_that_differs_is_said_with_its_offset(self):
        write(os.path.join(self.tmp, "a", "sub", "x.shape"), b"12345")
        write(os.path.join(self.tmp, "b", "sub", "x.shape"), b"12x45")
        self.assertEqual(delta_run.compare_trees(os.path.join(self.tmp, "a"), os.path.join(self.tmp, "b")),
                         ["file differs: sub/x.shape (5 vs 5 bytes, first difference at byte 2)"])

    def test_a_file_of_one_side_only_is_said(self):
        write(os.path.join(self.tmp, "a", "x.shape"), b"1")
        write(os.path.join(self.tmp, "b", "y.shape"), b"1")
        self.assertEqual(delta_run.compare_trees(os.path.join(self.tmp, "a"), os.path.join(self.tmp, "b")),
                         ["only with the base: x.shape", "only with the new: y.shape"])

    def test_a_shorter_file_differs_where_it_ends(self):
        write(os.path.join(self.tmp, "a", "x"), b"123")
        write(os.path.join(self.tmp, "b", "x"), b"1234")
        self.assertEqual(delta_run.compare_trees(os.path.join(self.tmp, "a"), os.path.join(self.tmp, "b")),
                         ["file differs: x (3 vs 4 bytes, first difference at byte 3)"])


class MessagesTest(unittest.TestCase):
    def test_the_folder_of_the_programs_is_written_bin(self):
        folder = os.path.join("X:" + os.sep, "some", "bin")
        text = ("ERROR in %s and %s\r\n" % (os.path.join(folder, "tool.exe"), folder.replace("\\", "/") + "/tool.exe"))
        self.assertEqual(delta_run.normalized(text.encode(), folder), "ERROR in <bin>%stool.exe and <bin>/tool.exe\n" % os.sep)

    def test_the_first_line_that_differs_is_said(self):
        self.assertIsNone(delta_run.compare_messages("standard error", "a\nb\n", "a\nb\n"))
        self.assertEqual(delta_run.compare_messages("standard error", "a\nb\n", "a\nc\n"),
                         "standard error differs at line 2: base 'b', new 'c'")
        self.assertEqual(delta_run.compare_messages("standard output", "a\n", "a\nmore\n"),
                         "standard output differs at line 2: base '', new 'more'")


class RunInputTest(Folders):
    def stub_folder(self, name, content, code):
        folder = os.path.join(self.tmp, name)
        write(os.path.join(folder, "stub.py"), STUB.encode())
        write(os.path.join(folder, "content"), content)
        write(os.path.join(folder, "code"), str(code).encode())
        return folder

    def run_input(self, base, new, keep_diff=False):
        work = os.path.join(self.tmp, "work")
        os.makedirs(work, exist_ok=True)
        return delta_run.run_input(STUB_KIND, 7, "in.max", None, None, base, new, work, keep_diff)

    def test_two_programs_that_write_the_same_give_nothing_and_leave_nothing(self):
        # (each prints the path of its own folder: the messages compare with the folder written <bin>)
        lines, code, written = self.run_input(self.stub_folder("base", b"1", 0), self.stub_folder("new", b"1", 0))
        self.assertEqual((lines, code, written), ([], 0, 1))
        self.assertEqual(os.listdir(os.path.join(self.tmp, "work")), [])

    def test_an_output_that_differs_is_said_and_kept_with_keep_diff(self):
        lines, code, written = self.run_input(self.stub_folder("base", b"1", 0), self.stub_folder("new", b"2", 0),
                                              keep_diff=True)
        self.assertEqual(lines, ["file differs: out.bin (1 vs 1 bytes, first difference at byte 0)"])
        self.assertEqual(sorted(os.listdir(os.path.join(self.tmp, "work"))), ["f7.base", "f7.new"])

    def test_an_output_of_one_side_and_an_exit_code_that_differ_are_said(self):
        lines, code, written = self.run_input(self.stub_folder("base", b"1", 0), self.stub_folder("new", b"extra", 1))
        self.assertEqual(lines, ["only with the new: extra.bin",
                                 "file differs: out.bin (1 vs 5 bytes, first difference at byte 0)", "exit code 0 vs 1"])
        self.assertEqual((code, written), (0, 1))
        self.assertEqual(os.listdir(os.path.join(self.tmp, "work")), [])

    def test_both_sides_write_into_the_same_folder(self):
        # (the standard error names the folder the program writes into: the same for both)
        lines, code, written = self.run_input(self.stub_folder("base", b"1", 3), self.stub_folder("new", b"1", 3))
        self.assertEqual((lines, code, written), ([], 3, 1))


class MainTest(unittest.TestCase):
    """Whole runs of the kind ig, with the stub programs of gate_stubs.py in two folders."""

    def setUp(self):
        self.gate = gate_stubs.Gate()
        g = self.gate
        g.project("continents/zz", ["ig"], 'IgOtherSourceDirectories = [ "stuff/zz" ]\n')
        for name in ("one", "two"):
            g.source("stuff/zz/%s.max" % name)
        self.kind = delta_run.KINDS["ig"]
        self.program, self.kind.program = self.kind.program, "pipeline_max_export_ig" + gate_stubs.SUFFIX

    def tearDown(self):
        self.kind.program = self.program
        self.gate.close()

    def delta(self):
        g = self.gate
        new = os.path.join(g.root, "new")
        shutil.rmtree(new, ignore_errors=True)
        shutil.copytree(g.bin, new)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = delta_run.main(["--kind", "ig", "--base", g.bin, "--new", new, "--graphics", g.graphics, "--workspace", g.workspace,
                                   "--work", os.path.join(g.root, "work")])
        return code, out.getvalue()

    def test_a_run_that_exports_and_finds_nothing_is_a_proof(self):
        self.gate.writes("pipeline_max_export_ig", "one.max", {"{-1}/a.ig": "x"})
        code, out = self.delta()
        self.assertEqual(0, code, out)
        self.assertIn("2 the same, 0 differ", out)
        self.assertIn("1 files written with the base; exit codes of the base: 0: 1, 3: 1", out)

    def test_programs_that_do_not_start_prove_nothing(self):
        # (0xC0000135, the code of a program whose libraries are not found; it says and writes nothing)
        for name in ("one.max", "two.max"):
            self.gate.writes("pipeline_max_export_ig", name, {}, 0xC0000135 - (1 << 32))
        code, out = self.delta()
        self.assertEqual(2, code, out)
        self.assertIn("the delta run proves nothing: no input was exported with the base", out)

    def test_a_run_that_writes_no_file_proves_nothing(self):
        self.gate.writes("pipeline_max_export_ig", "one.max", {})
        code, out = self.delta()
        self.assertEqual(2, code, out)
        self.assertIn("the delta run proves nothing: no file was written with the base", out)

    def test_the_pointers_of_git_lfs_are_no_input(self):
        g = self.gate
        g.writes("pipeline_max_export_ig", "one.max", {"{-1}/a.ig": "x"})
        with open(os.path.join(g.graphics, "stuff", "zz", "two.max"), "wb") as f:
            f.write(b"version https://git-lfs")
        code, out = self.delta()
        self.assertEqual(0, code, out)
        self.assertIn("1 inputs are no OLE files (git-lfs pointers) and are left out", out)
        self.assertIn("1 inputs, 1 the same", out)
        with open(os.path.join(g.graphics, "stuff", "zz", "one.max"), "wb") as f:
            f.write(b"version https://git-lfs")
        self.assertEqual(2, self.delta()[0])


class CommandsTest(unittest.TestCase):
    MODULES = (anim_corpus, clod_corpus, cmb_corpus, ig_corpus, ligo_ig_corpus, pacs_prim_corpus, shape_corpus, skel_corpus,
               swt_corpus, veget_corpus, zone_corpus)

    def test_the_frame_is_an_argument_of_every_command_of_a_tool_that_takes_one(self):
        for module in self.MODULES:
            spec = inspect.getfullargspec(module.export_command)
            if module in (anim_corpus, swt_corpus):  # what these write does not depend on a frame
                self.assertNotIn("frame", spec.args, module.__name__)
                continue
            words = ["w%d" % n for n in range(len(spec.args) - len(spec.defaults))]
            self.assertEqual(["w0", "--frame", "0"], module.export_command(*words)[:3], module.__name__)
            self.assertNotIn("--frame", module.export_command(*words, frame=()), module.__name__)
            self.assertEqual([w for w in module.export_command(*words) if w not in ("--frame", "0")],
                             module.export_command(*words, frame=()), module.__name__)

    def test_the_gltf_scripts_write_no_command_line_of_an_exporter(self):
        # (they call export_command of the gates: an option added there reaches them)
        for name, own in (("gltf_corpus.py", 1), ("gltf_props_route.py", 0)):  # (gltf_corpus.py has that of the converter)
            with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), name), encoding="utf-8") as f:
                text = f.read()
            self.assertEqual(own, text.count('"--db"') + text.count("'--db'"), name)
            for word in ("coarse-out", "lm-scene", "ligo", "bank"):
                self.assertNotIn('"--%s"' % word, text, name)
                self.assertNotIn("'--%s'" % word, text, name)


class KindsTest(Folders):
    def test_each_kind_runs_its_tool_from_the_folder_on_the_input(self):
        roots = argparse.Namespace(graphics=os.path.join(self.tmp, "graphics"), workspace=os.path.join(self.tmp, "ws"),
                                   smallbanks=os.path.join(self.tmp, "banks"))
        for name, kind in sorted(delta_run.KINDS.items()):
            self.assertTrue(kind.program.startswith("pipeline_max_export_"), name)
            folder = os.path.join(self.tmp, "out", name)
            os.makedirs(folder)
            program = os.path.join(self.tmp, "bin", kind.program)
            path = os.path.join(roots.graphics, "x", "zonematerial-a-b.max")
            extra = "desert" if name == "zone" else None
            args = kind.command(program, path, extra, folder, roots)
            self.assertEqual(args[0], program, name)
            self.assertIn(path, args, name)
            self.assertTrue(any(a == folder or a.startswith(folder + os.sep) for a in args), name)

    def test_the_kinds_whose_tool_looks_files_up_give_it_the_graphics_folder(self):
        roots = argparse.Namespace(graphics=os.path.join(self.tmp, "graphics"), workspace=os.path.join(self.tmp, "ws"),
                                   smallbanks=os.path.join(self.tmp, "banks"))
        for name in ("shape", "lmscene", "ig", "ligo_ig", "cmb", "cmb_ligo", "clod", "veget", "gltf"):
            folder = os.path.join(self.tmp, "out", name)
            os.makedirs(folder)
            args = delta_run.KINDS[name].command("program", os.path.join(roots.graphics, "x.max"), None, folder, roots)
            self.assertIn("--db", args, name)
            self.assertEqual(args[args.index("--db") + 1], roots.graphics, name)

    def test_each_kind_says_what_its_sources_leave_out(self):
        self.assertEqual(sorted(delta_run.KINDS), sorted(delta_run.SOURCES))

    def test_each_kind_finds_no_input_in_empty_folders(self):
        roots = argparse.Namespace(graphics=self.tmp, workspace=self.tmp, smallbanks=self.tmp)
        for name, kind in sorted(delta_run.KINDS.items()):
            self.assertEqual(kind.inputs(roots), [], name)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
