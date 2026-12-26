#!/usr/bin/env python3
"""Corpus driver for the swt .max -> .swt pipeline (skeleton weight templates).

Enumerates SwtSourceDirectories from the workspace, runs T1/T2 roundtrip via
pipeline_max_corpus_test and T3 export via pipeline_max_export_swt, byte-comparing against
the direct reference exports. Reference-era tolerance: nodes SWT-flagged in the .max after
the reference export appear as extra entries; a file passes when the reference entry list is
an in-order subset of ours and every extra node is in the documented era list below. The run fails on a reference no file
writes any more (references.py), and on fewer files equal to their reference (or era-tolerant) than --min-equal.

The swt process names the weights of a file after the file: files of one name in two source folders write one output,
an asset error printed with all its writers (same_name.py, against the list same_name_outputs.txt).
"""

import argparse, os, struct, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the reference (required) and the defaults
import workspace  # the source folders of the export processes, as the workspace gives them
import references  # the references not produced, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("swt",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# Nodes an older reference export does not hold, keyed by source basename (max file authoritative, see
# pipeline_max_design.md T3 triage rules): box_arme and box_arme_gauche were flagged after it was made, and the
# flagged helpers (Dummy01..14, Dummy23, name) were not taken by its export, which did not show the helper category.
# The reference made by the current export plugin and script holds all of them.
ERA_EXTRA_NODES = {
    "max_top": {"box_arme", "box_arme_gauche", "name", "Dummy23"} | {"Dummy%02d" % i for i in range(1, 15)},
}

# the sources of the process, as workspace.py takes them
SOURCES = (("SwtSourceDirectories", "swt"),)

def enumerate_corpus(graphics_dir, workspace_dir):
    """The paths of the .max files of the SwtSourceDirectories of the projects that run the swt process (those of
    common/characters; common/fauna gives none), in workspace order."""
    return [path for project, d, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full)]

# the outputs of the process this gate compares: the folder of the reference itself (--ref), and their extension
REFERENCES = ((".", ".swt"),)

def export_command(export_swt, path, out):
    """The command line of the T3 export of a file into out, as this gate and delta_run.py run it."""
    return [export_swt, path, out]

def parse_swt(path):
    d = open(path, 'rb').read()
    if d[0:4] != b'SKWT':
        raise ValueError('bad magic in ' + path)
    o = 5
    cnt = struct.unpack_from('<I', d, o)[0]; o += 4
    out = []
    for _ in range(cnt):
        o += 1
        n = struct.unpack_from('<I', d, o)[0]; o += 4
        name = d[o:o+n].decode('latin1'); o += n
        w = struct.unpack_from('<f', d, o)[0]; o += 4
        out.append((name, w))
    return out

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--ref", default=os.path.join(corpus_folders.DEFAULT_REFERENCE, "common", "characters", "swt"))
    ap.add_argument("--min-equal", type=int, default=0, help="the least count of files equal to their reference, or era-tolerant")
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.bin, args.ref = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.bin, args.ref))

    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)
    try:
        args.ref = corpus_folders.require_dir(args.ref, "--ref")
    except corpus_folders.FolderError as e:
        print(e)
        sys.exit(2)
    print("reference: %s (--ref)" % args.ref)
    corpus_test =os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_swt = os.path.join(args.bin, "pipeline_max_export_swt" + EXE)
    skip = corpus_folders.skip_missing_programs([corpus_test, export_swt])
    # the project of the characters lists the folders of the skeleton weight sources (SwtSourceDirectories)
    skip = skip or corpus_folders.skip_missing_file(args.workspace, "--workspace", "common/characters/directories.py")
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)

    files = enumerate_corpus(args.graphics, args.workspace)
    print("corpus: %d swt-source .max files" % len(files))
    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))
    if not files:
        print(corpus_folders.skip_no_files("source file of SwtSourceDirectories (common/characters)",
                                           [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        sys.exit(SKIP_CODE)

    # the weights of one name several files of the project write: asset errors, held against the list
    fails = same_name.report(same_name.named_after_files("swt", ".swt", [("common/characters", f) for f in files], args.graphics),
                             args.same_name_list, SAME_NAME_KINDS, True)
    equal = 0
    folder = corpus_folders.run_folder(None, "swt_corpus_out")  # one of the run's own, so that no output is an earlier run's
    used = []  # the references an output was compared with
    for index, full in enumerate(files):
        base = os.path.splitext(os.path.basename(full))[0]
        r = round_trip.run(corpus_test, full, True, tempfile.gettempdir(), timeout=300)
        if not r.passed:
            print("T1/T2 FAIL %s: %s" % (base, r.stdout.strip()[:160])); fails += 1
            continue
        out = os.path.join(folder, "f%d.swt" % index)
        r = subprocess.run(export_command(export_swt, full, out), capture_output=True, text=True, timeout=300)
        if r.returncode != 0 or not os.path.isfile(out):
            print("T3 FAIL %s: exporter rc=%d%s %s" % (base, r.returncode, "" if r.returncode else " and no file", r.stderr.strip()[:160]))
            fails += 1
            continue
        ref = os.path.join(args.ref, base + ".swt")
        if not os.path.isfile(ref):
            print("T3 %s: no reference, export ok (%d entries)" % (base, len(parse_swt(out))))
            continue
        used.append(ref)
        if open(out, 'rb').read() == open(ref, 'rb').read():
            print("T3 %s: byte-identical" % base)
            equal += 1
            continue
        ours, theirs = parse_swt(out), parse_swt(ref)
        it = iter(ours)
        subset = all(any(x == want for x in it) for want in theirs)
        extras = set(n.rsplit('.', 1)[0] for n, _ in set(ours) - set(theirs))
        allowed = ERA_EXTRA_NODES.get(base, set())
        if subset and extras and extras <= allowed:
            print("T3 %s: era-superset ok (extra nodes: %s)" % (base, ", ".join(sorted(extras))))
            equal += 1
        else:
            print("T3 FAIL %s: entries differ beyond the era allowance (extras=%s)" % (base, sorted(extras)[:5]))
            fails += 1
    missing = references.not_produced(references.reference_files(args.ref, REFERENCES), used)
    floor = references.below_floor("skeleton weights equal to their reference", equal, args.min_equal)
    for line in references.not_produced_lines(missing, True) + ([floor] if floor else []):
        print("    " + line)
    sys.exit(1 if fails or missing or floor else 0)

if __name__ == "__main__":
    main()
