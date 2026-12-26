FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_corpus_test
	${SRCS}
	${HDRS}
	)

TARGET_LINK_LIBRARIES(pipeline_max_corpus_test
	pipeline_max_export_common
	pipeline_max
	NeL::misc
)

NL_DEFAULT_PROPS(pipeline_max_corpus_test "NeL, Tools, 3D: Pipeline Max Corpus Test")
NL_ADD_RUNTIME_FLAGS(pipeline_max_corpus_test)

INSTALL(TARGETS pipeline_max_corpus_test RUNTIME DESTINATION bin COMPONENT toolsmisc)

# Unit tests of the .max write foundations: synthetic chunk-level edits and the document save
# helper on the in-repository sample (always on, no corpus needed), and the comparison of a tool's save
# with its input (pipeline_max/tool_save_compare.h) the material write gate makes; and a mesh given to a node in place of
# its object (pipeline_max/node_mesh.h), with the text form of the tool that does it; and the paths the export opens a file
# by, stored in place of another (pipeline_max/stored_paths.h).
IF(COMMAND add_test_executable)
	add_test_executable(pipeline_max_write_test
		unit/pipeline_max_write.test.cpp
		unit/pipeline_max_scene_edits.test.cpp
		unit/pipeline_max_tool_stamp.test.cpp
		unit/pipeline_max_summary_thumbnail.test.cpp
		unit/pipeline_max_tool_save_compare.test.cpp
		unit/pipeline_max_node_mesh.test.cpp
		unit/pipeline_max_stored_paths.test.cpp
		../pipeline_max_node_mesh/mesh_text.cpp
		../pipeline_max_node_mesh/mesh_text.h
	)
	target_link_libraries(pipeline_max_write_test
		PRIVATE
		pipeline_max_export_common
		pipeline_max
		NeL::misc
	)
	target_compile_definitions(pipeline_max_write_test
		PRIVATE
		PIPELINE_MAX_TEST_SAMPLE="${CMAKE_CURRENT_SOURCE_DIR}/../../../samples/3d/cluster_viewer/max/street.max"
		PIPELINE_MAX_TEST_SCENE="${CMAKE_CURRENT_SOURCE_DIR}/../pipeline_max/test_scene/test_scene.max"
		PIPELINE_MAX_TEST_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/pipeline_max_write_test_scratch"
		PIPELINE_MAX_TEST_KEYED_50="${CMAKE_CURRENT_SOURCE_DIR}/../pipeline_max/test_scene/keyed_default_50.max"
		PIPELINE_MAX_TEST_KEY_VALUES="${CMAKE_CURRENT_SOURCE_DIR}/../pipeline_max/test_scene/key_values.txt"
	)
ENDIF()

# skel_corpus.py drives T1 (structural roundtrip)/T2 (parse-build roundtrip)/T3 (.skel export
# accuracy) over the full skel-source .max corpus enumerated from the ryzomcore_leveldesign
# workspace configs. It needs the private ryzomcore_graphics/ryzomcore_leveldesign asset
# checkouts and reference core4_data .skel files that aren't part of this repo, so it self-skips
# (exit 77) rather than failing when those aren't present — e.g. any machine other than
# Kaetemi's. T1/T2 byte-identity mismatches fail the test; T3 .skel-export accuracy is gated
# (--gate-t3: every skeleton of the reference written, bone sets, bone map and levels of detail 100%,
# non-biped positions and rotations 100%) with the counts reached as floors (--min, CORPUS_SKEL_FLOORS) so decode regressions
# fail while byte-exactness remains an aspiration, not a requirement.

# What every gate that compares with the reference fails on (references.py), besides the differences: a file of the reference
# that no output was compared with (an output that is not written any more), whatever the exit code of the tool said; and
# fewer outputs equal to their reference than its --min options give, the counts it reached, so that a gate that compares
# nothing does not pass. A known difference is listed in its script by the output and by what differs, and one that is
# gone fails until it is taken off the list.

# The folders the corpus gates read, each given to the scripts as an option (no script takes one from another place;
# a folder given that is not there fails the test with exit code 2 and a line naming the folder and the option; a
# missing graphics folder or workspace skips it, with a line naming the folder, the option and the cache variable). The
# defaults are the folders under the home folder the scripts used before (Python's ~: USERPROFILE on Windows, HOME
# elsewhere), but for the graphics folder when the environment variable NEL_GRAPHICS_DIR is set at the first configure:
# then the graphics folder is the one it names, the folder the test programs of the tree read. The cache keeps the value
# of the first configure; the command of each gate shows the folders it is given (ctest -N -V). See README.md beside the
# scripts for what a reference export made by the modelling program holds and what it lacks by construction.
#   NEL_CORPUS_GRAPHICS    the graphics folder the reference was exported from
#   NEL_CORPUS_WORKSPACE   the build workspace (the source folders of each process)
#   NEL_CORPUS_REFERENCE   the reference export, laid out as the pipeline's export tree (<group>/<project>/<folder>)
#   NEL_CORPUS_SMALLBANKS  the folder holding ecosystems/<eco>/smallbank/<eco>.smallbank: the reference itself for an
#                          export of the pipeline, its _inputs folder for an export made by the modelling program
#   NEL_CORPUS_BIPED_REGEN the regenerated biped rigs with their manifest.txt (gen_biped_regen.py), of the regeneration gate
#   NEL_CORPUS_SNOWBALLS   the snowballs sources, which the two patch gates judge as well, counted apart from their floors;
#                          empty: not read
#   NEL_CORPUS_VS2008_BIN  the programs of the VS2008/Wine build the *_vs2008 gates run (a build tree of its own)
IF(WIN32)
	FILE(TO_CMAKE_PATH "$ENV{USERPROFILE}" NEL_CORPUS_HOME)
ELSE()
	SET(NEL_CORPUS_HOME "$ENV{HOME}")
ENDIF()
IF(NEL_CORPUS_HOME STREQUAL "")
	MESSAGE(WARNING "Corpus gates: the home folder is not known (USERPROFILE on Windows, HOME elsewhere, is not set): the "
		"defaults of the corpus folders and of the VS2008 build of the *_vs2008 gates are under the root of the drive")
ENDIF()
IF(NOT "$ENV{NEL_GRAPHICS_DIR}" STREQUAL "")
	FILE(TO_CMAKE_PATH "$ENV{NEL_GRAPHICS_DIR}" NEL_CORPUS_GRAPHICS_DEFAULT)
ELSE()
	SET(NEL_CORPUS_GRAPHICS_DEFAULT "${NEL_CORPUS_HOME}/ryzomcore_graphics")
