# The zones of a scene built in memory: the tool writes them, the NeL Material Editor shows them
NL_TARGET_LIB(pipeline_max_export_zone_lib
	zone_export.cpp
	zone_export.h
	)

TARGET_LINK_LIBRARIES(pipeline_max_export_zone_lib
	pipeline_max
	pipeline_max_export_common
	NeL::misc
	NeL::3d
	NeL::ligo
)

SET_TARGET_PROPERTIES(pipeline_max_export_zone_lib PROPERTIES LINK_INTERFACE_LIBRARIES "")

NL_DEFAULT_PROPS(pipeline_max_export_zone_lib "NeL, Tools, 3D: Pipeline Max Export Zone (Library)")
NL_ADD_LIB_SUFFIX(pipeline_max_export_zone_lib)
NL_ADD_RUNTIME_FLAGS(pipeline_max_export_zone_lib)

IF(WITH_INSTALL_LIBRARIES OR NOT WITH_STATIC)
  INSTALL(TARGETS pipeline_max_export_zone_lib LIBRARY DESTINATION ${NL_LIB_PREFIX} ARCHIVE DESTINATION ${NL_LIB_PREFIX} COMPONENT libraries)
ENDIF()

ADD_EXECUTABLE(pipeline_max_export_zone
	main.cpp
	pmb_zone_gltf.h
	)

TARGET_LINK_LIBRARIES(pipeline_max_export_zone
	pipeline_max_export_zone_lib
	pipeline_max
	pipeline_max_export_common
	NeL::misc
	NeL::3d
	NeL::ligo
)

NL_DEFAULT_PROPS(pipeline_max_export_zone "NeL, Tools, 3D: Pipeline Max Export Zone")
NL_ADD_RUNTIME_FLAGS(pipeline_max_export_zone)

INSTALL(TARGETS pipeline_max_export_zone RUNTIME DESTINATION bin COMPONENT toolsmisc)
