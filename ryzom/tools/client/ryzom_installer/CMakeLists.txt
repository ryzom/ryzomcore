FILE(GLOB SRC src/*.cpp src/*.h res/*.rc)
FILE(GLOB CLIENT_INSTALL_HDR src/*.h)
FILE(GLOB CLIENT_INSTALL_UIS ui/*.ui)
FILE(GLOB CLIENT_INSTALL_BASE_TRANS translations/qtbase*.ts)
FILE(GLOB CLIENT_INSTALL_TRANS translations/ryzom_installer_*.ts)
FILE(GLOB CLIENT_INSTALL_RCS res/*.qrc)

CONFIGURE_FILE(translations/translations.qrc ${CMAKE_CURRENT_BINARY_DIR}/translations.qrc COPYONLY)
LIST(APPEND CLIENT_INSTALL_RCS ${CMAKE_CURRENT_BINARY_DIR}/translations.qrc)

#  uncomment this line if you want to update original translations
#  QT_CREATE_TRANSLATION(CLIENT_INSTALL_Q ${CLIENT_INSTALL_UIS} ${SRC} ${CLIENT_INSTALL_TRANS} OPTIONS -I ${CMAKE_CURRENT_SOURCE_DIR})
QT_ADD_TRANSLATION(CLIENT_INSTALL_QM ${CLIENT_INSTALL_TRANS} ${CLIENT_INSTALL_BASE_TRANS})
QT_ADD_RESOURCES(CLIENT_INSTALL_RC_SRCS ${CLIENT_INSTALL_RCS})
QT_WRAP_CPP(CLIENT_INSTALL_MOC_SRC ${CLIENT_INSTALL_HDR})
QT_WRAP_UI(CLIENT_INSTALL_UI_HDRS ${CLIENT_INSTALL_UIS})

SOURCE_GROUP("Source" FILES ${SRC})
SOURCE_GROUP("Resources" FILES ${CLIENT_INSTALL_RCS})
SOURCE_GROUP("Forms" FILES ${CLIENT_INSTALL_UIS})
SOURCE_GROUP("Generated Files" FILES ${CLIENT_INSTALL_UI_HDRS} ${CLIENT_INSTALL_MOC_SRC} ${CLIENT_INSTALL_RC_SRCS})
SOURCE_GROUP("Translation Files" FILES ${CLIENT_INSTALL_TRANS} ${CLIENT_INSTALL_BASE_TRANS})

# on Mac, create a .app Bundle
if(APPLE)
  SET(MACOSX_BUNDLE_INFO_STRING "Ryzom Installer")
  SET(MACOSX_BUNDLE_ICON_FILE "ryzom.icns")
  SET(MACOSX_BUNDLE_GUI_IDENTIFIER "com.winchgate.RyzomInstaller")
  SET(MACOSX_BUNDLE_LONG_VERSION_STRING ${RYZOM_VERSION})
  SET(MACOSX_BUNDLE_BUNDLE_NAME "Ryzom Installer")
  SET(MACOSX_BUNDLE_SHORT_VERSION_STRING ${RYZOM_VERSION})
  SET(MACOSX_BUNDLE_BUNDLE_VERSION "1.0")
  SET(MACOSX_BUNDLE_COPYRIGHT ${COPYRIGHT})
  SET(RYZOM_OUTPUT_DIR ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${MACOSX_BUNDLE_BUNDLE_NAME}.app)
  SET(RYZOM_CONTENTS_DIR ${RYZOM_OUTPUT_DIR}/Contents)
  SET(RYZOM_RESOURCES_DIR ${RYZOM_CONTENTS_DIR}/Resources)
  SET(MAC_RESOURCES_DIR ${CMAKE_SOURCE_DIR}/ryzom/client/macosx)
ENDIF()

ADD_EXECUTABLE(ryzom_installer_qt WIN32 MACOSX_BUNDLE ${SRC} ${CLIENT_INSTALL_MOC_SRC} ${CLIENT_INSTALL_UI_HDRS} ${CLIENT_INSTALL_RC_SRCS} ${CLIENT_INSTALL_TRANS} ${CLIENT_INSTALL_BASE_TRANS} ${CLIENT_INSTALL_QM})

# moc, uic and rcc are run by the macros above, CMAKE_AUTOMOC, AUTOUIC and AUTORCC (FindHelpers.cmake) would run them a
# second time, and do not find the forms
SET_TARGET_PROPERTIES(ryzom_installer_qt PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

TARGET_INCLUDE_DIRECTORIES(ryzom_installer_qt PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
TARGET_INCLUDE_DIRECTORIES(ryzom_installer_qt PRIVATE ${CMAKE_SOURCE_DIR}/nel/3rdparty/seven_zip ${ZLIB_INCLUDE_DIR})

IF(APPLE)
  SET_TARGET_PROPERTIES(ryzom_installer_qt PROPERTIES OUTPUT_NAME ${MACOSX_BUNDLE_BUNDLE_NAME})
  SET_TARGET_PROPERTIES(ryzom_installer_qt PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${MAC_RESOURCES_DIR}/Info.plist)
  ADD_CUSTOM_COMMAND(TARGET ryzom_installer_qt PRE_BUILD COMMAND mkdir -p ${RYZOM_RESOURCES_DIR})
  ADD_CUSTOM_COMMAND(TARGET ryzom_installer_qt POST_BUILD COMMAND cp ARGS -p ${MAC_RESOURCES_DIR}/PkgInfo ${RYZOM_CONTENTS_DIR})
  ADD_CUSTOM_COMMAND(TARGET ryzom_installer_qt POST_BUILD COMMAND cp ARGS -p ${MAC_RESOURCES_DIR}/ryzom.icns ${RYZOM_RESOURCES_DIR})

  IF(CODESIGN_ALLOCATE AND APPLE_CERTIFICATE)
    ADD_CUSTOM_COMMAND(TARGET ryzom_installer_qt POST_BUILD COMMAND CODESIGN_ALLOCATE=${CODESIGN_ALLOCATE} codesign -fs "${APPLE_CERTIFICATE}" "${RYZOM_OUTPUT_DIR}" COMMENT "Signing Ryzom Installer bundle...")
  ENDIF()
ENDIF()

NL_DEFAULT_PROPS(ryzom_installer_qt "Ryzom, Tools: Ryzom Installer" )
NL_ADD_RUNTIME_FLAGS(ryzom_installer_qt)
NL_ADD_LIB_SUFFIX(ryzom_installer_qt)
TARGET_LINK_LIBRARIES(ryzom_installer_qt
        PRIVATE
        NeL::misc
        NeL::sevenzip
        Qt::Core
        Qt::Gui
        Qt::Network
        Qt::Widgets
)

# The game and its data are downloaded by https
GET_TARGET_PROPERTY(CLIENT_INSTALL_QT_DISABLED Qt${QT_VERSION_MAJOR}::Network QT_DISABLED_PUBLIC_FEATURES)
IF("ssl" IN_LIST CLIENT_INSTALL_QT_DISABLED)
  MESSAGE(WARNING "Ryzom Installer: Qt ${QT_VERSION} is built without TLS, every download by https will fail. Build it with a Qt that has TLS, such as the Qt 6 of the externals (WITH_QT6)")
ENDIF()

IF(WIN32)
  TARGET_LINK_LIBRARIES(ryzom_installer_qt
          PRIVATE
          NeL::misc
          ${WINSDK_LIBRARY_DIR}/Version.lib
  )
  # Qt 6 has no WinExtras: the progress is not shown on the button of the taskbar
  IF(NOT TARGET Qt6::Core)
    FIND_PACKAGE(Qt5WinExtras)
    TARGET_LINK_LIBRARIES(ryzom_installer_qt PRIVATE Qt::WinExtras)
  ENDIF()
ENDIF()

# NeL links the libpng of the externals, by its import library, and a static Qt 6 links a libpng of its own: the linker
# takes some functions from one and then meets them again in the other. Everything comes from the one of Qt when that is
# linked whole, the import library is then asked for nothing.
IF(MSVC AND TARGET Qt6::BundledLibpng)
  TARGET_LINK_LIBRARIES(ryzom_installer_qt PRIVATE $<LINK_LIBRARY:WHOLE_ARCHIVE,Qt6::BundledLibpng>)
  SET_PROPERTY(TARGET ryzom_installer_qt PROPERTY "LINK_LIBRARY_OVERRIDE_Qt6::BundledLibpng" WHOLE_ARCHIVE)
ENDIF()

IF(WITH_PCH)
  target_precompile_headers(ryzom_installer_qt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/stdpch.h)
ENDIF()

INSTALL(TARGETS ryzom_installer_qt RUNTIME DESTINATION ${RYZOM_GAMES_PREFIX} COMPONENT client BUNDLE DESTINATION . COMPONENT client)
