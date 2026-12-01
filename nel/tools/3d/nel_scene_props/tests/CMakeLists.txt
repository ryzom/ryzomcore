add_test_executable(nel_scene_props_test
        ut_nel_scene_props.test.cpp
)
target_link_libraries(nel_scene_props_test
        PRIVATE
        nel_scene_props
        NeL::misc
)
# The table is checked against the entry numbers the exporters use and the defaults of the reference exporter plugin.
target_compile_definitions(nel_scene_props_test
        PRIVATE
        NEL_SCENE_PROPS_EXPORT_IDS="${CMAKE_CURRENT_SOURCE_DIR}/../../pipeline_max_export_common/export_ids.h"
        NEL_SCENE_PROPS_REFERENCE_IDS="${CMAKE_CURRENT_SOURCE_DIR}/../../plugin_max/nel_mesh_lib/export_appdata.h"
        NEL_SCENE_PROPS_TOOLS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../.."
)
