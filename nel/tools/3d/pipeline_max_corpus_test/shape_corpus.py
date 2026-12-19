#!/usr/bin/env python3
"""Corpus driver for the shape .max -> .shape pipeline.

Enumerates every shape-source .max from the ryzomcore_leveldesign workspace configs
(ShapeSourceDirectories over all projects running the "shape" process — the exact listing
build_gamedata processes/shape/1_export.py drives), and runs test tiers:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  .shape export:         pipeline_max_export_shape per file, then per exported shape a
      byte-compare against the raw 1_export reference under --ref
      (~/pipeline_export/<group>/<project>/shape_not_optimized + shape_with_coarse_mesh).
      SKIP lines from the exporter are bucketed per feature class; reference shapes not
      produced by us are reported per skip class (coverage accounting).
      The material .anim files the shape process writes beside its shapes are compared with their
      references in the project's shape_anim folder of --ref the same way: equal bytes are equal,
      otherwise the tracks are parsed and walked
      (anim_corpus.compare_direct_nonbiped: track sets, classes, key counts exactly, values within
      5e-7), and only a parsed difference counts.
      The MRM shapes that differ are counted again by the class line of the compare mode (their
      finest level equal and the collapse differing, or the finest level differing), and the
      multi-LOD shapes by their verdict, each on a line of its own; the gate counts them as before,
      by the exit code of the compare mode, but for the MRM shapes whose collapse alone differs when
      --mrm-collapse gives their count: what the MRM builder alone makes otherwise of an equal mesh is
      then counted apart, exactly, and out of the --max-diff count, so that a difference of another
      kind is still charged. The fields of a newer stream version than the older file
      of a pair holds, which the compare mode says and does not compare (its "newer field:" lines),
      are counted per field on a line of their own, and in no verdict.
      Each file exports into folders of its own, so that a shape is the file's that wrote it at any count of jobs. A shape
      or a material animation of one name that several files of a project write is an asset error, printed with all its
      writers (same_name.py, against the list same_name_outputs.txt). Of its copies the one a run of the export process
      leaves in the reference is compared, for as long as the assets have the fault: of a shape the first file's in the
      order of the corpus, as the export script of the process skips a shape whose file is newer than its .max file; of a
      material animation the last file's, which the script writes over the others.
      The compares of the shapes and of the material animations run in the pool of -j as the exports do; what they give
      is counted and printed in the order of the projects and the names, so the output is that of a serial run.

A file whose export is expected to fail is named by a shape entry of --expected-tool-failures (the list
and its format are those of tool_failures.py): its failure is reported as expected and fails nothing; a
failure of another file, or a listed file without '?' whose export does not fail, fails the run.
A --ref that is not there is an error (exit 2) for T3.

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, shutil, subprocess, sys, collections, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import anim_corpus  # same-directory .anim reader (parsed comparison of the material animations)
import tool_failures  # the list of the tools expected to fail on files
import corpus_folders  # the reference folder, required
import same_name  # the outputs of one name several files of a project write

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("shape", "shape_coarse", "shape_anim")

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

DEF_GRAPHICS = os.path.expanduser("~/ryzomcore_graphics")
DEF_WORKSPACE = os.path.expanduser("~/ryzomcore_leveldesign/workspace")
DEF_REF = os.path.expanduser("~/pipeline_export")
DEF_BIN = os.path.expanduser("~/ryzomcore/build/nel-pipeline/bin")

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"


def load_dirs(path):
    ns = {}
    try:
        exec(compile(open(path).read(), path, "exec"), ns)
    except Exception:
        return None
    return ns


def resolve_ci(root, rel):
    rel = rel.replace("\\", "/")
    for cand in (rel.lower(), rel):
        p = os.path.normpath(os.path.join(root, cand))  # the separators of the system, not the '/' of the workspace
        if os.path.isdir(p):
            return p
    return None


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(project, max_path)] in workspace order, unique by path (first project wins)."""
    out = []
    seen = set()
    for root in ("common", "ecosystems", "continents", "shard"):
        base = os.path.join(workspace_dir, root)
        if not os.path.isdir(base):
            continue
        for name in sorted(os.listdir(base)):
            d = os.path.join(base, name, "directories.py")
            p2 = os.path.join(base, name, "process.py")
            if not os.path.isfile(d) or not os.path.isfile(p2):
                continue
            pns = load_dirs(p2)
            if not pns or "shape" not in (pns.get("ProcessToComplete") or []):
                continue
            ns = load_dirs(d)
            if ns is None:
                continue
            for dd in ns.get("ShapeSourceDirectories") or []:
                full = resolve_ci(graphics_dir, dd)
                if not full:
                    continue
                for f in sorted(os.listdir(full)):
                    if not f.lower().endswith(".max"):
                        continue
                    p = os.path.join(full, f)
                    if p in seen:
                        continue
                    seen.add(p)
                    out.append((root + "/" + name, p))
    return out


