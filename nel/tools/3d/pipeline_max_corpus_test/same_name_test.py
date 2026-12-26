#!/usr/bin/env python3
"""Tests of same_name.py: the outputs of one name several source files of a project write, the ASSET ERROR line that says
one, the list of the known cases (same_name_outputs.txt) and how a run is held against it.

  same_name_test.py

Writes its lists in the system's temporary folder; needs no binaries and no asset checkout. Exit 0 when every case
holds, 1 otherwise.
"""

import contextlib
import io
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import same_name


def write_list(folder, text):
    path = os.path.join(folder, "list.txt")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    return path


class FindTest(unittest.TestCase):
    def test_an_output_two_files_of_a_project_write_is_a_case_with_its_writers_in_order(self):
        cases = same_name.find([
            ("shape", "common/objects", "Same.shape", "stuff/b.max"),
            ("shape", "common/objects", "one.shape", "stuff/b.max"),
            ("shape", "common/objects", "same.shape", "stuff/a.max"),
        ])
        # (the names are taken without case, the output named as its first writer names it)
        self.assertEqual([("shape", "common/objects", "Same.shape", ["stuff/b.max", "stuff/a.max"])], cases)

    def test_one_file_naming_an_output_twice_is_no_case(self):
        self.assertEqual([], same_name.find([("ig", "common/construction", "x.ig", "stuff/a.max"),
                                             ("ig", "common/construction", "X.ig", "stuff/a.max")]))

    def test_other_projects_and_other_kinds_are_other_outputs(self):
        self.assertEqual([], same_name.find([
            ("shape", "common/objects", "x.shape", "stuff/a.max"),
            ("shape", "common/sfx", "x.shape", "stuff/b.max"),
            ("shape_coarse", "common/objects", "x.shape", "stuff/c.max"),
            ("shape_anim", "common/objects", "x.shape", "stuff/d.max"),
        ]))

    def test_every_writer_of_an_output_is_named_once(self):
        cases = same_name.find([("shape_anim", "common/objects", "Sun.anim", w) for w in ("a.max", "b.max", "a.max", "c.max")])
        self.assertEqual([("shape_anim", "common/objects", "Sun.anim", ["a.max", "b.max", "c.max"])], cases)

    def test_outputs_named_after_their_files_meet_where_two_folders_hold_files_of_one_name(self):
        graphics = os.path.join(os.sep, "graphics")
        written = same_name.named_after_files("anim", ".anim", [
            ("common/characters", os.path.join(graphics, "male", "tr_hom_magie.max")),
            ("common/characters", os.path.join(graphics, "female", "tr_hom_magie.max")),
            ("common/characters", os.path.join(graphics, "female", "tr_hof_magie.max")),
        ], graphics)
        self.assertEqual(("anim", "common/characters", "tr_hom_magie.anim", "male/tr_hom_magie.max"), written[0])
        self.assertEqual([("anim", "common/characters", "tr_hom_magie.anim", ["male/tr_hom_magie.max", "female/tr_hom_magie.max"])],
                         same_name.find(written))


class ErrorLineTest(unittest.TestCase):
    def test_the_error_names_the_output_its_project_every_writer_and_what_to_do(self):
        line = same_name.error_line("shape_anim", "common/objects", "Sun.anim", ["a/x.max", "b/y.max"])
        self.assertTrue(line.startswith("ASSET ERROR: the default animation 'Sun.anim' of common/objects is written by 2 "
                                        "source files (a/x.max; b/y.max)"), line)
        self.assertIn("depends on the order of the export", line)
        self.assertTrue(line.endswith("give the output one source file"), line)

    def test_the_copy_compared_is_said_where_a_script_compares_one(self):
        line = same_name.error_line("shape", "common/objects", "x.shape", ["a.max", "b.max"], "a.max")
        self.assertIn("compared here: the copy of a.max, the one a run of the export process leaves in the reference", line)

    def test_every_kind_has_its_words(self):
        for kind in same_name.KINDS:
            self.assertTrue(same_name.error_line(kind, "p/q", "n", ["a", "b"]).startswith("ASSET ERROR: the "))


