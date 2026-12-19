#!/usr/bin/env python3
"""Corpus driver for the .max -> .cmb collision-mesh pipeline (build_gamedata processes/rbank's
direct cmb_export.ms path, and the ligo process's own exportCollisionsFromZone call).

Two GATED tiers, both driven by the single pipeline_max_export_cmb tool — the ligo tier is a
real Max export step (`nel_ligo_export.ms` calls `NelExportCollision` per brick exactly like it
calls `NelExportInstanceGroup` for `.ig`), landing brick-level `.cmb` files in
`LigoEcosystemCmbExportDirectory` that `land_exporter` then uses as `RefCMBDir` to build the
placed-instance `.cmb` set `rbank`'s "Build rbank indoor" step consumes for `.rbank`/`.gr`/`.lr`.
So the ligo tier is exactly as load-bearing as the standalone one, and the gate treats it that
way — same soft-gating convention as `ligo_ig_corpus.py` (a `LIGO_DIFF_BUDGET` that fails only
on regression past the observed count; tighten as diffs close).

  direct  RBankCmbSourceDirectories (== ShapeSourceDirectories) under continents/indoors/
          directories.py: the 16 construction .max files, one .cmb per distinct ig name inside,
          compared against ~/pipeline_export/continents/indoors/rbank_cmb_export/<name>.cmb.
          --gate-t3: T1/T2 must be clean; T3 diffs and export failures beyond DIRECT_DIFF_BUDGET
          fail.

  ligo    the same zonematerial-*/zonespecial-*/zonetransition-* brick corpus as
          ligo_ig_corpus.py/zone_corpus.py (landscape/ligo/<eco>/max), run through
          pipeline_max_export_cmb --ligo, compared against
          ~/pipeline_export/ecosystems/<eco>/ligo_es/cmb/<igname>.cmb. --gate-t3: T3 diffs
          beyond LIGO_DIFF_BUDGET fail; regressions past that budget block the gate the same
          way ligo_ig_corpus.py does. Tighten the budget as diffs close.

A collision mesh of one name that several files of a project write (several bricks of an ecosystem in the ligo tier) is
an asset error, printed with all its writers (same_name.py, against the list same_name_outputs.txt).
"""

import argparse, math, os, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the reference folder, required
import same_name  # the outputs of one name several files of a project write

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

ECOSYSTEMS = ["desert", "jungle", "lacustre", "primes_racines"]
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

DIRECT_SOURCES = [
    ("fyros", "fy_cn_appart_joueur", "fy_appart_joueur.max"),
    ("fyros", "fy_cn_hall_conseil", "fy_hall_conseil.max"),
    ("fyros", "fy_cn_hall_reunion_vitrine", "fy_hall_reunion.max"),
    ("fyros", "fy_cn_salle_npc", "fy_cn_salle_npc.max"),
    ("matis", "appart_joueur", "ma_appart_joueur.max"),
    ("matis", "hall_du_conseil", "ma_hall_conseil.max"),
    ("matis", "hall_vitrine_hall_reunion", "ma_hall_vitrine_hall_reunion.max"),
    ("matis", "salle_npc", "ma_salle_npc.max"),
    ("tryker", "hall_conseil", "tr_hall_conseil.max"),
    ("tryker", "hall_vitrine_reunion", "tr_hall_vitrine_reunion.max"),
    ("tryker", "piece_npc", "tr_piece_npc.max"),
    ("tryker", "tr_appart", "tr_appart.max"),
    ("zorai", "appart_joueur", "zo_bt_appart.max"),
    ("zorai", "hall_conseil", "zo_bt_hall_conseil.max"),
    ("zorai", "hall_reunion_vitrine", "zo_bt_hall_reunion_vitrine.max"),
    ("zorai", "salle_npc", "zo_bt_piece_npc.max"),
]

# Known-open T3 diffs — regressions past these budgets fail --gate-t3; dropping below is welcome
# (tighten the budget when it does — track budget-vs-actual in the same doc section that landed
# each fix).
#
# Direct tier (16 files, 16 igs): every file byte-identical to the reference of 2026-12-14.
DIRECT_DIFF_BUDGET = 0

# Ligo tier (1201 bricks, 221 collision meshes compared with the reference of 2026-12-14), the files that differ and the
# bricks that fail: the collision meshes FY_CN_caravanserail_A_brandon and zo_mairie_village_a, whose spline has a closed
# curve inside another (the modelling program caps it as a hole of the curve around it, which is not built), and the
# bricks zonematerial-foret-18_village_a and zonematerial-foret-mz_ilot_butte_new, whose collision nodes that are Boolean
# compound objects are not built: in 18_village_a four nodes named ma_annexe_col_int, in mz_ilot_butte_new four of that
# name and ma_annexe_col_int01 to ma_annexe_col_int04. The other collision meshes those two bricks write are compared;
# those that differ are the groups of those nodes, written without them: of 18_village_a the four ma_annexe_ext*, of
# mz_ilot_butte_new the eight ma_annexe_centre_village_* (2026-12-19: 207 byte-identical, 14 differ, 2 bricks that fail).
# Regressions past this fail --gate-t3 the same way ligo_ig_corpus.py's DIFF_BUDGET does.
LIGO_DIFF_BUDGET = 16

