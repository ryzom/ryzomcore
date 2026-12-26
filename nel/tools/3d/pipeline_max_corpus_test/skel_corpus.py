#!/usr/bin/env python3
"""Corpus driver for the skel .max → .skel pipeline.

Enumerates every skel-source .max from the ryzomcore_leveldesign workspace configs, classifies
biped vs non-biped by scanning the file for the "Biped Object" UTF-16 marker, filters out
git-lfs stubs, and runs three test tiers:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  .skel export:          pipeline_max_export_skel, compared bone by bone with the reference
                             in --ref-biped or --ref-nonbiped (common/characters/skel and
                             common/fauna/skel of the reference export; a folder that is not
                             there is an error, exit 2):
                             the bone set (count and names in order) and every stored field, then
                             what follows the bones (the bone map and the levels of detail) and
                             the end of the file.
                             The byte and size counts are printed for information only: a reference
                             export carries bytes of earlier serial versions and bytes that hold no
                             value, so they are no evidence; every gate reads parsed bones.
                             --gate-t3 fails on a skeleton whose bone set or whose bone map and
                             levels of detail are not those of the reference, on a field of a bone
                             that every skeleton has as the reference (its father, UnheritScale,
                             LodDisableDistance, the constant fields, the state of InvBindPos; the
                             positions and rotations of a rig without a biped), on a reference no
                             file writes any more (references.py), and on fewer bones as accurate
                             as they were than each --min gives (FLOORS).

The skel process names the skeleton of a file after the file, into the folder of its project: files of one name in two
source folders of a project write one skeleton, an asset error printed with all its writers (same_name.py, against the
list same_name_outputs.txt).

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, struct, subprocess, sys, collections, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the references (required), the defaults, the outputs of the run
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the outputs of the process this gate compares: the folders of the references themselves (--ref-biped, --ref-nonbiped),
# and their extension
REFERENCES = ((".", ".skel"),)

# what --min gives a floor of, for the biped rigs and for the others: the name of the count, the counters of a rig kind it
# is the sum of (_run_tests), what it counts
FLOORS = collections.OrderedDict([
    ("skeletons", (("t3_boneset_match",), "skeletons with the bones of their reference")),
    ("dpos-exact", (("t3_bones_exact",), "bones whose position is that of the reference within 1e-5")),
    ("dpos", (("t3_bones_exact", "t3_bones_close"), "bones whose position is that of the reference within 0.02")),
    ("drot", (("t3_drot_exact",), "bones whose rotation is that of the reference within 1e-3")),
    ("dpos-bit", (("t3_dp_bit",), "bones whose position is that of the reference to the bit")),
    ("drot-bit", (("t3_dr_bit",), "bones whose rotation is that of the reference to the bit")),
    ("scale-bit", (("t3_scale_bit",), "bones whose scale is that of the reference to the bit")),
    ("invbindpos-bit", (("t3_ibp_bit",), "bones whose InvBindPos is that of the reference to the bit")),
])

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("skel",)

# Autotools/CTest skip convention: exit 77 means "test could not run here", distinct from a real
# failure (exit 1). Used when the private asset checkouts (ryzomcore_graphics, core4_data,
# ryzomcore_leveldesign) or the built binaries aren't present — e.g. any CI/dev machine that
# doesn't have Kaetemi's local asset checkouts. The CMake `add_test()` registration for this
# script sets the SKIP_RETURN_CODE test property to 77 to match.
SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# the sources of the process, as workspace.py takes them
SOURCES = (("SkelSourceDirectories", "skel"),)

def project_files(graphics_dir, workspace_dir):
    """[(project, path)] of the source files, in the order of enumerate_corpus."""
    return [(project, path)
            for project, d, full_dir in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full_dir)]

def enumerate_corpus(graphics_dir, workspace_dir):
    """[(folder, name, path)] of the SkelSourceDirectories of the projects that run the skel process (common/characters,
    common/fauna), in workspace order."""
    return [(d, os.path.basename(path), path)
            for project, d, full_dir in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full_dir)]

def is_git_lfs_stub(path):
    with open(path, "rb") as f:
        magic = f.read(8)
    return magic != b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

def is_biped(path):
    marker = "Biped Object".encode("utf-16le")
    with open(path, "rb") as f:
        return marker in f.read()

def _read_skel(path, with_tail):
    with open(path, "rb") as f: data = f.read()
    pos = [0]
    def rd(n):
        v = data[pos[0]:pos[0]+n]
        if n < 0 or len(v) != n:
            raise ValueError("file ends at byte %d, %d bytes wanted" % (pos[0], n))
        pos[0] += n
        return v
    def u8(): return rd(1)[0]
    def u32(): return struct.unpack("<I", rd(4))[0]
    def i32(): return struct.unpack("<i", rd(4))[0]
    def u64(): return struct.unpack("<Q", rd(8))[0]
    def f32b():
        raw = rd(4)
        return struct.unpack("<f", raw)[0], struct.unpack("<I", raw)[0]
    def str_(): n = u32(); return rd(n).decode("utf-8", "replace")
    def vecb(n):
        fs, bs = [], []
        for _ in range(n):
            f, b = f32b(); fs.append(f); bs.append(b)
        return tuple(fs), tuple(bs)
    rd(4); u64(); str_(); skel_ver = u8(); bc = i32()
    if skel_ver == 0xFF: skel_ver = u32()
    out = []
    for i in range(bc):
        bone = {}
        boneVer = u8(); bone["name"] = str_()
        # InvBindPos: CMatrix = ver u8, StateBit u32, Scale33 f32, then rot 3x3 / trans / proj
        # by state bits (MAT_ROT|MAT_SCALEUNI|MAT_SCALEANY -> 9, MAT_TRANS -> 3, MAT_PROJ -> 4).
        u8(); state = u32()
        bone["ibp_state"] = state
        bone["ibp_scale33"], bone["ibp_scale33_b"] = f32b()
        # Scale33 is a value of the matrix only with a uniform scale (CMatrix::getScaleUniform gives 1
        # otherwise); an earlier serial wrote whatever memory held there, the current one writes 1
        if (state & (4|8)) != 4:
            bone["ibp_scale33"], bone["ibp_scale33_b"] = 1.0, 0x3F800000
        rot = ((), ()); trans = ((), ()); proj = ((), ())
        if state & (2|4|8): rot = vecb(9)
        if state & 1: trans = vecb(3)
        if state & 16: proj = vecb(4)
        bone["ibp_rot"], bone["ibp_rot_b"] = rot
        bone["ibp_trans"], bone["ibp_trans_b"] = trans
        bone["ibp_proj"], bone["ibp_proj_b"] = proj
        bone["father"] = i32()
        bone["unherit"] = u8()
        if boneVer >= 1:
            bone["lod"], bone["lod_b"] = f32b()
        else:
            bone["lod"], bone["lod_b"] = 0.0, 0
        u8(); bone["dpos"], bone["dpos_b"] = vecb(3)
        u8(); bone["euler"], bone["euler_b"] = vecb(3)
        u8(); bone["drot"], bone["drot_b"] = vecb(4)
        u8(); bone["dscale"], bone["dscale_b"] = vecb(3)
        u8(); bone["pivot"], bone["pivot_b"] = vecb(3)
        if boneVer >= 2:
            bone["skinscale"], bone["skinscale_b"] = vecb(3)
        else:
            bone["skinscale"], bone["skinscale_b"] = (1.0, 1.0, 1.0), (0x3F800000, 0x3F800000, 0x3F800000)
        out.append(bone)
    if not with_tail:
        return out
    # what CSkeletonShape::serial writes after the bones: the bone map, then (version 1) the levels of detail
    bone_map = {}
    n = i32()
    for _ in range(n):
        name = str_(); bone_map[name] = u32()
    if skel_ver >= 1:
        lods = []
        n = i32()
        for _ in range(n):
            u8(); bits = f32b()[1]; active = rd(i32())
            lods.append((bits, active))
    else:
        # a skeleton shape without levels of detail holds the one level of every bone enabled
        lods = [(0, bytes([0xFF]) * bc)]
    if pos[0] != len(data):
        raise ValueError("%d bytes after the levels of detail" % (len(data) - pos[0]))
    return out, bone_map, lods

def read_skel_bones(path):
    """Parse a .skel fully into per-bone dicts. Every float is returned both as a Python float
    and as its raw uint32 bit pattern (key + '_b'), so callers can do bit-exact and ULP-level
    comparisons, not just epsilon comparisons. A field a bone's serial version does not store
    has the value the bone holds once loaded (CBoneBase::serial: LodDisableDistance 0 before
    version 1, SkinScale 1 1 1 before version 2), so an older reference is not a difference by
    its version alone; likewise the Scale33 of an InvBindPos without a uniform scale is 1."""
    return _read_skel(path, False)

def read_skel(path):
    """(bones, bone map, levels of detail) of a .skel: the bones as read_skel_bones gives them, the bone
    map {name: index}, the levels of detail [(distance as its float bits, bytes of the enabled bones)]. A file
    that does not end where the last level of detail does is not read (ValueError)."""
    return _read_skel(path, True)

def compare_skel_tail(a, b):
    """What differs in what follows the bones of two skeletons read by read_skel: the bone map and the levels of
    detail, as a list of texts (empty when equal)."""
    notes = []
    if a[1] != b[1]:
        moved = sorted(n for n in a[1] if n in b[1] and a[1][n] != b[1][n])
        notes.append("bone map: %d vs %d names, %d only in ours, %d only in the reference, %d with another index%s"
                     % (len(a[1]), len(b[1]), len(set(a[1]) - set(b[1])), len(set(b[1]) - set(a[1])), len(moved),
                        " (%s)" % moved[0] if moved else ""))
    if a[2] != b[2]:
        if len(a[2]) != len(b[2]):
            notes.append("levels of detail: %d vs %d" % (len(a[2]), len(b[2])))
        else:
            k = next(i for i in range(len(a[2])) if a[2][i] != b[2][i])
            notes.append("level of detail %d: distance %g vs %g, %d vs %d bones enabled"
                         % (k, struct.unpack("<f", struct.pack("<I", a[2][k][0]))[0],
                            struct.unpack("<f", struct.pack("<I", b[2][k][0]))[0],
                            sum(1 for x in a[2][k][1] if x), sum(1 for x in b[2][k][1] if x)))
    return notes

def read_skel_dpos(path):
    """Back-compat wrapper: [(bone_name, dpos_tuple, drot_tuple), ...]."""
    return [(b["name"], b["dpos"], b["drot"]) for b in read_skel_bones(path)]

def ulp_dist(a_bits, b_bits):
    """ULP distance between two float32 bit patterns (monotonic IEEE754 key; +0 == -0)."""
    def key(b):
        return b if b < 0x80000000 else 0x80000000 - b
    return abs(key(a_bits) - key(b_bits))

def quat_dist(a, b):
    """Quaternion distance accounting for double-cover (q == -q)."""
    d1 = sum((a[i]-b[i])**2 for i in range(4)) ** 0.5
    d2 = sum((a[i]+b[i])**2 for i in range(4)) ** 0.5
    return min(d1, d2)

ULP_BUCKETS = (0, 1, 2, 4, 16, 256)  # histogram edges; ">256" is the overflow bucket

def bone_accuracy(ours, ref_path):
    """Compare our .skel bones to the reference at float level, across EVERY stored field.
    Epsilon buckets (dpos/drot exact/close) keep their historical meaning; the *_bit counters
    are strict bit-identity per bone; ibp_* quantifies InvBindPos per element in ULPs."""
    zero = dict(total=0, dp_exact=0, dp_close=0, dp_err=0.0, dr_exact=0, dr_close=0, dr_err=0.0,
                dp_bit=0, dr_bit=0, scale_bit=0, lod_bit=0, father_ok=0, unherit_ok=0,
                aux_bit=0,  # euler + pivot + skinScale + ibp scale33 all bit-exact
                ibp_state_ok=0, ibp_bit=0, ibp_elems=0,
                ibp_ulp_hist=[0]*(len(ULP_BUCKETS)+1), ibp_ulp_max=0)
    try:
        a = read_skel_bones(ours)
        b = read_skel_bones(ref_path)
    except Exception:
        return dict(zero, ibp_ulp_hist=list(zero["ibp_ulp_hist"]))
    if len(a) != len(b): return dict(zero, ibp_ulp_hist=list(zero["ibp_ulp_hist"]))
    r = dict(zero, ibp_ulp_hist=list(zero["ibp_ulp_hist"]))
    for ba, bb in zip(a, b):
        if ba["name"] != bb["name"]: continue
        r["total"] += 1
        pa, pb = ba["dpos"], bb["dpos"]
        err = ((pa[0]-pb[0])**2 + (pa[1]-pb[1])**2 + (pa[2]-pb[2])**2) ** 0.5
        r["dp_err"] += err
        if err < 1e-5: r["dp_exact"] += 1
        elif err < 0.02: r["dp_close"] += 1
        qerr = quat_dist(ba["drot"], bb["drot"])
        r["dr_err"] += qerr
        if qerr < 1e-3: r["dr_exact"] += 1
        elif qerr < 0.02: r["dr_close"] += 1
        # strict bit-identity per field (drot also accepts the negated quat: same rotation,
        # and the reference exporter emits either sign)
        if ba["dpos_b"] == bb["dpos_b"]: r["dp_bit"] += 1
        negb = tuple(x ^ 0x80000000 for x in bb["drot_b"])
        if ba["drot_b"] == bb["drot_b"] or ba["drot_b"] == negb: r["dr_bit"] += 1
        if ba["dscale_b"] == bb["dscale_b"]: r["scale_bit"] += 1
        if ba["lod_b"] == bb["lod_b"]: r["lod_bit"] += 1
        if ba["father"] == bb["father"]: r["father_ok"] += 1
        if ba["unherit"] == bb["unherit"]: r["unherit_ok"] += 1
        if (ba["euler_b"] == bb["euler_b"] and ba["pivot_b"] == bb["pivot_b"]
                and ba["skinscale_b"] == bb["skinscale_b"]
                and ba["ibp_scale33_b"] == bb["ibp_scale33_b"]):
            r["aux_bit"] += 1
        # InvBindPos: state bits must agree for element comparison to be meaningful
        if ba["ibp_state"] == bb["ibp_state"]:
            r["ibp_state_ok"] += 1
            ea = ba["ibp_rot_b"] + ba["ibp_trans_b"] + ba["ibp_proj_b"]
            eb = bb["ibp_rot_b"] + bb["ibp_trans_b"] + bb["ibp_proj_b"]
            bone_bit = True
            for x, y in zip(ea, eb):
                r["ibp_elems"] += 1
                u = ulp_dist(x, y)
                if u: bone_bit = False
                if u > r["ibp_ulp_max"]: r["ibp_ulp_max"] = u
                for k, edge in enumerate(ULP_BUCKETS):
                    if u <= edge:
                        r["ibp_ulp_hist"][k] += 1
                        break
                else:
                    r["ibp_ulp_hist"][len(ULP_BUCKETS)] += 1
            if bone_bit: r["ibp_bit"] += 1
    return r

def run_tests(bin_dir, files, do_t1, do_t2, do_t3, ref_biped, ref_nonbiped, output_dir, jobs=1):
    corpus_test = os.path.join(bin_dir, "pipeline_max_corpus_test" + EXE)
    export_skel = os.path.join(bin_dir, "pipeline_max_export_skel" + EXE)
    skip = corpus_folders.skip_missing_programs(([corpus_test] if do_t1 or do_t2 else []) + ([export_skel] if do_t3 else []))
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)
    # without an output folder the skeletons go to a folder of this run's own in the temporary folder, removed at the end
    if do_t3:
        output_dir = corpus_folders.run_folder(output_dir, "skel_corpus_out")
    return _run_tests(corpus_test, export_skel, files, do_t1, do_t2, do_t3, ref_biped, ref_nonbiped, output_dir, jobs)

def export_path(output_dir, index, name):
    """The skeleton the T3 export of the file of the given index of the corpus writes: named after the file and the index,
    in the folder of the run as in an --output folder, so that two files of one name in two source folders, which run
    side by side in the pool, write paths of their own."""
    return os.path.join(output_dir, "%s_%d.skel" % (os.path.splitext(name)[0], index))

def export_command(export_skel, path, out_skel, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a file into out_skel, as this gate, gltf_corpus.py and delta_run.py run it."""
    return [export_skel] + list(frame) + [path, out_skel]

