#!/usr/bin/env python3
"""Tests of the parsed comparisons of anim_corpus.py (.anim: compare_direct_nonbiped, _key_delta) and skel_corpus.py
(.skel: read_skel, compare_skel_tail): files are built here, as the readers of the two scripts read them. Also the path
the export of each file of the two scripts writes (export_path), and the list of the biped chunks the decoder reads of
biped_coverage.py, held against the sources of the decoder.

  anim_skel_compare_test.py

Needs no binaries and no asset checkout; exit 0 when every case holds, 1 otherwise.
"""

import os
import re
import struct
import sys
import tempfile
import unittest

# the folder of the script is not on the path of every Python (the embeddable builds leave it off)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import anim_corpus
import biped_coverage
import skel_corpus

NAN = float("nan")
INF = float("inf")


def string(text):
    return struct.pack("<I", len(text)) + text.encode("latin1")


def float_track(keys, lock=1, begin=0.0, end=0.0, loop=0):
    """CTrackKeyFramerLinearFloat: the track version, the keys (time, key version, value), then the range lock,
    the range begin and end and the loop mode of ITrackKeyFramer::serial."""
    b = bytes([0]) + struct.pack("<I", len(keys))
    for t, v in keys:
        b += struct.pack("<f", t) + bytes([0]) + struct.pack("<f", v)
    return b + bytes([lock]) + struct.pack("<ff", begin, end) + bytes([loop])


def anim_bytes(track_data, version=2, min_end_time=1.0, sss=()):
    """An animation of one track 'Material #1.Opacity' of the class CTrackKeyFramerLinearFloat."""
    b = b"NEL_ANIM" + bytes([version]) + string("") + struct.pack("<I", 1) + string("Material #1.Opacity") + struct.pack("<I", 0)
    b += struct.pack("<I", 1) + struct.pack("<Q", 1) + string("CTrackKeyFramerLinearFloat") + track_data
    if version >= 1:
        b += struct.pack("<f", min_end_time)
    if version >= 2:
        b += struct.pack("<I", len(sss)) + b"".join(string(x) for x in sss)
    return b


KEYS = [(0.0, 0.25), (1.0, 0.5), (2.0, 1.0)]


def keys_with(k, value):
    out = list(KEYS)
    out[k] = (out[k][0], value)
    return out


class AnimCompareTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._dir = tempfile.TemporaryDirectory(prefix="anim_skel_compare_test_")
        cls._count = 0

    @classmethod
    def tearDownClass(cls):
        cls._dir.cleanup()

    def write(self, data, ext=".anim"):
        AnimCompareTest._count += 1
        path = os.path.join(self._dir.name, "f%d%s" % (AnimCompareTest._count, ext))
        with open(path, "wb") as f:
            f.write(data)
        return path

    def verdict(self, ours, ref):
        return anim_corpus.compare_direct_nonbiped(self.write(anim_bytes(float_track(**ours))),
                                                   self.write(anim_bytes(float_track(**ref))))[0]

    def test_same_file(self):
        self.assertEqual(self.verdict({"keys": KEYS}, {"keys": KEYS}), "IDENT")

    def test_float_noise_is_equal(self):
        self.assertEqual(self.verdict({"keys": keys_with(1, 0.5 + 1.2e-7)}, {"keys": KEYS}), "FLOATEQ")

    def test_other_key_value_differs(self):
        self.assertEqual(self.verdict({"keys": keys_with(1, 0.5 + 1e-5)}, {"keys": KEYS}), "FAIL")

    def test_value_that_is_not_a_number_differs(self):
        for bad in (NAN, INF, -INF):
            self.assertEqual(self.verdict({"keys": keys_with(1, bad)}, {"keys": KEYS}), "FAIL", "ours %r" % bad)
            self.assertEqual(self.verdict({"keys": KEYS}, {"keys": keys_with(1, bad)}), "FAIL", "reference %r" % bad)

    def test_same_value_that_is_not_finite_is_equal(self):
        ours = keys_with(1, INF)
        ref = keys_with(1, INF)
        ours[2] = (2.0, 1.0 + 1.2e-7)
        self.assertEqual(self.verdict({"keys": ours}, {"keys": ref}), "FLOATEQ")
        self.assertEqual(self.verdict({"keys": keys_with(1, INF)}, {"keys": keys_with(1, -INF)}), "FAIL")

    def test_time_that_is_not_a_number_differs(self):
        bad = list(KEYS)
        bad[1] = (NAN, 0.5)
        self.assertEqual(self.verdict({"keys": bad}, {"keys": KEYS}), "FAIL")
        self.assertEqual(self.verdict({"keys": KEYS}, {"keys": bad}), "FAIL")

    def test_key_delta_of_values_that_are_not_finite(self):
        for cls in ("CTrackKeyFramerLinearFloat", "CTrackKeyFramerLinearVector", "CTrackKeyFramerLinearQuat",
                    "CTrackKeyFramerTCBQuat"):
            width = {"CTrackKeyFramerLinearFloat": 1, "CTrackKeyFramerLinearVector": 3,
                     "CTrackKeyFramerLinearQuat": 4, "CTrackKeyFramerTCBQuat": 10}[cls]
            good = (0.0,) + (0.5,) * width
            for bad in (NAN, INF):
                other = (0.0, bad) + (0.5,) * (width - 1)
                self.assertEqual(anim_corpus._key_delta(cls, other, good), INF, "%s %r" % (cls, bad))
                self.assertEqual(anim_corpus._key_delta(cls, good, other), INF, "%s %r" % (cls, bad))

    def test_range_lock_differs(self):
        self.assertEqual(self.verdict({"keys": KEYS, "lock": 0, "begin": 0.0, "end": 2.0}, {"keys": KEYS}), "FAIL")
        self.assertEqual(self.verdict({"keys": KEYS}, {"keys": KEYS, "lock": 0, "begin": 0.0, "end": 2.0}), "FAIL")

    def test_loop_mode_differs(self):
        self.assertEqual(self.verdict({"keys": KEYS, "loop": 1}, {"keys": KEYS}), "FAIL")
        self.assertEqual(self.verdict({"keys": KEYS}, {"keys": KEYS, "loop": 1}), "FAIL")

    def test_explicit_range_differs(self):
        a = {"keys": KEYS, "lock": 0, "begin": 0.0, "end": 2.0}
        self.assertEqual(self.verdict(dict(a, begin=0.5), a), "FAIL")
        self.assertEqual(self.verdict(dict(a, end=3.0), a), "FAIL")
        self.assertEqual(self.verdict(dict(a, begin=NAN), a), "FAIL")
        self.assertEqual(self.verdict(dict(a, end=NAN), a), "FAIL")
        self.assertEqual(self.verdict(a, dict(a, end=INF)), "FAIL")
        self.assertEqual(self.verdict(dict(a, end=2.0 + 1.9e-7), a), "FLOATEQ")

    def verdict_biped(self, ours, ref):
        return anim_corpus.compare_direct_float(self.write(anim_bytes(float_track(**ours))),
                                                self.write(anim_bytes(float_track(**ref))))[0]

    def test_the_biped_compare_takes_the_range_and_loop_mode_as_the_other(self):
        # (the keys of a biped animation are compared by their worst delta, the range and loop mode exactly)
        a = {"keys": KEYS, "lock": 0, "begin": 0.0, "end": 2.0}
        self.assertEqual(self.verdict_biped({"keys": KEYS}, {"keys": KEYS}), "IDENT")
        self.assertEqual(self.verdict_biped({"keys": keys_with(1, 0.6)}, {"keys": KEYS}), "STRUCT")
        self.assertEqual(self.verdict_biped({"keys": KEYS, "loop": 1}, {"keys": KEYS}), "FAIL")
        self.assertEqual(self.verdict_biped(a, {"keys": KEYS}), "FAIL")
        self.assertEqual(self.verdict_biped(dict(a, begin=0.5), a), "FAIL")
        self.assertEqual(self.verdict_biped(dict(a, end=3.0), a), "FAIL")
        self.assertEqual(self.verdict_biped(dict(a, end=2.0 + 1.9e-7), a), "STRUCT")