ENDIF()
SET(NEL_CORPUS_GRAPHICS "${NEL_CORPUS_GRAPHICS_DEFAULT}" CACHE PATH "Corpus gates: the graphics folder the reference was exported from")
SET(NEL_CORPUS_WORKSPACE "${NEL_CORPUS_HOME}/ryzomcore_leveldesign/workspace" CACHE PATH "Corpus gates: the build workspace")
SET(NEL_CORPUS_REFERENCE "${NEL_CORPUS_HOME}/pipeline_export" CACHE PATH "Corpus gates: the reference export")
SET(NEL_CORPUS_SMALLBANKS "${NEL_CORPUS_HOME}/pipeline_export" CACHE PATH "Corpus gates: the folder holding ecosystems/<eco>/smallbank")
SET(NEL_CORPUS_BIPED_REGEN "${NEL_CORPUS_HOME}/biped_regen" CACHE PATH "Corpus gates: the regenerated biped rigs with their manifest.txt")
SET(NEL_CORPUS_SNOWBALLS "" CACHE PATH "Corpus gates: the snowballs sources the two patch gates judge as well (empty: not read)")
SET(NEL_CORPUS_VS2008_BIN "${NEL_CORPUS_HOME}/build_vs2008_wine_pipeline/winebin" CACHE PATH "Corpus gates: the programs of the VS2008/Wine build the *_vs2008 gates run")
SET(CORPUS_GW --graphics ${NEL_CORPUS_GRAPHICS} --workspace ${NEL_CORPUS_WORKSPACE})
SET(CORPUS_SNOWBALLS)
IF(NEL_CORPUS_SNOWBALLS)
	SET(CORPUS_SNOWBALLS --snowballs ${NEL_CORPUS_SNOWBALLS})
ENDIF()

