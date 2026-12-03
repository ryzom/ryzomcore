FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

# The realtime light decode is shared with the shape exporter's lightmap scene collection
ADD_EXECUTABLE(pipeline_max_export_ig
	${SRCS}
	${HDRS}
	../pipeline_max_export_shape/scene_lib.cpp
	../pipeline_max_export_shape/scene_lib.h
	../pipeline_max_export_shape/lm_scene_build.cpp
	../pipeline_max_export_shape/lm_scene_build.h
	)

TARGET_LINK_LIBRARIES(pipeline_max_export_ig
	pipeline_max
	pipeline_max_export_common
	NeL::misc
	NeL::3d
)

NL_DEFAULT_PROPS(pipeline_max_export_ig "NeL, Tools, 3D: Pipeline Max Export Ig")
NL_ADD_RUNTIME_FLAGS(pipeline_max_export_ig)

INSTALL(TARGETS pipeline_max_export_ig RUNTIME DESTINATION bin COMPONENT toolsmisc)
