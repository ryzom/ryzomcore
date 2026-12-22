# nl_material_editor_shell_test: the editor shell on the offscreen Qt platform. Scratch trees go under
# the build tree, pictures of the window under screenshots/ there.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

add_test_executable(nl_material_editor_shell_test
  integration_support.cpp
  integration_support.h
  memory_document.cpp
  memory_document.h
  qt_test_environment.cpp
  review_support.cpp
  review_support.h
  test_events.cpp
  test_events.h
  test_tree.cpp
  test_tree.h
  ../widgets/tests/test_rollouts.cpp
  ../widgets/tests/test_rollouts.h
  ut_mtled_dependencies.it.cpp
  ut_mtled_display.it.cpp
  ut_mtled_zone_display.it.cpp
  ut_mtled_file_commands.it.cpp
  ut_mtled_gltf_view.it.cpp
  ut_mtled_info_split.it.cpp
  ut_mtled_status_bar.it.cpp
  ut_mtled_integration.it.cpp
  ut_mtled_integration_edit.it.cpp
  ut_mtled_lighting.it.cpp
  ut_mtled_lightmaps.it.cpp
  ut_mtled_lights_tab.it.cpp
  ut_mtled_helper_overlay.test.cpp
  ut_mtled_nav_cube.it.cpp
  ut_mtled_nav_cube.test.cpp
  ut_mtled_navigation.test.cpp
  ut_mtled_node_page.it.cpp
  ut_mtled_notes.test.cpp
  ut_mtled_notice_bar.test.cpp
  ut_mtled_panoply.it.cpp
  ut_mtled_console.test.cpp
  ut_mtled_project.test.cpp
  ut_mtled_rollouts.test.cpp
  ut_mtled_scene.it.cpp
  ut_mtled_scene_panel.test.cpp
  ut_mtled_session.test.cpp
  ut_mtled_settings.test.cpp
  ut_mtled_window.test.cpp
  ut_mtled_review.it.cpp
  ut_mtled_review_app.it.cpp
  ut_mtled_review_guide.it.cpp
  ut_mtled_review_tabs.it.cpp
  ut_mtled_robustness.it.cpp
  ut_mtled_script.it.cpp
  ut_mtled_thumbnail.it.cpp
  ut_mtled_view_animation.it.cpp
  ut_mtled_view_input.it.cpp
  ut_mtled_viewport.it.cpp
  ut_mtled_zones.it.cpp
)
target_link_libraries(nl_material_editor_shell_test
  PRIVATE
  nl_material_editor_lib
)
# the rollouts transcribed by hand in the widgets tests, which the generated ones are compared with
target_include_directories(nl_material_editor_shell_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../widgets/tests)
target_compile_definitions(nl_material_editor_shell_test
  PRIVATE
  MTLED_TEST_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/scratch"
  MTLED_TEST_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}/screenshots"
  MTLED_REVIEW_OUTPUT="${CMAKE_BINARY_DIR}/review"
  MTLED_REVIEW_APP_OUTPUT="${CMAKE_BINARY_DIR}/review_app"
  MTLED_REVIEW_GUIDE_OUTPUT="${CMAKE_BINARY_DIR}/review_guide"
  MTLED_REVIEW_LIGHTING_OUTPUT="${CMAKE_BINARY_DIR}/review_lighting"
  MTLED_REVIEW_LIGHTMAPS_OUTPUT="${CMAKE_BINARY_DIR}/review_lightmaps"
  MTLED_REVIEW_PANOPLY_OUTPUT="${CMAKE_BINARY_DIR}/review_panoply"
  MTLED_EDITOR_EXE="$<TARGET_FILE:nl_material_editor>"
  MTLED_REPO_SOURCE="${CMAKE_SOURCE_DIR}/"
)
# the lights of generic models are read with assimp (viewport/file_lights_assimp.h); the sidecar the editor writes
# is read by mesh_export. A build with assimp has both (else the configuration stops), a build without leaves the
# tests that need them out with a warning
require_test_target(nl_material_editor_shell_test mesh_utils WITH_ASSIMP "${WITH_ASSIMP}" "the tests of generic models")
require_test_target(nl_material_editor_shell_test mesh_export WITH_ASSIMP "${WITH_ASSIMP}" "the tests that export the saved sidecars")
IF(TARGET mesh_utils)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE NL_MTLED_WITH_ASSIMP)
ENDIF()
# the slow loads of the robustness tests stop the .max backend in its load (doc/backend_max.h)
IF(TARGET pipeline_max AND TARGET pipeline_max_export_common)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE NL_MTLED_WITH_MAX)
ENDIF()
IF(TARGET mesh_export)
  add_dependencies(nl_material_editor_shell_test mesh_export)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE MTLED_MESH_EXPORT_EXE="$<TARGET_FILE:mesh_export>")
ENDIF()
# the script test runs the program
add_dependencies(nl_material_editor_shell_test nl_material_editor)
# Export Scene and Save As glTF run the export tools beside the program (beside the test here); a tool not built skips
# the tests that need it
FOREACH(MTLED_TOOL pipeline_max_export_shape pipeline_max_export_skel pipeline_max_export_anim pipeline_max_export_swt pipeline_max_export_ig
    pipeline_max_export_cmb pipeline_max_export_pacs_prim pipeline_max_export_veget pipeline_max_export_zone pipeline_max_export_clod
    pipeline_max_export_gltf shape_lightmapper)
  IF(TARGET ${MTLED_TOOL})
    add_dependencies(nl_material_editor_shell_test ${MTLED_TOOL})
  ENDIF()
ENDFOREACH()
# the view tests draw with every driver of the build: they are built with the test, so that an incomplete build
# cannot skip them
FOREACH(DRIVER nel_drv_opengl_win nel_drv_opengl3_win nel_drv_direct3d_win nel_drv_opengl nel_drv_opengl3)
  IF(TARGET ${DRIVER})
    add_dependencies(nl_material_editor_shell_test ${DRIVER})
  ENDIF()
ENDFOREACH()
# the drivers of the build by the view's kinds: a test that needs one of them fails when it cannot load it
IF(TARGET nel_drv_opengl_win OR TARGET nel_drv_opengl)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE MTLED_BUILT_OPENGL)
ENDIF()
IF(TARGET nel_drv_opengl3_win OR TARGET nel_drv_opengl3)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE MTLED_BUILT_OPENGL3)
ENDIF()
IF(TARGET nel_drv_direct3d_win)
  target_compile_definitions(nl_material_editor_shell_test PRIVATE MTLED_BUILT_DIRECT3D)
ENDIF()
set_tests_properties(nl_material_editor_shell_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_REPORT_TOOL=0;NL_MTLED_USER_DIR=${CMAKE_CURRENT_BINARY_DIR}/user_folder;NEL_CTRL_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry")
