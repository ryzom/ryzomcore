#!/usr/bin/env python3
"""Differential gate for the max2gltf route (wiki drafts/max2gltf_plan.md).

For every shape-corpus .max (the same enumeration shape_corpus.py drives):

  direct:  pipeline_max_export_shape  .max -> .shape            (the frozen reference route)
  via:     pipeline_max_export_gltf   .max -> .gltf + .bin
           mesh_export                .gltf -> .shape           (nel-extras exact-tier import)

Every shape produced by BOTH routes must be BYTE-IDENTICAL (same extraction, same NL3D build
calls, same host — the glTF hop is supposed to be lossless; a float-noise verdict already means
an encoding leak). A shape only one of the routes produces is a failure of the gate as well: the
skip classes of both routes (multilod, morpher-mrm, ...) say what a tool left out. An output both
routes lose is seen by neither: --gate has a floor for each kind of output.

The other outputs of a file are compared the same way with those of the tool of their process. The instance groups
and the collision meshes of a ligo brick are those of the ligo process, as the converter carries them: the direct
tools run with --ligo on a brick (the ligo process names the instance groups of a brick in lower case, the ig
process those of an ordinary scene as its nodes name them).

Per-file outputs are deleted right after comparison (disk stays flat over the 2850-file
corpus); pass --keep-diff to retain the artifacts of mismatching files for triage.

A tool that fails on a file fails the run, unless the file of --expected-tool-failures names
that tool and file (the format is that of tool_failures.py: one <tool>:<path> per line, the
path relative to the graphics folder, '#' starts a comment). A file whose failing tools are
those it is expected to fail with is listed apart, and an expected failure that does not
happen fails the run, so the list stays true.
Tools: shape, gltf, mesh_export, ig, anim, zone, swt, pacs_prim, veget, clod, cmb, skel.

The frame and the outputs this check covers: every file of the processes' corpus sets, each tool at frame 0 (--frame 0;
the animation and skeleton weight tools take no frame: what they write does not depend on one), where the export plugin
reads a scene when an export process runs it; with --file-time each tool that takes --frame runs without it, at the time
the file was saved at, where the plugin reads a scene that is open in the modelling program. Compared
by their bytes and their names as written: the shapes, the shapes with a coarse mesh, the lightmap scenes, the
instance groups, the animations, the zones, the skeleton weights, the PACS primitives, the skeletons, the
vegetables, the character LODs and the collision meshes. Not the default animations of the shape process (the
material and node .anim files): gltf_props_route.py compares those, on one file, at the time of the file, with the
names in small letters.

No reference is compared. One folder is read besides the graphics folder and the workspace: the smallbanks of the
ligo ecosystems for the zones (--smallbanks: the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank, the _inputs
folder of an export made by the modelling program). Both routes read the particle system of an FX instance where the
instance stores it, in the graphics folder. A smallbank that is not there is an error (exit 2).
"""

import argparse, os, shutil, subprocess, sys, collections, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import shape_corpus  # same-directory corpus enumeration + helpers
import ig_corpus     # ig-process source enumeration (the standalone 116-file ig corpus)
import ligo_ig_corpus  # the instance groups of a ligo brick
import anim_corpus   # anim-source enumeration (fauna/characters/sky AnimSourceDirectories)
import zone_corpus   # ligo zone source enumeration (per-ecosystem zonematerial/transition/special)
import swt_corpus    # swt-source enumeration helper (SwtSourceDirectories)
import pacs_prim_corpus  # pacs_prim source enumeration (per-ecosystem vegetations)
import veget_corpus  # microveget source enumeration (VegetSourceDirectories)
import clod_corpus   # character-lod source enumeration
import cmb_corpus    # collision-mesh sources (RBankCmbSourceDirectories; ligo bricks = zone corpus)
import skel_corpus   # skeleton source enumeration (SkelSourceDirectories)
import references  # the floors
import tool_failures # the list of the tools expected to fail on files
import workspace  # what the lists of the workspace leave out
import corpus_folders  # the folders: the smallbanks (required), the defaults, the outputs of the run

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

# the tools of a file's run, by the name the expected failures give them, and the key of their exit code
TOOL_RC = (("shape", "direct_rc"), ("gltf", "gltf_rc"), ("mesh_export", "import_rc"), ("ig", "ig_rc"), ("anim", "anim_rc"),
           ("zone", "zone_rc"), ("swt", "swt_rc"), ("pacs_prim", "pacs_rc"), ("veget", "veget_rc"), ("clod", "clod_rc"),
           ("cmb", "cmb_rc"), ("skel", "skel_rc"))


