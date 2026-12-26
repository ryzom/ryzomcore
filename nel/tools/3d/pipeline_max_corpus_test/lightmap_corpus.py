#!/usr/bin/env python3
"""Corpus driver for the standalone lightmapper (pipeline_max_design.md §11-lm).

Per shape-source .max (the exact ShapeSourceDirectories listing the shape process drives):
run pipeline_max_export_shape with --lm-scene into a per-file scratch dir; when the file
has lightmapped receivers (an .lmscene appears), run shape_lightmapper on it and compare:

  - lightmapped .shape vs the reference in its folder, shape_not_optimized or shape_with_coarse_mesh
    (pipeline_max_export_shape --compare): identical / floateq / repacked (its materials and light infos are equal,
    and so is the rest under --compare-lightmap-mask: the lightmap UVs differ) / diff
  - generated lightmap TGAs vs the reference shape_lightmap_not_optimized, pixel-wise:
    tga-identical / tga-near (mean abs channel diff <= --tga-mean-tol and max channel
    diff <= --tga-max-tol) / tga-diff; plus missing/extra accounting per receiver geometry
    (each level of a multi-LOD shape has the lightmaps of its own node)
  - the per-lightmap light-list logs vs the reference .txt: layer count + ordered
    (light name, group, animation) entries per layer

The shapes, lightmaps and logs of the multi-LOD receivers are counted again under ml-*.
The lightmapper runs with the project's oversampling, lumel size, shadows and lighting
limit (ShapeExportOpt* of its process.py, as the export of the reference had them), and
looks the textures up in the folders texture_folders() gives (the graphics tree's nel.cfg
among them); each texture it does not find is a TEXTURE MISSING line (texture-missing).

Per-file scratch directories (no shared-outdir races — the veget_corpus lesson), one per file by its index in the corpus
(two files of one name in a project are side by side in the pool), under a folder named after the process without
--scratch.

A lightmap or a lightmap log of one name that several files of a project write is an asset error, printed with all its
writers (same_name.py, against the list same_name_outputs.txt). The export script of the shape process skips a shape an
earlier file of the project wrote, and its lightmaps and logs with it, as one call writes them all. So of a receiver whose
shape several files of a project write, the shape, the lightmaps and the logs of the first file are compared, those the
reference holds for as long as the assets have the fault (first_copies); those of the others are counted as later copies
and not compared.

--gate fails on a scene export that fails and is not a shape entry of --expected-tool-failures (or is one and does not
fail), on more shapes, lightmaps and logs that differ, textures not found, lightmapper failures and harness errors than
each --max gives, on fewer scenes, receivers, lightmaps and logs than each --min gives, and on a lightmap or log of the
reference no file writes any more (references.py).

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, shutil, struct, subprocess, sys, collections, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the folders: the reference (required), the defaults, the scratch folders
import references  # the references not produced, the floors
import tool_failures  # the list of the tools expected to fail on files
import workspace  # the source folders of the export processes, as the workspace gives them
import same_name  # the outputs of one name several files of a project write
import shape_corpus  # the sources of the shape process and its export

# the outputs of the process this gate compares over the whole reference: their folders in it, and their extensions (the
# shapes of the receivers are among those of the shape gate)
REFERENCES = (("*/*/shape_lightmap_not_optimized", ".tga"), ("*/*/shape_lightmap_not_optimized", ".txt"))

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("lightmap", "lightmap_log")

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

PROJECT_OPTS = {}


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(project, max_path)] of the ShapeSourceDirectories of the projects that run the shape process, in workspace order,
    unique by path; the lighting options of each project in PROJECT_OPTS."""
    out = []
    seen = set()
    for project, ns, pns in workspace.projects(workspace_dir, "shape"):
        # per-project lighting build options (the process.py values the reference run used)
        opts = {
            "oversampling": int(pns.get("ShapeExportOptOversampling", 1) or 1),
            "lumel": str(pns.get("ShapeExportOptLumelSize", "0.25") or "0.25"),
            "shadow": str(pns.get("ShapeExportOptShadow", "true")).lower() == "true",
            "limit": int(pns.get("ShapeExportOptLightingLimit", 0) or 0),
        }
        PROJECT_OPTS[project] = opts
        for folder in ns.get("ShapeSourceDirectories") or []:
            full = workspace.resolve(graphics_dir, folder)
            if not full:
                continue
            for p in workspace.max_files(full):
                if p in seen:
                    continue
                seen.add(p)
                out.append((project, p))
    return out


