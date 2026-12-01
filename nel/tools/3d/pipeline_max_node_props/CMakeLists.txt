FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_node_props
	${SRCS}
	${HDRS}
	)

TARGET_LINK_LIBRARIES(pipeline_max_node_props
	pipeline_max
	pipeline_max_export_common
	nel_scene_props
	NeL::misc
)

NL_DEFAULT_PROPS(pipeline_max_node_props "NeL, Tools, 3D: Pipeline Max Node Props")
NL_ADD_RUNTIME_FLAGS(pipeline_max_node_props)

INSTALL(TARGETS pipeline_max_node_props RUNTIME DESTINATION bin COMPONENT toolsmisc)
