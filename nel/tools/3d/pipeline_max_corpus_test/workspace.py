#!/usr/bin/env python3
"""The source folders of the export processes, as the workspace of the build pipeline gives them.

Each project of the workspace (<workspace>/<root>/<project>, the roots of ROOTS) has a directories.py that names its
source folders (ShapeSourceDirectories, AnimSourceDirectories...) and a process.py that lists the processes it runs
(ProcessToComplete). Both are Python, executed here as the build pipeline executes them, so that a folder made by a loop
or by joining names is read as the pipeline reads it. The folders are relative to the graphics folder, written with '/'
and in any letter case; the graphics checkout has them in small letters (resolve). A list may name a folder the graphics
checkout does not have, and a project may need the site of the build to execute: such a folder or project is left out,
and left_out_line says it.

    load(path) -> namespace or None                   a directories.py or process.py executed; None when it fails
    projects(workspace, process=None) -> [(project, directories, process)]
                                                      the projects in the workspace's order ('common/fauna'...), with
                                                      their namespaces; with process, those that run it
    resolve(graphics, folder) -> path or None         the folder in the graphics checkout
    source_folders(graphics, workspace, key, process=None, exports=None) -> [(project, folder, path)]
                                                      the folders the projects give under key, each that is there
    left_out_line(graphics, workspace, sources) -> line
                                                      what source_folders leaves out for the sources of a gate, [(key,
                                                      process)] or [(key, process, exports)]: the line each gate prints
    max_files(path) -> [path]                         the .max files of a folder, by name
    BUILD_FRAME                                       the frame options the build gives the export tools
"""

import collections
import os

ROOTS = ("common", "ecosystems", "continents", "shard")

# The frame the export processes of the build read a scene at (processes/*/1_export.py), as the options of the tools that
# take one: every export_command of the gates has it as the default of its frame argument, which () makes the time the file
# was saved at
BUILD_FRAME = ("--frame", "0")


def _execute(path):
    """(the namespace of a directories.py or process.py executed, None), or (None, why it did not execute)."""
    ns = {}
    try:
        with open(path) as f:
            exec(compile(f.read(), path, "exec"), ns)
    except Exception as e:
        return None, "%s: %s" % (type(e).__name__, e)
    return ns, None


def load(path):
    """The namespace of a directories.py or process.py executed, or None when it is not there or fails to execute."""
    return _execute(path)[0]


def projects(workspace_dir, process=None, not_read=None):
    """[(project, directories namespace, process namespace or None)] of the projects of the workspace that have a
    directories.py that executes, in the order of ROOTS and of the names; with process, only those whose process.py
    executes and lists it in ProcessToComplete. not_read: a list that takes the others, (project, why), those that do
    not run the process apart."""
    out = []
    not_read = [] if not_read is None else not_read
    for root in ROOTS:
        base = os.path.join(workspace_dir, root)
        if not os.path.isdir(base):
            continue
        for name in sorted(os.listdir(base)):
            d = os.path.join(base, name, "directories.py")
            p = os.path.join(base, name, "process.py")
            if not os.path.isfile(d):
                continue
            pns = None
            if process is not None:
                if not os.path.isfile(p):
                    continue
                pns, why = _execute(p)
                if pns is None:
                    not_read.append((root + "/" + name, "process.py: " + why))
                    continue
                if process not in (pns.get("ProcessToComplete") or []):
                    continue
            ns, why = _execute(d)
            if ns is None:
                not_read.append((root + "/" + name, "directories.py: " + why))
                continue
            out.append((root + "/" + name, ns, pns))
    return out


def resolve(graphics_dir, folder):
    """The folder of the workspace (Windows, any letter case) in the graphics checkout, whose folders are in small
    letters (except possibly some file names): the folder in small letters, else as written; None when neither is there
    (stuff/Generique/Decors/Constructions -> stuff/generique/decors/constructions)."""
    folder = folder.replace("\\", "/")
    for cand in (folder.lower(), folder):
        p = os.path.normpath(os.path.join(graphics_dir, cand))  # the separators of the system, not the '/' of the workspace
        if os.path.isdir(p):
            return p
    return None


def source_folders(graphics_dir, workspace_dir, key, process=None, exports=None, not_there=None, not_read=None):
    """[(project, folder as the workspace writes it, path)] of the folders the projects give under key, a list or one
    folder (with process, the projects that run it; with exports, those of them for which exports(directories namespace,
    process namespace) holds), in the order of the projects and of their lists, each that the graphics checkout has.
    not_there and not_read: lists that take what is left out, (project, folder) and (project, why)."""
    out = []
    for project, ns, pns in projects(workspace_dir, process, not_read):
        if exports and not exports(ns, pns):
            continue
        folders = ns.get(key) or []
        for folder in [folders] if isinstance(folders, str) else folders:
            path = resolve(graphics_dir, folder)
            if path:
                out.append((project, folder, path))
            elif not_there is not None:
                not_there.append((project, folder))
    return out


def left_out_line(graphics_dir, workspace_dir, sources):
    """The line a gate prints of what it does not read of its sources, [(key, process)] or [(key, process, exports)]
    (source_folders): the folders the workspace lists that the graphics folder does not have, those that hold no .max file
    (a build makes the folders of its lists), and the projects whose files do not execute, each once. None of them fails a
    gate: the lists of the workspace name folders that are gone. What a gate judges less for it shows in the references
    that are not produced."""
    not_there, empty, not_read = [], [], []
    for source in sources:
        key, process, exports = tuple(source) + (None,) * (3 - len(source))
        empty += [(project, folder) for project, folder, path in
                  source_folders(graphics_dir, workspace_dir, key, process, exports, not_there, not_read) if not max_files(path)]
    parts = [("%d folders of the workspace are not in the graphics folder", not_there), ("%d hold no .max file", empty),
             ("%d projects are not read", not_read)]
    words = []
    for text, items in parts:
        names = list(collections.OrderedDict.fromkeys("%s (%s)" % ((b, a) if items is not not_read else (a, b)) for a, b in items))
        words.append(text % len(names) + (": " + ", ".join(names) if names else ""))
    return "sources left out: " + "; ".join(words)


def max_files(path):
    """The .max files of a folder (any letter case of the extension), by name."""
    return [os.path.join(path, f) for f in sorted(os.listdir(path)) if f.lower().endswith(".max")]