# float32 position tolerance for the direct tier's "close" classification (x87-vs-SSE /
# operation-order noise — same POS_EPS-style tier already established for ig/zone/shape).
def pos_eps(mag):
    return max(1e-5, 3e-7 * mag)


def parse_cmb(path):
    d = open(path, "rb").read()
    o = 0
    (nv,) = struct.unpack_from("<I", d, o); o += 4
    verts = []
    for _ in range(nv):
        v = struct.unpack_from("<fff", d, o); o += 12
        verts.append(v)
    (nf,) = struct.unpack_from("<I", d, o); o += 4
    faces = []
    for _ in range(nf):
        v0, v1, v2 = struct.unpack_from("<III", d, o); o += 12
        vis = d[o:o + 3]; o += 3
        surf, mat = struct.unpack_from("<ii", d, o); o += 8
        faces.append((v0, v1, v2, vis, surf, mat))
    return verts, faces


def cmp_close(a_path, b_path):
    """True (exact-or-tolerance) / False (real diff) / None (structural mismatch, can't compare)."""
    a = open(a_path, "rb").read()
    b = open(b_path, "rb").read()
    if a == b:
        return True
    try:
        av, af = parse_cmb(a_path)
        bv, bf = parse_cmb(b_path)
    except (struct.error, AssertionError):
        return None
    if len(av) != len(bv) or af != bf:
        return None
    for x, y in zip(av, bv):
        d = math.sqrt(sum((p - q) ** 2 for p, q in zip(x, y)))
        mag = math.sqrt(sum(p * p for p in x)) or 1.0
        if d > pos_eps(mag):
            return None
    return True


def over_budget(diff, exportfail, budget):
    """What a tier of the gate counts past its budget: the collision meshes that differ and the files whose export fails."""
    return max(0, diff + exportfail - budget)


def ligo_report(results):
    """The counts of the ligo tier and its lines, from the results of the bricks in the order the export
    reads them (enumerate_ligo): each {"path", "eco", "igs": [(name, status)]}, with "exportfail": the
    end of its error output, when its export failed. The export of a brick that fails writes the
    collision meshes of its other groups all the same (exit code 1): they are compared as any, and the
    failure is counted apart. A .cmb of a name two bricks of an ecosystem write (an asset error, said
    with its writers by same_name.py) is counted once, as the last writes it, the copy a run of the
    export process leaves in the reference: the export writes the collision meshes of each brick in
    turn into the folder of the ecosystem. A line names each .cmb that differs and the brick that
    writes it, and each brick whose export fails with the last line of its error output."""
    counts = {"match": 0, "close": 0, "diff": 0, "noref": 0, "exportfail": 0}
    lines = []
    last = {}
    for index, res in enumerate(results):
        for name, status in res.get("igs", []):
            last[(res["eco"], name)] = index
    for index, res in enumerate(results):
        if "exportfail" in res:
            counts["exportfail"] += 1
            tail = res["exportfail"].strip().splitlines()
            lines.append("    LIGO EXPORT FAIL %s: %s" % (res["path"], tail[-1] if tail else "(no error output)"))
        for name, status in res.get("igs", []):
            if last[(res["eco"], name)] != index:
                continue
            counts[status] += 1
            if status == "diff":
                lines.append("    LIGO DIFF %s/%s (%s)" % (res["eco"], name, os.path.basename(res["path"])))
    return counts, lines


def direct_files(graphics_dir):
    """[(race, path)] of the direct sources (DIRECT_SOURCES) that the graphics folder holds, in the order of the list."""
    files = []
    for race, subdir, fn in DIRECT_SOURCES:
        p = os.path.join(graphics_dir, "stuff", race, "decors", "constructions", subdir, fn)
        if os.path.isfile(p):
            files.append((race, p))
    return files


def export_command(export_bin, path, outdir, ligo):
    """The command line of the T3 export of a file into outdir, by the flow of the ligo process for a brick (ligo), as this
    gate and delta_run.py run it."""
    return [export_bin, "--frame", "0"] + (["--ligo"] if ligo else []) + [path, outdir]


