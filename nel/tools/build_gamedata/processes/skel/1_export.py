#!/usr/bin/python
# 
# #################################################################
# ## WARNING : this is a generated file, don't change it !
# #################################################################
# 
# \file 1_export.py
# \brief Export skel
# \date 2015-01-06-16-31-GMT
# \author Jan Boon (Kaetemi)
# Python port of game data build pipeline.
# Export skel
# 
# NeL - MMORPG Framework <https://wiki.ryzom.dev/>
# Copyright (C) 2009-2014  by authors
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
printLog(log, "--- Export skel")
printLog(log, "-------")
printLog(log, time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())))
printLog(log, "")

# Find tools
# ...

# Export skel 3dsmax
if MaxDirectExporters:
	printLog(log, ">>> Export skel with the direct exporter <<<")
	MaxExport = findTool(log, ToolDirectories, MaxExportSkelTool, ToolSuffix)
	if MaxExport == "":
		toolLogFail(log, MaxExportSkelTool, ToolSuffix)
	else:
		outDir = ExportBuildDirectory + "/" + SkelExportDirectory
		mkPath(log, outDir)
		for dir in SkelSourceDirectories:
			mkPath(log, DatabaseDirectory + "/" + dir)
			directExportMaxDirectory(log, DatabaseDirectory + "/" + dir, lambda name: outDir + "/" + name + ".skel", lambda maxFile, name: [ MaxExport, "--frame", "0", maxFile, outDir + "/" + name + ".skel" ], False, (0, 2, 3))
elif MaxAvailable:
	# Find tools
	Max = findMax(log, MaxDirectory, MaxExecutable)
	printLog(log, "")
	
	printLog(log, ">>> Export skel 3dsmax <<<")
	mkPath(log, ExportBuildDirectory + "/" + SkelExportDirectory)
	for dir in SkelSourceDirectories:
		mkPath(log, DatabaseDirectory + "/" + dir)
		if (needUpdateDirByTagLog(log, DatabaseDirectory + "/" + dir, ".max", ExportBuildDirectory + "/" + SkelExportDirectory, ".skel")):
			scriptSrc = "maxscript/skel_export.ms"
			scriptDst = MaxUserDirectory + "/scripts/skel_export.ms"
			outputLogfile = ScriptDirectory + "/processes/skel/log.log"
			outputDirectory =  ExportBuildDirectory + "/" + SkelExportDirectory
			maxSourceDir = DatabaseDirectory + "/" + dir
			tagList = findFiles(log, outputDirectory, "", ".skel")
			tagLen = len(tagList)
			if os.path.isfile(scriptDst):
				os.remove(scriptDst)
			tagDiff = 1
			sSrc = open(scriptSrc, "r", encoding="latin-1")
			sDst = open(scriptDst, "w", encoding="latin-1")
			for line in sSrc:
				newline = line.replace("%OutputLogfile%", outputLogfile)
				newline = newline.replace("%MaxSourceDirectory%", maxSourceDir)
				newline = newline.replace("%OutputDirectory%", outputDirectory)
				sDst.write(newline)
			sSrc.close()
			sDst.close()
			while tagDiff > 0:
				printLog(log, "MAXSCRIPT " + scriptDst)
				subprocess.call([ Max, "-U", "MAXScript", "skel_export.ms", "-q", "-mi", "-mip" ])
				tagList = findFiles(log, outputDirectory, "", ".skel")
				newTagLen = len(tagList)
				tagDiff = newTagLen - tagLen
				tagLen = newTagLen
				printLog(log, "Exported " + str(tagDiff) + " .skel files!")
			os.remove(scriptDst)



printLog(log, ">>> Export skel directly <<<")
mkPath(log, ExportBuildDirectory + "/" + SkelExportDirectory)
for dir in SkelSourceDirectories:
	mkPath(log, DatabaseDirectory + "/" + dir)
	copyFilesExtNoSubdirIfNeeded(log, DatabaseDirectory + "/" + dir, ExportBuildDirectory + "/" + SkelExportDirectory, ".skel")



printLog(log, "")
log.close()


# end of file
