if (WITH_GEORGES)
    add_test_executable(nel_georges_test
            ut_georges_form.test.cpp
    )
    target_link_libraries(nel_georges_test
            PRIVATE
            NeL::georges
    )
endif ()

if (WITH_GUI)
    add_test_executable(nel_gui_test
            ut_gui_container.test.cpp
            ut_gui_edit_box.test.cpp
            ut_gui_text_context.h
            ut_gui_url_parser.test.cpp
    )
    # The url tests give their urls to the HTTP library the browser of the interface uses
    target_link_libraries(nel_gui_test
            PRIVATE
            NeL::gui
            CURL::libcurl
    )
endif ()

add_test_executable(nel_ligo_test
        ut_ligo_primitive.test.cpp
)
target_link_libraries(nel_ligo_test
        PRIVATE
        NeL::ligo
)
# The primitive tests write their files here
target_compile_definitions(nel_ligo_test
        PRIVATE
        NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_ligo_test_scratch/"
)

add_test_executable(nel_misc_test
        ut_misc_base64.test.cpp
        ut_misc_bitmap.test.cpp
        ut_misc_cmd_args.test.cpp
        ut_misc_co_task.test.cpp
        ut_misc_command.test.cpp
        ut_misc_common.test.cpp
        ut_misc_debug.test.cpp
        ut_misc_deep_ptr.test.cpp
        ut_misc_dynlibload.test.cpp
        ut_misc_file.test.cpp
        ut_misc_hierarchical_timer.test.cpp
        ut_misc_config_file.test.cpp
        ut_misc_i18n.test.cpp
        ut_misc_json.test.cpp
        ut_misc_matrix.test.cpp
        ut_misc_pack_file.test.cpp
        ut_misc_path_safety.test.cpp
        ut_misc_project_drive.test.cpp
        ut_misc_singleton.test.cpp
        ut_misc_sstring.test.cpp
        ut_misc_stream.test.cpp
        ut_misc_string_common.test.cpp
        ut_misc_system_info.test.cpp
        ut_misc_system_random.test.cpp
        ut_misc_types.test.cpp
        ut_misc_variable.test.cpp
        ut_misc_win_event_emitter.test.cpp
)
target_link_libraries(nel_misc_test
        PRIVATE
        NeL::misc
)
target_compile_definitions(nel_misc_test
        PUBLIC
        NEL_UNIT_BASE="${CMAKE_CURRENT_SOURCE_DIR}/"
)

