#!/usr/bin/python
# 
# \file 1_export.py
# \brief Export shape
# \date 2010-09-20-18-35-GMT
# \author Jan Boon (Kaetemi)
# Python port of game data build pipeline.
# Export shape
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
if os.path.isfile("temp_log.log"):
	os.remove("temp_log.log")
log = open("temp_log.log", "w")
from scripts import *
from buildsite import *
from process import *
from tools import *
from directories import *

printLog(log, "")
printLog(log, "-------")
printLog(log, "--- Export shape")
printLog(log, "-------")
printLog(log, time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())))
printLog(log, "")

# Override config values for draft mode
if BuildQuality == 0:
	ShapeExportOptExportLighting = "false"
	ShapeExportOptShadow = "false"
	ShapeExportOptLightingLimit = 0
	ShapeExportOptLumelSize = "0.25"
	ShapeExportOptOversampling = 1


# Find tools
MeshExport = findTool(log, ToolDirectories, MeshExportTool, ToolSuffix)
printLog(log, "")

AssimpFormats = [ ".blend", ".obj", ".dae", ".gltf", ".glb" ]

# The NeL sidecar of a model, with its materials and node properties: '<model file name>.nel.gltf'
# beside it, except that a glTF model drops its '.gltf' first ('tree.obj' has 'tree.obj.nel.gltf',
# 'tree.gltf' has 'tree.nel.gltf'). This is a copy of the rule of the tools
# (nel/tools/3d/nel_gltf/nel_sidecar_name.cpp, nelSidecarPathOf): keep the two in step
NelSidecarSuffix = ".nel.gltf"
def nelSidecarPathOf(modelPath):
	if len(modelPath) > len(".gltf") and modelPath[-len(".gltf"):].lower() == ".gltf":
		return modelPath[:-len(".gltf")] + NelSidecarSuffix
	return modelPath + NelSidecarSuffix

# A sidecar is never a model (any case)
def isNelSidecarFileName(fileName):
	return len(fileName) > len(NelSidecarSuffix) and fileName[-len(NelSidecarSuffix):].lower() == NelSidecarSuffix

# Export assimp shapes
if MeshExport != "":
	printLog(log, ">>> Export shape assimp <<<")
	tagDirectory = ExportBuildDirectory + "/" + ShapeTagExportDirectory
	mkPath(log, tagDirectory)
	outDirWithoutCoarse = ExportBuildDirectory + "/" + ShapeNotOptimizedExportDirectory
	mkPath(log, outDirWithoutCoarse)
	for dir in ShapeSourceDirectories:
		srcDirectory = DatabaseDirectory + "/" + dir
		mkPath(log, srcDirectory)
		for format in AssimpFormats:
			files = findFilesNoSubdir(log, srcDirectory, format)
			for file in files:
				if isNelSidecarFileName(file):
					continue
				srcFile = srcDirectory + "/" + file
				tagFile = tagDirectory + "/" + file + ".tag"
				# mesh_export reads the model's sidecar by itself: a newer sidecar exports the model again
				sidecarFile = nelSidecarPathOf(srcFile)
				if not needUpdate(log, srcFile, tagFile) and not (os.path.isfile(sidecarFile) and needUpdate(log, sidecarFile, tagFile)):
					printLog(log, "SKIP " + srcFile)
					continue
				printLog(log, "MESH EXPORT " + srcFile)
				if subprocess.call([ MeshExport, "-d", outDirWithoutCoarse, srcFile ]) != 0:
					# no tag for a model mesh_export did not export (it said why): the next run tries again
					printLog(log, "FAIL mesh_export " + srcFile)
					if os.path.isfile(tagFile):
						os.remove(tagFile)
					continue
				fo = open(tagFile, "w")
				fo.write(time.strftime("%Y-%m-%d %H:%MGMT", time.gmtime(time.time())) + "\n")
				fo.close()

# Export shape with the direct exporter
if MaxDirectExporters:
	MaxExport = findTool(log, ToolDirectories, MaxExportShapeTool, ToolSuffix)
	printLog(log, "")
	printLog(log, ">>> Export shape with the direct exporter <<<")
	if MaxExport == "":
		toolLogFail(log, MaxExportShapeTool, ToolSuffix)
	else:
		tagDir = ExportBuildDirectory + "/" + ShapeTagExportDirectory
		mkPath(log, tagDir)
		outDirWithoutCoarse = ExportBuildDirectory + "/" + ShapeNotOptimizedExportDirectory
		mkPath(log, outDirWithoutCoarse)
		outDirWithCoarse = ExportBuildDirectory + "/" + ShapeWithCoarseMeshExportDirectory
		mkPath(log, outDirWithCoarse)
		outDirAnim = ExportBuildDirectory + "/" + ShapeAnimExportDirectory
		mkPath(log, outDirAnim)
		shapeOptions = [ ]
		if ShapeExportOptExportLighting != "true":
			shapeOptions += [ "--no-lighting" ]
		for dir in ShapeSourceDirectories:
			mkPath(log, DatabaseDirectory + "/" + dir)
			directExportMaxDirectory(log, DatabaseDirectory + "/" + dir, lambda name: tagDir + "/" + name + ".max.tag", lambda maxFile, name: [ MaxExport, "--frame", "0", "--db", DatabaseDirectory, "--coarse-out", outDirWithCoarse, "--anim-out", outDirAnim ] + shapeOptions + [ maxFile, outDirWithoutCoarse ], True)
	printLog(log, "")

