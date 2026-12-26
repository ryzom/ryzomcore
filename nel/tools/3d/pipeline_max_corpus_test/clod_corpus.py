#!/usr/bin/env python3
"""Corpus driver for the clodbank .max -> .clod pipeline (build_gamedata processes/clodbank's
NelExportLodCharacter path).

Enumerates every .max under the workspace ClodSourceDirectories:
  - common/fauna:     stuff/lod_actors/lod_fauna
  - common/characters: stuff/lod_actors/lod_characters

and runs:

  T1  structural roundtrip:  pipeline_max_corpus_test, no --parse.
  T2  parse/build roundtrip: pipeline_max_corpus_test --parse.
  T3  .clod export:          pipeline_max_export_clod, field-compare against
        ~/pipeline_export/common/{fauna,characters}/clod_export/<node>.clod.

A file whose export is expected to fail (a character LOD without skinning, which the reference plugin
refuses as well) is named by a clod entry of --expected-tool-failures (the list and its format are those of
tool_failures.py); a failure of another file, or of a listed file without '?' that does not happen, fails
--gate-t3.

A character LOD of one name that several files of a project write is an asset error, printed with all its writers
(same_name.py, against the list same_name_outputs.txt); each file's copy is compared.

Landing (2026-07-10, §10z-clod): last MISSING format on the pipeline_max surface.
PHYSIQUESKIN shared + weight-exact since §10z-treize; path is CMeshMRM NLods=1/Divisor=1
→ CLodCharacterShapeBuild serial.

Audit round (same day, §10z-clod-bis): 105/105 refs produced, 0 export failures, 99
field-exact (2 of them mapext-UV-masked — the reference of a Map-Extender node was exported
with the plugin missing, so its UV channel is not a valid oracle; see the MAPEXT tag handling
below) + 6 residual. The 6 are the shape-shared Max-closed-source accumulation tails
(kitinega x2 / warlord MRM VB-dedup twin splits, vampignon x2 multi-smooth merge, 1
chaotic-sign cancellation vert on sagass_selle), all codegen-stable under VS2008/x87.
"""

import argparse, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import tool_failures  # the list of the tools expected to fail on files
import corpus_folders  # the folders: the reference (required), the defaults, the outputs of the run
import workspace  # the source folders of the export processes, as the workspace gives them
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the kinds of output whose writers this script holds against the list of same_name.py
SAME_NAME_KINDS = ("clod",)

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"



def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


# the sources of the process, as workspace.py takes them
SOURCES = (("ClodSourceDirectories", "clodbank"),)


def enumerate_corpus(graphics_dir, workspace_dir):
    """[(label, reference folder, path)] of the ClodSourceDirectories of the projects that run the clodbank process
    (common/characters, common/fauna), in workspace order: the label is the name of the project in common/, the reference
    folder <project>/clod_export."""
    return [(project.split("/")[-1], project + "/clod_export", path)
            for project, d, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0])
            for path in workspace.max_files(full)]


def reference_folders(workspace_dir):
    """The reference folders of the projects that run the clodbank process (<project>/clod_export)."""
    return [project + "/clod_export" for project, ns, pns in workspace.projects(workspace_dir, "clodbank")]


def _maxdiff(a, b):
    return max(abs(x - y) for x, y in zip(a, b))


