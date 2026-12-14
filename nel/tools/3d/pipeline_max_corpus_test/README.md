# pipeline_max_corpus_test

The corpus scripts of this folder run the headless `.max` exporters over the asset corpus and compare what they write
with a reference export. The ctest gates (`CMakeLists.txt`) run them with fixed floors.

## The folders the gates read

Each folder is given to a script by an option; no script takes one from another place. A folder or file that is given
and not there ends the script with exit code 2 and a line naming it and its option. A missing graphics folder or
workspace skips the test (exit code 77). Each script prints the folders it reads.

| CMake cache variable | Option | What it is |
|---|---|---|
| `NEL_CORPUS_GRAPHICS` | `--graphics` | The graphics folder the reference was exported from. |
| `NEL_CORPUS_WORKSPACE` | `--workspace` | The build workspace: the source folders of each process, and the particle folders. |
| `NEL_CORPUS_REFERENCE` | `--ref`, `--igref`, `--ref-biped`, `--ref-nonbiped`, `--ref-direct` | The reference export, laid out as the pipeline's export tree (`<group>/<project>/<output folder>`). |
| `NEL_CORPUS_SMALLBANKS` | `--smallbanks` | The folder holding `ecosystems/<eco>/smallbank/<eco>.smallbank`. For an export of the pipeline this is the reference itself; for an export made by the modelling program it is its `_inputs` folder. |

The defaults are the folders under the home folder the scripts used before (`~/ryzomcore_graphics`,
`~/ryzomcore_leveldesign/workspace`, `~/pipeline_export`).

The particle folders (`--ps-path`, repeatable) are, by default, the folders of `PsSourceDirectories` of the workspace's
projects in the graphics folder. The ps process copies its `.ps` and `.shape` files from them, without subfolders, into
the ps folder of each project. A listed folder that is not in the graphics folder holds nothing and is named as such.

An older reference stays usable by giving its folders. Where two references differ by the generation of the plugin
that made them, a script compares with what it is told and says what it was told. It never guesses.

## What a reference made by the modelling program lacks

The reference export made by running the export processes in the modelling program (the reference since 2026-12-14)
holds what those processes write. It does not hold what the pipeline's host steps write. A gate that needs one of these
outputs must be given it, and fails naming the folder otherwise:

- the continents' zone folders (`continents/<c>/zone`): `land_export` builds them from the ligo bricks;
- the continents' `rbank_cmb_export` copies of the ecosystems' ligo collision meshes (only `continents/indoors` has its
  own, from the rbank process);
- the `_fat` skeletons of `common/characters/skel`, which the skel process copies from the database ("Export skel
  directly");
- the coarse mesh textures (`nel_coarse_mesh_*.tga` in `shape_with_coarse_mesh`), built by the build step of the shape
  process;
- the particle folders (`<project>/ps`), copied by the ps process: the gates read the particle systems from the
  `PsSourceDirectories` folders of the graphics tree instead;
- the smallbanks (`ecosystems/<eco>/smallbank`): such an export keeps the ones it was made with in `_inputs`.

Every other output folder of the older reference made by the program has the same files in the new reference.
