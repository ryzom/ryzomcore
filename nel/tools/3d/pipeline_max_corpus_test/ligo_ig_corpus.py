#!/usr/bin/env python3
"""Corpus driver for the ligo-brick .max -> .ig pipeline (build_gamedata processes/ligo's
exportInstanceGroupFromZone, as opposed to ig_corpus.py which drives the standalone processes/ig
ig_export.ms path).

Enumerates every ligo-source .max from the ryzomcore_graphics landscape/ligo/<eco>/max
directories (desert/jungle/lacustre/primes_racines — the same LigoMaxSourceDirectory listing
zone_corpus.py already drives), filtered to the zonematerial-*/zonespecial-*/zonetransition-*
protocol files, and runs test tiers:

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
reference leaves uninitialised (--gate-t3 fails on any other difference, see DIFF_BUDGET), but for the
groups of EXPECTED_DIFFERENCES, each with its reason: --gate-t3 fails where a listed group differs in
another way, or no longer differs.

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
import corpus_folders
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write
import zone_corpus  # the ligo bricks (ligo_bricks)

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("ligo_ig",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

DEF_GRAPHICS = os.path.expanduser("~/ryzomcore_graphics")
DEF_WORKSPACE = os.path.expanduser("~/ryzomcore_leveldesign/workspace")
DEF_REF = os.path.expanduser("~/pipeline_export")
DEF_BIN = os.path.expanduser("~/ryzomcore/build/nel-pipeline/bin")


# Diff budget (see the module docstring). Regression guard: any count beyond this fails --gate-t3. The last five
# differences closed with the particle system files read where the systems store them, the XForm modifier in the mesh
# the clusters are tested with, and a group several bricks write compared as the last writes it.
DIFF_BUDGET = 0

# The groups the reference holds otherwise for a reason of the machine it was made on, by (ecosystem, name): the lines of
# --compare that say the difference (the export against the reference).
#
# desert/fy_warschool.ig: 36 braziers store their file on the historical network share of the database
# (\\Amiga\3D\Database\SFX\buildings\BrazierA.ps and the like). The export finds the file in the graphics folder,
# where it is, and tests the box of the flame against the clusters. The machine the reference was made on does not reach the
# share: the export plugin logged "Failed to open file" and "Can't get bbox of a particle system from its shape, using helper
# bbox instead" for each, and tested the mesh of the helper, a cube of 0.15 m. The flames of two of them, at the walls between
# the hall and the side rooms, reach into rooms the helper does not. The entry goes when the reference is exported again with
# the share there, or with the systems storing the path of the file in the graphics folder.
EXPECTED_DIFFERENCES = {
    ("desert", "fy_warschool.ig"): (
        "DIFF instance 48 'Nel particle system37_warschool': Clusters(3 vs 2 entries)",
        "DIFF instance 49 'Nel particle system38_warschool': Clusters(3 vs 1 entries)",
    ),
}


def export_command(export_bin, graphics, path, outdir):
    """The command line of the T3 export of a brick into outdir by the flow of the ligo process, as this gate and
    delta_run.py run it."""
    return [export_bin, "--frame", "0", "--ligo", outdir, "--db", graphics, path]


def last_writers(written):
    """For each (ecosystem, name) the index of the last brick that writes it, from the names each brick writes in the
    order the export reads the bricks: the brick whose copy a run of the export process leaves in the reference, where
    several bricks write the name (an asset error, same_name.py)."""
    last = {}
    for i, (eco, names) in enumerate(written):
        for name in names:
            last[(eco, name)] = i
    return last


def expected_difference(eco, name, compared):
    """Whether what --compare says of a group (its output) is the difference EXPECTED_DIFFERENCES lists for it, no line
    more and none less."""
    lines = tuple(line.strip() for line in compared.splitlines() if line.strip())
    return lines == EXPECTED_DIFFERENCES.get((eco, name))


def expected_gone(as_listed, differing, complete):
    """The groups of EXPECTED_DIFFERENCES that no longer differ from the reference: neither among those that differ as
    listed nor among those that differ in another way, (ecosystem, name) each. Of a run that is not over every brick
    (complete False) nothing is known: none."""
    return [g for g in sorted(EXPECTED_DIFFERENCES) if complete and g not in as_listed and g not in differing]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=DEF_GRAPHICS)
    ap.add_argument("--workspace", default=DEF_WORKSPACE,
                    help="taken as every corpus script takes it with --graphics; this one reads no file of the workspace")
    ap.add_argument("--ref", default=DEF_REF, help="the reference export")
    ap.add_argument("--bin", default=DEF_BIN)
    ap.add_argument("--out", default=os.path.join(tempfile.gettempdir(), "ligo_ig_corpus_out.%d" % os.getpid()))
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on T3 regressions")
    ap.add_argument("--only", default=None, help="substring filter on the .max path")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.bin, args.out = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.bin, args.out))
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_ig" + EXE)
    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics")])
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
    corpus = zone_corpus.ligo_bricks(args.graphics)
    if args.only:
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[1]]
    if not corpus:
        what = "ligo brick (landscape/ligo/<ecosystem>/max)" + (" that --only selects" if args.only else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics")]))
        return SKIP_CODE

    have_ref = args.t3  # T3 requires --ref (checked above)

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    exported = export_fail_n = nothing = 0
    export_fail = []
    direct_match = direct_near = direct_diff = 0
    as_listed = []
    differing = []
    noref = []
    diff_details = []
    field_counter = collections.Counter()

    os.makedirs(args.out, exist_ok=True)

    def process_file(indexed):
        idx, (eco, path) = indexed
        res = {"eco": eco, "path": path, "t1": None, "t2": None, "t3": None, "igs": []}
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            outdir = os.path.join(args.out, "f%d" % idx)
            os.makedirs(outdir, exist_ok=True)
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir), capture_output=True, text=True)
            if r.returncode != 0:
                res["t3"] = ("exportfail", r.stderr[-500:] if r.stderr else "")
                return res
            names = sorted(f for f in os.listdir(outdir) if f.endswith(".ig"))
            if not names:
                res["t3"] = "nothing"
                return res
            res["t3"] = "exported"
            refdir = os.path.join(args.ref, "ecosystems", eco, "ligo_es", "igs")
            for name in names:
                ours = os.path.join(outdir, name)
                ig = {"name": name}
                refpath = os.path.join(refdir, name)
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
                elif expected_difference(res["eco"], ig["name"], sout):
                    as_listed.append((res["eco"], ig["name"]))
                else:
                    direct_diff += 1
                    differing.append((res["eco"], ig["name"]))
                    fields = set()
                    for line in sout.splitlines():
                        for tok in line.split():
                            if "(" in tok:
                                fields.add(tok.split("(")[0])
                    for f in fields:
                        field_counter[f] += 1
                    diff_details.append((path, ig["name"], sorted(fields)))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail" % (t1_pass, t1_fail, t2_pass, t2_fail))
    if args.t3:
        print("T3: %d files exported, %d export failures, %d files with nothing to export"
              % (exported, len(export_fail), nothing))
        if have_ref:
            print("    direct-ref: %d byte-identical, %d uninit-bytes-only, %d differ as listed, %d differ, %d without ref"
                  % (direct_match, direct_near, len(as_listed), direct_diff, len(noref)))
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

    fails = t1_fail + t2_fail + len(export_fail)
    if args.t3:
        # the groups of one name several bricks of an ecosystem write: asset errors, held against the list
        fails += same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.only, compared)
    if args.gate_t3 and have_ref:
        for eco, name in expected_gone(as_listed, differing, not args.only):
            fails += 1
            print("    EXPECTED DIFFERENCE GONE: %s/%s no longer differs from the reference (take it off EXPECTED_DIFFERENCES)"
                  % (eco, name))
        if direct_diff > DIFF_BUDGET:
            fails += direct_diff - DIFF_BUDGET
        print("    diff budget: %d used / %d allowed" % (direct_diff, DIFF_BUDGET))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
