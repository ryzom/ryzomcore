#!/usr/bin/env python3
"""Tests of the comparison of .zone files of zone_corpus.py (compare_zone): a zone of version 4, as the export plugin of
2004 wrote it, and the same of version 5, as the export tools and the current plugin write it, compare as equal by their
fields; a zone that differs in a field does not. Also the folder the export of each brick writes into (brick_folder).

  zone_compare_test.py

Builds its zones in the system's temporary folder; needs no binaries and no asset checkout. Exit 0 when every case
holds, 1 otherwise.
"""

import os
import shutil
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the folder of the script is not on the path of every Python (the embeddable builds leave it off)

import zone_corpus


def zone_bytes(version, vertices=4, borders=(), scale=2.0):
    """A zone without patches as CZone::serial writes it: its version, the magic, the zone id, the box (its version, its
    centre and half size), the bias and scale of the patches, the number of vertices, the border vertices (each
    (current vertex, neighbour zone, neighbour vertex) as CBorderVertex::serial writes it: its version and three uint16),
    and no patch or connection"""
    out = bytes([version]) + b"ZONE" + struct.pack("<H", 17)
    out += bytes([0]) + struct.pack("<6f", 1.0, 2.0, 3.0, 4.0, 5.0, 6.0)
    out += struct.pack("<3f", 0.5, 0.25, 0.125) + struct.pack("<f", scale)
    out += struct.pack("<I", vertices) + struct.pack("<I", len(borders))
    for current, zone, neighbor in borders:
        out += bytes([0]) + struct.pack("<3H", current, zone, neighbor)
    out += struct.pack("<I", 0) + struct.pack("<I", 0)
    return out


class ZoneCompareTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp(prefix="zone_compare_test_")

    def tearDown(self):
        shutil.rmtree(self.dir, ignore_errors=True)

    def write(self, name, data):
        path = os.path.join(self.dir, name)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def test_a_zone_of_version_4_and_the_same_of_version_5_are_equal(self):
        current = self.write("current.zone", zone_bytes(5))
        older = self.write("older.zone", zone_bytes(4))
        self.assertNotEqual(zone_bytes(5), zone_bytes(4))
        self.assertEqual("exact", zone_corpus.compare_zone(current, older)[0])
        self.assertEqual("exact", zone_corpus.compare_zone(older, current)[0])

    def test_a_zone_that_differs_in_a_field_is_not_equal(self):
        current = self.write("current.zone", zone_bytes(5))
        other = self.write("other.zone", zone_bytes(4, vertices=5))
        # (the number of vertices follows the floats of the header, which have a tolerance: it has none)
        self.assertEqual(("diff", "1 bytes differ, the first at 0x30"), zone_corpus.compare_zone(current, other))

    def test_a_header_float_has_a_tolerance(self):
        current = self.write("current.zone", zone_bytes(5))
        self.assertEqual("x87", zone_corpus.compare_zone(current, self.write("near.zone", zone_bytes(5, scale=2.0 + 1e-6)))[0])
        self.assertEqual(("diff", "1 header floats differ, the first at 0x2c by 0.5"),
                         zone_corpus.compare_zone(current, self.write("far.zone", zone_bytes(5, scale=2.5))))

    def test_a_zone_with_border_vertices_is_read_past_them(self):
        # (7 bytes each, as NeL writes them; a reader that skips another size reads the patches from the wrong place)
        borders = [(1, 18, 2), (3, 16, 0)]
        current = self.write("current.zone", zone_bytes(5, borders=borders))
        older = self.write("older.zone", zone_bytes(4, borders=borders))
        self.assertEqual("exact", zone_corpus.compare_zone(current, older)[0])
        other = self.write("other.zone", zone_bytes(4, borders=[(1, 18, 2), (3, 16, 1)]))
        self.assertEqual("diff", zone_corpus.compare_zone(current, other)[0])


class BrickFolderTest(unittest.TestCase):
    def test_each_brick_of_an_ecosystem_writes_into_a_folder_of_its_own(self):
        # the compare reads the zones back by name from the folder: one the bricks shared would give it a zone another
        # brick (or an earlier run) wrote
        first = zone_corpus.brick_folder("work", "jungle", 3)
        second = zone_corpus.brick_folder("work", "jungle", 4)
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertEqual(os.path.normcase(os.path.join("work", "jungle")), os.path.normcase(os.path.dirname(first)))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
