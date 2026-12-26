#!/usr/bin/env python3
"""The folders the corpus scripts read besides the graphics folder and the workspace: the reference export and the
smallbanks of the ligo ecosystems; the defaults of every folder option, for a run by hand; and the folders a run writes
into.

Each is told to a script by an option; the scripts never take one from another place than they are told. A folder
that is given and missing is an error that names the folder and the option (FolderError; the scripts exit 2 with its
message), as is a smallbank file that is not where the smallbank folder says.

    DEFAULT_GRAPHICS, DEFAULT_WORKSPACE, DEFAULT_REFERENCE, DEFAULT_BIN, DEFAULT_BIPED_REGEN
                                             the folders of a script run without the option: one rule for every script
    given_by(option)                         the option and the CMake cache variable the ctest gates give it from, as
                                             the lines of the scripts name them
    skip_missing_folders(folders) -> line    the skip line for the folders of [(path, option)] that are not there, each
                                             with its option and cache variable; None when every one is there
    skip_missing_file(folder, option, relative) -> line
                                             the skip line for a file of a folder when the folder or the file is not
                                             there; None when it is
    skip_missing_programs(programs) -> line  the skip line for the programs that are not built (the folder --bin gives)
    skip_no_files(what, folders) -> line     the skip line for folders that hold no file to run on
    require_dir(path, option) -> path        FolderError when path is no folder
    smallbank_path(smallbanks, eco)          <smallbanks>/ecosystems/<eco>/smallbank/<eco>.smallbank
    require_smallbanks(smallbanks, ecos, option) -> {eco: path}
                                             FolderError naming the first smallbank that is missing
    fresh_folder(path) -> path               the folder, made and empty: what it holds after an export is what that export
                                             wrote
    run_folder(given, name) -> path          the folder the outputs of a run go under: the one given, or one of the run's own
                                             in the temporary folder, removed when the script ends
"""

import atexit
import os
import shutil
import tempfile

HOME = os.path.expanduser("~")

# The folders of a script run by hand without the option. The graphics folder is the one the environment variable
# NEL_GRAPHICS_DIR names, the folder the test programs read, when it is set (as CMakeLists.txt takes it for the gates).
DEFAULT_GRAPHICS = os.environ.get("NEL_GRAPHICS_DIR") or os.path.join(HOME, "ryzomcore_graphics")
DEFAULT_WORKSPACE = os.path.join(HOME, "ryzomcore_leveldesign", "workspace")
DEFAULT_REFERENCE = os.path.join(HOME, "pipeline_export")
DEFAULT_BIN = os.path.join(HOME, "ryzomcore", "build", "nel-pipeline", "bin")
DEFAULT_BIPED_REGEN = os.path.join(HOME, "biped_regen")  # what the script of gen_biped_regen.py made


class FolderError(Exception):
    """A folder or file a script was told to read and that is not there."""


# The CMake cache variable the ctest gates give each folder option from (CMakeLists.txt beside the scripts). The gates
# give no other option from the cache.
CACHE_VARIABLES = {
    "--graphics": "NEL_CORPUS_GRAPHICS",
    "--workspace": "NEL_CORPUS_WORKSPACE",
    "--ref": "NEL_CORPUS_REFERENCE",
    "--igref": "NEL_CORPUS_REFERENCE",
    "--ref-biped": "NEL_CORPUS_REFERENCE",
    "--ref-nonbiped": "NEL_CORPUS_REFERENCE",
    "--ref-direct": "NEL_CORPUS_REFERENCE",
    "--smallbanks": "NEL_CORPUS_SMALLBANKS",
    "--regen": "NEL_CORPUS_BIPED_REGEN",
    "--snowballs": "NEL_CORPUS_SNOWBALLS",
}


def given_by(option, variable=None):
    """'--graphics; the ctest gates give it from the CMake cache variable NEL_CORPUS_GRAPHICS', or the option alone (or
    the text that says where the folder came from) when the gates give it from no cache variable. The variable is that of
    CACHE_VARIABLES unless given ('': an option of the script that the gates do not give)."""
    if variable is None:
        variable = CACHE_VARIABLES.get(option)
    if not variable:
        return option
    text = "%s; the ctest gates give it from the CMake cache variable %s" % (option, variable)
    if option == "--graphics":
        text += ", a run without the option takes the environment variable NEL_GRAPHICS_DIR"
    return text


def _folder_text(path, option):
    return "%s (%s)" % (os.path.normpath(path) if path else "no folder given", given_by(option))


def skip_missing_folders(folders):
    """The skip line for the folders of [(path, option)] that are not there, each with what gave it; None when every one
    is there."""
    missing = [_folder_text(p, o) for (p, o) in folders if not (p and os.path.isdir(p))]
    if not missing:
        return None
    return "SKIP: no such folder: " + ", ".join(missing)


def skip_missing_file(folder, option, relative):
    """The skip line for a file of a folder given by an option, when the folder or the file is not there; None when the
    file is there."""
    skip = skip_missing_folders([(folder, option)])
    if skip:
        return skip
    path = os.path.normpath(os.path.join(folder, relative))
    if os.path.isfile(path):
        return None
    return "SKIP: no such file: %s (in %s)" % (path, _folder_text(folder, option))


def skip_missing_programs(programs):
    """The skip line for the programs of the list that are not built; None when every one is there."""
    missing = [os.path.normpath(p) for p in programs if not os.path.isfile(p)]
    if not missing:
        return None
    return "SKIP: not built: %s (the folder is given by --bin)" % ", ".join(missing)


def skip_no_files(what, folders):
    """The skip line for folders [(path, option)] that are there and hold no file to run on: 'SKIP: no <what> in ...'."""
    return "SKIP: no %s in %s" % (what, ", ".join(_folder_text(p, o) for (p, o) in folders))


def require_dir(path, option, variable=None):
    """The path normalized, when it is a folder; FolderError naming the path and the option (given_by) otherwise."""
    p = os.path.normpath(path)
    if not os.path.isdir(p):
        raise FolderError("ERROR: %s: no such folder (given by %s)" % (p, given_by(option, variable)))
    return p


def smallbank_path(smallbanks, eco):
    return os.path.normpath(os.path.join(smallbanks, "ecosystems", eco, "smallbank", eco + ".smallbank"))


def require_smallbanks(smallbanks, ecos, option="--smallbanks"):
    """{eco: smallbank file} for each ecosystem; FolderError naming the first that is missing and the option."""
    out = {}
    for eco in ecos:
        p = smallbank_path(smallbanks, eco)
        if not os.path.isfile(p):
            raise FolderError("ERROR: %s: no such smallbank (the folder holding ecosystems/<ecosystem>/smallbank is given by %s)"
                              % (p, given_by(option)))
        out[eco] = p
    return out


def fresh_folder(path):
    """Makes the folder and empties it: a script that reads back what an export wrote into a folder must not find there
    what an earlier run, or an earlier build, left under the same name."""
    if os.path.isdir(path):
        shutil.rmtree(path)
    os.makedirs(path)
    return path


def run_folder(given, name):
    """The folder the outputs of a run go under: the folder given by an option, kept, or (given None) one named after
    the script and its process in the temporary folder, emptied (a number of a process comes back) and removed when the
    script ends."""
    if given:
        os.makedirs(given, exist_ok=True)
        return os.path.normpath(given)
    path = fresh_folder(os.path.join(tempfile.gettempdir(), "%s.%d" % (name, os.getpid())))
    atexit.register(shutil.rmtree, path, True)
    return path