def skel_bytes(names, parents=None, lods=None, bone_map=None, version=1, bone_version=2, tail=b""):
    """A .skel of bones without a bind matrix: CSkeletonShape::serial with its version, the bones, the bone map and,
    from version 1 on, the levels of detail. lods: [(distance, [active bytes])]; the default is the one level of all
    bones that CSkeletonShape::build makes of bones without a distance."""
    n = len(names)
    parents = parents if parents is not None else [-1] + [0] * (n - 1)
    b = b"SHAP" + struct.pack("<Q", 1) + string("CSkeletonShape") + bytes([version]) + struct.pack("<i", n)
    for name, father in zip(names, parents):
        b += bytes([bone_version]) + string(name) + bytes([0]) + struct.pack("<I", 0) + struct.pack("<f", 1.0)
        b += struct.pack("<i", father) + bytes([0])
        if bone_version >= 1:
            b += struct.pack("<f", 0.0)
        b += bytes([0]) + struct.pack("<3f", 0.0, 0.0, 0.0)          # DefaultPos
        b += bytes([0]) + struct.pack("<3f", 0.0, 0.0, 0.0)          # euler
        b += bytes([0]) + struct.pack("<4f", 0.0, 0.0, 0.0, 1.0)     # DefaultRotQuat
        b += bytes([0]) + struct.pack("<3f", 1.0, 1.0, 1.0)          # DefaultScale
        b += bytes([0]) + struct.pack("<3f", 0.0, 0.0, 0.0)          # pivot
        if bone_version >= 2:
            b += struct.pack("<3f", 1.0, 1.0, 1.0)                   # SkinScale
    bone_map = bone_map if bone_map is not None else dict((name, i) for i, name in enumerate(names))
    b += struct.pack("<i", len(bone_map))
    for name in sorted(bone_map):
        b += string(name) + struct.pack("<I", bone_map[name])
    if version >= 1:
        lods = lods if lods is not None else [(0.0, [0xFF] * n)]
        b += struct.pack("<i", len(lods))
        for distance, active in lods:
            b += bytes([0]) + struct.pack("<f", distance) + struct.pack("<i", len(active)) + bytes(active)
    return b + tail


NAMES = ["Bip01", "Bip01 Pelvis", "Bip01 Spine"]


class SkelCompareTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls._dir = tempfile.TemporaryDirectory(prefix="anim_skel_compare_test_skel_")
        cls._count = 0

    @classmethod
    def tearDownClass(cls):
        cls._dir.cleanup()

    def write(self, data):
        SkelCompareTest._count += 1
        path = os.path.join(self._dir.name, "f%d.skel" % SkelCompareTest._count)
        with open(path, "wb") as f:
            f.write(data)
        return path

    def tail_notes(self, ours, ref):
        return skel_corpus.compare_skel_tail(skel_corpus.read_skel(self.write(ours)), skel_corpus.read_skel(self.write(ref)))

    def test_read(self):
        bones, bone_map, lods = skel_corpus.read_skel(self.write(skel_bytes(NAMES)))
        self.assertEqual([b["name"] for b in bones], NAMES)
        self.assertEqual(bone_map, {"Bip01": 0, "Bip01 Pelvis": 1, "Bip01 Spine": 2})
        self.assertEqual(len(lods), 1)

    def test_same_tail(self):
        self.assertEqual(self.tail_notes(skel_bytes(NAMES), skel_bytes(NAMES)), [])

    def test_other_bone_map_differs(self):
        other = {"Bip01": 0, "Bip01 Pelvis": 2, "Bip01 Spine": 1}
        self.assertTrue(self.tail_notes(skel_bytes(NAMES, bone_map=other), skel_bytes(NAMES)))
        other = {"Bip01": 0, "Bip01 Pelvis": 1}
        self.assertTrue(self.tail_notes(skel_bytes(NAMES), skel_bytes(NAMES, bone_map=other)))

    def test_other_levels_of_detail_differ(self):
        lods = [(0.0, [0xFF, 0xFF, 0xFF]), (40.0, [0xFF, 0xFF, 0x00])]
        self.assertTrue(self.tail_notes(skel_bytes(NAMES, lods=lods), skel_bytes(NAMES)))
        self.assertTrue(self.tail_notes(skel_bytes(NAMES), skel_bytes(NAMES, lods=lods)))
        other = [(0.0, [0xFF, 0xFF, 0xFF]), (41.0, [0xFF, 0xFF, 0x00])]
        self.assertTrue(self.tail_notes(skel_bytes(NAMES, lods=lods), skel_bytes(NAMES, lods=other)))
        other = [(0.0, [0xFF, 0xFF, 0xFF]), (40.0, [0xFF, 0x00, 0x00])]
        self.assertTrue(self.tail_notes(skel_bytes(NAMES, lods=lods), skel_bytes(NAMES, lods=other)))

    def test_older_serial_has_the_level_a_build_makes(self):
        # a skeleton shape of version 0 stores no levels of detail: it holds the one level of every bone
        self.assertEqual(self.tail_notes(skel_bytes(NAMES, version=0), skel_bytes(NAMES)), [])
        lods = [(0.0, [0xFF, 0xFF, 0xFF]), (40.0, [0xFF, 0xFF, 0x00])]
        self.assertTrue(self.tail_notes(skel_bytes(NAMES, version=0), skel_bytes(NAMES, lods=lods)))

    def test_bytes_after_the_levels_of_detail_are_not_read(self):
        with self.assertRaises(ValueError):
            skel_corpus.read_skel(self.write(skel_bytes(NAMES, tail=b"\0")))
        with self.assertRaises(ValueError):
            skel_corpus.read_skel(self.write(skel_bytes(NAMES, tail=b"\0\0\0\0")))
        # the bones alone are read as before
        bones = skel_corpus.read_skel_bones(self.write(skel_bytes(NAMES, tail=b"\0")))
        self.assertEqual([b["name"] for b in bones], NAMES)

    def test_truncated_file_is_not_read(self):
        data = skel_bytes(NAMES)
        for cut in (len(data) - 1, len(data) - 12, len(data) - 40):
            with self.assertRaises(ValueError):
                skel_corpus.read_skel(self.write(data[:cut]))


