#!/usr/bin/env python3
"""Biped (0x9155) system-object chunk coverage: how much of the biped rig format do the headless
decoders (pipeline_max_export_common/biped_rig.cpp + pipeline_max_export_common/biped_anim.cpp)
actually read, vs. what still rides through as raw pass-through?

Runs `pipeline_max_export_anim --dump-rig` over the biped anim-source corpus, collects every
distinct chunk id that appears on a 0x9155 object with its occurrence count and total byte weight,
and classifies each as DECODED (a chunk id our decode reads) or UNKNOWN. Reports coverage by
distinct-id count and by byte weight. Read-only, no reference data needed. The dumps run in a pool of -j jobs (default:
the processors less two), one process per file; their output is counted in the order of the files.

Usage: python3 biped_coverage.py [--sample N] [--bin DIR] [--graphics DIR] [--workspace DIR] [-j N]
"""
import argparse, concurrent.futures, os, re, subprocess, sys
from collections import defaultdict

# Chunk ids the headless biped decode reads off the 0x9155 system object: those of the chunk-reader call sites in
# biped_rig.cpp and biped_anim.cpp, and in the skeleton tool (its height, 0x000c); anim_skel_compare_test.py holds the list
# against them. See the design doc §10c/§10e/§10o.
DECODED = set(int(x, 16) for x in """
0x000b 0x000c 0x000d 0x000e 0x000f 0x0010 0x0012 0x0013 0x0014
0x0064 0x0065 0x0067 0x0068 0x0069 0x006a 0x006c 0x006d 0x006e
0x0104 0x0112 0x0115 0x0117 0x0260
0x012c 0x012d 0x012e 0x012f 0x0130 0x0131 0x0132 0x0133 0x0134 0x0135
0x0136 0x0137 0x0138 0x0139 0x013a 0x013b 0x013c 0x013d 0x013e 0x013f
0x0142 0x0143 0x0147 0x0148 0x0149 0x014a
""".split())

# Chunk ids whose ROLE is now identified by the field probe (§10p) but which the exporter still
# rides through raw (understood, not consumed) — tracked separately so the coverage number stays
# honest about what the decode actually reads vs. what we merely understand.
#   0x0258..0x0261 = the live-state byte-mirror of the 0x0064..0x006d pose records (base + 0x01F4)
#   0x0066 = the figure rotation of the pelvis (stored, not applied to the pose)
#   0x00ca = height-derived dynamics record ([1]=height, [4]=gravAccel)
#   0x0102 = sub-anim index/enable table; 0x0110 = per-track anim-handle id table
#   0x015e = track-separation flags; 0x014b = inPlaceMode; 0x0109 = FIGURE MODE flag (b00 isolation
#   diff, 2026-07-08 — supersedes the earlier twist attribution); 0x0204 = link-count scalar
#   0x01f4..0x01fc = per-limb absolute-length tables (0x01f5 neck / f7 spine / f8 tail / f9 leg-toe / fa arm-finger)
#   0x000a, 0x001a = tail-arm / finger-toe structure presence records
# Pivot IK fields live INSIDE the limb keytrack data chunks already in DECODED (0x0134..0x013b):
#   rec[11]=Body/Object space, [12]=IK blend, [25]=Join-to-Prev, [98]=ikPivotIndex,
#   [101..103]=pA, [105..107]=pB — consumed by biped_anim.cpp buildPivotSessions (§10r/§10s-quat).
#   Not separate chunk ids; listed here so coverage reports don't re-open that hunt.
IDENTIFIED = set(int(x, 16) for x in """
0x0258 0x0259 0x025a 0x025b 0x025c 0x025d 0x025e 0x025f 0x0261
0x0066 0x00ca 0x0102 0x0110 0x015e 0x014b 0x0109 0x0204 0x000a 0x001a
0x01f4 0x01f5 0x01f7 0x01f8 0x01f9 0x01fa 0x01fc
""".split())

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import corpus_folders  # the defaults of the folders

def dump_rig(dump, full):
    """The output of the rig dump of a file, None when it does not run."""
    try:
        return subprocess.run([dump, "--dump-rig", full], capture_output=True, text=True, timeout=120).stdout
    except Exception:
        return None

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--workspace", default=corpus_folders.DEFAULT_WORKSPACE)
    ap.add_argument("--sample", type=int, default=0, help="cap at N biped files (0 = all)")
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.bin, args.graphics, args.workspace = (os.path.normpath(p) for p in (args.bin, args.graphics, args.workspace))

    from anim_corpus import enumerate_corpus, is_biped, is_git_lfs_stub, EXE
    dump = os.path.join(args.bin, "pipeline_max_export_anim" + EXE)
    if not os.path.isfile(dump):
        print(f"SKIP: missing {dump}"); sys.exit(77)
    if not os.path.isdir(args.graphics):
        print(f"SKIP: no graphics checkout"); sys.exit(77)

    files = [f for f in enumerate_corpus(args.graphics, args.workspace)
             if not is_git_lfs_stub(f[3]) and is_biped(f[3])]
    if args.sample and len(files) > args.sample:
        files = files[::max(1, len(files) // args.sample)][:args.sample]
    print(f"biped coverage over {len(files)} files")

    occ = defaultdict(int)      # chunk id -> number of (file,object) it appears on
    byts = defaultdict(int)     # chunk id -> total bytes across all appearances
    chunk_re = re.compile(r'chunk 0x([0-9a-f]{4}) bytes=(\d+)')
    n = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for out in ex.map(lambda f: dump_rig(dump, f[3]), files):
            if out is None:
                continue
            for m in chunk_re.finditer(out):
                cid = int(m.group(1), 16); occ[cid] += 1; byts[cid] += int(m.group(2))
            n += 1
            if n % 250 == 0: print(f"  ...{n}", file=sys.stderr)

    ids = sorted(occ)
    dec_ids = [c for c in ids if c in DECODED]
    idn_ids = [c for c in ids if c in IDENTIFIED and c not in DECODED]
    unk_ids = [c for c in ids if c not in DECODED and c not in IDENTIFIED]
    tot_bytes = sum(byts.values())
    dec_bytes = sum(byts[c] for c in dec_ids)
    idn_bytes = sum(byts[c] for c in idn_ids)
    print(f"\ndistinct 0x9155 chunk ids seen: {len(ids)}")
    print(f"  decoded (read by the exporter): {len(dec_ids)}  ({100.0*len(dec_ids)/max(1,len(ids)):.1f}% by id count)")
    print(f"  identified (role known, §10p — passed through raw): {len(idn_ids)}")
    print(f"  unknown: {len(unk_ids)}")
    print(f"byte weight: decoded {100.0*dec_bytes/max(1,tot_bytes):.1f}%  +identified {100.0*idn_bytes/max(1,tot_bytes):.1f}%"
          f"  = {100.0*(dec_bytes+idn_bytes)/max(1,tot_bytes):.1f}% understood ({dec_bytes+idn_bytes}/{tot_bytes})")
    print(f"\ntop UNKNOWN chunks by byte weight (id: files, total bytes):")
    for c in sorted(unk_ids, key=lambda c: byts[c], reverse=True)[:25]:
        print(f"  0x{c:04x}: {occ[c]:5d} files, {byts[c]:10d} bytes")

if __name__ == "__main__":
    main()
