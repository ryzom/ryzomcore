#!/usr/bin/env python3
"""Tests of veget_parse.py, the parsed comparison of .veget files: files are built here (the CVegetableShape serial with
its vertex buffer, as veget_parse.py reads it) and compared as veget_corpus.py compares an export with its reference.
Also the folder the export of each file of veget_corpus.py writes into (export_folder).

  veget_parse_test.py

Needs no binaries and no asset checkout; exit 0 when every case holds, 1 otherwise.
"""

import os
import struct
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import veget_corpus
import veget_parse

NAN = float("nan")
INF = float("inf")

# a vertex buffer with Position (Float3) and Normal (Float3): value flags 0x0003, value types 7 (Float3)
FLAGS = 0x0003
FLOAT3 = 7


def veget_bytes(vertices, indices, version=1, vb_version=2, header_version=4, subset_version=2, best_sided=0):
    """vertices: [(position, normal)] of three floats each; indices: the triangle indices."""
    b = bytearray()
    b += bytes([version]) + b"NEL__VEGETABLE__" + bytes([1, 0, 1, 0]) + struct.pack("<i", 2)
    b += bytes([vb_version, header_version]) + struct.pack("<H", FLAGS)
    b += bytes([FLOAT3] * 2 + [0] * 14)
    b += struct.pack("<I", len(vertices))
    if header_version >= 2:
        b += bytes([0])
    if header_version >= 3:
        b += struct.pack("<i", 0) + struct.pack("<I", 4) + b"name"
    b += bytes([subset_version])
    for position, normal in vertices:
        b += struct.pack("<3f", *position) + struct.pack("<3f", *normal)
    if subset_version >= 2:
        b += bytes(range(8))
    b += struct.pack("<I", len(indices)) + struct.pack("<%dI" % len(indices), *indices)
    if version >= 1:
        b += bytes([best_sided])
    return bytes(b)


# four vertices, two triangles, every vertex of its own position and normal
BASE = [((0.0, 0.0, 0.0), (0.0, 0.0, 1.0)),
        ((0.5, 0.0, 0.0), (0.0, 0.6, 0.8)),
        ((0.0, 0.5, 0.0), (0.6, 0.0, 0.8)),
        ((0.5, 0.5, 0.25), (0.0, 0.0, 1.0))]
TRIANGLES = [0, 1, 2, 1, 3, 2]


def moved(vertices, k, part, axis, value):
    """The vertices with the float of the vertex k (part 0 position, 1 normal) on the axis set to value."""
    out = [(list(p), list(n)) for p, n in vertices]
    out[k][part][axis] = value
    return [(tuple(p), tuple(n)) for p, n in out]


class VegetParseTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._dir = tempfile.TemporaryDirectory(prefix="veget_parse_test_")
        cls._count = 0

    @classmethod
    def tearDownClass(cls):
        cls._dir.cleanup()

    def write(self, data):
        VegetParseTest._count += 1
        path = os.path.join(self._dir.name, "f%d.veget" % VegetParseTest._count)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def parsed(self, vertices, indices, **kw):
        return veget_parse.parse(self.write(veget_bytes(vertices, indices, **kw)))

    def verdict(self, ours, ref):
        return veget_parse.compare(ours, ref)[0]

    def test_same_file(self):
        a = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(a, self.parsed(BASE, TRIANGLES)), "exact")

    def test_float_noise_is_equal(self):
        ref = self.parsed(BASE, TRIANGLES)
        ours = self.parsed(moved(BASE, 1, 0, 0, 0.5 + 1e-7), TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "float")

    def test_float_difference_beyond_the_noise_differs(self):
        # 1e-6 on one float: well above the rounding noise of a float written by two builds, which is some 1e-7
        ref = self.parsed(BASE, TRIANGLES)
        ours = self.parsed(moved(BASE, 1, 0, 0, 0.5 + 1e-6), TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "differ")
        self.assertEqual(self.verdict(ref, ours), "differ")

    def test_value_that_is_not_a_number_differs(self):
        ref = self.parsed(BASE, TRIANGLES)
        for bad in (NAN, INF, -INF):
            for part, axis in ((0, 0), (1, 2)):
                ours = self.parsed(moved(BASE, 2, part, axis, bad), TRIANGLES)
                self.assertEqual(self.verdict(ours, ref), "differ", "ours %r" % bad)
                self.assertEqual(self.verdict(ref, ours), "differ", "reference %r" % bad)

    def test_same_value_that_is_not_finite_is_equal(self):
        ours = self.parsed(moved(BASE, 2, 0, 1, INF), TRIANGLES)
        ref = self.parsed(moved(BASE, 2, 0, 1, INF), TRIANGLES)
        self.assertIn(self.verdict(ours, ref), ("exact", "float"))
        ours = self.parsed(moved(BASE, 2, 0, 1, INF), TRIANGLES)
        ref = self.parsed(moved(BASE, 2, 0, 1, -INF), TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "differ")

    def test_other_vertex_order_is_equal(self):
        order = [2, 0, 3, 1]
        ours = self.parsed([BASE[i] for i in order], [order.index(i) for i in TRIANGLES])
        ref = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "reordered")

    def test_other_vertex_order_with_float_noise_is_equal(self):
        order = [2, 0, 3, 1]
        vertices = [BASE[i] for i in order]
        vertices = moved(vertices, 1, 0, 2, 1e-7)
        ours = self.parsed(vertices, [order.index(i) for i in TRIANGLES])
        ref = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "reordered")

    def test_other_vertex_order_with_a_float_difference_differs(self):
        order = [2, 0, 3, 1]
        vertices = moved([BASE[i] for i in order], 1, 0, 2, 2e-5)
        ours = self.parsed(vertices, [order.index(i) for i in TRIANGLES])
        ref = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "differ")

    def test_float_difference_in_the_same_order_does_not_pass_as_reordered(self):
        # the same vertex order, one float 2e-5 off: no reordering explains it, and the two floats are far
        # beyond the tolerance of the comparison of equal order
        a = moved(BASE, 3, 0, 0, 0.50001)
        b = moved(BASE, 3, 0, 0, 0.50003)
        self.assertEqual(self.verdict(self.parsed(a, TRIANGLES), self.parsed(b, TRIANGLES)), "differ")

    def test_other_triangles_differ(self):
        ours = self.parsed(BASE, [0, 1, 2, 1, 3, 0])
        ref = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "differ")

    def test_other_winding_differs(self):
        ours = self.parsed(BASE, [0, 2, 1, 1, 2, 3])
        ref = self.parsed(BASE, TRIANGLES)
        self.assertEqual(self.verdict(ours, ref), "differ")

    def test_index_beyond_the_vertices_is_not_read(self):
        with self.assertRaises(ValueError):
            self.parsed(BASE, [0, 1, 2, 1, 3, 4])
        with self.assertRaises(ValueError):
            self.parsed(BASE, [0, 1, 2, 1, 3, 0xFFFFFFFF])

    def test_indices_that_are_no_triangles_are_not_read(self):
        with self.assertRaises(ValueError):
            self.parsed(BASE, [0, 1, 2, 1, 3])

    def test_versions_are_checked(self):
        self.parsed(BASE, TRIANGLES, header_version=1)
        self.parsed(BASE, TRIANGLES, subset_version=1)
        self.parsed(BASE, TRIANGLES, version=0)
        for kw in ({"header_version": 0}, {"header_version": 5}, {"subset_version": 3}, {"vb_version": 3},
                   {"vb_version": 1}, {"version": 2}):
            with self.assertRaises(ValueError, msg=str(kw)):
                self.parsed(BASE, TRIANGLES, **kw)

    def test_other_version_differs(self):
        ours = self.parsed(BASE, TRIANGLES, header_version=2)
        ref = self.parsed(BASE, TRIANGLES, header_version=3)
        self.assertEqual(self.verdict(ours, ref), "differ")

    def test_header_versions_3_and_4_are_equal(self):
        # the two versions hold the same fields: version 4 writes the buffer usage where version 3 writes the memory
        # hint, and neither is content of the vegetable
        ours = self.parsed(BASE, TRIANGLES, header_version=3)
        ref = self.parsed(BASE, TRIANGLES, header_version=4)
        self.assertEqual(self.verdict(ours, ref), "exact")
        self.assertEqual(self.verdict(ref, ours), "exact")

    def test_unreadable_file_is_a_difference_of_the_pair(self):
        good = self.write(veget_bytes(BASE, TRIANGLES))
        bad = self.write(veget_bytes(BASE, [0, 1, 2, 1, 3, 9]))
        for a, b in ((bad, good), (good, bad)):
            verdict, worst, notes = veget_parse.compare_files(a, b)
            self.assertEqual(verdict, "differ")
            self.assertTrue(notes[0].startswith("unreadable"), notes)
        self.assertEqual(veget_parse.compare_files(good, good)[0], "exact")

    def test_no_changed_byte_aborts_the_comparison(self):
        # every byte of a file changed in two ways: the pair is read or reported as a difference, never an exception
        data = veget_bytes(BASE, TRIANGLES)
        good = self.write(data)
        path = self.write(data)
        for k in range(len(data)):
            for x in (0x01, 0x80):
                changed = bytearray(data)
                changed[k] ^= x
                with open(path, "wb") as f:
                    f.write(changed)
                verdict = veget_parse.compare_files(path, good)[0]
                self.assertIn(verdict, ("exact", "float", "reordered", "differ"))

    def test_truncated_and_extended_files_are_not_read(self):
        data = veget_bytes(BASE, TRIANGLES)
        for cut in (1, 20, 60, len(data) - 1):
            with self.assertRaises(ValueError):
                veget_parse.parse(self.write(data[:cut]))
        with self.assertRaises(ValueError):
            veget_parse.parse(self.write(data + b"\0"))


class ExportFolderTest(unittest.TestCase):
    def test_two_files_of_one_name_of_an_ecosystem_write_into_two_folders(self):
        first = veget_corpus.export_folder("out", "jungle", 3)
        second = veget_corpus.export_folder("out", "jungle", 4)
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertEqual(os.path.normcase(os.path.join("out", "jungle")), os.path.normcase(os.path.dirname(first)))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1, warnings="ignore").result.wasSuccessful() else 1)
