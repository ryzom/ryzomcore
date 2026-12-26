#!/usr/bin/env python3
"""Corpus driver for the veget .max -> .veget pipeline (build_gamedata processes/veget's
NelExportVegetable path).

Enumerates every .max under the workspace VegetSourceDirectories (landscape/microveget/<eco>
across the ecosystems that run the veget process — jungle/lacustre/primes_racines/desert) and
runs:

  T1  structural roundtrip:  pipeline_max_corpus_test, no --parse.
  T2  parse/build roundtrip: pipeline_max_corpus_test --parse.
  T3  .veget export:         pipeline_max_export_veget, compared against
        ~/pipeline_export/ecosystems/<eco>/veget/<node>.veget. Equal bytes are equal; a file whose
        bytes differ is parsed with its reference (veget_parse.py) and compared value by value, floats
        within veget_parse.FLOAT_TOL (a float that is not finite is equal to the same value only). Only
        parsed content decides: a reference export carries bytes that hold no value and fields of earlier
        versions, so a byte or size comparison is no evidence either way. A file that cannot be read is
        a difference of that file.
        --min-identical counts the files equal as parsed (byte-identical included), --max-diff the
        files that differ as parsed. --gate-t3 also fails on a reference no file writes any more
        (references.py).
        A vegetable of one name that several files of an ecosystem write is an asset error, printed with all
        its writers (same_name.py, against the list same_name_outputs.txt); each file's copy is compared.

Landing (2026-07-09, §10z-onze): first pass of the tool, size-match verified on the samples;
byte-identity present on the primes_racines sample, float-noise diffs on jungle. Whole-corpus
buckets are the interesting output.
"""

import argparse, os, re, subprocess, sys, collections, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import veget_parse  # same-directory parsed .veget comparison
import corpus_folders  # the folders: the reference (required), the defaults, the outputs of the run
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the outputs of the process this gate compares: their folders in the reference, and their extension
REFERENCES = (("ecosystems/*/veget", ".veget"),)

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("veget",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"



def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


# the sources of the process, as workspace.py takes them
SOURCES = (("VegetSourceDirectories", "veget"),)


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(ecosystem, path)] of the VegetSourceDirectories of the projects that run the veget process (the ecosystems,
    landscape/microveget/<ecosystem>), in workspace order; the ecosystem is the name of the project."""
    return [(project.split("/")[-1], path)
            for project, d, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full)]


def export_command(export_bin, graphics, path, outdir, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a file into outdir, as this gate, gltf_corpus.py and delta_run.py run it."""
    return [export_bin] + list(frame) + ["--db", graphics, path, outdir]


