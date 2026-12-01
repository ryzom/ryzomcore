ADD_EXECUTABLE(ryzom_configuration_qt WIN32)

# The texts of the tool are those of the game (the uiConfig* entries of the .uxt files), so there are no Qt
# translations to build.
target_sources(ryzom_configuration_qt
        PRIVATE
        resources/resources.qrc
        resources/client_config_qt.rc
        ui/client_config_dialog.ui
        ui/display_settings_advanced_widget.ui
        ui/display_settings_details_widget.ui
        ui/display_settings_widget.ui
        ui/general_settings_widget.ui
        ui/sound_settings_widget.ui
        ui/sys_info_d3d_widget.ui
        ui/sys_info_opengl_widget.ui
        ui/sys_info_widget.ui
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
