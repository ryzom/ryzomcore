#!/usr/bin/env python3
"""The folders the corpus scripts read besides the graphics folder and the workspace: the reference export, the
particle folders and the smallbanks of the ligo ecosystems.

Each is told to a script by an option; the scripts never take one from another place than they are told. A folder
that is given and missing is an error that names the folder and the option (FolderError; the scripts exit 2 with its
message), as is a smallbank file that is not where the smallbank folder says.

    require_dir(path, option) -> path        FolderError when path is no folder
    particle_folders(graphics, workspace)    [(project, listed folder, full path, exists)]: the PsSourceDirectories of
                                             every project of the workspace, in the graphics folder, in workspace order
    particle_paths(given, graphics, workspace) -> (paths, description)
                                             the folders given (each must exist), or those of particle_folders that
                                             exist; the description says which and why
    smallbank_path(smallbanks, eco)          <smallbanks>/ecosystems/<eco>/smallbank/<eco>.smallbank
    require_smallbanks(smallbanks, ecos, option) -> {eco: path}
                                             FolderError naming the first smallbank that is missing

The particle folders are those the ps process of each project copies its .ps and .shape files from (without their
subfolders) into the project's ps folder of the export; the reference export holds such a copy only for the projects
whose ps process ran, the export made by the modelling program holds none. A listed folder that is not in the graphics
folder holds nothing to copy: the process copies nothing from it and the scripts say it is not there.
"""

import os


class FolderError(Exception):
    """A folder or file a script was told to read and that is not there."""


def require_dir(path, option):
    """The path normalized, when it is a folder; FolderError naming the path and the option otherwise."""
    p = os.path.normpath(path)
    if not os.path.isdir(p):
        raise FolderError("ERROR: %s: no such folder (given by %s)" % (p, option))
    return p


def _load_directories(path):
    ns = {}
    try:
        with open(path) as f:
            text = f.read()
        exec(compile(text, path, "exec"), ns)
    except Exception:
        return None  # the projects whose configuration needs the build site (data_common, shard data) list no particles
    return ns


def particle_folders(graphics, workspace):
    """[(project, listed folder, full path, exists)] for PsSourceDirectories of every project of the workspace."""
    out = []
    seen = set()
    for root in ("common", "ecosystems", "continents", "shard"):
        base = os.path.join(workspace, root)
        if not os.path.isdir(base):
            continue
        for name in sorted(os.listdir(base)):
            d = os.path.join(base, name, "directories.py")
            if not os.path.isfile(d):
                continue
            ns = _load_directories(d)
            if ns is None:
                continue
            for listed in ns.get("PsSourceDirectories") or []:
                full = os.path.normpath(os.path.join(graphics, listed.replace("\\", "/")))
                if full.lower() in seen:
                    continue
                seen.add(full.lower())
                out.append((root + "/" + name, listed, full, os.path.isdir(full)))
    return out


def particle_paths(given, graphics, workspace):
    """(paths, description): the folders given by --ps-path, each required, or the particle folders of the workspace that
    are in the graphics folder."""
    if given:
        paths = [require_dir(p, "--ps-path") for p in given]
        return paths, "%d particle folders given by --ps-path" % len(paths)
    folders = particle_folders(graphics, workspace)
    paths = [full for (proj, listed, full, exists) in folders if exists]
    absent = [listed for (proj, listed, full, exists) in folders if not exists]
    text = "%d particle folders from PsSourceDirectories of the workspace's projects" % len(paths)
    if absent:
        text += " (%d listed folders are not in the graphics folder and hold nothing: %s)" % (len(absent), ", ".join(absent))
    return paths, text


def smallbank_path(smallbanks, eco):
    return os.path.normpath(os.path.join(smallbanks, "ecosystems", eco, "smallbank", eco + ".smallbank"))


def require_smallbanks(smallbanks, ecos, option="--smallbanks"):
    """{eco: smallbank file} for each ecosystem; FolderError naming the first that is missing and the option."""
    out = {}
    for eco in ecos:
        p = smallbank_path(smallbanks, eco)
        if not os.path.isfile(p):
            raise FolderError("ERROR: %s: no such smallbank (the folder holding ecosystems/<ecosystem>/smallbank is given by %s)" % (p, option))
        out[eco] = p
    return out
