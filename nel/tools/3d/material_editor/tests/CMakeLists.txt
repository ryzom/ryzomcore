# nl_material_editor_shell_test: the editor shell on the offscreen Qt platform. Scratch trees go under
# the build tree, pictures of the window under screenshots/ there.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

add_test_executable(nl_material_editor_shell_test
  qt_test_environment.cpp
  test_tree.cpp
  test_tree.h
  ut_mtled_browse.test.cpp
  ut_mtled_navigation.test.cpp
  ut_mtled_project.test.cpp
  ut_mtled_settings.test.cpp
  ut_mtled_window.test.cpp
  ut_mtled_script.it.cpp
  ut_mtled_viewport.it.cpp
)
target_link_libraries(nl_material_editor_shell_test
  PRIVATE
  nl_material_editor_lib
)
target_compile_definitions(nl_material_editor_shell_test
  PRIVATE
  MTLED_TEST_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/scratch"
  MTLED_TEST_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}/screenshots"
  MTLED_EDITOR_EXE="$<TARGET_FILE:nl_material_editor>"
)
# the script test runs the program
add_dependencies(nl_material_editor_shell_test nl_material_editor)
set_tests_properties(nl_material_editor_shell_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_REPORT_TOOL=0")
