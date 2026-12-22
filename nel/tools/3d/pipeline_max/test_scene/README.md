# test_scene: the always-run test scene of the .max tools

`test_scene.max` is one small scene file of version 9 of the modelling program. The always-run tests of the `.max`
library (`pipeline_max`), the headless exporters and the NeL Material Editor read it. It holds, in 271 nodes, a case
of each kind those tools must read: plain and special shapes, materials and map placements, LOD lists, lights,
collision, NeL objects, bones and skins, morphs, animation, patches and the NeL node properties. Every case is made on
purpose, and every message the tools print for it is listed below.

The file was made from nothing by `test_scene.ms`, in the program, with the NeL plugins and scripts installed. Its
stored NeL Material definition is byte for byte the one 6,500 corpus files hold. It
was then saved by `pipeline_max_clean_saver` (see "Saver records"). It is test input: a test that edits it
works on a copy.

## Files

| File | Bytes | SHA-256 |
|---|---|---|
| `test_scene.max` | 3,235,840 | `D1B2469A41C8FB6502C22CA70B64301E70B061F141FF3CCFE44AE886466AD375` |
| `test_scene.ms` | 91,946 | `EBF4A17D98326FBBDE933E1793AE37310F48BD2D167DE7860A3BAF4A984E54B8` |

`test_scene.ms` is the script exactly as it ran for this file. The intermediate file it also saves,
`test_scene_step_slot.max`, is not kept here.

## What it holds

19 groups of the script, 171 items, 271 nodes:

| Group | Cases |
|---|---|
| names | names that differ by case (`CaseTwin`, `casetwin`), a name used twice (`dupname`), names outside ASCII, radial normal pivots (`rn_mesh_*`), an application data entry no property reads (`entry_unread`) |
| geometry | a box with a material (`box_plain`), an Editable Poly, a Multi/Sub-Object at the top level, water, MRM, nodes flagged not to export and hidden, vertex colours, a vegetable (`veget_a`), a wind tree, a remanence (`rem_a`), an Unwrap UVW modifier, a collision mesh outside any group, three nodes on the program's default controllers (`dflt_*`) |
| splines | a circle, a shape under Edit Spline, open and closed lines, a shape without a vertex |
| transforms | rotation with non-uniform scale in every form (`case_A` to `case_G`), an object offset, an XForm gizmo, a UVW Map gizmo, a collision mesh and a PACS box turned and scaled |
| standard, following | Standard materials: values, opacity and specular maps, shared materials and maps, nested and empty Multi/Sub-Object slots, a Blend, a Checker, a Phong shader, a material kept in a sample slot |
| nel | NeL Materials: every shader, alpha, light map, water, multitexturing, empty slots, the NeL Multi Bitmap, animated parameters and On/Off controllers, vertex colours, names outside ASCII, Reflect/Refract and Mix maps |
| placements_nel, placements_standard | one plane per map placement (`uv_*`, and `uvs_*` on Standard materials): offset, tiling, angles, mirror, tile off, UVW axes, real-world scale, crop, map channel, Environ, planar, noise, a slot on another slot's channel, texture matrix, shared maps, animated offsets |
| lod | LOD lists (`lod_*_lister`): turned, scaled, mirrored and offset levels, levels under parents, one level in two lists, coarse and MRM levels, a name that names no node, a skinned lister, a lightmapped one, a lister with a Morpher |
| lights | omni, spot and directional lights, targets, ambient, switched off, animated, an exclusion list, the NeL Light modifier, a hidden light and a light on a hidden layer |
| collision | collision meshes, PACS boxes and cylinders (animated, under a modifier, triggers, hidden), portals and clusters of the instance group `TestScene` |
| nelobjects | particle systems, flares, wave makers, cameras, dummies, a Link Constraint, the instance rows |
| bones, skin, morph | a plain bone hierarchy under `Bip01` (no biped) with bone scale references and the swt rows and modifier; four skins (three with explicit weights, one by envelopes); Morphers with built channels (`morph_base`, and the LOD lister `lod_morph_lister`) |
| animation | node animation with a note track, automatic animation, an SSS track, an Euler XYZ rotation the anim tool does not read |
| patches | the ligo brick `1_AA`, a frozen neighbour, a ligo marker, a patch under an XForm |
| rows | the property table's stored defaults; clusterize off for the group's members outside the clusters |

Every row of the NeL property table except `interface.file` is stored off its default on some node.

## What each tool prints (exit codes and messages)

