#!/usr/bin/env python3
"""The delta run: the outputs of one export tool over the corpus set of its gate, made once with the programs of one
folder and once with those of another, compared file by file, with the exit code and the messages of each run.

  delta_run.py --kind <kind> --base <folder> --new <folder> --graphics <folder> --workspace <folder>
               [--smallbanks <folder>] --work <folder> [--listing <file>] [-j <jobs>] [--keep-diff] [--only <text>]

A change meant to change no output is proven by a delta run that finds nothing: the exit code is 0 only when every input
gives, with both folders of programs, the same files with the same bytes, the same exit code and the same standard
output and error. Each input runs in a folder of its own named after its index in the gate's corpus (f<index> under
--work), and both programs run in that same folder one after the other, so that a message or an output that names an
output path is the same for both; the folder of the programs is written <bin> in the messages. The outputs of an input
that gives the same with both are deleted at once; those of one that differs are kept with --keep-diff (f<index>.base
and f<index>.new under --work), and deleted otherwise. Inputs that are no OLE files (the pointers git-lfs leaves in the
place of the files it did not fetch) are left out and counted, as the gates do.

Two programs that both fail to start, or both refuse every input, give the same as well: a run in which no input was
exported with the base, or no file was written, says nothing of the change and ends with exit code 2.

The kinds take the enumeration and the command line of their gate, from the gate's module:

  shape      shape_corpus.py      pipeline_max_export_shape, the shapes, the shapes with a coarse mesh, the animations
  lmscene    lightmap_corpus.py   pipeline_max_export_shape --lm-scene, the lightmap scene and the shapes
  ig         ig_corpus.py         pipeline_max_export_ig
  ligo_ig    ligo_ig_corpus.py    pipeline_max_export_ig --ligo
  cmb        cmb_corpus.py        pipeline_max_export_cmb, the direct sources
  cmb_ligo   cmb_corpus.py        pipeline_max_export_cmb --ligo, the bricks
  anim       anim_corpus.py       pipeline_max_export_anim
  skel       skel_corpus.py       pipeline_max_export_skel
  swt        swt_corpus.py        pipeline_max_export_swt
  clod       clod_corpus.py       pipeline_max_export_clod
  veget      veget_corpus.py      pipeline_max_export_veget
  pacs_prim  pacs_prim_corpus.py  pipeline_max_export_pacs_prim
  zone       zone_corpus.py       pipeline_max_export_zone --ligo, with the smallbank of the brick's ecosystem
  gltf       gltf_corpus.py       pipeline_max_export_gltf, with the smallbank of a zone source's ecosystem

--smallbanks is the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank (zone, gltf). --only keeps the inputs whose
path holds the text.

The listing (--listing; <work>/listing.txt by default) has a line per input, SAME or DIFF, its index and its path, and
under a DIFF line what differs. The summary goes to the standard output, with the DIFF lines of the first inputs that
differ. Exit 0 when nothing differs, 1 when something does, 2 for a folder or an option that is wrong and for a run that
exported nothing.
"""

import argparse, os, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import anim_corpus, clod_corpus, cmb_corpus, gltf_corpus, ig_corpus, lightmap_corpus, ligo_ig_corpus  # the gates
import pacs_prim_corpus, shape_corpus, skel_corpus, swt_corpus, veget_corpus, zone_corpus  # the gates
import corpus_folders  # the smallbanks
import workspace  # what the lists of the workspace leave out

EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs
TIMEOUT = 1800  # seconds a run of a tool may take; one that takes longer counts with the exit code "timeout"
SHOWN = 40  # the DIFF lines printed with the summary


class Kind(object):
    """A kind of delta run: the program it runs (its file name in a folder of programs), the inputs of its gate in the
    gate's order (inputs(roots) -> [(path, extra)]), and the command line of one input (command(program path, path,
    extra, folder, roots) -> arguments; it makes the subfolders of the folder the program writes into)."""

    def __init__(self, program, inputs, command):
        self.program = program
        self.inputs = inputs
        self.command = command


