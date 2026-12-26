#!/usr/bin/env python3
"""Compares the parametric primitives the export tools build (pipeline_max_export_ig --dump-prim, the generator every tool
shares) with the meshes the modelling program made of the same settings.

The dataset is the folder prim_mesh_dataset beside this script (--dataset gives another), numbers as text:

  manifest.txt    what gen_prim_mesh_dataset.ms wrote in the program. Compared per primitive: the vertices (relative
                  tolerance, the manifest prints about 6 significant digits) and, exactly, the faces: their vertices, material
                  ids, smoothing groups and visible edges. The two cases that have a Mirror modifier are left out (--dump-prim
                  evaluates no modifier; ig_corpus.py does).
  primitives.txt  meshes with their generated mapping, each coordinate as the bits of its float: cap and height segments,
                  slices, hemispheres, odd segment counts, negative sizes, smooth off. Compared exactly, with the map vertices
                  and map faces.

Exit code 0 when every case matches, 1 when one does not, 2 for a dataset that is not there, 77 (skip) when the tool is not
built.
"""

import os, struct, subprocess, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the default of the folder of the programs

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin
DEF_DATASET = os.path.join(os.path.dirname(os.path.abspath(__file__)), "prim_mesh_dataset")

# manifest case name -> (kind, args) for --dump-prim; params in pblock order, every one the generator builds from (it
# refuses a primitive that does not give one): the box's and the sphere's generate mapping coordinates (6) off, the
# cylinder's smooth on, slice off (6, from 7 and to 8) and generate mapping coordinates (9) off, the sphere's smooth on,
# hemisphere 0, squash and base to pivot off
CASES = {
    "box_l2_w2.2_h3_s111": ("box", ["2.0", "2.2", "3.0", "1", "1", "1", "0"]),
    "box_l0.4_w2_h2.8_s111": ("box", ["0.4", "2.0", "2.8", "1", "1", "1", "0"]),
    "box_l2_w3_h1_s232": ("box", ["2.0", "3.0", "1.0", "3", "2", "2", "0"]),
    "box_negheight": ("box", ["1.0", "1.0", "-1.0", "1", "1", "1", "0"]),
    "box_neglength": ("box", ["-0.4", "2.0", "2.8", "1", "1", "1", "0"]),
    "box_negwidth": ("box", ["0.4", "-2.0", "2.8", "1", "1", "1", "0"]),
    "cyl_r7.8_h7.34_s16": ("cylinder", ["7.8", "7.34", "1", "1", "16", "1", "0", "0.0", "0.0", "0"]),
    "cyl_r2_h3_hs2_s8": ("cylinder", ["2.0", "3.0", "2", "1", "8", "1", "0", "0.0", "0.0", "0"]),
    "sphere_r1.5_s16": ("sphere", ["1.5", "16", "1", "0.0", "0", "0", "0"]),
    "plane_l3.5_w2.3_s11": ("plane", ["3.5", "2.3", "1", "1", "1.0", "1.0", "1"]),
    "plane_l2_w4_s23": ("plane", ["2.0", "4.0", "2", "3", "1.0", "1.0", "1"]),
    "plane_l4_w4_s44": ("plane", ["4.0", "4.0", "4", "4", "1.0", "1.0", "1"]),
}


def parse_manifest(lines):
    """The meshes of the lines of a manifest: {name: {"verts": [(x, y, z)], "faces": [(a, b, c, material id, smoothing
    groups, visible edges)]}}."""
    meshes = {}
    name = None
    for line in lines:
        parts = line.strip().split("\t")
        if parts[0] == "MESH":
            name = parts[1]
            meshes[name] = {"verts": [], "faces": []}
        elif parts[0] == "V" and name:
            meshes[name]["verts"].append(tuple(float(x) for x in parts[2:5]))
        elif parts[0] == "F" and name:
            fields = dict(zip(parts[5::2], parts[6::2]))
            meshes[name]["faces"].append(tuple(int(x) for x in parts[2:5])
                                         + (int(fields["mid"]), int(fields["sg"]), fields["ev"]))
    return meshes


def parse_primitives(lines):
    """The primitives of the lines of primitives.txt: [(name, kind, [parameter], {"V": [(x, y, z)], "F": [(a, b, c, visible
    edges, material id, smoothing groups)], "T": as V, "M": [(a, b, c)]})]."""
    cases = []
    for line in lines:
        tag, _, rest = line.strip().partition(" ")
        if tag == "C":
            name, kind, args = rest.split(" ", 2)
            cases.append((name, kind, args.split(), {"V": [], "F": [], "T": [], "M": []}))
        elif tag in ("V", "T"):
            cases[-1][3][tag] += [tuple(struct.unpack("<f", struct.pack("<I", int(x, 16)))[0] for x in item.split())
                                  for item in rest.split("; ")]
        elif tag == "F":
            for item in rest.split("; "):
                a, b, c, visible, mid, sg = item.split()
                cases[-1][3]["F"].append((int(a), int(b), int(c), visible, int(mid), int(sg, 16)))
        elif tag == "M":
            cases[-1][3]["M"] += [tuple(int(x) for x in item.split()) for item in rest.split("; ")]
    return cases