Three tools exit 1 on the whole file, the others 0. The shape export exits 1 because it builds no shape for five nodes
(the Circles `Circle01` and `spline_edit`, `line_empty`, the wave makers `wave_a` and `wave_plain`: one ERROR line each).
The glTF converter exits 1 for the same five nodes and for one more, a LOD node two lister nodes share (an ERROR line
too), and `mesh_export` exits 1 for the shape it does not write from that glTF, the one of `lod_shared_lister_b`. The
direct exporters write 179 outputs (165 shapes, 3 coarse shapes, 1 shape animation, the light map scene, `.skel`,
`.anim`, `.swt`, `.clod`, `.veget`, `.ig`, 2 `.cmb`, `.pacs_prim`); the glTF route writes 178 of them alike, and not
`lod_shared_lister_b.shape`: its LOD node `lod_shared_l1` is a LOD node of `lod_shared_lister_a` too, and the glTF
carries a LOD mesh once, in the space of one lister. That shape comes from the `.max` file. The lines
below are what the file is meant to make the tools say; any other line is a change. Counting lines (`EXPORTED`,
`LIGHTMAP`, `LMSCENE`, `GLTF`, `SKIPCLASS`, the bones of the skeleton) are not listed.

| Tool | Exit | Writes | Lines, and the case each comes from |
|---|---|---|---|
| `pipeline_max_export_shape` | 1 | 168 shapes (165, and 3 coarse), 1 shape animation, the light map scene | the ASSET ERROR below; the radial normal, spline, material and placement WARNINGs and NOTEs below; one `ERROR: node '...': its shape is not built` for each of `Circle01`, `spline_edit`, `line_empty`, `wave_a` and `wave_plain` (they set the exit code); `multilod 'lod_missing_lister': slave LOD 'lod_none' not found`; `SKIP shape 'wave_a'` and `'wave_plain'`: wave maker not implemented; `Skin of 'skin_envelope' ... weighted by envelopes`; `lightmap light 'light_anim' without inline color param`; `mesh extraction ... not implemented` for the light and camera targets, the two flares and the two wave makers |
| `pipeline_max_export_skel` | 0 | `test_scene.skel` (5 bones) | none |
| `pipeline_max_export_anim` | 0 | `test_scene.anim` | `node anim_euler: its rotation controller (Euler XYZ) is animated, ... no rotation track` |
| `pipeline_max_export_swt` | 0 | `test_scene.swt` | none |
| `pipeline_max_export_clod` | 0 | `skin_clod.clod` | none |
| `pipeline_max_export_veget` | 0 | `veget_a.veget` (888 bytes) | none |
| `pipeline_max_export_ig` | 0 | `TestScene.ig` | none |
| `pipeline_max_export_cmb` | 0 | `TestScene.cmb`, `unknown_ig.cmb` (the collision mesh outside any group) | none |
| `pipeline_max_export_pacs_prim` | 0 | `test_scene.pacs_prim` | `PACS primitive 'pacs_cyl_anim': its size is animated; the size at tick 0 is exported` |
| `pipeline_max_export_gltf` | 1 | `test_scene.gltf`, `.bin` | the shape export's lines (its `ERROR: node ...: its shape is not carried` for the same five nodes), and: `ERROR: node 'lod_shared_l1': its level in the shape of 'lod_shared_lister_b' is not carried: it is a LOD node of 'lod_shared_lister_a' too, ...`; `node 'dummy_link': its transform controller Link Constraint (0x873fe764, 0xaabe8601) is not read; no position, rotation or scale used`; `the entry 1423062999 ... is carried as it is stored (nel_props_raw)`; the anim export's line; `SKIP shape 'wave_a'` and `'wave_plain'`; the PACS line |
| `mesh_export` (from the glTF) | 1 | 178 outputs: the 179 of the direct exporters but `lod_shared_lister_b.shape` | the ASSET ERROR; `ERROR: ...: the shape of the node 'lod_shared_lister_b' is not written: its LOD node 'lod_shared_l1' is a LOD node of another node too, ...`; the `lod_missing_lister` line |
| `pipeline_max_export_zone`, direct | 0 | `test_scene.zone` (the brick `1_AA`) | none |
| `pipeline_max_export_zone --ligo`, on copies named `zonematerial-test-1_aa.max` and `zonespecial-test.max` | 0 | `.zone` and `.ligozone` of the brick | none |

The messages, by case:

- **ASSET ERROR, a name that two nodes have.** An ASSET ERROR line sets no exit code.
  - `Bip01 Head`'s bone scale reference names `Bip01 Head_ref_scale`, which two nodes have by case.
- **Radial normals, two WARNINGs of `rn_mesh_c`.** Smoothing group 30 names the pivot `rn_none`, which no node has: its
  normals point away from the origin of the object. Group 31 names `casetwin`, which two nodes have by case: the nearest
  is taken.
