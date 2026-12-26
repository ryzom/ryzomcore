"""The outputs of one name that more than one source file of a project writes, an asset error the corpus scripts say.

An output of a project comes from one source file. When several source files of a project write an output of one name
into a folder of the project, the project keeps one of them, and which one depends on the order the export takes the
files in (an export script that skips an output newer than its source file keeps the first, one that writes over it the
last). The scripts print every such output as an ASSET ERROR naming the output and all its writers, and say what to
do: give the output one source file.

The cases the graphics folder of the reference export has are listed in same_name_outputs.txt beside the scripts, one
<kind>:<project>:<output>: <writer>; <writer>... per line, the writers relative to the graphics folder in the order of
the corpus; '#' starts a comment. A case the list does not give, or gives with other writers, fails the script's run,
and so does a listed case of a kind the script checks that no longer happens in a run over the whole corpus: the list
can only shrink, and on purpose.

Where a script compares one copy of such an output with the reference, it compares the copy one run of the export
process left in the reference (the first writer's or the last writer's, as the export script of the process goes), so
that the compare matches the reference for as long as the assets have the fault.
"""

import collections
import os

LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "same_name_outputs.txt")

# the kinds of output, by the name the list gives them, and the words of the error
KINDS = collections.OrderedDict([
    ("shape", "the shape"),
    ("shape_coarse", "the shape with a coarse mesh"),
    ("shape_anim", "the default animation"),
    ("lightmap", "the lightmap"),
    ("lightmap_log", "the lightmap log"),
    ("ig", "the instance group"),
    ("skel", "the skeleton"),
    ("swt", "the skeleton weights"),
    ("anim", "the animation"),
    ("cmb", "the collision mesh"),
    ("veget", "the vegetable"),
    ("clod", "the character LOD"),
    ("pacs_prim", "the PACS primitives"),
    ("ligo_zone", "the zone of the ligo export"),
    ("ligo_zoneligo", "the ligo zone of the ligo export"),
    ("ligo_ig", "the instance group of the ligo export"),
    ("ligo_cmb", "the collision mesh of the ligo export"),
])


def source_name(path, graphics):
    """A source file as the errors and the list name it: its path relative to the graphics folder, with '/'."""
    return os.path.relpath(path, graphics).replace("\\", "/")


def named_after_files(kind, extension, files, graphics):
    """The outputs of a process that names the output of a source file after the file, into the folder of its project
    (skel, swt, anim, pacs_prim): [(kind, project, <name of the file><extension>, source)] from files: [(project, path)]
    in the order of the corpus."""
    return [(kind, project, os.path.splitext(os.path.basename(path))[0] + extension, source_name(path, graphics))
            for project, path in files]


def find(written):
    """The outputs more than one source file writes, from written: [(kind, project, output, source)] in the order of the
    corpus (a source may name an output more than once). Names are taken without case, as the folders of the export
    take them. Returns [(kind, project, output, [sources])] in the order of their first writer, the sources in the order
    of the corpus and the output as its first writer names it."""
    groups = collections.OrderedDict()
    for kind, project, output, source in written:
        name, sources = groups.setdefault((kind, project, output.lower()), (output, []))
        if source.lower() not in [s.lower() for s in sources]:
            sources.append(source)
    return [(kind, project, name, sources) for (kind, project, _), (name, sources) in groups.items() if len(sources) > 1]


def first_writers(written):
    """The source whose copy of each output a run of the export leaves where the export skips an output an earlier source of
    the run wrote (the export scripts of the shape and ig processes test the dates of the two files): the first in the
    order of the corpus, {(kind, project, output in lower case): source} from written: [(kind, project, output,
    source)]."""
    first = {}
    for kind, project, output, source in written:
        first.setdefault((kind, project, output.lower()), source)
    return first


def error_line(kind, project, output, sources, compared=None):
    """The ASSET ERROR line of an output several source files write; compared: the source whose copy the script compares
    with the reference, when it compares one."""
    line = ("ASSET ERROR: %s '%s' of %s is written by %d source files (%s): the project keeps the output of one of them, "
            "and which one depends on the order of the export; give the output one source file"
            % (KINDS[kind], output, project, len(sources), "; ".join(sources)))
    if compared:
        line += (" (compared here: the copy of %s, the one a run of the export process leaves in the reference, for as "
                 "long as the assets have the fault)" % compared)
    return line


def read(path):
    """The list: ({(kind, project, output in lower case): [sources]}, None), or (None, the error text) for a line that is
    not <kind>:<project>:<output>: <source>; <source>... with a kind of KINDS and two sources or more."""
    listed = collections.OrderedDict()
    with open(path, encoding="utf-8") as f:
        for number, line in enumerate(f, 1):
            e = line.split("#", 1)[0].strip()
            if not e:
                continue
            parts = e.split(":", 3)
            sources = [s.strip() for s in parts[3].split(";")] if len(parts) == 4 else []
            if (len(parts) != 4 or parts[0] not in KINDS or not parts[1] or not parts[2].strip() or len(sources) < 2
                    or not all(sources)):
                return None, ("%s:%d: '%s' is not <kind>:<project>:<output>: <source>; <source>..., the kind one of %s"
                              % (path, number, e, ", ".join(KINDS)))
            listed[(parts[0], parts[1], parts[2].strip().lower())] = sources
    return listed, None


def check(cases, listed, kinds, complete, compared=None):
    """Says the cases of a run and holds them against the list. cases: those of find; listed: those of read; kinds: the
    kinds the script checks; complete: whether the run covered the whole corpus of the script, without which a listed
    case that does not happen is not known to be gone; compared: {(kind, project, output in lower case): source} of the
    copies the script compares. Returns (the lines to print, the count of failures)."""
    lines = []
    failures = 0
    seen = set()
    for kind, project, output, sources in cases:
        key = (kind, project, output.lower())
        seen.add(key)
        lines.append(error_line(kind, project, output, sources, (compared or {}).get(key)))
        if key not in listed:
            failures += 1
            lines.append("SAME NAME NOT LISTED: %s:%s:%s is not in %s (give the output one source file)"
                         % (kind, project, output, os.path.basename(LIST)))
        elif sorted(s.lower() for s in listed[key]) != sorted(s.lower() for s in sources):
            failures += 1
            lines.append("SAME NAME OTHER WRITERS: %s:%s:%s is listed with the writers %s"
                         % (kind, project, output, "; ".join(listed[key])))
    if complete:
        for key, sources in listed.items():
            if key[0] in kinds and key not in seen:
                failures += 1
                lines.append("SAME NAME GONE: %s:%s:%s is listed and no longer written by more than one source file (take "
                             "it off %s)" % (key[0], key[1], key[2], os.path.basename(LIST)))
    return lines, failures


def report(written, list_path, kinds, complete, compared=None):
    """find and check over the list at list_path, printing the lines; returns the count of failures (one for a list that
    does not read)."""
    listed, error = read(list_path)
    if error:
        print(error)
        return 1
    cases = find(written)
    lines, failures = check(cases, listed, kinds, complete, compared)
    print("    outputs of one name more than one source file of a project writes: %d (%s)"
          % (len(cases), "every one listed" if not failures else "%d failures against the list" % failures))
    for line in lines:
        print("    " + line)
    return failures
