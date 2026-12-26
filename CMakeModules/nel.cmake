# Force Release configuration for compiler checks
SET(CMAKE_TRY_COMPILE_CONFIGURATION "Release")

# Force Release configuration by default
IF(NOT CMAKE_BUILD_TYPE)
  SET(CMAKE_BUILD_TYPE "Release" CACHE STRING "" FORCE)
ENDIF()

# Declare CMAKE_CONFIGURATION_TYPES before PROJECT
SET(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "" FORCE)

###
# Helper macro that generates .pc and installs it.
# Argument: name - the name of the .pc package, e.g. "nel-pacs.pc"
###
MACRO(NL_GEN_PC name)
  IF(NOT WIN32 AND WITH_INSTALL_LIBRARIES)
    CONFIGURE_FILE(${name}.in "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    INSTALL(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}" DESTINATION ${NL_LIB_PREFIX}/pkgconfig)
  ENDIF()
ENDMACRO(NL_GEN_PC)

###
#
###
MACRO(NL_TARGET_LIB name)
  IF(WITH_STATIC)
    ADD_LIBRARY(${name} STATIC ${ARGN})
  ELSE()
    ADD_LIBRARY(${name} SHARED ${ARGN})
  ENDIF()
ENDMACRO(NL_TARGET_LIB)

###
#
###
MACRO(NL_TARGET_DRIVER name)
  IF(WITH_STATIC_DRIVERS)
    ADD_LIBRARY(${name} STATIC ${ARGN})
  ELSE()
    ADD_LIBRARY(${name} MODULE ${ARGN})
  ENDIF()
ENDMACRO(NL_TARGET_DRIVER)

###
# Helper macro that sets the default library properties.
# Argument: name - the target name whose properties are being set
# Argument:
###
MACRO(NL_DEFAULT_PROPS name label)
  IF(TARGET revision)
    # explicitly say that the target depends on revision.h
    ADD_DEPENDENCIES(${name} revision)
  ENDIF()

  # Note: This is just a workaround for a CMake bug generating VS10 files with a colon in the project name.
  # CMake Bug ID: http://www.cmake.org/Bug/view.php?id=11819
  STRING(REGEX REPLACE "\\:" " -" proj_label ${label})
  SET_TARGET_PROPERTIES(${name} PROPERTIES PROJECT_LABEL ${proj_label})
  GET_TARGET_PROPERTY(type ${name} TYPE)
  IF(${type} STREQUAL SHARED_LIBRARY)
    # Set versions only if target is a shared library
    SET_TARGET_PROPERTIES(${name} PROPERTIES
      VERSION ${NL_VERSION} SOVERSION ${NL_VERSION_MAJOR})
    IF(NL_LIB_PREFIX)
      SET_TARGET_PROPERTIES(${name} PROPERTIES INSTALL_NAME_DIR ${NL_LIB_PREFIX})
    ENDIF()
  ENDIF()

  # VS2008 under Wine cannot use CMake's own manifest embedding: the non-incremental
  # vs_link_exe flow delegates to /MANIFEST:EMBED, VS2010+ syntax that VS2008's link.exe
  # rejects (LNK1117). Binaries shipped without their VC90 SxS manifest fail on real Windows
  # with LoadLibrary error 126 — the CRT only resolves through WinSxS there (hit by the 3ds
  # Max plugin set, PMD §10z-seize). Two alternative embedding mechanisms, toolchain-gated:
  #
  # NL_EMBED_SXS_MANIFEST_MT — the traditional VS2008 three-stage flow: link /MANIFEST writes
  # the sidecar next to the binary, a POST_BUILD mt.exe pass embeds it as RT_MANIFEST (id 1
  # for EXEs, id 2 = ISOLATIONAWARE for DLLs). The linker-generated manifest is exact per
  # target (CRT and, when linked, MFC dependent assemblies, RTM 9.0.21022.8 versions;
  # publisher policy upgrades to the installed redist — the VS2008 default convention).
  # Requires a working mt.exe: under Wine that means a prefix with real .NET 2.0 (mt
  # instantiates the CLR metadata dispenser even for native manifests and page-faults
  # without an engine behind mscoree; the packaged CI prefix carries it).
  #
  # NL_EMBED_SXS_MANIFEST_RC — fallback for prefixes without a working mt.exe: embed a static
  # dependent-assembly manifest through the resource compiler (RT_MANIFEST = type 24; rc.exe
  # works fine under Wine). MFC detection is by directory _AFXDLL definition or the explicit
  # NL_SXS_MANIFEST_MFC target property; the static manifests live in CMakeModules/manifests/.
  #
  # Real-Windows builds set neither and keep CMake's own embedding; the mechanisms are
  # mutually exclusive (mt collides with an existing RT_MANIFEST resource).
  # (the MT flow is applied at the END of this macro: the EXECUTABLE subsystem block below
  # overwrites LINK_FLAGS wholesale, so the appended /MANIFEST must come after it)
  IF(NL_EMBED_SXS_MANIFEST_RC AND MSVC AND MSVC_VERSION LESS 1600
     AND (${type} STREQUAL SHARED_LIBRARY OR ${type} STREQUAL MODULE_LIBRARY OR ${type} STREQUAL EXECUTABLE))
    IF(${type} STREQUAL EXECUTABLE)
      SET(_NL_MANIFEST_ID 1)
    ELSE()
      SET(_NL_MANIFEST_ID 2)
    ENDIF()
    # MFC detection: the _AFXDLL directory definition when it is already set at this point, or
    # the explicit NL_SXS_MANIFEST_MFC target property for directories that ADD_DEFINITIONS
    # after NL_DEFAULT_PROPS (object_viewer does).
    GET_DIRECTORY_PROPERTY(_NL_DIR_DEFS COMPILE_DEFINITIONS)
    GET_TARGET_PROPERTY(_NL_TGT_MFC ${name} NL_SXS_MANIFEST_MFC)
    # A target with a manifest of its own (the look of the controls, the scale of the display) names the whole
    # manifest for this path in NL_SXS_MANIFEST_FILE: a second manifest resource is not possible.
    GET_TARGET_PROPERTY(_NL_TGT_MANIFEST ${name} NL_SXS_MANIFEST_FILE)
    IF(_NL_TGT_MANIFEST)
      SET(_NL_MANIFEST_SRC ${_NL_TGT_MANIFEST})
    ELSEIF("${_NL_DIR_DEFS}" MATCHES "_AFXDLL" OR _NL_TGT_MFC)
      SET(_NL_MANIFEST_SRC ${CMAKE_SOURCE_DIR}/CMakeModules/manifests/vc90_crt_mfc.manifest)
    ELSE()
      SET(_NL_MANIFEST_SRC ${CMAKE_SOURCE_DIR}/CMakeModules/manifests/vc90_crt.manifest)
    ENDIF()
    # The manifest is copied next to the generated .rc and referenced by bare filename —
    # rc.exe resolves it relative to the .rc file's own directory, path-convention-free.
    CONFIGURE_FILE(${_NL_MANIFEST_SRC} ${CMAKE_CURRENT_BINARY_DIR}/${name}_sxs.manifest COPYONLY)
    FILE(WRITE ${CMAKE_CURRENT_BINARY_DIR}/${name}_sxs.rc "${_NL_MANIFEST_ID} 24 \"${name}_sxs.manifest\"\n")
    TARGET_SOURCES(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/${name}_sxs.rc)
  ENDIF()

  IF(${type} STREQUAL EXECUTABLE AND WIN32 AND NOT MINGW)
    # check if using a GUI
    GET_TARGET_PROPERTY(_VALUE ${name} WIN32_EXECUTABLE)

    IF(TARGET_X64)
      # Target Windows XP 64 bits
      SET(_SUBSYSTEM_VERSION "5.02")
    ELSE()
      # Target Windows XP
      SET(_SUBSYSTEM_VERSION "5.01")
    ENDIF()

    IF(_VALUE)
      # GUI
      SET(_SUBSYSTEM "WINDOWS")
    ELSE()
      # Console
      SET(_SUBSYSTEM "CONSOLE")
    ENDIF()

    # The image version comes from /VERSION, not from the VERSION property: on a Linux host (the Docker
    # builds under Wine) CMake names an executable with VERSION <name>.exe-<version> and adds a symlink
    # <name>.exe, which Windows cannot open
    SET_TARGET_PROPERTIES(${name} PROPERTIES
      COMPILE_FLAGS "/GA"
      LINK_FLAGS "/VERSION:${NL_VERSION_MAJOR}.${NL_VERSION_MINOR} /SUBSYSTEM:${_SUBSYSTEM},${_SUBSYSTEM_VERSION}")

    # Unicode MFC GUI apps: the VS-era linker infers the entry point by probing WinMain/
    # wWinMain in the command-line objects only — wWinMain lives in the MFC import lib
    # (mfcs90u), so inference locks onto the ANSI CRT startup and fails with an unresolved
    # _WinMain@16. Projects built inside Visual Studio inherit the explicit entry from the
    # IDE's Unicode linker defaults; standalone VC9 links need it spelled out, and so do the
    # links of any later MSVC outside Visual Studio (the NMake, jom and Ninja generators). Opt-in per
    # target (NL_MFC_UNICODE_APP property) — CMAKE_MFC_FLAG can't gate this: FindCustomMFC
    # sets it globally, and plain ANSI WinMain apps must keep the inferred entry.
    GET_TARGET_PROPERTY(_NL_MFC_APP ${name} NL_MFC_UNICODE_APP)
    IF(_VALUE AND MSVC AND _NL_MFC_APP AND (MSVC_VERSION LESS 1600 OR NOT CMAKE_GENERATOR MATCHES "^Visual Studio"))
      SET_PROPERTY(TARGET ${name} APPEND_STRING PROPERTY LINK_FLAGS " /ENTRY:wWinMainCRTStartup")
    ENDIF()
  ENDIF()

  # NL_EMBED_SXS_MANIFEST_MT — the traditional VS2008 three-stage manifest flow: link
  # /MANIFEST writes the sidecar next to the binary, a POST_BUILD mt.exe pass embeds it as
  # RT_MANIFEST (id 1 for EXEs, id 2 = ISOLATIONAWARE for DLLs). Applied last because the
  # EXECUTABLE subsystem block above overwrites LINK_FLAGS wholesale. The linker-generated
  # manifest is exact per target (CRT and, when linked, MFC dependent assemblies). Requires
  # a working mt.exe: under Wine that means a prefix with real .NET 2.0 (mt instantiates the
  # CLR metadata dispenser even for native manifests and page-faults without an engine
  # behind mscoree; the packaged CI prefix carries it).
  IF(NL_EMBED_SXS_MANIFEST_MT AND MSVC AND MSVC_VERSION LESS 1600
     AND (${type} STREQUAL SHARED_LIBRARY OR ${type} STREQUAL MODULE_LIBRARY OR ${type} STREQUAL EXECUTABLE)
     AND CMAKE_VERSION VERSION_LESS 3.30)
    # CMake 3.30+ forwards --msvc-ver to its vs_link tool, detects the pre-VS2010 linker
    # and runs the classic link-manifest-then-mt pass itself with internally consistent
    # sidecar paths — adding our own /MANIFEST + POST_BUILD there just fights it. This
    # block only fills the gap for older CMake, whose vs_link assumes /MANIFEST:EMBED
    # (VS2010+ syntax the winecl-link wrapper must strip) and never invokes mt.
    IF(${type} STREQUAL EXECUTABLE)
      SET(_NL_MANIFEST_ID 1)
    ELSE()
      SET(_NL_MANIFEST_ID 2)
    ENDIF()
    # /MANIFEST alone: the linker's default sidecar name is <output>.manifest next to the
    # binary, which is exactly what the mt pass consumes — no /MANIFESTFILE needed. The
    # embed_manifest.sh wrapper treats a missing sidecar as success.
    SET_PROPERTY(TARGET ${name} APPEND_STRING PROPERTY LINK_FLAGS " /MANIFEST")
    ADD_CUSTOM_COMMAND(TARGET ${name} POST_BUILD
      COMMAND "${CMAKE_SOURCE_DIR}/tool/wine_vs2008/embed_manifest.sh" "${CMAKE_MT}" "$<TARGET_FILE:${name}>" "${_NL_MANIFEST_ID}"
      COMMENT "Embedding SxS manifest (mt) ${name}"
      VERBATIM)
  ENDIF()
