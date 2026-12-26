#!/usr/bin/env python3
"""Corpus driver for the ig .max -> .ig pipeline.

Enumerates every ig-source .max from the ryzomcore_leveldesign workspace configs
(IgOtherSourceDirectories + IgLandSourceDirectories over the projects running "ig" — the exact listing
build_gamedata processes/ig/1_export.py drives), and runs test tiers:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  .ig export:            pipeline_max_export_ig per file, then per exported ig:
        - direct tier: byte-compare against the raw intermediate export under --igref
          (~/pipeline_export/<group>/<project>/ig_static_other/<igname>.ig — the 1_export
          stage outputs of the original pipeline, run on the Max side). Byte-identity is
          the target; a field compare with --mask-uninit (SunContribution/Light[] are
          uninitialized memory in the reference exporter) classifies near-misses.
        - processed tier, when --ref is given: structural compare (pipeline_max_export_ig
          --compare --mask-lighting) against the FINAL client data references under --ref
          (a core4_data folder: *_ig + outgame + sky) — these are elevated + lighted, so
          lighting fields are masked (lights compared as subset) and Pos.z differences are
          masked (heightmap elevation class).

The export is given no particle folder: the clusterize link test reads the particle system of an FX
instance where the instance stores it, in the graphics folder (--db), as the export plugin opens it.
A reference folder given that is not there is an error (exit 2).

--gate-t3 fails on a direct-tier difference beyond --max-direct-diff, on a reference of the direct tier no file writes any
more (references.py) and on fewer groups equal to their reference than --min-identical, besides the failures of T1, T2 and
the exports, which fail every run.

An instance group of one name that several files of a project write is an asset error, printed with all its writers
(same_name.py, against the list same_name_outputs.txt). Of its copies the first file's is compared, the one a run of
the export process leaves in the reference, for as long as the assets have the fault: the export script of the process
writes an instance group only where it is older than the .max file (NeLTestFileDate in ig_export.ms).

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, subprocess, sys, collections, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the reference (required), the defaults, the outputs of the run
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the differences listed, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the outputs of the process this gate compares: their folders in the reference, and their extension
REFERENCES = (("*/*/ig_static_other", ".ig"),)

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("ig",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"


# the sources of the process, as workspace.py takes them
SOURCES = (("IgOtherSourceDirectories", "ig"), ("IgLandSourceDirectories", "ig"))


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(project, kind, source_subdir, max_path)] of the IgOtherSourceDirectories ("other") and IgLandSourceDirectories
    ("land") of the projects that run the ig process, in workspace order, unique by path."""
    out = []
    seen = set()
    for project, ns, pns in workspace.projects(workspace_dir, "ig"):
        for kind, dirs in (("other", ns.get("IgOtherSourceDirectories") or []),
                           ("land", ns.get("IgLandSourceDirectories") or [])):
            for dd in dirs:
                full = workspace.resolve(graphics_dir, dd)
                if not full:
                    continue
                for p in workspace.max_files(full):
                    if p in seen:
                        continue
                    seen.add(p)
                    out.append((project, kind, dd, p))
    return out


def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


def export_command(export_bin, graphics, path, outdir):
    """The command line of the T3 export of a file into outdir, as this gate and delta_run.py run it."""
    return [export_bin, "--frame", "0", "--db", graphics, path, outdir]


