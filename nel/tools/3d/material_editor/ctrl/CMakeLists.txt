# nl_material_editor_ctrl: the control endpoint of the editor (--ctrl-listen), README.md "Control endpoint".
# The editor's executable links it; nothing of it runs without the option.

SET(NL_MATERIAL_EDITOR_CTRL_SOURCES
  ctrl_app.cpp
  ctrl_doc.cpp
  ctrl_export.cpp
  ctrl_input.cpp
  ctrl_input.h
  ctrl_material.cpp
  ctrl_method.cpp
  ctrl_method.h
  ctrl_node.cpp
  ctrl_project.cpp
  ctrl_scene.cpp
  ctrl_ui.cpp
  ctrl_view.cpp
  editor_ctrl.cpp
  editor_ctrl.h
)

ADD_LIBRARY(nl_material_editor_ctrl STATIC ${NL_MATERIAL_EDITOR_CTRL_SOURCES})
TARGET_LINK_LIBRARIES(nl_material_editor_ctrl PUBLIC nl_material_editor_lib)
TARGET_COMPILE_FEATURES(nl_material_editor_ctrl PUBLIC cxx_std_17)
NL_DEFAULT_PROPS(nl_material_editor_ctrl "NeL, Tools, 3D: Material Editor Control Endpoint")

IF(WITH_NEL_TESTS)
  ADD_SUBDIRECTORY(tests)
ENDIF()