def parse_dump(lines):
    """The mesh --dump-prim prints, in the form of parse_primitives."""
    mesh = {"V": [], "F": [], "T": [], "M": []}
    for line in lines:
        parts = line.strip().split("\t")
        if parts[0] in ("V", "MV"):
            mesh["V" if parts[0] == "V" else "T"].append(tuple(struct.unpack("<f", struct.pack("<f", float(x)))[0] for x in parts[2:5]))
        elif parts[0] == "F":
            fields = dict(zip(parts[5::2], parts[6::2]))
            visible = "".join("1" if e == "true" else "0" for e in fields["ev"].split(","))
            mesh["F"].append(tuple(int(x) for x in parts[2:5]) + (visible, int(fields["mid"]), int(fields["sg"])))
        elif parts[0] == "MF":
            mesh["M"].append(tuple(int(x) for x in parts[2:5]))
    return mesh


def difference(part, ours, theirs):
    """What differs between the lists of one part of a mesh, or None (floats by value: a zero of either sign is one)."""
    what = {"V": "vertices", "F": "faces", "T": "map vertices", "M": "map faces"}[part]
    if len(ours) != len(theirs):
        return "%d %s, the program has %d" % (len(ours), what, len(theirs))
    wrong = [i for i, (a, b) in enumerate(zip(ours, theirs)) if a != b]
    if not wrong:
        return None
    return "%d of %d %s differ, the first %d: %s, the program has %s" % (len(wrong), len(theirs), what, wrong[0] + 1,
                                                                         ours[wrong[0]], theirs[wrong[0]])


def main():
    binpath = os.path.normpath(os.path.join(sys.argv[sys.argv.index("--bin") + 1] if "--bin" in sys.argv else corpus_folders.DEFAULT_BIN,
                                            "pipeline_max_export_ig" + EXE))
    folder = sys.argv[sys.argv.index("--dataset") + 1] if "--dataset" in sys.argv else DEF_DATASET
    dataset, primitives = (os.path.join(folder, n) for n in ("manifest.txt", "primitives.txt"))
    for path in (dataset, primitives):
        if not os.path.isfile(path):
            print("no dataset file %s (its folder is given by --dataset)" % os.path.normpath(path))
            return 2
    if not os.path.isfile(binpath):
        print("SKIP: not built: %s (the folder is given by --bin)" % binpath)
        return SKIP_CODE

    with open(dataset, encoding="ascii") as f:
        gt = parse_manifest(f)
    fails = 0
    for case, (kind, args) in CASES.items():
        if case not in gt:
            print("MISSING GT %s" % case)
            fails += 1
            continue
        r = subprocess.run([binpath, "--dump-prim", kind] + args, capture_output=True, text=True)
        if r.returncode:
            print("FAIL %s: exit code %d: %s" % (case, r.returncode, r.stderr.strip()))
            fails += 1
            continue
        ours = parse_manifest(r.stdout.splitlines())[kind]
        g = gt[case]
        ok = True
        if len(ours["verts"]) != len(g["verts"]) or len(ours["faces"]) != len(g["faces"]):
            print("FAIL %s: counts verts %d/%d faces %d/%d" % (case, len(ours["verts"]), len(g["verts"]),
                                                               len(ours["faces"]), len(g["faces"])))
            ok = False
        else:
            for i, (a, b) in enumerate(zip(ours["verts"], g["verts"])):
                if any(abs(x - y) > 1e-4 * max(1.0, abs(y)) for x, y in zip(a, b)):
                    print("FAIL %s: vert %d %s vs %s" % (case, i + 1, a, b))
                    ok = False
                    break
            for i, (a, b) in enumerate(zip(ours["faces"], g["faces"])):
                if a != b:
                    print("FAIL %s: face %d %s vs %s" % (case, i + 1, a, b))
                    ok = False
                    break
        if ok:
            print("OK %s (%d verts, %d faces)" % (case, len(g["verts"]), len(g["faces"])))
        else:
            fails += 1
    with open(primitives, encoding="ascii") as f:
        exact = parse_primitives(f)
    for name, kind, args, mesh in exact:
        r = subprocess.run([binpath, "--dump-prim", kind] + args, capture_output=True, text=True)
        if r.returncode:
            print("FAIL %s: exit code %d: %s" % (name, r.returncode, r.stderr.strip()))
            fails += 1
            continue
        ours = parse_dump(r.stdout.splitlines())
        wrong = [difference(part, ours[part], mesh[part]) for part in ("V", "F", "T", "M")]
        wrong = [w for w in wrong if w]
        if wrong:
            print("FAIL %s: %s" % (name, "; ".join(wrong)))
            fails += 1
        else:
            print("OK %s (%d verts, %d faces, %d map verts)" % (name, len(mesh["V"]), len(mesh["F"]), len(mesh["T"])))
    cases = len(CASES) + len(exact)
    print("%d/%d cases match" % (cases - fails, cases))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