def _folders(folder, *names):
    """The subfolders of folder, made."""
    paths = [os.path.join(folder, n) for n in names]
    for p in paths:
        os.makedirs(p, exist_ok=True)
    return paths


def _stem(path):
    return os.path.splitext(os.path.basename(path))[0]


def _shape_command(program, path, extra, folder, roots):
    shapes, coarse, anims = _folders(folder, "shape", "shape_coarse", "anim")
    return shape_corpus.export_command(program, roots.graphics, path, shapes, coarse, anims)


def _lmscene_command(program, path, extra, folder, roots):
    scenes, shapes, coarse = _folders(folder, "scenes", "shapes", "shapes_coarse")
    return lightmap_corpus.export_command(program, roots.graphics, path, scenes, shapes, coarse)


def _zone_command(program, path, eco, folder, roots):
    _folders(folder, "zones", "zoneligos")
    return zone_corpus.export_command(program, path, folder, corpus_folders.smallbank_path(roots.smallbanks, eco))


def _gltf_inputs(roots):
    sets = gltf_corpus.corpus_sets(roots.graphics, roots.workspace, roots.smallbanks)
    return [(p, sets.zone_banks.get(p)) for proj, p in sets.corpus]


KINDS = {
    "shape": Kind("pipeline_max_export_shape" + EXE,
                  lambda r: [(p, None) for proj, p in shape_corpus.enumerate_corpus(r.graphics, r.workspace)],
                  _shape_command),
    "lmscene": Kind("pipeline_max_export_shape" + EXE,
                    lambda r: [(p, None) for proj, p in lightmap_corpus.enumerate_corpus(r.graphics, r.workspace)],
                    _lmscene_command),
    "ig": Kind("pipeline_max_export_ig" + EXE,
               lambda r: [(p, None) for proj, kind, d, p in ig_corpus.enumerate_corpus(r.graphics, r.workspace)],
               lambda program, path, extra, folder, r: ig_corpus.export_command(program, r.graphics, path, folder)),
    "ligo_ig": Kind("pipeline_max_export_ig" + EXE,
                    lambda r: [(p, None) for eco, p in zone_corpus.ligo_bricks(r.graphics, r.workspace)],
                    lambda program, path, extra, folder, r: ligo_ig_corpus.export_command(program, r.graphics, path, folder)),
    "cmb": Kind("pipeline_max_export_cmb" + EXE,
                lambda r: [(p, None) for project, p in cmb_corpus.direct_files(r.graphics, r.workspace)],
                lambda program, path, extra, folder, r: cmb_corpus.export_command(program, r.graphics, path, folder, False)),
    "cmb_ligo": Kind("pipeline_max_export_cmb" + EXE,
                     lambda r: [(p, None) for eco, p in zone_corpus.ligo_bricks(r.graphics, r.workspace)],
                     lambda program, path, extra, folder, r: cmb_corpus.export_command(program, r.graphics, path, folder, True)),
    "anim": Kind("pipeline_max_export_anim" + EXE,
                 lambda r: [(p, None) for group, d, name, p in anim_corpus.enumerate_corpus(r.graphics, r.workspace)],
                 lambda program, path, extra, folder, r:
                     anim_corpus.export_command(program, path, os.path.join(folder, _stem(path) + ".anim"))),
    "skel": Kind("pipeline_max_export_skel" + EXE,
                 lambda r: [(p, None) for d, name, p in skel_corpus.enumerate_corpus(r.graphics, r.workspace)],
                 lambda program, path, extra, folder, r:
                     skel_corpus.export_command(program, path, os.path.join(folder, _stem(path) + ".skel"))),
    "swt": Kind("pipeline_max_export_swt" + EXE,
                lambda r: [(p, None) for p in swt_corpus.enumerate_corpus(r.graphics, r.workspace)],
                lambda program, path, extra, folder, r:
                    swt_corpus.export_command(program, path, os.path.join(folder, _stem(path) + ".swt"))),
    "clod": Kind("pipeline_max_export_clod" + EXE,
                 lambda r: [(p, None) for label, ref, p in clod_corpus.enumerate_corpus(r.graphics, r.workspace)],
                 lambda program, path, extra, folder, r: clod_corpus.export_command(program, r.graphics, path, folder)),
    "veget": Kind("pipeline_max_export_veget" + EXE,
                  lambda r: [(p, None) for eco, p in veget_corpus.enumerate_corpus(r.graphics, r.workspace)],
                  lambda program, path, extra, folder, r: veget_corpus.export_command(program, r.graphics, path, folder)),
    "pacs_prim": Kind("pipeline_max_export_pacs_prim" + EXE,
                      lambda r: [(p, None) for eco, p in pacs_prim_corpus.enumerate_corpus(r.graphics, r.workspace)],
                      lambda program, path, extra, folder, r:
                          pacs_prim_corpus.export_command(program, path, os.path.join(folder, _stem(path) + ".pacs_prim"))),
    "zone": Kind("pipeline_max_export_zone" + EXE,
                 lambda r: [(p, eco) for eco, p in zone_corpus.ligo_bricks(r.graphics, r.workspace)],
                 _zone_command),
    "gltf": Kind("pipeline_max_export_gltf" + EXE, _gltf_inputs,
                 lambda program, path, bank, folder, r: gltf_corpus.gltf_command(program, r.graphics, path, folder, bank)),
}