def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


def project_ref_dirs(ref_dir, proj):
    grp, leaf = proj.split("/")
    return (os.path.join(ref_dir, grp, leaf, "shape_not_optimized"),
            os.path.join(ref_dir, grp, leaf, "shape_with_coarse_mesh"),
            os.path.join(ref_dir, grp, leaf, "shape_lightmap_not_optimized"))


def read_tga(path):
    d = open(path, "rb").read()
    idlen, imgtype = d[0], d[2]
    w, h = struct.unpack_from("<HH", d, 12)
    bpp = d[16]
    if imgtype != 2:
        return None
    off = 18 + idlen
    return (w, h, bpp, d[off:off + w * h * (bpp // 8)])


def cmp_tga(ours, ref, mean_tol, max_tol):
    a = read_tga(ours)
    b = read_tga(ref)
    if a is None or b is None or a[0] != b[0] or a[1] != b[1] or a[2] != b[2]:
        return ("tga-diff", "layout %s vs %s" % (a[:3] if a else None, b[:3] if b else None))
    pa, pb = a[3], b[3]
    n = min(len(pa), len(pb))
    if pa == pb:
        return ("tga-identical", "")
    total = n
    sumd = 0
    maxd = 0
    for i in range(n):
        dd = pa[i] - pb[i]
        if dd < 0:
            dd = -dd
        sumd += dd
        if dd > maxd:
            maxd = dd
    mean = sumd / max(1, total)
    if mean <= mean_tol and maxd <= max_tol:
        return ("tga-near", "mean %.3f max %d" % (mean, maxd))
    # Packing-invariant tier: the same lightmap content packed at different atlas positions
    # (the predicted §11-lm class — plane placement ties break differently under 1-ULP input
    # noise). Compare the sorted channel-value distributions (quantile distance).
    qa, qb = sorted(pa[:n]), sorted(pb[:n])
    q = sum(abs(qa[i] - qb[i]) for i in range(n)) / max(1, n)
    if q <= mean_tol:
        return ("tga-repacked", "pixel mean %.3f, quantile %.4f" % (mean, q))
    return ("tga-diff", "mean %.3f max %d quantile %.3f" % (mean, maxd, q))



def equal_but_lightmap_uvs(exporter, ours, ref, details):
    """A DIFF whose materials (their lightmap stages, names and colours) and light infos are equal and which is equal
    under the lightmap mask: the lightmap UVs differ, and the vertices the meshes keep for them. The mask compares the
    vertices without their lightmap UVs and the triangles over them as sets, and the bounding boxes, within the
    tolerances of the compare: moved vertices, other normals or other first UVs stay a DIFF."""
    for d in details:
        if d.startswith("material") or d.startswith("light infos"):
            return False
    rc = subprocess.run([exporter, "--compare-lightmap-mask", ours, ref], capture_output=True, text=True, timeout=300)
    for l in (rc.stdout or "").splitlines():
        if l.startswith("VERDICT"):
            return l.split()[-1] in ("IDENTICAL", "FLOATEQ")
    return False


LOG_ENTRY = re.compile(r'^\t(.+) \(group (\d+), animation "(.*)"\)')


def parse_lm_log(path):
    """[(layer file basename, [(name, group, anim)])] in file order."""
    layers = []
    cur = None
    for line in open(path, encoding="utf-8", errors="replace"):
        m = LOG_ENTRY.match(line.rstrip("\n"))
        if m:
            if cur is not None:
                cur[1].append((m.group(1), int(m.group(2)), m.group(3)))
            continue
        s = line.strip()
        if s.endswith(".tga :"):
            cur = (os.path.basename(s[:-2].strip()).replace("\\", "/").split("/")[-1], [])
            layers.append(cur)
    return layers


def nel_cfg_texture_folders(graphics_dir):
    """The entries of DatabaseTextureSearchPaths of <graphics>/nel.cfg, as absolute folders (relative entries are
    relative to the graphics folder), in order, those that exist; [] without the file or the variable."""
    cfg = os.path.join(graphics_dir, "nel.cfg")
    if not os.path.isfile(cfg):
        return []
    with open(cfg, encoding="latin-1") as f:
        text = f.read()
    text = re.sub(r"//[^\n]*", "", text)
    m = re.search(r"\bDatabaseTextureSearchPaths\s*=\s*\{(.*?)\}", text, re.S)
    if not m:
        return []
    out = []
    for entry in re.findall(r'"([^"]*)"', m.group(1)):
        folder = os.path.normpath(entry if os.path.isabs(entry) else os.path.join(graphics_dir, entry))
        if os.path.isdir(folder) and folder not in out:
            out.append(folder)
    return out


def texture_folders(graphics_dir, path):
    """The folders the lightmapper looks the textures of the occluders and receivers up in (their transparency), in
    order: the textures of the file's own race or ecosystem tree, the generic textures, the file's folder, then the
    texture folders of the graphics tree (nel.cfg's DatabaseTextureSearchPaths, the folders the editor gives it). The
    export plugin read each texture at the path its material names; the files of the landscape use the textures of the
    stuff trees, which only nel.cfg's folders give. A name the first folders give keeps their file (the lightmapper's
    search takes the first folder that has a name)."""
    out = []
    comp = os.path.relpath(path, graphics_dir).split(os.sep)
    for cand in (os.path.join(graphics_dir, comp[0], comp[1], "decors", "_textures") if len(comp) > 2 else None,
                 os.path.join(graphics_dir, "stuff", "generique", "decors", "_textures"),
                 os.path.dirname(path)):
        if cand and os.path.isdir(cand):
            cand = os.path.normpath(cand)
            if cand not in out:
                out.append(cand)
    for folder in nel_cfg_texture_folders(graphics_dir):
        if folder not in out:
            out.append(folder)
    return out


MISSING_TEXTURE = re.compile(r"Missing textureFile: (\S+)")


def missing_textures(output):
    """The textures the lightmapper did not find (its 'Missing textureFile' lines), each once, in order."""
    out = []
    for m in MISSING_TEXTURE.finditer(output):
        if m.group(1) not in out:
            out.append(m.group(1))
    return out


def shape_file(node):
    """The file a receiver's shape is written to: the name of its node in lower case, spaces kept, as the exporter and
    shape_lightmapper name it."""
    return node.lower() + ".shape"


def lm_node(node):
    """The part of the names of a geometry's lightmaps that is its node: the name in lower case, spaces as '_', as the
    export plugin and shape_lightmapper name them."""
    return node.lower().replace(" ", "_")


RECV_LINE = re.compile(r"^RECV '(.*)' geom '(.*)' verts=")


def receiver_geometries(returncode, stdout, stderr):
    """The nodes of the geometries of each receiver from the lightmapper's dump of a scene (SLM_DUMP_SCENE), in order:
    (OrderedDict receiver -> [node], None), or (None, the reason) when the dump failed."""
    if returncode != 0:
        last = (stderr or stdout or "").strip().splitlines()[-1:]
        return None, "the dump of the scene ended with %d%s" % (returncode, (": " + last[0]) if last else "")
    geoms = collections.OrderedDict()
    for l in (stdout or "").splitlines():
        m = RECV_LINE.match(l)
        if m:
            geoms.setdefault(m.group(1), []).append(m.group(2))
    return geoms, None


def default_scratch(tempdir, pid):
    """The scratch folder of a run without --scratch: named after its process, so that two runs at once do not meet."""
    return os.path.join(tempdir, "lightmap_corpus.%d" % pid)


def scratch_folder(scratch, proj, index):
    """The scratch folder of the file of the given index of the corpus: one of the file's own under the folder of its
    project, so that two files of one name in a project, which run side by side in the pool, do not empty or write each
    other's."""
    return os.path.join(scratch, proj.replace("/", "_"), "f%d" % index)


def export_command(exporter, graphics, path, scenes, shapes, coarse):
    """The command line of the export of a file's lightmap scene into scenes, its shapes into shapes and those with a
    coarse mesh into coarse, as this gate and delta_run.py run it."""
    return [exporter, "--frame", "0", "--db", graphics, "--lm-scene", scenes, path, shapes, "--coarse-out", coarse]


class Judged(object):
    """An output of a receiver, compared: the shapes it is of (shapes: a set of (file name, with a coarse mesh); a lightmap
    or a log is of the shapes of the receivers its node is a geometry of), the counts it adds to, its line when it has
    one, and the reference it was compared with."""

    def __init__(self, shapes, counts, line=None, reference=None):
        self.shapes, self.counts, self.line, self.reference = shapes, counts, line, reference


class FileResult(object):
    """What the run of a file gives: its own counts and lines, the shapes its export writes, [(file name, with a coarse
    mesh)], the lightmaps and logs the lightmapper writes, [(kind of same_name.py, file name)], what is compared of its
    receivers, [Judged], and the exit code of its export with the end of its error output."""

    def __init__(self):
        self.counts = collections.Counter()
        self.lines = []
        self.shapes = []
        self.written = []
        self.judged = []
        self.export = 0, ""


def run_file(args, index, proj, path, refdirs):
    """The FileResult of the .max file of the given index of the corpus."""
    res = FileResult()
    st, lines = res.counts, res.lines
    stem = os.path.splitext(os.path.basename(path))[0]
    scratch = scratch_folder(args.scratch, proj, index)
    scenes, shapes, coarse, out, lmdir = (os.path.join(scratch, n) for n in ("scenes", "shapes", "shapes_coarse", "out", "lightmaps"))
    # the folders of the file's own, emptied first: they hold what this run wrote
    for d in (scenes, shapes, coarse, out, lmdir):
        corpus_folders.fresh_folder(d)

    exporter = os.path.join(args.bin, "pipeline_max_export_shape" + EXE)
    lmtool = os.path.join(args.bin, "shape_lightmapper" + EXE)

    r = subprocess.run(export_command(exporter, args.graphics, path, scenes, shapes, coarse), capture_output=True, text=True, timeout=1800)
    res.export = r.returncode, ((r.stderr or "").strip().splitlines() or ["(no error output)"])[-1]
    res.shapes = ([(f, False) for f in sorted(os.listdir(shapes)) if f.endswith(".shape")]
                  + [(f, True) for f in sorted(os.listdir(coarse)) if f.endswith(".shape")])
    scene = os.path.join(scenes, stem.lower() + ".lmscene")
    try:
        if not os.path.isfile(scene):
            st["no-receivers"] += 1
        else:
            st["scenes"] += 1
            run_scene(args, res, proj, path, scene, out, lmdir, exporter, lmtool, refdirs)
    finally:
        if not args.keep:
            shutil.rmtree(scratch, ignore_errors=True)
    return res


def run_scene(args, res, proj, path, scene, out, lmdir, exporter, lmtool, refdirs):
    """Runs the lightmapper on the scene of a file and compares what it writes (res: the FileResult of the file)."""
    st, lines = res.counts, res.lines
    stem = os.path.splitext(os.path.basename(path))[0]

    # texture search paths for occluder transparency sampling
    texargs = []
    for folder in texture_folders(args.graphics, path):
        texargs += ["--texture-path", folder]

    opts = PROJECT_OPTS.get(proj, {})
    optargs = []
    if opts.get("oversampling", 1) != 1:
        optargs += ["--oversampling", str(opts["oversampling"])]
    if opts.get("lumel", "0.25") != "0.25":
        optargs += ["--lumel-size", opts["lumel"]]
    if not opts.get("shadow", True):
        optargs += ["--no-shadow"]
    if opts.get("limit", 0) != 0:
        optargs += ["--lighting-limit", str(opts["limit"])]
    r = subprocess.run([lmtool, "--lightmap-log", "--lightmaps", lmdir] + texargs + optargs + [scene, out],
                       capture_output=True, text=True, timeout=3600)
    # a texture of an occluder or receiver the folders do not give: its transparency is the dummy texture's
    for name in missing_textures((r.stdout or "") + "\n" + (r.stderr or "")):
        st["texture-missing"] += 1
        lines.append("TEXTURE MISSING %s (%s, %s.max)" % (name, proj, stem))
    if r.returncode != 0:
        st["lightmapper-fail"] += 1
        lines.append("LM FAIL %s (%s): %s" % (stem, proj, (r.stderr or "").strip().splitlines()[-1:]))
        return
    # the lightmaps and the logs the lightmapper wrote, which go into one folder of the project
    res.written = ([("lightmap", f) for f in sorted(os.listdir(lmdir)) if f.endswith(".tga")]
                   + [("lightmap_log", f) for f in sorted(os.listdir(lmdir)) if f.endswith(".txt")])

    # The geometries of the receivers (the tool's dump of the scene): the node each lightmap is named after, by
    # receiver; a multi-LOD receiver has a geometry per level
    env = dict(os.environ)
    env["SLM_DUMP_SCENE"] = "1"
    dump = subprocess.run([lmtool, scene, out], capture_output=True, text=True, timeout=600, env=env)
    geoms, error = receiver_geometries(dump.returncode, dump.stdout, dump.stderr)
    if error:
        # without the geometries the lightmaps a scene is expected to give are not known: the file fails
        st["lightmapper-fail"] += 1
        lines.append("LM FAIL %s (%s): %s" % (stem, proj, error))
        return
    with_coarse = set(f for f, coarse in res.shapes if coarse)
    multi_shapes = set(shape_file(r) for r, g in geoms.items() if len(g) > 1)
    multi_nodes = set(lm_node(n) for r, g in geoms.items() if len(g) > 1 for n in g)
    # the shapes each lightmapped node is a geometry of
    node_shapes = collections.defaultdict(set)
    for r, g in geoms.items():
        for n in g:
            node_shapes[lm_node(n)].add((shape_file(r), shape_file(r) in with_coarse))
    prefix = stem[0].lower() + "_"

    def tga_node(f):
        m = re.match(r"^%s(.+)_(\d+)\.tga$" % re.escape(prefix), f)
        return m.group(1) if m else None

    def judge(shapes, multi, counts, line=None, reference=None):
        res.judged.append(Judged(shapes, counts + (["ml-" + c for c in counts] if multi else []), line, reference))

    refdir, coarsedir, lmrefdir = refdirs

    # Shapes
    for f in sorted(os.listdir(out)):
        if not f.endswith(".shape"):
            continue
        multi = f in multi_shapes
        shapes = set([(f, f in with_coarse)])
        ref = os.path.join(coarsedir if f in with_coarse else refdir, f)
        if not os.path.isfile(ref):
            judge(shapes, multi, ["receivers", "shape-no-ref"])
            continue
        ours = os.path.join(out, f)
        with open(ours, "rb") as a, open(ref, "rb") as b:
            same = a.read() == b.read()
        if same:
            judge(shapes, multi, ["receivers", "shape-identical"])
            continue
        rc = subprocess.run([exporter, "--compare", ours, ref], capture_output=True, text=True, timeout=300)
        verdict = "DIFF"
        details = []
        for l in (rc.stdout or "").splitlines():
            if l.startswith("VERDICT"):
                verdict = l.split()[-1]
            elif l.startswith("  "):
                details.append(l.strip())
        if verdict == "FLOATEQ":
            judge(shapes, multi, ["receivers", "shape-floateq"])
        elif verdict == "DIFF" and equal_but_lightmap_uvs(exporter, ours, ref, details):
            # UV1 (the lightmap atlas channel) is the only non-noise difference: the repacked-atlas class, shape-side
            judge(shapes, multi, ["receivers", "shape-repacked"])
        else:
            judge(shapes, multi, ["receivers", "shape-diff"], "SHAPE DIFF %s (%s, %s.max): %s" % (f, proj, stem, "; ".join(details[:4])))

    # TGAs (ours vs reference) + reference TGAs we did not produce
    ours_tgas = set(f for f in os.listdir(lmdir) if f.endswith(".tga"))
    for f in sorted(ours_tgas):
        node = tga_node(f)
        shapes, multi = node_shapes.get(node, set()), node in multi_nodes
        ref = os.path.join(lmrefdir, f)
        if not os.path.isfile(ref):
            judge(shapes, multi, ["tga-no-ref"], "TGA NO-REF %s (%s)" % (f, proj))
            continue
        verdict, detail = cmp_tga(os.path.join(lmdir, f), ref, args.tga_mean_tol, args.tga_max_tol)
        judge(shapes, multi, [verdict], "TGA DIFF %s (%s): %s" % (f, proj, detail) if verdict == "tga-diff" else None, ref)
    # expected reference TGAs for the geometries of this scene's receivers: <stem[0]>_<node>_<n>.tga
    if os.path.isdir(lmrefdir):
        for f in sorted(os.listdir(lmrefdir)):
            node = tga_node(f) if f.endswith(".tga") and f.startswith(prefix) else None
            if node in node_shapes and f not in ours_tgas:
                judge(node_shapes[node], node in multi_nodes, ["tga-missing"], "TGA MISSING %s (%s)" % (f, proj))

    # Logs, one per geometry: <stem>_<node>.txt
    log_nodes = dict((("%s_%s.txt" % (stem, n)).lower(), lm_node(n)) for g in geoms.values() for n in g)
    for f in sorted(os.listdir(lmdir)):
        if not f.endswith(".txt"):
            continue
        node = log_nodes.get(f.lower())
        shapes, multi = node_shapes.get(node, set()), node in multi_nodes
        ref = os.path.join(lmrefdir, f)
        if not os.path.isfile(ref):
            judge(shapes, multi, ["log-no-ref"])
            continue
        a = parse_lm_log(os.path.join(lmdir, f))
        b = parse_lm_log(ref)
        judge(shapes, multi, ["log-match" if a == b else "log-diff"],
              None if a == b else "LOG DIFF %s (%s): %d vs %d layers" % (f, proj, len(a), len(b)), ref)


def first_copies(results):
    """What of the receivers of a run is judged, from the results of its files in the order of the corpus, [(project,
    source, FileResult)]: of a shape several files of a project write, what the first of them gives of it (its lightmaps
    and logs too), the copy the reference holds. Returns (counts, lines in the order of the corpus, the references
    compared, {(kind, project, file name in lower case): the source whose copy of a lightmap or log is compared})."""
    kinds = {False: "shape", True: "shape_coarse"}
    first = same_name.first_writers([(kinds[coarse], proj, f, source) for proj, source, res in results for f, coarse in res.shapes])
    counts = collections.Counter()
    lines = []
    compared = []
    for proj, source, res in results:
        counts.update(res.counts)
        lines += res.lines
        for j in res.judged:
            # (an output whose node is of no shape the export says it writes is judged: nothing says it is another's)
            if j.shapes and all(first.get((kinds[coarse], proj, f.lower()), source) != source for f, coarse in j.shapes):
                counts["later-copies"] += 1
                continue
            counts.update(j.counts)
            if j.line:
                lines.append(j.line)
            compared.append((proj, source, j.reference))
    sources = {}
    for proj, source, ref in compared:
        if ref:
            sources[("lightmap_log" if ref.endswith(".txt") else "lightmap", proj, os.path.basename(ref).lower())] = source
    return counts, lines, [ref for proj, source, ref in compared if ref], sources


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=corpus_folders.DEFAULT_REFERENCE)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--scratch", default=None,
                    help="the folder of the per-file scratch folders (default: one named after the process in the temporary "
                         "folder, removed at the end without --keep)")
    ap.add_argument("--project", default=None, help="restrict to one project (e.g. continents/matis)")
    ap.add_argument("--only", default=None, help="restrict to .max basenames containing this substring")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--keep", action="store_true", help="keep per-file scratch outputs")
    ap.add_argument("--tga-mean-tol", type=float, default=1.0)
    ap.add_argument("--tga-max-tol", type=int, default=32)
    ap.add_argument("--gate", action="store_true", help="exit nonzero past the gate budgets")
    ap.add_argument("--max-shape-diff", type=int, default=0)
    ap.add_argument("--max-tga-diff", type=int, default=0)
    ap.add_argument("--max-log-diff", type=int, default=0)
    ap.add_argument("--max-tga-missing", type=int, default=0, help="reference lightmaps of a receiver of a scene that it does not write")
    ap.add_argument("--max-texture-missing", type=int, default=None, help="textures the folders do not give (not gated without it)")
    ap.add_argument("--min-scenes", type=int, default=0)
    ap.add_argument("--min-receivers", type=int, default=0, help="shapes of receivers equal to their reference (identical, floateq, repacked)")
    ap.add_argument("--min-lightmaps", type=int, default=0, help="lightmaps equal to their reference (identical, near, repacked)")
    ap.add_argument("--min-logs", type=int, default=0, help="lightmap logs equal to their reference")
    ap.add_argument("--expected-tool-failures", metavar="FILE", default=None,
                    help="the files whose export is expected to fail: the shape entries of the list of tool_failures.py")
    ap.add_argument("--max-lm-fail", type=int, default=0)
    ap.add_argument("--max-harness-error", type=int, default=0)
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    expected_fail = {}
    if args.expected_tool_failures:
        expected_fail, error = tool_failures.read(args.expected_tool_failures)
        if error:
            print(error)
            sys.exit(2)
    own_scratch = args.scratch is None
    if own_scratch:
        args.scratch = default_scratch(tempfile.gettempdir(), os.getpid())
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.bin, args.scratch = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.bin, args.scratch))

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
    skip = corpus_folders.skip_missing_programs([os.path.join(args.bin, "pipeline_max_export_shape" + EXE),
                                                 os.path.join(args.bin, "shape_lightmapper" + EXE)])
    if skip:
        print(skip)
        sys.exit(SKIP_CODE)

    corpus = enumerate_corpus(args.graphics, args.workspace)
    if args.project:
        corpus = [(p, f) for (p, f) in corpus if p == args.project]
    if args.only:
        corpus = [(p, f) for (p, f) in corpus if args.only in os.path.basename(f)]
    corpus = [(p, f) for (p, f) in corpus if is_ole(f)]
    if args.limit:
        corpus = corpus[:args.limit]
    print("corpus: %d files" % len(corpus))
    print(workspace.left_out_line(args.graphics, args.workspace, shape_corpus.SOURCES))

    def work(indexed):
        index, (proj, path) = indexed
        try:
            return run_file(args, index, proj, path, project_ref_dirs(args.ref, proj))
        except Exception as e:
            res = FileResult()
            res.counts["harness-error"] += 1
            res.lines.append("HARNESS ERROR %s: %s" % (path, e))
            return res

    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        results = [(proj, same_name.source_name(path, args.graphics), res)
                   for (proj, path), res in zip(corpus, ex.map(work, enumerate(corpus)))]
    if own_scratch and not args.keep:
        shutil.rmtree(args.scratch, ignore_errors=True)

    complete = not (args.project or args.only or args.limit)
    total, report, compared, sources = first_copies(results)
    # the exports that fail, held against the list (what a failing one wrote is compared as any)
    export_fails = 0
    for proj, source, res in results:
        code, last = res.export
        listed = expected_fail.get(source.lower(), {}).get("shape")
        if code != 0:
            total["export-fail-expected" if listed is not None else "export-fail"] += 1
            if listed is None:
                export_fails += 1
                report.append("EXPORT FAIL %s: exit code %d: %s" % (source, code, last))
        elif listed is False and not res.counts["harness-error"]:
            export_fails += 1
            total["export-did-not-fail"] += 1
            report.append("EXPORT DID NOT FAIL (listed without '?') %s" % source)

    for l in report:
        print(l)
    print("== lightmap corpus ==")
    for k in sorted(total):
        print("%-20s %d" % (k, total[k]))
    # the lightmaps and logs of one name several files of a project write: asset errors, held against the list
    same_name_fails = same_name.report([(kind, proj, name, source) for proj, source, res in results for kind, name in res.written],
                                       args.same_name_list, SAME_NAME_KINDS, complete, sources)
    missing = references.not_produced(references.reference_files(args.ref, REFERENCES), compared)
    for line in references.not_produced_lines(missing, complete):
        print("    " + line)

    if args.gate:
        gate = ["GATE: %s %d, at most %d expected" % (key, total[key], most)
                for key, most in (("shape-diff", args.max_shape_diff), ("tga-diff", args.max_tga_diff), ("log-diff", args.max_log_diff),
                                  ("tga-missing", args.max_tga_missing), ("texture-missing", args.max_texture_missing),
                                  ("lightmapper-fail", args.max_lm_fail), ("harness-error", args.max_harness_error))
                if most is not None and total[key] > most]
        gate += [line for line in (
            references.below_floor("scenes", total["scenes"], args.min_scenes),
            references.below_floor("shapes of receivers equal to their reference",
                                   total["shape-identical"] + total["shape-floateq"] + total["shape-repacked"], args.min_receivers),
            references.below_floor("lightmaps equal to their reference",
                                   total["tga-identical"] + total["tga-near"] + total["tga-repacked"], args.min_lightmaps),
            references.below_floor("lightmap logs equal to their reference", total["log-match"], args.min_logs)) if line]
        for line in gate:
            print("    " + line)
        sys.exit(1 if gate or export_fails or (complete and missing) or same_name_fails else 0)
    sys.exit(1 if same_name_fails else 0)


if __name__ == "__main__":
    main()