def parse_clod(path):
    """Parse CLodCharacterShapeBuild serial (NEL_CLODBULD v1)."""
    data = open(path, "rb").read()
    if data[:12] != b"NEL_CLODBULD":
        raise ValueError("bad magic %r" % data[:12])
    off = 13  # magic + 1-byte serialVersion
    nverts, = struct.unpack_from("<I", data, off); off += 4
    verts = [struct.unpack_from("<fff", data, off + i * 12) for i in range(nverts)]
    off += nverts * 12
    nsk, = struct.unpack_from("<I", data, off); off += 4
    skins = []
    for _ in range(nsk):
        pairs = []
        for _j in range(4):
            mid, = struct.unpack_from("<I", data, off); off += 4
            w, = struct.unpack_from("<f", data, off); off += 4
            pairs.append((mid, w))
        skins.append(pairs)

    def rstr():
        nonlocal off
        ln, = struct.unpack_from("<i", data, off); off += 4
        s = data[off:off + ln].decode("latin1"); off += ln
        return s

    nb, = struct.unpack_from("<I", data, off); off += 4
    bones = [rstr() for _ in range(nb)]
    ntri, = struct.unpack_from("<I", data, off); off += 4
    tris = list(struct.unpack_from("<%dI" % ntri, data, off)); off += ntri * 4
    nuv, = struct.unpack_from("<I", data, off); off += 4
    uvs = [struct.unpack_from("<ff", data, off + i * 8) for i in range(nuv)]
    off += nuv * 8
    nn, = struct.unpack_from("<I", data, off); off += 4
    norms = [struct.unpack_from("<fff", data, off + i * 12) for i in range(nn)]
    off += nn * 12
    w, h = struct.unpack_from("<II", data, off); off += 8
    ntex, = struct.unpack_from("<I", data, off); off += 4
    # TextureInfo is float-heavy; field compare covers geometry/skin; tex is checked for size.
    return dict(verts=verts, skins=skins, bones=bones, tris=tris, uvs=uvs, norms=norms,
                w=w, h=h, ntex=ntex, size=len(data))


def compare_clod(out_path, ref_path, pos_eps=1e-5, nrm_eps=1e-3, uv_eps=1e-5, skin_w_eps=1e-4,
                 uv_mask=False):
    """Return (verdict, detail). Verdicts: IDENTICAL, FLOATEQ, DIFF.

    uv_mask: Map-Extender-tagged node — the reference was exported with the plugin missing
    (pass-through base map channel) while we apply the recovered cache, so UV values are not
    comparable (ours are the correct ones; design doc §9 / §10z-quatorze policy)."""
    a = open(out_path, "rb").read()
    b = open(ref_path, "rb").read()
    if a == b:
        return "IDENTICAL", ""
    try:
        A, B = parse_clod(out_path), parse_clod(ref_path)
    except Exception as e:
        return "DIFF", "parse:%s" % e

    issues = []
    if A["bones"] != B["bones"]:
        only_a = set(A["bones"]) - set(B["bones"])
        only_b = set(B["bones"]) - set(A["bones"])
        issues.append("bones(%d vs %d onlyA=%s onlyB=%s)"
                      % (len(A["bones"]), len(B["bones"]),
                         sorted(only_a)[:3], sorted(only_b)[:3]))
    if len(A["verts"]) != len(B["verts"]):
        issues.append("nverts(%d vs %d)" % (len(A["verts"]), len(B["verts"])))
    if A["tris"] != B["tris"]:
        if len(A["tris"]) != len(B["tris"]):
            issues.append("nidx(%d vs %d)" % (len(A["tris"]), len(B["tris"])))
        else:
            d = sum(1 for x, y in zip(A["tris"], B["tris"]) if x != y)
            issues.append("tri_idx(%d)" % d)

    if len(A["verts"]) == len(B["verts"]) and A["verts"]:
        pd = max(_maxdiff(x, y) for x, y in zip(A["verts"], B["verts"]))
        if pd > pos_eps:
            issues.append("pos_max=%.3g" % pd)
        if A["norms"] and B["norms"] and len(A["norms"]) == len(B["norms"]):
            nd = max(_maxdiff(x, y) for x, y in zip(A["norms"], B["norms"]))
            if nd > nrm_eps:
                issues.append("nrm_max=%.3g" % nd)
        if not uv_mask and A["uvs"] and B["uvs"] and len(A["uvs"]) == len(B["uvs"]):
            ud = max(_maxdiff(x, y) for x, y in zip(A["uvs"], B["uvs"]))
            if ud > uv_eps:
                issues.append("uv_max=%.3g" % ud)
        if A["skins"] and B["skins"] and len(A["skins"]) == len(B["skins"]):
            idd = 0
            wmx = 0.0
            for sa, sb in zip(A["skins"], B["skins"]):
                for j in range(4):
                    if sa[j][0] != sb[j][0]:
                        idd += 1
                    wmx = max(wmx, abs(sa[j][1] - sb[j][1]))
            if idd:
                issues.append("skin_ids=%d" % idd)
            if wmx > skin_w_eps:
                issues.append("skin_w=%.3g" % wmx)

    if issues:
        return "DIFF", ";".join(issues)
    return "FLOATEQ", "size %d vs %d" % (A["size"], B["size"])