ENDMACRO(NL_DEFAULT_PROPS)

###
# Adds the target suffix on Windows.
# Argument: name - the library's target name.
###
MACRO(NL_ADD_LIB_SUFFIX name)
  IF(WIN32)
    SET_TARGET_PROPERTIES(${name} PROPERTIES DEBUG_POSTFIX "_d" RELEASE_POSTFIX "_r")
  ENDIF()
ENDMACRO(NL_ADD_LIB_SUFFIX)

###
# Adds the runtime link flags for Win32 binaries and links STLport.
# Argument: name - the target to add the link flags to.
###
MACRO(NL_ADD_RUNTIME_FLAGS name)
  IF(WIN32)
#    SET_TARGET_PROPERTIES(${name} PROPERTIES
#      LINK_FLAGS_DEBUG "${CMAKE_LINK_FLAGS_DEBUG}"
#      LINK_FLAGS_RELEASE "${CMAKE_LINK_FLAGS_RELEASE}")
  ENDIF()
  IF(WITH_STLPORT)
    # Appended to the property rather than through TARGET_LINK_LIBRARIES: the targets use both the plain
    # and the keyword signature of TARGET_LINK_LIBRARIES, which CMake does not allow mixing. The property
    # takes no optimized and debug keywords, so those become generator expressions.
    SET(_NL_RUNTIME_LIBS)
    SET(_NL_RUNTIME_CONFIG)
    FOREACH(_NL_LIB ${STLPORT_LIBRARIES} ${CMAKE_THREAD_LIBS_INIT})
      IF(_NL_LIB STREQUAL "optimized")
        SET(_NL_RUNTIME_CONFIG "$<NOT:$<CONFIG:Debug>>")
      ELSEIF(_NL_LIB STREQUAL "debug")
        SET(_NL_RUNTIME_CONFIG "$<CONFIG:Debug>")
      ELSEIF(_NL_LIB STREQUAL "general")
        SET(_NL_RUNTIME_CONFIG)
      ELSEIF(_NL_RUNTIME_CONFIG)
        LIST(APPEND _NL_RUNTIME_LIBS "$<${_NL_RUNTIME_CONFIG}:${_NL_LIB}>")
        SET(_NL_RUNTIME_CONFIG)
      ELSE()
        LIST(APPEND _NL_RUNTIME_LIBS "${_NL_LIB}")
      ENDIF()
    ENDFOREACH()
    SET_PROPERTY(TARGET ${name} APPEND PROPERTY LINK_LIBRARIES ${_NL_RUNTIME_LIBS})
  ENDIF()
ENDMACRO(NL_ADD_RUNTIME_FLAGS)

###
# Fix for MFC "regular DLL" targets (LNK2005 DllMain conflict).
# _USRDLL tells MFC this is a regular DLL (not an extension DLL), which controls
# DLL entry point setup and library pragma directives in MFC headers.
# Argument: name - the MFC SHARED library target.
###
MACRO(NL_MFC_DLL_WORKAROUND name)
  IF(MSVC)
    TARGET_COMPILE_DEFINITIONS(${name} PRIVATE _USRDLL)
    # The static-portion MFC lib is toolset-versioned (mfcs90u for VC9, mfcs140u for
    # VS2015+); pick by compiler version rather than hardcoding the modern one.
    IF(MSVC_VERSION LESS 1500)
      SET(_NL_MFCS_VER 80)
    ELSEIF(MSVC_VERSION LESS 1600)
      SET(_NL_MFCS_VER 90)
    ELSE()
      SET(_NL_MFCS_VER 140)
    ENDIF()
    TARGET_LINK_LIBRARIES(${name} PRIVATE
      $<$<CONFIG:Debug>:mfcs${_NL_MFCS_VER}ud>
      $<$<CONFIG:Release>:mfcs${_NL_MFCS_VER}u>
    )
  ENDIF()
ENDMACRO(NL_MFC_DLL_WORKAROUND)

MACRO(NL_ADD_STATIC_VID_DRIVERS name)
IF(HUNTER_ENABLED)
  IF(WIN32)
    SET(drv_suffix "_win")
  ELSE()
    SET(drv_suffix "")
  ENDIF()
  IF(WIN32 AND WITH_DRIVER_DIRECT3D)
    TARGET_LINK_LIBRARIES(${name} nel_drv_direct3d${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_OPENGL)
    TARGET_LINK_LIBRARIES(${name} nel_drv_opengl${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_OPENGL3)
    TARGET_LINK_LIBRARIES(${name} nel_drv_opengl3${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_OPENGLES)
    TARGET_LINK_LIBRARIES(${name} nel_drv_opengles${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_OPENGLES3)
    TARGET_LINK_LIBRARIES(${name} nel_drv_opengles3${drv_suffix})
  ENDIF()
ELSE()
  IF(WITH_STATIC_DRIVERS)
    IF(WIN32)
      IF(WITH_DRIVER_DIRECT3D)
        TARGET_LINK_LIBRARIES(${name} nel_drv_direct3d_win)
      ENDIF()
    ENDIF()

    IF(WITH_DRIVER_OPENGL)
      IF(WIN32)
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengl_win)
      ELSE()
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengl)
      ENDIF()
    ENDIF()
	
    IF(WITH_DRIVER_OPENGL3)
      IF(WIN32)
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengl3_win)
      ELSE(WIN32)
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengl3)
      ENDIF()
    ENDIF()

    IF(WITH_DRIVER_OPENGLES)
      IF(WIN32)
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengles_win)
      ELSE()
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengles)
      ENDIF()
    ENDIF()

    IF(WITH_DRIVER_OPENGLES3)
      IF(WIN32)
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengles3_win)
      ELSE()
        TARGET_LINK_LIBRARIES(${name} nel_drv_opengles3)
      ENDIF()
    ENDIF()
  ENDIF()
ENDIF()#hunter
ENDMACRO(NL_ADD_STATIC_VID_DRIVERS)