# the sources of each kind, as workspace.py takes them
SOURCES = {"shape": shape_corpus.SOURCES, "lmscene": shape_corpus.SOURCES, "ig": ig_corpus.SOURCES, "ligo_ig": zone_corpus.SOURCES,
           "cmb": cmb_corpus.SOURCES, "cmb_ligo": zone_corpus.SOURCES, "anim": anim_corpus.SOURCES, "skel": skel_corpus.SOURCES,
           "swt": swt_corpus.SOURCES, "clod": clod_corpus.SOURCES, "veget": veget_corpus.SOURCES,
           "pacs_prim": pacs_prim_corpus.SOURCES, "zone": zone_corpus.SOURCES, "gltf": gltf_corpus.SOURCES}

# the kinds that read the smallbanks
SMALLBANK_KINDS = ("zone", "gltf")


def tree_files(folder):
    """The files under folder, by their path relative to it with '/'."""
    out = {}
    for root, dirs, files in os.walk(folder):
        for f in files:
            p = os.path.join(root, f)
            out[os.path.relpath(p, folder).replace(os.sep, "/")] = p
    return out


def first_difference(a, b):
    """The offset of the first byte where a and b differ (the length of the shorter where one starts the other)."""
    n = min(len(a), len(b))
    for i in range(n):
        if a[i] != b[i]:
            return i
    return n


def compare_trees(base, new):
    """What differs between the files of two folders: lines 'file differs: <path> (<size> vs <size> bytes, first difference
    at byte <offset>)', 'only with the base: <path>', 'only with the new: <path>'; none when they hold the same files
    with the same bytes."""
    a, b = tree_files(base), tree_files(new)
    lines = []
    for rel in sorted(set(a) | set(b)):
        if rel not in b:
            lines.append("only with the base: %s" % rel)
        elif rel not in a:
            lines.append("only with the new: %s" % rel)
        else:
            with open(a[rel], "rb") as f:
                da = f.read()
            with open(b[rel], "rb") as f:
                db = f.read()
            if da != db:
                lines.append("file differs: %s (%d vs %d bytes, first difference at byte %d)"
                             % (rel, len(da), len(db), first_difference(da, db)))
    return lines


def normalized(text, bin_folder):
    """The messages of a run as text, the folder of its programs written <bin> (in both forms of separators)."""
    text = text.decode("utf-8", "replace").replace("\r\n", "\n")
    for form in set([os.path.normpath(bin_folder), os.path.normpath(bin_folder).replace("\\", "/")]):
        text = text.replace(form, "<bin>")
    return text