if (WITH_3D)
    add_test_executable(nel_3d_test
            ut_3d_animation_read.test.cpp
            ut_3d_buffer_stream.test.cpp
            ut_3d_driver_report.test.cpp
            ut_3d_glsl_block_struct_reads.test.cpp
            ut_3d_material_serial.test.cpp
            ut_3d_mesh_mrm.test.cpp
            ut_3d_mesh_multi_lod.test.cpp
            ut_3d_mesh_scene.test.cpp
            ut_3d_particle_read.test.cpp
            ut_3d_point_light.test.cpp
            ut_3d_scene_animate.test.cpp
            ut_3d_shadow_skin.test.cpp
            ut_3d_shape_bank.test.cpp
            ut_3d_shape_bottom.test.cpp
            ut_3d_skeleton_shape.test.cpp
            ut_3d_skyline_packer.test.cpp
            ut_3d_texture_cube.test.cpp
            ut_3d_tile_bands.test.cpp
            ut_3d_mrm_levels.h
            ut_pipeline_scratch.h
    )
    target_link_libraries(nel_3d_test
            PRIVATE
            NeL::3d
    )
    # The shape bank tests read their files from here
    target_compile_definitions(nel_3d_test
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_3d_test_scratch/"
    )

    # The 3D drivers on the graphics card of the machine: a driver this build does not have is skipped, a driver it
    # has must load
    add_test_executable(nel_3d_driver_it
            ut_3d_driver.it.cpp
            ut_3d_driver_support.cpp
            ut_3d_driver_support.h
            ut_3d_mrm_levels.h
    )
    target_link_libraries(nel_3d_driver_it
            PRIVATE
            NeL::misc
            NeL::3d
    )
    if (WITH_DRIVER_OPENGL)
        target_compile_definitions(nel_3d_driver_it PRIVATE NL_UT_DRIVER_OPENGL)
    endif ()
    if (WITH_DRIVER_OPENGL3)
        target_compile_definitions(nel_3d_driver_it PRIVATE NL_UT_DRIVER_OPENGL3)
    endif ()
    if (WIN32 AND WITH_DRIVER_DIRECT3D)
        target_compile_definitions(nel_3d_driver_it PRIVATE NL_UT_DRIVER_DIRECT3D)
    endif ()
    if (WITH_DRIVER_OPENGLES3)
        target_compile_definitions(nel_3d_driver_it PRIVATE NL_UT_DRIVER_OPENGLES3)
    endif ()
    if (WITH_STATIC_DRIVERS)
        nl_add_static_vid_drivers(nel_3d_driver_it)
    else ()
        foreach (driver nel_drv_opengl nel_drv_opengl3 nel_drv_direct3d nel_drv_opengles3)
            if (TARGET ${driver}_win)
                add_dependencies(nel_3d_driver_it ${driver}_win)
            elseif (TARGET ${driver})
                add_dependencies(nel_3d_driver_it ${driver})
            endif ()
        endforeach ()
    endif ()
    # Each driver compiles its programs when it starts: a driver that hangs must fail the test, not the run. The
    # OpenGL ES driver compiles them through ANGLE for each display it sets, up to half a minute on a slow machine,
    # and its tests set more than a dozen
    set_tests_properties(nel_3d_driver_it PROPERTIES TIMEOUT 1200)

    # Draws with every 3D driver of the build, in a window that is never shown. The drivers are built with the test,
    # so that an incomplete build cannot leave a driver out.
    add_test_executable(nel_3d_light_table_it
            ut_3d_light_table.it.cpp
    )
    target_link_libraries(nel_3d_light_table_it
            PRIVATE
            NeL::3d
    )
    if (WITH_DRIVER_OPENGL)
        target_compile_definitions(nel_3d_light_table_it PRIVATE NL_UT_DRIVER_OPENGL)
    endif ()
    if (WITH_DRIVER_OPENGL3)
        target_compile_definitions(nel_3d_light_table_it PRIVATE NL_UT_DRIVER_OPENGL3)
    endif ()
    if (WIN32 AND WITH_DRIVER_DIRECT3D)
        target_compile_definitions(nel_3d_light_table_it PRIVATE NL_UT_DRIVER_DIRECT3D)
    endif ()
    foreach (driver nel_drv_opengl_win nel_drv_opengl3_win nel_drv_direct3d_win nel_drv_opengl nel_drv_opengl3)
        if (TARGET ${driver})
            add_dependencies(nel_3d_light_table_it ${driver})
        endif ()
    endforeach ()
    # Once more for each driver alone: the vertex programs of the wind tree are drawn by one driver of a process only
    if (WITH_DRIVER_OPENGL)
        add_test(NAME nel_3d_light_table_it_OpenGl COMMAND nel_3d_light_table_it --gtest_filter=*/OpenGl)
    endif ()
    if (WITH_DRIVER_OPENGL3)
        add_test(NAME nel_3d_light_table_it_OpenGl3 COMMAND nel_3d_light_table_it --gtest_filter=*/OpenGl3)
        # The programs of each material of the OpenGL 3 driver against its combined ones and legacy OpenGL
        add_test(NAME nel_3d_light_table_it_OpenGl3_per_material COMMAND nel_3d_light_table_it --gtest_filter=CUT3DLightTablePerMaterial.*)
    endif ()
    if (WIN32 AND WITH_DRIVER_DIRECT3D)
        add_test(NAME nel_3d_light_table_it_Direct3d COMMAND nel_3d_light_table_it --gtest_filter=*/Direct3d)
    endif ()

    # The look-at particles of a system that is animated when it is not drawn, with every 3D driver of the build
    add_test_executable(nel_3d_particle_it
            ut_3d_particle_look_at.it.cpp
    )
    target_link_libraries(nel_3d_particle_it
            PRIVATE
            NeL::3d
    )
    if (WITH_DRIVER_OPENGL)
        target_compile_definitions(nel_3d_particle_it PRIVATE NL_UT_DRIVER_OPENGL)
    endif ()
    if (WITH_DRIVER_OPENGL3)
        target_compile_definitions(nel_3d_particle_it PRIVATE NL_UT_DRIVER_OPENGL3)
    endif ()
    if (WIN32 AND WITH_DRIVER_DIRECT3D)
        target_compile_definitions(nel_3d_particle_it PRIVATE NL_UT_DRIVER_DIRECT3D)
    endif ()
    foreach (driver nel_drv_opengl_win nel_drv_opengl3_win nel_drv_direct3d_win nel_drv_opengl nel_drv_opengl3)
        if (TARGET ${driver})
            add_dependencies(nel_3d_particle_it ${driver})
        endif ()
    endforeach ()

    # The animation set a driver makes: the files of animations it adds, with the first driver of the build that loads (no
    # window is opened)
    add_test_executable(nel_3d_animation_set_it
            ut_3d_animation_set.it.cpp
            ut_pipeline_scratch.h
    )
    target_link_libraries(nel_3d_animation_set_it
            PRIVATE
            NeL::3d
    )
    target_compile_definitions(nel_3d_animation_set_it
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_3d_animation_set_it_scratch/"
    )
    if (WITH_DRIVER_OPENGL)
        target_compile_definitions(nel_3d_animation_set_it PRIVATE NL_UT_DRIVER_OPENGL)
    endif ()
    if (WITH_DRIVER_OPENGL3)
        target_compile_definitions(nel_3d_animation_set_it PRIVATE NL_UT_DRIVER_OPENGL3)
    endif ()
    if (WIN32 AND WITH_DRIVER_DIRECT3D)
        target_compile_definitions(nel_3d_animation_set_it PRIVATE NL_UT_DRIVER_DIRECT3D)
    endif ()
    foreach (driver nel_drv_opengl_win nel_drv_opengl3_win nel_drv_direct3d_win nel_drv_opengl nel_drv_opengl3)
        if (TARGET ${driver})
            add_dependencies(nel_3d_animation_set_it ${driver})
        endif ()
    endforeach ()
