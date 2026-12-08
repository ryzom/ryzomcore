# nl_material_editor_ctrl_test: the control endpoint of the editor, in the test process (the editor of the
# integration tests with its endpoint, driven through the pipe) and as programs (the editor with --ctrl-listen,
# and nel_mcp speaking MCP). The endpoints of the tests are recorded in registry/ of this folder, never in the
# user's registry. Scratch trees go under scratch/ here.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

SET(MTLED_SHELL_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/../../tests)

add_test_executable(nl_material_editor_ctrl_test
  ctrl_test_client.cpp
  ctrl_test_client.h
  ctrl_test_support.cpp
  ctrl_test_support.h
  ut_mtled_ctrl.it.cpp
  ut_mtled_ctrl_glb.it.cpp
  ut_mtled_ctrl_ui.it.cpp
  ut_mtled_ctrl_process.it.cpp
  ${MTLED_SHELL_TESTS}/integration_support.cpp
  ${MTLED_SHELL_TESTS}/integration_support.h
  ${MTLED_SHELL_TESTS}/qt_test_environment.cpp
  ${MTLED_SHELL_TESTS}/test_tree.cpp
  ${MTLED_SHELL_TESTS}/test_tree.h
)
target_link_libraries(nl_material_editor_ctrl_test PRIVATE nl_material_editor_ctrl)
target_include_directories(nl_material_editor_ctrl_test PRIVATE ${MTLED_SHELL_TESTS})
target_compile_definitions(nl_material_editor_ctrl_test
  PRIVATE
  MTLED_TEST_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/scratch"
  MTLED_TEST_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}/screenshots"
  MTLED_CTRL_REGISTRY="${CMAKE_CURRENT_BINARY_DIR}/registry"
  MTLED_EDITOR_EXE="$<TARGET_FILE:nl_material_editor>"
  MTLED_REPO_SOURCE="${CMAKE_SOURCE_DIR}/"
)
# the load in progress is held in the .max backend while the test looks at it (doc/backend_max.h)
IF(TARGET pipeline_max AND TARGET pipeline_max_export_common)
  target_compile_definitions(nl_material_editor_ctrl_test PRIVATE NL_MTLED_WITH_MAX)
ENDIF()
# the programs the tests start (nel_mcp is built with the tools)
add_dependencies(nl_material_editor_ctrl_test nl_material_editor)
require_test_target(nl_material_editor_ctrl_test nel_mcp WITH_NEL_TOOLS "${WITH_NEL_TOOLS}" "the tests of the editor driven through nel_mcp")
IF(TARGET nel_mcp)
  add_dependencies(nl_material_editor_ctrl_test nel_mcp)
  target_compile_definitions(nl_material_editor_ctrl_test PRIVATE MTLED_NEL_MCP_EXE="$<TARGET_FILE:nel_mcp>")
ENDIF()
# the export of a model through the endpoint runs mesh_export beside the test, as the editor runs it beside itself
IF(TARGET mesh_export)
  add_dependencies(nl_material_editor_ctrl_test mesh_export)
ENDIF()
FOREACH(DRIVER nel_drv_opengl_win nel_drv_opengl3_win nel_drv_direct3d_win nel_drv_opengl nel_drv_opengl3)
  IF(TARGET ${DRIVER})
    add_dependencies(nl_material_editor_ctrl_test ${DRIVER})
  ENDIF()
ENDFOREACH()
set_tests_properties(nl_material_editor_ctrl_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_REPORT_TOOL=0;NL_MTLED_USER_DIR=${CMAKE_CURRENT_BINARY_DIR}/user_folder;NEL_CTRL_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry")