def find_refs(ref_dir):
    """ig name (lower, with .ig) -> [paths] over all reference dirs."""
    refs = collections.defaultdict(list)
    dirs = []
    for d in sorted(os.listdir(ref_dir)):
        if d.endswith("_ig") or d in ("outgame", "sky"):
            dirs.append(os.path.join(ref_dir, d))
    for d in dirs:
        for f in os.listdir(d):
            if f.endswith(".ig"):
                refs[f.lower()].append(os.path.join(d, f))
    return refs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=None, help="core4_data folder of the processed tier (not run without it)")
    ap.add_argument("--igref", default=corpus_folders.DEFAULT_REFERENCE, help="the reference export (the direct tier)")
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--out", default=None, help="the folder of the outputs, kept (default: one of the run's own in the temporary folder, removed at its end)")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on structural T3 regressions")
    ap.add_argument("--max-direct-diff", type=int, default=0,
                    help="allowed direct-ref field-compare failures under --gate-t3 (regression guard, 0 = strict — retired 2026-07-08 when the last open TR_hall_reu_vitrine_decors diff closed via §10w's Edit Mesh 0x0130 fix)")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="--gate-t3: the least count of instance groups equal to their direct reference (byte-identical, or but "
                         "for the bytes the reference leaves uninitialised)")
    ap.add_argument("--only", default=None, help="substring filter on the .max path")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.igref, args.bin = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.igref, args.bin))
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_ig" + EXE)
    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        return SKIP_CODE
    try:
        if args.t3:
            args.igref = corpus_folders.require_dir(args.igref, "--igref")
            if args.ref:
                args.ref = corpus_folders.require_dir(args.ref, "--ref", "")  # the processed tier, which the gate does not run
    except corpus_folders.FolderError as e:
        print(e)
        return 2
    if args.t3:
        print("reference: %s (--igref)%s" % (args.igref, "; processed tier: %s (--ref)" % args.ref if args.ref else "; processed tier not run (no --ref)"))
    skip = corpus_folders.skip_missing_programs([corpus_bin, export_bin])
    if skip:
        print(skip)
        return SKIP_CODE

    corpus = enumerate_corpus(args.graphics, args.workspace)
    if args.only:
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[3]]
    if not corpus:
        what = "source file of the ig process" + (" that --only selects" if args.only else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))

    refs = find_refs(args.ref) if args.ref else {}

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    stubs = 0
    exported = 0
    export_fail = []
    nothing = 0
    direct_match = direct_diff = direct_near = 0
    direct_noref = []
    direct_field_counter = collections.Counter()
    struct_match = struct_diff = 0
    noref = []
    diff_details = []
    field_counter = collections.Counter()

    args.out = corpus_folders.run_folder(args.out, "ig_corpus_out")

    import glob as _glob

    # Per-file worker (parallel): runs T1/T2/T3 and the per-ig reference compares, returns a
    # result record. Each file exports into its OWN output dir so parallel runs never race on the
    # shared listing. Aggregation stays serial (below), in submission order, so output is
    # identical to a serial run.
    def process_file(indexed):
        idx, (proj, kind, subdir, path) = indexed
        res = {"proj": proj, "subdir": subdir, "path": path, "stub": False, "t1": None, "t2": None, "t3": None, "igs": []}
        if not is_ole(path):
            res["stub"] = True
            return res
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            outdir = corpus_folders.fresh_folder(os.path.join(args.out, "f%d" % idx))  # the folder of the file's own: it holds what this export wrote
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir), capture_output=True, text=True)
            if r.returncode == 3:
                res["t3"] = "nothing"
                return res
            # (an export that fails writes the groups it builds: they are compared as any)
            res["t3"] = "exported" if r.returncode == 0 else ("exportfail", r.stderr[-500:] if r.stderr else "")
            leaf = proj.split("/")[-1]
            for igfile in sorted(f for f in os.listdir(outdir) if f.endswith(".ig")):
                ours = os.path.join(outdir, igfile)
                ig = {"name": igfile, "direct": None, "struct": None}
                cands = _glob.glob(os.path.join(args.igref, "*", leaf, "ig_static_other", igfile))
                if not cands:
                    cands = _glob.glob(os.path.join(args.igref, "*", "*", "ig_static_other", igfile))
                if cands:
                    dpath = ig["ref"] = cands[0]
                    if open(ours, "rb").read() == open(dpath, "rb").read():
                        ig["direct"] = ("match", "")
                    else:
                        r3 = subprocess.run([export_bin, "--compare", ours, dpath, "--mask-uninit"],
                                            capture_output=True, text=True)
                        ig["direct"] = ("near" if r3.returncode == 0 else "diff", r3.stdout)
                else:
                    ig["direct"] = ("noref", "")
                rlist = refs.get(igfile.lower())
                if not rlist:
                    ig["struct"] = ("noref", "")
                else:
                    r2 = subprocess.run([export_bin, "--compare", ours, rlist[0], "--mask-lighting", "--mask-z"],
                                        capture_output=True, text=True)
                    ig["struct"] = ("match" if r2.returncode == 0 else "diff", r2.stdout)
                res["igs"].append(ig)
        return res

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = list(ex.map(process_file, enumerate(corpus)))

    # Serial aggregation in submission order (deterministic output). An ig of a name several .max files write is an asset
    # error (said below with its writers); of its copies the first file's in a source folder is compared, the one a run of
    # the export process leaves in the reference (ig_export.ms skips an ig newer than the .max file), for as long as the
    # assets have the fault.
    seen_ig = set()
    written = []  # (kind, project, ig file, source file) in the order of the corpus
    compared = {}
    for res in results:
        proj, path = res["proj"], res["path"]
        if res["stub"]:
            stubs += 1
            continue
        if res["t1"] is not None:
            if res["t1"]:
                t1_pass += 1
            else:
                t1_fail += 1
                print("T1 FAIL %s" % path)
        if res["t2"] is not None:
            if res["t2"]:
                t2_pass += 1
            else:
                t2_fail += 1
                print("T2 FAIL %s" % path)
        t3 = res["t3"]
        if t3 == "nothing":
            nothing += 1
        elif isinstance(t3, tuple) and t3[0] == "exportfail":
            export_fail.append(path)
            print("T3 EXPORT FAIL %s" % path)
            sys.stdout.write(t3[1])
        elif t3 == "exported":
            exported += 1
        if t3 is not None and t3 != "nothing":
            for ig in res["igs"]:
                igfile = ig["name"]
                source = same_name.source_name(path, args.graphics)
                written.append(("ig", proj, igfile, source))
                key = (res["subdir"], igfile)
                if key in seen_ig:
                    continue
                seen_ig.add(key)
                compared.setdefault(("ig", proj, igfile.lower()), source)
                dk, dout = ig["direct"]
                if dk == "match":
                    direct_match += 1
                elif dk == "near":
                    direct_near += 1
                    diff_details.append(("direct-uninit-only", path, igfile))
                elif dk == "diff":
                    direct_diff += 1
                    fields = set()
                    for line in dout.splitlines():
                        for m in re.finditer(r" ([A-Za-z]+)\(", line):
                            fields.add(m.group(1))
                        if line.startswith("DIFF num"):
                            fields.add(line.split()[1])
                        for m in re.finditer(r" (LightMissing|Ambient|Diffuse|Specular|Attenuation|AnimatedLight|LightGroup|SpotDirection|SpotAngle|StaticLightEnabled|AvoidStaticLightPreCompute|LocalAmbientId|DontCastShadowForInterior|DontCastShadowForExterior|DontAddToScene|Visible)\b", line):
                            fields.add(m.group(1))
                    for f in fields:
                        direct_field_counter[f] += 1
                    diff_details.append(("direct", path, igfile, sorted(fields)))
                else:  # noref
                    direct_noref.append((proj, igfile))
                sk, sout = ig["struct"]
                if sk == "noref":
                    noref.append((proj, igfile))
                elif sk == "match":
                    struct_match += 1
                else:
                    struct_diff += 1
                    fields = set()
                    for line in sout.splitlines():
                        for m in re.finditer(r" ([A-Za-z]+)\(", line):
                            fields.add(m.group(1))
                        if line.startswith("DIFF num"):
                            fields.add(line.split()[1])
                    for f in fields:
                        field_counter[f] += 1
                    diff_details.append(("struct", path, igfile, sorted(fields)))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail; %d stubs" % (t1_pass, t1_fail, t2_pass, t2_fail, stubs))
    if args.t3:
        print("T3: %d files exported, %d export failures, %d files with nothing to export" % (exported, len(export_fail), nothing))
        print("    direct-ref (raw intermediates): %d byte-identical, %d uninit-bytes-only, %d differ, %d without ref"
              % (direct_match, direct_near, direct_diff, len(direct_noref)))
        if direct_field_counter:
            print("    direct diff fields: %s" % ", ".join("%s=%d" % kv for kv in direct_field_counter.most_common()))
        if args.ref:
            print("    processed-ref (final client data, lighting+z masked): %d match, %d differ" % (struct_match, struct_diff))
            if noref:
                print("    no reference found: %s" % ", ".join("%s:%s" % (p, f) for p, f in noref[:10]))
        if direct_noref:
            print("    no direct reference: %s" % ", ".join("%s:%s" % (p, f) for p, f in direct_noref[:10]))
        if field_counter:
            print("    struct diff fields: %s" % ", ".join("%s=%d" % kv for kv in field_counter.most_common()))
        for d in diff_details[:40]:
            print("    DIFF %s" % (d,))
        missing = references.not_produced(references.reference_files(args.igref, REFERENCES),
                                          [ig.get("ref") for res in results for ig in res["igs"]])
        for line in references.not_produced_lines(missing, not args.only):
            print("    " + line)

    fails = t1_fail + t2_fail + len(export_fail)
    if args.t3:
        # the igs of one name several files of a project write: asset errors, held against the list
        fails += same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.only, compared)
    if args.gate_t3 and args.t3:
        if direct_diff > args.max_direct_diff:
            fails += direct_diff - args.max_direct_diff
        if not args.only:
            fails += len(missing)
        floor = references.below_floor("instance groups equal to their reference", direct_match + direct_near, args.min_identical)
        if floor:
            print("    " + floor)
            fails += 1
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