def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


def shape_class(data):
    """The class of the shape of .shape bytes, from the name the shape stream writes at their start ("" for another)."""
    for name in (b"CMeshMultiLod", b"CMeshMRMSkinned", b"CMeshMRM"):
        if name in data[:64]:
            return name.decode()
    return ""


# The class lines of the compare mode for an MRM geometry that differs, and the words they are counted under
MRM_CLASSES = (("FINEST EQUAL, COLLAPSE DIFFERS", "finest equal, collapse differs"),
               ("FINEST DIFFERS: normals only", "finest differs in normals only"),
               ("FINEST DIFFERS:", "finest differs otherwise"),
               ("FINEST EQUAL, OTHER FIELDS DIFFER", "finest equal, other fields differ"))


def collapse_alone(compare_output):
    """The compare mode says of an MRM geometry that its collapse alone differs: its finest level and every field that does
    not follow from the collapse are equal (the class FINEST EQUAL, COLLAPSE DIFFERS)."""
    return any(line.startswith(MRM_CLASSES[0][0]) for line in compare_output.splitlines())


def charged_shapes(diff, lightmap_diff, mapext_diff, collapse, mrm_collapse):
    """What the gate charges against --max-diff: the shapes that differ (plainly, under the lightmap mask and under the mapext
    mask), and, when mrm_collapse (--mrm-collapse) is given, the error of the count of the MRM shapes whose collapse alone
    differs: (charged, None or the text of the error). Those shapes are then counted apart, out of the charged count."""
    charged = diff + lightmap_diff + mapext_diff
    if mrm_collapse is None:
        return charged, None
    error = None
    if collapse != mrm_collapse:
        error = "%d MRM shapes whose collapse alone differs, %d expected" % (collapse, mrm_collapse)
    return charged - collapse, error


def project_refs(ref_dir, proj):
    """shape name (lower) -> path, for both the normal and coarse reference dirs."""
    grp, leaf = proj.split("/")
    refs = {}
    coarse = {}
    d = os.path.join(ref_dir, grp, leaf, "shape_not_optimized")
    if os.path.isdir(d):
        for f in os.listdir(d):
            if f.endswith(".shape"):
                refs[f.lower()] = os.path.join(d, f)
    d = os.path.join(ref_dir, grp, leaf, "shape_with_coarse_mesh")
    if os.path.isdir(d):
        for f in os.listdir(d):
            if f.endswith(".shape"):
                coarse[f.lower()] = os.path.join(d, f)
    return refs, coarse


def export_folders(out, proj, index):
    """The folders the export of the file of the given index of the corpus writes into: its shapes, its shapes with a coarse
    mesh, its material animations. Each file has its own, so that what they hold is what that file wrote, whatever runs
    beside it."""
    base = os.path.join(out, proj.replace("/", "_"), "f%d" % index)
    return os.path.join(base, "shape"), os.path.join(base, "shape_coarse"), os.path.join(base, "anim")


def export_command(export_bin, graphics, path, outdir, coarsedir, animdir):
    """The command line of the T3 export of a file into its folders (export_folders), as this gate and delta_run.py run
    it."""
    return [export_bin, "--frame", "0", "--db", graphics, "--coarse-out", coarsedir, "--anim-out", animdir, path, outdir]