endif ()


# The tests of the tool libraries: a library its feature builds must be there, else the configuration stops
set(NL_UT_TOOLS_3D OFF)
if (WITH_NEL_TOOLS AND WITH_3D)
    set(NL_UT_TOOLS_3D ON)
endif ()
set(NL_UT_MAX_LIBRARY OFF)
if (NL_UT_TOOLS_3D AND (WITH_PIPELINE_NATIVE_OLE OR WITH_LIBGSF))
    set(NL_UT_MAX_LIBRARY ON)
endif ()
set(NL_UT_ASSIMP OFF)
if (NL_UT_TOOLS_3D AND WITH_ASSIMP)
    set(NL_UT_ASSIMP ON)
endif ()

require_test_target(nel_pipeline_test nelpipeline WITH_NEL_TOOLS "${WITH_NEL_TOOLS}" "the tests of the project configuration and the asset paths")
if (TARGET nelpipeline)
    add_test_executable(nel_pipeline_test
            ut_pipeline_asset_paths.test.cpp
            ut_pipeline_project_config.test.cpp
            ut_pipeline_scratch.h
    )
    target_link_libraries(nel_pipeline_test
            PRIVATE
            NeL::misc
            NeL::pipeline
    )
    # The tests build their synthetic project trees here
    target_compile_definitions(nel_pipeline_test
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_pipeline_test_scratch/"
    )
endif ()

# The lightmap calculation in memory on a scene built in code, and its files against the tool's
require_test_target(nel_3d_lightmapper_test shape_lightmapper "the 3D tools (WITH_NEL_TOOLS with WITH_3D)" "${NL_UT_TOOLS_3D}"
        "the tests of the lightmapper")
if (TARGET shape_lightmapper)
    add_test_executable(nel_3d_lightmapper_test
            ut_3d_mesh_lightmapper.test.cpp
            ut_pipeline_scratch.h
            ../3d/shape_lightmapper/lightmap_writer.cpp
            ../3d/shape_lightmapper/lightmap_writer.h
    )
    target_link_libraries(nel_3d_lightmapper_test
            PRIVATE
            NeL::misc
            NeL::3d
    )
    add_dependencies(nel_3d_lightmapper_test shape_lightmapper)
    target_compile_definitions(nel_3d_lightmapper_test
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_3d_lightmapper_test_scratch/"
            SLM_TOOL="$<TARGET_FILE:shape_lightmapper>"
    )
