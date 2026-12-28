# view_report: shows the JSON report of the game data build, made by build_report.py --json.
# Builds in the Ryzom Core tree with WITH_QT5 or WITH_QT6, and on its own:
#   cmake -S tool/view_report -B build_viewer -DCMAKE_PREFIX_PATH=<qt install>
IF(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  CMAKE_MINIMUM_REQUIRED(VERSION 3.16)
  PROJECT(view_report CXX)
  IF(WIN32)
    ENABLE_LANGUAGE(RC)
  ENDIF()
  IF(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    SET(CMAKE_BUILD_TYPE Release)
  ENDIF()
  FIND_PACKAGE(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Gui Widgets)
  FIND_PACKAGE(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets)
  SET(VIEW_REPORT_STANDALONE ON)
ENDIF()

ADD_EXECUTABLE(view_report WIN32 view_report.cpp)
TARGET_COMPILE_FEATURES(view_report PRIVATE cxx_std_17)
TARGET_LINK_LIBRARIES(view_report PRIVATE Qt::Core Qt::Gui Qt::Widgets)
IF(WIN32)
  TARGET_SOURCES(view_report PRIVATE view_report.rc)
ENDIF()

IF(NOT VIEW_REPORT_STANDALONE)
  NL_DEFAULT_PROPS(view_report "Ryzom, Tools: View Build Report")
  NL_ADD_RUNTIME_FLAGS(view_report)
  INSTALL(TARGETS view_report RUNTIME DESTINATION ${NL_BIN_PREFIX} COMPONENT tools)
ENDIF()
