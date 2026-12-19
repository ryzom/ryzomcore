# The collision export evaluates the mesh of a node as the shape export does (MESHEVAL): it shares those source files
FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

ADD_EXECUTABLE(pipeline_max_export_cmb
	${SRCS}
	${HDRS}
	../pipeline_max_export_shape/scene_lib.cpp
	../pipeline_max_export_shape/scene_lib.h
	../pipeline_max_export_shape/mesh_eval.cpp
	../pipeline_max_export_shape/mesh_eval.h
	../pipeline_max_export_shape/material_build.cpp
	../pipeline_max_export_shape/material_build.h
	)

TARGET_LINK_LIBRARIES(pipeline_max_export_cmb
	pipeline_max
	pipeline_max_export_common
	nel_material
	NeL::misc
	NeL::3d
	NeL::pacs
)

NL_DEFAULT_PROPS(pipeline_max_export_cmb "NeL, Tools, 3D: Pipeline Max Export Cmb")
NL_ADD_RUNTIME_FLAGS(pipeline_max_export_cmb)

INSTALL(TARGETS pipeline_max_export_cmb RUNTIME DESTINATION bin COMPONENT toolsmisc)
