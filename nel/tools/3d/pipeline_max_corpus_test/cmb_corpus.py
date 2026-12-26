#!/usr/bin/env python3
"""Corpus driver for the .max -> .cmb collision-mesh pipeline (build_gamedata processes/rbank's
direct cmb_export.ms path, and the ligo process's own exportCollisionsFromZone call).

Two GATED tiers, both driven by the single pipeline_max_export_cmb tool — the ligo tier is a
real Max export step (`nel_ligo_export.ms` calls `NelExportCollision` per brick exactly like it
calls `NelExportInstanceGroup` for `.ig`), landing brick-level `.cmb` files in
`LigoEcosystemCmbExportDirectory` that `land_exporter` then uses as `RefCMBDir` to build the
placed-instance `.cmb` set `rbank`'s "Build rbank indoor" step consumes for `.rbank`/`.gr`/`.lr`.
So the ligo tier is exactly as load-bearing as the standalone one, and the gate treats it that way.

  direct  RBankCmbSourceDirectories (== ShapeSourceDirectories) under continents/indoors/
          directories.py: the 16 construction .max files, one .cmb per distinct ig name inside,
          compared against ~/pipeline_export/continents/indoors/rbank_cmb_export/<name>.cmb.

  ligo    the same zonematerial-*/zonespecial-*/zonetransition-* brick corpus as
          ligo_ig_corpus.py/zone_corpus.py (LigoMaxSourceDirectory of the workspace), run through
          pipeline_max_export_cmb --ligo, compared against
          ~/pipeline_export/ecosystems/<eco>/ligo_es/cmb/<igname>.cmb.

--gate-t3, for the tiers that run: every failed export fails; a collision mesh that differs from its reference fails, but
for those EXPECTED_DIFFERENCES lists, each with the words of its compare, and so does one of those that differs in another
way or no longer differs; a reference no file writes any more fails (references.py), and so do fewer collision meshes equal
to their reference than --min-identical and --min-ligo-identical. A T1 or T2 failure fails every run.

A collision mesh of one name that several files of a project write (several bricks of an ecosystem in the ligo tier) is
an asset error, printed with all its writers (same_name.py, against the list same_name_outputs.txt).
"""

import argparse, math, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the reference (required), the defaults, the outputs of the run
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the differences listed, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write
import zone_corpus  # the ligo bricks

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# The collision meshes that differ from their reference for a known reason, by (project, name): the words of the compare
# (compare_cmb). Both are of the ligo tier, and have a spline with a closed curve inside another: the modelling program
# caps it as a hole of the curve around it, which is not built. Every other one is byte-identical to the reference of
# 2026-12-14, whose collision meshes of the matis town hall annexe were exported again on 2026-12-22 from the corrected
# source: the 16 of the direct tier (16 files) and 219 of the ligo tier (1201 bricks).
EXPECTED_DIFFERENCES = {
    ("ecosystems/desert", "FY_CN_caravanserail_A_brandon.cmb"): "305 vertices and 199 faces, the reference 259 and 202",
    ("ecosystems/jungle", "zo_mairie_village_a.cmb"): "362 vertices and 393 faces, the reference 355 and 397",
}

# the outputs this gate compares: their folders in the reference, and their extension
DIRECT_REFERENCES = (("*/*/rbank_cmb_export", ".cmb"),)
LIGO_REFERENCES = (("ecosystems/*/ligo_es/cmb", ".cmb"),)

# float32 position tolerance for the direct tier's "close" classification (x87-vs-SSE /
# operation-order noise — same POS_EPS-style tier already established for ig/zone/shape).
def pos_eps(mag):
    return max(1e-5, 3e-7 * mag)


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def parse_cmb(path):
    d = read_bytes(path)
    o = 0
    (nv,) = struct.unpack_from("<I", d, o); o += 4
    verts = []
    for _ in range(nv):
        v = struct.unpack_from("<fff", d, o); o += 12
        verts.append(v)
    (nf,) = struct.unpack_from("<I", d, o); o += 4
    faces = []
    for _ in range(nf):
        v0, v1, v2 = struct.unpack_from("<III", d, o); o += 12
        vis = d[o:o + 3]; o += 3
        surf, mat = struct.unpack_from("<ii", d, o); o += 8
        faces.append((v0, v1, v2, vis, surf, mat))
    return verts, faces


