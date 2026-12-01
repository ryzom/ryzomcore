ADD_EXECUTABLE(ryzom_configuration_qt WIN32)

# The texts of the tool are those of the game (the uiConfig* entries of the .uxt files), so it has no translations of
# its own. The texts of Qt itself (the context menu of an edit field) follow the language of the game through the
# qtbase translations of the Qt installation, which go into the resources of the tool: nothing more to deploy.
SET(CLIENT_CONFIG_QT_TRANSLATIONS "<RCC>\n    <qresource prefix=\"/qt_translations\">\n")
FOREACH(CLIENT_CONFIG_LANGUAGE en fr de ru es ja)
  SET(CLIENT_CONFIG_QM "${QT_TRANSLATIONS_DIR}/qtbase_${CLIENT_CONFIG_LANGUAGE}.qm")
  IF(EXISTS "${CLIENT_CONFIG_QM}")
    FILE(TO_CMAKE_PATH "${CLIENT_CONFIG_QM}" CLIENT_CONFIG_QM)
    STRING(APPEND CLIENT_CONFIG_QT_TRANSLATIONS "        <file alias=\"qtbase_${CLIENT_CONFIG_LANGUAGE}.qm\">${CLIENT_CONFIG_QM}</file>\n")
  ELSE()
    MESSAGE(STATUS "Ryzom Configuration Qt: Qt has no qtbase_${CLIENT_CONFIG_LANGUAGE}.qm in ${QT_TRANSLATIONS_DIR}, its own texts are in English in that language")
  ENDIF()
ENDFOREACH()
STRING(APPEND CLIENT_CONFIG_QT_TRANSLATIONS "    </qresource>\n</RCC>\n")
# written anew only when it changes
FILE(WRITE ${CMAKE_CURRENT_BINARY_DIR}/qt_translations.qrc.in "${CLIENT_CONFIG_QT_TRANSLATIONS}")
CONFIGURE_FILE(${CMAKE_CURRENT_BINARY_DIR}/qt_translations.qrc.in ${CMAKE_CURRENT_BINARY_DIR}/qt_translations.qrc COPYONLY)
target_sources(ryzom_configuration_qt
        PRIVATE
        resources/resources.qrc
        resources/client_config_qt.rc
        ${CMAKE_CURRENT_BINARY_DIR}/qt_translations.qrc
        ui/client_config_dialog.ui
        ui/display_settings_advanced_widget.ui
        ui/display_settings_details_widget.ui
        ui/display_settings_widget.ui
        ui/general_settings_widget.ui
        ui/sound_settings_widget.ui
        ui/sys_info_d3d_widget.ui
        ui/sys_info_opengl_widget.ui
        ui/sys_info_widget.ui
        src/button_text.cpp
        src/button_text.h
        src/client_config_dialog.cpp
        src/client_config_dialog.h
        src/display_settings_advanced_widget.cpp
        src/display_settings_advanced_widget.h
        src/display_settings_details_widget.cpp
        src/display_settings_details_widget.h
        src/display_settings_widget.cpp
        src/display_settings_widget.h
        src/general_settings_widget.cpp
        src/general_settings_widget.h
        src/localize.cpp
        src/localize.h
        src/main.cpp
        src/render_pages.cpp
        src/render_pages.h
        src/sound_settings_widget.cpp
        src/sound_settings_widget.h
        src/stdpch.cpp
        src/stdpch.h
        src/sys_info_d3d_widget.cpp
        src/sys_info_d3d_widget.h
        src/sys_info_opengl_widget.cpp
        src/sys_info_opengl_widget.h
        src/sys_info_widget.cpp
        src/sys_info_widget.h
        src/system.cpp
        src/system.h
        src/widget_base.h
)

TARGET_INCLUDE_DIRECTORIES(ryzom_configuration_qt
        PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}
)

set_property(TARGET ryzom_configuration_qt PROPERTY AUTOUIC_SEARCH_PATHS
        "${CMAKE_CURRENT_SOURCE_DIR}/ui"
)

NL_DEFAULT_PROPS(ryzom_configuration_qt "Ryzom, Tools: Ryzom Configuration Qt")
NL_ADD_RUNTIME_FLAGS(ryzom_configuration_qt)
NL_ADD_LIB_SUFFIX(ryzom_configuration_qt)

# Qt 5 and Qt 6, through the versionless targets
TARGET_LINK_LIBRARIES(ryzom_configuration_qt
        PRIVATE
        ryzom_client_config_common
        NeL::misc
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

IF (WITH_PCH)
    target_precompile_headers(ryzom_configuration_qt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/stdpch.h)
ENDIF ()

INSTALL(TARGETS ryzom_configuration_qt RUNTIME DESTINATION ${RYZOM_GAMES_PREFIX} COMPONENT client)
