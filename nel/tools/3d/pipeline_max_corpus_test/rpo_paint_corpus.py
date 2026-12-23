#!/usr/bin/env python3
"""Corpus driver for the zone painter's RPatchMesh write path (design doc §14-paint).

Two tiers over every OLE .max under the graphics + snowballs workspaces:

  SELFTEST     pipeline_max_corpus_test --rpo-selftest: decode->encode must be the byte
               identity on every RPatchMesh blob — the base RPO 0x08FD of every RklPatch
               object and the RFINALPATCH 0x4001 of every NeL Edit Patch / NeL Patch
               Painter per-node snapshot — and 0x4001 must appear only under those two
               modifier classes.
  MODIFY-SAVE  pipeline_max_corpus_test --rpo-modify-save-test on every blob-carrying file:
               push every blob through the write path in place (setRPatch / re-encoded
               0x4001 leaf), rebuild the Scene stream, write the whole .max back, and
               require EVERY stream byte-identical — the patch blob encoding with the
               container writer must be a no-op for a null edit (the zone painter's own
               save goes through the document and writes the saver records a tool writes).

A file is one task of a pool of -j jobs (default: the processors less two): its selftest, then, when it carries a blob,
its modify-save, which needs nothing but that selftest; so the modify-saves do not wait for the selftests of every
file. The counts and failures are taken in the order of the files, the selftest ones first.

Gate floors pin corpus coverage (2026-12-16, the graphics folder of the reference without the snowballs sources: 8634
files, 7088 rpo + 1658 snapshots; the 2026-07-18 landing sweep counted 8743 files of an earlier
graphics folder and the snowballs sources, 7190 + 1660). Self-skips (exit 77) when the asset
workspaces aren't present.
"""

import argparse, concurrent.futures, os, re, subprocess, sys, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the skip lines

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

DEF_GRAPHICS = os.path.expanduser("~/ryzomcore_graphics")
DEF_SNOWBALLS = os.path.expanduser("~/snowballs_source")
DEF_BIN = os.path.expanduser("~/ryzomcore/build/nel-pipeline/bin")

SELF_RE = re.compile(r"^(OK|FAIL) rpo-selftest: (\d+) rpo, (\d+) snapshots, (\d+) decode-fail, (\d+) mismatch, (\d+) other-class")
SAVE_RE = re.compile(r"^(OK|FAIL) rpo-modify-save: (?:no-rpo|(\d+) rpo, (\d+) snapshots, (\d+) fail)")


