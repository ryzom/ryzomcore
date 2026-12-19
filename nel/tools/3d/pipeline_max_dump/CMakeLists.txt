FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_dump
	${SRCS}
	${HDRS}
	)

TARGET_LINK_LIBRARIES(pipeline_max_dump
	pipeline_max
	pipeline_max_export_common
	NeL::misc
)

NL_DEFAULT_PROPS(pipeline_max_dump "NeL, Tools, 3D: Pipeline Max Dump (Temporary Tool)")
NL_ADD_RUNTIME_FLAGS(pipeline_max_dump)

# The tool dumps the sample scene of the repository: it stopped at its start once, unseen
IF(WITH_NEL_TESTS)
	ADD_TEST(NAME pipeline_max_dump_sample COMMAND pipeline_max_dump ${CMAKE_SOURCE_DIR}/nel/samples/3d/cluster_viewer/max/street.max)
ENDIF()

INSTALL(TARGETS pipeline_max_dump RUNTIME DESTINATION bin COMPONENT toolsmisc)

