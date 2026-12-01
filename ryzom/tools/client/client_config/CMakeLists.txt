# The configuration tool of the game on MFC, the original one. It looks and behaves as the Qt tool (client_config_qt)
# does, and has everything that is not a window from the library the two share (client_config_common).
# The hardware auto-configuration dialog of Nevrax (preset_dlg.cpp, preset_dlg.h) is not built.
SET(SRC
        StdAfx.cpp
        StdAfx.h
        base_dialog.cpp
        base_dialog.h
        client_config.cpp
        client_config.h
        client_configDlg.cpp
        client_configDlg.h
        display_advanced_dlg.cpp
        display_advanced_dlg.h
        display_details_dlg.cpp
        display_details_dlg.h
        display_dlg.cpp
        display_dlg.h
        display_information_d3d_dlg.cpp
        display_information_d3d_dlg.h
        display_information_gl_dlg.cpp
        display_information_gl_dlg.h
        general_dlg.cpp
        general_dlg.h
        int_edit.cpp
        int_edit.h
        layout.cpp
        layout.h
        localize.cpp
        localize.h
        render_pages.cpp
        render_pages.h
        resource.h
        sound_dlg.cpp
        sound_dlg.h
        system_information_dlg.cpp
        system_information_dlg.h
        client_config.rc
        res/client_config.rc2
        res/client_config.ico
        # the controls of the system in their current look, and the scale of the display
        client_config.manifest
)

SOURCE_GROUP("" FILES ${SRC})

SET(CMAKE_MFC_FLAG 2)
ADD_EXECUTABLE(ryzom_configuration WIN32 ${SRC})
SET_TARGET_PROPERTIES(ryzom_configuration PROPERTIES NL_MFC_UNICODE_APP ON) # unicode MFC GUI: pre-VS2010 links need the explicit wWinMain entry (see NL_DEFAULT_PROPS)
# built in a tree with Qt, of which it has nothing
SET_TARGET_PROPERTIES(ryzom_configuration PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_compile_definitions(ryzom_configuration PRIVATE ${MFC_DEFINITIONS})

TARGET_LINK_LIBRARIES(ryzom_configuration
        PRIVATE
        ryzom_client_config_common
        NeL::misc
        msimg32
        uxtheme
)

NL_DEFAULT_PROPS(ryzom_configuration "Ryzom, Tools: Ryzom Configuration")
NL_ADD_RUNTIME_FLAGS(ryzom_configuration)
NL_ADD_LIB_SUFFIX(ryzom_configuration)

IF(WITH_PCH)
  target_precompile_headers(ryzom_configuration PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h)
ENDIF()

# beside the client, as the Qt tool
INSTALL(TARGETS ryzom_configuration RUNTIME DESTINATION ${RYZOM_GAMES_PREFIX} COMPONENT client)