class CorpusSets(object):
    """The files of a run (corpus: [(project, path)], each file once, in the order of the processes below) and, per
    process, the paths of its sources (ig_paths, anim_paths, swt_paths, pacs_paths, veget_paths, clod_paths, cmb_paths,
    skel_paths), the smallbank of each zone source (zone_banks: {path: smallbank}) and of each ecosystem (banks)."""


# the sources of every process, as workspace.py takes them
SOURCES = sum((m.SOURCES for m in (shape_corpus, ig_corpus, anim_corpus, zone_corpus, swt_corpus, pacs_prim_corpus, veget_corpus,
                                   clod_corpus, cmb_corpus, skel_corpus)), ())


def corpus_sets(graphics, workspace_dir, smallbanks, only=None):
    """The CorpusSets of the shape corpus and the sources of the other processes, as this gate and delta_run.py run them;
    the zone sources those whose path holds only (the substring of --only) when given. Raises corpus_folders.FolderError
    for a smallbank of an ecosystem that is not there."""
    s = CorpusSets()
    corpus = shape_corpus.enumerate_corpus(graphics, workspace_dir)
    # The ig-process sources (mostly disjoint from the shape corpus): igs ride the same
    # differential, direct pipeline_max_export_ig .ig vs the glTF's nel_igs blob re-emitted by
    # mesh_export. Files present in both corpora run once with both comparisons.
    s.ig_paths = set()
    for (proj, kind, d, path) in ig_corpus.enumerate_corpus(graphics, workspace_dir):
        s.ig_paths.add(path)
    shape_paths = set(p for (_, p) in corpus)
    corpus = corpus + [("ig/" + proj, path)
                       for (proj, kind, d, path) in ig_corpus.enumerate_corpus(graphics, workspace_dir)
                       if path not in shape_paths]
    # The anim-process sources (mostly disjoint from the shape corpus): the .anim rides the
    # same differential, direct pipeline_max_export_anim vs the glTF's nel_anim blob re-emitted
    # by mesh_export.
    s.anim_paths = set()
    seen_paths = set(p for (_, p) in corpus)
    anim_extra = []
    for (group, d, name, path) in anim_corpus.enumerate_corpus(graphics, workspace_dir):
        s.anim_paths.add(path)
        if path not in seen_paths:
            seen_paths.add(path)
            anim_extra.append(("anim/" + group, path))
    corpus = corpus + anim_extra
    # The ligo zone sources: .zone/.ligozone ride the differential as the nel_zones blob list,
    # direct pipeline_max_export_zone --ligo vs the blob re-emission. Per-ecosystem smallbank.
    s.zone_banks = {}
    zone_extra = []
    zone_files = zone_corpus.ligo_bricks(graphics, workspace_dir)
    if only:
        zone_files = [(e, p) for e, p in zone_files if only.replace("/", os.sep) in p]
    s.banks = corpus_folders.require_smallbanks(smallbanks, sorted(set(e for e, p in zone_files)))
    for (eco, path) in zone_files:
        s.zone_banks[path] = s.banks[eco]
        if path not in seen_paths:
            seen_paths.add(path)
            zone_extra.append(("zone/" + eco, path))
    corpus = corpus + zone_extra
    # Single-output processes (full parity): swt + pacs_prim sources; the .swt/.pacs_prim ride
    # as asset-level blobs (nel_swt/nel_pacs_prim), direct tool vs blob re-emission.
    s.swt_paths = set()
    swt_extra = []
    for p in swt_corpus.enumerate_corpus(graphics, workspace_dir):
        s.swt_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            swt_extra.append(("swt", p))
    corpus = corpus + swt_extra
    s.pacs_paths = set()
    pacs_extra = []
    for (eco, p) in pacs_prim_corpus.enumerate_corpus(graphics, workspace_dir):
        s.pacs_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            pacs_extra.append(("pacs/" + eco, p))
    corpus = corpus + pacs_extra
    s.veget_paths = set()
    veget_extra = []
    for item in veget_corpus.enumerate_corpus(graphics, workspace_dir):
        p = item[-1]
        s.veget_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            veget_extra.append(("veget", p))
    corpus = corpus + veget_extra
    s.clod_paths = set()
    clod_extra = []
    for item in clod_corpus.enumerate_corpus(graphics, workspace_dir):
        p = item[-1]
        s.clod_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            clod_extra.append(("clod", p))
    corpus = corpus + clod_extra
    s.cmb_paths = set()
    cmb_extra = []
    for project, p in cmb_corpus.direct_files(graphics, workspace_dir):
        s.cmb_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            cmb_extra.append(("cmb/" + project, p))
    corpus = corpus + cmb_extra
    s.skel_paths = set()
    skel_extra = []
    for item in skel_corpus.enumerate_corpus(graphics, workspace_dir):
        p = item[-1]
        s.skel_paths.add(p)
        if p not in seen_paths:
            seen_paths.add(p)
            skel_extra.append(("skel", p))
    s.corpus = corpus + skel_extra
    return s