MACRO(NL_ADD_STATIC_SND_DRIVERS name)
IF(HUNTER_ENABLED)
  IF(WIN32)
    SET(drv_suffix "_win")
  ELSE()
    SET(drv_suffix "")
  ENDIF()
  IF(WIN32 AND WITH_DRIVER_DSOUND)
    TARGET_LINK_LIBRARIES(${name} nel_drv_dsound${drv_suffix})
  ENDIF()
  IF(WIN32 AND WITH_DRIVER_XAUDIO2)
    TARGET_LINK_LIBRARIES(${name} nel_drv_xaudio2${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_FMOD)
    TARGET_LINK_LIBRARIES(${name} nel_drv_fmod${drv_suffix})
  ENDIF()
  IF(WITH_DRIVER_OPENAL)
    TARGET_LINK_LIBRARIES(${name} nel_drv_openal${drv_suffix})
  ENDIF()
ELSE()
  IF(WITH_STATIC_DRIVERS)
    IF(WIN32)
      IF(WITH_DRIVER_DSOUND)
        TARGET_LINK_LIBRARIES(${name} nel_drv_dsound_win)
      ENDIF()

      IF(WITH_DRIVER_XAUDIO2)
        TARGET_LINK_LIBRARIES(${name} nel_drv_xaudio2_win)
      ENDIF()

      IF(WITH_DRIVER_OPENAL)
        TARGET_LINK_LIBRARIES(${name} nel_drv_openal_win)
      ENDIF()

      IF(WITH_DRIVER_FMOD)
        TARGET_LINK_LIBRARIES(${name} nel_drv_fmod_win)
      ENDIF()
    ELSE()
      IF(WITH_DRIVER_OPENAL)
        TARGET_LINK_LIBRARIES(${name} nel_drv_openal)
      ENDIF()

      IF(WITH_DRIVER_FMOD)
        TARGET_LINK_LIBRARIES(${name} nel_drv_fmod)
      ENDIF()
    ENDIF()

  ENDIF()
ENDIF() #hunter
ENDMACRO(NL_ADD_STATIC_SND_DRIVERS)

###
# Sets NL_GRAPHICS_DIR, the folder of the graphics assets that some samples and tools are built with.
# In a project (the source is under a folder that holds .nel, as in the quick start) it is the graphics folder of
# that project, the rule that NeL has at run time (CPath::getProjectRoot). Elsewhere it is a checkout of
# https://github.com/ryzom/ryzomcore_graphics beside the source.
# These may be missing, the targets are then built without the assets. A folder that was given has to exist.
###
FUNCTION(NL_SETUP_GRAPHICS_DIR)
  SET(_BESIDE "${CMAKE_SOURCE_DIR}/../ryzomcore_graphics")
  SET(_DEFAULT "${_BESIDE}")
  SET(_FOLDER "${CMAKE_SOURCE_DIR}")
  WHILE(TRUE)
    IF(IS_DIRECTORY "${_FOLDER}/.nel")
      CMAKE_PATH(APPEND _FOLDER "graphics" OUTPUT_VARIABLE _DEFAULT)
      BREAK()
    ENDIF()
    CMAKE_PATH(GET _FOLDER PARENT_PATH _PARENT)
    IF(_PARENT STREQUAL _FOLDER)
      BREAK()
    ENDIF()
    SET(_FOLDER "${_PARENT}")
  ENDWHILE()

  # The build folders of a project made before this rule have the checkout beside the source in their cache
  IF("${NL_GRAPHICS_DIR}" STREQUAL "${_BESIDE}" AND NOT EXISTS "${_BESIDE}")
    UNSET(NL_GRAPHICS_DIR CACHE)
  ENDIF()

  SET(NL_GRAPHICS_DIR "${_DEFAULT}" CACHE PATH "Folder of the graphics assets (https://github.com/ryzom/ryzomcore_graphics) for samples and tools")
  IF(NOT "${NL_GRAPHICS_DIR}" STREQUAL "${_DEFAULT}" AND NOT IS_DIRECTORY "${NL_GRAPHICS_DIR}")
    MESSAGE(FATAL_ERROR "NL_GRAPHICS_DIR is '${NL_GRAPHICS_DIR}', which is not a folder. Give the folder of the graphics assets, or configure with -UNL_GRAPHICS_DIR for the default, '${_DEFAULT}'.")
  ENDIF()
ENDFUNCTION(NL_SETUP_GRAPHICS_DIR)

###
# Checks build vs. source location. Prevents In-Source builds.
###
MACRO(CHECK_OUT_OF_SOURCE)
  IF(${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR})
    MESSAGE(FATAL_ERROR "

CMake generation for this project is not allowed within the source directory!
Remove the CMakeCache.txt file and try again from another folder, e.g.:

   rm CMakeCache.txt
   mkdir cmake
   cd cmake
   cmake ..
    ")
  ENDIF()

ENDMACRO(CHECK_OUT_OF_SOURCE)

MACRO(NL_SETUP_DEFAULT_OPTIONS)
  IF(WITH_QT5)
    OPTION(WITH_STUDIO              "Build Core Studio"                             OFF )
  ENDIF()

  ###
  # Features
  ###
  OPTION(WITH_LOGGING             "With the standard output, memory and log.log displayers (asserts and errors still report without them)" ON )
  OPTION(WITH_COVERAGE            "With Code Coverage Support"                    OFF)
  OPTION(WITH_PCH                 "With Precompiled Headers"                      ON )
  OPTION(WITH_LOW_MEMORY          "With low memory (use the least of RAM)"        OFF)
  OPTION(FINAL_VERSION            "Build in Final Version mode"                   ON )

  # Default to static building on Windows.
  IF(WIN32)
    OPTION(WITH_STATIC            "With static libraries."                        ON )
  ELSE()
    OPTION(WITH_STATIC            "With static libraries."                        OFF)
  ENDIF()
  IF (WITH_STATIC)
    OPTION(WITH_STATIC_LIBXML2    "With static libxml2"                           ON )
  ELSE()
    OPTION(WITH_STATIC_LIBXML2    "With static libxml2"                           OFF)
  ENDIF()
  OPTION(WITH_STATIC_DRIVERS      "With static drivers."                          OFF)
  IF(WIN32)
    OPTION(WITH_EXTERNAL          "With provided external."                       ON )
  ELSE()
    OPTION(WITH_EXTERNAL          "With provided external."                       OFF)
  ENDIF()
  OPTION(WITH_STATIC_EXTERNAL     "With static external libraries"                OFF)
  OPTION(WITH_STATIC_RUNTIMES     "Use only static C++ runtimes"                  OFF)
  IF(UNIX AND NOT APPLE)
    OPTION(WITH_UNIX_STRUCTURE    "Use UNIX structure (bin, include, lib)"        ON )
  ELSE()
    OPTION(WITH_UNIX_STRUCTURE    "Use UNIX structure (bin, include, lib)"        OFF)
  ENDIF()
  OPTION(WITH_INSTALL_LIBRARIES   "Install development files."                    ON )

  OPTION(WITH_ASSIMP              "Use assimp exporter"                           OFF)
  OPTION(WITH_LIBGSF              "Use libgsf for max file library"               OFF)
  OPTION(WITH_PIPELINE_NATIVE_OLE "Use the native OLE/CFB backend for the max file library (no libgsf)" ON )

  OPTION(WITH_FFMPEG              "Use ffmpeg for audio decoder"                  OFF)
  OPTION(WITH_MSQUIC              "Use msquic for QUIC networking support"        OFF)

  ###
  # GUI toolkits
  ###
  OPTION(WITH_GTK                 "With GTK Support"                              OFF)
  OPTION(WITH_QT5                 "With Qt 5 Support"                             OFF)
  OPTION(WITH_QT6                 "With Qt 6 Support"                             OFF)

  IF(WIN32 AND MFC_FOUND)
    OPTION(WITH_MFC               "With MFC Support"                              ON )
  ELSE()
    OPTION(WITH_MFC               "With MFC Support"                              OFF)
  ENDIF()

  ###
  # Optional support
  ###
  OPTION(WITH_SYMBOLS             "Keep debug symbols in binaries"                OFF)

  # only enable STLport for VC++ 2010 and less
  IF(WIN32 AND MSVC_VERSION LESS 1600)
    OPTION(WITH_STLPORT           "With STLport support."                         ON )
  ELSE()
    OPTION(WITH_STLPORT           "With STLport support."                         OFF)
  ENDIF()

  OPTION(BUILD_DASHBOARD          "Build to the CDash dashboard"                  OFF)

  OPTION(WITH_NEL                 "Build NeL (nearly always required)."           ON )
  OPTION(WITH_NELNS               "Build NeL Network Services."                   OFF)
  OPTION(WITH_RYZOM               "Build Ryzom Core."                             ON )
  OPTION(WITH_SNOWBALLS           "Build Snowballs."                              OFF)
  OPTION(WITH_TOOLS               "Build Tools"                                   OFF)

  OPTION(WITH_RYZOM_LIVE          "Use ryzom.com urls"                            OFF)
  OPTION(WITH_RYZOM_FORGE         "Build the code guarded by RYZOM_FORGE (not maintained)" OFF)
  OPTION(WITH_RYZOM_CLASSIC       "Build with the behaviour of Ryzom Classic where it differs (RYZOM_CLASSIC)" OFF)
ENDMACRO(NL_SETUP_DEFAULT_OPTIONS)

MACRO(NL_SETUP_NEL_DEFAULT_OPTIONS)
  ###
  # Core libraries
  ###
  OPTION(WITH_NET                 "Build NLNET"                                   ON )
  OPTION(WITH_3D                  "Build NL3D"                                    ON )
  OPTION(WITH_WEB                 "Build WEB"                                     ON )
  OPTION(WITH_GUI                 "Build GUI"                                     ON )
  OPTION(WITH_PACS                "Build NLPACS"                                  ON )
  OPTION(WITH_GEORGES             "Build NLGEORGES"                               ON )
  OPTION(WITH_LIGO                "Build NLLIGO"                                  ON )
  OPTION(WITH_LOGIC               "Build NLLOGIC"                                 ON )
  OPTION(WITH_SOUND               "Build NLSOUND"                                 ON )

  ###
  # Drivers Support
  ###
  OPTION(WITH_DRIVER_OPENGL       "Build OpenGL Driver (3D)"                      ON )
  OPTION(WITH_DRIVER_OPENGL3      "Build OpenGL3 Driver (3D)"                     ON )
  OPTION(WITH_DRIVER_OPENGLES     "Build OpenGL ES Driver (3D)"                   OFF)
  OPTION(WITH_DRIVER_OPENGLES3    "Build OpenGL ES 3.0 Driver (3D)"              OFF)
  OPTION(WITH_DRIVER_DIRECT3D     "Build Direct3D Driver (3D)"                    OFF)
  OPTION(WITH_DRIVER_OPENAL       "Build OpenAL Driver (Sound)"                   ON )
  OPTION(WITH_DRIVER_FMOD         "Build FMOD Driver (Sound)"                     OFF)
  IF(WIN32)
    OPTION(WITH_DRIVER_DSOUND     "Build DirectSound Driver (Sound)"              OFF)
    OPTION(WITH_DRIVER_XAUDIO2    "Build XAudio2 Driver (Sound)"                  OFF)
  ELSEIF(WITH_DRIVER_DSOUND OR WITH_DRIVER_XAUDIO2)
    MESSAGE(FATAL_ERROR "WITH_DRIVER_DSOUND and WITH_DRIVER_XAUDIO2 build Windows-only sound drivers: turn them off on this platform")
  ENDIF()

  ###
  # Optional support
  ###
  OPTION(WITH_NEL_CEGUI           "Build CEGUI Renderer"                          OFF)
  OPTION(WITH_NEL_TOOLS           "Build NeL Tools"                               ON )
  OPTION(WITH_NEL_MAXPLUGIN       "Build NeL 3dsMax Plugin"                       OFF)
  OPTION(WITH_NEL_SAMPLES         "Build NeL Samples"                             ON )
  OPTION(WITH_NEL_TESTS           "Build NeL Unit Tests"                          ON )
  OPTION(WITH_TESTING             "Build Tests"                                   ON )

  OPTION(WITH_LIBOVR              "With LibOVR support"                           OFF)
  OPTION(WITH_LIBVR               "With LibVR support"                            OFF)

  IF(NOT EMSCRIPTEN)
    OPTION(WITH_SSE2                "With SSE2"                                     ON )
    OPTION(WITH_SSE3                "With SSE3"                                     ON )
  ELSE()
    SET(WITH_SSE2 OFF)
    SET(WITH_SSE3 OFF)
  ENDIF()

  IF(NOT MSVC)
    OPTION(WITH_GCC_FPMATH_BOTH   "With GCC -mfpmath=both"                        OFF)
  ENDIF()
ENDMACRO(NL_SETUP_NEL_DEFAULT_OPTIONS)

MACRO(NL_SETUP_NELNS_DEFAULT_OPTIONS)
  ###
  # Core libraries
  ###
  OPTION(WITH_NELNS_SERVER        "Build NeLNS Services"                          ON )
  OPTION(WITH_NELNS_LOGIN_SYSTEM  "Build NeLNS Login System Tools"                ON )
ENDMACRO(NL_SETUP_NELNS_DEFAULT_OPTIONS)

MACRO(NL_SETUP_RYZOM_DEFAULT_OPTIONS)
  ###
  # Core libraries
  ###
  OPTION(WITH_RYZOM_CLIENT        "Build Ryzom Core Client"                       ON )
  OPTION(WITH_RYZOM_TOOLS         "Build Ryzom Core Tools"                        ON )
  OPTION(WITH_RYZOM_SERVER        "Build Ryzom Core Services"                     ON )
  OPTION(WITH_RYZOM_INSTALLER     "Build Ryzom Installer"                         OFF)

  ###
  # Optional support
  ###
  OPTION(WITH_LUA51               "Build Ryzom Core using Lua 5.1"                ON )
  OPTION(WITH_LUA52               "Build Ryzom Core using Lua 5.2"                OFF)
  OPTION(WITH_LUA53               "Build Ryzom Core using Lua 5.3"                OFF)
  OPTION(WITH_LUA54               "Build Ryzom Core using Lua 5.4"                OFF)
  OPTION(WITH_LUA55               "Build Ryzom Core using Lua 5.5"                OFF)
  IF(WITH_LUA50)
    # luabind uses the Lua 5.1 API, and the client and Ring editor scripts use the length operator
    MESSAGE(FATAL_ERROR "Lua 5.0 is not supported, Ryzom Core needs Lua 5.1 or later")
  ENDIF()
  OPTION(WITH_RYZOM_CLIENT_UAC    "Ask to run as Administrator"                   OFF)
  OPTION(WITH_RYZOM_CLIENT_CTRL   "Control endpoint in a final client (--ctrl-listen)" OFF)
  OPTION(WITH_RYZOM_PATCH         "Enable Ryzom in-game patch support"            OFF)
  OPTION(WITH_RYZOM_CUSTOM_PATCH_SERVER "Only use patch server from CFG file"     OFF)
  OPTION(WITH_RYZOM_STEAM         "Enable Steam features"                         OFF)
  OPTION(WITH_RYZOM_SANDBOX       "Enable Sandbox under OS X"                     OFF)
  OPTION(WITH_RYZOM_XSLT          "Enable xslt to generate sources"               OFF)
ENDMACRO(NL_SETUP_RYZOM_DEFAULT_OPTIONS)

MACRO(NL_SETUP_SNOWBALLS_DEFAULT_OPTIONS)
  ###
  # Core libraries
  ###
  OPTION(WITH_SNOWBALLS_CLIENT    "Build Snowballs Client"                        ON )
  OPTION(WITH_SNOWBALLS_SERVER    "Build Snowballs Services"                      ON )
ENDMACRO(NL_SETUP_SNOWBALLS_DEFAULT_OPTIONS)

MACRO(ADD_PLATFORM_FLAGS _FLAGS)
  SET(PLATFORM_CFLAGS "${PLATFORM_CFLAGS} ${_FLAGS}")
  SET(PLATFORM_CXXFLAGS "${PLATFORM_CXXFLAGS} ${_FLAGS}")
ENDMACRO()

MACRO(ADD_PLATFORM_LINKFLAGS _FLAGS)
  SET(PLATFORM_LINKFLAGS "${PLATFORM_LINKFLAGS} ${_FLAGS}")
ENDMACRO()

MACRO(CONVERT_VERSION_NUMBER _VERSION_NUMBER _BASE)
  SET(${_VERSION_NUMBER} 0)
  FOREACH(_ARG ${ARGN})
    MATH(EXPR ${_VERSION_NUMBER} "${${_VERSION_NUMBER}} * ${_BASE} + ${_ARG}")
  ENDFOREACH()
ENDMACRO()

MACRO(NL_SETUP_BUILD)
  #-----------------------------------------------------------------------------
  # Setup the buildmode variables.
  #
  # None                  = NL_RELEASE
  # Debug                 = NL_DEBUG
  # Release               = NL_RELEASE

  IF(CMAKE_BUILD_TYPE MATCHES "Debug")
    SET(NL_BUILD_MODE "NL_DEBUG")
  ELSE()
    IF(CMAKE_BUILD_TYPE MATCHES "Release")
      SET(NL_BUILD_MODE "NL_RELEASE")
    ELSE()
      SET(NL_BUILD_MODE "NL_RELEASE")
      # enforce release mode if it's neither Debug nor Release
      SET(CMAKE_BUILD_TYPE "Release" CACHE STRING "" FORCE)
    ENDIF()
  ENDIF()
  
  set(NL_CPP_STANDARD_SET OFF)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 9)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(NL_CPP_STANDARD_SET ON)
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 6)
    set(CMAKE_CXX_STANDARD 14)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(NL_CPP_STANDARD_SET ON)
  elseif(MSVC)
    if(MSVC_VERSION GREATER_EQUAL 1920)
      set(CMAKE_CXX_STANDARD 17)
      set(CMAKE_CXX_STANDARD_REQUIRED ON)
      set(CMAKE_C_STANDARD 11)
      set(CMAKE_C_STANDARD_REQUIRED ON)
      set(NL_CPP_STANDARD_SET ON)
    elseif(MSVC_VERSION GREATER_EQUAL 1910)
      set(CMAKE_CXX_STANDARD 14)
      set(CMAKE_CXX_STANDARD_REQUIRED ON)
      set(CMAKE_C_STANDARD 11)
      set(CMAKE_C_STANDARD_REQUIRED ON)
      set(NL_CPP_STANDARD_SET ON)
    endif()
  elseif((CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 7) OR (CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 11))
    # clang-cl takes the MSVC branch above
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    set(NL_CPP_STANDARD_SET ON)
  endif()

  IF(CMAKE_CXX_LIBRARY_ARCHITECTURE)
    SET(HOST_CPU ${CMAKE_CXX_LIBRARY_ARCHITECTURE})
  ELSE()
    SET(HOST_CPU ${CMAKE_HOST_SYSTEM_PROCESSOR})
  ENDIF()

  IF(HOST_CPU MATCHES "(amd|AMD|x86_)64")
    SET(HOST_CPU "x86_64")
  ELSEIF(HOST_CPU MATCHES "i.86")
    SET(HOST_CPU "x86")
  ELSEIF(HOST_CPU MATCHES "aarch64|arm64")
    SET(HOST_CPU "aarch64")
  ENDIF()

  # Determine target CPU

  # If not specified, use the same CPU as host
  IF(NOT TARGET_CPU)
    IF(EMSCRIPTEN)
      SET(TARGET_CPU "wasm")
    ELSE()
      SET(TARGET_CPU ${HOST_CPU})
    ENDIF()
  ENDIF()

  IF(TARGET_CPU MATCHES "(amd|AMD|x86_)64")
    SET(TARGET_CPU "x86_64")
  ELSEIF(TARGET_CPU MATCHES "i.86")
    SET(TARGET_CPU "x86")
  ELSEIF(TARGET_CPU MATCHES "aarch64|arm64")
    SET(TARGET_CPU "aarch64")
  ENDIF()

  IF(${CMAKE_CXX_COMPILER_ID} MATCHES "Clang")
    SET(CLANG ON)
    MESSAGE(STATUS "Using Clang ${CMAKE_CXX_COMPILER_VERSION} compiler")
  ENDIF()

  IF(CMAKE_GENERATOR MATCHES "Xcode")
    SET(XCODE ON)
    MESSAGE(STATUS "Generating Xcode project")
  ENDIF()

  IF(CMAKE_GENERATOR MATCHES "NMake")
    SET(NMAKE ON)
    MESSAGE(STATUS "Generating NMake project")
  ENDIF()

  IF(CMAKE_GENERATOR MATCHES "Ninja")
    SET(NINJA ON)
    MESSAGE(STATUS "Generating Ninja project")
  ENDIF()

  # If target and host CPU are the same
  IF("${HOST_CPU}" STREQUAL "${TARGET_CPU}" AND NOT CMAKE_CROSSCOMPILING)
    # x86-compatible CPU
    IF(HOST_CPU MATCHES "x86")
      IF(NOT CMAKE_SIZEOF_VOID_P)
        INCLUDE (CheckTypeSize)
        CHECK_TYPE_SIZE("void*"  CMAKE_SIZEOF_VOID_P)
      ENDIF()

      # Using 32 or 64 bits libraries
      IF(CMAKE_SIZEOF_VOID_P EQUAL 8)
        SET(TARGET_CPU "x86_64")
      ELSE()
        SET(TARGET_CPU "x86")
      ENDIF()
    ELSEIF(HOST_CPU MATCHES "aarch64|arm64")
      SET(TARGET_CPU "aarch64")
    ELSEIF(HOST_CPU MATCHES "arm")
      SET(TARGET_CPU "arm")
    ELSE()
      SET(TARGET_CPU "unknown")
      MESSAGE(STATUS "Unknown architecture: ${HOST_CPU}")
    ENDIF()
    # TODO: add checks for PPC
  ELSE()
    MESSAGE(STATUS "Compiling on ${HOST_CPU} for ${TARGET_CPU}")
  ENDIF()

  # Use values from environment variables
  SET(PLATFORM_CFLAGS "$ENV{CFLAGS} $ENV{CPPFLAGS} ${PLATFORM_CFLAGS}")
  SET(PLATFORM_CXXFLAGS "$ENV{CXXFLAGS} $ENV{CPPFLAGS} ${PLATFORM_CXXFLAGS}")
  SET(PLATFORM_LINKFLAGS "$ENV{LDFLAGS} ${PLATFORM_LINKFLAGS}")

  # Remove -g and -O flag because we are managing them ourself
  STRING(REPLACE "-g" "" PLATFORM_CFLAGS ${PLATFORM_CFLAGS})
  STRING(REPLACE "-g" "" PLATFORM_CXXFLAGS ${PLATFORM_CXXFLAGS})
  STRING(REGEX REPLACE "-O[0-9s]" "" PLATFORM_CFLAGS ${PLATFORM_CFLAGS})
  STRING(REGEX REPLACE "-O[0-9s]" "" PLATFORM_CXXFLAGS ${PLATFORM_CXXFLAGS})

  # Strip spaces
  STRING(STRIP ${PLATFORM_CFLAGS} PLATFORM_CFLAGS)
  STRING(STRIP ${PLATFORM_CXXFLAGS} PLATFORM_CXXFLAGS)
  STRING(STRIP ${PLATFORM_LINKFLAGS} PLATFORM_LINKFLAGS)

  IF(NOT CMAKE_OSX_ARCHITECTURES)
    IF(TARGET_CPU STREQUAL "x86_64")
      SET(TARGET_X64 1)
      SET(TARGET_X86 1)
    ELSEIF(TARGET_CPU STREQUAL "x86")
      SET(TARGET_X86 1)
    ELSEIF(TARGET_CPU STREQUAL "aarch64")
      SET(TARGET_ARM 1)
      SET(TARGET_AARCH64 1)
    ELSEIF(TARGET_CPU STREQUAL "armv7s")
      SET(TARGET_ARM 1)
      SET(TARGET_ARMV7S 1)
    ELSEIF(TARGET_CPU STREQUAL "armv7")
      SET(TARGET_ARM 1)
      SET(TARGET_ARMV7 1)
    ELSEIF(TARGET_CPU STREQUAL "armv6")
      SET(TARGET_ARM 1)
      SET(TARGET_ARMV6 1)
    ELSEIF(TARGET_CPU STREQUAL "armv5")
      SET(TARGET_ARM 1)
      SET(TARGET_ARMV5 1)
    ELSEIF(TARGET_CPU STREQUAL "arm")
      SET(TARGET_ARM 1)
    ELSEIF(TARGET_CPU STREQUAL "mips")
      SET(TARGET_MIPS 1)
    ENDIF()

    IF(TARGET_ARM)
      SET(WITH_SSE2 OFF CACHE BOOL "With SSE2" FORCE)
      SET(WITH_SSE3 OFF CACHE BOOL "With SSE3" FORCE)
      IF(TARGET_AARCH64)
        ADD_PLATFORM_FLAGS("-DHAVE_AARCH64")
      ENDIF()

      IF(TARGET_ARMV7S)
        ADD_PLATFORM_FLAGS("-DHAVE_ARMV7S")
      ENDIF()

      IF(TARGET_ARMV7)
        ADD_PLATFORM_FLAGS("-DHAVE_ARMV7")
      ENDIF()

      IF(TARGET_ARMV6)
        ADD_PLATFORM_FLAGS("-HAVE_ARMV6")
      ENDIF()

      ADD_PLATFORM_FLAGS("-DHAVE_ARM")
    ENDIF()

    IF(TARGET_X86)
      ADD_PLATFORM_FLAGS("-DHAVE_X86")
    ENDIF()

    IF(TARGET_X64)
      ADD_PLATFORM_FLAGS("-DHAVE_X64 -DHAVE_X86_64")
    ENDIF()

    IF(TARGET_MIPS)
      ADD_PLATFORM_FLAGS("-DHAVE_MIPS")
    ENDIF()
  ENDIF()

  # Fix library paths suffixes for Debian MultiArch
  IF(LIBRARY_ARCHITECTURE)
    SET(CMAKE_LIBRARY_PATH /lib/${LIBRARY_ARCHITECTURE} /usr/lib/${LIBRARY_ARCHITECTURE} ${CMAKE_LIBRARY_PATH})
    IF(TARGET_X64)
      SET(CMAKE_LIBRARY_PATH ${CMAKE_LIBRARY_PATH} /lib64 /usr/lib64)
    ELSEIF(TARGET_X86)
      SET(CMAKE_LIBRARY_PATH ${CMAKE_LIBRARY_PATH} /lib32 /usr/lib32)
    ENDIF()
  ENDIF()

  IF(APPLE AND NOT IOS)
    SET(CMAKE_INCLUDE_PATH /opt/local/include ${CMAKE_INCLUDE_PATH})
    SET(CMAKE_LIBRARY_PATH /opt/local/lib ${CMAKE_LIBRARY_PATH})
  ENDIF()

  SET(CUSTOM_FLAGS "" CACHE STRING "Custom compile flags (useful for /MPn)")
  IF(NOT ${CUSTOM_FLAGS} STREQUAL "")
    ADD_PLATFORM_FLAGS(${CUSTOM_FLAGS})
  ENDIF()

  IF(MSVC)
    # Ignore default include paths
    ADD_PLATFORM_FLAGS("/X")

    IF(MSVC14)
      ADD_PLATFORM_FLAGS("/Gy-")
      # /Ox is working with VC++ 2015 and 2017, but custom optimizations don't exist
      SET(RELEASE_CFLAGS "/Ox /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Od /Ob1 /GF- ${DEBUG_CFLAGS}")

      # Special cases for VC++ 2017
      IF(MSVC_VERSION EQUAL "1911")
        SET(MSVC1411 ON)
      ELSEIF(MSVC_VERSION EQUAL "1910")
        SET(MSVC1410 ON)
      ENDIF()
    ELSEIF(MSVC12)
      ADD_PLATFORM_FLAGS("/Gy-")
      # /Ox is working with VC++ 2013, but custom optimizations don't exist
      SET(RELEASE_CFLAGS "/Ox /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Od /Ob1 /GF- ${DEBUG_CFLAGS}")
    ELSEIF(MSVC11)
      ADD_PLATFORM_FLAGS("/Gy-")
      # /Ox is working with VC++ 2012, but custom optimizations don't exist
      SET(RELEASE_CFLAGS "/Ox /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Od /Ob1 /GF- ${DEBUG_CFLAGS}")
    ELSEIF(MSVC10)
      ADD_PLATFORM_FLAGS("/Gy-")
      # /Ox is working with VC++ 2010, but custom optimizations don't exist
      SET(RELEASE_CFLAGS "/Ox /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Od /Ob1 /GF- ${DEBUG_CFLAGS}")
    ELSEIF(MSVC90)
      ADD_PLATFORM_FLAGS("/Gy-")
      # don't use a /O[012x] flag if you want custom optimizations
      SET(RELEASE_CFLAGS "/Ob2 /Oi /Ot /Oy /GT /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Ob1 /GF- ${DEBUG_CFLAGS}")
    ELSEIF(MSVC80)
      ADD_PLATFORM_FLAGS("/Gy- /Wp64")
      # don't use a /O[012x] flag if you want custom optimizations
      SET(RELEASE_CFLAGS "/Ox /GF /GS- ${RELEASE_CFLAGS}")
      # without inlining it's unusable, use custom optimizations again
      SET(DEBUG_CFLAGS "/Od /Ob1 ${DEBUG_CFLAGS}")
    ELSE()
      MESSAGE(FATAL_ERROR "Can't determine compiler version ${MSVC_VERSION}")
    ENDIF()

    ADD_PLATFORM_FLAGS("/D_CRT_SECURE_NO_DEPRECATE /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS /D_SCL_SECURE_NO_WARNINGS /D_WIN32 /DWIN32 /D_WINDOWS /wd4250")

    # The sources are UTF-8: read them as UTF-8 whatever the code page of the build machine,
    # and keep narrow string literals in UTF-8 (/utf-8 exists from VC++ 2015 Update 2 on; clang-cl
    # does both by default, and its version is not the one of cl)
    IF(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND NOT CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.0.23918)
      ADD_PLATFORM_FLAGS("/utf-8")
    ENDIF()

    # huge PCH
    ADD_PLATFORM_FLAGS("/Zm1000")

    IF(TARGET_X64)
      # Fix a bug with Intellisense
      ADD_PLATFORM_FLAGS("/D_WIN64")
      # Fix a compilation error for some big C++ files
      ADD_PLATFORM_FLAGS("/bigobj")
    ELSE()
      # Allows 32 bits applications to use 3 GB of RAM
      ADD_PLATFORM_LINKFLAGS("/LARGEADDRESSAWARE")
    ENDIF()

    # Exceptions are only set for C++. CMake's default CXX flags already carry /EHsc;
    # strip it so the /EHa override doesn't emit D9025 on every translation unit.
    STRING(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    SET(PLATFORM_CXXFLAGS "${PLATFORM_CXXFLAGS} /EHa")

    IF(WITH_SYMBOLS)
      SET(NL_RELEASE_CFLAGS "/Zi ${NL_RELEASE_CFLAGS}")
      SET(NL_RELEASE_LINKFLAGS "/DEBUG ${NL_RELEASE_LINKFLAGS}")
    ELSE()
      SET(NL_RELEASE_LINKFLAGS "/RELEASE ${NL_RELEASE_LINKFLAGS}")
    ENDIF()

    IF(WITH_STATIC_RUNTIMES)
      SET(RUNTIME_FLAG "/MT")
    ELSE()
      SET(RUNTIME_FLAG "/MD")
    ENDIF()

    SET(NL_DEBUG_CFLAGS "/Zi ${RUNTIME_FLAG}d /RTC1 /D_DEBUG ${DEBUG_CFLAGS} ${NL_DEBUG_CFLAGS}")
    SET(NL_RELEASE_CFLAGS "${RUNTIME_FLAG} /DNDEBUG ${RELEASE_CFLAGS} ${NL_RELEASE_CFLAGS}")
    SET(NL_DEBUG_LINKFLAGS "/DEBUG /OPT:NOREF /OPT:NOICF /NODEFAULTLIB:msvcrt ${MSVC_INCREMENTAL_YES_FLAG} ${NL_DEBUG_LINKFLAGS}")
    SET(NL_RELEASE_LINKFLAGS "/OPT:REF /OPT:ICF /INCREMENTAL:NO ${NL_RELEASE_LINKFLAGS}")

    IF(WITH_WARNINGS)
      SET(DEBUG_CFLAGS "/W4 ${DEBUG_CFLAGS}")
    ELSE()
      SET(DEBUG_CFLAGS "/W3 ${DEBUG_CFLAGS}")
    ENDIF()
  ELSE()
    IF(WIN32)
      ADD_PLATFORM_FLAGS("-DWIN32 -D_WIN32")

      IF(CLANG)
        ADD_PLATFORM_FLAGS("-nobuiltininc")
      ENDIF()
    ENDIF()

    IF(WITH_SSE3)
      ADD_PLATFORM_FLAGS("-msse3")
    ENDIF()

    IF(WITH_GCC_FPMATH_BOTH)
      ADD_PLATFORM_FLAGS("-mfpmath=both")
    ENDIF()

    IF(APPLE)
      SET(OBJC_FLAGS -fobjc-abi-version=2 -fobjc-legacy-dispatch -fobjc-weak)

      IF(NOT XCODE)
        IF(CMAKE_OSX_ARCHITECTURES)
          SET(TARGETS_COUNT 0)
          SET(_ARCHS)
          FOREACH(_ARCH ${CMAKE_OSX_ARCHITECTURES})
            IF(_ARCH STREQUAL "i386")
              SET(_ARCHS "${_ARCHS} i386")
              SET(TARGET_X86 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "x86_64")
              SET(_ARCHS "${_ARCHS} x86_64")
              SET(TARGET_X64 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "aarch64")
              SET(_ARCHS "${_ARCHS} aarch64")
              SET(TARGET_AARCH64 1)
              SET(TARGET_ARM 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "armv7s")
              SET(_ARCHS "${_ARCHS} armv7s")
              SET(TARGET_ARMV7S 1)
              SET(TARGET_ARM 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "armv7")
              SET(_ARCHS "${_ARCHS} armv7")
              SET(TARGET_ARMV7 1)
              SET(TARGET_ARM 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "armv6")
              SET(_ARCHS "${_ARCHS} armv6")
              SET(TARGET_ARMV6 1)
              SET(TARGET_ARM 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSEIF(_ARCH STREQUAL "mips")
              SET(_ARCHS "${_ARCHS} mips")
              SET(TARGET_MIPS 1)
              MATH(EXPR TARGETS_COUNT "${TARGETS_COUNT}+1")
            ELSE()
              SET(_ARCHS "${_ARCHS} unknwon(${_ARCH})")
            ENDIF()
          ENDFOREACH(_ARCH)
          MESSAGE(STATUS "Compiling under Mac OS X for ${TARGETS_COUNT} architectures: ${_ARCHS}")
        ELSE()
          SET(TARGETS_COUNT 0)
        ENDIF()

        IF(TARGETS_COUNT EQUAL 1)
          IF(TARGET_ARM)
            IF(TARGET_AARCH64)
              ADD_PLATFORM_FLAGS("-arch aarch64 -DHAVE_AARCH64")
            ENDIF()
            IF(TARGET_ARMV7S)
              ADD_PLATFORM_FLAGS("-arch armv7s -DHAVE_ARMV7S")
            ENDIF()

            IF(TARGET_ARMV7)
              ADD_PLATFORM_FLAGS("-arch armv7 -DHAVE_ARMV7")
            ENDIF()

            IF(TARGET_ARMV6)
              ADD_PLATFORM_FLAGS("-arch armv6 -DHAVE_ARMV6")
            ENDIF()

            IF(TARGET_ARMV5)
              ADD_PLATFORM_FLAGS("-arch armv5 -DHAVE_ARMV5")
            ENDIF()

            ADD_PLATFORM_FLAGS("-mthumb -DHAVE_ARM")
          ENDIF()

          IF(TARGET_X64)
            ADD_PLATFORM_FLAGS("-arch x86_64 -DHAVE_X64 -DHAVE_X86_64 -DHAVE_X86")
          ELSEIF(TARGET_X86)
            ADD_PLATFORM_FLAGS("-arch i386 -DHAVE_X86")
          ENDIF()

          IF(TARGET_MIPS)
            ADD_PLATFORM_FLAGS("-arch mips -DHAVE_MIPS")
          ENDIF()
        ELSEIF(TARGETS_COUNT EQUAL 0)
          # Not using CMAKE_OSX_ARCHITECTURES, HAVE_XXX already defined before
          IF(TARGET_ARM)
            IF(TARGET_AARCH64)
              ADD_PLATFORM_FLAGS("-arch aarch64")
            ENDIF()

            IF(TARGET_ARMV7S)
              ADD_PLATFORM_FLAGS("-arch armv7s")
            ENDIF()

            IF(TARGET_ARMV7)
              ADD_PLATFORM_FLAGS("-arch armv7")
            ENDIF()

            IF(TARGET_ARMV6)
              ADD_PLATFORM_FLAGS("-arch armv6")
            ENDIF()

            IF(TARGET_ARMV5)
              ADD_PLATFORM_FLAGS("-arch armv5")
            ENDIF()

            ADD_PLATFORM_FLAGS("-mthumb")
          ENDIF()

          IF(TARGET_X64)
            ADD_PLATFORM_FLAGS("-arch x86_64")
          ELSEIF(TARGET_X86)
            ADD_PLATFORM_FLAGS("-arch i386")
          ENDIF()

          IF(TARGET_MIPS)
            ADD_PLATFORM_FLAGS("-arch mips")
          ENDIF()
        ELSE()
          IF(TARGET_AARCH64)
            ADD_PLATFORM_FLAGS("-Xarch_aarch64 -mthumb -Xarch_aarch64 -DHAVE_ARM -Xarch_aarch64 -DHAVE_AARCH64")
          ENDIF()

          IF(TARGET_ARMV6)
            ADD_PLATFORM_FLAGS("-Xarch_armv6 -mthumb -Xarch_armv6 -DHAVE_ARM -Xarch_armv6 -DHAVE_ARMV6")
          ENDIF()

          IF(TARGET_ARMV7)
            ADD_PLATFORM_FLAGS("-Xarch_armv7 -mthumb -Xarch_armv7 -DHAVE_ARM -Xarch_armv7 -DHAVE_ARMV7")
          ENDIF()

          IF(TARGET_X86)
            ADD_PLATFORM_FLAGS("-Xarch_i386 -DHAVE_X86")
          ENDIF()

          IF(TARGET_X64)
            ADD_PLATFORM_FLAGS("-Xarch_x86_64 -DHAVE_X64 -Xarch_x86_64 -DHAVE_X86_64")
          ENDIF()

          IF(TARGET_MIPS)
            ADD_PLATFORM_FLAGS("-Xarch_mips -DHAVE_MIPS")
          ENDIF()
        ENDIF()

        IF(IOS)
          SET(CMAKE_OSX_SYSROOT "" CACHE PATH "" FORCE)

          IF(IOS_VERSION)
            PARSE_VERSION_STRING(${IOS_VERSION} IOS_VERSION_MAJOR IOS_VERSION_MINOR IOS_VERSION_PATCH)
            CONVERT_VERSION_NUMBER(${IOS_VERSION_MAJOR} ${IOS_VERSION_MINOR} ${IOS_VERSION_PATCH} IOS_VERSION_NUMBER)

            ADD_PLATFORM_FLAGS("-D__IPHONE_OS_VERSION_MIN_REQUIRED=${IOS_VERSION_NUMBER}")
          ENDIF()

          IF(CMAKE_IOS_SYSROOT)
            IF(TARGET_ARMV7S)
              IF(TARGETS_COUNT GREATER 1)
                SET(XARCH "-Xarch_armv7s ")
              ENDIF()

              ADD_PLATFORM_FLAGS("${XARCH}-isysroot${CMAKE_IOS_SYSROOT}")
              ADD_PLATFORM_FLAGS("${XARCH}-miphoneos-version-min=${IOS_VERSION}")
              ADD_PLATFORM_LINKFLAGS("${XARCH}-Wl,-iphoneos_version_min,${IOS_VERSION}")
            ENDIF()

            IF(TARGET_ARMV7)
              IF(TARGETS_COUNT GREATER 1)
                SET(XARCH "-Xarch_armv7 ")
              ENDIF()

              ADD_PLATFORM_FLAGS("${XARCH}-isysroot${CMAKE_IOS_SYSROOT}")
              ADD_PLATFORM_FLAGS("${XARCH}-miphoneos-version-min=${IOS_VERSION}")
              ADD_PLATFORM_LINKFLAGS("${XARCH}-Wl,-iphoneos_version_min,${IOS_VERSION}")
            ENDIF()

            IF(TARGET_ARMV6)
              IF(TARGETS_COUNT GREATER 1)
                SET(XARCH "-Xarch_armv6 ")
              ENDIF()

              ADD_PLATFORM_FLAGS("${XARCH}-isysroot${CMAKE_IOS_SYSROOT}")
              ADD_PLATFORM_FLAGS("${XARCH}-miphoneos-version-min=${IOS_VERSION}")
              ADD_PLATFORM_LINKFLAGS("${XARCH}-Wl,-iphoneos_version_min,${IOS_VERSION}")
            ENDIF()
          ENDIF()

          IF(CMAKE_IOS_SIMULATOR_SYSROOT AND TARGET_X86)
            IF(TARGETS_COUNT GREATER 1)
              SET(XARCH "-Xarch_i386 ")
            ENDIF()

            ADD_PLATFORM_FLAGS("${XARCH}-isysroot${CMAKE_IOS_SIMULATOR_SYSROOT}")
            ADD_PLATFORM_FLAGS("${XARCH}-mios-simulator-version-min=${IOS_VERSION}")
            IF(CMAKE_OSX_DEPLOYMENT_TARGET)
              ADD_PLATFORM_LINKFLAGS("${XARCH}-Wl,-macosx_version_min,${CMAKE_OSX_DEPLOYMENT_TARGET}")
            ENDIF()
          ENDIF()
        ELSE()
          # Always force -mmacosx-version-min to override environement variable
          IF(CMAKE_OSX_DEPLOYMENT_TARGET)
            IF(CMAKE_OSX_DEPLOYMENT_TARGET VERSION_LESS "10.7")
              MESSAGE(FATAL_ERROR "Minimum target for OS X is 10.7 but you're using ${CMAKE_OSX_DEPLOYMENT_TARGET}")
            ENDIF()
            ADD_PLATFORM_LINKFLAGS("-Wl,-macosx_version_min,${CMAKE_OSX_DEPLOYMENT_TARGET}")
          ENDIF()
        ENDIF()
        
        IF(CLANG)
          # use libc++ under OX X to be able to use new C++ features (and else it'll use GCC 4.2.1 STL)
          # minimum target is now OS X 10.7
          SET(PLATFORM_CXXFLAGS "${PLATFORM_CXXFLAGS} -stdlib=libc++")
        ENDIF()

        ADD_PLATFORM_LINKFLAGS("-Wl,-headerpad_max_install_names")

        IF(HAVE_FLAG_SEARCH_PATHS_FIRST)
          ADD_PLATFORM_LINKFLAGS("-Wl,-search_paths_first")
        ENDIF()
      ENDIF()
    ELSE()
      IF(HOST_CPU STREQUAL "x86_64" AND TARGET_CPU STREQUAL "x86")
        ADD_PLATFORM_FLAGS("-m32 -march=i686")
      ENDIF()

      IF(HOST_CPU STREQUAL "x86" AND TARGET_CPU STREQUAL "x86_64")
        ADD_PLATFORM_FLAGS("-m64")
      ENDIF()
    ENDIF()

    # use c++0x standard to use std::unique_ptr and std::shared_ptr
    IF(NOT NL_CPP_STANDARD_SET)
      IF(CMAKE_CXX11_EXTENSION_COMPILE_OPTION)
        SET(PLATFORM_CXXFLAGS "${PLATFORM_CXXFLAGS} ${CMAKE_CXX11_EXTENSION_COMPILE_OPTION}")
      ENDIF()
    ENDIF()

    ADD_PLATFORM_FLAGS("-D_REENTRANT")

    # 64-bit off_t on 32-bit systems, for fseeko and ftello (nlfseek64 and nlftell64)
    IF(NOT WIN32)
      ADD_PLATFORM_FLAGS("-D_FILE_OFFSET_BITS=64")
    ENDIF()

    # hardening
    IF(NOT EMSCRIPTEN)
      ADD_PLATFORM_FLAGS("-D_FORTIFY_SOURCE=2")
    ENDIF()

    IF(NOT WITH_LOW_MEMORY)
      ADD_PLATFORM_FLAGS("-pipe")
    ENDIF()

    IF(WITH_COVERAGE)
      ADD_PLATFORM_FLAGS("-fprofile-arcs -ftest-coverage")
    ENDIF()

    IF(WITH_WARNINGS)
      ADD_PLATFORM_FLAGS("-Wall")
    ELSE()
      # Check wrong formats in printf-like functions
      ADD_PLATFORM_FLAGS("-Wformat -Werror=format-security")
    ENDIF()

    # never display these warnings because they are minor
    ADD_PLATFORM_FLAGS("-Wno-unused-parameter -Wno-unused-variable -Wno-unused-function -Wno-unused-value")

    IF(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER "6.0.0")
      ADD_PLATFORM_FLAGS("-Wno-unused-local-typedefs")
    ELSEIF(CLANG)
      ADD_PLATFORM_FLAGS("-Wno-unused-private-field -Wno-unused-local-typedef")
    ENDIF()

    IF(ANDROID)
      ADD_PLATFORM_FLAGS("--sysroot=${PLATFORM_ROOT}")
      ADD_PLATFORM_FLAGS("-ffunction-sections -funwind-tables")
      ADD_PLATFORM_FLAGS("-DANDROID")
      ADD_PLATFORM_FLAGS("-Wa,--noexecstack")

      IF(TARGET_ARM)
        ADD_PLATFORM_FLAGS("-fpic")
        ADD_PLATFORM_FLAGS("-D__ARM_ARCH_5__ -D__ARM_ARCH_5T__ -D__ARM_ARCH_5E__ -D__ARM_ARCH_5TE__")

        IF(TARGET_ARMV7)
          ADD_PLATFORM_FLAGS("-march=armv7-a -mfloat-abi=softfp -mfpu=vfpv3-d16")
          ADD_PLATFORM_LINKFLAGS("-march=armv7-a -Wl,--fix-cortex-a8")
        ELSEIF(TARGET_ARMV5)
          ADD_PLATFORM_FLAGS("-march=armv5te -mtune=xscale -msoft-float")
        ENDIF()

        SET(TARGET_THUMB ON)
        IF(TARGET_THUMB)
          ADD_PLATFORM_FLAGS("-mthumb -finline-limit=64")
          SET(DEBUG_CFLAGS "${DEBUG_CFLAGS} -marm")
        ELSE()
          ADD_PLATFORM_FLAGS("-funswitch-loops -finline-limit=300")
        ENDIF()
      ELSEIF(TARGET_X86)
        # Optimizations for Intel Atom
        ADD_PLATFORM_FLAGS("-march=i686 -mtune=atom -mstackrealign -msse3 -mfpmath=sse -m32 -flto -ffast-math -funroll-loops")
        ADD_PLATFORM_FLAGS("-funswitch-loops -finline-limit=300")
      ELSEIF(TARGET_MIPS)
        ADD_PLATFORM_FLAGS("-fpic -finline-functions -fmessage-length=0 -fno-inline-functions-called-once -fgcse-after-reload -frerun-cse-after-loop -frename-registers")
        SET(RELEASE_CFLAGS "${RELEASE_CFLAGS} -funswitch-loops -finline-limit=300")
      ENDIF()
      ADD_PLATFORM_LINKFLAGS("-Wl,-z,noexecstack")
      ADD_PLATFORM_LINKFLAGS("-L${PLATFORM_ROOT}/usr/lib")
    ENDIF()

    IF(APPLE)
      ADD_PLATFORM_FLAGS("-gdwarf-2 -D_DARWIN_UNLIMITED_STREAMS")
    ENDIF()

    # Fix "relocation R_X86_64_32 against.." error on x64 platforms
    IF(NOT MINGW)
      ADD_PLATFORM_FLAGS("-fPIC")
    ENDIF()

    # hardening
    IF(NOT EMSCRIPTEN)
      ADD_PLATFORM_FLAGS("-fstack-protector --param=ssp-buffer-size=4")

      # If -fstack-protector or -fstack-protector-all enabled, enable too new warnings and fix possible link problems
      IF(WITH_WARNINGS)
        ADD_PLATFORM_FLAGS("-Wstack-protector")
      ENDIF()
    ENDIF()

    # Fix undefined reference to `__stack_chk_fail' error
    IF(NOT MINGW)
      ADD_PLATFORM_LINKFLAGS("-lc")
    ENDIF()

    IF(NOT APPLE AND NOT EMSCRIPTEN)
      ADD_PLATFORM_LINKFLAGS("-Wl,--no-undefined -Wl,--as-needed")

      IF(WITH_STATIC_RUNTIMES)
        ADD_PLATFORM_LINKFLAGS("-static-libstdc++")
      ENDIF()
    ENDIF()

    IF(NOT APPLE AND NOT MINGW AND NOT EMSCRIPTEN)
      # hardening
      ADD_PLATFORM_LINKFLAGS("-Wl,-Bsymbolic-functions -Wl,-z,relro -Wl,-z,now")
    ENDIF()

    IF(WITH_SYMBOLS)
      SET(NL_RELEASE_CFLAGS "${NL_RELEASE_CFLAGS} -g")
    ELSE()
      IF(APPLE)
        SET(NL_RELEASE_LINKFLAGS "-Wl,-dead_strip ${NL_RELEASE_LINKFLAGS}")
      ELSE()
        IF(NOT EMSCRIPTEN)
          SET(NL_RELEASE_LINKFLAGS "-Wl,-s ${NL_RELEASE_LINKFLAGS}")
        ENDIF()
      ENDIF()
    ENDIF()

    SET(NL_DEBUG_CFLAGS "-g -DNL_DEBUG -D_DEBUG ${NL_DEBUG_CFLAGS}")
    SET(NL_RELEASE_CFLAGS "-DNL_RELEASE -DNDEBUG -O3 ${NL_RELEASE_CFLAGS}")
  ENDIF()
ENDMACRO()

MACRO(NL_SETUP_BUILD_FLAGS)
  # CMAKE_C(XX)_FLAGS is a cache entry this macro itself force-writes: appending to it
  # directly makes every reconfigure fold another copy of PLATFORM_CFLAGS into the cache.
  # Remember the pristine base once and always compose from that instead.
  IF(NOT DEFINED NL_BASE_C_FLAGS)
    SET(NL_BASE_C_FLAGS "${CMAKE_C_FLAGS}" CACHE INTERNAL "CMAKE_C_FLAGS before PLATFORM_CFLAGS")
    SET(NL_BASE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" CACHE INTERNAL "CMAKE_CXX_FLAGS before PLATFORM_CXXFLAGS")
  ENDIF()
  # Set the normal variables as well as the cache entries: earlier STRING(REPLACE) edits
  # leave a normal CMAKE_C(XX)_FLAGS shadowing the cache, and whether SET(... CACHE FORCE)
  # removes that shadow is CMP0126-dependent (CMake 3.30+ keeps it, and the stale shadow —
  # base flags without any platform flags — then silently wins in every directory).
  SET(CMAKE_C_FLAGS "${NL_BASE_C_FLAGS} ${PLATFORM_CFLAGS}")
  SET(CMAKE_CXX_FLAGS "${NL_BASE_CXX_FLAGS} ${PLATFORM_CXXFLAGS}")
  SET(CMAKE_C_FLAGS "${CMAKE_C_FLAGS}" CACHE STRING "" FORCE)
  SET(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}" CACHE STRING "" FORCE)
  SET(CMAKE_EXE_LINKER_FLAGS ${PLATFORM_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_MODULE_LINKER_FLAGS ${PLATFORM_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_SHARED_LINKER_FLAGS ${PLATFORM_LINKFLAGS} CACHE STRING "" FORCE)

  ## Debug
  SET(CMAKE_C_FLAGS_DEBUG ${NL_DEBUG_CFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_CXX_FLAGS_DEBUG ${NL_DEBUG_CFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_EXE_LINKER_FLAGS_DEBUG ${NL_DEBUG_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_MODULE_LINKER_FLAGS_DEBUG ${NL_DEBUG_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_SHARED_LINKER_FLAGS_DEBUG ${NL_DEBUG_LINKFLAGS} CACHE STRING "" FORCE)

  ## Release
  SET(CMAKE_C_FLAGS_RELEASE ${NL_RELEASE_CFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_CXX_FLAGS_RELEASE ${NL_RELEASE_CFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_EXE_LINKER_FLAGS_RELEASE ${NL_RELEASE_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_MODULE_LINKER_FLAGS_RELEASE ${NL_RELEASE_LINKFLAGS} CACHE STRING "" FORCE)
  SET(CMAKE_SHARED_LINKER_FLAGS_RELEASE ${NL_RELEASE_LINKFLAGS} CACHE STRING "" FORCE)
ENDMACRO(NL_SETUP_BUILD_FLAGS)

# Macro to create x_ABSOLUTE_PREFIX from x_PREFIX
MACRO(NL_MAKE_ABSOLUTE_PREFIX NAME_RELATIVE NAME_ABSOLUTE)
  IF(IS_ABSOLUTE "${${NAME_RELATIVE}}")
    SET(${NAME_ABSOLUTE} ${${NAME_RELATIVE}})
  ELSE()
    IF(WITH_UNIX_STRUCTURE)
      SET(${NAME_ABSOLUTE} ${CMAKE_INSTALL_PREFIX}/${${NAME_RELATIVE}})
    ELSE()
      SET(${NAME_ABSOLUTE} ${${NAME_RELATIVE}})
    ENDIF()
  ENDIF()
ENDMACRO(NL_MAKE_ABSOLUTE_PREFIX)

MACRO(NL_SETUP_PREFIX_PATHS)
  IF(TARGET_X64 AND WIN32)
    SET(LIB_SUFFIX "64")
  ELSEIF(WIN32)
    SET(LIB_SUFFIX "")
  ELSE()
    # libraries go to the library directory of the platform (lib, lib64, lib/<multiarch>), as the NeL
    # package configuration does; a packager's -DLIB_SUFFIX=64 names it when CMAKE_INSTALL_LIBDIR is not given
    IF(LIB_SUFFIX AND NOT DEFINED CMAKE_INSTALL_LIBDIR)
      SET(CMAKE_INSTALL_LIBDIR "lib${LIB_SUFFIX}" CACHE PATH "Object code libraries (LIBDIR)")
    ENDIF()
    INCLUDE(GNUInstallDirs)
    SET(LIB_SUFFIX "")
  ENDIF()

  ## Allow override of install_prefix/etc path.
  IF(NOT NL_ETC_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(NL_ETC_PREFIX "etc/nel" CACHE PATH "Installation path for configurations")
    ELSE()
      SET(NL_ETC_PREFIX "." CACHE PATH "Installation path for configurations")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_ETC_PREFIX NL_ETC_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/share path.
  IF(NOT NL_SHARE_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(NL_SHARE_PREFIX "share/nel" CACHE PATH "Installation path for data.")
    ELSE()
      SET(NL_SHARE_PREFIX "." CACHE PATH "Installation path for data.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_SHARE_PREFIX NL_SHARE_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/sbin path.
  IF(NOT NL_SBIN_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(NL_SBIN_PREFIX "sbin${LIB_SUFFIX}" CACHE PATH "Installation path for admin tools and services.")
    ELSE()
      SET(NL_SBIN_PREFIX "." CACHE PATH "Installation path for admin tools and services.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_SBIN_PREFIX NL_SBIN_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/bin path.
  IF(NOT NL_BIN_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(NL_BIN_PREFIX "bin${LIB_SUFFIX}" CACHE PATH "Installation path for tools and applications.")
    ELSE()
      SET(NL_BIN_PREFIX "." CACHE PATH "Installation path for tools and applications.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_BIN_PREFIX NL_BIN_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/lib path.
  IF(NOT NL_LIB_PREFIX)
    IF(LIBRARY_ARCHITECTURE)
      SET(NL_LIB_PREFIX "lib/${LIBRARY_ARCHITECTURE}" CACHE PATH "Installation path for libraries.")
    ELSEIF(WIN32)
      SET(NL_LIB_PREFIX "lib${LIB_SUFFIX}" CACHE PATH "Installation path for libraries.")
    ELSE()
      SET(NL_LIB_PREFIX "${CMAKE_INSTALL_LIBDIR}" CACHE PATH "Installation path for libraries.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_LIB_PREFIX NL_LIB_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/lib path.
  IF(NOT NL_DRIVER_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      IF(LIBRARY_ARCHITECTURE)
        SET(NL_DRIVER_PREFIX "lib/${LIBRARY_ARCHITECTURE}/nel" CACHE PATH "Installation path for drivers.")
      ELSE()
        IF(WIN32)
          SET(NL_DRIVER_PREFIX "bin${LIB_SUFFIX}" CACHE PATH "Installation path for drivers.")
        ELSE()
          SET(NL_DRIVER_PREFIX "${CMAKE_INSTALL_LIBDIR}/nel" CACHE PATH "Installation path for drivers.")
        ENDIF()
      ENDIF()
    ELSE()
      SET(NL_DRIVER_PREFIX "." CACHE PATH "Installation path for drivers.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(NL_DRIVER_PREFIX NL_DRIVER_ABSOLUTE_PREFIX)
ENDMACRO(NL_SETUP_PREFIX_PATHS)

MACRO(RYZOM_SETUP_PREFIX_PATHS)
  ## Allow override of install_prefix/etc path.
  IF(NOT RYZOM_ETC_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(RYZOM_ETC_PREFIX "etc/ryzom" CACHE PATH "Installation path for configurations")
    ELSE()
      SET(RYZOM_ETC_PREFIX "." CACHE PATH "Installation path for configurations")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_ETC_PREFIX RYZOM_ETC_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/share path.
  IF(NOT RYZOM_SHARE_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(RYZOM_SHARE_PREFIX "share/ryzom" CACHE PATH "Installation path for data.")
    ELSE()
      SET(RYZOM_SHARE_PREFIX "." CACHE PATH "Installation path for data.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_SHARE_PREFIX RYZOM_SHARE_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/sbin path.
  IF(NOT RYZOM_SBIN_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(RYZOM_SBIN_PREFIX "sbin${LIB_SUFFIX}" CACHE PATH "Installation path for admin tools and services.")
    ELSE()
      SET(RYZOM_SBIN_PREFIX "." CACHE PATH "Installation path for admin tools and services.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_SBIN_PREFIX RYZOM_SBIN_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/bin path.
  IF(NOT RYZOM_BIN_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(RYZOM_BIN_PREFIX "bin${LIB_SUFFIX}" CACHE PATH "Installation path for tools.")
    ELSE()
      SET(RYZOM_BIN_PREFIX "." CACHE PATH "Installation path for tools and applications.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_BIN_PREFIX RYZOM_BIN_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/lib path.
  IF(NOT RYZOM_LIB_PREFIX)
    IF(LIBRARY_ARCHITECTURE)
      SET(RYZOM_LIB_PREFIX "lib/${LIBRARY_ARCHITECTURE}" CACHE PATH "Installation path for libraries.")
    ELSEIF(WIN32)
      SET(RYZOM_LIB_PREFIX "lib${LIB_SUFFIX}" CACHE PATH "Installation path for libraries.")
    ELSE()
      SET(RYZOM_LIB_PREFIX "${CMAKE_INSTALL_LIBDIR}" CACHE PATH "Installation path for libraries.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_LIB_PREFIX RYZOM_LIB_ABSOLUTE_PREFIX)

  ## Allow override of install_prefix/games path.
  IF(NOT RYZOM_GAMES_PREFIX)
    IF(WITH_UNIX_STRUCTURE)
      SET(RYZOM_GAMES_PREFIX "games" CACHE PATH "Installation path for client.")
    ELSE()
      SET(RYZOM_GAMES_PREFIX "." CACHE PATH "Installation path for tools and applications.")
    ENDIF()
  ENDIF()
  NL_MAKE_ABSOLUTE_PREFIX(RYZOM_GAMES_PREFIX RYZOM_GAMES_ABSOLUTE_PREFIX)

ENDMACRO(RYZOM_SETUP_PREFIX_PATHS)

MACRO(SETUP_EXTERNAL)
  IF(WITH_EXTERNAL)
    FIND_PACKAGE(External REQUIRED)
  ENDIF()

  IF(WIN32)
    IF (HUNTER_ENABLED OR NOT WITH_EXTERNAL)
      # Legacy unified externals tree (single include/+lib/ layout). Current builds pass
      # per-library roots via CMAKE_PREFIX_PATH with WITH_EXTERNAL=OFF; don't hard-require
      # the legacy package then. Note the probe matches ANY dir with include/zlib.h — with
      # a populated prefix path it self-matches the zlib entry (benign), but with an empty
      # one it can reach the hardcoded /usr fallback and poison every later find with host
      # headers, so keep it QUIET rather than letting it fail or match loudly.
      FIND_PACKAGE(External QUIET)
    ELSE()
      FIND_PACKAGE(External REQUIRED)
    ENDIF()

    # If using custom boost, we need to define the right variables used by official boost CMake module
    IF(DEFINED BOOST_DIR)
      SET(BOOST_INCLUDEDIR ${BOOST_DIR}/include)
      SET(BOOST_LIBRARYDIR ${BOOST_DIR}/lib)
    ENDIF()
  ELSE()
    FIND_PACKAGE(External QUIET)

    IF(APPLE)
      IF(WITH_STATIC_EXTERNAL)
        # Look only for static libraries because systems libraries are using Frameworks
        SET(CMAKE_FIND_LIBRARY_SUFFIXES .a)
      ELSE()
        SET(CMAKE_FIND_LIBRARY_SUFFIXES .dylib .so .a)
      ENDIF()
    ELSE()
      IF(WITH_STATIC_EXTERNAL)
        SET(CMAKE_FIND_LIBRARY_SUFFIXES .a .so)
      ELSE()
        SET(CMAKE_FIND_LIBRARY_SUFFIXES .so .a)
      ENDIF()
    ENDIF()
  ENDIF()

  # Android, iOS and Mac OS X have pthread, but no need to link to libpthread
  IF(ANDROID OR APPLE)
    SET(CMAKE_USE_PTHREADS_INIT 1)
    SET(Threads_FOUND TRUE)
  ELSE()
    IF(NOT MSVC)
      SET(THREADS_HAVE_PTHREAD_ARG ON)
    ENDIF()
    FIND_PACKAGE(Threads)
    # TODO: replace all -l<lib> by absolute path to <lib> in CMAKE_THREAD_LIBS_INIT
  ENDIF()

  IF(WITH_STLPORT)
    FIND_PACKAGE(STLport REQUIRED)
    INCLUDE_DIRECTORIES(${STLPORT_INCLUDE_DIR})
  ENDIF()

  IF(WIN32)
    # Must include DXSDK before WINSDK
    FIND_PACKAGE(DirectXSDK)
    # IF(DXSDK_INCLUDE_DIR)
    #   INCLUDE_DIRECTORIES(${DXSDK_INCLUDE_DIR})
    # ENDIF()
  ENDIF()

  IF(MSVC)
    FIND_PACKAGE(MSVC REQUIRED)
    FIND_PACKAGE(WindowsSDK REQUIRED)
    IF(NOT DXSDK_DIR)
      MESSAGE(FATAL_ERROR "DirectX SDK or DirectX files from Windows SDK not found.")
    ENDIF()
  ENDIF()
ENDMACRO()
