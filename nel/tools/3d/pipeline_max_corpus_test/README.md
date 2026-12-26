# pipeline_max_corpus_test

The corpus scripts of this folder run the headless `.max` exporters over the asset corpus and compare what they write
with a reference export. The ctest gates (`CMakeLists.txt`) run them with fixed floors.

## The folders the gates read

Each folder is given to a script by an option; no script takes one from another place. A folder or file that is given
and not there ends the script with exit code 2 and a line naming it and its option. A missing graphics folder or
workspace skips the test (exit code 77) with a line naming the folder, its option and the cache variable the gate gives
it from. Each script prints the folders it reads.

| CMake cache variable | Option | What it is |
|---|---|---|
| `NEL_CORPUS_GRAPHICS` | `--graphics` | The graphics folder the reference was exported from. |
| `NEL_CORPUS_WORKSPACE` | `--workspace` | The build workspace: the source folders of each process. |
| `NEL_CORPUS_REFERENCE` | `--ref`, `--igref`, `--ref-biped`, `--ref-nonbiped`, `--ref-direct` | The reference export, laid out as the pipeline's export tree (`<group>/<project>/<output folder>`). |
| `NEL_CORPUS_SMALLBANKS` | `--smallbanks` | The folder holding `ecosystems/<eco>/smallbank/<eco>.smallbank`. For an export of the pipeline this is the reference itself; for an export made by the modelling program it is its `_inputs` folder. |
| `NEL_CORPUS_BIPED_REGEN` | `--regen` | The regenerated biped rigs with their `manifest.txt` (`gen_biped_regen.py`), of the regeneration gate. |
| `NEL_CORPUS_SNOWBALLS` | `--snowballs` | The snowballs sources, which `rpo_paint_corpus.py` and `pm_encode_corpus.py` judge as well. Their counts are in no floor. Empty, the default: not read. |
| `NEL_CORPUS_VS2008_BIN` | `--bin` | The programs of the VS2008/Wine build the `*_vs2008` gates run. The other gates run those of the build tree. |

The defaults are the folders under the home folder (`~/ryzomcore_graphics`, `~/ryzomcore_leveldesign/workspace`,
`~/pipeline_export`, `~/biped_regen`, `~/build_vs2008_wine_pipeline/winebin`). The graphics folder defaults to the
environment variable `NEL_GRAPHICS_DIR` instead when it is set at the first configure (the folder the test programs of
the tree read); the cache keeps that value.

A script run by hand without an option takes the same defaults, from `corpus_folders.py`: `NEL_GRAPHICS_DIR` or else
`~/ryzomcore_graphics`, and the folders of `~/pipeline_export` for the references of every kind.

The outputs of a run go into a folder of the run's own in the temporary folder, removed at the end; one given by
`--out`, `--output` or `--workdir` is kept. The folder of each source file is emptied before its export, so a gate never
judges what an earlier run wrote.

The instance group tools read the file of a particle system where the system stores it, in the graphics folder: no
script gives them a particle folder.

The source files of every gate are those of the folders the workspace gives its process (`workspace.py`), read as the
build reads them. A folder the workspace lists may not be in the graphics folder or hold no `.max` file, and a project may
need the site of the build to execute: each gate prints one line, `sources left out`, that names them.

An older reference stays usable by giving its folders. Where two references differ by the generation of the plugin
that made them, a script compares with what it is told and says what it was told. It never guesses.

## What fails a gate

A gate exports every source file of its corpus and compares each output with the reference. Besides an export that fails
and an output that differs, these fail it (`references.py`):

- **A reference no output was compared with**, printed as `NOT PRODUCED <file>`. It is an output the tools do not write
  any more, whatever exit code they ended with. The files are those of the reference itself, so a project or a source folder
  that drops out of the corpus shows here too. A run over a part of the corpus (`--only`, `--filter`, `--project`) does not
  judge it.
