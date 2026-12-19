# nl_material_editor_doc_test: the document model of the NeL Material Editor (sessions, documents, undo commands, the
# backends, the sidecar, the probe). Scratch trees go under the build tree. The corpus tests read NEL_GRAPHICS_DIR and
# are skipped without it.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

add_test_executable(nl_material_editor_doc_test
  doc_compare.cpp
  doc_compare.h
  doc_test_environment.cpp
  doc_test_util.cpp
  doc_test_util.h
  fake_backend.cpp
  fake_backend.h
  ut_mtled_doc_assimp.test.cpp
  ut_mtled_doc_commands.test.cpp
  ut_mtled_doc_export.test.cpp
  ut_mtled_doc_glb.test.cpp
  ut_mtled_doc_gltf_view.test.cpp
  ut_mtled_doc_infile.test.cpp
  ut_mtled_doc_max.test.cpp
  ut_mtled_doc_max_audit.test.cpp
  ut_mtled_doc_max_save.test.cpp
  ut_mtled_doc_model_node_props.test.cpp
  ut_mtled_doc_node_props.test.cpp
  ut_mtled_doc_panoply.test.cpp
  ut_mtled_doc_probe.it.cpp
  ut_mtled_doc_property.test.cpp
  ut_mtled_doc_scene.test.cpp
  ut_mtled_doc_scene_survey.test.cpp
  ut_mtled_doc_session.test.cpp
  ut_mtled_doc_sidecar.test.cpp
  ut_mtled_doc_user_folders.test.cpp
  ut_mtled_doc_workspace.test.cpp
  ut_mtled_doc_zones.test.cpp
)
target_link_libraries(nl_material_editor_doc_test
  PRIVATE
  nl_material_editor_doc
)
target_compile_definitions(nl_material_editor_doc_test
  PRIVATE
  NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/scratch/"
  NEL_REPO_SOURCE="${CMAKE_SOURCE_DIR}/"
)
# The probe runs the editor, the sidecar is checked with mesh_export, the .max save tests run the shape exporter.
# A target its feature builds must be there (else the configuration stops); a feature that is off leaves its tests
# out with a warning
SET(MTLED_DOC_MAX_LIBRARY OFF)
IF(WITH_PIPELINE_NATIVE_OLE OR WITH_LIBGSF)
  SET(MTLED_DOC_MAX_LIBRARY ON)
ENDIF()
require_test_target(nl_material_editor_doc_test nl_material_editor "the NeL Material Editor" ON "the tests of the probe")
require_test_target(nl_material_editor_doc_test mesh_utils WITH_ASSIMP "${WITH_ASSIMP}" "the tests of generic models")
require_test_target(nl_material_editor_doc_test mesh_export WITH_ASSIMP "${WITH_ASSIMP}" "the tests that export the saved sidecars")
FOREACH(MTLED_TARGET pipeline_max pipeline_max_export_common pipeline_max_export_shape)
  IF(NOT TARGET ${MTLED_TARGET})
    require_test_target(nl_material_editor_doc_test ${MTLED_TARGET} "WITH_PIPELINE_NATIVE_OLE or WITH_LIBGSF" "${MTLED_DOC_MAX_LIBRARY}" "the tests of .max files")
    BREAK()
  ENDIF()
ENDFOREACH()
IF(TARGET nl_material_editor)
  add_dependencies(nl_material_editor_doc_test nl_material_editor)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_EDITOR_EXE="$<TARGET_FILE:nl_material_editor>")
ENDIF()
IF(TARGET mesh_export)
  add_dependencies(nl_material_editor_doc_test mesh_export)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_MESH_EXPORT_EXE="$<TARGET_FILE:mesh_export>")
ENDIF()
IF(TARGET pipeline_max AND TARGET pipeline_max_export_common)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE NL_MTLED_WITH_MAX)
ENDIF()
# The .max save tests run the shape exporter on the saved files
IF(TARGET pipeline_max_export_shape)
  add_dependencies(nl_material_editor_doc_test pipeline_max_export_shape)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_SHAPE_EXPORT_EXE="$<TARGET_FILE:pipeline_max_export_shape>")
ENDIF()
# The zone tests compare the zones of a document with the zone exporter's files
IF(TARGET pipeline_max_export_zone)
  add_dependencies(nl_material_editor_doc_test pipeline_max_export_zone)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_ZONE_EXPORT_EXE="$<TARGET_FILE:pipeline_max_export_zone>")
ENDIF()
IF(TARGET mesh_utils)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE NL_MTLED_WITH_ASSIMP)
ENDIF()
# The export tests run the export tools beside the test program, as the editor runs them beside itself; a tool not built
# skips the tests of the graphics checkout
FOREACH(MTLED_TOOL pipeline_max_export_skel pipeline_max_export_anim pipeline_max_export_swt pipeline_max_export_ig pipeline_max_export_cmb
    pipeline_max_export_pacs_prim pipeline_max_export_veget pipeline_max_export_zone pipeline_max_export_clod pipeline_max_export_gltf shape_lightmapper)
  IF(TARGET ${MTLED_TOOL})
    add_dependencies(nl_material_editor_doc_test ${MTLED_TOOL})
  ENDIF()
ENDFOREACH()
# The thumbnail of a file the zone painter saved is read as that of a file the modelling program saved
IF(TARGET zone_painter)
  add_dependencies(nl_material_editor_doc_test zone_painter)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_ZONE_PAINTER_EXE="$<TARGET_FILE:zone_painter>")
ENDIF()
# The panoply variants are compared with panoply_maker's files (built with squish; without it that test is skipped)
IF(TARGET panoply_maker)
  add_dependencies(nl_material_editor_doc_test panoply_maker)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE MTLED_PANOPLY_MAKER_EXE="$<TARGET_FILE:panoply_maker>")
ENDIF()
set_tests_properties(nl_material_editor_doc_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_REPORT_TOOL=0;NL_MTLED_USER_DIR=${CMAKE_CURRENT_BINARY_DIR}/user_folder;NEL_CTRL_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry")
