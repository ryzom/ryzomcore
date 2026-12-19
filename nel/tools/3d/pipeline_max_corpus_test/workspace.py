#!/usr/bin/env python3
"""The source folders of the export processes, as the workspace of the build pipeline gives them.

Each project of the workspace (<workspace>/<root>/<project>, the roots of ROOTS) has a directories.py that names its
source folders (ShapeSourceDirectories, AnimSourceDirectories...) and a process.py that lists the processes it runs
(ProcessToComplete). Both are Python, executed here as the build pipeline executes them, so that a folder made by a loop
or by joining names is read as the pipeline reads it. The folders are relative to the graphics folder, written with '/'
and in any letter case; the graphics checkout has them in small letters (resolve).

    load(path) -> namespace or None                   a directories.py or process.py executed; None when it fails
    projects(workspace, process=None) -> [(project, directories, process)]
                                                      the projects in the workspace's order ('common/fauna'...), with
                                                      their namespaces; with process, those that run it
    resolve(graphics, folder) -> path or None         the folder in the graphics checkout
    source_folders(graphics, workspace, key, process=None) -> [(project, folder, path)]
                                                      the folders the projects give under key, each that is there
    max_files(path) -> [path]                         the .max files of a folder, by name
"""

import os

ROOTS = ("common", "ecosystems", "continents", "shard")


def load(path):
    """The namespace of a directories.py or process.py executed, or None when it is not there or fails to execute."""
    ns = {}
    try:
        with open(path) as f:
            exec(compile(f.read(), path, "exec"), ns)
    except Exception:
        return None
    return ns


def projects(workspace_dir, process=None):
    """[(project, directories namespace, process namespace or None)] of the projects of the workspace that have a
    directories.py that executes, in the order of ROOTS and of the names; with process, only those whose process.py
    executes and lists it in ProcessToComplete."""
    out = []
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
                pns = load(p)
                if not pns or process not in (pns.get("ProcessToComplete") or []):
                    continue
            ns = load(d)
            if ns is None:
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


def source_folders(graphics_dir, workspace_dir, key, process=None):
    """[(project, folder as the workspace writes it, path)] of the folders the projects give under key (with process,
    the projects that run it), in the order of the projects and of their lists, each that the graphics checkout has."""
    out = []
    for project, ns, pns in projects(workspace_dir, process):
        for folder in ns.get(key) or []:
            path = resolve(graphics_dir, folder)
            if path:
                out.append((project, folder, path))
    return out


def max_files(path):
    """The .max files of a folder (any letter case of the extension), by name."""
    return [os.path.join(path, f) for f in sorted(os.listdir(path)) if f.lower().endswith(".max")]
