FILE(GLOB TEST_SRCS *.cpp)
FILE(GLOB TEST_HDRS *.h)

add_test_executable(nl_material_editor_widgets_test ${TEST_SRCS} ${TEST_HDRS})

target_link_libraries(nl_material_editor_widgets_test
		PRIVATE
		nl_material_editor_widgets
)

# The tests build widgets and grab them into images: they never need a display. Tests that read the local graphics
# folder take its path from NEL_GRAPHICS_DIR and report themselves skipped without it.
set_tests_properties(nl_material_editor_widgets_test PROPERTIES
		ENVIRONMENT "QT_QPA_PLATFORM=offscreen;NL_MTLED_USER_DIR=${CMAKE_CURRENT_BINARY_DIR}/user_folder;NEL_CTRL_REGISTRY=${CMAKE_CURRENT_BINARY_DIR}/registry"
)
