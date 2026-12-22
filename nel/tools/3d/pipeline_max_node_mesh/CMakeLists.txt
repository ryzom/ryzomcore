FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_node_mesh
	${SRCS}
	${HDRS}
	)

TARGET_LINK_LIBRARIES(pipeline_max_node_mesh
	pipeline_max
	pipeline_max_export_common
	NeL::misc
)

NL_DEFAULT_PROPS(pipeline_max_node_mesh "NeL, Tools, 3D: Pipeline Max Node Mesh")
NL_ADD_RUNTIME_FLAGS(pipeline_max_node_mesh)

INSTALL(TARGETS pipeline_max_node_mesh RUNTIME DESTINATION bin COMPONENT toolsmisc)
