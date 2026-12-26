#!/usr/bin/env python3
"""Corpus driver for the ligo-brick .max -> .ig pipeline (build_gamedata processes/ligo's
exportInstanceGroupFromZone, as opposed to ig_corpus.py which drives the standalone processes/ig
ig_export.ms path).

Enumerates every ligo-source .max from the LigoMaxSourceDirectory of the workspace (the listing of
zone_corpus.py, landscape/ligo/<eco>/max of desert/jungle/lacustre/primes_racines), filtered to the
zonematerial-*/zonespecial-*/zonetransition-* protocol files, and runs test tiers:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  .ig export:            pipeline_max_export_ig --ligo per file, then per exported ig,
        byte-compare against the raw intermediate export under --ref
        (~/pipeline_export/ecosystems/<eco>/ligo_es/igs/<name>.ig — the same 1_export-stage
        output ig_corpus.py's direct tier compares the standalone process against). A field
        compare with --mask-uninit (SunContribution/Light[]/light order — the same reference
        exporter uninitialized-memory classes ig_corpus.py already tolerates) classifies
        near-misses.

zonematerial/zonespecial export every distinct (lowercased) ig name in the file — same content
as the standalone process would produce for the same nodes, just lowercased and routed to the
ligo_es/igs output. zonetransition exports one ig per grid slot (0..8): only nodes whose ig name
matches that exact slot's zoneBaseName, repositioned via buildTransitionMatrixObj (see the tool's
main.cpp for the derivation — validated against all 9 grid slots across the 4-ecosystem corpus
during development, zero unexplained diffs).

A handful of "village"/"ville_zorai" bundle files carry dozens of distinct ig names in one .max
and take up to ~70s each (each name re-walks the scene through the existing, unmodified
buildInstanceGroup — legitimate additional work, not a regression); the per-file subprocess call
below has no built-in timeout so a full sweep still completes, just unevenly.

Against the reference of 2026-12-14 every group is byte-identical or differs only in the bytes the
reference leaves uninitialised: --gate-t3 fails on any other difference. A group the reference holds
otherwise for a reason of the machine it was made on is listed in EXPECTED_DIFFERENCES (none today):
--gate-t3 fails where a listed group differs in another way, or no longer differs. It fails as well on a
reference no brick writes any more (references.py) and on fewer groups equal to their reference than
--min-identical.

The export is given no particle folder: the clusterize link test reads the particle system of an FX
instance where the instance stores it, in the graphics folder (--db), as the export plugin opens it.
A missing --ref for T3 is an error (exit 2).

A group of one name that several bricks of an ecosystem write is an asset error, printed with all its writers
(same_name.py, against the list same_name_outputs.txt). Of its copies the last brick's is compared, the one a run of the
export process leaves in the reference, for as long as the assets have the fault (last_writers).

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, collections, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the reference (required), the defaults, the outputs of the run
import references  # the references not produced, the differences listed, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write
import workspace  # what the lists of the workspace leave out
import zone_corpus  # the ligo bricks (ligo_bricks)

# the outputs of the process this gate compares: their folders in the reference, and their extension
REFERENCES = (("ecosystems/*/ligo_es/igs", ".ig"),)

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("ligo_ig",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin


# The groups the reference holds otherwise for a reason of the machine it was made on, by (ecosystem, name): the lines of
# --compare that say the difference (the export against the reference), a tuple of them, with the reason in a comment and
# when the entry goes. None since the particle systems of the bricks store the path of their file in the graphics folder,
# where the export plugin opens it as the export does.
EXPECTED_DIFFERENCES = {}


def export_command(export_bin, graphics, path, outdir, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a brick into outdir by the flow of the ligo process, as this gate,
    gltf_corpus.py and delta_run.py run it."""
    return [export_bin] + list(frame) + ["--ligo", outdir, "--db", graphics, path]


def last_writers(written):
    """For each (ecosystem, name) the index of the last brick that writes it, from the names each brick writes in the
    order the export reads the bricks: the brick whose copy a run of the export process leaves in the reference, where
    several bricks write the name (an asset error, same_name.py)."""
    last = {}
    for i, (eco, names) in enumerate(written):
        for name in names:
            last[(eco, name)] = i
    return last


