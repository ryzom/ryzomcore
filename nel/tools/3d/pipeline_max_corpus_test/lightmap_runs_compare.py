#!/usr/bin/env python3
"""Lists the files that differ from the reference in one run of the lightmap gate and not in another.

The gate (lightmap_corpus.py) prints one line per file that differs from the reference or fails (SHAPE DIFF, TGA DIFF,
LOG DIFF, TGA MISSING, TGA NO-REF, TEXTURE MISSING, LM FAIL), and counts them against its budgets. Two runs with the
same count can differ by their files; this script reads the output of two runs (as the script printed it, or as ctest
-V logged it) and says, per kind, how many lines each holds and which files only the second run holds (newly
differing) or only the first (no longer differing).

  lightmap_runs_compare.py <output of the first run> <output of the second run>
"""
import re
import sys

KINDS = ("SHAPE DIFF", "TGA DIFF", "LOG DIFF", "TGA MISSING", "TGA NO-REF", "TEXTURE MISSING", "LM FAIL")
# the kind, the file and its project; ctest -V puts "<test number>: " before each line
LINE = re.compile(r"^(?:\d+: )?(" + "|".join(re.escape(k) for k in KINDS) + r") (\S+) \(([^,)]*)")


def read(path):
    runs = {k: set() for k in KINDS}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = LINE.match(line.lstrip("﻿"))
            if m:
                runs[m.group(1)].add((m.group(3), m.group(2)))
    return runs


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip())
        sys.exit(2)
    first, second = read(sys.argv[1]), read(sys.argv[2])
    for kind in KINDS:
        newly = sorted(second[kind] - first[kind])
        gone = sorted(first[kind] - second[kind])
        print("%s: first %d, second %d, newly differing %d, no longer differing %d"
              % (kind, len(first[kind]), len(second[kind]), len(newly), len(gone)))
        for project, name in newly:
            print("  NEW %s (%s)" % (name, project))
        for project, name in gone:
            print("  GONE %s (%s)" % (name, project))


if __name__ == "__main__":
    main()