def compare_cmb(ours, ref):
    """The compare of a collision mesh with its reference: (status, words), the status "match" (byte-identical), "close"
    (its faces are the same and its vertices within the tolerance), "diff" (the words say what differs: the counts, or where
    they are equal the faces and the vertices) or "noref"."""
    if not os.path.isfile(ref):
        return "noref", ""
    if read_bytes(ours) == read_bytes(ref):
        return "match", ""
    try:
        av, af = parse_cmb(ours)
        bv, bf = parse_cmb(ref)
    except struct.error as e:
        return "diff", "not read: %s" % e
    if len(av) != len(bv) or len(af) != len(bf):
        return "diff", "%d vertices and %d faces, the reference %d and %d" % (len(av), len(af), len(bv), len(bf))
    words = []
    faces = sum(1 for x, y in zip(af, bf) if x != y)
    if faces:
        words.append("%d of %d faces differ" % (faces, len(af)))
    far = [d for d, eps in ((math.sqrt(sum((p - q) ** 2 for p, q in zip(x, y))), pos_eps(math.sqrt(sum(p * p for p in x)) or 1.0))
                            for x, y in zip(av, bv)) if not d <= eps]
    if far:
        words.append("%d of %d vertices differ, by up to %.3g" % (len(far), len(av), max(far)))
    return ("diff", "; ".join(words)) if words else ("close", "")


def compared(outdir, refdir):
    """The collision meshes an export wrote into its folder, each compared with its reference: [(name, status, words, path
    of the reference)], by name."""
    out = []
    for name in sorted(f for f in os.listdir(outdir) if f.endswith(".cmb")):
        ref = os.path.join(refdir, name)
        out.append((name,) + compare_cmb(os.path.join(outdir, name), ref) + (ref,))
    return out


def ligo_report(results):
    """The counts of the ligo tier and its lines, from the results of the bricks in the order the export
    reads them (zone_corpus.ligo_bricks): each {"path", "eco", "igs": [(name, status, words, reference)] (compared)}, with
    "exportfail": the end of its error output, when its export failed. The export of a brick that fails writes the
    collision meshes of its other groups all the same (exit code 1): they are compared as any, and the
    failure is counted apart. A .cmb of a name two bricks of an ecosystem write (an asset error, said
    with its writers by same_name.py) is counted once, as the last writes it, the copy a run of the
    export process leaves in the reference: the export writes the collision meshes of each brick in
    turn into the folder of the ecosystem. A line names each .cmb that differs, the brick that
    writes it and what differs, and each brick whose export fails with the last line of its error output. Returns
    (counts, lines, {(project, name): words of the .cmb that differ})."""
    counts = {"match": 0, "close": 0, "diff": 0, "noref": 0, "exportfail": 0}
    lines = []
    found = {}
    last = {}
    for index, res in enumerate(results):
        for name, status, words, ref in res.get("igs", []):
            last[(res["eco"], name)] = index
    for index, res in enumerate(results):
        if "exportfail" in res:
            counts["exportfail"] += 1
            tail = res["exportfail"].strip().splitlines()
            lines.append("    LIGO EXPORT FAIL %s: %s" % (res["path"], tail[-1] if tail else "(no error output)"))
        for name, status, words, ref in res.get("igs", []):
            if last[(res["eco"], name)] != index:
                continue
            counts[status] += 1
            if status == "diff":
                found[("ecosystems/" + res["eco"], name)] = words
                lines.append("    LIGO DIFF %s/%s (%s): %s" % (res["eco"], name, os.path.basename(res["path"]), words))
    return counts, lines, found


# the direct sources, as workspace.py takes them
SOURCES = (("RBankCmbSourceDirectories", "rbank"),)


def direct_files(graphics_dir, workspace_dir):
    """[(project, path)] of the direct sources: the .max files of the RBankCmbSourceDirectories of the projects that run the
    rbank process (those of continents/indoors, the folders of its ShapeSourceDirectories: the 16 construction files;
    the other continents give none), in workspace order."""
    return [(project, path)
            for project, d, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full)]