endif ()

# The helpers of the zone tools (their shared sources, compiled in as the tools do)
require_test_target(nel_zone_tools_test zone_dependencies "the 3D tools (WITH_NEL_TOOLS with WITH_3D)" "${NL_UT_TOOLS_3D}"
        "the tests of the zone tools")
if (TARGET zone_dependencies)
    add_test_executable(nel_zone_tools_test
            ut_3d_zone_range.test.cpp
            ../3d/zone_lib/zone_utility.cpp
            ../3d/zone_lib/zone_utility.h
    )
    target_link_libraries(nel_zone_tools_test
            PRIVATE
            NeL::misc
            NeL::3d
    )
endif ()

# The .max shape build in memory (the shape exporter's shared sources, compiled in as the tools do)
foreach (NL_UT_TARGET pipeline_max pipeline_max_export_common nel_gltf pipeline_max_export_shape)
    if (NOT TARGET ${NL_UT_TARGET})
        require_test_target(nel_max_shape_build_test ${NL_UT_TARGET} "the .max library (WITH_PIPELINE_NATIVE_OLE or WITH_LIBGSF, with the 3D tools)"
                "${NL_UT_MAX_LIBRARY}" "the tests of the .max shape build")
        break ()
    endif ()
endforeach ()
if (TARGET pipeline_max AND TARGET pipeline_max_export_common AND TARGET nel_gltf AND TARGET pipeline_max_export_shape)
    set(MAX_SHAPE_SOURCES
            ../3d/pipeline_max_export_shape/scene_lib.cpp
            ../3d/pipeline_max_export_shape/mesh_eval.cpp
            ../3d/pipeline_max_export_shape/material_build.cpp
            ../3d/pipeline_max_export_shape/mesh_build.cpp
            ../3d/pipeline_max_export_shape/interface_build.cpp
            ../3d/pipeline_max_export_shape/water_build.cpp
            ../3d/pipeline_max_export_shape/remanence_build.cpp
            ../3d/pipeline_max_export_shape/flare_build.cpp
            ../3d/pipeline_max_export_shape/anim_build.cpp
            ../3d/pipeline_max_export_shape/lm_scene_build.cpp
            ../3d/pipeline_max_export_shape/material_scene.cpp
            ../3d/pipeline_max_export_shape/max_shape_build.cpp
            ../3d/pipeline_max_export_shape/shape_compare.cpp
    )
    add_test_executable(nel_max_shape_build_test
            ut_max_shape_build.test.cpp
            ut_max_shape_build_lod.test.cpp
            ut_max_interface_weld.test.cpp
            ut_max_gltf_converter.test.cpp
            ut_max_shape_compare.test.cpp
            ut_max_node_matrix.test.cpp
            ut_max_object_matrix.test.cpp
            ut_max_matrix_arithmetic.test.cpp
            ut_max_quat_matrix.test.cpp
            ut_max_decomposition.test.cpp
            ut_max_uvw_map.test.cpp
            ut_max_primitive_mesh.test.cpp
            ut_max_noise.test.cpp
            ut_max_transform_reader.test.cpp
            ut_max_collision_mesh.test.cpp
            ut_max_spline_extrude.test.cpp
            ut_max_ligo_instance_group.test.cpp
            ut_max_file_time.test.cpp
            ut_max_tool_arguments.test.cpp
            ut_max_ligo_name.test.cpp
            ut_pipeline_scratch.h
            ut_max_edit_copy.h
            ${MAX_SHAPE_SOURCES}
    )
    target_link_libraries(nel_max_shape_build_test
            PRIVATE
            pipeline_max
            pipeline_max_export_common
            nel_material
            nel_gltf
            NeL::misc
            NeL::3d
            NeL::pipeline
    )
    # The exporter the in-memory build is compared with, the PACS primitive export, the in-repository sample scene,
    # and the test scene of the .max tools
    add_dependencies(nel_max_shape_build_test pipeline_max_export_shape pipeline_max_export_gltf pipeline_max_export_pacs_prim)
    target_compile_definitions(nel_max_shape_build_test
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_max_shape_build_test_scratch/"
            PMB_SHAPE_EXPORTER="$<TARGET_FILE:pipeline_max_export_shape>"
            PMB_GLTF_CONVERTER="$<TARGET_FILE:pipeline_max_export_gltf>"
            PMB_PACS_EXPORTER="$<TARGET_FILE:pipeline_max_export_pacs_prim>"
            NEL_REPO_SOURCE="${CMAKE_SOURCE_DIR}/"
            PIPELINE_MAX_TEST_SCENE="${CMAKE_CURRENT_SOURCE_DIR}/../3d/pipeline_max/test_scene/test_scene.max"
            PIPELINE_MAX_TEST_KEYED_50="${CMAKE_CURRENT_SOURCE_DIR}/../3d/pipeline_max/test_scene/keyed_default_50.max"
    )
