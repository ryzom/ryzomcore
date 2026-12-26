#!/usr/bin/env python3
"""Lists the files that differ from the reference in one run of the lightmap gate and not in another.

The gate (lightmap_corpus.py) prints one line per file that differs from the reference or fails (SHAPE DIFF, TGA DIFF,
LOG DIFF, TGA MISSING, TGA NO-REF, TEXTURE MISSING, LM FAIL, EXPORT FAIL, HARNESS ERROR, NOT PRODUCED), and counts them
against its budgets. Two runs with the same count can differ by their files; this script reads the output of two runs (as
the script printed it, or as ctest -V logged it) and says, per kind, how many lines each holds and which files only the
second run holds (newly differing) or only the first (no longer differing). A line of one of the kinds that it cannot read
is counted and printed: nothing of it is compared.

  lightmap_runs_compare.py <output of the first run> <output of the second run>
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # the folder of the script, which not every Python puts there
import workspace  # the roots of the projects

# the lines that name a file and its project, "<kind> <file> (<project>": a name may hold spaces and brackets, so that it
# ends where the project does start; and those that name a file by its path
PROJECT_KINDS = ("SHAPE DIFF", "TGA DIFF", "LOG DIFF", "TGA MISSING", "TGA NO-REF", "TEXTURE MISSING", "LM FAIL")
PATH_KINDS = ("EXPORT FAIL", "HARNESS ERROR", "NOT PRODUCED")
KINDS = PROJECT_KINDS + PATH_KINDS
# (ctest -V puts "<test number>: " before each line)
KIND = re.compile(r"^(?:\d+: )?\s*(" + "|".join(re.escape(k) for k in KINDS) + r") ")
IN_PROJECT = re.compile(r"(.+?) \(((?:" + "|".join(workspace.ROOTS) + r")/[^,)]*)[,)]")
BY_PATH = re.compile(r"(.+?\.(?:max|tga|txt))(?:: |$)", re.IGNORECASE)


def read_line(line):
    """What a line of the gate says: (kind, project ("" for a file named by its path), file), (kind, None, line) for a line of
    a kind that is not read, None for another line."""
    line = line.lstrip("\ufeff").rstrip("\r\n")
    m = KIND.match(line)
    if not m:
        return None
    kind, rest = m.group(1), line[m.end():]
    if kind in PROJECT_KINDS:
        n = IN_PROJECT.match(rest)
        return (kind, n.group(2), n.group(1)) if n else (kind, None, line)
    n = BY_PATH.match(rest)
    return (kind, "", n.group(1).replace("\\", "/")) if n else (kind, None, line)


def read(path):
    """({kind: set of (project, file)}, the lines of a kind that are not read) of the output of a run."""
    runs = {k: set() for k in KINDS}
    unread = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            said = read_line(line)
            if said and said[1] is None:
                unread.append(said[2])
            elif said:
                runs[said[0]].add(said[1:])
    return runs, unread


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip())
        sys.exit(2)
    (first, first_unread), (second, second_unread) = read(sys.argv[1]), read(sys.argv[2])
    for kind in KINDS:
        newly = sorted(second[kind] - first[kind])
        gone = sorted(first[kind] - second[kind])
        print("%s: first %d, second %d, newly differing %d, no longer differing %d"
              % (kind, len(first[kind]), len(second[kind]), len(newly), len(gone)))
        for word, items in (("NEW", newly), ("GONE", gone)):
            for project, name in items:
                print("  %s %s%s" % (word, name, " (%s)" % project if project else ""))
    print("lines of these kinds that are not read, and not compared: first %d, second %d" % (len(first_unread), len(second_unread)))
    for word, lines in (("first", first_unread), ("second", second_unread)):
        for line in lines:
            print("  %s: %s" % (word, line))


if __name__ == "__main__":
    main()