- **Splines.** `shape-class 'Circle01' / 'spline_edit' — a Circle (radius 0.5, 6 interpolation steps) is not built`,
  with the reason (the triangles of the cap the reference exporter plugin writes are chosen among equal ones by the
  last bits of the program's arithmetic, which the export does not reproduce), and `shape-class 'line_empty' — no spline
  data decoded` (a WARNING each, then the ERROR of the shape that is not built, which sets the exit code of the shape
  export): what the mesh evaluation leaves out. The wave makers `wave_a` and `wave_plain` are the same: `SKIP shape`,
  then that ERROR. The open lines give empty shapes and the closed `Line06` a capped
  one, without a message.
- **Materials:**
  - `std_spec`: specular texture cube not implemented;
  - `multi_a` with 6/7 sub materials: the empty slot;
  - `multi_nested` and `blend_mtl`: unhandled material class (std fallback);
  - `std_checker`: diffuse texmap class not supported;
  - `nel_reflect`: its Reflect/Refract map is read as a cube map, made with the default source Automatic and no
    bitmap names. Two WARNINGs: the cube that the program renders from the scene is not exported (the cube is built
    from the bitmap names), and the cube texture has no file names. Texture slot 2 exports a cube texture whose six
    faces are file textures without a file name, which is what the reference exporter plugin makes of six empty names;
    of the null names of a map as made, which this one has, it makes no shape;
  - `nel_mix`: texmap class not supported.
- **Placements, one line per map.**
  - NOTEs, for what the reference exporter also leaves out: `uv_mirror`, `uv_environ`, `uv_environ_screen_wu`,
    `uv_planar`.
  - WARNINGs, for what only this export leaves out, or what it bakes: `uv_uvw_vw`, `uv_uvw_wu`, `uv_realworld`,
    `uv_noise`, `uv_slot2_shared_channel`, and the animated offsets of `uv_anim0`, `uv_anim5` and `uvs_anim0`.
  - `uv_slot_alone` is baked as the file says, without a message, and differs from the 2014 plugin's shape by design.

## Sizes

- `test_scene.max`: 3,235,840 bytes.
- Its streams: Scene 3,106,268; Config 45,895; ClassData 712; DllDirectory 2,662; VideoPostQueue 52;
  ClassDirectory3 5,478; SummaryInformation 32,476; DocumentSummaryInformation 13,996.
- The exports of the whole file:
  - `test_scene.gltf` 2,326,755 and `.bin` 206,056;
  - the light map scene 845,126;
  - `test_scene.zone` 20,521;
  - `TestScene.ig` 2,352;
  - `test_scene.skel` 973;
  - `test_scene.anim` 793;
  - `veget_a.veget` 888.

## The ligo brick `1_AA` sits off the origin

`1_AA` is a NeL patch of 160 x 160 m in 2 x 2 segments: four patches of 80 m with 16 x 16 tiles each (5 m tiles). It
stands at (400, 400): its cell corners lie on the 160 m grid at 320 and 480, and one vertex lies in the middle of each
cell edge, off the grid. That middle vertex is what the zone template needs. Each cell edge must have a vertex
inside it, so that no step of the boundary joins two grid vertices of different cells (`nel/src/ligo/zone_template.cpp`).

The template counts cells from the grid origin. So the brick's `.ligozone` has a 3 x 3 mask with one cell set, (2, 2)
("filled: no"). The corpus's bricks sit at the origin, with a 1 x 1 mask, filled. A test that needs a brick as the
build places them takes a corpus brick, or moves this one to the origin in memory. The file is not changed for it.

`1_AA` has no `ligo.use_bounding_box` entry, so the template path is the one exercised. The frozen neighbour `2_AA`
has the entry, as the corpus's converted bricks have. The zone tool's ligo mode chooses its protocol by the file name,
so a ligo test copies the file as `zonematerial-<material>-<name>.max` or `zonespecial-<name>.max`.

## How to make the file again

1. **In the machine.** Run `test_scene.ms` in version 9 of the modelling program with the NeL plugins and NeL scripts installed. The script
   installs and loads none of its own.
   - It writes into `C:\temp\nel_probe\H_test_scene\`, and refuses to run if `test_scene.max` is already there.
   - It saves `test_scene.max` at frame 0, then `test_scene_listing.txt` and `log.txt`. It also exports the shapes
     with the machine's own export plugin into `export\`; these are for comparison only, and not kept here.
   - It shows no dialog.
   - The log must end with `items made 171, not made 0` and `H_test_scene finished`, with no `NOT MADE`, `CHECK` or
     `WARNING` line.
2. **On the host, the saver records:**

       pipeline_max_clean_saver test_scene.max

   It must say `WRITTEN` (saver record, creator record, 2 summary lines, no times), and
   `pipeline_max_clean_saver --check test_scene.max` then `CLEAN`.
3. **The checks:**
   - `pipeline_max_corpus_test <file> --parse --temp-dir <dir>` on the file before and after step 2: both parse,
     every stream.
   - Every tool of the table above on the file: the exit codes and lines as listed, and the glTF route writing every
     output but `lod_shared_lister_b.shape` as the direct exporters do.

## Saver records

At each save the program writes into the file who made it and who saved it last: the user name, the computer name
and its licence, in two records of the Config stream, and the user and computer names again into the stream
`\x05DocumentSummaryInformation`, property 13, as "User Name=..." and "Computer Name=..." under "Render Data".
`pipeline_max_clean_saver` (`pipeline_max/tool_stamp.h`) writes the generic ones. In both files of this folder the two
records and the two lines name `Ryzom Core` on `RYZOMCORE` with no licence, the directory holds no times, and
`pipeline_max_clean_saver --check` says `CLEAN`.

The two text files of this folder hold no user or computer names, user folders or e-mail addresses. The paths they
contain belong to the machines, not to a person:

- the probe's output folder `C:\temp\nel_probe\H_test_scene\`;
- the texture folder `R:\graphics\test_scene\`, which the scene's maps name.

The textures themselves are not part of the scene. The NeL Material Editor reports them as not found.

## A file saved at frame 50: `keyed_default_50.max`

| File | Bytes | SHA-256 |
|---|---|---|
| `keyed_default_50.max` | 233,472 | `EF60700350963ED1F8C413683B922FC4D38338FD5CCF6EF8A9B771DB4AA04CD3` |

The file of the probe `P_keyed_default` (2026-12-08, version 9 of the program) that was saved with the time slider at
frame 50, then written by `pipeline_max_clean_saver` as above. The probe made five boxes from nothing, each on a Bezier Position, a TCB Rotation and a Bezier
Scale controller, in an animation range of 0 to 100 frames at 30 frames a second, and saved the scene at frame 50 and
then at frame 0. The two files differ in their Config stream in the time only (leaf 0x0070 of container 0x20b0: 8000
and 0 ticks), and in the stored values of the controllers that have keys (chunks 0x2503, 0x2504, 0x2505, with the
interval 0x2500 they hold for: 8000 to 8000, and 0 to 0). The tests read the time of the file and the values of its
controllers at frames 0, 50 and 100 here, and compare them with what the program printed of them before the saves
(the bits of each float, in hex):

| Node | Keys | Frame 0 | Frame 50 | Frame 100 |
|---|---|---|---|---|
| `K1_prekey` | none | position `40800000 40a00000 40c00000`, rotation `0 0 bf000000 3f5db3d7`, scale `3f99999a 3f4ccccd 3f800000` | the same | the same |
| `K2_twokeys` | position, rotation and scale at frames 0 and 100 | position `3f800000 0 0`, rotation `0 0 bdb27eb5 3f7f069e`, scale `3f800000` (x3) | position `40000000 0 0`, rotation `0 0 bed8616c 3f6803c9`, scale `3fc00000` (x3) | position `40400000 0 0`, rotation `0 0 bf3504f4 3f3504f3`, scale `40000000` (x3) |
| `K3_key100` | position and scale at frames 0 and 100 | position `40c00000 0 0`, scale `3f000000` (x3) | position `40c00000 40000000 0`, scale `3f800000` (x3) | position `40c00000 40800000 0`, scale `3fc00000` (x3) |
| `K4_editoff` | position and scale at frames 0 and 100 | position `41100000 3f800000 0`, scale `3e800000` (x3) | position `41100000 40600000 0`, scale `3ec00000` (x3) | position `41100000 40c00000 0`, scale `3f000000` (x3) |
| `K5_nokeys` | none | position `41400000 0 0`, rotation `bd1c3301 be41d9eb be750aa1 3f7398af`, scale `3f666666 3f4ccccd 3f333333` | the same | the same |

The rotations are the controller's value, in the convention the file stores (the inverse of the turn of the node).
`K3_key100` and `K4_editoff` have no key on their rotation: the identity at every frame.

## Values of keys: `key_values.txt`

The keys of 78 controllers as a `.max` file stores them, and the values the modelling program gives of them at some
times, in numbers only: the test data of `KeysGiveTheValuesTheProgramGave` (`pipeline_max_corpus_test`), from the probe
`P_key_eval` (2026-12-22, version 9 of the program). The first lines of the file say its format. The controllers named
"graphics data" have the keys of files of the graphics folder on which nothing was fitted; those named "made up" have the
tangent, interpolation and out-of-range types no file of it has. `within` is what the interpolation of the library
(`builtin/key_interpolation.h`) reaches: 0 where it gives the value to the bit.

`unordered_keys.h` puts the keys of a loaded scene out of the order of their times: the library evaluates every controller
of the two scenes here at every time, and the tests of what the tools do with a value they do not read need one.
