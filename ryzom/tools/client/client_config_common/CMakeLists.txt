# What the Ryzom configuration tools do apart from their windows: the Qt tool (client_config_qt) and the MFC
# tool (client_config) are two faces of this library, so that they read and write the configuration the same way.
# No Qt and no MFC in here, and std::string in UTF-8 at its interface.
ADD_LIBRARY(ryzom_client_config_common STATIC
        cfg_file.cpp
        cfg_file.h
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

TARGET_LINK_LIBRARIES(ryzom_client_config_common
        PUBLIC
        NeL::misc
        PRIVATE
        NeL::3d
        NeL::snd_lowlevel
)

IF(WIN32)
  # the OpenGL information comes from a context of its own
  TARGET_LINK_LIBRARIES(ryzom_client_config_common PRIVATE opengl32 gdi32 user32)
ENDIF()

IF(WITH_RYZOM_STEAM)
  TARGET_COMPILE_DEFINITIONS(ryzom_client_config_common PRIVATE RZ_USE_STEAM)
ENDIF()

# built in a tree with Qt, of which it has nothing
SET_TARGET_PROPERTIES(ryzom_client_config_common PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

NL_DEFAULT_PROPS(ryzom_client_config_common "Ryzom, Tools: Ryzom Configuration Common")
NL_ADD_RUNTIME_FLAGS(ryzom_client_config_common)

ADD_SUBDIRECTORY(tests)