endif ()
# The skeleton tool on a file of the graphics folder (without it that test is left out)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_skel)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_skel)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_SKEL_EXPORTER="$<TARGET_FILE:pipeline_max_export_skel>")
endif ()
# The zone tool on the test scene (without it that test is left out)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_zone)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_zone)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_ZONE_EXPORTER="$<TARGET_FILE:pipeline_max_export_zone>")
endif ()
# The skeleton weight and collision tools on the sample, which has nothing of their kinds (without them that part of the
# test is left out)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_swt)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_swt)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_SWT_EXPORTER="$<TARGET_FILE:pipeline_max_export_swt>")
endif ()
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_cmb)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_cmb)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_CMB_EXPORTER="$<TARGET_FILE:pipeline_max_export_cmb>")
    # The collision export's flow too, in memory on a scene a test changes (its main left out, as the glTF converter takes it)
    target_sources(nel_max_shape_build_test PRIVATE ../3d/pipeline_max_export_cmb/main.cpp)
    set_source_files_properties(../3d/pipeline_max_export_cmb/main.cpp PROPERTIES COMPILE_DEFINITIONS PMB_CMB_NO_MAIN)
    target_link_libraries(nel_max_shape_build_test PRIVATE NeL::pacs)
endif ()
# The instance group tool on ligo bricks of the graphics folder (without it those tests are left out)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_ig)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_ig)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_IG_EXPORTER="$<TARGET_FILE:pipeline_max_export_ig>")
endif ()
# The character LOD and vegetable tools, on their command lines (without them those tests are left out)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_clod)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_clod)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_CLOD_EXPORTER="$<TARGET_FILE:pipeline_max_export_clod>")
endif ()
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_veget)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_veget)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_VEGET_EXPORTER="$<TARGET_FILE:pipeline_max_export_veget>")
endif ()
# The node property, node mesh, asset path, dump and clean saver tools, on their command lines (without them those tests are
# left out)
foreach (NL_UT_TOOL pipeline_max_node_props pipeline_max_node_mesh pipeline_max_rewrite_assets pipeline_max_dump pipeline_max_clean_saver)
    if (TARGET nel_max_shape_build_test AND TARGET ${NL_UT_TOOL})
        add_dependencies(nel_max_shape_build_test ${NL_UT_TOOL})
        string(TOUPPER ${NL_UT_TOOL} NL_UT_TOOL_DEFINE)
        target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_TOOL_${NL_UT_TOOL_DEFINE}="$<TARGET_FILE:${NL_UT_TOOL}>")
    endif ()
endforeach ()
# The animation tool's authoring aid on files of the graphics folder (without it that test is skipped)
if (TARGET nel_max_shape_build_test AND TARGET pipeline_max_export_anim)
    add_dependencies(nel_max_shape_build_test pipeline_max_export_anim)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_ANIM_EXPORTER="$<TARGET_FILE:pipeline_max_export_anim>")
endif ()
# shape2obj on the multi-LOD shapes of the in-memory build (without it that test is skipped)
if (TARGET nel_max_shape_build_test AND TARGET shape2obj)
    add_dependencies(nel_max_shape_build_test shape2obj)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_SHAPE2OBJ="$<TARGET_FILE:shape2obj>")
