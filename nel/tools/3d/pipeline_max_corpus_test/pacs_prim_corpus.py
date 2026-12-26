#!/usr/bin/env python3
"""Corpus driver for the pacs_prim .max -> .pacs_prim pipeline (build_gamedata
processes/pacs_prim's NelExportPACSPrimitives path).

Enumerates every .max under PacsPrimSourceDirectories (ecosystems/<eco>/directories.py:
DatabaseRootPath + "/decors/vegetations", i.e. stuff/<race>/decors/vegetations for the
desert/jungle/lacustre/primes_racines ecosystems) and runs:

  T1  structural roundtrip:  pipeline_max_corpus_test, no --parse.
  T2  parse/build roundtrip: pipeline_max_corpus_test --parse.
  T3  .pacs_prim export:     pipeline_max_export_pacs_prim, compared against
        ~/pipeline_export/ecosystems/<eco>/pacs_prim/<name>.pacs_prim: equal bytes are equal; files
        whose bytes differ are parsed and their XML trees compared (xml_compare.py: structure exactly,
        numbers within 1e-5), and only a parsed difference counts. A source with zero PACS
        primitives (exit code 3, no output) has no reference either: --gate-t3 fails on a reference
        no file writes any more (references.py), and on fewer files equal to their reference than
        --min-identical.

The process names the primitives of a file after the file, into the folder of its ecosystem: files of one name in two
source folders of an ecosystem write one output, an asset error printed with all its writers (same_name.py, against the
list same_name_outputs.txt).

Landing state (2026-07-08): 509 corpus files, 493 with PACS primitives, all 493 byte-identical
against the reference (0 diffs) — see pipeline_max_design.md.
"""

import argparse, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import xml_compare  # same-directory parsed XML comparison
import corpus_folders  # the folders: the reference (required) and the defaults
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the outputs of the process this gate compares: their folders in the reference, and their extension
REFERENCES = (("ecosystems/*/pacs_prim", ".pacs_prim"),)

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("pacs_prim",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# the sources of the process, as workspace.py takes them
SOURCES = (("PacsPrimSourceDirectories", "pacs_prim"),)


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(ecosystem, path)] of the PacsPrimSourceDirectories of the projects that run the pacs_prim process (the ecosystems,
    stuff/<race>/decors/vegetations), in workspace order; the ecosystem is the name of the project."""
    return [(project.split("/")[-1], path)
            for project, d, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full)]


def export_command(export_bin, path, out, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a file into out, as this gate, gltf_corpus.py and delta_run.py run it."""
    return [export_bin] + list(frame) + [path, out]


def export_path(tempdir, pid, index, path):
    """The file the T3 export of the file of the given index of the corpus writes into the temporary folder: named after
    the process of the run and the index as well as the file, so that two files of one name in two ecosystems, which run
    side by side in the pool, and two runs at once write paths of their own."""
    return os.path.join(tempdir, "pacs_prim_corpus.%d.%d.%s.pacs_prim" % (pid, index, os.path.splitext(os.path.basename(path))[0]))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=corpus_folders.DEFAULT_REFERENCE)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on the T3 results the docstring lists")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="--gate-t3: the least count of files equal to their reference (byte-identical or as parsed XML)")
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
    export_bin = os.path.join(args.bin, "pipeline_max_export_pacs_prim" + EXE)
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
    if not corpus:
        print(corpus_folders.skip_no_files("PACS primitive source (stuff/<race>/decors/vegetations)", [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE
    print("corpus: %d pacs_prim-source .max files" % len(corpus))
    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))

    def process_file(indexed):
        idx, (eco, path) = indexed
        res = {"eco": eco, "path": path, "t1": None, "t2": None, "t3": None}
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            base = os.path.splitext(os.path.basename(path))[0]
            out = export_path(tempfile.gettempdir(), os.getpid(), idx, path)
            r = subprocess.run(export_command(export_bin, path, out), capture_output=True, text=True)
            if r.returncode == 3:
                res["t3"] = ("nothing", None)
            elif r.returncode != 0 or not os.path.isfile(out):
                res["t3"] = ("exportfail", (r.stderr[-300:] if r.stderr else "") + ("" if r.returncode else "exit code 0 and no file"))
            else:
                ref = res["ref"] = os.path.join(args.ref, "ecosystems", eco, "pacs_prim", base + ".pacs_prim")
                if not os.path.isfile(ref):
                    res["t3"] = ("noref", None)
                elif open(out, "rb").read() == open(ref, "rb").read():
                    res["t3"] = ("match", None)
                else:
                    verdict, worst, notes = xml_compare.compare_files(out, ref)
                    if verdict in ("exact", "tolerance"):
                        res["t3"] = ("parsed", "%s, largest difference %g" % (verdict, worst))
                    else:
                        res["t3"] = ("diff", "; ".join(notes[:3]))
                try:
                    os.unlink(out)
                except OSError:
                    pass
        return res

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = list(ex.map(process_file, enumerate(corpus)))

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    nothing = export_fail = match = parsed = noref = diff = 0
    diffs = []
    for res in results:
        if res["t1"] is not None:
            if res["t1"]:
                t1_pass += 1
            else:
                t1_fail += 1
                print("T1 FAIL %s" % res["path"])
        if res["t2"] is not None:
            if res["t2"]:
                t2_pass += 1
            else:
                t2_fail += 1
                print("T2 FAIL %s" % res["path"])
        t3 = res["t3"]
        if t3 is None:
            continue
        kind, detail = t3
        if kind == "nothing":
            nothing += 1
        elif kind == "exportfail":
            export_fail += 1
            print("T3 EXPORT FAIL %s: %s" % (res["path"], detail))
        elif kind == "match":
            match += 1
        elif kind == "parsed":
            parsed += 1
            print("T3 PARSED-EQUAL %s: %s" % (res["path"], detail))
        elif kind == "noref":
            noref += 1
        else:
            diff += 1
            diffs.append(res["path"])
            print("T3 DIFF %s: %s" % (res["path"], detail))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail" % (t1_pass, t1_fail, t2_pass, t2_fail))
    if args.t3:
        print("T3: %d nothing-to-export, %d export failures" % (nothing, export_fail))
        print("    %d byte-identical, %d equal as parsed XML (bytes differ), %d differ as parsed XML, %d without ref"
              % (match, parsed, diff, noref))
        missing = references.not_produced(references.reference_files(args.ref, REFERENCES), [res.get("ref") for res in results])
        floor = references.below_floor("files of PACS primitives equal to their reference", match + parsed, args.min_identical)
        for line in references.not_produced_lines(missing, True) + ([floor] if floor else []):
            print("    " + line)

    fails = t1_fail + t2_fail + export_fail
    # the primitives of one name several files of an ecosystem write: asset errors, held against the list
    fails += same_name.report(
        same_name.named_after_files("pacs_prim", ".pacs_prim", [("ecosystems/" + eco, path) for eco, path in corpus],
                                    args.graphics),
        args.same_name_list, SAME_NAME_KINDS, True)
    if args.gate_t3 and args.t3:
        fails += diff + len(missing) + (1 if floor else 0)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