def enumerate_corpus(roots):
    files = []
    for root in roots:
        if not os.path.isdir(root):
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            for fn in filenames:
                if not fn.lower().endswith(".max"):
                    continue
                p = os.path.join(dirpath, fn)
                try:
                    with open(p, "rb") as f:
                        if f.read(8) != OLE_MAGIC:
                            continue
                except OSError:
                    continue
                files.append(p)
    files.sort()
    return files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--graphics", default=DEF_GRAPHICS)
    ap.add_argument("--snowballs", default=DEF_SNOWBALLS)
    ap.add_argument("--bin", default=DEF_BIN)
    ap.add_argument("--gate", action="store_true")
    ap.add_argument("--min-rpo", type=int, default=7088)
    ap.add_argument("--min-snapshots", type=int, default=1658)
    ap.add_argument("--filter", default=None)
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.snowballs, args.bin = (os.path.normpath(p) for p in (args.graphics, args.snowballs, args.bin))

    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics")])
    if skip:
        print(skip)
        return SKIP_CODE
    binp = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    skip = corpus_folders.skip_missing_programs([binp])
    if skip:
        print(skip)
        return SKIP_CODE

    # the snowballs folder is read when it is there (the ctest gate gives no --snowballs: its default)
    print("snowballs: %s (--snowballs)%s" % (args.snowballs, "" if os.path.isdir(args.snowballs) else ": not there, not read"))
    files = enumerate_corpus([args.graphics, args.snowballs])
    if args.filter:
        files = [f for f in files if args.filter.replace("/", os.sep) in f]
    print("%d ole .max files" % len(files), flush=True)
    if not files:
        what = ".max file" + (" that --filter selects" if args.filter else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics"), (args.snowballs, "--snowballs")]))
        return SKIP_CODE

    def run(mode, p):
        try:
            # --temp-dir: the corpus tool writes its temporary files to /tmp/ otherwise
            r = subprocess.run([binp, "--temp-dir", tempfile.gettempdir(), mode, p], capture_output=True, text=True, timeout=900)
        except subprocess.TimeoutExpired:
            return (p, None, "", "TIMEOUT")
        return (p, r.returncode, r.stdout, r.stderr)

    def last_match(regex, out):
        m = None
        for line in out.splitlines():
            mm = regex.match(line)
            if mm:
                m = mm
        return m

    def tiers(p):
        """The selftest of a file, then, for a file that carries a blob (the selftest finds one), its modify-save: the
        result of each (the second None for a file that carries none). The modify-save of a file needs nothing but
        its own selftest, so a file goes on without waiting for the selftests of the others."""
        selftest = run("--rpo-selftest", p)
        m = last_match(SELF_RE, selftest[2])
        if not m or selftest[1] not in (0, 1) or not (int(m.group(2)) or int(m.group(3))):
            return selftest, None
        return selftest, run("--rpo-modify-save-test", p)

    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        results = list(ex.map(tiers, files))

    # --- SELFTEST tier ---------------------------------------------------------------------
    tot = {"rpo": 0, "snap": 0, "dfail": 0, "mismatch": 0, "oclass": 0}
    carriers = []
    hard_fails = []
    for (p, rc, out, errout), saved in results:
        m = last_match(SELF_RE, out)
        if not m or rc not in (0, 1):
            hard_fails.append((p, "selftest rc=%s %s" % (rc, errout.strip()[:200])))
            continue
        rpo, snap = int(m.group(2)), int(m.group(3))
        tot["rpo"] += rpo
        tot["snap"] += snap
        tot["dfail"] += int(m.group(4))
        tot["mismatch"] += int(m.group(5))
        tot["oclass"] += int(m.group(6))
        if rpo or snap:
            carriers.append(p)
        if m.group(1) == "FAIL":
            hard_fails.append((p, m.group(0)))
    print("SELFTEST: %d files, %d rpo, %d snapshots, %d decode-fail, %d mismatch, %d other-class, %d carriers"
          % (len(files), tot["rpo"], tot["snap"], tot["dfail"], tot["mismatch"], tot["oclass"], len(carriers)), flush=True)

    # --- MODIFY-SAVE tier (blob-carrying files only) ---------------------------------------
    sv = {"rpo": 0, "snap": 0, "fail": 0}
    for selftest, saved in results:
        if saved is None:
            continue
        p, rc, out, errout = saved
        m = last_match(SAVE_RE, out)
        if not m or rc != 0 or m.group(1) == "FAIL":
            hard_fails.append((p, "modify-save rc=%s %s %s" % (rc, (m.group(0) if m else "no summary"), errout.strip()[:200])))
            continue
        if m.group(2) is not None:
            sv["rpo"] += int(m.group(2))
            sv["snap"] += int(m.group(3))
            sv["fail"] += int(m.group(4))
    print("MODIFY-SAVE: %d carriers, %d rpo, %d snapshots, %d fail"
          % (len(carriers), sv["rpo"], sv["snap"], sv["fail"]), flush=True)

    for p, why in hard_fails[:40]:
        print("  FAIL %s : %s" % (p, why))

    ok = not hard_fails and not tot["dfail"] and not tot["mismatch"] and not tot["oclass"] and not sv["fail"]
    if args.gate:
        if tot["rpo"] < args.min_rpo:
            print("GATE: rpo %d < floor %d" % (tot["rpo"], args.min_rpo)); ok = False
        if tot["snap"] < args.min_snapshots:
            print("GATE: snapshots %d < floor %d" % (tot["snap"], args.min_snapshots)); ok = False
        if sv["rpo"] != tot["rpo"] or sv["snap"] != tot["snap"]:
            print("GATE: modify-save coverage %d/%d != selftest %d/%d"
                  % (sv["rpo"], sv["snap"], tot["rpo"], tot["snap"])); ok = False
    print("RPO-PAINT %s" % ("OK" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
