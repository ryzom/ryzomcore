
FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)
IF (WIN32)
	FILE(GLOB RSRC *.rc)
ENDIF (WIN32)
FILE(GLOB RESOURCES *.qrc)

SOURCE_GROUP("" FILES ${SRCS} ${HDRS} ${RSRC} ${RESOURCES})


ADD_EXECUTABLE(nl_panoply_preview WIN32 ${SRC}
	${SRCS}
	${HDRS}
	${RSRC}
	${RESOURCES}
	)

TARGET_LINK_LIBRARIES(nl_panoply_preview
		PRIVATE
		nel_panoply
		NeL::misc
		NeL::3d
		shared_widgets
        Qt::Core
        Qt::Gui
        Qt::Widgets
)

NL_DEFAULT_PROPS(nl_panoply_preview "NeL, Tools, 3D: panoply_preview")
NL_ADD_RUNTIME_FLAGS(nl_panoply_preview)

INSTALL(TARGETS nl_panoply_preview RUNTIME DESTINATION ${NL_BIN_PREFIX} COMPONENT samples3d)