def written_outputs(outdir, coarsedir, animdir):
    """What an export wrote into its folders (export_folders): [(shape file, path, with a coarse mesh)] and [(anim file,
    path)], by name."""
    shapes = [(f, os.path.join(outdir, f), False) for f in sorted(os.listdir(outdir)) if f.endswith(".shape")]
    shapes += [(f, os.path.join(coarsedir, f), True) for f in sorted(os.listdir(coarsedir)) if f.endswith(".shape")]
    anims = [(f, os.path.join(animdir, f)) for f in sorted(os.listdir(animdir)) if f.endswith(".anim")]
    return shapes, anims


def kept_outputs(results):
    """Which copy of the outputs of the files of each project is compared, from the results of the files in the order of
    the corpus ({"proj", "path", "t3new": [(shape file, path, coarse)], "animnew": [(anim file, path)]}).

    An output of a name several files of a project write into one of its folders is an asset error (same_name.py). Of its
    copies the one a run of the export process leaves in the reference is compared, for as long as the assets have the
    fault. Of a shape that is the first file's: the export script of the process writes a shape only where its file is
    older than the .max file (NeLTestFileDate in shape_export.ms), so a later .max file skips the name. The test is of the
    file of the shape, so a shape with a coarse mesh and one without, which go into two folders, are both written. Of a
    material animation it is the last file's: the script writes it without that test.

    Returns ({proj: {(shape name in lower case, coarse): path}}, {proj: {anim file: path}}, [(kind, proj, output, .max
    file)] of every output in the order of the corpus (the kinds of same_name.py), {(kind, proj, output in lower case):
    the .max file whose copy is compared})."""
    shapes = collections.defaultdict(dict)
    anims = collections.defaultdict(dict)
    written = []
    compared = {}
    for res in results:
        proj = res["proj"]
        for name, path, coarse in res.get("t3new") or []:
            kind = "shape_coarse" if coarse else "shape"
            written.append((kind, proj, name, res["path"]))
            key = (name.lower(), coarse)
            if key in shapes[proj]:
                continue
            shapes[proj][key] = path
            compared[(kind, proj, name.lower())] = res["path"]
        for name, path in res.get("animnew") or []:
            written.append(("shape_anim", proj, name, res["path"]))
            anims[proj][name] = path
            compared[("shape_anim", proj, name.lower())] = res["path"]
    return shapes, anims, written, compared


