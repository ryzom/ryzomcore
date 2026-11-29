# nl_material_editor_doc_test: the document model of the NeL Material Editor (sessions, documents, undo commands, the
# backends, the sidecar, the probe). Scratch trees go under the build tree. The corpus tests read NEL_GRAPHICS_DIR and
# are skipped without it.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

add_test_executable(nl_material_editor_doc_test
  doc_test_environment.cpp
  doc_test_util.cpp
  doc_test_util.h
  fake_backend.cpp
  fake_backend.h
  ut_mtled_doc_assimp.test.cpp
  ut_mtled_doc_commands.test.cpp
  ut_mtled_doc_infile.test.cpp
  ut_mtled_doc_max.test.cpp
  ut_mtled_doc_max_save.test.cpp
  ut_mtled_doc_probe.it.cpp
  ut_mtled_doc_property.test.cpp
  ut_mtled_doc_sidecar.test.cpp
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
# The probe runs the editor, the sidecar is checked with mesh_export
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
IF(TARGET mesh_utils)
  target_compile_definitions(nl_material_editor_doc_test PRIVATE NL_MTLED_WITH_ASSIMP)
ENDIF()
set_tests_properties(nl_material_editor_doc_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_REPORT_TOOL=0")
