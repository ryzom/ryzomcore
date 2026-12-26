#!/usr/bin/env python3
"""What a gate holds against its reference besides the contents of the outputs: that every file of the reference was
compared with an output, that a known difference is the one that is listed, and that as many outputs are equal as were.

A reference file no output was compared with is an output the export does not write any more (NOT PRODUCED): a compare that
starts from the outputs never sees it. A difference a gate knows is listed by its output with the words the compare says of
it: the same output differing in another way is a new difference, and one that no longer differs is said, so that the
list only shrinks. A floor says that something was compared at all: a reference without the folders of a kind, or files
that are not read, leave no difference behind.

    reference_files(ref, folders) -> {path: name}     the files of the folders [(folder pattern under ref, extension)], by
                                                      their names relative to ref with '/'
    not_produced(files, compared) -> [name]           those of reference_files not among the paths compared
    not_produced_lines(missing, complete) -> [line]   the count and a line each; of a run that is not over the whole corpus
                                                      (complete False) the count is not known
    listed_differences(found, listed, complete) -> (as listed, others, gone)
                                                      the outputs {key: the words of the compare} that differ held against
                                                      the list of the same form
    below_floor(what, count, floor) -> line or None   the line of a count that is below its floor
"""

import collections
import glob
import os

SHOWN = 40  # the references not produced that are printed by name


def reference_files(ref, folders):
    """{path as normcase gives it: name relative to ref with '/'} of the files of the folders [(pattern of the folder
    under ref, with '/' and '*' for any folder, extension)], by name. The folders are found in the reference itself, not
    from the sources of the run: a project that is no longer read is one whose references have no output."""
    out = collections.OrderedDict()
    for pattern, extension in folders:
        for folder in sorted(glob.glob(os.path.join(glob.escape(ref), *pattern.split("/")))):
            if not os.path.isdir(folder):
                continue
            for f in sorted(os.listdir(folder)):
                if f.lower().endswith(extension):
                    path = os.path.join(folder, f)
                    out[_key(path)] = os.path.relpath(path, ref).replace("\\", "/")
    return out


def _key(path):
    return os.path.normcase(os.path.abspath(path))


def not_produced(files, compared):
    """The names of the reference files (reference_files) that are not among the paths an output was compared with."""
    seen = set(_key(p) for p in compared if p)
    return [name for path, name in files.items() if path not in seen]


def not_produced_lines(missing, complete):
    """The lines of the references not produced: their count and each by name (the first SHOWN)."""
    if not complete:
        return ["references not produced: not known (the run is not over the whole corpus)"]
    lines = ["references not produced: %d" % len(missing)] + ["NOT PRODUCED %s" % name for name in missing[:SHOWN]]
    if len(missing) > SHOWN:
        lines.append("... and %d more" % (len(missing) - SHOWN))
    return lines


def listed_differences(found, listed, complete):
    """The outputs that differ from their reference, found: {key: what the compare says}, held against the list of the
    differences known, listed: {key: what the compare says}: (those that differ as listed, those that differ and are not
    listed or differ in another way, those listed that do not differ), the keys of each sorted. Of a run that is not
    over the whole corpus (complete False) a listed output that does not differ is not known to be gone."""
    as_listed = sorted(k for k in found if k in listed and found[k] == listed[k])
    others = sorted(k for k in found if k not in listed or found[k] != listed[k])
    gone = sorted(k for k in listed if k not in found) if complete else []
    return as_listed, others, gone


def below_floor(what, count, floor):
    """The line of a count that is below its floor, None when it is not."""
    return "GATE: %d %s, at least %d expected" % (count, what, floor) if count < floor else None