def project_anim_refs(ref_dir, proj):
    """anim name (verbatim) -> path from the project's raw shape_anim reference dir — the
    references of the shape process's per-node NelExportAnimation output; a name it does not
    hold has no reference."""
    grp, leaf = proj.split("/")
    refs = {}
    d = os.path.join(ref_dir, grp, leaf, "shape_anim")
    if os.path.isdir(d):
        for f in os.listdir(d):
            if f.endswith(".anim"):
                refs[f] = os.path.join(d, f)
    return refs


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=DEF_GRAPHICS)
    ap.add_argument("--workspace", default=DEF_WORKSPACE)
    ap.add_argument("--ref", default=DEF_REF)
    ap.add_argument("--bin", default=DEF_BIN)
    ap.add_argument("--out", default=os.path.join(tempfile.gettempdir(), "shape_corpus_out.%d" % os.getpid()))
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on T3 regressions")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="minimum byte-identical-or-floateq shape count for --gate-t3")
    ap.add_argument("--max-diff", type=int, default=0,
                    help="budgeted structural-diff count for --gate-t3 (milestone budget)")
    ap.add_argument("--mrm-collapse", type=int, default=None,
                    help="the count of MRM shapes whose collapse alone differs (the class FINEST EQUAL, COLLAPSE DIFFERS of "
                         "the compare mode), gated exactly by --gate-t3 and taken out of the --max-diff count")
    ap.add_argument("--only", default=None, help="substring filter on the .max path")
    ap.add_argument("--project", default=None, help="substring filter on the project")
    ap.add_argument("--expected-tool-failures", metavar="FILE", default=None,
                    help="the files whose export is expected to fail: the shape entries of the list of tool_failures.py")
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.bin, args.out = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.bin, args.out))
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    expected_fail = {}
    if args.expected_tool_failures:
        expected_fail, error = tool_failures.read(args.expected_tool_failures)
        if error:
            print(error)
            return 2

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_shape" + EXE)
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
    if args.project:
        corpus = [c for c in corpus if args.project in c[0]]
    if not corpus:
        what = "source file of the shape process" + (" that --only and --project select" if args.only or args.project else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    stubs = 0
    mapext_nodes = set()
    mapext_report = []
    lightmap_nodes = set()
    export_fail = []
    expected_export_fail = []
    export_not_failed = []
    produced = {}
    skip_classes = collections.Counter()
    warn_classes = collections.Counter()

    os.makedirs(args.out, exist_ok=True)

    from concurrent.futures import ThreadPoolExecutor

    def run_file(indexed):
        index, (proj, path) = indexed
        res = {"proj": proj, "path": path}
        if not is_ole(path):
            res["stub"] = True
            return res
        # --temp-dir: the corpus tool writes its temporary files to /tmp/ otherwise
        if args.t1:
            r = subprocess.run([corpus_bin, "--temp-dir", tempfile.gettempdir(), path], capture_output=True)
            res["t1"] = r.returncode == 0
        if args.t2:
            r = subprocess.run([corpus_bin, "--temp-dir", tempfile.gettempdir(), "--parse", path], capture_output=True)
            res["t2"] = r.returncode == 0
        if args.t3:
            # folders of the file's own (export_folders), emptied first: they hold what this export wrote, whatever the
            # other jobs write
            outdir, coarsedir, animdir = export_folders(args.out, proj, index)
            for d in (outdir, coarsedir, animdir):
                if os.path.isdir(d):
                    shutil.rmtree(d)
                os.makedirs(d)
            r = subprocess.run(export_command(export_bin, args.graphics, path, outdir, coarsedir, animdir),
                               capture_output=True, text=True)
            res["t3rc"] = r.returncode
            res["t3out"] = r.stdout
            res["t3err"] = r.stderr
            # the shapes, and the material/node animations of the shape process's per-node NelExportAnimation step; which
            # file's output of a name is compared is decided in the aggregate phase (kept_outputs)
            res["t3new"], res["animnew"] = written_outputs(outdir, coarsedir, animdir)
        return res

    results = []
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for res in ex.map(run_file, enumerate(corpus)):
            results.append(res)

    # aggregate
    anim_ident = anim_parsed = anim_diff = anim_noref = anim_ref_missing = 0
    anim_diffs = []
    anim_missing = []
    # proj -> shape name -> (path, coarse), proj -> anim name -> path: the copies compared (kept_outputs); and every output
    # with its file, of which those of one name several files of a project write are said as asset errors
    proj_produced, proj_anims, written, compared = kept_outputs([r for r in results if not r.get("stub")])
    same_name_fails = 0
    for res in results:
        if res.get("stub"):
            stubs += 1
            continue
        if args.t1:
            if res.get("t1"):
                t1_pass += 1
            else:
                t1_fail += 1
                print("T1 FAIL %s" % res["path"])
        if args.t2:
            if res.get("t2"):
                t2_pass += 1
            else:
                t2_fail += 1
                print("T2 FAIL %s" % res["path"])
        if args.t3:
            listed = expected_fail.get(os.path.relpath(res["path"], args.graphics).replace("\\", "/").lower(), {}).get("shape")
            if res.get("t3rc") != 0:
                if listed is not None:
                    expected_export_fail.append(res["path"])
                else:
                    export_fail.append(res["path"])
                print("T3 EXPORT FAIL%s %s" % (" EXPECTED" if listed is not None else "", res["path"]))
                sys.stdout.write((res.get("t3err") or "")[-500:])
            elif listed is False:
                export_not_failed.append(res["path"])
                print("T3 EXPORT DID NOT FAIL (listed without '?') %s" % res["path"])
            for line in (res.get("t3out") or "").splitlines():
                if line.startswith("SKIPCLASS "):
                    parts = line.split()
                    skip_classes[parts[1]] += int(parts[2])
                elif line.startswith("MAPEXT "):
                    mapext_nodes.add((res["proj"], line.split(None, 1)[1] + ".shape"))
                    mapext_report.append("%s\t%s\t%s" % (res["proj"], res["path"], line.split(None, 1)[1]))
                elif line.startswith("LIGHTMAP "):
                    lightmap_nodes.add((res["proj"], line.split(None, 1)[1] + ".shape"))
            for line in (res.get("t3err") or "").splitlines():
                m = re.search(r"unhandled modifier \(0x([0-9a-f]+), 0x([0-9a-f]+)\)", line)
                if m:
                    warn_classes["mod:" + m.group(1)] += 1
                elif "object class" in line and "not implemented" in line:
                    m = re.search(r"class \(0x([0-9a-f]+), 0x([0-9a-f]+)\)", line)
                    if m:
                        warn_classes["obj:" + m.group(1)] += 1
                elif "shape-class base object" in line:
                    m = re.search(r"object \(0x([0-9a-f]+), 0x([0-9a-f]+)\)", line)
                    if m:
                        warn_classes["shape:" + m.group(1)] += 1

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail; %d stubs" % (t1_pass, t1_fail, t2_pass, t2_fail, stubs))

    identical = floateq = diff = us_only = mapext = mapext_ok = lightmap_ok = lightmap_diff = 0
    collapse_only = 0  # of the plain differ count: MRM shapes whose collapse alone differs
    ref_missing = 0
    diff_samples = []
    mrm_classes = collections.Counter()
    multilod = collections.Counter()
    newer_fields = collections.Counter()

    def note_classes(r, data):
        """The MRM class line, the multi-LOD verdict and the fields of a newer stream version ("newer field: <field>: ...",
        said once per field of a pair) of a compare run, counted on lines of their own."""
        for line in r.stdout.splitlines():
            for prefix, words in MRM_CLASSES:
                if line.startswith(prefix):
                    mrm_classes[words] += 1
                    break
            m = re.match(r"\s*newer field: (.*?): ", line)
            if m:
                newer_fields[m.group(1)] += 1
        if shape_class(data) == "CMeshMultiLod":
            multilod["equal" if r.returncode == 0 else "differ"] += 1

    def compare_anim(item):
        """The compare of a material animation with its reference: None where it has none, True where their bytes are
        equal, else the (verdict, message) of the parsed compare."""
        path, ref = item
        if not ref:
            return None
        if open(path, "rb").read() == open(ref, "rb").read():
            return True
        return anim_corpus.compare_direct_nonbiped(path, ref)

    def compare_shape(item):
        """The compare of a shape with its reference: None where it has none, else (the start of its bytes, which give its
        class, and None where the bytes are equal, else the run of the compare mode of the shape: under the mapext mask,
        under the lightmap mask or plain)."""
        proj, name, path, ref = item
        if not ref:
            return None
        a = open(path, "rb").read()
        if a == open(ref, "rb").read():
            return a[:64], None
        if (proj, name) in mapext_nodes:
            mode = "--compare-mapext-mask"
        elif (proj, name) in lightmap_nodes:
            mode = "--compare-lightmap-mask"
        else:
            mode = "--compare"
        return a[:64], subprocess.run([export_bin, mode, path, ref], capture_output=True, text=True)

    if args.t3:
        projs = sorted(set(p for p, _ in corpus))
        # The compares of the material animations and of the shapes run in the pool of -j, as the exports do; what each
        # gave is counted and printed below in the order of the projects and the names.
        proj_refs = dict((proj, (project_anim_refs(args.ref, proj),) + project_refs(args.ref, proj)) for proj in projs)
        anim_items = []
        shape_items = []
        for proj in projs:
            arefs, refs, coarse_refs = proj_refs[proj]
            anim_items += [((proj, f), (p, arefs.get(f))) for f, p in sorted(proj_anims.get(proj, {}).items())]
            shape_items += [((proj, name, coarse),
                             (proj, name, path, (coarse_refs if coarse else refs).get(name) or refs.get(name) or coarse_refs.get(name)))
                            for (name, coarse), path in sorted(proj_produced.get(proj, {}).items())]
        with ThreadPoolExecutor(max_workers=args.jobs) as ex:
            anim_done = dict(zip([key for key, item in anim_items], ex.map(compare_anim, [item for key, item in anim_items])))
            shape_done = dict(zip([key for key, item in shape_items], ex.map(compare_shape, [item for key, item in shape_items])))
        for proj in projs:
            # Per-node .anim tier: compare produced anims against the project's raw shape_anim
            # references, and account for every reference anim we did NOT produce — a reference
            # without a producer is a coverage gap, not a silent pass.
            arefs, refs, coarse_refs = proj_refs[proj]
            amine = proj_anims.get(proj, {})
            for f, p in sorted(amine.items()):
                done = anim_done[(proj, f)]
                if done is None:
                    anim_noref += 1
                elif done is True:
                    anim_ident += 1
                else:
                    verdict, msg = done
                    if verdict in ("IDENT", "FLOATEQ"):
                        anim_parsed += 1
                    else:
                        anim_diff += 1
                        anim_diffs.append("%s:%s (%s)" % (proj, f, msg))
            for f in sorted(arefs):
                if f not in amine:
                    anim_ref_missing += 1
                    anim_missing.append("%s:%s" % (proj, f))
            mine = proj_produced.get(proj, {})
            for (name, coarse), path in sorted(mine.items()):
                done = shape_done[(proj, name, coarse)]
                if done is None:
                    us_only += 1
                    continue
                a, r = done
                if r is None:
                    identical += 1
                    if shape_class(a) == "CMeshMultiLod":
                        multilod["byte-identical"] += 1
                elif (proj, name) in mapext_nodes:
                    # custom UVW plugin (Map Extender): reference UVs are garbage by design-doc
                    # pre-triage (our recovered cache UVs are the correct ones since
                    # §10z-quatorze), which poisons the reference's vertex dedup — so compare
                    # under the mapext mask (everything except UV values / vertex sets / index
                    # content), splitting the bucket into verified vs diff like lightmap's (compare_shape).
                    note_classes(r, a)
                    if r.returncode == 0:
                        mapext_ok += 1
                    else:
                        mapext += 1
                        if len(diff_samples) < 25:
                            summary = ""
                            for line in r.stdout.splitlines():
                                ls = line.strip()
                                if ls.startswith(("VB", "material", "DefaultPos", "DefaultRotQuat", "DefaultScale", "rdrpass", "class:", "matrix", "bones", "lod")) and ("differ" in ls or "vs" in ls):
                                    summary += "|" + ls[:60]
                            diff_samples.append("MAPEXT %s:%s%s" % (proj, name, summary[:220]))
                elif (proj, name) in lightmap_nodes:
                    # lightmapped shape: the reference carries export-time lightmaps, the
                    # headless export is unmapped by design (pending the standalone lightmapper).
                    # Run --compare-lightmap-mask to promote from bucketed → structurally-verified
                    # when the base fields the lightmapper doesn't touch all match (compare_shape).
                    note_classes(r, a)
                    if r.returncode == 0:
                        lightmap_ok += 1
                    else:
                        lightmap_diff += 1
                        if len(diff_samples) < 25:
                            summary = ""
                            for line in r.stdout.splitlines():
                                ls = line.strip()
                                if ls.startswith(("VB", "material", "DefaultPos", "DefaultRotQuat", "DefaultScale", "rdrpass", "class:", "matrix")) and ("differ" in ls or "vs" in ls):
                                    summary += "|" + ls[:60]
                            diff_samples.append("LM %s:%s%s" % (proj, name, summary[:220]))
                else:
                    note_classes(r, a)
                    if r.returncode == 0:
                        floateq += 1
                    else:
                        diff += 1
                        if collapse_alone(r.stdout):
                            collapse_only += 1
                        if len(diff_samples) < 25:
                            summary = ""
                            for line in r.stdout.splitlines():
                                ls = line.strip()
                                if ls.startswith(("VB", "material", "DefaultPos", "DefaultRotQuat", "DefaultScale", "rdrpass", "class:", "matrix")) and ("differ" in ls or "vs" in ls):
                                    summary += "|" + ls[:60]
                            # the class line of an MRM geometry that differs, first
                            for line in r.stdout.splitlines():
                                if line.startswith("FINEST"):
                                    summary = "|" + line[:100] + summary
                            diff_samples.append("%s:%s%s" % (proj, name, summary[:220]))
            have = set(refs) | set(coarse_refs)
            missing = have - set(name for (name, coarse) in mine)
            ref_missing += len(missing)
        print("T3: %d exported: %d byte-identical, %d float-noise-eq, %d differ, "
              "%d mapext-verified + %d mapext-diff, "
              "%d lightmap-verified + %d lightmap-diff, %d without reference; %d reference shapes not produced"
              % (identical + floateq + diff + mapext_ok + mapext + lightmap_ok + lightmap_diff + us_only,
                 identical, floateq, diff, mapext_ok, mapext, lightmap_ok, lightmap_diff, us_only, ref_missing))
        # In the counts above already (the exit code of the compare mode is the strict verdict): the MRM shapes that
        # differ by their finest level, and the multi-LOD shapes, which the compare mode compares level by level
        print("    MRM shapes that differ (in the differ count): %s"
              % "; ".join("%d %s" % (mrm_classes[words], words) for prefix, words in MRM_CLASSES))
        # what the MRM builder alone makes otherwise of an equal mesh: with --mrm-collapse, gated exactly and apart
        print("    MRM shapes of the differ count whose collapse alone differs: %d%s"
              % (collapse_only, " (gated apart: --mrm-collapse %d)" % args.mrm_collapse if args.mrm_collapse is not None else ""))
        print("    multi-LOD shapes (in the counts above): %d byte-identical, %d equal as parsed (float-noise-eq or verified "
              "under a mask), %d differ" % (multilod["byte-identical"], multilod["equal"], multilod["differ"]))
        # Said by the compare mode and compared by none: a field of a newer stream version than the older file of a pair
        # holds, whose value differs from the default that file reads
        print("    fields of a newer stream version than the older file holds (not compared, in no count above): %s"
              % ("; ".join("%d %s" % (n, field) for field, n in sorted(newer_fields.items())) or "none"))
        # the outputs of one name several files of a project write: asset errors, held against the list (a copy other than
        # the one compared is in no count above)
        same_name_fails = same_name.report(
            [(kind, proj, name, same_name.source_name(path, args.graphics)) for kind, proj, name, path in written],
            args.same_name_list, SAME_NAME_KINDS, not (args.only or args.project),
            dict((key, same_name.source_name(path, args.graphics)) for key, path in compared.items()))
        if mapext_report:
            report_path = os.path.join(args.out, "mapext_assets.txt")
            with open(report_path, "w") as fh:
                fh.write("# nodes carrying the custom UVW-mapping plugin modifier (mapext198m3.dlm);\n")
                fh.write("# reference .shape UVs are garbage for these (design doc pre-triage)\n")
                fh.write("\n".join(sorted(mapext_report)) + "\n")
            print("    mapext asset report: %s (%d nodes)" % (report_path, len(mapext_report)))
        if skip_classes:
            print("    skip classes: %s" % ", ".join("%s=%d" % kv for kv in skip_classes.most_common()))
        if warn_classes:
            print("    warn classes: %s" % ", ".join("%s=%d" % kv for kv in warn_classes.most_common(20)))
        for s in diff_samples:
            print("    DIFF %s" % s)
        print("    export failures: %d (and %d expected, %d expected that did not happen)"
              % (len(export_fail), len(expected_export_fail), len(export_not_failed)))
        print("    material anim (.anim): %d byte-identical, %d equal as parsed (bytes differ), %d differ as parsed, "
              "%d without reference, %d reference anims not produced"
              % (anim_ident, anim_parsed, anim_diff, anim_noref, anim_ref_missing))
        for bn in anim_diffs[:20]:
            print("    ANIM DIFF %s" % bn)
        for bn in anim_missing[:20]:
            print("    ANIM NOT PRODUCED %s" % bn)

    # an export that fails and is not listed, and a listed one without '?' that does not fail; an output of one name several
    # files write that the list of same_name.py does not give, and a listed one that is gone
    fails = t1_fail + t2_fail + len(export_fail) + len(export_not_failed) + same_name_fails
    if args.gate_t3:
        fails += anim_diff  # material animations must be equal to the references as parsed
        if identical + floateq + lightmap_ok + mapext_ok < args.min_identical:
            fails += 1
        # structural diffs above the milestone budget are regressions (the plain, the
        # lightmap-mask and the mapext-mask classes all count against the budget); with --mrm-collapse, the MRM shapes
        # whose collapse alone differs are counted apart and their count must be the one given
        charged, error = charged_shapes(diff, lightmap_diff, mapext, collapse_only, args.mrm_collapse)
        if error:
            print("GATE: " + error)
            fails += 1
        fails += max(0, charged - args.max_diff)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
