FILE(GLOB SRC *.cpp *.h)

SOURCE_GROUP("" FILES ${SRC})

ADD_EXECUTABLE(pacs_find_path ${SRC})

TARGET_LINK_LIBRARIES(pacs_find_path PRIVATE NeL::misc NeL::pacs)
NL_DEFAULT_PROPS(pacs_find_path "NeL, Tools, PACS: pacs_find_path")
NL_ADD_RUNTIME_FLAGS(pacs_find_path)

INSTALL(TARGETS pacs_find_path RUNTIME DESTINATION ${NL_BIN_PREFIX} COMPONENT toolspacs)
