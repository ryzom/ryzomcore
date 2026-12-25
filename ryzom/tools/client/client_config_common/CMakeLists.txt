# What the Ryzom configuration tools do apart from their windows: the Qt tool (client_config_qt) and the MFC
# tool (client_config) are two faces of this library, so that they read and write the configuration the same way.
# No Qt and no MFC in here, and std::string in UTF-8 at its interface.
ADD_LIBRARY(ryzom_client_config_common STATIC
        cfg_file.cpp
        cfg_file.h
        driver_probe.cpp
        driver_probe.h
        hardware.cpp
        hardware.h
        localization.cpp
        localization.h
        pages.cpp
        pages.h
        settings.cpp
        settings.h
        startup.cpp
        startup.h
)

# the tools include the headers as "client_config_common/<name>.h"
TARGET_INCLUDE_DIRECTORIES(ryzom_client_config_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

# the report of a 3D driver (nel/3d/driver_report.h) is part of the interface
TARGET_LINK_LIBRARIES(ryzom_client_config_common
        PUBLIC
        NeL::misc
        NeL::3d
        PRIVATE
        NeL::snd_lowlevel
)

IF(WIN32)
  TARGET_LINK_LIBRARIES(ryzom_client_config_common PRIVATE user32)
ENDIF()

IF(WITH_RYZOM_STEAM)
  TARGET_COMPILE_DEFINITIONS(ryzom_client_config_common PRIVATE RZ_USE_STEAM)
ENDIF()
# NL_STATIC (the drivers linked into the program) is defined for the directory nel/ only (nel/CMakeLists.txt): the
# probes need it too, else they look for the library of a sound driver that the program has in itself, and find none
IF(WITH_STATIC_DRIVERS)
  TARGET_COMPILE_DEFINITIONS(ryzom_client_config_common PRIVATE NL_STATIC)
ENDIF()

# The tools start the client of this build under its own file name: with the suffixes of the configuration, and on
# macOS the program of the bundle. (The target is made after this directory; the expression is read when the build
# files are written.) A build without the client names it as such a build of the client would be named.
IF(WITH_RYZOM_CLIENT)
  TARGET_COMPILE_DEFINITIONS(ryzom_client_config_common PRIVATE "RYZOM_CLIENT_FILE_NAME=\"$<TARGET_FILE_NAME:ryzom_client>\"")
ENDIF()

# built in a tree with Qt, of which it has nothing
SET_TARGET_PROPERTIES(ryzom_client_config_common PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

NL_DEFAULT_PROPS(ryzom_client_config_common "Ryzom, Tools: Ryzom Configuration Common")
NL_ADD_RUNTIME_FLAGS(ryzom_client_config_common)

ADD_SUBDIRECTORY(tests)
