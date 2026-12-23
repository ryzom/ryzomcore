SET(SRC tga2dds.cpp rgb565_dither.cpp rgb565_dither.h main.rc)

SOURCE_GROUP("" FILES ${SRC})

ADD_EXECUTABLE(tga2dds ${SRC})

TARGET_LINK_LIBRARIES(tga2dds PRIVATE s3tc_compressor NeL::misc NeL::3d)
NL_DEFAULT_PROPS(tga2dds "NeL, Tools, 3D: tga2dds")
NL_ADD_RUNTIME_FLAGS(tga2dds)

INSTALL(TARGETS tga2dds RUNTIME DESTINATION ${NL_BIN_PREFIX} COMPONENT tools3d)

IF(WITH_TESTING)
  FIND_PACKAGE(Python3 COMPONENTS Interpreter QUIET)
  IF(Python3_Interpreter_FOUND)
    ADD_TEST(NAME tga2dds_rgb565
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_rgb565.py $<TARGET_FILE:tga2dds>)
    ADD_TEST(NAME tga2dds_tile
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_tile.py $<TARGET_FILE:tga2dds>)
  ENDIF()
ENDIF()