def enumerate_ligo(graphics_dir):
    """The bricks in the order the ligo export reads them: its script takes getFiles of the folder, which lists an NTFS
    folder by the names in upper case (nel_ligo_export.ms)."""
    files = []
    for eco in ECOSYSTEMS:
        d = os.path.join(graphics_dir, "landscape", "ligo", eco, "max")
        if not os.path.isdir(d):
            continue
        for fn in sorted(os.listdir(d), key=lambda n: (n.upper(), n)):
            if not fn.endswith(".max"):
                continue
            toks = fn[:-4].split("-")
            if not ((len(toks) == 3 and toks[0] == "zonematerial")
                    or (len(toks) == 4 and toks[0] == "zonetransition")
                    or (len(toks) == 2 and toks[0] == "zonespecial")):
                continue
            path = os.path.join(d, fn)
            try:
                with open(path, "rb") as f:
                    if f.read(8) != OLE_MAGIC:
                        continue
            except OSError:
                continue
            files.append((eco, path))
    return files


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--graphics", default=os.path.expanduser("~/ryzomcore_graphics"))
    ap.add_argument("--ref", default=os.path.expanduser("~/pipeline_export"))
    ap.add_argument("--bin", default=os.path.expanduser("~/ryzomcore/build/nel-pipeline/bin"))
    ap.add_argument("--out", default=os.path.join(tempfile.gettempdir(), "cmb_corpus_out.%d" % os.getpid()))
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--ligo", action="store_true", help="also run the ligo-brick tier (slow, gated same as direct)")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.ref, args.bin, args.out = (
        os.path.normpath(p) for p in (args.graphics, args.ref, args.bin, args.out))
    if args.all:
        args.t1 = args.t2 = args.t3 = args.ligo = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    corpus_bin = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    export_bin = os.path.join(args.bin, "pipeline_max_export_cmb" + EXE)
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
    skip = corpus_folders.skip_missing_programs([corpus_bin] + ([export_bin] if args.t3 else []))
    if skip:
        print(skip)
        return SKIP_CODE

    direct_sources = [p for race, p in direct_files(args.graphics)]
    if not direct_sources:
        print(corpus_folders.skip_no_files("direct collision mesh source (stuff/<race>/decors/constructions)",
                                           [(args.graphics, "--graphics")]))
        return SKIP_CODE
    print("corpus: %d direct cmb-source .max files" % len(direct_sources))

    have_ref = args.t3  # T3 requires --ref (checked above)
    os.makedirs(args.out, exist_ok=True)

    t1_pass = t1_fail = t2_pass = t2_fail = 0
    direct_match = direct_close = direct_diff = direct_noref = direct_exportfail = 0
    diff_names = []

    def process_direct(indexed):
        idx, path = indexed
        res = {"path": path, "t1": None, "t2": None, "igs": []}
        # --temp-dir: the corpus tool writes its temporary files to /tmp/ otherwise
        if args.t1:
            res["t1"] = subprocess.run([corpus_bin, "--temp-dir", tempfile.gettempdir(), path],
                                       capture_output=True).returncode == 0
        if args.t2:
            res["t2"] = subprocess.run([corpus_bin, "--temp-dir", tempfile.gettempdir(), "--parse", path],
                                       capture_output=True).returncode == 0
        if args.t3:
            outdir = os.path.join(args.out, "direct%d" % idx)
            os.makedirs(outdir, exist_ok=True)
            r = subprocess.run(export_command(export_bin, path, outdir, False), capture_output=True, text=True)
            if r.returncode not in (0, 3):
                res["exportfail"] = r.stderr[-300:] if r.stderr else ""
                return res
            refdir = os.path.join(args.ref, "continents", "indoors", "rbank_cmb_export")
            for name in sorted(f for f in os.listdir(outdir) if f.endswith(".cmb")):
                ours = os.path.join(outdir, name)
                ref = os.path.join(refdir, name)
                if not os.path.isfile(ref):
                    res["igs"].append((name, "noref"))
                else:
                    c = cmp_close(ours, ref)
                    res["igs"].append((name, "match" if c is True and open(ours, "rb").read() == open(ref, "rb").read()
                                        else ("close" if c is True else "diff")))
        return res

    def process_ligo(indexed):
        idx, (eco, path) = indexed
        outdir = os.path.join(args.out, "ligo%d" % idx)
        os.makedirs(outdir, exist_ok=True)
        r = subprocess.run(export_command(export_bin, path, outdir, True), capture_output=True, text=True)
        res = {"path": path, "eco": eco}
        # (a brick whose export fails writes the collision meshes of its other groups: those are compared as any)
        if r.returncode not in (0, 3):
            res["exportfail"] = r.stderr[-200:] if r.stderr else ""
        refdir = os.path.join(args.ref, "ecosystems", eco, "ligo_es", "cmb")
        igs = []
        for name in sorted(f for f in os.listdir(outdir) if f.endswith(".cmb")):
            ours = os.path.join(outdir, name)
            ref = os.path.join(refdir, name)
            if not os.path.isfile(ref):
                igs.append((name, "noref"))
            else:
                c = cmp_close(ours, ref)
                igs.append((name, "match" if c is True and open(ours, "rb").read() == open(ref, "rb").read()
                             else ("close" if c is True else "diff")))
        res["igs"] = igs
        return res

    # The direct files and the bricks of the ligo tier in one pool, the bricks queued after the direct files: each
    # writes into a folder of its own (direct<n>, ligo<n>) and reads nothing the other tier writes, so the bricks do not
    # wait for the slowest direct file. The results are taken in the order of each tier.
    ligo_corpus = enumerate_ligo(args.graphics) if args.ligo else []
    with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as ex:
        direct_futures = [ex.submit(process_direct, item) for item in enumerate(direct_sources)]
        ligo_futures = [ex.submit(process_ligo, item) for item in enumerate(ligo_corpus)]
        results = [future.result() for future in direct_futures]
        lresults = [future.result() for future in ligo_futures]
    # every collision mesh with its file, in the order of the corpus (the direct sources are of continents/indoors)
    written = [("cmb", "continents/indoors", name, same_name.source_name(res["path"], args.graphics))
               for res in results for name, status in res.get("igs", [])]
    compared = {}

    for res in results:
        if res.get("t1") is not None:
            if res["t1"]:
                t1_pass += 1
            else:
                t1_fail += 1
                print("T1 FAIL %s" % res["path"])
        if res.get("t2") is not None:
            if res["t2"]:
                t2_pass += 1
            else:
                t2_fail += 1
                print("T2 FAIL %s" % res["path"])
        if "exportfail" in res:
            direct_exportfail += 1
            print("T3 EXPORT FAIL %s: %s" % (res["path"], res["exportfail"]))
            continue
        for name, status in res.get("igs", []):
            if status == "match":
                direct_match += 1
            elif status == "close":
                direct_close += 1
            elif status == "noref":
                direct_noref += 1
            else:
                direct_diff += 1
                diff_names.append(name)
                print("T3 DIFF %s" % name)

    print()
    if args.t1 or args.t2:
        print("T1: %d pass, %d fail; T2: %d pass, %d fail" % (t1_pass, t1_fail, t2_pass, t2_fail))
    if args.t3:
        print("T3 direct: %d byte-identical, %d within float tolerance, %d differ, %d without ref, %d export failures"
              % (direct_match, direct_close, direct_diff, direct_noref, direct_exportfail))

    ligo_match = ligo_close = ligo_diff = ligo_noref = ligo_exportfail = 0
    if args.ligo:
        print("\nligo corpus: %d brick .max files (gated same as direct)" % len(ligo_corpus))
        counts, lines = ligo_report(lresults)
        for line in lines:
            print(line)
        for res in lresults:
            source = same_name.source_name(res["path"], args.graphics)
            for name, status in res.get("igs", []):
                written.append(("ligo_cmb", "ecosystems/" + res["eco"], name, source))
                # (ligo_report counts the last writer's copy)
                compared[("ligo_cmb", "ecosystems/" + res["eco"], name.lower())] = source
        ligo_match, ligo_close, ligo_diff, ligo_noref, ligo_exportfail = (
            counts[k] for k in ("match", "close", "diff", "noref", "exportfail"))
        print("ligo T3: %d byte-identical, %d within float tolerance, %d differ, %d without ref, %d export failures"
              % (ligo_match, ligo_close, ligo_diff, ligo_noref, ligo_exportfail))

    fails = t1_fail + t2_fail
    if args.t3:
        # the collision meshes of one name several files of a project write: asset errors, held against the list (those
        # of the ligo tier with --ligo)
        fails += same_name.report(written, args.same_name_list, ("cmb", "ligo_cmb") if args.ligo else ("cmb",), True,
                                  compared)
    if args.gate_t3 and have_ref:
        fails += over_budget(direct_diff, direct_exportfail, DIRECT_DIFF_BUDGET)
        print("\ndirect diff budget: %d used / %d allowed (%d diff + %d export-fail)"
              % (direct_diff + direct_exportfail, DIRECT_DIFF_BUDGET, direct_diff, direct_exportfail))
        if args.ligo:
            fails += over_budget(ligo_diff, ligo_exportfail, LIGO_DIFF_BUDGET)
            print("ligo diff budget: %d used / %d allowed (%d diff + %d export-fail)"
                  % (ligo_diff + ligo_exportfail, LIGO_DIFF_BUDGET, ligo_diff, ligo_exportfail))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