# Export shape 3dsmax
elif MaxAvailable:
	# Find tools
	Max = findMax(log, MaxDirectory, MaxExecutable)
	printLog(log, "")
	
	printLog(log, ">>> Export shape 3dsmax <<<")
	tagDirectory = ExportBuildDirectory + "/" + ShapeTagExportDirectory
	mkPath(log, tagDirectory)
	outDirWithoutCoarse = ExportBuildDirectory + "/" + ShapeNotOptimizedExportDirectory
	mkPath(log, outDirWithoutCoarse)
	outDirWithCoarse = ExportBuildDirectory + "/" + ShapeWithCoarseMeshExportDirectory
	mkPath(log, outDirWithCoarse)
	outDirLightmap = ExportBuildDirectory + "/" + ShapeLightmapNotOptimizedExportDirectory
	mkPath(log, outDirLightmap)
	outDirAnim = ExportBuildDirectory + "/" + ShapeAnimExportDirectory
	mkPath(log, outDirAnim)
	for dir in ShapeSourceDirectories:
		srcDirectory = DatabaseDirectory + "/" + dir
		mkPath(log, srcDirectory)
		if (needUpdateDirByTagLog(log, srcDirectory, ".max", tagDirectory, ".max.tag")):
			scriptSrc = "maxscript/shape_export.ms"
			scriptDst = MaxUserDirectory + "/scripts/shape_export.ms"
			outputLogfile = ScriptDirectory + "/processes/shape/log.log"
			maxRunningTagFile = tagDirectory + "/max_running.tag"
			maxSourceDir = DatabaseDirectory + "/" + dir
			tagList = findFiles(log, tagDirectory, "", ".max.tag")
			tagLen = len(tagList)
			if os.path.isfile(scriptDst):
				os.remove(scriptDst)
			tagDiff = 1
			sSrc = open(scriptSrc, "r", encoding="latin-1")
			sDst = open(scriptDst, "w", encoding="latin-1")
			for line in sSrc:
				newline = line.replace("%OutputLogfile%", outputLogfile)
				newline = newline.replace("%MaxSourceDirectory%", maxSourceDir)
				newline = newline.replace("%TagDirectory%", tagDirectory)
				newline = newline.replace("%OutputDirectoryWithoutCoarseMesh%", outDirWithoutCoarse)
				newline = newline.replace("%OutputDirectoryWithCoarseMesh%", outDirWithCoarse)
				newline = newline.replace("%OutputDirectoryLightmap%", outDirLightmap)
				newline = newline.replace("%OutputDirectoryAnim%", outDirAnim)
				newline = newline.replace("%ShapeExportOptExportLighting%", ShapeExportOptExportLighting)
				newline = newline.replace("%ShapeExportOptShadow%", ShapeExportOptShadow)
				newline = newline.replace("%ShapeExportOptLightingLimit%", str(ShapeExportOptLightingLimit))
				newline = newline.replace("%ShapeExportOptLumelSize%", ShapeExportOptLumelSize)
				newline = newline.replace("%ShapeExportOptOversampling%", str(ShapeExportOptOversampling))
				newline = newline.replace("%ShapeExportOptLightmapLog%", ShapeExportOptLightmapLog)
				sDst.write(newline)
			sSrc.close()
			sDst.close()
			zeroRetryLimit = 3
			while tagDiff > 0:
				mrt = open(maxRunningTagFile, "w")
				mrt.write("moe-moe-kyun")
				mrt.close()
				printLog(log, "MAXSCRIPT " + scriptDst)
				subprocess.call([ Max, "-U", "MAXScript", "shape_export.ms", "-q", "-mi", "-mip" ])
				if os.path.exists(outputLogfile):
					try:
						lSrc = open(outputLogfile, "r", encoding="latin-1")
						for line in lSrc:
							lineStrip = line.strip()
							if (len(lineStrip) > 0):
								printLog(log, lineStrip)
						lSrc.close()
						os.remove(outputLogfile)
					except Exception:
						printLog(log, "ERROR Failed to read 3dsmax log")
				else:
					printLog(log, "WARNING No 3dsmax log")
				tagList = findFiles(log, tagDirectory, "", ".max.tag")
				newTagLen = len(tagList)
				tagDiff = newTagLen - tagLen
				tagLen = newTagLen
				addTagDiff = 0
				if os.path.exists(maxRunningTagFile):
					printLog(log, "FAIL 3ds Max crashed and/or file export failed!")
					if tagDiff == 0:
						if zeroRetryLimit > 0:
							zeroRetryLimit = zeroRetryLimit - 1
							addTagDiff = 1
						else:
							printLog(log, "FAIL Retry limit reached!")
					else:
						addTagDiff = 1
					os.remove(maxRunningTagFile)
				printLog(log, "Exported " + str(tagDiff) + " .max files!")
				tagDiff += addTagDiff
			os.remove(scriptDst)
	printLog(log, "")

log.close()
if os.path.isfile("log.log"):
	os.remove("log.log")
shutil.move("temp_log.log", "log.log")


# end of file