def export_command(export_bin, graphics, path, outdir, ligo, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a file into outdir, by the flow of the ligo process for a brick (ligo), as this
    gate, gltf_corpus.py and delta_run.py run it."""
    return [export_bin] + list(frame) + ["--db", graphics] + (["--ligo"] if ligo else []) + [path, outdir]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=corpus_folders.DEFAULT_REFERENCE)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--out", default=None, help="the folder of the outputs, kept (default: one of the run's own in the temporary folder, removed at its end)")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--ligo", action="store_true", help="also run the ligo-brick tier (slow, gated same as direct)")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on the T3 results the docstring lists")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="--gate-t3: the least count of direct collision meshes equal to their reference")
    ap.add_argument("--min-ligo-identical", type=int, default=0,
                    help="--gate-t3 with --ligo: the least count of collision meshes of the bricks equal to their reference")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.bin = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.bin))
    if args.all:
        args.t1 = args.t2 = args.t3 = args.ligo = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_cmb" + EXE)
    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        return SKIP_CODE
    if args.t3:
        try:
            args.ref = corpus_folders.require_dir(args.ref, "--ref")
        except corpus_folders.FolderError as e:
            print(e)
            return 2
        print("reference: %s (--ref)" % args.ref)
    skip = corpus_folders.skip_missing_programs([corpus_bin] + ([export_bin] if args.t3 else []))
    if skip:
        print(skip)
        return SKIP_CODE

    direct_sources = direct_files(args.graphics, args.workspace)
    if not direct_sources:
        print(corpus_folders.skip_no_files("direct collision mesh source (RBankCmbSourceDirectories)",
                                           [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE
    print("corpus: %d direct cmb-source .max files" % len(direct_sources))
    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES + (zone_corpus.SOURCES if args.ligo else ())))

    args.out = corpus_folders.run_folder(args.out, "cmb_corpus_out")

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    direct_match = direct_close = direct_diff = direct_noref = direct_exportfail = 0

    def process_direct(indexed):
        idx, (project, path) = indexed
        res = {"path": path, "project": project, "t1": None, "t2": None, "igs": []}
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            outdir = corpus_folders.fresh_folder(os.path.join(args.out, "direct%d" % idx))  # the folder of the file's own: it holds what this export wrote
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir, False), capture_output=True, text=True)
            # (an export that fails writes the collision meshes it builds: those are compared as any)
            if r.returncode not in (0, 3):
                res["exportfail"] = r.stderr[-300:] if r.stderr else ""
            res["igs"] = compared(outdir, os.path.join(args.ref, project, "rbank_cmb_export"))
        return res

    def process_ligo(indexed):
        idx, (eco, path) = indexed
        outdir = corpus_folders.fresh_folder(os.path.join(args.out, "ligo%d" % idx))
        r = subprocess.run(export_command(export_bin, args.graphics, path, outdir, True), capture_output=True, text=True)
        res = {"path": path, "eco": eco}
        # (a brick whose export fails writes the collision meshes of its other groups: those are compared as any)
        if r.returncode not in (0, 3):
            res["exportfail"] = r.stderr[-200:] if r.stderr else ""
        res["igs"] = compared(outdir, os.path.join(args.ref, "ecosystems", eco, "ligo_es", "cmb"))
        return res

    # The direct files and the bricks of the ligo tier in one pool, the bricks queued after the direct files: each
    # writes into a folder of its own (direct<n>, ligo<n>) and reads nothing the other tier writes, so the bricks do not
    # wait for the slowest direct file. The results are taken in the order of each tier.
    ligo_corpus = zone_corpus.ligo_bricks(args.graphics, args.workspace) if args.ligo else []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        direct_futures = [ex.submit(process_direct, item) for item in enumerate(direct_sources)]
        ligo_futures = [ex.submit(process_ligo, item) for item in enumerate(ligo_corpus)]
        results = [future.result() for future in direct_futures]
        lresults = [future.result() for future in ligo_futures]
    # every collision mesh with its file and project, in the order of the corpus
    written = [("cmb", res["project"], name, same_name.source_name(res["path"], args.graphics))
               for res in results for name, status, words, ref in res["igs"]]
    kept = {}  # of a collision mesh of one name several files of a project write, the file whose copy is compared
    found = {}  # the collision meshes that differ: {(project, name): the words of the compare}

    for res in results:
        if res.get("t1") is not None:
            if res["t1"]:
                t1_pass += 1
            else:
                t1_fail += 1
                print("T1 FAIL %s" % res["path"])
        if res.get("t2") is not None:
            if res["t2"]:
                t2_pass += 1
            else:
                t2_fail += 1
                print("T2 FAIL %s" % res["path"])
        if "exportfail" in res:
            direct_exportfail += 1
            print("T3 EXPORT FAIL %s: %s" % (res["path"], res["exportfail"]))
        for name, status, words, ref in res["igs"]:
            if status == "match":
                direct_match += 1
            elif status == "close":
                direct_close += 1
            elif status == "noref":
                direct_noref += 1
            else:
                direct_diff += 1
                found[(res["project"], name)] = words
                print("T3 DIFF %s/%s: %s" % (res["project"], name, words))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail" % (t1_pass, t1_fail, t2_pass, t2_fail))
    if args.t3:
        print("T3 direct: %d byte-identical, %d within float tolerance, %d differ, %d without ref, %d export failures"
              % (direct_match, direct_close, direct_diff, direct_noref, direct_exportfail))

    ligo_match = ligo_close = ligo_diff = ligo_noref = ligo_exportfail = 0
    if args.ligo:
        print("\nligo corpus: %d brick .max files (gated same as direct); %d stubs"
              % (len(ligo_corpus), len(zone_corpus.brick_files(args.graphics, args.workspace)) - len(ligo_corpus)))
        counts, lines, ligo_found = ligo_report(lresults)
        found.update(ligo_found)
        for line in lines:
            print(line)
        for res in lresults:
            source = same_name.source_name(res["path"], args.graphics)
            for name, status, words, ref in res["igs"]:
                written.append(("ligo_cmb", "ecosystems/" + res["eco"], name, source))
                # (ligo_report counts the last writer's copy)
                kept[("ligo_cmb", "ecosystems/" + res["eco"], name.lower())] = source
        ligo_match, ligo_close, ligo_diff, ligo_noref, ligo_exportfail = (
            counts[k] for k in ("match", "close", "diff", "noref", "exportfail"))
        print("ligo T3: %d byte-identical, %d within float tolerance, %d differ, %d without ref, %d export failures"
              % (ligo_match, ligo_close, ligo_diff, ligo_noref, ligo_exportfail))

    fails = t1_fail + t2_fail
    if args.t3:
        # the collision meshes of one name several files of a project write: asset errors, held against the list (those
        # of the ligo tier with --ligo)
        fails += same_name.report(written, args.same_name_list, ("cmb", "ligo_cmb") if args.ligo else ("cmb",), True,
                                  kept)
        # the differences against the list (that of the ligo tier when it runs), and the references no file wrote
        listed = dict((key, words) for key, words in EXPECTED_DIFFERENCES.items() if args.ligo or not key[0].startswith("ecosystems/"))
        as_listed, others, gone = references.listed_differences(found, listed, True)
        print("    differ as listed (EXPECTED_DIFFERENCES): %d" % len(as_listed))
        missing = references.not_produced(references.reference_files(args.ref, DIRECT_REFERENCES + (LIGO_REFERENCES if args.ligo else ())),
                                          [ref for res in results + lresults for name, status, words, ref in res["igs"]])
        lines = (["DIFFERS NOT AS LISTED: %s/%s: %s, listed: %s" % (key + (found[key], listed[key])) for key in others if key in listed]
                 + ["EXPECTED DIFFERENCE GONE: %s/%s no longer differs from the reference (take it off EXPECTED_DIFFERENCES)" % key
                    for key in gone]
                 + references.not_produced_lines(missing, True))
        floors = [references.below_floor("direct collision meshes equal to their reference", direct_match + direct_close, args.min_identical),
                  references.below_floor("ligo collision meshes equal to their reference", ligo_match + ligo_close, args.min_ligo_identical)
                  if args.ligo else None]
        for line in lines + [floor for floor in floors if floor]:
            print("    " + line)
        if args.gate_t3:
            fails += direct_exportfail + ligo_exportfail + len(others) + len(gone) + len(missing) + sum(1 for floor in floors if floor)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