def compare_messages(what, base, new):
    """A line saying where the messages differ (the first line that differs of each), or None when they are the same."""
    if base == new:
        return None
    la, lb = base.split("\n"), new.split("\n")
    k = first_difference(la, lb)
    return "%s differs at line %d: base %r, new %r" % (what, k + 1, la[k][:200] if k < len(la) else "(end)",
                                                        lb[k][:200] if k < len(lb) else "(end)")


def nothing_exported(codes, files):
    """Why a run whose inputs give the same with both programs proves nothing, or None: from the exit codes of the base,
    {code: count}, and the count of the files it wrote. An exit code of 0 is an export; 3 says that the file has nothing
    of the kind."""
    if not codes.get(0):
        return "no input was exported with the base (no exit code 0)"
    return None if files else "no file was written with the base"


def run_side(kind, bin_folder, path, extra, folder, roots):
    """Runs the program of kind from bin_folder on one input, writing into folder (made empty first): (exit code or
    'timeout', standard output, standard error), the messages normalized."""
    if os.path.isdir(folder):
        shutil.rmtree(folder)
    os.makedirs(folder)
    args = kind.command(os.path.join(bin_folder, kind.program), path, extra, folder, roots)
    try:
        r = subprocess.run(args, capture_output=True, timeout=TIMEOUT)
        code, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired as e:
        code, out, err = "timeout", e.stdout or b"", e.stderr or b""
    return code, normalized(out, bin_folder), normalized(err, bin_folder)


