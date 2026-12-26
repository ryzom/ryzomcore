#!/usr/bin/env python3
"""Corpus driver for the zone .max -> .zone/.ligozone pipeline.

Enumerates every ligo-source .max from the ryzomcore_leveldesign workspace (LigoMaxSourceDirectory
of the projects whose ligo process exports bricks: desert/jungle/lacustre/primes_racines — the
listing build_gamedata processes/ligo/1_export.py drives, filtered to the zonematerial-*/
zonetransition-*/zonespecial-* protocol files like the export script), and runs test tiers:

  T1  structural roundtrip:  the pipeline_max_corpus_test binary, no --parse.
  T2  parse/build roundtrip: the pipeline_max_corpus_test binary with --parse.
  T3  zone export:           pipeline_max_export_zone --ligo per file with the smallbank of its
                             ecosystem (<--smallbanks>/ecosystems/<eco>/smallbank/<eco>.smallbank;
                             the export made by the modelling program keeps them in its _inputs
                             folder, an export of the pipeline beside the bricks), then per brick:
        - .ligozone: against <--ref>/ecosystems/<eco>/ligo_es/zoneligos/; equal bytes
          are equal, otherwise the XML trees are compared (xml_compare.py) and only a parsed
          difference fails.
        - .zone: masked byte-compare against .../ligo_es/zones/ — masks cover the
          reference exporter's uninitialized-memory classes only (CTileElement unclaimed
          flag bits: empty-layer rotations + bit 15; CPatch::Flags bits outside the smooth
          mask; CTileLightInfluence::PackedLightFactor; unused CBindInfo Next/Edge slots;
          the CZone serial version byte 4-vs-5). Files that fail the masked compare are
          re-classified through the x87 tolerance tier: every residual diff must be a
          +-1 packed uint16 in the patch geometry or a header float (bbox/bias) delta
          <= 1e-4 — the 32-bit x87 reference plugin vs x64 SSE class (extended-precision
          intermediates at pack boundaries), same family as the ig POS_EPS whitelist.

What --gate-t3 fails on: a brick whose export fails, whatever it wrote; a zone or ligo zone that differs from its reference, but for those of
EXPECTED_DIFFERENCES, each with the words of its compare; one of those that differs in another way
or no longer differs; a brick of which no zone was compared; a reference no brick writes any more
(references.py); fewer files equal to their reference than --min-equal.

Defaults are the layout on Kaetemi's machine; override via CLI when running elsewhere.
"""

import argparse, collections, concurrent.futures, os, struct, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import xml_compare  # same-directory parsed XML comparison
import workspace  # the source folders of the export processes, as the workspace gives them
import corpus_folders  # the folders: the reference and the smallbanks (required), the defaults, the outputs of the run
import references  # the references not produced, the differences listed, the floors
import round_trip  # the round trip of the corpus tool and its verdict
import same_name  # the outputs of one name several files of a project write

# the kinds of output whose writers this script holds against the list of same_name.py: the ligo export names the zones
# of a brick after the brick (brick_names), so two bricks of an ecosystem whose names give one zone write it both
SAME_NAME_KINDS = ("ligo_zone", "ligo_zoneligo")

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin

OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

# The zones that differ from their reference for a known reason, by (ecosystem, file under ligo_es): the words of the
# compare that say the difference. Both are bricks whose patch is evaluated through a NeL Edit, a NeL Paint and a second NeL
# Edit modifier: a handful of tangent handles differ at the scale of a centimetre, as the modelling program refreshes the
# tangents of stacked patch modifiers in a way that is not known yet (pipeline_max_design.md section 10h).
EXPECTED_DIFFERENCES = {
    ("jungle", "zones/foret-25_landmark_d_ring2.zone"): "diff 24 bytes differ, the first at 0x2a7a3",
    ("lacustre", "zones/converted-200_dz.zone"): "diff 7 bytes differ, the first at 0x5bf95",
}