class ExportPathTest(unittest.TestCase):
    def test_two_animation_files_of_one_name_export_to_two_paths(self):
        # (tr_hom_magie_att_end.max is a file of the male and of the female animation folder of the corpus); each path
        # names the animation as the process does, in a folder that holds it alone (the anim_builder pass reads it)
        first = anim_corpus.export_path("out", 10, "tr_hom_magie_att_end.max")
        second = anim_corpus.export_path("out", 11, "tr_hom_magie_att_end.max")
        self.assertNotEqual(os.path.normcase(os.path.dirname(first)), os.path.normcase(os.path.dirname(second)))
        self.assertEqual(["tr_hom_magie_att_end.anim"] * 2, [os.path.basename(first), os.path.basename(second)])

    def test_two_skeleton_files_of_one_name_export_to_two_paths_with_an_output_folder_too(self):
        # (the folder of the run and an --output folder alike)
        first = skel_corpus.export_path("out", 3, "tr_mo_chien.max")
        second = skel_corpus.export_path("out", 4, "tr_mo_chien.max")
        self.assertNotEqual(os.path.normcase(first), os.path.normcase(second))
        self.assertTrue(os.path.basename(first).startswith("tr_mo_chien") and first.endswith(".skel"))


class BipedCoverageTest(unittest.TestCase):
    # the functions that read a chunk of the biped object by its id
    READER = re.compile(r"\b(?:bipedChunkFloats|bipedSideHalf|readSideQuat|parseChainRecord|parseTrack)\(([^;]*)")

    def test_the_chunks_listed_as_decoded_are_those_the_decoder_reads(self):
        tools = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
        read = set()
        for name in ("pipeline_max_export_common/biped_rig.cpp", "pipeline_max_export_common/biped_anim.cpp", "pipeline_max_export_skel/main.cpp"):
            with open(os.path.join(tools, *name.split("/")), encoding="utf-8") as f:
                for line in f:
                    m = self.READER.search(line.split("//")[0])
                    if m:
                        read.update(int(x, 16) for x in re.findall(r"\b0x[0-9a-fA-F]{4}\b", m.group(1)))
        text = lambda ids: ["0x%04x" % x for x in sorted(ids)]
        self.assertEqual(text(read), text(biped_coverage.DECODED))
        self.assertEqual([], text(biped_coverage.DECODED & biped_coverage.IDENTIFIED))


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False, verbosity=1, warnings="ignore").result.wasSuccessful() else 1)