def export_command(export_bin, graphics, path, outdir):
    """The command line of the T3 export of a file into outdir, as this gate and delta_run.py run it."""
    return [export_bin, "--frame", "0", "--db", graphics, path, outdir]


def export_folder(out, label, index):
    """The folder the T3 export of the file of the given index of the corpus writes into: one of the file's own under the
    folder of its project, so that what it holds is what that file wrote, whatever runs beside it."""
    return os.path.join(out, label, "f%d" % index)


def find_ref(ref_dir, basename):
    direct = os.path.join(ref_dir, basename)
    if os.path.isfile(direct):
        return direct
    if not os.path.isdir(ref_dir):
        return None
    low = basename.lower()
    for f in os.listdir(ref_dir):
        if f.lower() == low:
            return os.path.join(ref_dir, f)
    return None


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
    ap.add_argument("--gate-t3", action="store_true")
    ap.add_argument("--min-floateq", type=int, default=0,
                    help="gate: minimum IDENTICAL+FLOATEQ count")
    ap.add_argument("--max-diff", type=int, default=1000000,
                    help="gate: maximum hard DIFF count")
    ap.add_argument("--max-export-fail", type=int, default=0,
                    help="gate: maximum export failures of files the list does not name")
    ap.add_argument("--expected-tool-failures", metavar="FILE", default=None,
                    help="the files expected to fail: the clod entries of the list of tool_failures.py")
    ap.add_argument("--max-not-produced", type=int, default=0)
    ap.add_argument("--only", default=None)
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("-v", "--verbose", action="store_true")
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

    expected_fail = {}
    if args.expected_tool_failures:
        expected_fail, error = tool_failures.read(args.expected_tool_failures)
        if error:
            print(error)
            return 2

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_clod" + EXE)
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
        corpus = [c for c in corpus if args.only.replace("/", os.sep) in c[2]]
    if not corpus:
        what = "character LOD source (stuff/lod_actors)" + (" that --only selects" if args.only else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE

    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))

    t1_pass = t1_fail = t2_pass = t2_fail = stubs = 0
    export_fail = []
    expected_export_fail = []
    export_not_failed = []
    args.out = corpus_folders.run_folder(args.out, "clod_corpus_out")

    def run_file(indexed):
        index, (label, ref_rel, path) = indexed
        res = {"label": label, "ref_rel": ref_rel, "path": path}
        if not is_ole(path):
            res["stub"] = True
            return res
        if args.t1:
            res["t1"] = round_trip.run(corpus_bin, path, False, tempfile.gettempdir()).passed
        if args.t2:
            res["t2"] = round_trip.run(corpus_bin, path, True, tempfile.gettempdir()).passed
        if args.t3:
            # the folder of the file's own (export_folder), emptied first: it holds what this export wrote
            outdir = corpus_folders.fresh_folder(export_folder(args.out, label, index))
            cmd = export_command(export_bin, args.graphics, path, outdir)
            if args.verbose:
                cmd.insert(1, "-v")
            r = subprocess.run(cmd, capture_output=True, text=True)
            res["t3rc"] = r.returncode
            res["t3out"] = r.stdout
            res["t3err"] = r.stderr
            res["t3new"] = [os.path.join(outdir, f) for f in os.listdir(outdir)
                            if f.endswith(".clod")]
        return res

    results = []
    with ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for res in ex.map(run_file, enumerate(corpus)):
            results.append(res)

    identical = floateq = hard_diff = us_only = mapext_masked = 0
    ref_missing = 0
    diff_samples = []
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
            listed = expected_fail.get(os.path.relpath(res["path"], args.graphics).replace("\\", "/").lower(), {}).get("clod")
            if res.get("t3rc") != 0:
                if listed is not None:
                    expected_export_fail.append(res["path"])
                else:
                    export_fail.append(res["path"])
                print("T3 EXPORT FAIL%s %s" % (" EXPECTED" if listed is not None else "", res["path"]))
                sys.stdout.write((res.get("t3err") or "")[-800:])
                print()
            elif listed is False:
                export_not_failed.append(res["path"])
                print("T3 EXPORT DID NOT FAIL (listed without '?') %s" % res["path"])
            # Map-Extender-tagged nodes (exporter MAPEXT lines): reference UVs are the
            # plugin-missing pass-through, not comparable — UV compare masked.
            mapext_nodes = set()
            for line in (res.get("t3out") or "").splitlines():
                if line.startswith("MAPEXT "):
                    mapext_nodes.add(line[7:].strip().lower())
            for outp in res.get("t3new") or []:
                bn = os.path.basename(outp)
                uv_mask = os.path.splitext(bn)[0].lower() in mapext_nodes
                ref = find_ref(os.path.join(args.ref, res["ref_rel"]), bn)
                if not ref:
                    us_only += 1
                    if len(diff_samples) < 25:
                        diff_samples.append("US_ONLY %s" % bn)
                    continue
                verdict, detail = compare_clod(outp, ref, uv_mask=uv_mask)
                if uv_mask and verdict != "DIFF":
                    mapext_masked += 1
                if verdict == "IDENTICAL":
                    identical += 1
                elif verdict == "FLOATEQ":
                    floateq += 1
                    if args.verbose and len(diff_samples) < 10:
                        diff_samples.append("FLOATEQ %s %s%s" % (bn, detail,
                                            " [mapext-uvmask]" if uv_mask else ""))
                else:
                    hard_diff += 1
                    if len(diff_samples) < 30:
                        diff_samples.append("DIFF %s: %s%s" % (bn, detail,
                                            " [mapext-uvmask]" if uv_mask else ""))

    if args.t3:
        exported_names = set()
        for res in results:
            for p in res.get("t3new") or []:
                exported_names.add(os.path.basename(p).lower())
        for ref_rel in reference_folders(args.workspace):
            refdir = os.path.join(args.ref, ref_rel)
            if not os.path.isdir(refdir):
                continue
            for f in os.listdir(refdir):
                if f.endswith(".clod") and f.lower() not in exported_names:
                    ref_missing += 1
                    if len(diff_samples) < 40:
                        diff_samples.append("NOT_PRODUCED %s/%s" % (ref_rel, f))

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail; %d stubs"
              % (t1_pass, t1_fail, t2_pass, t2_fail, stubs))
    if args.t3:
        total = identical + floateq + hard_diff + us_only
        print("T3: %d exported: %d byte-identical, %d float-eq, %d hard-diff, "
              "%d without reference; %d references not produced; %d mapext-uvmasked"
              % (total, identical, floateq, hard_diff, us_only, ref_missing, mapext_masked))
        print("    export failures: %d (and %d expected, %d expected that did not happen)"
              % (len(export_fail), len(expected_export_fail), len(export_not_failed)))
        for s in diff_samples:
            print("    %s" % s)

    fails = t1_fail + t2_fail
    if args.t3:
        # the character LODs of one name several files of a project write: asset errors, held against the list
        written = [("clod", "common/" + res["label"], os.path.basename(p), same_name.source_name(res["path"], args.graphics))
                   for res in results for p in sorted(res.get("t3new") or [])]
        fails += same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.only)
    if args.gate_t3:
        fails += max(0, len(export_fail) - args.max_export_fail) + len(export_not_failed)
        fails += max(0, ref_missing - args.max_not_produced)
        if identical + floateq < args.min_floateq:
            fails += 1
            print("GATE: identical+floateq %d < min %d"
                  % (identical + floateq, args.min_floateq))
        fails += max(0, hard_diff - args.max_diff)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
