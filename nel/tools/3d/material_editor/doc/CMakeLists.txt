# nl_material_editor_doc: the document model of the NeL Material Editor: the session (project, path rules, open
# documents, undo group), documents with their material trees and undo commands, the probe child process, and the
# backends that load, build and save the model files. Qt Core and Gui only (QUndoStack is in Qt Gui in Qt 6 and in
# Qt Widgets in Qt 5); nothing of ui/ or viewport/. Consumers include the headers as "doc/<name>.h".

SET(NL_MATERIAL_EDITOR_DOC_SOURCES
  backend.cpp
  backend.h
  commands.cpp
  commands.h
  doc_types.cpp
  doc_types.h
  document.cpp
  document.h
  export_tools.cpp
  export_tools.h
  gltf_files.cpp
  gltf_files.h
  material_node.cpp
  material_node.h
  node_props.cpp
  node_props.h
  panoply.cpp
  panoply.h
  param_diff.cpp
  param_diff.h
  particle_system.cpp
  particle_system.h
  path_text.cpp
  path_text.h
  probe.cpp
  probe.h
  scene_export.cpp
  scene_export.h
  scene_node.cpp
  scene_node.h
  session.cpp
  session.h
  sidecar.cpp
  sidecar.h
  texture_resolver.cpp
  texture_resolver.h
  user_folders.cpp
  user_folders.h
  water_preview.cpp
  water_preview.h
  workspace.cpp
  workspace.h
)
SET(NL_MATERIAL_EDITOR_DOC_LIBS nel_material nel_scene_props nel_gltf nel_panoply NeL::misc NeL::3d NeL::pipeline Qt::Core Qt::Gui)
IF(QT_VERSION_MAJOR EQUAL 5)
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_LIBS Qt::Widgets)
ENDIF()
SET(NL_MATERIAL_EDITOR_DOC_DEFINITIONS)

# .max files: the shape exporter's shared sources, compiled in as the unit tests and the zone painter do
IF(TARGET pipeline_max AND TARGET pipeline_max_export_common)
  SET(_SHP ${CMAKE_CURRENT_SOURCE_DIR}/../../pipeline_max_export_shape)
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_SOURCES
    backend_max.cpp
    backend_max.h
    landscape.cpp
    landscape.h
    max_writer.cpp
    max_writer.h
    ${_SHP}/scene_lib.cpp
    ${_SHP}/mesh_eval.cpp
    ${_SHP}/material_build.cpp
    ${_SHP}/mesh_build.cpp
    ${_SHP}/interface_build.cpp
    ${_SHP}/water_build.cpp
    ${_SHP}/remanence_build.cpp
    ${_SHP}/flare_build.cpp
    ${_SHP}/anim_build.cpp
    ${_SHP}/lm_scene_build.cpp
    ${_SHP}/material_scene.cpp
    ${_SHP}/max_shape_build.cpp
  )
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_LIBS pipeline_max_export_zone_lib pipeline_max pipeline_max_export_common NeL::ligo)
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_DEFINITIONS NL_MTLED_WITH_MAX)
ENDIF()

# Files assimp reads, with their materials sidecar
IF(TARGET mesh_utils)
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_SOURCES
    backend_assimp.cpp
    backend_assimp.h
    backend_assimp_nodes.cpp
    model_file_access.cpp
    model_file_access.h
  )
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_LIBS mesh_utils)
  LIST(APPEND NL_MATERIAL_EDITOR_DOC_DEFINITIONS NL_MTLED_WITH_ASSIMP)
ENDIF()

ADD_LIBRARY(nl_material_editor_doc STATIC ${NL_MATERIAL_EDITOR_DOC_SOURCES})
TARGET_INCLUDE_DIRECTORIES(nl_material_editor_doc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
TARGET_LINK_LIBRARIES(nl_material_editor_doc PUBLIC ${NL_MATERIAL_EDITOR_DOC_LIBS})
TARGET_COMPILE_DEFINITIONS(nl_material_editor_doc PRIVATE ${NL_MATERIAL_EDITOR_DOC_DEFINITIONS})
TARGET_COMPILE_FEATURES(nl_material_editor_doc PUBLIC cxx_std_17)
NL_DEFAULT_PROPS(nl_material_editor_doc "NeL, Tools, 3D: Material Editor Document")

# The editor's --probe mode runs the document backends
IF(TARGET nl_material_editor)
  TARGET_LINK_LIBRARIES(nl_material_editor PRIVATE nl_material_editor_doc)
ENDIF()

IF(WITH_NEL_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt)
  ADD_SUBDIRECTORY(tests)
ENDIF()
