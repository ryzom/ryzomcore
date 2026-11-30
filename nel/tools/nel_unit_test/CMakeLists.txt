if (WITH_GEORGES)
    add_test_executable(nel_georges_test
            ut_georges_form.test.cpp
    )
    target_link_libraries(nel_georges_test
            PRIVATE
            NeL::georges
    )
endif ()

add_test_executable(nel_ligo_test
        ut_ligo_primitive.test.cpp
)
target_link_libraries(nel_ligo_test
        PRIVATE
        NeL::ligo
)

add_test_executable(nel_misc_test
        ut_misc_base64.test.cpp
        ut_misc_bitmap.test.cpp
        ut_misc_co_task.test.cpp
        ut_misc_command.test.cpp
        ut_misc_common.test.cpp
        ut_misc_debug.test.cpp
        ut_misc_dynlibload.test.cpp
        ut_misc_file.test.cpp
        ut_misc_config_file.test.cpp
        ut_misc_i18n.test.cpp
        ut_misc_json.test.cpp
        ut_misc_pack_file.test.cpp
        ut_misc_path_safety.test.cpp
        ut_misc_singleton.test.cpp
        ut_misc_sstring.test.cpp
        ut_misc_stream.test.cpp
        ut_misc_string_common.test.cpp
        ut_misc_system_info.test.cpp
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
            ut_3d_glsl_block_struct_reads.test.cpp
            ut_3d_point_light.test.cpp
            ut_3d_skyline_packer.test.cpp
    )
    target_link_libraries(nel_3d_test
            PRIVATE
            NeL::3d
    )

    # The 3D drivers on the graphics card of the machine: a driver this build does not have is skipped, a driver it
    # has must load
    add_test_executable(nel_3d_driver_it
            ut_3d_driver.it.cpp
            ut_3d_driver_support.cpp
            ut_3d_driver_support.h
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
endif ()


add_test_executable(nel_net_test
        ut_net_address.test.cpp
        ut_net_layer3.test.cpp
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
            ut_sound_audio_decoder.test.cpp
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