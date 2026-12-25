
# This script detects all external library paths
# Useful for locating all dynamic libraries
# Standard library only: dump_wine.py imports it as a plain module to probe the externals of a Wine prefix

import os, re

def FilterExternalDirs(libs, prefixPaths):
	filterMap = {
		"assimp": "include/assimp/mesh.h",
		"boost": "include/boost/algorithm/algorithm.hpp",
		"curl": "include/curl/curl.h",
		"ffmpeg": "include/libavcodec/codec.h",
		"freetype2": "include/freetype2/ft2build.h",
		"giflib": "include/gif_lib.h",
		"gl": "include/GL/glcorearb.h",
		"gles": "include/GLES2/gl2.h",
		"iconv": "include/iconv.h",
		"libjpeg": "include/jpeglib.h",
		"libpng": "include/png.h",
		"libxml2": "include/libxml2/libxml/xmlreader.h",
		"lua": "include/lua.h",
		"luabind": "include/luabind/luabind.hpp",
		"mariadb": "include/mariadb/mysql.h",
		"msquic": "include/msquic.h",
		"ogg": "include/ogg/ogg.h",
		"openal": "include/AL/al.h",
		"openssl": "include/openssl/opensslconf.h",
		"protobuf": "include/google/protobuf/message.h",
		# a file that only that one of the four Qt folders has: the shared builds have their libraries in bin,
		# the static builds the import source or the dependencies of their static Windows plugins
		"qt5": "bin/Qt5Core.dll",
		"qt5_static": "lib/cmake/Qt5Widgets/Qt5Widgets_QWindowsVistaStylePlugin_Import.cpp",
		"qt6": "bin/Qt6Core.dll",
		"qt6_static": "lib/cmake/Qt6Gui/Qt6QWindowsIntegrationPluginDependencies.cmake",
		"squish": "include/squish.h",
		"vorbis": "include/vorbis/codec.h",
		"zlib": "include/zlib.h"
	}
	res = []
	for lib in libs:
		if lib in filterMap:
			for dir in prefixPaths:
				file = os.path.join(dir, filterMap[lib])
				if os.path.isfile(file):
					res += [ dir ]
					break
	return res

# The Qt of a target: the folder of the first Qt of the order (the names of filterMap: qt6, qt5, ...) that the
# prefix paths have, and that name; (None, None) when they have none of them
def FindQtDir(order, prefixPaths):
	for qt in order:
		found = FilterExternalDirs([ qt ], prefixPaths)
		if len(found):
			return found[0], qt
	return None, None

# The Qt folder of prefix paths, and a description: the first that is one of the Qt folders of filterMap
def PrefixQt(prefixPaths):
	for dir in prefixPaths:
		for name in [ "qt6", "qt6_static", "qt5", "qt5_static" ]:
			if len(FilterExternalDirs([ name ], [ dir ])):
				return dir, "Qt " + name[2] + " from " + dir
	return None, "no Qt"

# The Qt a configured build tree has, from its cache: the Qt6Core_DIR or Qt5Core_DIR of the one of WITH_QT6 and
# WITH_QT5 that is on, and a description; that folder is None for a tree without Qt, one whose Qt was not found, or one
# with both on. None for a tree that is not configured.
def TreeQt(buildDir):
	cachePath = os.path.join(buildDir, "CMakeCache.txt")
	if not os.path.isfile(cachePath):
		return None
	values = {}
	fi = open(cachePath, "r", errors="replace")
	for line in fi:
		m = re.match(r"^([A-Za-z0-9_]+):[A-Za-z]+=(.*)$", line.strip())
		if m:
			values[m.group(1)] = m.group(2)
	fi.close()
	on = [ major for major in [ "6", "5" ] if values.get("WITH_QT" + major, "OFF").upper() == "ON" ]
	if not on:
		return None, "no Qt"
	if len(on) > 1:
		return None, "Qt 6 and Qt 5 together"
	core = values.get("Qt" + on[0] + "Core_DIR", "")
	if not core or core.endswith("-NOTFOUND"):
		return None, "Qt " + on[0] + ", which it did not find"
	# the Qt folder, where the package folder is the usual lib/cmake/Qt<N>Core of it
	shown = core
	if os.path.basename(SamePath(core)) == os.path.normcase("Qt" + on[0] + "Core"):
		shown = os.path.normpath(os.path.join(core, "..", "..", ".."))
	return core, "Qt " + on[0] + " from " + shown

# A path spelled one way: absolute, separators, no trailing one, no . and .. components, and the case of the system
def SamePath(path):
	return os.path.normcase(os.path.normpath(os.path.abspath(path)))

# Whether the Qt of a tree (the Qt6Core_DIR or Qt5Core_DIR of its cache, from TreeQt) is the Qt folder that a
# configuration gives it (from PrefixQt): both none, or that package folder in that Qt folder
def SameQt(treeCoreDir, qtDir):
	if not treeCoreDir or not qtDir:
		return not treeCoreDir and not qtDir
	return SamePath(treeCoreDir).startswith(SamePath(qtDir).rstrip(os.sep) + os.sep)