def run_input(kind, index, path, extra, roots, base, new, work, keep_diff):
    """Runs both programs on the input of the given index in f<index> under work and compares: the lines of what differs
    (empty when nothing does), the exit code of the base's run and the count of the files it wrote."""
    folder = os.path.join(work, "f%d" % index)
    kept = {}
    results = {}
    for side, bin_folder in (("base", base), ("new", new)):
        results[side] = run_side(kind, bin_folder, path, extra, folder, roots)
        kept[side] = folder + "." + side
        if os.path.isdir(kept[side]):
            shutil.rmtree(kept[side])
        os.rename(folder, kept[side])
    lines = compare_trees(kept["base"], kept["new"])
    written = len(tree_files(kept["base"]))
    (ca, oa, ea), (cb, ob, eb) = results["base"], results["new"]
    if ca != cb:
        lines.append("exit code %s vs %s" % (ca, cb))
    for what, x, y in (("standard output", oa, ob), ("standard error", ea, eb)):
        line = compare_messages(what, x, y)
        if line:
            lines.append(line)
    if not lines or not keep_diff:
        for side in kept:
            shutil.rmtree(kept[side], ignore_errors=True)
    return lines, ca, written


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--kind", required=True, choices=sorted(KINDS))
    ap.add_argument("--base", required=True, help="the folder of the programs before the change")
    ap.add_argument("--new", required=True, help="the folder of the programs after the change")
    ap.add_argument("--graphics", required=True)
    ap.add_argument("--workspace", required=True)
    ap.add_argument("--smallbanks", default=None, help="the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank")
    ap.add_argument("--work", required=True, help="the folder the runs write into")
    ap.add_argument("--listing", default=None, help="the listing of the inputs (<work>/listing.txt by default)")
    ap.add_argument("--only", default=None, help="keep the inputs whose path holds this text")
    ap.add_argument("--keep-diff", action="store_true", help="keep the outputs of the inputs that differ")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args(argv)
    kind = KINDS[args.kind]
    roots = argparse.Namespace(graphics=os.path.normpath(args.graphics),
                               workspace=os.path.normpath(args.workspace),
                               smallbanks=os.path.normpath(args.smallbanks) if args.smallbanks else None)
    base, new, work = (os.path.normpath(p) for p in (args.base, args.new, args.work))
    try:
        corpus_folders.require_dir(roots.graphics, "--graphics", "")
        corpus_folders.require_dir(roots.workspace, "--workspace", "")
        if args.kind in SMALLBANK_KINDS:
            if not roots.smallbanks:
                raise corpus_folders.FolderError("ERROR: the kind %s reads the smallbanks: give --smallbanks" % args.kind)
            corpus_folders.require_dir(roots.smallbanks, "--smallbanks", "")
        for folder, option in ((base, "--base"), (new, "--new")):
            corpus_folders.require_dir(folder, option, "")
            program = os.path.join(folder, kind.program)
            if not os.path.isfile(program):
                raise corpus_folders.FolderError("ERROR: %s: no such program (the folder is given by %s)" % (program, option))
        inputs = kind.inputs(roots)
    except corpus_folders.FolderError as e:
        print(e)
        return 2
    if args.only:
        inputs = [(p, x) for p, x in inputs if args.only.replace("/", os.sep) in p]
    indexed = list(enumerate(inputs))
    if args.only:
        # the index of each input in the whole corpus of the gate, as without --only
        whole = kind.inputs(roots)
        place = dict((p, i) for i, (p, x) in enumerate(whole))
        indexed = [(place[p], (p, x)) for p, x in inputs]
    stubs = [item for item in indexed if not zone_corpus.is_ole(item[1][0])]
    indexed = [item for item in indexed if item not in stubs]
    if stubs:
        print("%d inputs are no OLE files (git-lfs pointers) and are left out: %s%s"
              % (len(stubs), stubs[0][1][0], ", ..." if len(stubs) > 1 else ""))
    if not indexed:
        print("ERROR: the kind %s finds no input (--graphics %s, --workspace %s)" % (args.kind, roots.graphics, roots.workspace))
        return 2
    os.makedirs(work, exist_ok=True)
    listing = args.listing or os.path.join(work, "listing.txt")
    print("delta run %s: %d inputs; base %s, new %s" % (args.kind, len(indexed), base, new))
    print(workspace.left_out_line(roots.graphics, roots.workspace, SOURCES[args.kind]))
    sys.stdout.flush()

    def one(item):
        index, (path, extra) = item
        return run_input(kind, index, path, extra, roots, base, new, work, args.keep_diff)

    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        results = list(ex.map(one, indexed))

    differ = 0
    counts = dict.fromkeys(("file differs", "only with the base", "only with the new", "exit code", "standard output",
                            "standard error"), 0)
    codes = {}
    files = 0
    shown = []
    with open(listing, "w", encoding="utf-8") as f:
        for (index, (path, extra)), (lines, code, written) in zip(indexed, results):
            codes[code] = codes.get(code, 0) + 1
            files += written
            f.write("%s f%d %s (exit %s, %d files)\n" % ("DIFF" if lines else "SAME", index, path, code, written))
            for line in lines:
                f.write("    %s\n" % line)
                for key in counts:
                    if line.startswith(key):
                        counts[key] += 1
            if lines:
                differ += 1
                if len(shown) < SHOWN:
                    shown.append("DIFF f%d %s\n" % (index, path) + "".join("    %s\n" % l for l in lines))
    sys.stdout.write("".join(shown))
    print("delta run %s: %d inputs, %d the same, %d differ (%s); %d files written with the base; exit codes of the base: "
          "%s; listing %s"
          % (args.kind, len(indexed), len(indexed) - differ, differ,
             ", ".join("%s %d" % (key, n) for key, n in counts.items()), files,
             ", ".join("%s: %d" % (c, n) for c, n in sorted(codes.items(), key=lambda kv: str(kv[0]))), listing))
    if differ:
        return 1
    why = nothing_exported(codes, files)
    if why:
        print("ERROR: the delta run proves nothing: %s; see the messages of the tools (a program that does not start, a folder that "
              "is not the right one)" % why)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