endif ()
# The build from a glTF of the converter, for the tests that compare the glTF route with the exporter
if (TARGET nel_max_shape_build_test AND TARGET mesh_export)
    add_dependencies(nel_max_shape_build_test mesh_export)
    target_compile_definitions(nel_max_shape_build_test PRIVATE PMB_MESH_EXPORT="$<TARGET_FILE:mesh_export>")
endif ()

# The import / build / export steps of the assimp route (tool library)
require_test_target(nel_mesh_utils_test mesh_utils "WITH_ASSIMP (with the 3D tools)" "${NL_UT_ASSIMP}" "the tests of the assimp route")
if (TARGET mesh_utils)
    add_test_executable(nel_mesh_utils_test
            ut_mesh_utils_glb.test.cpp
            ut_mesh_utils_scene.test.cpp
            ut_nel_gltf_container.test.cpp
            ut_nel_gltf_json.test.cpp
            ut_glb_pack.h
            ut_pipeline_scratch.h
    )
    target_link_libraries(nel_mesh_utils_test
            PRIVATE
            mesh_utils
            NeL::misc
            NeL::3d
    )
    target_compile_definitions(nel_mesh_utils_test
            PRIVATE
            NEL_UNIT_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/nel_mesh_utils_test_scratch/"
    )
endif ()

add_test_executable(nel_net_test
        ut_net_address.test.cpp
        ut_net_layer3.test.cpp
        ut_net_login_cookie.test.cpp
        ut_net_message.test.cpp
        ut_net_module.test.cpp
)
target_link_libraries(nel_net_test
        PRIVATE
        NeL::misc
        NeL::net
)


add_test_executable(nel_web_http_client_it
        ut_web_http_client.it.cpp
)
target_link_libraries(nel_web_http_client_it
        PRIVATE
        NeL::web
)

# The Vorbis targets are the ones found for the directory of nel. With Hunter they belong to the directory of the sound
# library and cannot be used from here: the decoder tests are then left out.
if (WITH_SOUND AND TARGET Vorbis::vorbisfile AND TARGET Vorbis::vorbis)
    add_test_executable(nel_sound_test
            ut_sound_anim_manager.test.cpp
            ut_sound_audio_decoder.test.cpp
            ut_sound_audio_decoder_mp3.test.cpp
            ut_sound_failing_stream.h
    )
    target_link_libraries(nel_sound_test
            PRIVATE
            NeL::misc
            NeL::sound
            Vorbis::vorbisfile
            Vorbis::vorbis
    )
    target_include_directories(nel_sound_test
            PRIVATE
            ${OGG_INCLUDE_DIR}
    )
    # The tests encode their own Ogg Vorbis streams where the encoder library is installed, and are left out elsewhere.
    find_library(VORBISENC_LIBRARY NAMES vorbisenc libvorbisenc)
    if (VORBISENC_LIBRARY)
        target_compile_definitions(nel_sound_test
                PRIVATE
                NL_UT_HAVE_VORBISENC
        )
        target_link_libraries(nel_sound_test
                PRIVATE
                ${VORBISENC_LIBRARY}
                ${OGG_LIBRARY}
        )
    else ()
        message(STATUS "nel_sound_test: no vorbisenc library, the tests that encode a stream are left out")
    endif ()
    # With ffmpeg, IAudioDecoder creates the ffmpeg decoder for every file: the test of what it creates for a file
    # that is not Ogg Vorbis is left out, the tests of the Vorbis decoder itself stay.
    if (FFMPEG_FOUND)
        target_compile_definitions(nel_sound_test
                PRIVATE
                NL_UT_SOUND_FFMPEG
        )
    endif ()
    # A read loop of a decoder that does not end must fail the test, not hang the run.
    set_tests_properties(nel_sound_test PROPERTIES TIMEOUT 120)
elseif (WITH_SOUND)
    message(STATUS "nel_sound_test: left out, the Vorbis targets are not visible from the unit test directory")
endif ()

if (WITH_DRIVER_OPENAL)
    add_test_executable(nel_sound_openal_it
            ut_sound_openal.it.cpp
    )
    target_link_libraries(nel_sound_openal_it
            PRIVATE
            NeL::misc
            NeL::sound
    )
    add_dependencies(nel_sound_openal_it
            NeL::sound::OpenAL
    )
endif ()