def FindQtPluginPath(prefixPaths):
	for dir in prefixPaths:
		if os.path.isfile(os.path.join(dir, "plugins/platforms/qminimal.dll")):
			return os.path.join(dir, "plugins")
	return None

# The list of folders to potentially pass to CMake as PREFIX
def FindPrefixPaths(externalDir):
	def DirHasAny(dir, includeSearch):
		for search in includeSearch:
			if os.path.isfile(os.path.join(dir, os.path.normcase(search))):
				return True
		return False
	
	tempExternal = {}
	
	# Headers to include
	includeSearch = [
		"include/assimp/mesh.h",
		"include/boost/algorithm/algorithm.hpp",
		"include/curl/curl.h",
		"include/libavcodec/codec.h",
		"include/freetype2/ft2build.h",
		"include/gif_lib.h",
		"include/GL/glcorearb.h",
		"include/GLES2/gl2.h",
		"include/iconv.h",
		"include/jpeglib.h",
		"include/png.h",
		"include/libxml2/libxml/xmlreader.h",
		"include/lua.h",
		"include/luabind/luabind.hpp",
		"include/mariadb/mysql.h",
		"include/msquic.h",
		"include/ogg/ogg.h",
		"include/AL/al.h",
		"include/openssl/opensslconf.h",
		"include/google/protobuf/message.h",
		"bin/Qt5Core.dll",
		"lib/cmake/Qt5Widgets/Qt5Widgets_QWindowsVistaStylePlugin_Import.cpp",
		"bin/Qt6Core.dll",
		"lib/cmake/Qt6Gui/Qt6QWindowsIntegrationPluginDependencies.cmake",
		"include/squish.h",
		"include/vorbis/codec.h",
		"include/zlib.h"
	]
	
	# Only search one level deep
	if DirHasAny(externalDir, includeSearch):
		tempExternal[externalDir] = True
	for di in os.listdir(externalDir):
		if di.startswith("."):
			continue
		sdi = os.path.join(externalDir, di)
		if not os.path.isdir(sdi):
			continue
		if DirHasAny(sdi, includeSearch):
			tempExternal[sdi] = True
	res = []
	for dir in tempExternal:
		res += [ dir ]
	return res

# The list of folders to potentially pass into the Visual Studio debug PATH env var
def FindBinPaths(prefixPaths):
	tempExternalBinaries = {}
	for dir in prefixPaths:
		for subDir in os.listdir(dir):
			if subDir.startswith("."):
				continue
			binDir = os.path.join(dir, subDir)
			if not os.path.isdir(binDir):
				continue
			for file in os.listdir(binDir):
				if not file.startswith(".") and (file.endswith(".exe") or file.endswith(".dll")):
					tempExternalBinaries[binDir] = True
					break
	res = []
	for dir in tempExternalBinaries:
		res += [ dir ]
	return res

# The folders that hold the externals packages; configure_toolchains.py adds the one of Paths/External
ExternalSearchDirs = [ "C:\\" ]

def FindVSPrefixPaths(toolset, platform):
	# 2026q4_external_v143_x64
	dirExt = "_external_" + toolset + "_" + platform
	found = []
	for searchDir in ExternalSearchDirs:
		if not os.path.isdir(searchDir):
			continue
		for dir in os.listdir(searchDir):
			if not dir.startswith(".") and dir.endswith(dirExt):
				found += [ (dir, os.path.join(searchDir, dir)) ]
	found.sort(reverse = True)
	if len(found):
		return FindPrefixPaths(found[0][1])
	if toolset == "v143":
		return FindVSPrefixPaths("v142", platform)
	if toolset == "v142":
		return FindVSPrefixPaths("v141", platform)
	if toolset == "v141":
		return FindVSPrefixPaths("v140", platform)
	return []

# The version of a lua.h as a number, 502 for Lua 5.2
def LuaHeaderVersion(luaHeader):
	# Lua 5.5 defines LUA_VERSION_NUM from LUA_VERSION_MAJOR_N and LUA_VERSION_MINOR_N, earlier versions as a number
	major = None
	minor = None
	fi = open(luaHeader)
	line = fi.readline()
	while line:
		syms = line.strip().split()
		if len(syms) >= 3 and syms[0] == "#define":
			if syms[1] == "LUA_VERSION_MAJOR_N":
				major = int(syms[2])
			elif syms[1] == "LUA_VERSION_MINOR_N":
				minor = int(syms[2])
			elif syms[1] == "LUA_VERSION_NUM" and syms[2].isdigit():
				fi.close()
				return int(syms[2])
		if major is not None and minor is not None:
			fi.close()
			return major * 100 + minor
		line = fi.readline()
	fi.close()
	return

def FindLuaVersion(prefixPaths):
	for dir in prefixPaths:
		luaHeader = os.path.join(dir, "include/lua.h")
		if os.path.isfile(luaHeader):
			luaVersion = LuaHeaderVersion(luaHeader)
			if luaVersion:
				return luaVersion
	return

def FindMsQuic(prefixPaths):
	for dir in prefixPaths:
		msquicHeader = os.path.join(dir, "include/msquic.h")
		if os.path.isfile(msquicHeader):
			return True
	return False

# end of file