def read_floors(specs):
    """The floors of --min: {(rig kind, count): N} from its 'biped-<count>=N' and 'nonbiped-<count>=N', the count one of
    FLOORS; ValueError for another."""
    floors = collections.OrderedDict()
    for spec in specs:
        name, _, number = spec.partition("=")
        kind, _, count = name.partition("-")
        if kind not in ("biped", "nonbiped") or count not in FLOORS or not number.isdigit():
            raise ValueError("--min %s: not biped-<count>=N or nonbiped-<count>=N, the count one of %s" % (spec, ", ".join(FLOORS)))
        floors[(kind, count)] = int(number)
    return floors

def below_floors(buckets, floors):
    """The lines of the counts of the rigs (buckets: those of _run_tests) that are below their floor (read_floors)."""
    lines = [references.below_floor("%s %s" % (kind, FLOORS[count][1]),
                                    sum(buckets.get(kind, {}).get(key, 0) for key in FLOORS[count][0]), n)
             for (kind, count), n in floors.items()]
    return [line for line in lines if line]

def _run_tests(corpus_test, export_skel, files, do_t1, do_t2, do_t3, ref_biped, ref_nonbiped, output_dir, jobs):

    buckets = collections.defaultdict(lambda: {"total": 0, "t1_pass": 0, "t1_fail": [],
                                                "t2_pass": 0, "t2_fail": [],
                                                "t3_pass": 0, "t3_fail": [], "t3_missing_ref": []})
    # Parallel pre-pass: run each file's subprocesses (T1/T2 corpus_test, T3 export) concurrently
    # and cache the raw results; the aggregation loop below stays serial and byte-identical, just
    # reading from the cache instead of shelling out. Each file exports to its own path so parallel
    # runs never collide.
    def _prep(indexed):
        idx, (d, name, full) = indexed
        if is_git_lfs_stub(full):
            return {"stub": True}
        pr = {"stub": False, "kind": "biped" if is_biped(full) else "nonbiped"}
        if do_t1 or do_t2:
            r = round_trip.run(corpus_test, full, do_t2, tempfile.gettempdir(), timeout=120)
            pr["t12_out"] = r.stdout.strip(); pr["t12_err"] = r.stderr.strip()
            pr["t1_ok"] = r.t1; pr["t2_ok"] = r.t2 if do_t2 else True
        if do_t3:
            out_skel = export_path(output_dir, idx, name)
            if os.path.isfile(out_skel):
                os.remove(out_skel)  # one an earlier run with the same --output left
            r = subprocess.run(export_command(export_skel, full, out_skel), capture_output=True, text=True, timeout=120)
            pr["t3_rc"] = r.returncode; pr["t3_err"] = r.stderr.strip(); pr["out_skel"] = out_skel
        return pr

    with ThreadPoolExecutor(max_workers=max(1, jobs)) as ex:
        prepped = list(ex.map(_prep, enumerate(files)))

    for idx, (d, name, full) in enumerate(files):
        pr = prepped[idx]
        if pr["stub"]:
            buckets["stubs"]["total"] += 1
            continue
        kind = pr["kind"]
        b = buckets[kind]
        b["total"] += 1

        if do_t1 or do_t2:
            # the summary line "OK|FAIL <path> Stream:T1=ok[,T2=ok] ...", or what the run printed without one
            summary = pr["t12_out"]
            t1_ok = pr["t1_ok"]
            t2_ok = pr["t2_ok"]
            if t1_ok: b["t1_pass"] += 1
            else: b["t1_fail"].append((name, summary, pr["t12_err"]))
            if do_t2:
                if t2_ok: b["t2_pass"] += 1
                else: b["t2_fail"].append((name, summary, pr["t12_err"]))

        if do_t3:
            base = os.path.splitext(name)[0]
            out_skel = pr["out_skel"]
            if pr["t3_rc"] != 0 or not os.path.isfile(out_skel):
                b["t3_fail"].append((name, f"exporter rc={pr['t3_rc']}" + ("" if pr["t3_rc"] else " and no skeleton"), pr["t3_err"]))
                continue
            # A reference may live in either output set regardless of biped-ness: the biped kami
            # and degenerate-homin rigs are fauna, the humanoids are characters. Check both.
            ref = None
            for ref_dir_here in (ref_biped, ref_nonbiped):
                if not ref_dir_here:
                    continue
                cand = os.path.join(ref_dir_here, base + ".skel")
                if os.path.isfile(cand):
                    ref = cand
                    break
            if not ref:
                b["t3_missing_ref"].append(name)
                continue
            b.setdefault("t3_refs", []).append(ref)
            with open(out_skel, "rb") as f: ours = f.read()
            with open(ref, "rb") as f: theirs = f.read()
            # Aggregate per-bone dpos + drot accuracy (works even when total-size differs from ref).
            acc = bone_accuracy(out_skel, ref)
            try:
                same_bones = [x["name"] for x in read_skel_bones(out_skel)] == [x["name"] for x in read_skel_bones(ref)]
            except Exception:
                same_bones = False
            b.setdefault("t3_boneset_match", 0)
            if same_bones:
                b["t3_boneset_match"] += 1
            else:
                b.setdefault("t3_boneset_diff", []).append(name)
            # what follows the bones: the bone map and the levels of detail, and the end of the file
            try:
                tail_notes = compare_skel_tail(read_skel(out_skel), read_skel(ref))
            except Exception as e:
                tail_notes = ["not read: %s" % e]
            b.setdefault("t3_tail_match", 0)
            if tail_notes:
                b.setdefault("t3_tail_diff", []).append((name, "; ".join(tail_notes)))
            else:
                b["t3_tail_match"] += 1
            b.setdefault("t3_bones_total", 0); b["t3_bones_total"] += acc["total"]
            b.setdefault("t3_bones_exact", 0); b["t3_bones_exact"] += acc["dp_exact"]
            b.setdefault("t3_bones_close", 0); b["t3_bones_close"] += acc["dp_close"]
            b.setdefault("t3_bones_err", 0.0); b["t3_bones_err"] += acc["dp_err"]
            b.setdefault("t3_drot_exact", 0); b["t3_drot_exact"] += acc["dr_exact"]
            b.setdefault("t3_drot_close", 0); b["t3_drot_close"] += acc["dr_close"]
            b.setdefault("t3_drot_err", 0.0); b["t3_drot_err"] += acc["dr_err"]
            for k in ("dp_bit", "dr_bit", "scale_bit", "lod_bit", "father_ok", "unherit_ok",
                      "aux_bit", "ibp_state_ok", "ibp_bit", "ibp_elems"):
                b.setdefault("t3_" + k, 0); b["t3_" + k] += acc[k]
            b.setdefault("t3_ibp_ulp_hist", [0]*(len(ULP_BUCKETS)+1))
            for k, v in enumerate(acc["ibp_ulp_hist"]): b["t3_ibp_ulp_hist"][k] += v
            b.setdefault("t3_ibp_ulp_max", 0)
            b["t3_ibp_ulp_max"] = max(b["t3_ibp_ulp_max"], acc["ibp_ulp_max"])
            if ours == theirs:
                b["t3_pass"] += 1
            else:
                # Size-match check + byte-percent. Non-biped runs are expected to size-match with
                # ~61-96% byte-match (T3-epsilon float noise); biped runs are currently degraded so
                # match% is meaningful mostly as a floor + progress metric.
                pct = 0
                size_match = len(ours) == len(theirs)
                if size_match and len(ours):
                    matches = sum(1 for a, b_ in zip(ours, theirs) if a == b_)
                    pct = matches * 100.0 / len(ours)
                b.setdefault("t3_size_match", 0)
                if size_match: b["t3_size_match"] += 1
                b.setdefault("t3_pct_sum", 0.0)
                b.setdefault("t3_pct_n", 0)
                if size_match:
                    b["t3_pct_sum"] += pct
                    b["t3_pct_n"] += 1
                b["t3_fail"].append((name, f"size={len(ours)} vs {len(theirs)} byte-match={pct:.1f}%", ""))

    return buckets