class ListTest(unittest.TestCase):
    def test_a_line_gives_kind_project_output_and_writers(self):
        with tempfile.TemporaryDirectory() as folder:
            listed, error = same_name.read(write_list(folder, "# comment\n\nshape_anim:common/objects:Sun.anim: a/x.max; b/y.max  # why\n"))
        self.assertIsNone(error)
        self.assertEqual({("shape_anim", "common/objects", "sun.anim"): ["a/x.max", "b/y.max"]}, dict(listed))

    def test_a_line_that_is_not_a_case_is_an_error_with_its_place(self):
        for text in ("shapes:common/objects:x.shape: a.max; b.max\n",  # no such kind
                     "shape:common/objects:x.shape: a.max\n",  # one writer
                     "shape:common/objects:x.shape\n",  # no writers
                     "shape:common/objects:x.shape: a.max; \n"):  # an empty writer
            with tempfile.TemporaryDirectory() as folder:
                listed, error = same_name.read(write_list(folder, "# comment\n" + text))
            self.assertIsNone(listed)
            self.assertIn("list.txt:2:", error)

    def test_the_list_beside_the_scripts_reads(self):
        listed, error = same_name.read(same_name.LIST)
        self.assertIsNone(error)
        for kind, project, output in listed:
            self.assertIn(kind, same_name.KINDS)


class CheckTest(unittest.TestCase):
    CASE = ("shape", "common/objects", "X.shape", ["a.max", "b.max"])
    LISTED = {("shape", "common/objects", "x.shape"): ["a.max", "b.max"]}

    def test_a_listed_case_is_said_and_fails_nothing(self):
        lines, failures = same_name.check([self.CASE], self.LISTED, ("shape",), True)
        self.assertEqual(0, failures)
        self.assertEqual(1, len(lines))
        self.assertTrue(lines[0].startswith("ASSET ERROR: the shape 'X.shape' of common/objects"))

    def test_a_case_the_list_does_not_give_fails(self):
        lines, failures = same_name.check([self.CASE], {}, ("shape",), True)
        self.assertEqual(1, failures)
        self.assertTrue(lines[1].startswith("SAME NAME NOT LISTED: shape:common/objects:X.shape"), lines)

    def test_a_case_listed_with_other_writers_fails(self):
        lines, failures = same_name.check([("shape", "common/objects", "x.shape", ["a.max", "b.max", "c.max"])], self.LISTED,
                                          ("shape",), True)
        self.assertEqual(1, failures)
        self.assertTrue(lines[1].startswith("SAME NAME OTHER WRITERS:"), lines)
        # (the writers are taken without case and in any order)
        self.assertEqual(0, same_name.check([("shape", "common/objects", "x.shape", ["B.max", "a.max"])], self.LISTED,
                                            ("shape",), True)[1])

    def test_a_listed_case_that_is_gone_fails_a_run_over_the_whole_corpus(self):
        lines, failures = same_name.check([], self.LISTED, ("shape",), True)
        self.assertEqual(1, failures)
        self.assertTrue(lines[0].startswith("SAME NAME GONE: shape:common/objects:x.shape"), lines)

    def test_a_listed_case_not_seen_is_not_gone_in_a_run_over_part_of_the_corpus(self):
        self.assertEqual(([], 0), same_name.check([], self.LISTED, ("shape",), False))

    def test_a_listed_case_of_a_kind_the_script_does_not_check_is_not_its_business(self):
        self.assertEqual(([], 0), same_name.check([], self.LISTED, ("ig",), True))

    def test_the_report_prints_the_cases_and_counts_the_failures(self):
        with tempfile.TemporaryDirectory() as folder:
            path = write_list(folder, "shape:common/objects:x.shape: a.max; b.max\nig:common/construction:g.ig: c.max; d.max\n")
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                failures = same_name.report([("shape", "common/objects", "x.shape", "a.max"),
                                             ("shape", "common/objects", "x.shape", "b.max"),
                                             ("shape", "common/objects", "y.shape", "a.max"),
                                             ("shape", "common/objects", "y.shape", "c.max")], path, ("shape",), True)
        self.assertEqual(1, failures)  # y.shape is not listed; the ig is another script's
        text = out.getvalue()
        self.assertIn("outputs of one name more than one source file of a project writes: 2 (1 failures against the list)", text)
        self.assertIn("SAME NAME NOT LISTED: shape:common/objects:y.shape", text)

    def test_a_list_that_does_not_read_fails_the_run(self):
        with tempfile.TemporaryDirectory() as folder:
            path = write_list(folder, "nonsense\n")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(1, same_name.report([], path, ("shape",), True))


class FirstWritersTest(unittest.TestCase):
    def test_the_first_source_in_the_order_of_the_corpus(self):
        written = [("shape", "p", "A.shape", "one.max"), ("shape", "p", "a.shape", "two.max"), ("shape", "q", "a.shape", "two.max"),
                   ("shape_coarse", "p", "a.shape", "three.max"), ("shape", "p", "b.shape", "two.max")]
        self.assertEqual({("shape", "p", "a.shape"): "one.max", ("shape", "q", "a.shape"): "two.max",
                          ("shape_coarse", "p", "a.shape"): "three.max", ("shape", "p", "b.shape"): "two.max"},
                         same_name.first_writers(written))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
