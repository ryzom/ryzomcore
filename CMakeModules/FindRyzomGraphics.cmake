IF(NOT DEFINED NL_GRAPHICS_DIR OR NOT EXISTS "${NL_GRAPHICS_DIR}/fonts/ingame.ttf")
	FIND_PATH(_NL_GRAPHICS_DIR
		NAMES fonts/ingame.ttf
		HINTS
			$ENV{NL_GRAPHICS_DIR}
			${CMAKE_SOURCE_DIR}/../ryzomcore_graphics
			${CMAKE_SOURCE_DIR}/../graphics
		DOC "Path to a ryzomcore_graphics checkout (https://github.com/ryzom/ryzomcore_graphics)")
	IF(_NL_GRAPHICS_DIR)
		SET(NL_GRAPHICS_DIR "${_NL_GRAPHICS_DIR}" CACHE PATH
			"Path to a ryzomcore_graphics checkout (https://github.com/ryzom/ryzomcore_graphics)" FORCE)
		SET(RYZOM_GRAPHICS_FOUND ON)
	ELSE()
		SET(RYZOM_GRAPHICS_FOUND OFF)
	ENDIF()
ELSE()
	SET(RYZOM_GRAPHICS_FOUND ON)
ENDIF()