# the outputs of the ligo process this gate compares: their folders in the reference, and their extensions
REFERENCES = (("ecosystems/*/ligo_es/zones", ".zone"), ("ecosystems/*/ligo_es/zoneligos", ".ligozone"))


# ---------------------------------------------------------------------------------------------
# .zone masked compare (see the module docstring for the mask classes).

class _P:
    def __init__(self, d):
        self.d = d
        self.o = 0

    def u8(self):
        v = self.d[self.o]
        self.o += 1
        return v

    def u16(self):
        v = struct.unpack_from('<H', self.d, self.o)[0]
        self.o += 2
        return v

    def u32(self):
        v = struct.unpack_from('<I', self.d, self.o)[0]
        self.o += 4
        return v

    def skip(self, n):
        self.o += n


def zone_masks(d):
    """Build (mask bytearray, geometry word offsets set, offsets of the bytes of the header floats) for a .zone."""
    m = bytearray(b'\xff' * len(d))
    geom = set()
    p = _P(d)
    ver = p.u8()
    if ver not in (4, 5):
        raise ValueError("zone version %d" % ver)
    m[0] = 0x00  # version byte: reference era writes 4, current CZone::serial writes 5
    if d[p.o:p.o + 4] != b'ZONE':
        raise ValueError("no ZONE magic")
    p.skip(4 + 2)
    p.skip(1)          # CAABBoxExt version
    hdr = list(range(p.o, p.o + 24 + 12 + 4))  # every byte of bbox center+halfsize, PatchBias, PatchScale
    p.skip(24 + 12 + 4)
    p.skip(4)          # NumVertices
    nBorder = p.u32()
    p.skip(nBorder * 7)  # CBorderVertex: its version, CurrentVertex, NeighborZoneId, NeighborVertex (uint16)
    nPatch = p.u32()
    for _ in range(nPatch):
        pver = p.u8()
        if pver != 7:
            raise ValueError("patch version %d" % pver)
        for _k in range((24 + 48 + 24) // 2):
            geom.add(p.o)
            p.skip(2)
        nTiles = p.u32()
        for _t in range(nTiles):
            fo = p.o
            p.skip(2)
            t = [p.u16(), p.u16(), p.u16()]
            mask = 0x8000
            for l in range(3):
                if t[l] == 0xffff:
                    mask |= 0x3 << (2 * l)
            m[fo] &= (~mask) & 0xff
            m[fo + 1] &= ((~mask) >> 8) & 0xff
        nColors = p.u32()
        p.skip(2 * nColors)
        p.skip(2)      # OrderS, OrderT
        nLumel = p.u32()
        p.skip(nLumel)
        p.skip(2)      # NoiseRotation, _CornerSmoothFlag
        m[p.o] &= 0x3c  # CPatch::Flags: only the smooth bits are defined
        p.skip(1)
        nTLI = p.u32()
        for _t in range(nTLI):
            p.skip(2)
            m[p.o] = 0x00  # PackedLightFactor: undefined when no light influence
            p.skip(1)
    nConnect = p.u32()
    for _ in range(nConnect):
        p.skip(1 + 4 + 8)
        for _e in range(4):
            p.skip(1)
            npat = p.u8()
            valid = 1 if npat == 5 else npat
            p.skip(2)
            for k in range(4):
                if k >= valid:
                    m[p.o] = 0x00
                    m[p.o + 1] = 0x00
                p.skip(2)
            for k in range(4):
                if k >= valid:
                    m[p.o] = 0x00
                p.skip(1)
    return m, geom, hdr


def compare_zone(refPath, gotPath):
    """Return (status, detail): status in {'exact', 'x87', 'diff', 'error'}; the detail of a difference says all of it (how many
    bytes differ beyond the masks and the tolerance, and where the first is), so that another difference has other words."""
    with open(refPath, 'rb') as f:
        a = f.read()
    with open(gotPath, 'rb') as f:
        b = f.read()
    if len(a) != len(b):
        return 'diff', 'size %d vs %d' % (len(a), len(b))
    try:
        m, geom, hdr = zone_masks(a)
    except ValueError as e:
        return 'error', 'parse: %s' % e
    diffs = [i for i in range(len(a)) if (a[i] & m[i]) != (b[i] & m[i])]
    if not diffs:
        return 'exact', ''
    # x87 tolerance tier: +-1 packed geometry words, tiny header float deltas.
    hdrset = set(hdr)
    flips = 0
    seen = set()
    beyond = []  # the bytes that differ beyond the tolerance
    header = []  # the header floats that do, with their delta
    for off in diffs:
        if off in hdrset:
            fo = hdr[0] + ((off - hdr[0]) // 4) * 4
            fa = struct.unpack_from('<f', a, fo)[0]
            fb = struct.unpack_from('<f', b, fo)[0]
            if not abs(fa - fb) <= 1e-4 and (fo, abs(fa - fb)) not in header:
                header.append((fo, abs(fa - fb)))
            continue
        ok = False
        for bo in (off - 1, off):
            if bo in seen:
                ok = True
                break
            if bo in geom:
                wa = struct.unpack_from('<H', a, bo)[0]
                wb = struct.unpack_from('<H', b, bo)[0]
                if wa != wb and abs(wa - wb) <= 1:
                    seen.add(bo)
                    flips += 1
                    ok = True
                    break
        if not ok:
            beyond.append(off)
    words = (['%d header floats differ, the first at 0x%x by %g' % ((len(header),) + header[0])] if header else []) + (
        ['%d bytes differ, the first at 0x%x' % (len(beyond), beyond[0])] if beyond else [])
    if words:
        return 'diff', '; '.join(words)
    return 'x87', '%d word flips' % flips


# ---------------------------------------------------------------------------------------------

# the kinds of ligo brick, by the first word of the name, with the number of words after it, in the order of the passes of
# the export script: the materials, the transitions, the specials (nel_ligo_export.ms)
BRICK_KINDS = collections.OrderedDict([("zonematerial", 2), ("zonetransition", 3), ("zonespecial", 1)])


def brick_parts(path):
    """(kind, words after it) of a ligo brick by the name of its file, as the export tools take one (LIGONAME::brickOf):
    zonematerial-<a>-<b>, zonetransition-<a>-<b>-<c>, zonespecial-<a>, split as the export script splits it (filterString
    drops an empty word), the first word in any letter case; None for a file that is not named so."""
    toks = [t for t in os.path.splitext(os.path.basename(path.replace("\\", "/")))[0].split("-") if t]
    kind = toks[0].lower() if toks else ""
    return (kind, toks[1:]) if BRICK_KINDS.get(kind) == len(toks) - 1 else None


def is_ligo_brick(path):
    """Whether a file is a ligo brick by its name (brick_parts). The ligo process exports a brick's zones, instance groups
    and collision meshes by it, and the glTF converter takes the flow of a brick by it; a file of a ligo folder that is
    not named so is an ordinary scene to both."""
    return brick_parts(path) is not None


def brick_names(path):
    """The names of the zones the export writes of a brick (is_ligo_brick): one, or the nine of a transition."""
    kind, words = brick_parts(path)
    name = "-".join(words)
    return ["%s-%d" % (name, z) for z in range(9)] if kind == "zonetransition" else [name]


def exports_bricks(directories, process):
    """Whether the ligo process of a project exports the bricks of its LigoMaxSourceDirectory, as processes/ligo/1_export.py
    decides it: the ecosystems do; a continent, which names its .land, takes theirs."""
    return process.get("LigoExportLand", "") == "" or process.get("LigoExportOnePass", 0) == 1


# the sources of the ligo tiers, as workspace.py takes them
SOURCES = (("LigoMaxSourceDirectory", "ligo", exports_bricks),)


def brick_files(graphics_dir, workspace_dir):
    """[(ecosystem, path)] of the files named as a ligo brick (is_ligo_brick) in the LigoMaxSourceDirectory of the projects
    whose ligo process exports bricks (landscape/ligo/<ecosystem>/max of the ecosystems; the ecosystem is the name of the
    project), in workspace order and there in the order the ligo export reads them: its script goes over the files once
    for each kind (BRICK_KINDS), taking getFiles of the folder, which lists an NTFS folder by the names in upper case
    (nel_ligo_export.ms). Where several bricks write an output of one name (an asset error), that order decides which
    copy a run of the export leaves."""
    kinds = list(BRICK_KINDS)
    files = []
    for project, folder, full in workspace.source_folders(graphics_dir, workspace_dir, *SOURCES[0]):
        bricks = [p for p in workspace.max_files(full) if is_ligo_brick(p)]
        files += [(project.split("/")[-1], p)
                  for p in sorted(bricks, key=lambda p: (kinds.index(brick_parts(p)[0]), os.path.basename(p).upper(), p))]
    return files


def is_ole(path):
    with open(path, "rb") as f:
        return f.read(8) == OLE_MAGIC


def ligo_bricks(graphics_dir, workspace_dir):
    """The brick_files that are OLE files, not git-lfs pointers: the corpus of this gate, of the ligo tiers of the instance
    group and collision gates, and the bricks of the glTF gate."""
    return [(eco, path) for eco, path in brick_files(graphics_dir, workspace_dir) if is_ole(path)]


def run_t1t2(args, path, parse):
    r = round_trip.run(os.path.join(args.bin, "pipeline_max_corpus_test" + EXE), path, parse, tempfile.gettempdir())
    return r.passed, (r.stdout + r.stderr).strip()


def brick_folder(workdir, eco, index):
    """The folder the T3 export of the file of the given index of the corpus writes its zones and ligo zones into (zones/,
    zoneligos/): one of the file's own under the folder of its ecosystem, so that what the compare reads back by name is
    what that file wrote, not a zone of another brick or of an earlier run with the same --workdir."""
    return os.path.join(workdir, eco, "f%d" % index)


def export_command(export_bin, path, outdir, bank, frame=workspace.BUILD_FRAME):
    """The command line of the T3 export of a brick into outdir (its folders zones/ and zoneligos/) with the smallbank of
    its ecosystem, as this gate, gltf_corpus.py and delta_run.py run it."""
    return [export_bin] + list(frame) + ["--ligo", outdir, "--bank", bank, path]


def run_t3(args, index, eco, path):
    """Exports the file of the given index of the corpus and compares its zones and ligo zones, whatever the exit code of the
    export (one that fails may write some of them). Returns {"error": why the export failed or None, "compared": the paths
    of the references compared, "differences": {file under ligo_es: the words of its compare}, "equal": the count of the
    files equal to their reference, "flips": the word flips of those equal within the x87 tolerance, "no_reference": the
    files written that have none}."""
    # the folder of the file's own (brick_folder), emptied first: it holds what this export wrote
    outdir = brick_folder(args.workdir, eco, index)
    corpus_folders.fresh_folder(outdir)
    os.makedirs(os.path.join(outdir, "zones"))
    os.makedirs(os.path.join(outdir, "zoneligos"))
    bank = corpus_folders.smallbank_path(args.smallbanks, eco)
    refdir = os.path.join(args.ref, "ecosystems", eco, "ligo_es")
    r = subprocess.run(export_command(os.path.join(args.bin, "pipeline_max_export_zone" + EXE), path, outdir, bank),
                       capture_output=True, text=True)
    res = {"error": None, "compared": [], "differences": {}, "equal": 0, "flips": 0, "no_reference": []}
    if r.returncode != 0:
        res["error"] = 'export rc=%d: %s' % (r.returncode, r.stderr.strip()[:200])
    for name in brick_names(path):
        for rel in ("zones/%s.zone" % name, "zoneligos/%s.ligozone" % name):
            ref, got = os.path.join(refdir, *rel.split("/")), os.path.join(outdir, *rel.split("/"))
            if not os.path.isfile(got):
                continue  # not every slot of a transition has a zone; a reference without an output is said over the whole run
            if not os.path.isfile(ref):
                res["no_reference"].append(rel)
                continue
            res["compared"].append(ref)
            if rel.endswith(".zone"):
                status, detail = compare_zone(ref, got)
                if status == 'x87':
                    res["flips"] += int(detail.split()[0])
                equal = status in ('exact', 'x87')
                detail = "%s %s" % (status, detail)
            else:
                with open(ref, 'rb') as f, open(got, 'rb') as g:
                    equal = f.read() == g.read()
                if not equal:
                    verdict, worst, notes = xml_compare.compare_files(got, ref)
                    equal = verdict in ('exact', 'tolerance')
                    detail = "differs as parsed XML (%s)" % "; ".join(notes[:2])
            if equal:
                res["equal"] += 1
            else:
                res["differences"][rel] = detail
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--ref", default=corpus_folders.DEFAULT_REFERENCE, help="the reference export")
    ap.add_argument("--smallbanks", default=corpus_folders.DEFAULT_REFERENCE,
                    help="the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank (the _inputs folder of an export "
                         "made by the modelling program)")
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--workdir", default=None, help="the folder of the outputs, kept (default: one of the run's own in the temporary folder, removed at its end)")
    ap.add_argument("--t1", action="store_true")
    ap.add_argument("--t2", action="store_true")
    ap.add_argument("--t3", action="store_true")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--gate-t3", action="store_true", help="fail on the T3 results the docstring lists")
    ap.add_argument("--min-equal", type=int, default=0,
                    help="--gate-t3: the least count of zones and ligo zones equal to their reference")
    ap.add_argument("--filter", default=None)
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    ap.add_argument("--same-name-list", metavar="FILE", default=same_name.LIST,
                    help="the outputs of one name several files of a project write, as the graphics folder has them (the "
                         "list of same_name.py)")
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.workspace, args.ref, args.smallbanks, args.bin = (
        os.path.normpath(p) for p in (args.graphics, args.workspace, args.ref, args.smallbanks, args.bin))
    if args.all:
        args.t1 = args.t2 = args.t3 = True
    if not (args.t1 or args.t2 or args.t3):
        args.t1 = args.t2 = True

    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics"), (args.workspace, "--workspace")])
    if skip:
        print(skip)
        return SKIP_CODE
    corpus = ligo_bricks(args.graphics, args.workspace)
    if args.t3:
        try:
            args.ref = corpus_folders.require_dir(args.ref, "--ref")
            banks = corpus_folders.require_smallbanks(args.smallbanks, sorted(set(e for e, p in corpus)))
        except corpus_folders.FolderError as e:
            print(e)
            return 2
        print("reference: %s (--ref); smallbanks: %s" % (args.ref, ", ".join(banks[e] for e in sorted(banks))))
    tools = []
    if args.t1 or args.t2:
        tools.append(os.path.join(args.bin, "pipeline_max_corpus_test" + EXE))
    if args.t3:
        tools.append(os.path.join(args.bin, "pipeline_max_export_zone" + EXE))
    skip = corpus_folders.skip_missing_programs(tools)
    if skip:
        print(skip)
        return SKIP_CODE

    stubs = len(brick_files(args.graphics, args.workspace)) - len(corpus)
    if args.filter:
        corpus = [(e, p) for e, p in corpus if args.filter.replace("/", os.sep) in p]
    if not corpus:
        what = "ligo brick (LigoMaxSourceDirectory)" + (" that --filter selects" if args.filter else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.workspace, "--workspace")]))
        return SKIP_CODE
    print("%d corpus files; %d stubs" % (len(corpus), stubs))
    print(workspace.left_out_line(args.graphics, args.workspace, SOURCES))
    if args.t3:
        args.workdir = corpus_folders.run_folder(args.workdir, "pipeline_max_zone_corpus")

    # the zones of one name several bricks of an ecosystem write (by the names of the bricks): asset errors, held against
    # the list
    written = [(kind, "ecosystems/" + eco, name + extension, same_name.source_name(path, args.graphics))
               for eco, path in corpus for name in brick_names(path)
               for kind, extension in (("ligo_zone", ".zone"), ("ligo_zoneligo", ".ligozone"))]
    rc = 1 if same_name.report(written, args.same_name_list, SAME_NAME_KINDS, not args.filter) else 0

    # The tiers in one pool of -j jobs, T1 then T2 then T3 in its queue, a tier not waiting for the end of the one before
    # it: T1 and T2 read the brick and write only temporary files named by their process, nothing of the folders of T3.
    # The export of a brick and the compare that reads it back from the folder of its own (brick_folder) stay one task,
    # and the T3 tasks run as before, in the order of the corpus and at most -j at once. Each tier is printed, in the
    # order of the corpus, once it is done.
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        passes = [(parse, [ex.submit(run_t1t2, args, path, parse) for eco, path in corpus])
                  for parse in ([False] if args.t1 else []) + ([True] if args.t2 else [])]
        t3 = [ex.submit(run_t3, args, index, eco, path) for index, (eco, path) in enumerate(corpus)] if args.t3 else []
        for parse, futures in passes:
            tier = "T2" if parse else "T1"
            fails = []
            for (eco, path), future in zip(corpus, futures):
                ok, out = future.result()
                if not ok:
                    fails.append((path, out))
            print("%s: %d/%d ok" % (tier, len(corpus) - len(fails), len(corpus)))
            for path, out in fails[:10]:
                print("  FAIL %s: %s" % (path, out[:200]))
            if fails:
                rc = 1

        if args.t3:
            results = [future.result() for future in t3]
            complete = not args.filter
            names = [os.path.basename(path) for eco, path in corpus]
            errors = ["%s: %s" % (name, res["error"]) for name, res in zip(names, results) if res["error"]]
            # a brick of which nothing was compared says nothing of its export: its names are other names than the export's,
            # or the reference does not hold it
            compared_none = ["%s: no zone of it was compared (%s)"
                             % (name, "no reference of " + ", ".join(res["no_reference"]) if res["no_reference"] else "it wrote none")
                             for name, res in zip(names, results) if not res["compared"] and not res["error"]]
            found = dict(((eco, rel), words) for (eco, path), res in zip(corpus, results) for rel, words in res["differences"].items())
            as_listed, others, gone = references.listed_differences(found, EXPECTED_DIFFERENCES, complete)
            missing = references.not_produced(references.reference_files(args.ref, REFERENCES), [p for res in results for p in res["compared"]])
            equal = sum(res["equal"] for res in results)
            print("T3: %d bricks, %d export failures; %d zones and ligo zones equal to their reference (%d x87 word flips), %d differ as "
                  "listed, %d differ, %d without a reference"
                  % (len(results), len(errors), equal, sum(res["flips"] for res in results), len(as_listed), len(others),
                     sum(len(res["no_reference"]) for res in results)))
            lines = ["differs as listed (EXPECTED_DIFFERENCES) %s/%s: %s" % (key + (found[key],)) for key in as_listed]
            fails = (["FAIL %s" % text for text in errors + compared_none]
                     + ["DIFF %s/%s: %s%s" % (key + (found[key], " (listed: %s)" % EXPECTED_DIFFERENCES[key] if key in EXPECTED_DIFFERENCES else ""))
                        for key in others]
                     + ["EXPECTED DIFFERENCE GONE: %s/%s no longer differs from the reference (take it off EXPECTED_DIFFERENCES)" % key
                        for key in gone])
            floor = references.below_floor("zones and ligo zones equal to their reference", equal, args.min_equal)
            for line in lines + fails[:40] + references.not_produced_lines(missing, complete) + ([floor] if floor else []):
                print("  " + line)
            if args.gate_t3 and (fails or (complete and missing) or floor):
                rc = 1

    return rc


if __name__ == '__main__':
    sys.exit(main())