FIND_PACKAGE(Python3 COMPONENTS Interpreter)
IF (Python3_Interpreter_FOUND)
	# Reached on 2026-12-26 (and by every run since 2026-12-16) against the reference export of the modelling program: 170 rigs
	# with a biped, of whose 11260 bones 8659 have the position of the reference within 2 cm (4535 within 1e-5) and 11199 its
	# rotation; 9 rigs without one, 222 bones, all equal. The counts to the bit (skel_corpus.py FLOORS) have no floor: they
	# depend on the arithmetic of the compiler.
	SET(CORPUS_SKEL_FLOORS --min biped-skeletons=170 --min biped-dpos=8659 --min biped-dpos-exact=4535 --min biped-drot=11199
		--min nonbiped-skeletons=9 --min nonbiped-dpos-exact=222 --min nonbiped-drot=222)
	ADD_TEST(NAME pipeline_max_skel_corpus
		COMMAND ${Python3_EXECUTABLE} skel_corpus.py --all --gate-t3 ${CORPUS_SKEL_FLOORS} ${CORPUS_GW}
			--ref-biped ${NEL_CORPUS_REFERENCE}/common/characters/skel --ref-nonbiped ${NEL_CORPUS_REFERENCE}/common/fauna/skel
			--bin $<TARGET_FILE_DIR:pipeline_max_export_skel>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_skel_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# Same corpus, driven through the VS2008/Wine x87 reference-codegen build (see the "VS2008
	# x87 reference build" wiki page) via the winebin/ wrapper scripts, which translate Unix
	# paths to Windows form so the native x64 harness can drive the .exe under Wine. This is a
	# second, independent build tree (not part of this CMake project: NEL_CORPUS_VS2008_BIN names the
	# folder of its programs) that matches the
	# reference exporter's own compiler/float model. Confirms T1/T2 byte-identity and the
	# T3 accuracy floor hold independently of SSE-vs-x87 codegen, not just on the x64/SSE build —
	# self-skips (exit 77) on any machine without that build, same as every other line here.
	ADD_TEST(NAME pipeline_max_skel_corpus_vs2008
		COMMAND ${Python3_EXECUTABLE} skel_corpus.py --all --gate-t3 ${CORPUS_SKEL_FLOORS} ${CORPUS_GW}
			--ref-biped ${NEL_CORPUS_REFERENCE}/common/characters/skel --ref-nonbiped ${NEL_CORPUS_REFERENCE}/common/fauna/skel
			--bin ${NEL_CORPUS_VS2008_BIN}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_skel_corpus_vs2008 PROPERTIES SKIP_RETURN_CODE 77)

	# regen_corpus.py validates the fresh-format (version 9, figure-version 0x0115 == 0) biped decode
	# against the regenerated corpus NEL_CORPUS_BIPED_REGEN: T1/T2 roundtrip over the regenerated .max
	# files plus a bone-by-bone compare of our reconstructed figure-mode world transforms against
	# the manifest.txt ground truth the version 9 program logged when writing them (encode-direction
	# cross-validation, see pipeline_max_design.md). Self-skips when that folder isn't present.
	ADD_TEST(NAME pipeline_max_regen_corpus
		COMMAND ${Python3_EXECUTABLE} regen_corpus.py --all --gate-gt --regen ${NEL_CORPUS_BIPED_REGEN}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_skel>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_regen_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# swt_corpus.py: T1/T2 over the SwtSourceDirectories sources + T3 export byte-compare
	# against the direct reference .swt (era-tolerant for nodes flagged after the reference
	# export; see the ERA_EXTRA_NODES list in the driver). One source, one reference.
	ADD_TEST(NAME pipeline_max_swt_corpus
		COMMAND ${Python3_EXECUTABLE} swt_corpus.py --min-equal 1 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}/common/characters/swt
			--bin $<TARGET_FILE_DIR:pipeline_max_export_swt>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_swt_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# anim_corpus.py drives the same tiers over the anim-source corpus, every tier over every file (4453 with a biped, 71
	# without on 2026-12-26). The direct references are the anim_export folders of the reference: an animation without a biped
	# must be equal to its reference (byte-identical, or every value within 5e-7), one of a biped must have its structure
	# (tracks, key counts, ranges, loop modes; the deltas of its keys are reported). No optimized tier (it compares with the
	# client data of an older export through anim_builder, and gates nothing): nothing here checks what anim_builder writes.
	SET(CORPUS_ANIM_REFS --ref-direct ${NEL_CORPUS_REFERENCE}/common/characters/anim_export
		${NEL_CORPUS_REFERENCE}/common/fauna/anim_export ${NEL_CORPUS_REFERENCE}/common/sky/anim_export --ref-optimized
		--min-biped 4453 --min-nonbiped 71)
	ADD_TEST(NAME pipeline_max_anim_corpus
		COMMAND ${Python3_EXECUTABLE} anim_corpus.py --all --gate-t3 ${CORPUS_GW} ${CORPUS_ANIM_REFS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_anim>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_anim_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# Same corpus, driven through the VS2008/Wine x87 reference-codegen build (see the "VS2008
	# x87 reference build" wiki page), same rationale as pipeline_max_skel_corpus_vs2008: confirms
	# the T1/T2 roundtrip and what the T3 direct tier compares hold under that compiler and float
	# model, not just x64/SSE. Self-skips (exit 77) on any machine without that build.
	ADD_TEST(NAME pipeline_max_anim_corpus_vs2008
		COMMAND ${Python3_EXECUTABLE} anim_corpus.py --all --gate-t3 ${CORPUS_GW} ${CORPUS_ANIM_REFS}
			--bin ${NEL_CORPUS_VS2008_BIN}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_anim_corpus_vs2008 PROPERTIES SKIP_RETURN_CODE 77)

	# ig_corpus.py: T1/T2 over the IgOtherSourceDirectories/IgLandSourceDirectories sources +
	# T3 export compared with the raw intermediates of the reference (--igref) under the
	# uninitialized-bytes mask; the export reads the particle system of an FX instance where the
	# system stores it, in the graphics folder. The processed tier (--ref, client data) is not
	# run by the gate. --gate-t3 fails on T1/T2 mismatches, export failures, and direct-tier
	# field-compare failures beyond --max-direct-diff (0). 54 instance groups, each equal but for the uninitialised bytes.
	# prim_check.py: the parametric primitives of the export tools (--dump-prim) against the meshes the
	# modelling program made of the same settings, prim_mesh_dataset/manifest.txt (gen_prim_mesh_dataset.ms):
	# faces with material ids, smoothing groups and visible edges exactly, vertices to manifest precision.
	ADD_TEST(NAME pipeline_max_prim_mesh
		COMMAND ${Python3_EXECUTABLE} prim_check.py
			--bin $<TARGET_FILE_DIR:pipeline_max_export_ig>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_prim_mesh PROPERTIES SKIP_RETURN_CODE 77)

	ADD_TEST(NAME pipeline_max_ig_corpus
		COMMAND ${Python3_EXECUTABLE} ig_corpus.py --all --gate-t3 --min-identical 54 ${CORPUS_GW} --igref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_ig>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_ig_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# ligo_ig_corpus.py: the ligo-brick side of ig export (build_gamedata processes/ligo's
	# exportInstanceGroupFromZone), as opposed to ig_corpus.py's standalone processes/ig path —
	# zonematerial/zonespecial/zonetransition .max under landscape/ligo/<eco>/max, compared
	# against <reference>/ecosystems/<eco>/ligo_es/igs, the export reading the particle system of an
	# FX instance where the system stores it. --gate-t3 fails on every difference but those the script lists, each
	# with its reason (EXPECTED_DIFFERENCES; see the script docstring). 537 instance groups, none that differs.
	ADD_TEST(NAME pipeline_max_ligo_ig_corpus
		COMMAND ${Python3_EXECUTABLE} ligo_ig_corpus.py --all --gate-t3 --min-identical 537 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_ig>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_ligo_ig_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# references_test.py: what the gates hold against their reference besides the contents of the outputs (references.py): the
	# reference files no output was compared with, the differences a gate lists, the floors (needs neither binaries nor an
	# asset checkout).
	ADD_TEST(NAME pipeline_max_references
		COMMAND ${Python3_EXECUTABLE} references_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# zone_corpus.py: T1/T2 over the ligo bricks + T3, the zones and ligo zones of each against
	# <reference>/ecosystems/<eco>/ligo_es/{zones,zoneligos}. Of 1201 bricks, 2640 of the 2642 files equal (1321 zones, of which
	# some within the tolerance of the x87 build, and as many ligo zones); the two zones that differ are listed in the script.
	SET(CORPUS_ZONE_REFS --min-equal 2640 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE} --smallbanks ${NEL_CORPUS_SMALLBANKS})
	ADD_TEST(NAME pipeline_max_zone_corpus
		COMMAND ${Python3_EXECUTABLE} zone_corpus.py --all --gate-t3 ${CORPUS_ZONE_REFS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_zone>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_zone_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# zone_compare_test.py: the comparison of zone_corpus.py takes a zone of version 4 (the export plugin of 2004) and the
	# same of version 5 (the export tools and the current plugin) as equal, and one that differs in a field as not; each
	# brick exports into a folder of its own (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_zone_compare
		COMMAND ${Python3_EXECUTABLE} zone_compare_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# Same zone corpus, driven through the VS2008/Wine x87 reference-codegen build (see the "VS2008
	# x87 reference build" wiki page), same rationale as pipeline_max_skel_corpus_vs2008 /
	# pipeline_max_anim_corpus_vs2008: the .zone format quantizes patch control points into sint16
	# via (v - PatchBias) / PatchScale, and the reference plugin was a 32-bit x87 build that keeps
	# that quotient at extended precision (one rounding before the truncation), where the x64/SSE
	# build rounds the subtraction and the division separately. This is the codegen-limited residual
	# class documented in pipeline_max_design.md section 10h (the +-1 packed-word flips at
	# quantization boundaries). The VS2008 build confirms how much of the x87-tier closes under the
	# Max-2010-matching compiler/float model and pins T1/T2 byte-identity independent of SSE-vs-x87
	# codegen (the chunk parser/writer never recomputes a float). Self-skips (exit 77) on any machine
	# without that build tree, same convention as every other *_vs2008 line here.
	ADD_TEST(NAME pipeline_max_zone_corpus_vs2008
		COMMAND ${Python3_EXECUTABLE} zone_corpus.py --all --gate-t3 ${CORPUS_ZONE_REFS}
			--bin ${NEL_CORPUS_VS2008_BIN}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_zone_corpus_vs2008 PROPERTIES SKIP_RETURN_CODE 77)

	# Budgets re-baselined 2026-07-10 (shape-coverage session): the skinned-physique landing
	# had moved ~650 files into the DIFF bucket without bumping the old 700/400 budget, so the
	# gate had been failing silently since — and the 2026-07-10 §10z-quinze re-baseline (2450/800)
	# repeated the mistake by budgeting only the plain-differ count while the gate charges
	# diff + lightmap-diff + mapext-diff (third instance of this trap; caught by the clod-audit
	# session's full ctest run). Measured 2026-07-10 clod-audit end state: 147 ident + 1330
	# floateq + 983 lightmap-verified + 113 mapext-verified = 2573 good; 730 differ + 282
	# lightmap-diff + 3 mapext-diff = 1015 charged. Tighten as diff classes close — against the
	# GATE'S OWN ACCOUNTING, verified by running the gate, not the raw sweep counts.
	# Measured 2026-12-15, the lightmap mask now comparing the vertices, the triangles and the bounding boxes of a
	# lightmapped shape (before, only what the mask left of its materials, so a shape whose geometry differs counted as
	# lightmap-verified): 335 ident + 1299 floateq + 650 lightmap-verified + 113 mapext-verified = 2397 good; 551 differ +
	# 615 lightmap-diff + 12 mapext-diff = 1178 charged.
	# Measured 2026-12-16 against the reference export of the modelling program (with the 53 shapes of its weld lists
	# exported again) and the graphics folder it was made from, a name several files of a project write
	# compared as the first of them writes it (the copy a run of the export process leaves in the reference): 468 ident
	# + 1489 floateq + 1040 lightmap-verified + 136 mapext-verified = 3133 good; 275 differ + 181 lightmap-diff + 0
	# mapext-diff = 456 charged.
	# Measured 2026-12-17 against the reference whose MRM shapes the export plugin built from this tree wrote again on
	# 2026-12-17, so with the MRM builder of this tree on both sides (2026-12-16, against MRM shapes of the builder before
	# it: 2728 good, 353 charged, 508 collapse): 525 ident + 1522 floateq + 1040 lightmap-verified + 132 mapext-verified =
	# 3219 good; 188 differ + 181 lightmap-diff + 1 mapext-diff - 31 collapse = 339 charged. Of the MRM shapes that differ,
	# 31 differ in their collapse alone (FINEST EQUAL, COLLAPSE DIFFERS), counted apart and exactly (--mrm-collapse), 78
	# in the normals of their finest level only and 22 in their finest level otherwise. Where the 31 come from is not
	# traced; the candidates are differences of the input below the tolerance of the compare, which the collapse can turn
	# into another choice, and the float arithmetic of the 32-bit build of the plugin against that of the 64-bit tools.
	# Measured 2026-12-17 again after the shapes of 110 files of common/characters and common/objects were exported again
	# by the plugins built from e0f3c7f04e (the weld to the nearest vertex of a mesh interface, and the text of a node
	# property ending at its first NUL, with which 148 entries of interface files are read and their welds run): 523
	# ident + 1510 floateq + 1040 lightmap-verified + 132 mapext-verified = 3205 good; 202 differ + 181 lightmap-diff + 1
	# mapext-diff - 29 collapse = 355 charged; of the MRM shapes that differ, 29 in their collapse alone, 93 in the normals
	# of their finest level only and 23 in their finest level otherwise. 16 shapes whose interface welds run since the
	# property fix differ between the plugin's export and the tools' in their normals (one of them in vertices as well);
	# the cause is not traced.
	# Measured 2026-12-19 after the shape export evaluates an Extrude modifier at the bottom of the stack of a shape
	# (the shoulder rings of the male body interface file, with which 56 shapes of 29 files of common/characters weld
	# at the arm holes): 543 ident + 1534 floateq + 1040 lightmap-verified + 132 mapext-verified = 3249 good; 159 differ
	# + 181 lightmap-diff + 0 mapext-diff - 31 collapse = 309 charged; of the MRM shapes that differ, 31 in their
	# collapse alone, 49 in the normals of their finest level only and 22 in their finest level otherwise.
	# Measured 2026-12-19 again after the triangles of the poly faces of four and five corners start and follow as
	# the reference's (two shapes: one MRM shape identical, one mesh float-equal): 544 ident + 1535 floateq + 1040
	# lightmap-verified + 132 mapext-verified = 3251 good; 157 differ + 181 lightmap-diff + 0 mapext-diff - 30
	# collapse = 308 charged; 30 MRM shapes differ in their collapse alone.
	# Measured 2026-12-19 a third time after the corner angle of a render normal is rounded as the reference's and the
	# weights of a blended Physique vertex are divided by their sum first (1421 shapes better, none worse): 1954 ident
	# + 349 floateq + 1014 lightmap-verified + 69 mapext-verified = 3386 good; 61 differ + 142 lightmap-diff + 0
	# mapext-diff - 1 collapse = 202 charged; one MRM shape differs in its collapse alone (ge_hof_armor03_bottes, a
	# node with two skin modifiers).
	# Measured 2026-12-19 a fourth time after a Physique link without an end node deforms by its parent link, every map
	# vertex goes through the UV transform and a primitive without generated mapping has no map channel (14 shapes
	# better, none worse): 1962 ident + 355 floateq + 1014 lightmap-verified + 69 mapext-verified = 3400 good; 47
	# differ + 142 lightmap-diff + 0 mapext-diff - 1 collapse = 188 charged.
	# Measured 2026-12-19 a fifth time after the maps of a Standard material come from its Texmaps object, the seam of
	# a Cylinder's map, the XForm on a selection and the instanced Unwrap UVW (8 shapes better, none worse): 1965
	# ident + 360 floateq + 1014 lightmap-verified + 69 mapext-verified = 3408 good; 39 differ + 142 lightmap-diff
	# + 0 mapext-diff - 1 collapse = 180 charged.
	# Measured 2026-12-19 a sixth time after the Reflect/Refract texmap of a slot is the cube of its six bitmaps
	# (ge_mission_snowman01 identical): 1966 ident, 38 differ: 3409 good, 179 charged.
	# Measured 2026-12-22 after a Physique link deforms by the joint its parent link ends at (two monsters identical)
	# and a closed curve that crosses itself has no cap (the ring of the Tryker hairs: ten identical; five whose
	# reference was exported without their weld differ until it is exported again): 1973 ident + 360 floateq + 1014
	# lightmap-verified + 70 mapext-verified = 3417 good; 30 differ + 142 lightmap-diff - 1 collapse = 171 charged.
	# Measured 2026-12-22 again after the decomposition of a matrix is the modelling program's to the bit (244 shapes
	# identical that differed in the last bits of their default transform): 2217 ident + 170 floateq + 997
	# lightmap-verified + 66 mapext-verified = 3450 good; 23 differ + 116 lightmap-diff - 1 collapse = 138 charged.
	# Measured 2026-12-22 a third time after a Physique link without a bone (the kitin queen identical) and against the
	# reference whose six male shoulder parts and five Tryker hairs the export plugin of this tree wrote again (all
	# eleven identical): 2229 ident + 170 floateq + 997 lightmap-verified + 65 mapext-verified = 3461 good; 12 differ
	# + 116 lightmap-diff - 1 collapse = 127 charged.
	# Measured 2026-12-22 a fourth time after the face a UVW Map takes, the matrix of a texture placement, the
	# primitives with their generated mapping and the Noise modifier are the modelling program's: 2292 ident + 126
	# floateq + 1100 lightmap-verified + 59 mapext-verified = 3577 good; 9 differ + 3 lightmap-diff - 1 collapse = 11
	# charged.
	# Measured 2026-12-26 after the materials are written in a newer stream version than the reference holds, so that no shape
	# with a material is byte-identical any more: 233 ident + 1964 floateq + 1233 lightmap-verified + 147 mapext-verified =
	# 3577 good; 9 differ + 3 lightmap-diff - 1 collapse = 11 charged, the shapes that were.
	# The exports expected to fail are the shape entries of gltf_corpus_expected_failures.txt, each with its reason; a
	# file that fails and is not listed fails the test, and so does a listed file that does not fail.
	# A shape or a material animation of one name that several files of a project write is an ASSET ERROR line naming
	# all its writers; same_name_outputs.txt lists those of the graphics folder, and one it does not list, or a listed
	# one that is gone, fails the test (as in the scripts of the other kinds, same_name.py).
	# The export script skips a shape an earlier file of the project wrote; its material animations it writes over: 110, each
	# byte-identical (--min-anims).
	ADD_TEST(NAME pipeline_max_shape_corpus
		COMMAND ${Python3_EXECUTABLE} shape_corpus.py --all --gate-t3 --min-identical 3577 --max-diff 11 --mrm-collapse 1 --min-anims 110
			--expected-tool-failures gltf_corpus_expected_failures.txt ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_shape_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# max2gltf differential gate (drafts/max2gltf_plan.md): direct .shape vs
	# .max -> .gltf -> mesh_export .shape over the whole shape corpus. Every co-produced shape
	# must be BYTE-IDENTICAL (same extraction + same NL3D build calls on the same host — the
	# glTF hop is lossless by design; any float-eq is an encoding leak and fails), and so does an output
	# only one of the routes writes. An output both lose is seen by the floors, one for each kind.
	# The sweep unions the shape+ig corpora with the 4524-file anim corpus (nel_anim blob) and
	# the ligo zone corpus (nel_zones blob; per-ecosystem smallbank), 7782 files of the graphics folder. The
	# floors pin coverage (2026-12-16: 30251 byte-identical shapes + 613 igs + 5331 anims + 2642 zone files
	# + 6379 process files (skel/swt/pacs_prim/veget/clod/cmb), 0 direct-only, 0 via-only — TOTAL
	# co-production; the 2026-07-15 skel sweep, on an earlier graphics folder, counted 30244 + 626 + 5329 + 2640
	# + 6266).
	# The tools expected to fail on files, each with its reason, are in gltf_corpus_expected_failures.txt
	# (a tool that fails on another file fails the test, and so does an expected failure that does not
	# happen): a node a tool is asked to write and does not write fails its run; the list holds the nodes
	# the reference plugin refuses as well and the object kinds not built yet.
	ADD_TEST(NAME pipeline_max_gltf_corpus
		COMMAND ${Python3_EXECUTABLE} gltf_corpus.py --gate --min-identical 30251 --min-igs 613 --min-anims 5331 --min-zones 2642 --min-singles 6379
			--expected-tool-failures gltf_corpus_expected_failures.txt ${CORPUS_GW} --smallbanks ${NEL_CORPUS_SMALLBANKS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_gltf_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# materials_sidecar_test.py: behavior test for the assimp route's --materials sidecar
	# loader (materials-only .gltf, name-bound nel_* materials — plan decision 2026-07-14).
	# One-fixture test: bind-all / fallback / partial / tamper-fails / stacking / exact-ignores.
	ADD_TEST(NAME pipeline_max_materials_sidecar
		COMMAND ${Python3_EXECUTABLE} materials_sidecar_test.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_materials_sidecar PROPERTIES SKIP_RETURN_CODE 77)

	# gltf_skins_test.py: behavior test for the glTF-skins interop view (JOINTS_0/WEIGHTS_0 +
	# skin objects + IBMs, biped figure-mode rest pose on the rig nodes). One skinned fixture:
	# coverage / exact extras match / rest-pose skinning identity / non-degenerate rig.
	ADD_TEST(NAME pipeline_max_gltf_skins
		COMMAND ${Python3_EXECUTABLE} gltf_skins_test.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_gltf_skins PROPERTIES SKIP_RETURN_CODE 77)

	# gltf_anim_channels_test.py: behavior test for the sampled glTF animation channels (TRS
	# tracks from the nel_anim blob, 30 fps LINEAR, blob authoritative). One-clip fixture:
	# presence / channel shape / well-formedness / unit hemisphere-aligned quaternions.
	ADD_TEST(NAME pipeline_max_gltf_anim_channels
		COMMAND ${Python3_EXECUTABLE} gltf_anim_channels_test.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_gltf_anim_channels PROPERTIES SKIP_RETURN_CODE 77)

	# gltf_morph_targets_test.py: behavior test for standard glTF morph targets (POSITION/NORMAL
	# deltas + weights + targetNames from the nel_bs_* data; exact-tier streams authoritative).
	# Visage fixture: counts / names / weights / float-exact POSITION deltas.
	ADD_TEST(NAME pipeline_max_gltf_morph_targets
		COMMAND ${Python3_EXECUTABLE} gltf_morph_targets_test.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_gltf_morph_targets PROPERTIES SKIP_RETURN_CODE 77)

	# Same shape corpus through the VS2008/Wine x87 reference-codegen build, same rationale as
	# the other *_vs2008 gates: T1/T2 byte-identity is codegen-independent, and the T3 FLOATEQ
	# tier (2e-6/32-ULP, normals 1e-4) must hold under the Max-2010-matching compiler/float
	# model too (the floors of the x64 build). Self-skips (exit 77) without that build tree.
	ADD_TEST(NAME pipeline_max_shape_corpus_vs2008
		COMMAND ${Python3_EXECUTABLE} shape_corpus.py --all --gate-t3 --min-identical 3577 --max-diff 11 --mrm-collapse 1 --min-anims 110
			--expected-tool-failures gltf_corpus_expected_failures.txt ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin ${NEL_CORPUS_VS2008_BIN}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_shape_corpus_vs2008 PROPERTIES SKIP_RETURN_CODE 77)

	# veget_corpus.py: T1/T2 over the VegetSourceDirectories microveget sources + T3 export
	# compared against <reference>/ecosystems/<eco>/veget as parsed content (veget_parse.py;
	# equal bytes are a shortcut, a byte or size difference is no evidence). Serial-equal counting
	# (per-file outdirs — the first-pass driver's shared-outdir snapshots raced under -j and
	# inflated the exported count nondeterministically; the §10z-onze recorded numbers were
	# that artifact). Floors (2026-12-16, the reference export of the modelling program): of the 126 files, at least 125
	# equal as parsed and at most 1 that differs (Ju_DebrisFeuillesA, its vertex count). The earlier floors counted files
	# of equal size as equal.
	ADD_TEST(NAME pipeline_max_veget_corpus
		COMMAND ${Python3_EXECUTABLE} veget_corpus.py --all --gate-t3 --min-identical 125 --max-diff 1
			${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_veget>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_veget_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# veget_parse_test.py: the parsed comparison of .veget files, on files the test builds, and the folder the export of
	# each file of veget_corpus.py writes into, one of its own for two files of one name (needs neither binaries nor an
	# asset checkout).
	ADD_TEST(NAME pipeline_max_veget_parse
		COMMAND ${Python3_EXECUTABLE} veget_parse_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# lightmap_corpus_test.py: the texture folders lightmap_corpus.py gives the lightmapper and the textures it reads
	# as not found, on folders the test makes, the scratch folders of each file (one of its own for two files of one
	# name) and of a run, and the lines lightmap_runs_compare.py reads (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_lightmap_corpus_folders
		COMMAND ${Python3_EXECUTABLE} lightmap_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# shape_corpus_test.py: the folders each file of the shape corpus exports into, the outputs of a name several files
	# of a project write and which of their copies the gate compares (the first file's shape, the last file's material
	# animation, as a run of the export process leaves them in the reference), on folders the test makes, and the count
	# of the MRM shapes whose collapse alone differs, which --mrm-collapse gates apart (needs neither binaries nor an
	# asset checkout).
	ADD_TEST(NAME pipeline_max_shape_corpus_writers
		COMMAND ${Python3_EXECUTABLE} shape_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# same_name_test.py: the outputs of one name several source files of a project write, the ASSET ERROR line of each,
	# and the list of the known ones (same_name_outputs.txt), which the corpus scripts of every kind hold a run against
	# (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_same_name_outputs
		COMMAND ${Python3_EXECUTABLE} same_name_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# mtl_write_corpus_test.py: the edits of the material write gate refused for the time a file was saved at, counted
	# apart and checked against mtl_write_expected_refusals.txt, and the pool its tiers run in, which gives the results of
	# each tier in the order of the files and does not hold a tier back until the one before it ends (needs neither
	# binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_mtl_write_refusals
		COMMAND ${Python3_EXECUTABLE} mtl_write_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# corpus_folders_test.py: the smallbanks, a reference folder given that is not there, which every gate script
	# refuses (exit 2, naming the folder and the option), a missing graphics folder or workspace, which every gate script
	# skips naming the option and the cache variable, the defaults of a script run by hand, the folders a run writes into, and
	# the instance group scripts, which take no particle folder, on folders the test makes (needs neither binaries nor an
	# asset checkout).
	ADD_TEST(NAME pipeline_max_corpus_folders
		COMMAND ${Python3_EXECUTABLE} corpus_folders_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# gates_test.py: the judgment of whole gates, run on stub programs, a made-up graphics folder, workspace and reference
	# (gate_stubs.py): what fails a gate and what does not (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_gates_judgment
		COMMAND ${Python3_EXECUTABLE} gates_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# anim_skel_compare_test.py: the parsed comparisons of .anim files (anim_corpus.py) and .skel files
	# (skel_corpus.py), on files the test builds, the path the export of each file writes, one of its own for two
	# files of one name, and the biped chunks biped_coverage.py lists as decoded, held against the sources of the decoder
	# (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_anim_skel_compare
		COMMAND ${Python3_EXECUTABLE} anim_skel_compare_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# snowballs_corpus_test.py: the output folder of a run of snowballs_corpus.py without --out, one of its own for two
	# runs, and the folder the shape export of each source writes into (needs neither binaries nor the snowballs data).
	ADD_TEST(NAME pipeline_max_snowballs_paths
		COMMAND ${Python3_EXECUTABLE} snowballs_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# gltf_props_route_test.py: the folder a run of gltf_props_route.py works in, one of its own under the work folder
	# it is given (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_gltf_props_route_folder
		COMMAND ${Python3_EXECUTABLE} gltf_props_route_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# pacs_prim_corpus.py: T1/T2 over PacsPrimSourceDirectories (stuff/<race>/decors/vegetations)
	# + T3 export against <reference>/ecosystems/<eco>/pacs_prim, compared as parsed XML trees
	# where the bytes differ (xml_compare.py; only a parsed difference fails). Landing state:
	# 509 corpus files, 493 with PACS primitives, all byte-identical.
	ADD_TEST(NAME pipeline_max_pacs_prim_corpus
		COMMAND ${Python3_EXECUTABLE} pacs_prim_corpus.py --all --gate-t3 --min-identical 493 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_pacs_prim>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_pacs_prim_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# pacs_prim_corpus_test.py: the path the export of each file of pacs_prim_corpus.py writes, one of its own for two
	# files of one name in two ecosystems and for two runs (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_pacs_prim_paths
		COMMAND ${Python3_EXECUTABLE} pacs_prim_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# delta_run_test.py: the comparison of delta_run.py of two runs of an export tool built twice (their output files,
	# exit codes and messages), on stub programs, a run that exports nothing, and the command line each kind takes from its
	# gate, as the glTF scripts do (needs neither binaries nor an asset checkout). delta_run.py itself compares two builds
	# and is run by hand.
	ADD_TEST(NAME pipeline_max_delta_run
		COMMAND ${Python3_EXECUTABLE} delta_run_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# round_trip_test.py: a round trip of the corpus tool passes only with the exit code 0 and its summary line (stub
	# programs that end without it fail), and every script runs it through round_trip.py (needs neither binaries nor
	# an asset checkout).
	ADD_TEST(NAME pipeline_max_round_trip
		COMMAND ${Python3_EXECUTABLE} round_trip_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# workspace_test.py: the projects, processes and source folders workspace.py reads from a workspace (a made-up one) and
	# what it says it leaves out, and that the workspace of the build pipeline gives each gate the folders it listed by hand before (skipped
	# without that workspace).
	ADD_TEST(NAME pipeline_max_workspace
		COMMAND ${Python3_EXECUTABLE} workspace_test.py --workspace ${NEL_CORPUS_WORKSPACE}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_workspace PROPERTIES SKIP_RETURN_CODE 77)

	# cmb_corpus.py: T1/T2/T3 over the 16 direct RBankCmbSourceDirectories construction files
	# (16 collision meshes, all byte-identical) and T3 over the ligo bricks (--ligo: 219 byte-identical; the two that
	# differ are listed in the script with what differs). No file whose export fails. The collision meshes of one name several
	# bricks write are held against same_name_outputs.txt.
	ADD_TEST(NAME pipeline_max_cmb_corpus
		COMMAND ${Python3_EXECUTABLE} cmb_corpus.py --t1 --t2 --t3 --ligo --gate-t3 --min-identical 16 --min-ligo-identical 219 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_cmb>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_cmb_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# cmb_corpus_test.py: the words of the compare of a collision mesh; the report of the ligo tier of cmb_corpus.py, the .cmb
	# files that differ and the bricks whose export fails each named; the ligo bricks, their order and the names of their
	# zones (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_cmb_corpus_report
		COMMAND ${Python3_EXECUTABLE} cmb_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# clod_corpus.py: T1/T2 over ClodSourceDirectories (lod_fauna + lod_characters) + T3
	# field-compare against <reference>/common/{fauna,characters}/clod_export.
	# Last surface format (§10z-clod, 2026-07-10): 105/105 refs produced, 0 export failures.
	# Coverage-audit round (same day): the Physique link-tree root / NULL-end / COM-skip decode
	# + the float-Point3 normal-delta accumulation closed the bone-set and doubled-face-normal
	# classes — 99 field-exact (FLOATEQ, 2 of them mapext-UV-masked), 6 residual (the RVertex
	# merge-order dedup family: kitinega x2 / warlord / vampignon x2, + 1 chaotic-sign
	# cancellation vert on sagass_selle — all codegen-stable under VS2008/x87).
	# Floors (the reference export of the modelling program): all 105 field-exact since 2026-12-19 (2 of them
	# mapext-UV-masked); on 2026-12-16 3 differed.
	# The exports expected to fail are the clod entries of gltf_corpus_expected_failures.txt, each with
	# its reason (a character LOD without skinning, which the reference plugin refuses as well; a refused
	# node fails the run); a file that fails and is not listed fails the test, and so does a listed file
	# that does not fail, unless its entry says the files of the graphics folders differ.
	ADD_TEST(NAME pipeline_max_clod_corpus
		COMMAND ${Python3_EXECUTABLE} clod_corpus.py --all --gate-t3 --min-floateq 105 --max-diff 0
			--expected-tool-failures gltf_corpus_expected_failures.txt
			${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_clod>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_clod_corpus PROPERTIES SKIP_RETURN_CODE 77)

	# Same corpus through the VS2008/Wine x87 reference-codegen build, same rationale as
	# pipeline_max_skel_corpus_vs2008: confirms T1/T2 byte-identity and the T3 floor hold under
	# the Max-2010-matching compiler/float model (measured identical buckets to x64 on
	# 2026-07-10: 99 field-exact + 6 residual, same file list — the residual classes are model
	# gaps, not codegen); the same expected export failures and the floors of the x64 build. Self-skips (exit 77) without
	# that build tree.
	ADD_TEST(NAME pipeline_max_clod_corpus_vs2008
		COMMAND ${Python3_EXECUTABLE} clod_corpus.py --all --gate-t3 --min-floateq 105 --max-diff 0
			--expected-tool-failures gltf_corpus_expected_failures.txt
			${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin ${NEL_CORPUS_VS2008_BIN}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_clod_corpus_vs2008 PROPERTIES SKIP_RETURN_CODE 77)

	# clod_corpus_test.py: the folder the export of each file of clod_corpus.py writes into, one of its own for two files
	# of one name (needs neither binaries nor an asset checkout).
	ADD_TEST(NAME pipeline_max_clod_paths
		COMMAND ${Python3_EXECUTABLE} clod_corpus_test.py
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

	# export_nodes_test.py: the nodes an export tool takes (those the export script of its process gives
	# the reference plugin) and what it does with one it takes and does not write. Cases on files of the
	# graphics folder NEL_CORPUS_GRAPHICS (skipped without one), with node properties set on a copy
	# by pipeline_max_node_props. Scratch in the build tree.
	ADD_TEST(NAME pipeline_max_export_nodes
		COMMAND ${Python3_EXECUTABLE} export_nodes_test.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_clod>
			--scratch ${CMAKE_CURRENT_BINARY_DIR}/export_nodes_scratch
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_export_nodes PROPERTIES SKIP_RETURN_CODE 77)

	# Standalone lightmapper (design doc §11-lm / §11-lm-bis): export --lm-scene per shape
	# source, run shape_lightmapper, compare lightmapped shapes + lightmap TGAs + light-list
	# logs against the reference shape_not_optimized / shape_lightmap_not_optimized sets.
	# Budgets measured 2026-12-16 against the reference export of the modelling program and its graphics folder (109 scenes,
	# 1296 receivers, 275 of them multi-LOD, whose shapes, TGAs and logs are in the counts and counted again under
	# ml-*): shapes 28 identical + 696 floateq + 377 repacked + 195 diff (142 of them multi-LOD); TGAs 1525
	# byte-identical + 524 near + 1148 repacked + 333 diff (133 of them multi-LOD); logs 1489 match + 1 diff
	# (zonematerial-converted-1_mz_city_TissuB02); no lightmapper failure and no harness error (every scene finishes
	# within the per-scene timeout of 3600 s, the clusterized forge among them). The budgets of 2026-07-10 (603 shapes,
	# 865 TGAs, 33 logs differing, harness-error 1 for that forge) counted the 1012 single-mesh receivers against the
	# earlier reference, the multi-LOD receivers deferred. Tighten as classes close. RUNTIME: about 15 minutes with the
	# default jobs (cores - 2), dominated by the big interiors.
	# Measured 2026-12-17 against the reference whose MRM shapes the export plugin built from this tree wrote again
	# (2026-12-16, against MRM shapes of the builder before it: 197 shapes differ, ge_mission_hut and fy_bt_comptoir
	# among them): shapes 28 identical + 697 floateq + 376 repacked + 195 diff; TGAs and logs as above.
	# Measured 2026-12-19 after the corner angle and the Physique weights follow the reference's arithmetic: shapes
	# 156 identical, 152 diff; TGAs 1532 identical + 518 near + 334 diff. The one more is z_fy_fortress_porte03_1,
	# whose shape now has the reference's vertices (it differed before, 156 against 152) and whose two other maps
	# came nearer.
	# Measured 2026-12-22 after the decomposition of a matrix is the modelling program's to the bit: shapes 216
	# identical, 123 diff; TGAs 1575 identical + 544 near + 257 diff.
	# Measured 2026-12-22 again after the texture placement and the mapping of the primitives: shapes 238 identical,
	# 9 diff; TGAs 1616 identical + 581 near + 241 diff. Eleven maps that were identical differ since: the texture
	# coordinates of their shapes are the reference's to the bit now, and the charts made of them are not yet.
	# Measured 2026-12-26, of a receiver whose shape several files of a project write the copy of the first file alone
	# compared, the one the reference holds (before, the copies of the later files as well, 7 of the 9 shapes and 1 of the 241
	# lightmaps that differed among them), and a shape taken for repacked by the verdict of the lightmap mask alone: 109
	# scenes, 1289 receivers: shapes 1287 equal (826 floateq, 461 repacked), 2 diff; TGAs 3284 equal (1614 identical, 578 near,
	# 1092 repacked), 240 diff; logs 1489 match, 1 diff; 16 outputs of later copies not compared. Every lightmap and log of the
	# reference is written. No shape is byte-identical: since 16214609b2 the materials are written in a newer stream version than
	# the reference holds. 105 textures of occluders and receivers are not in the folders the script gives the lightmapper.
	ADD_TEST(NAME pipeline_max_lightmap_corpus
		COMMAND ${Python3_EXECUTABLE} lightmap_corpus.py --gate
			--max-shape-diff 2 --max-tga-diff 240 --max-log-diff 1 --max-tga-missing 0 --max-texture-missing 105
			--min-scenes 109 --min-receivers 1287 --min-lightmaps 3284 --min-logs 1489
			--expected-tool-failures gltf_corpus_expected_failures.txt
			--max-lm-fail 0 --max-harness-error 0 ${CORPUS_GW} --ref ${NEL_CORPUS_REFERENCE}
			--bin $<TARGET_FILE_DIR:pipeline_max_export_shape>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_lightmap_corpus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10800)

	# rpo_paint_corpus.py: the zone painter's RPatchMesh write path (design doc §14-paint) —
	# corpus-wide decode->encode byte-identity on every 0x08FD / 0x4001 blob (--rpo-selftest)
	# plus the whole-file NULL-EDIT save proof on every blob-carrying file
	# (--rpo-modify-save-test: every blob pushed through the write path in place, whole .max
	# rewritten, every stream must stay byte-identical). Floors pin the coverage of the graphics folder of
	# the reference, without the snowballs sources (2026-12-16: 7088 rpo + 1658 snapshots in 1244 carriers of 8634
	# files; the script's defaults are the same). The floors of 2026-07-18 (7190 + 1660 over 8743 files) counted the
	# snowballs sources and an earlier graphics folder.
	ADD_TEST(NAME pipeline_max_rpo_paint_corpus
		COMMAND ${Python3_EXECUTABLE} rpo_paint_corpus.py --gate --min-rpo 7088 --min-snapshots 1658 --graphics ${NEL_CORPUS_GRAPHICS}
			${CORPUS_SNOWBALLS} --bin $<TARGET_FILE_DIR:pipeline_max_corpus_test>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_rpo_paint_corpus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)

	# pm_encode_corpus.py: the PatchMesh chunk-stream encoder (Tier B) — the whole-file
	# NULL-EDIT proof on every file (--pm-modify-save-test: every base stream and every
	# modifier 0x1140 decoded and written back through encodePatchMesh in place, whole .max
	# rewritten, every stream must stay byte-identical). Decode->encode is the identity
	# BEFORE any topological op exists. Floors pin the coverage of the graphics folder of the reference without the snowballs sources
	# (2026-12-16: 7088 base + 1658 modifier copies over 8634 files; the script's defaults are the same; the Tier B
	# survey counted 6943 + 1539 over the ligo corpus).
	ADD_TEST(NAME pipeline_max_pm_encode_corpus
		COMMAND ${Python3_EXECUTABLE} pm_encode_corpus.py --gate --min-base 7088 --min-mod 1658 --graphics ${NEL_CORPUS_GRAPHICS}
			${CORPUS_SNOWBALLS} --bin $<TARGET_FILE_DIR:pipeline_max_corpus_test>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_pm_encode_corpus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)

	# mtl_write_corpus.py: the material write gates over the graphics folder NEL_CORPUS_GRAPHICS
	# (skipped without it): the ParamBlock2 / old ParamBlock /
	# AppData re-encode selftests and --modify-save-test on every file, then on every file a null
	# save through the document class of the library (max_document.h) and one surgical edit of each kind
	# (--mtl-edit-test: name, string, bitmap path, texture reference, placement values, Linear and
	# Bezier Float keys, On/Off controller; reload, read back, locality, edit back, identity). A save of the
	# document writes the saver records a tool writes: the null save, the streams an edit leaves alone and
	# the file edited back are compared with the input with that step applied in memory, every stream byte
	# for byte, in order (pipeline_max/tool_save_compare.h).
	# Floors: files of the graphics folder of the reference on which each edit kind passed on 2026-12-16 (no edit failed on any of its 8634
	# files; the floors of 2026-11-29 counted the 8635 files of an earlier graphics folder). The On/Off edit passes on one file
	# more since 2026-12-22, tr_mo_cute_a_atk_02.max, saved at frame 36: the state of the controller is read from its toggles
	# at any time, so that the edit is not refused.
	# The edits of keys a file saved away from frame 0 locks are refused by the library and counted apart; each must be one
	# mtl_write_expected_refusals.txt lists with its reason, and each it lists must happen. It lists none: the two files of the
	# graphics folder saved so hold no controller with keys the edits change.
	# Scratch copies go to the build tree. Every mode on every file is a process of its own, all of them in one pool:
	# RUNTIME about 42 minutes with the default jobs (cores - 2) on 32 processors, most of it the edit tier.
	ADD_TEST(NAME pipeline_max_mtl_write_corpus
		COMMAND ${Python3_EXECUTABLE} mtl_write_corpus.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_corpus_test>
			--scratch ${CMAKE_CURRENT_BINARY_DIR}/mtl_write_scratch
			--expected-refusals mtl_write_expected_refusals.txt
			--min-edit name=8634 --min-edit string=8634 --min-edit bitmap-path=7103
			--min-edit texture-reference=6493 --min-edit placement=7104
			--min-edit keys-linear-float=69 --min-edit keys-bezier-float=327 --min-edit on-off=2545
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_mtl_write_corpus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 10800)

	# mtl_census.py: the material census (scene versions, NeL material script versions and stored
	# schemas, texmaps in NeL material slots, animated parameters, storage layouts); fails when a
	# file cannot be read by the census.
	ADD_TEST(NAME pipeline_max_mtl_census
		COMMAND ${Python3_EXECUTABLE} mtl_census.py --graphics ${NEL_CORPUS_GRAPHICS}
			--bin $<TARGET_FILE_DIR:pipeline_max_corpus_test>
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
	SET_TESTS_PROPERTIES(pipeline_max_mtl_census PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)

	# A tool that ends on an assertion opens the crash report window where that program lies beside it and there is no
	# console, and waits for it: every entry of this folder runs its tools without
	GET_PROPERTY(CORPUS_TESTS DIRECTORY PROPERTY TESTS)
	FOREACH(CORPUS_TEST ${CORPUS_TESTS})
		SET_PROPERTY(TEST ${CORPUS_TEST} APPEND PROPERTY ENVIRONMENT "NL_REPORT_TOOL=0")
	ENDFOREACH()

	IF (TARGET unit_test)
		ADD_DEPENDENCIES(unit_test pipeline_max_corpus_test pipeline_max_export_skel pipeline_max_export_anim pipeline_max_export_swt pipeline_max_export_ig pipeline_max_export_zone pipeline_max_export_shape pipeline_max_export_pacs_prim pipeline_max_export_cmb pipeline_max_export_veget pipeline_max_export_clod pipeline_max_node_props shape_lightmapper)
	ENDIF (TARGET unit_test)
ENDIF (Python3_Interpreter_FOUND)
