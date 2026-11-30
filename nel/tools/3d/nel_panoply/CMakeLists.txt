# nel_panoply: the color math of the panoply (the color variants of the character textures), shared by panoply_maker,
# the panoply preview tool and the NeL Material Editor. C++03. Consumers include "nel_panoply/<name>.h".

SET(NEL_PANOPLY_SOURCES
  color_mask.h
  color_modifier.cpp
  color_modifier.h
  panoply_variant.cpp
  panoply_variant.h
)

SOURCE_GROUP("" FILES ${NEL_PANOPLY_SOURCES})

NL_TARGET_LIB(nel_panoply ${NEL_PANOPLY_SOURCES})

TARGET_INCLUDE_DIRECTORIES(nel_panoply PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
TARGET_LINK_LIBRARIES(nel_panoply NeL::misc)
NL_DEFAULT_PROPS(nel_panoply "NeL, Tools, 3D: Panoply")
NL_ADD_RUNTIME_FLAGS(nel_panoply)

IF(WITH_INSTALL_LIBRARIES OR NOT WITH_STATIC)
  INSTALL(TARGETS nel_panoply LIBRARY DESTINATION ${NL_LIB_PREFIX} ARCHIVE DESTINATION ${NL_LIB_PREFIX} COMPONENT tools3d)
ENDIF()
