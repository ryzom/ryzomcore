#!/usr/bin/env python3
"""Corpus driver for the standalone lightmapper (pipeline_max_design.md §11-lm).

Per shape-source .max (the exact ShapeSourceDirectories listing the shape process drives):
run pipeline_max_export_shape with --lm-scene into a per-file scratch dir; when the file
has lightmapped receivers (an .lmscene appears), run shape_lightmapper on it and compare:

  - lightmapped .shape vs the reference shape_not_optimized / shape_with_coarse_mesh
    (pipeline_max_export_shape --compare): identical / floateq / diff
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
writers (same_name.py, against the list same_name_outputs.txt); each file's copy is compared with the reference as any.
Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, os, re, shutil, struct, subprocess, sys, collections, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the reference folder, required
import same_name  # the outputs of one name several files of a project write

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("lightmap", "lightmap_log")

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

DEF_GRAPHICS = os.path.expanduser("~/ryzomcore_graphics")
DEF_WORKSPACE = os.path.expanduser("~/ryzomcore_leveldesign/workspace")
DEF_REF = os.path.expanduser("~/pipeline_export")
DEF_BIN = os.path.expanduser("~/ryzomcore/build/nel-pipeline/bin")

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

PROJECT_OPTS = {}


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
            # per-project lighting build options (the process.py values the reference run used)
            opts = {
                "oversampling": int(pns.get("ShapeExportOptOversampling", 1) or 1),
                "lumel": str(pns.get("ShapeExportOptLumelSize", "0.25") or "0.25"),
                "shadow": str(pns.get("ShapeExportOptShadow", "true")).lower() == "true",
                "limit": int(pns.get("ShapeExportOptLightingLimit", 0) or 0),
            }
            PROJECT_OPTS[root + "/" + name] = opts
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



def _only_lightmap_uv_diff(details):
    """DIFF details where every reported difference is either float-noise-scale or confined
    to VB value 3 (the lightmap UV set) / the VB size-with-equal-vert-count class."""
    import re as _re
    saw_uv1 = False
    for d in details:
        if d.startswith("class:") or d.startswith("VB:") or d.startswith("matrix blocks"):
            continue
        m = _re.match(r"VB value (\d+):", d)
        if m:
            if m.group(1) == "3":
                saw_uv1 = True
                continue
            # other VB values must be float noise (maxAbs <= 2e-6 tier reported by compare)
            m2 = _re.search(r"maxAbs ([0-9.e+-]+)", d)
            if m2 and float(m2.group(1)) <= 1e-4:
                continue
            return False
        # any other difference line disqualifies
        return False
    return saw_uv1


def _equal_but_lightmap_uvs(exporter, ours, ref, details):
    """A DIFF whose materials (their lightmap stages, names and colours) and light infos are equal and which is equal
    under the lightmap mask: the lightmap UVs differ, and the vertices the meshes keep for them (each level of a
    multi-LOD shape is reported in lines of its own, which _only_lightmap_uv_diff does not read). The mask compares the
    vertices without their lightmap UVs and the triangles over them as sets, and the bounding boxes: moved vertices,
    other normals or other first UVs stay a DIFF."""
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


def export_command(exporter, path, scenes, shapes):
    """The command line of the export of a file's lightmap scene into scenes and its shapes into shapes, as this gate and
    delta_run.py run it."""
    return [exporter, "--frame", "0", "--lm-scene", scenes, path, shapes, "--coarse-out", shapes]


def run_file(args, index, proj, path, refdirs):
    """Returns a stats Counter, report lines and the outputs written, [(kind of same_name.py, file name)], for the .max
    file of the given index of the corpus."""
    st = collections.Counter()
    lines = []
    written = []
    stem = os.path.splitext(os.path.basename(path))[0]
    scratch = scratch_folder(args.scratch, proj, index)
    shutil.rmtree(scratch, ignore_errors=True)
    scenes = os.path.join(scratch, "scenes")
    shapes = os.path.join(scratch, "shapes")
    out = os.path.join(scratch, "out")
    lmdir = os.path.join(scratch, "lightmaps")
    for d in (scenes, shapes, out, lmdir):
        os.makedirs(d, exist_ok=True)

    exporter = os.path.join(args.bin, "pipeline_max_export_shape" + EXE)
    lmtool = os.path.join(args.bin, "shape_lightmapper" + EXE)

    r = subprocess.run(export_command(exporter, path, scenes, shapes), capture_output=True, text=True, timeout=1800)
    scene = os.path.join(scenes, stem.lower() + ".lmscene")
    if not os.path.isfile(scene):
        st["no-receivers"] += 1
        if not args.keep:
            shutil.rmtree(scratch, ignore_errors=True)
        return st, lines, written
    st["scenes"] += 1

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
        if not args.keep:
            shutil.rmtree(scratch, ignore_errors=True)
        return st, lines, written
    # the lightmaps and the logs the lightmapper wrote, which go into one folder of the project
    written = ([("lightmap", f) for f in sorted(os.listdir(lmdir)) if f.endswith(".tga")]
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
        if not args.keep:
            shutil.rmtree(scratch, ignore_errors=True)
        return st, lines, written
    multi_shapes = set(shape_file(r) for r, g in geoms.items() if len(g) > 1)
    multi_nodes = set(lm_node(n) for r, g in geoms.items() if len(g) > 1 for n in g)
    all_nodes = set(lm_node(n) for g in geoms.values() for n in g)
    prefix = stem[0].lower() + "_"

    def tga_node(f):
        m = re.match(r"^%s(.+)_(\d+)\.tga$" % re.escape(prefix), f)
        return m.group(1) if m else None

    def count(key, multi):
        st[key] += 1
        if multi:
            st["ml-" + key] += 1

    refdir, coarsedir, lmrefdir = refdirs

    # Shapes
    for f in sorted(os.listdir(out)):
        if not f.endswith(".shape"):
            continue
        multi = f in multi_shapes
        count("receivers", multi)
        ref = os.path.join(refdir, f)
        if not os.path.isfile(ref):
            ref = os.path.join(coarsedir, f)
        if not os.path.isfile(ref):
            count("shape-no-ref", multi)
            continue
        ours = os.path.join(out, f)
        if open(ours, "rb").read() == open(ref, "rb").read():
            count("shape-identical", multi)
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
            count("shape-floateq", multi)
        elif verdict == "DIFF" and (_only_lightmap_uv_diff(details) or _equal_but_lightmap_uvs(exporter, ours, ref, details)):
            # UV1 (the lightmap atlas channel) is the only non-noise difference — the
            # repacked-atlas class, shape-side.
            count("shape-repacked", multi)
        else:
            count("shape-diff", multi)
            lines.append("SHAPE DIFF %s (%s, %s.max): %s" % (f, proj, stem, "; ".join(details[:4])))

    # TGAs (ours vs reference) + reference TGAs we did not produce
    ours_tgas = set(f for f in os.listdir(lmdir) if f.endswith(".tga"))
    for f in sorted(ours_tgas):
        multi = tga_node(f) in multi_nodes
        ref = os.path.join(lmrefdir, f)
        if not os.path.isfile(ref):
            count("tga-no-ref", multi)
            lines.append("TGA NO-REF %s (%s)" % (f, proj))
            continue
        verdict, detail = cmp_tga(os.path.join(lmdir, f), ref, args.tga_mean_tol, args.tga_max_tol)
        count(verdict, multi)
        if verdict == "tga-diff":
            lines.append("TGA DIFF %s (%s): %s" % (f, proj, detail))
    # expected reference TGAs for the geometries of this scene's receivers: <stem[0]>_<node>_<n>.tga
    if os.path.isdir(lmrefdir):
        for f in os.listdir(lmrefdir):
            if not f.endswith(".tga") or not f.startswith(prefix):
                continue
            node = tga_node(f)
            if node is None or node not in all_nodes:
                continue
            if f not in ours_tgas:
                count("tga-missing", node in multi_nodes)
                lines.append("TGA MISSING %s (%s)" % (f, proj))

    # Logs
    for f in sorted(os.listdir(lmdir)):
        if not f.endswith(".txt"):
            continue
        multi = any(f.lower() == ("%s_%s.txt" % (stem, n)).lower() for r, g in geoms.items() if len(g) > 1 for n in g)
        ref = os.path.join(lmrefdir, f)
        if not os.path.isfile(ref):
            count("log-no-ref", multi)
            continue
        a = parse_lm_log(os.path.join(lmdir, f))
        b = parse_lm_log(ref)
        if a == b:
            count("log-match", multi)
        else:
            count("log-diff", multi)
            lines.append("LOG DIFF %s (%s): %d vs %d layers" % (f, proj, len(a), len(b)))

    if not args.keep:
        shutil.rmtree(scratch, ignore_errors=True)
    return st, lines, written


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=DEF_GRAPHICS)
    ap.add_argument("--workspace", default=DEF_WORKSPACE)
    ap.add_argument("--ref", default=DEF_REF)
    ap.add_argument("--bin", default=DEF_BIN)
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
    ap.add_argument("--max-lm-fail", type=int, default=0)
    ap.add_argument("--max-harness-error", type=int, default=0)
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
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

    total = collections.Counter()
    report = []

    def work(indexed):
        index, (proj, path) = indexed
        try:
            return run_file(args, index, proj, path, project_ref_dirs(args.ref, proj))
        except Exception as e:
            st = collections.Counter()
            st["harness-error"] += 1
            return st, ["HARNESS ERROR %s: %s" % (path, e)], []

    written = []  # (kind, project, file name, source file) in the order of the corpus
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for (proj, path), (st, lines, outputs) in zip(corpus, ex.map(work, enumerate(corpus))):
            total.update(st)
            report.extend(lines)
            written += [(kind, proj, name, same_name.source_name(path, args.graphics)) for kind, name in outputs]
    if own_scratch and not args.keep:
        shutil.rmtree(args.scratch, ignore_errors=True)

    for l in report:
        print(l)
    print("== lightmap corpus ==")
    for k in sorted(total):
        print("%-18s %d" % (k, total[k]))
    # the lightmaps and logs of one name several files of a project write: asset errors, held against the list
    same_name_fails = same_name.report(written, args.same_name_list, SAME_NAME_KINDS,
                                       not (args.project or args.only or args.limit))

    if args.gate:
        bad = (total["shape-diff"] > args.max_shape_diff
               or total["tga-diff"] > args.max_tga_diff
               or total["log-diff"] > args.max_log_diff
               or total["lightmapper-fail"] > args.max_lm_fail
               or total["harness-error"] > args.max_harness_error)
        sys.exit(1 if bad or same_name_fails else 0)
    sys.exit(1 if same_name_fails else 0)


if __name__ == "__main__":
    main()