def report(buckets, do_t1, do_t2, do_t3, verbose):
    for kind in ("biped", "nonbiped", "stubs"):
        b = buckets.get(kind)
        if not b: continue
        total = b["total"]
        line = f"{kind}: total={total}"
        if do_t1: line += f", T1 {b['t1_pass']}/{total}"
        if do_t2: line += f", T2 {b['t2_pass']}/{total}"
        if do_t3:
            missing = len(b['t3_missing_ref'])
            sm = b.get("t3_size_match", 0)
            pcts = b.get("t3_pct_sum", 0.0); pn = b.get("t3_pct_n", 0)
            avg = (pcts / pn) if pn else 0.0
            bt = b.get("t3_bones_total", 0); be = b.get("t3_bones_exact", 0); bc_ = b.get("t3_bones_close", 0)
            err_avg = (b.get("t3_bones_err", 0.0) / bt) if bt else 0.0
            dre = b.get("t3_drot_exact", 0); drc = b.get("t3_drot_close", 0)
            drerr_avg = (b.get("t3_drot_err", 0.0) / bt) if bt else 0.0
            line += (f", T3 bone set {b.get('t3_boneset_match', 0)}/{total-missing},"
                     f" bone map and levels of detail {b.get('t3_tail_match', 0)}/{total-missing}"
                     f" (bytes, for information: {b['t3_pass']} identical, size-match {sm}, avg byte-match {avg:.1f}%;"
                     f" missing-ref={missing};"
                     f" dpos {be}+{bc_}/{bt} exact+close, err {err_avg:.4f};"
                     f" drot {dre}+{drc}/{bt} exact+close, err {drerr_avg:.4f})")
        print(line)
        if do_t3 and b.get("t3_bones_total"):
            bt = b["t3_bones_total"]
            elems = b.get("t3_ibp_elems", 0)
            hist = b.get("t3_ibp_ulp_hist", [0]*(len(ULP_BUCKETS)+1))
            histstr = " ".join(
                (f"<={edge}:{hist[k]*100.0/elems:.1f}%" if elems else f"<={edge}:0")
                for k, edge in enumerate(ULP_BUCKETS)) +                 (f" >{ULP_BUCKETS[-1]}:{hist[len(ULP_BUCKETS)]*100.0/elems:.1f}%" if elems else "")
            print(f"  float-level: bit-exact dpos {b.get('t3_dp_bit',0)}/{bt}"
                  f" drot {b.get('t3_dr_bit',0)}/{bt}"
                  f" scale {b.get('t3_scale_bit',0)}/{bt} lod {b.get('t3_lod_bit',0)}/{bt}"
                  f" aux {b.get('t3_aux_bit',0)}/{bt};"
                  f" father {b.get('t3_father_ok',0)}/{bt} unherit {b.get('t3_unherit_ok',0)}/{bt}")
            print(f"  invbindpos: state-bits {b.get('t3_ibp_state_ok',0)}/{bt},"
                  f" bit-exact bones {b.get('t3_ibp_bit',0)}/{bt},"
                  f" element ULP [{histstr}] max={b.get('t3_ibp_ulp_max',0)}")
        for name in b.get("t3_boneset_diff", [])[:20]:
            print(f"  T3 BONE SET DIFFERS {name}")
        for name, notes in b.get("t3_tail_diff", [])[:20]:
            print(f"  T3 BONE MAP OR LEVELS OF DETAIL DIFFER {name}: {notes}")
        if verbose:
            for name, summary, err in b.get("t1_fail", [])[:20]:
                print(f"  T1 FAIL {name}: {summary}")
                if err: print(f"    stderr: {err.splitlines()[0] if err else ''}")
            for name, summary, err in b.get("t2_fail", [])[:20]:
                print(f"  T2 FAIL {name}: {summary}")
                if err: print(f"    stderr: {err.splitlines()[0] if err else ''}")
            for name, summary, err in b.get("t3_fail", [])[:40]:
                print(f"  T3 FAIL {name}: {summary}")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--bin",       default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--ref-biped", default=os.path.join(corpus_folders.DEFAULT_REFERENCE, "common", "characters", "skel"))
    ap.add_argument("--ref-nonbiped", default=os.path.join(corpus_folders.DEFAULT_REFERENCE, "common", "fauna", "skel"))
    ap.add_argument("--output",    default=None, help="directory to write .skel outputs (T3), each named <file>_<index>.skel")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true", help="shortcut for --t1 --t2 --t3")
    ap.add_argument("--gate-t3", action="store_true",
                    help="fail (exit 1) on the T3 results the docstring lists")
    ap.add_argument("--min", action="append", default=[], metavar="<rigs>-<count>=N",
                    help="--gate-t3: a floor of the accuracy of the biped or nonbiped rigs, the count one of " + ", ".join(FLOORS)
                         + " (may be given several times)")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.bin, args.ref_biped, args.ref_nonbiped = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.bin, args.ref_biped, args.ref_nonbiped))
    if args.output:
        args.output = os.path.normpath(args.output)
    try:
        floors = read_floors(args.min)
    except ValueError as e:
        print(e)
        sys.exit(2)
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = True

    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)
    ref_biped = ref_nonbiped = None
    if args.t3:
        try:
            ref_biped = corpus_folders.require_dir(args.ref_biped, "--ref-biped")
            ref_nonbiped = corpus_folders.require_dir(args.ref_nonbiped, "--ref-nonbiped")
        except corpus_folders.FolderError as e:
            print(e)
            sys.exit(2)
        print(f"references: {ref_biped} (--ref-biped), {ref_nonbiped} (--ref-nonbiped)")

    files = enumerate_corpus(args.graphics, args.workspace)
    print(f"corpus: {len(files)} .max files across {len(set(d for d,_,_ in files))} dirs")
    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))
    if not files:
        print(corpus_folders.skip_no_files("source file of the skel process", [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        sys.exit(SKIP_CODE)

    buckets = run_tests(args.bin, files, args.t1, args.t2, args.t3, ref_biped, ref_nonbiped, args.output, args.jobs)
    report(buckets, args.t1, args.t2, args.t3, args.verbose)
    # the skeletons of one name several files of a project write: asset errors, held against the list
    fail = same_name.report(same_name.named_after_files("skel", ".skel", project_files(args.graphics, args.workspace),
                                                        args.graphics),
                            args.same_name_list, SAME_NAME_KINDS, True)

    if args.t3:
        files_of_ref = references.reference_files(ref_biped, REFERENCES)
        files_of_ref.update(references.reference_files(ref_nonbiped, REFERENCES))
        missing = references.not_produced(files_of_ref, [ref for b in buckets.values() for ref in b.get("t3_refs", [])])
        for line in references.not_produced_lines(missing, True):
            print("    " + line)
        fail += len(missing) if args.gate_t3 else 0

    # Non-zero exit if any T1/T2 failure surfaced (T3 mismatches are epsilon-tolerated unless
    # --gate-t3 asks for the accuracy regression gate).
    for k in ("biped", "nonbiped"):
        b = buckets.get(k, {})
        fail += len(b.get("t1_fail", [])) + len(b.get("t2_fail", []))
    if args.gate_t3 and args.t3:
        bb = buckets.get("biped", {})
        nb = buckets.get("nonbiped", {})
        gates = []
        n_cmp = bb.get("total", 0) - len(bb.get("t3_missing_ref", []))
        if n_cmp:
            gates.append(("biped bone set (count and names) 100%", bb.get("t3_boneset_match", 0) >= n_cmp))
            gates.append(("biped bone map and levels of detail 100%", bb.get("t3_tail_match", 0) >= n_cmp))
        n_cmp_nb = nb.get("total", 0) - len(nb.get("t3_missing_ref", []))
        if n_cmp_nb:
            gates.append(("nonbiped bone set (count and names) 100%", nb.get("t3_boneset_match", 0) >= n_cmp_nb))
            gates.append(("nonbiped bone map and levels of detail 100%", nb.get("t3_tail_match", 0) >= n_cmp_nb))
        nt = nb.get("t3_bones_total", 0)
        if nt:
            gates.append(("nonbiped dpos 100% exact", nb.get("t3_bones_exact", 0) >= nt))
            gates.append(("nonbiped drot 100% exact", nb.get("t3_drot_exact", 0) >= nt))
        # Field-level structural floors (currently 100% on both buckets): father links,
        # UnheritScale, LodDisableDistance, the always-constant aux fields (euler/pivot/
        # skinScale/scale33), and the InvBindPos CMatrix state bits.
        for label, bucket in (("biped", bb), ("nonbiped", nb)):
            t = bucket.get("t3_bones_total", 0)
            if not t: continue
            for key, nm in (("t3_father_ok", "father"), ("t3_unherit_ok", "unheritScale"),
                            ("t3_lod_bit", "lodDistance"), ("t3_aux_bit", "aux fields"),
                            ("t3_ibp_state_ok", "invbindpos state bits")):
                gates.append((f"{label} {nm} 100%", bucket.get(key, 0) >= t))
        for name, ok in gates:
            if not ok:
                print(f"T3 GATE FAIL: {name}")
                fail += 1
        for line in below_floors(buckets, floors):
            print(line)
            fail += 1
    sys.exit(1 if fail else 0)

if __name__ == "__main__":
    main()
