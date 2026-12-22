add_test_executable(nel_material_test
        ut_nel_material_catalogue.test.cpp
        ut_nel_material_logic.test.cpp
        ut_nel_material_placement.test.cpp
        ut_nel_material_build.test.cpp
        ut_nel_material_json.test.cpp
        ut_nel_gltf_material.test.cpp
        ut_nel_gltf_patch.test.cpp
)
target_link_libraries(nel_material_test
        PRIVATE
        nel_material
        nel_gltf
        NeL::misc
        NeL::3d
)
# The catalogue tests read the NeL Material script from the source tree.
target_compile_definitions(nel_material_test
        PRIVATE
        NEL_MATERIAL_SCRIPT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../plugin_max/scripts/startup/"
)

# The shape exporter's reading of the NeL Material into the parameter set; needs the .max library.
IF(WITH_PIPELINE_NATIVE_OLE OR WITH_LIBGSF)
    add_test_executable(nel_material_extract_test
            ut_nel_material_extract.test.cpp
            ../../pipeline_max_export_shape/scene_lib.cpp
            ../../pipeline_max_export_shape/material_build.cpp
    )
    target_link_libraries(nel_material_extract_test
            PRIVATE
            pipeline_max
            pipeline_max_export_common
            nel_material
            nel_gltf
            NeL::misc
            NeL::3d
    )
ENDIF()