def export_folder(out, eco, index):
    """The folder the T3 export of the file of the given index of the corpus writes into: one of the file's own under the
    folder of its ecosystem, so that what it holds is what that file wrote, whatever runs beside it."""
    return os.path.join(out, eco, "f%d" % index)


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
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on T3 regressions")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="minimum count of exported files equal to their reference as parsed")
    ap.add_argument("--max-diff", type=int, default=1000000,
                    help="maximum count of exported files that differ from their reference as parsed")
    ap.add_argument("--only", default=None, help="substring filter on the .max path")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.bin = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.bin))
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_veget" + EXE)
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

    corpus = enumerate_corpus(args.graphics, args.workspace)
    if args.only:
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[1]]
    if not corpus:
        what = "vegetable source (landscape/microveget/<ecosystem>)" + (" that --only selects" if args.only else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))

    t1_pass = t1_fail = t2_pass = t2_fail = stubs = 0
    export_fail = []

    args.out = corpus_folders.run_folder(args.out, "veget_corpus_out")

    def run_file(indexed):
        index, (eco, path) = indexed
        res = {"eco": eco, "path": path}
        if not is_ole(path):
            res["stub"] = True
            return res
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            # Per-FILE outdir: the old shared per-eco outdir with before/after dir-listing
            # snapshots raced under -j (another thread's outputs landed between the snapshots
            # and were attributed to several files at once — parallel sweeps reported 6x the
            # serial exported count, nondeterministically). One export call per .max means a
            # per-file dir needs no snapshot at all. The folder is the file's own by its index
            # (export_folder), emptied first: it holds what this export wrote.
            outdir = corpus_folders.fresh_folder(export_folder(args.out, eco, index))
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir), capture_output=True, text=True)
            res["t3rc"] = r.returncode
            res["t3out"] = r.stdout
            res["t3err"] = r.stderr
            new = []
            for f in os.listdir(outdir):
                if f.endswith(".veget"):
                    new.append(os.path.join(outdir, f))
            res["t3new"] = new
        return res

    results = []
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for res in ex.map(run_file, enumerate(corpus)):
            results.append(res)

    identical = parsed_equal = parsed_diff = us_only = 0
    parsed_worst = 0.0
    used = []  # the references an output was compared with
    diff_samples = []
    diff_classes = collections.Counter()
    for res in results:
        if res.get("stub"):
            stubs += 1
            continue
        if args.t1:
            if res.get("t1"): t1_pass += 1
            else: t1_fail += 1; print("T1 FAIL %s" % res["path"])
        if args.t2:
            if res.get("t2"): t2_pass += 1
            else: t2_fail += 1; print("T2 FAIL %s" % res["path"])
        if args.t3:
            if res.get("t3rc") != 0:
                export_fail.append(res["path"])
                print("T3 EXPORT FAIL %s" % res["path"])
                sys.stdout.write((res.get("t3err") or "")[-500:])
            for outp in res.get("t3new") or []:
                bn = os.path.basename(outp)
                # Ref location: ~/pipeline_export/ecosystems/<eco>/veget/<bn>
                ref = os.path.join(args.ref, "ecosystems", res["eco"], "veget", bn)
                if not os.path.isfile(ref):
                    us_only += 1
                    continue
                used.append(ref)
                if open(outp, "rb").read() == open(ref, "rb").read():
                    identical += 1
                    continue
                verdict, worst, notes = veget_parse.compare_files(outp, ref)
                if verdict in ("exact", "float", "reordered"):
                    parsed_equal += 1
                    parsed_worst = max(parsed_worst, worst)
                else:
                    parsed_diff += 1
                    diff_classes[", ".join(n.split(" on ")[0].split(" ")[0] for n in notes)] += 1
                    if len(diff_samples) < 15:
                        diff_samples.append("DIFF %s: %s" % (bn, "; ".join(notes[:3])))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail; %d stubs" % (t1_pass, t1_fail, t2_pass, t2_fail, stubs))
    if args.t3:
        total = identical + parsed_equal + parsed_diff + us_only
        print("T3: %d exported: %d byte-identical, %d equal as parsed (bytes differ), %d differ as parsed, %d without reference"
              % (total, identical, parsed_equal, parsed_diff, us_only))
        missing = references.not_produced(references.reference_files(args.ref, REFERENCES), used)
        for line in references.not_produced_lines(missing, not args.only):
            print("    " + line)
        if parsed_equal:
            print("    largest float difference among the files equal as parsed: %.3g (tolerance %g)"
                  % (parsed_worst, veget_parse.FLOAT_TOL))
        if diff_classes:
            print("    what differs: %s" % ", ".join("%s=%d" % kv for kv in diff_classes.most_common()))
        print("    export failures: %d" % len(export_fail))
        for s in diff_samples:
            print("    %s" % s)

    fails = t1_fail + t2_fail + len(export_fail)
    if args.t3:
        # the vegetables of one name several files of an ecosystem write: asset errors, held against the list
        written = [("veget", "ecosystems/" + res["eco"], os.path.basename(p), same_name.source_name(res["path"], args.graphics))
                   for res in results for p in sorted(res.get("t3new") or [])]
        fails += same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.only)
    if args.gate_t3 and args.t3:
        fails += 0 if args.only else len(missing)
        floor = references.below_floor("vegetables equal to their reference as parsed", identical + parsed_equal, args.min_identical)
        if floor:
            print(floor)
            fails += 1
        if parsed_diff > args.max_diff:
            print("GATE: %d files differ as parsed, at most %d" % (parsed_diff, args.max_diff))
            fails += parsed_diff - args.max_diff
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
