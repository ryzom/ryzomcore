#!/usr/bin/env python3
"""Corpus driver for the PatchMesh chunk-stream encoder (Tier B, design doc §14-paint).

One tier over every OLE .max under the graphics folder, and under the folder of --snowballs (the snowballs sources) when it
is given:

  PM-MODIFY-SAVE  pipeline_max_corpus_test --pm-modify-save-test: decode every PatchMesh in
                  the file (the base stream of every RklPatch object and the OUTPUT copy
                  under every NeL Edit Patch / NeL Patch Painter modifier's 0x1140), write
                  each straight back through encodePatchMesh in place, rebuild the Scene
                  stream, write the whole .max back, and require EVERY stream
                  byte-identical — decode -> encode is the identity, proven BEFORE any
                  topological op exists. Max 3 streams (reconstructed edge tables) are
                  counted and skipped: their edge data is derived at decode.

Gate floors pin the coverage of the graphics folder, the files of --snowballs in none (2026-12-16, the graphics folder of the reference: 8634
files, 7088 base + 1658 modifier copies; a moved workspace fails loud, a grown one not at all;
the 2026-07-29 floors, 6900 + 1500, sat under the 6943 + 1539 of the Tier B survey of the ligo
corpus). Self-skips (exit 77) when the asset workspaces aren't present.
"""

import argparse, concurrent.futures, os, subprocess, sys, re, tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import corpus_folders  # the defaults of the folders and the skip lines

SKIP_CODE = 77
EXE = ".exe" if os.name == "nt" else ""  # the file name suffix of the programs in --bin
OLE_MAGIC = b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1"

SAVE_RE = re.compile(r"^(OK|FAIL) pm-modify-save: (?:no-pm|max3-only, (\d+) skipped|(\d+) base, (\d+) mod, (\d+) max3-skip, (\d+) fail)")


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
    ap.add_argument("--graphics", default=corpus_folders.DEFAULT_GRAPHICS)
    ap.add_argument("--snowballs", default=None,
                    help="also the .max files of this folder, the sources of snowballs: judged as the others and counted "
                         "apart, in no floor (not read without the option)")
    ap.add_argument("--bin", default=corpus_folders.DEFAULT_BIN)
    ap.add_argument("--gate", action="store_true")
    ap.add_argument("--min-base", type=int, default=7088)
    ap.add_argument("--min-mod", type=int, default=1658)
    ap.add_argument("--filter", default=None)
    ap.add_argument("-j", "--jobs", type=int, default=max(1, (os.cpu_count() or 4) - 2))
    args = ap.parse_args()
    # the separators of the system: a tool reads a path that mixes '/' and '\' as another folder and file name
    args.graphics, args.bin = (os.path.normpath(p) for p in (args.graphics, args.bin))

    skip = corpus_folders.skip_missing_folders([(args.graphics, "--graphics")])
    if skip:
        print(skip)
        return SKIP_CODE
    binp = os.path.join(args.bin, "pipeline_max_corpus_test" + EXE)
    skip = corpus_folders.skip_missing_programs([binp])
    if skip:
        print(skip)
        return SKIP_CODE

    try:
        roots = [args.graphics] + ([corpus_folders.require_dir(args.snowballs, "--snowballs")] if args.snowballs else [])
    except corpus_folders.FolderError as e:
        print(e)
        return 2
    print("snowballs: %s" % ("%s (--snowballs)" % roots[1] if args.snowballs else "not read (no --snowballs)"))
    counted = set(enumerate_corpus(roots[:1]))  # the files the floors are of: those of the graphics folder
    files = enumerate_corpus(roots)
    if args.filter:
        files = [f for f in files if args.filter.replace("/", os.sep) in f]
    print("%d ole .max files%s" % (len(files), ", %d of them of --snowballs" % sum(1 for f in files if f not in counted)
                                   if args.snowballs else ""), flush=True)
    if not files:
        what = ".max file" + (" that --filter selects" if args.filter else "")
        print(corpus_folders.skip_no_files(what, [(args.graphics, "--graphics")] + ([(args.snowballs, "--snowballs")] if args.snowballs else [])))
        return SKIP_CODE

    def run(p):
        try:
            # --temp-dir: the corpus tool writes its temporary files to /tmp/ otherwise
            r = subprocess.run([binp, "--temp-dir", tempfile.gettempdir(), "--pm-modify-save-test", p],
                               capture_output=True, text=True, timeout=900)
        except subprocess.TimeoutExpired:
            return (p, None, "", "TIMEOUT")
        return (p, r.returncode, r.stdout, r.stderr)

    tot = {"base": 0, "mod": 0, "max3": 0, "fail": 0}
    floor = {"base": 0, "mod": 0}  # those of the files of the graphics folder, which --min-base and --min-mod are of
    hard_fails = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        for p, rc, out, errout in ex.map(run, files):
            m = None
            for line in out.splitlines():
                mm = SAVE_RE.match(line)
                if mm:
                    m = mm
            if not m or rc != 0 or m.group(1) == "FAIL":
                hard_fails.append((p, "rc=%s %s %s" % (rc, (m.group(0) if m else "no summary"), errout.strip()[:200])))
                continue
            if m.group(2) is not None:
                tot["max3"] += int(m.group(2))
            elif m.group(3) is not None:
                tot["base"] += int(m.group(3))
                tot["mod"] += int(m.group(4))
                if p in counted:
                    floor["base"] += int(m.group(3))
                    floor["mod"] += int(m.group(4))
                tot["max3"] += int(m.group(5))
                tot["fail"] += int(m.group(6))
    print("PM-MODIFY-SAVE: %d files, %d base, %d mod, %d max3-skip, %d fail"
          % (len(files), tot["base"], tot["mod"], tot["max3"], tot["fail"]), flush=True)
    if args.snowballs:
        print("    of the graphics folder, which the floors are of: %d base, %d mod" % (floor["base"], floor["mod"]), flush=True)

    for p, why in hard_fails[:40]:
        print("  FAIL %s : %s" % (p, why))

    ok = not hard_fails and not tot["fail"]
    if args.gate:
        if floor["base"] < args.min_base:
            print("GATE: base %d < floor %d" % (floor["base"], args.min_base)); ok = False
        if floor["mod"] < args.min_mod:
            print("GATE: mod %d < floor %d" % (floor["mod"], args.min_mod)); ok = False
    print("%s pm-encode-corpus" % ("OK" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