def compared_lines(output):
    """What --compare says of a group (its output), as EXPECTED_DIFFERENCES lists it: its lines, no line more and none
    less."""
    return tuple(line.strip() for line in output.splitlines() if line.strip())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=corpus_folders.DEFAULT_REFERENCE, help="the reference export")
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--out", default=None, help="the folder of the outputs, kept (default: one of the run's own in the temporary folder, removed at its end)")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on T3 regressions")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="--gate-t3: the least count of instance groups equal to their reference (byte-identical, or but for the "
                         "bytes the reference leaves uninitialised)")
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
    export_bin = os.path.join(args.bin, "pipeline_max_export_ig" + EXE)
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
    skip = corpus_folders.skip_missing_programs([corpus_bin, export_bin])
    if skip:
        print(skip)
        return SKIP_CODE

    # the bricks in the order the export reads them: it writes the groups of each brick in turn into one folder, so of a
    # group several bricks write (an asset error) a run of the export leaves the last one's (last_writers)
    corpus = zone_corpus.ligo_bricks(args.graphics, args.workspace)
    stubs = len(zone_corpus.brick_files(args.graphics, args.workspace)) - len(corpus)
    if args.only:
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[1]]
    if not corpus:
        what = "ligo brick (LigoMaxSourceDirectory)" + (" that --only selects" if args.only else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    print(workspace.left_out_line(args.graphics, args.workspace, zone_corpus.SOURCES))

    have_ref = args.t3  # T3 requires --ref (checked above)

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    exported = export_fail_n = nothing = 0
    export_fail = []
    direct_match = direct_near = 0
    found = {}  # the groups that differ, (ecosystem, name): the lines of the compare
    noref = []
    diff_details = []
    field_counter = collections.Counter()

    args.out = corpus_folders.run_folder(args.out, "ligo_ig_corpus_out")

    def process_file(indexed):
        idx, (eco, path) = indexed
        res = {"eco": eco, "path": path, "t1": None, "t2": None, "t3": None, "igs": []}
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            outdir = corpus_folders.fresh_folder(os.path.join(args.out, "f%d" % idx))  # the folder of the file's own: it holds what this export wrote
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir), capture_output=True, text=True)
            names = sorted(f for f in os.listdir(outdir) if f.endswith(".ig"))
            # (an export that fails writes the groups it builds: they are compared as any)
            res["t3"] = (("exportfail", r.stderr[-500:] if r.stderr else "") if r.returncode != 0 else "exported" if names
                         else "nothing")
            refdir = os.path.join(args.ref, "ecosystems", eco, "ligo_es", "igs")
            for name in names:
                ours = os.path.join(outdir, name)
                refpath = os.path.join(refdir, name)
                ig = {"name": name, "ref": refpath}
                if not os.path.isfile(refpath):
                    ig["status"] = ("noref", "")
                elif open(ours, "rb").read() == open(refpath, "rb").read():
                    ig["status"] = ("match", "")
                else:
                    r2 = subprocess.run([export_bin, "--compare", ours, refpath, "--mask-uninit"],
                                        capture_output=True, text=True)
                    ig["status"] = ("near" if r2.returncode == 0 else "diff", r2.stdout)
                res["igs"].append(ig)
        return res

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = list(ex.map(process_file, enumerate(corpus)))

    # Serial aggregation in submission order (deterministic output, matches ig_corpus.py /
    # anim_corpus.py's discipline for the same reason: parallel completion order must not affect
    # the printed report). A group several bricks write is an asset error (said below with its writers); it is
    # compared as the last one writes it, as a run of the export leaves it in the reference (last_writers).
    last = last_writers([(r["eco"], [ig["name"] for ig in r["igs"]]) for r in results])
    written = [("ligo_ig", "ecosystems/" + r["eco"], ig["name"], same_name.source_name(r["path"], args.graphics))
               for r in results for ig in r["igs"]]
    compared = dict((("ligo_ig", "ecosystems/" + results[i]["eco"], name.lower()),
                     same_name.source_name(results[i]["path"], args.graphics)) for (eco, name), i in last.items())
    for index, res in enumerate(results):
        path = res["path"]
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
        if t3 is not None:
            for ig in res["igs"]:
                if last[(res["eco"], ig["name"])] != index:
                    continue
                sk, sout = ig["status"]
                if sk == "match":
                    direct_match += 1
                elif sk == "near":
                    direct_near += 1
                elif sk == "noref":
                    noref.append("%s:%s" % (res["eco"], ig["name"]))
                else:
                    key = (res["eco"], ig["name"])
                    found[key] = compared_lines(sout)
                    if found[key] == EXPECTED_DIFFERENCES.get(key):
                        continue
                    fields = set()
                    for line in sout.splitlines():
                        for tok in line.split():
                            if "(" in tok:
                                fields.add(tok.split("(")[0])
                    for f in fields:
                        field_counter[f] += 1
                    diff_details.append((path, ig["name"], sorted(fields)))

    as_listed, others, gone = references.listed_differences(found, EXPECTED_DIFFERENCES, not args.only)
    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail; %d stubs" % (t1_pass, t1_fail, t2_pass, t2_fail, stubs))
    if args.t3:
        print("T3: %d files exported, %d export failures, %d files with nothing to export"
              % (exported, len(export_fail), nothing))
        if have_ref:
            print("    direct-ref: %d byte-identical, %d uninit-bytes-only, %d differ as listed, %d differ, %d without ref"
                  % (direct_match, direct_near, len(as_listed), len(others), len(noref)))
            for eco, name in as_listed:
                print("    differs as listed (EXPECTED_DIFFERENCES): %s/%s" % (eco, name))
            if field_counter:
                print("    diff fields: %s" % ", ".join("%s=%d" % kv for kv in field_counter.most_common()))
            if noref:
                print("    no reference found (first 10): %s" % ", ".join(noref[:10]))
        else:
            print("    (no --ref directory: byte-compare skipped)")
        for d in diff_details[:40]:
            print("    DIFF %s" % (d,))
        missing = references.not_produced(references.reference_files(args.ref, REFERENCES),
                                          [ig["ref"] for res in results for ig in res["igs"]])
        for line in references.not_produced_lines(missing, not args.only):
            print("    " + line)

    fails = t1_fail + t2_fail + len(export_fail)
    if args.t3:
        # the groups of one name several bricks of an ecosystem write: asset errors, held against the list
        fails += same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.only, compared)
    if args.gate_t3 and have_ref:
        for eco, name in gone:
            print("    EXPECTED DIFFERENCE GONE: %s/%s no longer differs from the reference (take it off EXPECTED_DIFFERENCES)"
                  % (eco, name))
        fails += len(others) + len(gone) + (0 if args.only else len(missing))
        floor = references.below_floor("instance groups equal to their reference", direct_match + direct_near, args.min_identical)
        if floor:
            print("    " + floor)
            fails += 1
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