def frame_option(file_time):
    """The frame of the tools that take --frame: 0, or the time the file was saved at (file_time: no option)."""
    return () if file_time else workspace.BUILD_FRAME


def gltf_command(gltf_bin, graphics, path, g_dir, zone_bank=None, file_time=False):
    """The command line of the glTF writer on a file into g_dir, with the smallbank of its ecosystem for a zone source, at
    frame 0 or at the time of the file (frame_option), as this gate and delta_run.py run it."""
    return ([gltf_bin] + list(frame_option(file_time)) + ["--db", graphics] + (["--zone-bank", zone_bank] if zone_bank else [])
            + [path, g_dir])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--smallbanks", default=corpus_folders.DEFAULT_REFERENCE,
                    help="the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank")
    ap.add_argument("--out", default=None, help="the folder of the outputs, kept (default: one of the run's own in the temporary folder, removed at its end)")
    ap.add_argument("--only", default=None, help="substring filter on the .max path")
    ap.add_argument("--project", default=None, help="substring filter on the project")
    ap.add_argument("--file-time", action="store_true",
                    help="run the tools that take --frame at the time each file was saved at, not at frame 0")
    ap.add_argument("--keep-diff", action="store_true",
                    help="keep the per-file artifacts of mismatching files")
    ap.add_argument("--gate", action="store_true", help="fail on any output that differs or that one route alone writes")
    ap.add_argument("--min-identical", type=int, default=0,
                    help="minimum byte-identical co-produced shape count for --gate")
    ap.add_argument("--min-igs", type=int, default=0,
                    help="minimum byte-identical co-produced instance group count for --gate")
    ap.add_argument("--min-anims", type=int, default=0,
                    help="minimum byte-identical co-produced anim count for --gate")
    ap.add_argument("--min-zones", type=int, default=0,
                    help="minimum byte-identical co-produced zone file count for --gate")
    ap.add_argument("--min-singles", type=int, default=0,
                    help="minimum byte-identical single-output process file count for --gate")
    ap.add_argument("--expected-tool-failures", metavar="FILE", default=None,
                    help="the tools expected to fail on files: <tool>:<path> per line, '#' comments (see tool_failures.py)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.bin, args.smallbanks = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.bin, args.smallbanks))
    expected_fail = {}
    if args.expected_tool_failures:
        expected_fail, error = tool_failures.read(args.expected_tool_failures, [t for t, _ in TOOL_RC])
        if error:
            print(error)
            return 2

    shape_bin = os.path.join(args.bin, "pipeline_max_export_shape" + EXE)
    gltf_bin = os.path.join(args.bin, "pipeline_max_export_gltf" + EXE)
    import_bin = os.path.join(args.bin, "mesh_export" + EXE)
    ig_bin = os.path.join(args.bin, "pipeline_max_export_ig" + EXE)
    anim_bin = os.path.join(args.bin, "pipeline_max_export_anim" + EXE)
    zone_bin = os.path.join(args.bin, "pipeline_max_export_zone" + EXE)
    swt_bin = os.path.join(args.bin, "pipeline_max_export_swt" + EXE)
    pacs_bin = os.path.join(args.bin, "pipeline_max_export_pacs_prim" + EXE)
    veget_bin = os.path.join(args.bin, "pipeline_max_export_veget" + EXE)
    clod_bin = os.path.join(args.bin, "pipeline_max_export_clod" + EXE)
    cmb_bin = os.path.join(args.bin, "pipeline_max_export_cmb" + EXE)
    skel_bin = os.path.join(args.bin, "pipeline_max_export_skel" + EXE)
    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        return SKIP_CODE
    skip = corpus_folders.skip_missing_programs([shape_bin, gltf_bin, import_bin, ig_bin, anim_bin, zone_bin, swt_bin, pacs_bin,
                                                 veget_bin, clod_bin, cmb_bin, skel_bin])
    if skip:
        print(skip)
        return SKIP_CODE

    try:
        sets = corpus_sets(args.graphics, args.workspace, args.smallbanks, args.only)
    except corpus_folders.FolderError as e:
        print(e)
        return 2
    if sets.banks:
        print("smallbanks: %s" % ", ".join(sets.banks[e] for e in sorted(sets.banks)))
    corpus = sets.corpus
    ig_paths, anim_paths, zone_banks, swt_paths, pacs_paths = (
        sets.ig_paths, sets.anim_paths, sets.zone_banks, sets.swt_paths, sets.pacs_paths)
    veget_paths, clod_paths, cmb_paths, skel_paths = sets.veget_paths, sets.clod_paths, sets.cmb_paths, sets.skel_paths
    if args.only:
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[1]]
    if args.project:
        corpus = [c for c in corpus if args.project in c[0]]
    if not corpus:
        what = "source file of the export processes" + (" that --only and --project select" if args.only or args.project else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))

    # the per-file folders of the mismatching files are kept with --keep-diff, in a folder that is not removed then
    if args.keep_diff and args.out is None:
        args.out = os.path.join(tempfile.gettempdir(), "gltf_corpus_out.%d" % os.getpid())
    args.out = corpus_folders.run_folder(args.out, "gltf_corpus_out")

    def shapes_in(d):
        out = {}
        if os.path.isdir(d):
            for f in os.listdir(d):
                if f.endswith(".shape"):
                    out[f] = os.path.join(d, f)
        return out

    def skipclasses(text):
        out = collections.Counter()
        for line in (text or "").splitlines():
            if line.startswith("SKIPCLASS "):
                parts = line.split()
                out[parts[1]] += int(parts[2])
        return out

    frame = frame_option(args.file_time)

    def run_file(item):
        idx, (proj, path) = item
        res = {"proj": proj, "path": path}
        if not shape_corpus.is_ole(path):
            res["stub"] = True
            return res
        stem = os.path.splitext(os.path.basename(path))[0].lower()
        # the folder of the file's own, emptied first (--keep-diff leaves it, and a run that is ended): it holds what this run
        # wrote
        base = corpus_folders.fresh_folder(os.path.join(args.out, "%05d_%s" % (idx, stem)))
        d_dir = os.path.join(base, "direct")
        dc_dir = os.path.join(base, "direct_c")
        di_dir = os.path.join(base, "direct_ig")
        da_dir = os.path.join(base, "direct_anim")
        dz_dir = os.path.join(base, "direct_zone")
        dlm_dir = os.path.join(base, "direct_lm")
        g_dir = os.path.join(base, "gltf")
        v_dir = os.path.join(base, "via")
        vc_dir = os.path.join(base, "via_c")
        vi_dir = os.path.join(base, "via_ig")
        va_dir = os.path.join(base, "via_anim")
        vz_dir = os.path.join(base, "via_zone")
        for d in (d_dir, dc_dir, di_dir, da_dir, dz_dir, dlm_dir, g_dir, v_dir, vc_dir, vi_dir, va_dir, vz_dir):
            os.makedirs(d)

        # --lm-scene rides the main direct run (same run that produces the .shape set) — the
        # .lmscene differential's direct side comes for free.
        r = subprocess.run(shape_corpus.export_command(shape_bin, args.graphics, path, d_dir, dc_dir, scenedir=dlm_dir, frame=frame),
                           capture_output=True, text=True)
        res["direct_rc"] = r.returncode
        res["direct_skips"] = skipclasses(r.stdout)

        r = subprocess.run(gltf_command(gltf_bin, args.graphics, path, g_dir, zone_banks.get(path), args.file_time),
                           capture_output=True, text=True)
        res["gltf_rc"] = r.returncode
        res["gltf_skips"] = skipclasses(r.stdout)
        gltf_path = os.path.join(g_dir, stem + ".gltf")

        via_skips = collections.Counter()
        if os.path.isfile(gltf_path):
            r = subprocess.run([import_bin, "-d", v_dir, "--coarse-dst", vc_dir,
                                "--ig-dst", vi_dir, "--anim-dst", va_dir,
                                "--zone-dst", vz_dir, gltf_path],
                               capture_output=True, text=True)
            res["import_rc"] = r.returncode
            via_skips = skipclasses(r.stdout)
        else:
            res["import_rc"] = -1
        res["via_skips"] = via_skips

        direct = shapes_in(d_dir)
        direct_c = shapes_in(dc_dir)
        via = shapes_in(v_dir)
        via_c = shapes_in(vc_dir)

        # IG differential: the direct .ig set vs the glTF nel_igs blob re-emission. Run the
        # direct exporter for the ig-corpus files and for any file whose glTF carried igs, a ligo
        # brick by the flow of the ligo process (--ligo), as the converter carries it.
        def igs_in(d):
            out = {}
            if os.path.isdir(d):
                for f in os.listdir(d):
                    if f.endswith(".ig"):
                        out[f] = os.path.join(d, f)
            return out

        via_igs = igs_in(vi_dir)
        if path in ig_paths or via_igs:
            # (the converter carries the instance groups and the collision meshes of a brick as the ligo process builds
            # them, the flow the tools run with --ligo: that process names the instance groups in lower case, the ig
            # process of an ordinary scene as its nodes name them, and no ig process takes a brick)
            ig_process = ligo_ig_corpus if zone_corpus.is_ligo_brick(path) else ig_corpus
            r = subprocess.run(ig_process.export_command(ig_bin, args.graphics, path, di_dir, frame), capture_output=True, text=True)
            # exit 3 = nothing to export (not an error)
            res["ig_rc"] = 0 if r.returncode in (0, 3) else r.returncode
        direct_igs = igs_in(di_dir)

        # Anim differential: direct .anim vs the glTF nel_anim blob re-emission. Run the direct
        # exporter for the anim-corpus files and for any file whose glTF carried an anim.
        def anims_in(d):
            out = {}
            if os.path.isdir(d):
                for f in os.listdir(d):
                    if f.endswith(".anim"):
                        out[f] = os.path.join(d, f)
            return out

        via_anims = anims_in(va_dir)
        if path in anim_paths or via_anims:
            r = subprocess.run(anim_corpus.export_command(anim_bin, path, os.path.join(da_dir, stem + ".anim")),
                               capture_output=True, text=True, timeout=300)
            # exit 3 = nothing to export (not an error)
            res["anim_rc"] = 0 if r.returncode in (0, 3) else r.returncode
        direct_anims = anims_in(da_dir)

        # Zone differential: direct --ligo output tree vs the glTF nel_zones blob re-emission,
        # relative paths (zones/*.zone + zoneligos/*.ligozone) compared byte-wise. A file the
        # direct tool refuses, whole or in part (authoring errors, e.g. duplicate NelPatchMesh),
        # fails the run of the zone tool, which writes the bricks it builds, and the converter's,
        # which carries those: both are failures of the file, listed in the expected-failure list.
        def zones_in(d):
            out = {}
            for sub in ("zones", "zoneligos"):
                sd = os.path.join(d, sub)
                if os.path.isdir(sd):
                    for f in os.listdir(sd):
                        out[sub + "/" + f] = os.path.join(sd, f)
            return out

        # Single-output differentials: direct .swt/.pacs_prim vs the blob re-emission (the via
        # reader writes them into the main -d dir). Like igs/anims, a via-missing one is a
        # defect — the writer embeds whatever the shared flow produces.
        singles = []  # (label, direct file, via file)
        via_swt = os.path.join(v_dir, stem + ".swt")
        if path in swt_paths or os.path.isfile(via_swt):
            dpath = os.path.join(base, "direct_swt_" + stem + ".swt")
            r = subprocess.run(swt_corpus.export_command(swt_bin, path, dpath), capture_output=True, text=True, timeout=300)
            res["swt_rc"] = 0 if r.returncode in (0, 3) else r.returncode
            singles.append(("swt", dpath if os.path.isfile(dpath) else None,
                            via_swt if os.path.isfile(via_swt) else None))
        via_pacs = os.path.join(v_dir, stem + ".pacs_prim")
        if path in pacs_paths or os.path.isfile(via_pacs):
            dpath = os.path.join(base, "direct_pacs_" + stem + ".pacs_prim")
            r = subprocess.run(pacs_prim_corpus.export_command(pacs_bin, path, dpath, frame), capture_output=True, text=True, timeout=300)
            res["pacs_rc"] = 0 if r.returncode in (0, 3) else r.returncode
            singles.append(("pacs_prim", dpath if os.path.isfile(dpath) else None,
                            via_pacs if os.path.isfile(via_pacs) else None))
        via_skel = os.path.join(v_dir, stem + ".skel")
        if path in skel_paths or os.path.isfile(via_skel):
            dpath = os.path.join(base, "direct_skel_" + stem + ".skel")
            r = subprocess.run(skel_corpus.export_command(skel_bin, path, dpath, frame), capture_output=True, text=True, timeout=300)
            # exit 3 = no Bip01 (nothing to export), symmetric with the writer's rc-3 skip
            res["skel_rc"] = 0 if r.returncode in (0, 3) else r.returncode
            singles.append(("skel", dpath if os.path.isfile(dpath) else None,
                            via_skel if os.path.isfile(via_skel) else None))
        # Lightmap scene graph (.lmscene): direct --lm-scene output vs the nel_lmscene blob
        # re-emission. Direct side already produced by the main shape run above.
        d_lm = os.path.join(dlm_dir, stem + ".lmscene")
        via_lm = os.path.join(v_dir, stem + ".lmscene")
        if os.path.isfile(d_lm) or os.path.isfile(via_lm):
            singles.append(("lmscene", d_lm if os.path.isfile(d_lm) else None,
                            via_lm if os.path.isfile(via_lm) else None))

        # Veget differential: direct per-node .veget files vs the nel_vegets blob re-emission
        # (the via reader writes them into the main -d dir).
        def vegets_in(d):
            out = {}
            if os.path.isdir(d):
                for f in os.listdir(d):
                    if f.endswith(".veget"):
                        out[f] = os.path.join(d, f)
            return out

        via_vegets = vegets_in(v_dir)
        direct_vegets = {}
        if path in veget_paths or via_vegets:
            dvg_dir = os.path.join(base, "direct_veget")
            os.makedirs(dvg_dir, exist_ok=True)
            r = subprocess.run(veget_corpus.export_command(veget_bin, args.graphics, path, dvg_dir, frame),
                               capture_output=True, text=True, timeout=300)
            res["veget_rc"] = r.returncode
            direct_vegets = vegets_in(dvg_dir)

        # Clod differential: direct per-node .clod files vs the nel_clods blob re-emission.
        def clods_in(d):
            out = {}
            if os.path.isdir(d):
                for f in os.listdir(d):
                    if f.endswith(".clod"):
                        out[f] = os.path.join(d, f)
            return out

        via_clods = clods_in(v_dir)
        direct_clods = {}
        if path in clod_paths or via_clods:
            dcl_dir = os.path.join(base, "direct_clod")
            os.makedirs(dcl_dir, exist_ok=True)
            r = subprocess.run(clod_corpus.export_command(clod_bin, args.graphics, path, dcl_dir, frame),
                               capture_output=True, text=True, timeout=300)
            res["clod_rc"] = r.returncode
            direct_clods = clods_in(dcl_dir)

        # Cmb differential: direct per-igname .cmb files vs the nel_cmbs blob re-emission.
        # Ligo brick sources run the tool with --ligo (the name protocol the converter follows: zone_corpus.is_ligo_brick).
        def cmbs_in(d):
            out = {}
            if os.path.isdir(d):
                for f in os.listdir(d):
                    if f.endswith(".cmb"):
                        out[f] = os.path.join(d, f)
            return out

        via_cmbs = cmbs_in(v_dir)
        direct_cmbs = {}
        if path in cmb_paths or path in zone_banks or via_cmbs:
            dcm_dir = os.path.join(base, "direct_cmb")
            os.makedirs(dcm_dir, exist_ok=True)
            r = subprocess.run(cmb_corpus.export_command(cmb_bin, args.graphics, path, dcm_dir, zone_corpus.is_ligo_brick(path), frame),
                               capture_output=True, text=True, timeout=300)
            res["cmb_rc"] = 0 if r.returncode in (0, 3) else r.returncode
            direct_cmbs = cmbs_in(dcm_dir)

        via_zones = zones_in(vz_dir)
        if path in zone_banks:
            r = subprocess.run(zone_corpus.export_command(zone_bin, path, dz_dir, zone_banks[path], frame),
                               capture_output=True, text=True, timeout=300)
            if r.returncode != 0:
                res["zone_rc"] = r.returncode
        direct_zones = zones_in(dz_dir)

        ident = 0
        floateq = []
        diff = []
        direct_only = []
        via_only = []
        mismatch = False
        for (dmap, vmap) in ((direct, via), (direct_c, via_c)):
            for name, dpath in sorted(dmap.items()):
                vpath = vmap.get(name)
                if not vpath:
                    direct_only.append(name)
                    mismatch = True
                    continue
                a = open(dpath, "rb").read()
                b = open(vpath, "rb").read()
                if a == b:
                    ident += 1
                    continue
                mismatch = True
                r = subprocess.run([shape_bin, "--compare", dpath, vpath],
                                   capture_output=True, text=True)
                summary = ""
                for line in r.stdout.splitlines():
                    ls = line.strip()
                    if ("differ" in ls or "vs" in ls) and len(summary) < 200:
                        summary += "|" + ls[:60]
                (floateq if r.returncode == 0 else diff).append(name + summary)
            for name in sorted(vmap):
                if name not in dmap:
                    via_only.append(name)
                    mismatch = True
        ig_ident = 0
        for name, dpath in sorted(direct_igs.items()):
            vpath = via_igs.get(name)
            if not vpath:
                # unlike shapes there is no staged-coverage class for igs — the writer embeds
                # every ig the direct route builds, so a missing one is a defect
                diff.append("ig-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                ig_ident += 1
            else:
                mismatch = True
                diff.append("ig:" + name)
        for name in sorted(via_igs):
            if name not in direct_igs:
                via_only.append("ig:" + name)
                mismatch = True
        anim_ident = 0
        for name, dpath in sorted(direct_anims.items()):
            vpath = via_anims.get(name)
            if not vpath:
                # like igs, the writer embeds the anim the direct route builds — a missing one
                # is a defect, not staged coverage
                diff.append("anim-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                anim_ident += 1
            else:
                mismatch = True
                diff.append("anim:" + name)
        for name in sorted(via_anims):
            if name not in direct_anims:
                via_only.append("anim:" + name)
                mismatch = True
        zone_ident = 0
        for name, dpath in sorted(direct_zones.items()):
            vpath = via_zones.get(name)
            if not vpath:
                diff.append("zone-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                zone_ident += 1
            else:
                mismatch = True
                diff.append("zone:" + name)
        for name in sorted(via_zones):
            if name not in direct_zones:
                via_only.append("zone:" + name)
                mismatch = True
        single_ident = 0
        for name, dpath in sorted(direct_cmbs.items()):
            vpath = via_cmbs.get(name)
            if not vpath:
                diff.append("cmb-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                single_ident += 1
            else:
                mismatch = True
                diff.append("cmb:" + name)
        for name in sorted(via_cmbs):
            if name not in direct_cmbs:
                via_only.append("cmb:" + name)
                mismatch = True
        for name, dpath in sorted(direct_clods.items()):
            vpath = via_clods.get(name)
            if not vpath:
                diff.append("clod-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                single_ident += 1
            else:
                mismatch = True
                diff.append("clod:" + name)
        for name in sorted(via_clods):
            if name not in direct_clods:
                via_only.append("clod:" + name)
                mismatch = True
        for name, dpath in sorted(direct_vegets.items()):
            vpath = via_vegets.get(name)
            if not vpath:
                diff.append("veget-missing:" + name)
                mismatch = True
                continue
            if open(dpath, "rb").read() == open(vpath, "rb").read():
                single_ident += 1
            else:
                mismatch = True
                diff.append("veget:" + name)
        for name in sorted(via_vegets):
            if name not in direct_vegets:
                via_only.append("veget:" + name)
                mismatch = True
        for (label, dpath, vpath) in singles:
            if dpath and not vpath:
                diff.append(label + "-missing")
                mismatch = True
            elif vpath and not dpath:
                via_only.append(label)
                mismatch = True
            elif dpath and vpath:
                if open(dpath, "rb").read() == open(vpath, "rb").read():
                    single_ident += 1
                else:
                    mismatch = True
                    diff.append(label + ":differs")

        res["ident"] = ident
        res["single_ident"] = single_ident
        res["ig_ident"] = ig_ident
        res["anim_ident"] = anim_ident
        res["zone_ident"] = zone_ident
        res["floateq"] = floateq
        res["diff"] = diff
        res["direct_only"] = direct_only
        res["via_only"] = via_only

        if mismatch and args.keep_diff:
            res["kept"] = base
        else:
            shutil.rmtree(base, ignore_errors=True)
        return res

    from concurrent.futures import ThreadPoolExecutor
    results = []
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for res in ex.map(run_file, enumerate(corpus)):
            results.append(res)

    stubs = 0
    ident = 0
    ig_ident = 0
    anim_ident = 0
    zone_ident = 0
    single_ident = 0
    floateq = []
    diffs = []
    via_only = []
    direct_only = []
    tool_fail = []
    tool_fail_expected = []
    skip_direct = collections.Counter()
    skip_via = collections.Counter()
    for res in results:
        if res.get("stub"):
            stubs += 1
            continue
        failed = set(t for t, k in TOOL_RC if res.get(k, 0) != 0)
        expected = expected_fail.get(os.path.relpath(res["path"], args.graphics).replace("\\", "/").lower(), {})
        if failed or expected:
            line = ("%s (rc d=%s g=%s i=%s ig=%s a=%s z=%s s=%s p=%s v=%s c=%s m=%s)"
                    % (res["path"], res.get("direct_rc"), res.get("gltf_rc"),
                       res.get("import_rc"), res.get("ig_rc", 0), res.get("anim_rc", 0),
                       res.get("zone_rc", 0), res.get("swt_rc", 0), res.get("pacs_rc", 0),
                       res.get("veget_rc", 0), res.get("clod_rc", 0), res.get("cmb_rc", 0)))
            verdict = tool_failures.verdict(failed, expected)
            if verdict == "expected":
                tool_fail_expected.append(line)
            elif verdict == "unexpected":
                tool_fail.append(line + (" (expected to fail: %s)" % ", ".join(sorted(expected)) if expected else ""))
            elif verdict == "did not":
                tool_fail.append(line + " (expected to fail, did not: %s)"
                                 % ", ".join(sorted(t for t, optional in expected.items() if not optional and t not in failed)))
        ident += res.get("ident", 0)
        ig_ident += res.get("ig_ident", 0)
        anim_ident += res.get("anim_ident", 0)
        zone_ident += res.get("zone_ident", 0)
        single_ident += res.get("single_ident", 0)
        for n in res.get("floateq", []):
            floateq.append("%s:%s" % (res["proj"], n))
        for n in res.get("diff", []):
            diffs.append("%s:%s" % (res["proj"], n))
        for n in res.get("via_only", []):
            via_only.append("%s:%s:%s" % (res["proj"], os.path.basename(res["path"]), n))
        for n in res.get("direct_only", []):
            direct_only.append("%s:%s:%s" % (res["proj"], os.path.basename(res["path"]), n))
        skip_direct.update(res.get("direct_skips", {}))
        skip_via.update(res.get("gltf_skips", {}))
        skip_via.update(res.get("via_skips", {}))
        if res.get("kept"):
            print("KEPT %s" % res["kept"])

    print()
    print("GLTF DIFFERENTIAL: %d files (%d stubs); co-produced: %d byte-identical shapes + "
          "%d byte-identical igs + %d byte-identical anims + %d byte-identical zone files + "
          "%d byte-identical process files, %d float-eq, %d diff; "
          "%d direct-only, %d via-only"
          % (len(results), stubs, ident, ig_ident, anim_ident, zone_ident, single_ident,
             len(floateq), len(diffs), len(direct_only), len(via_only)))
    if skip_direct:
        print("    direct skip classes: %s" % ", ".join("%s=%d" % kv for kv in skip_direct.most_common()))
    if skip_via:
        print("    via skip classes: %s" % ", ".join("%s=%d" % kv for kv in skip_via.most_common()))
    for s in floateq[:20]:
        print("    FLOATEQ %s" % s)
    for s in diffs[:20]:
        print("    DIFF %s" % s)
    for s in direct_only[:20]:
        print("    DIRECT-ONLY %s" % s)
    for s in via_only[:20]:
        print("    VIA-ONLY %s" % s)
    for s in tool_fail[:10]:
        print("    TOOL FAIL %s" % s)
    for s in tool_fail_expected:
        print("    TOOL FAIL EXPECTED %s" % s)

    fails = len(tool_fail)
    if args.gate:
        # The glTF hop must be lossless: every co-produced shape byte-identical. Float-noise
        # against our own direct output is an encoding leak, not tolerance material.
        fails += len(diffs) + len(floateq) + len(direct_only) + len(via_only)
        # an output both routes lose leaves nothing to compare: the count of each kind has a floor
        for what, count, floor in (("shapes", ident, args.min_identical), ("instance groups", ig_ident, args.min_igs),
                                   ("animations", anim_ident, args.min_anims), ("zone files", zone_ident, args.min_zones),
                                   ("process files", single_ident, args.min_singles)):
            line = references.below_floor("%s byte-identical by both routes" % what, count, floor)
            if line:
                print("    " + line)
                fails += 1
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