- **A count below its floor.** Each gate has a floor of the outputs that are equal to their reference, the count it reached,
  given in `CMakeLists.txt`. A reference without the folders of a kind leaves nothing to compare, and fails by it.
- **A known difference that changed.** A difference a gate knows is listed in its script by the output and by the words of
  the compare (`EXPECTED_DIFFERENCES` of `zone_corpus.py`, `cmb_corpus.py` and `ligo_ig_corpus.py`), with its reason. The
  exit code of the export is judged first. The same output differing in another way fails, and so does one that no longer
  differs, until it is taken off the list. The tools expected to fail on a file are listed the same way
  (`gltf_corpus_expected_failures.txt`, `tool_failures.py`).

The glTF gate compares two routes and no reference: an output only one of them writes fails it, and an output both lose is
seen by its floors, one for each kind of output.

`gates_test.py` runs whole gates on stub programs, a made-up graphics folder, workspace and reference (`gate_stubs.py`), and
holds these rules without a binary or an asset checkout.

## Outputs several source files write

An output of a project comes from one source file. Where several source files of a project write an output of one name
(a shape, a default animation, an instance group, a lightmap, an animation named after two files of one name in two
source folders...), the project keeps one of them, and which one depends on the order of the export: an asset error.
The scripts print each as an `ASSET ERROR` line naming the output and all its writers, and the remedy: give the output
one source file. `same_name_outputs.txt` lists the cases of the graphics folder the reference was made from, one per
line (`same_name.py`); a case the list does not give, or a listed case that is gone, fails the script that checks its
kind, so the list only shrinks, and on purpose.

Where a script compares one copy of such an output with the reference, it compares the copy a run of the export process
left in the reference (the first writer's where the export script skips an output newer than its source file, the last
writer's where it writes over it), so that the compare matches the reference for as long as the assets have the fault.
The script that exports the shapes skips one an earlier file wrote, and with it its lightmaps and their logs, which one
call writes: the lightmap gate compares the shape, the lightmaps and the logs of the first file, and counts those of the
others as `later-copies`.

## Comparing two runs

The lightmap gate prints a line per file that differs from the reference and counts them against its budgets; two runs
with the same counts can differ by their files. `lightmap_runs_compare.py`, given the output of two runs (as printed, or
as `ctest -V` logged it), lists the files that differ in one run and not in the other, per kind of line.

`delta_run.py` compares two builds of one export tool instead of a build and the reference: given two folders of
programs (`--base`, `--new`) and a kind (`shape`, `lmscene`, `ig`, `ligo_ig`, `cmb`, `cmb_ligo`, `anim`, `skel`, `swt`,
`clod`, `veget`, `pacs_prim`, `zone`, `gltf`), it runs the tool of each folder on every file of the corpus of that
kind's gate, with the gate's own enumeration and command line, and compares the two outputs file by file, with the exit
code and the messages of each run. A change that is meant to change no output is proven by a delta run that finds no
difference (exit code 0); the listing says, per file, what differs. A run that exported no file, as when the programs do
not start, proves nothing and ends with exit code 2.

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
- the particle folders (`<project>/ps`), copied by the ps process: the gates read each particle system where its node
  stores it, in the graphics tree, instead;
- the smallbanks (`ecosystems/<eco>/smallbank`): such an export keeps the ones it was made with in `_inputs`.

Every other output folder of the older reference made by the program has the same files in the new reference.

## Stream versions

The export tools write every class of the current version its serializer writes, as the export plugin built on the NeL
of this tree does, which the reference export holds: the vertex buffer header of version 4 and the index buffer of
version 3, CMeshBase of version 10, CWaterShape of version 7 and CZone of version 5. The materials are newer than the
reference's: the tools write CMaterial of version 11, the reference holds version 9, so no shape with a material is
byte-identical to it, and equal ones are counted as equal by their fields. An older export (the plugin of 2004)
holds older versions of them, which every reader reads. The compare modes compare a file of an older version with one of
the current version by their fields, never by their bytes: the older exports hold uninitialised bytes, so a byte
comparison with them means nothing.
