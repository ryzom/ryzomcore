#!/usr/bin/env python3
"""The folders the corpus scripts read besides the graphics folder and the workspace: the reference export and the
smallbanks of the ligo ecosystems.

Each is told to a script by an option; the scripts never take one from another place than they are told. A folder
that is given and missing is an error that names the folder and the option (FolderError; the scripts exit 2 with its
message), as is a smallbank file that is not where the smallbank folder says.

    require_dir(path, option) -> path        FolderError when path is no folder
    smallbank_path(smallbanks, eco)          <smallbanks>/ecosystems/<eco>/smallbank/<eco>.smallbank
    require_smallbanks(smallbanks, ecos, option) -> {eco: path}
                                             FolderError naming the first smallbank that is missing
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
