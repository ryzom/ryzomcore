# ryzom_client_config_common_test: what the configuration tools do with client.cfg (the configuration file with its
# root file, the settings of the pages, the driver names and the video modes), and how they have the 3D drivers
# probed by programs of their own. The files of the tests go under the build tree.

IF(NOT COMMAND add_test_executable)
  RETURN()
ENDIF()

add_test_executable(ryzom_client_config_common_test
        test_context.cpp
        test_files.cpp
        test_files.h
        cfg_file.test.cpp
        driver_probe.test.cpp
        hardware.test.cpp
        settings.test.cpp
        startup.test.cpp
)
# as the library: built in a tree with Qt, of which it has nothing
set_target_properties(ryzom_client_config_common_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_link_libraries(ryzom_client_config_common_test
        PRIVATE
        ryzom_client_config_common
        NeL::misc
        NeL::3d
)
target_compile_definitions(ryzom_client_config_common_test
        PRIVATE
        CLIENT_CONFIG_TEST_SCRATCH="${CMAKE_CURRENT_BINARY_DIR}/scratch/"
)

# The program the tests start in the place of a tool that probes a driver: it writes what a test asks for (a report,
# a part of one) and ends as the test asks (a crash, never)
add_executable(ryzom_client_config_probe_stub probe_stub.cpp)
set_target_properties(ryzom_client_config_probe_stub PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_dependencies(ryzom_client_config_common_test ryzom_client_config_probe_stub)
target_compile_definitions(ryzom_client_config_common_test
        PRIVATE
        CLIENT_CONFIG_TEST_PROBE_STUB="$<TARGET_FILE:ryzom_client_config_probe_stub>"
)
