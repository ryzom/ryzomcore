FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_clean_saver
	${SRCS}
	${HDRS}
	)

TARGET_LINK_LIBRARIES(pipeline_max_clean_saver
	pipeline_max
	pipeline_max_export_common
	NeL::misc
)

NL_DEFAULT_PROPS(pipeline_max_clean_saver "NeL, Tools, 3D: Pipeline Max Clean Saver")
NL_ADD_RUNTIME_FLAGS(pipeline_max_clean_saver)

INSTALL(TARGETS pipeline_max_clean_saver RUNTIME DESTINATION bin COMPONENT toolsmisc)
