# nl_material_editor: the NeL Material Editor (README.md). Everything but main() is a static library,
# so the tests link the objects the program runs.

SET(NL_MATERIAL_EDITOR_SOURCES
  app_log.cpp
  app_log.h
  command_line.cpp
  command_line.h
  editor_app.cpp
  editor_app.h
  editor_settings.cpp
  editor_settings.h
  icons.cpp
  icons.h
  project.cpp
  project.h
  script_runner.cpp
  script_runner.h
  theme.cpp
  theme.h
  ui/dependency_watcher.cpp
  ui/dependency_watcher.h
  ui/edit_interfaces.cpp
  ui/edit_interfaces.h
  ui/info_split.cpp
  ui/info_split.h
  ui/lighting_controller.cpp
  ui/lighting_controller.h
  ui/lighting_panel.cpp
  ui/lighting_panel.h
  ui/main_window.cpp
  ui/main_window.h
  ui/material_list_model.cpp
  ui/material_list_model.h
  ui/material_panel.cpp
  ui/material_panel.h
  ui/material_rollouts.cpp
  ui/material_rollouts.h
  ui/materials_panel.cpp
  ui/materials_panel.h
  ui/messages_panel.cpp
  ui/messages_panel.h
  ui/model_formats.cpp
  ui/model_formats.h
  ui/multi_sub_panel.cpp
  ui/multi_sub_panel.h
  ui/node_page.cpp
  ui/node_page.h
  ui/note_list.cpp
  ui/note_list.h
  ui/notice_bar.cpp
  ui/notice_bar.h
  ui/panel_frame.cpp
  ui/panel_frame.h
  ui/panoply_selector.cpp
  ui/panoply_selector.h
  ui/sample_cache.cpp
  ui/sample_cache.h
  ui/scene_file_commands.cpp
  ui/scene_file_commands.h
  ui/scene_panel.cpp
  ui/scene_panel.h
  ui/scene_tree_model.cpp
  ui/scene_tree_model.h
  ui/session_controller.cpp
  ui/session_controller.h
  ui/tool_tips.cpp
  ui/tool_tips.h
  viewport/display_modes.cpp
  viewport/display_modes.h
  viewport/file_lights.cpp
  viewport/file_lights.h
  viewport/helper_overlay.cpp
  viewport/helper_overlay.h
  viewport/hidden_window.cpp
  viewport/hidden_window.h
  viewport/lighting.cpp
  viewport/lighting.h
  viewport/lightmap_job.cpp
  viewport/lightmap_job.h
  viewport/lightmap_preview.cpp
  viewport/lightmap_preview.h
  viewport/lightmap_source.cpp
  viewport/lightmap_source.h
  # the lightmapped shape of a receiver as the standalone lightmapper builds it
  ../shape_lightmapper/lightmap_writer.cpp
  ../shape_lightmapper/lightmap_writer.h
  viewport/nav_cube.cpp
  viewport/nav_cube.h
  viewport/nav_cube_control.cpp
  viewport/nav_cube_control.h
  viewport/nav_input.cpp
  viewport/nav_input.h
  viewport/panoply_view.cpp
  viewport/panoply_view.h
  viewport/particle_preview.cpp
  viewport/particle_preview.h
  viewport/preview_material.cpp
  viewport/preview_material.h
  viewport/sample_renderer.cpp
  viewport/sample_renderer.h
  viewport/scene_binding.cpp
  viewport/scene_binding.h
  viewport/test_sphere.cpp
  viewport/test_sphere.h
  viewport/viewport_core.cpp
  viewport/viewport_core.h
  viewport/viewport_options.cpp
  viewport/viewport_options.h
  viewport/viewport_widget.cpp
  viewport/viewport_widget.h
  viewport/zone_light_preview.cpp
  viewport/zone_light_preview.h
  viewport/zone_view.cpp
  viewport/zone_view.h
)

ADD_LIBRARY(nl_material_editor_lib STATIC ${NL_MATERIAL_EDITOR_SOURCES})
# "nel_material/..." for the NeL Material library beside this directory
TARGET_INCLUDE_DIRECTORIES(nl_material_editor_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
# the Console tab is the tools' console (shared_widgets/command_log.h)
TARGET_LINK_LIBRARIES(nl_material_editor_lib PUBLIC nl_material_editor_widgets nel_material shared_widgets NeL::misc NeL::3d NeL::pipeline Qt::Core Qt::Gui Qt::Widgets)
TARGET_COMPILE_FEATURES(nl_material_editor_lib PUBLIC cxx_std_17)
NL_DEFAULT_PROPS(nl_material_editor_lib "NeL, Tools, 3D: Material Editor Library")

ADD_EXECUTABLE(nl_material_editor WIN32 main.cpp)
IF(WIN32)
  TARGET_SOURCES(nl_material_editor PRIVATE nl_material_editor.rc)
ENDIF()
TARGET_LINK_LIBRARIES(nl_material_editor PRIVATE nl_material_editor_lib)
NL_DEFAULT_PROPS(nl_material_editor "NeL, Tools, 3D: Material Editor")
NL_ADD_RUNTIME_FLAGS(nl_material_editor)
INSTALL(TARGETS nl_material_editor RUNTIME DESTINATION ${NL_BIN_PREFIX} COMPONENT tools3d)

# the property widgets and the dialogs, a directory of their own
ADD_SUBDIRECTORY(widgets)

# the document model (doc/), and the panels and the view bound to it (ui/document_binding.*)
ADD_SUBDIRECTORY(doc)
TARGET_SOURCES(nl_material_editor_lib PRIVATE ui/document_binding.cpp ui/document_binding.h)
TARGET_LINK_LIBRARIES(nl_material_editor_lib PUBLIC nl_material_editor_doc)

# the lights of the open model, read as each kind of file allows (viewport/file_lights.h)
IF(TARGET pipeline_max AND TARGET pipeline_max_export_common)
  TARGET_SOURCES(nl_material_editor_lib PRIVATE viewport/file_lights_max.cpp viewport/file_lights_max.h)
  TARGET_COMPILE_DEFINITIONS(nl_material_editor_lib PRIVATE NL_MTLED_WITH_MAX)
ENDIF()
IF(TARGET mesh_utils)
  TARGET_SOURCES(nl_material_editor_lib PRIVATE viewport/file_lights_assimp.cpp viewport/file_lights_assimp.h)
  TARGET_COMPILE_DEFINITIONS(nl_material_editor_lib PRIVATE NL_MTLED_WITH_ASSIMP)
ENDIF()

# the control endpoint (--ctrl-listen), for nel_mcp and the tests that drive the editor
ADD_SUBDIRECTORY(ctrl)
TARGET_LINK_LIBRARIES(nl_material_editor PRIVATE nl_material_editor_ctrl)

IF(WITH_NEL_TESTS)
  ADD_SUBDIRECTORY(tests)
ENDIF()
