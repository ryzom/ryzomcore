#!/usr/bin/python
# 
# \file 2_build.py
# \brief Build cartographer
# \date 2014-09-13 13:32GMT
# \author Jan Boon (Kaetemi)
# Python port of game data build pipeline.
# Build cartographer
# 
# NeL - MMORPG Framework <https://wiki.ryzom.dev/>
# Copyright (C) 2014  Jan BOON
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as
# published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
# 

import time, sys, os, shutil, subprocess
sys.path.append("../../configuration")

if os.path.isfile("log.log"):
	os.remove("log.log")
log = open("log.log", "w")
from scripts import *
from buildsite import *
from process import *
from tools import *
from directories import *

printLog(log, "")
printLog(log, "-------")
printLog(log, "--- Build cartographer")
printLog(log, "-------")
printLog(log, time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())))
printLog(log, "")

# Find tools
R2IslandsTextures = findTool(log, ToolDirectories, R2IslandsTexturesTool, ToolSuffix)
TgaToDds = findTool(log, ToolDirectories, TgaToDdsTool, ToolSuffix)

# The command that draws the islands. On Linux it draws on a virtual screen, with the software OpenGL of Mesa:
# the build needs no display and no graphics card, and the maps are the same on every computer.
def islandsTexturesCommand():
	if os.name == "nt":
		return [ R2IslandsTextures ]
	xvfbRun = shutil.which("xvfb-run")
	if xvfbRun is None:
		return None
	# timeout is inside xvfb-run, that stops the virtual screen when its command ends
	return [ xvfbRun, "-a", "-s", "-screen 0 1024x768x24", "timeout", "--foreground", str(IslandsTexturesBuildTimeout // 1000), R2IslandsTextures ]

def islandsTexturesEnv():
	env = dict(os.environ)
	if os.name != "nt":
		env["LIBGL_ALWAYS_SOFTWARE"] = "1"
		# the OpenGL driver of NeL is in the lib folder next to the bin folder of the tools
		libPath = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(R2IslandsTextures))), "lib")
		env["LD_LIBRARY_PATH"] = libPath + (os.pathsep + env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else "")
	return env

# The tag file is written when all the islands are drawn, and holds the configuration they were drawn with
def needUpdateIslands(tagFile, cfg):
	if not os.path.isfile(tagFile):
		return True
	with open(tagFile, "r") as f:
		if f.read() != cfg:
			return True
	sourceDirs = [ AiWmapBuildDirectory, ZoneLightBuildDirectory, ZoneLightIgLandBuildDirectory, SmallbankExportDirectory, FarbankBuildDirectory, DisplaceExportDirectory, TilesExportDirectory ]
	for sourceDir in sourceDirs + PropertiesExportBuildSearchPaths:
		sourcePath = ExportBuildDirectory + "/" + sourceDir
		if os.path.isdir(sourcePath) and needUpdateDirNoSubdirFile(log, sourcePath, tagFile):
			printLog(log, "UPDATE " + sourcePath)
			return True
	return False

isDrawn = False
if R2IslandsTextures == "":
	toolLogFail(log, R2IslandsTexturesTool, ToolSuffix)
else:
	printLog(log, ">>> Copy island_screenshots.cfg <<<")
	cfgPath = ActiveProjectDirectory + "/generated/island_screenshots.cfg"
	shutil.copy(cfgPath, "island_screenshots.cfg")
	printLog(log, ">>> Build cartographer <<<")
	islandsPath = ExportBuildDirectory + "/" + CartographerBuildDirectory
	mkPath(log, islandsPath)
	tagFile = islandsPath + "/island_screenshots.tag"
	with open(cfgPath, "r") as f:
		cfg = f.read()
	command = islandsTexturesCommand()
	if not needUpdateIslands(tagFile, cfg):
		printLog(log, "SKIP " + islandsPath)
		isDrawn = True
	elif command is None:
		printLog(log, "FAIL r2_islands_textures: xvfb-run not found, install the packages xvfb and libgl1-mesa-dri; the maps in " + islandsPath + " are not updated")
	else:
		if os.path.isfile(tagFile):
			os.remove(tagFile)
		exitCode = subprocess.call(command, env=islandsTexturesEnv())
		if exitCode == 0:
			with open(tagFile, "w") as f:
				f.write(cfg)
			isDrawn = True
		else:
			printLog(log, "FAIL r2_islands_textures: exit code " + str(exitCode) + ", not all the maps in " + islandsPath + " are updated")
			# the temporary pictures, that the tool deletes at its end
			for fileName in os.listdir(islandsPath):
				if fileName.endswith(("_prox.tga", "_limit.tga")):
					os.remove(islandsPath + "/" + fileName)
printLog(log, "")

printLog(log, ">>> Compress cartographer maps to DDS <<<")
if TgaToDds == "":
	toolLogFail(log, TgaToDdsTool, ToolSuffix)
else:
	destPath = ExportBuildDirectory + "/" + CartographerMapBuildDirectory
	mkPath(log, destPath)
	sourcePath = ExportBuildDirectory + "/" + CartographerBuildDirectory
	mkPath(log, sourcePath)
	files = os.listdir(sourcePath)
	len_tga_png = len(".tga")
	len_dds = len(".dds")
	for fileName in files:
		if isLegalFileName(fileName):
			sourceFile = sourcePath + "/" + fileName
			if os.path.isfile(sourceFile):
				if (fileName[-len_tga_png:].lower() == ".tga") or (fileName[-len_tga_png:].lower() == ".png"):
					destFile = destPath + "/" + os.path.basename(fileName)[0:-len_tga_png] + ".dds"
					if needUpdateLogRemoveDest(log, sourceFile, destFile):
						subprocess.call([ TgaToDds, sourceFile, "-o", destFile, "-m" ])
			elif not os.path.isdir(sourceFile):
				printLog(log, "FAIL ?! file not dir or file ?! " + sourceFile)
printLog(log, "")

log.close()
if not isDrawn:
	sys.exit(1) # 2_build.py of the build pipeline then keeps the output of the tool


# end of file
