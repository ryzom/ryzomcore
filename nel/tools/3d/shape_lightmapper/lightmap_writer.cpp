/**
 * \file lightmap_writer.cpp
 * \brief See lightmap_writer.h. The file output is the one CMeshLightmapper::calculateLM and
 * shape_lightmapper's main did before the calculation moved into memory, in the same order.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "lightmap_writer.h"

#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/common.h>

#include <nel/3d/shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mrm_parameters.h>

#include <cstdio>
#include <exception>
#include <set>
#include <vector>

using namespace NLMISC;
using namespace NL3D;

namespace SLMWRITER {

// ---------------------------------------------------------------------------------------------
// The light list log of the export (one file per receiver, one entry per written lightmap)

static void createLightmapLog(COFile &outputLog, const char *outputDirectory, const char *projectName, const char *objectName)
{
	std::string outputFilename = CPath::standardizePath(outputDirectory, true);
	outputFilename += projectName;
	outputFilename += "_";
	outputFilename += objectName;
	outputFilename += ".txt";
	if (!outputLog.open(outputFilename, false, true, false))
	{
		nlwarning("Can't open the file %s for writing.", outputFilename.c_str());
	}
}

static void appendLightmapLog(COFile &outputLog, const char *lightmapName, const CMeshLightmapper::CLayer &layer)
{
	try
	{
		std::string text;
		text = lightmapName;
		text += " :\n";

		// Dump light name used on this lightmap
		uint i;
		for (i = 0; i < layer.Lights.size(); i++)
		{
			text += "\t";
			text += layer.Lights[i].Name + toString(" (group %d, animation \"%s\")", layer.Lights[i].LightGroup, layer.Lights[i].AnimatedLight.c_str());
			text += "\n";
		}

		outputLog.serialBuffer((uint8 *)text.c_str(), text.size());
	}
	catch (const std::exception &e)
	{
		nlwarning("Error writing the file : %s", e.what());
	}
}

// ---------------------------------------------------------------------------------------------
bool usableReceiverNames(const CLightmapReceiver &recv, const CMeshLightmapper::CReceiverResult &result,
    const std::string &projectName, bool log, std::string &error)
{
	std::vector<std::string> files;
	files.push_back(NLMISC::toLowerAscii(recv.NodeName) + ".shape");
	if (result.Status == CMeshLightmapper::StatusLit)
	{
		for (uint l = 0; l < result.Layers.size(); ++l)
			files.push_back(result.Layers[l].TextureName);
		if (log)
			files.push_back(projectName + "_" + result.NodeName + ".txt");
	}
	for (uint i = 0; i < files.size(); ++i)
	{
		std::string why;
		if (!CFile::isUsableFileName(files[i], &why))
		{
			error = toString("the file '%s' cannot be named after it, as %s", files[i].c_str(), why.c_str());
			return false;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
bool writeLightmapFiles(const CMeshLightmapper::CReceiverResult &result, const std::string &lightmapDir,
    const std::string &projectName, bool log, std::string &error)
{
	if (result.Status != CMeshLightmapper::StatusLit)
		return true;

	// Add lightmap information in the lightmap log
	COFile outputLog;
	if (log)
		createLightmapLog(outputLog, lightmapDir.c_str(), projectName.c_str(), result.NodeName.c_str());

	for (uint l = 0; l < result.Layers.size(); ++l)
	{
		const CMeshLightmapper::CLayer &layer = result.Layers[l];
		std::string sSaveName = CPath::standardizePath(lightmapDir, true);
		sSaveName += layer.TextureName;

		// Write
		COFile f;
		if (!f.open(sSaveName))
		{
			error = toString("the lightmap %s cannot be opened for writing", sSaveName.c_str());
			return false;
		}
		try
		{
			nlinfo("SAVE %s", sSaveName.c_str());
			// With compression too the output is 32 bits: the alpha channel tells where the
			// lightmap parts are
			const_cast<CBitmap &>(layer.Bitmap).writeTGA(f, 32);
			f.close();
		}
		catch (const Exception &e)
		{
			error = toString("the lightmap %s cannot be written: %s", sSaveName.c_str(), e.what());
			return false;
		}

		// Add lightmap information in the lightmap log
		if (log)
			appendLightmapLog(outputLog, sSaveName.c_str(), layer);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
void removeOlderLightmaps(const CMeshLightmapper::CReceiverResult &result, const std::string &lightmapDir)
{
	if (result.Status != CMeshLightmapper::StatusLit || result.Layers.empty())
		return;
	// The lightmaps of a receiver are <prefix>_<node>_<n>.tga, n counting its layers from 0: the base is the name of
	// one of them up to its last '_'
	const std::string &first = result.Layers[0].TextureName;
	const std::string::size_type underscore = first.rfind('_');
	if (underscore == std::string::npos || underscore == 0)
		return;
	const std::string base = first.substr(0, underscore + 1);
	std::set<std::string> written;
	for (uint l = 0; l < result.Layers.size(); ++l)
		written.insert(NLMISC::toLowerAscii(result.Layers[l].TextureName));
	const std::string dir = CPath::standardizePath(lightmapDir, true);
	for (uint i = 0; i < 256; ++i)
	{
		const std::string name = base + NLMISC::toString(i) + ".tga";
		if (written.count(NLMISC::toLowerAscii(name)))
			continue;
		const std::string path = dir + name;
		if (CFile::fileExists(path))
		{
			nlinfo("DELETE %s", path.c_str());
			if (!CFile::deleteFile(path))
				nlwarning("Failed to delete file %s", path.c_str());
		}
	}
}

// ---------------------------------------------------------------------------------------------
IShape *buildReceiverShape(const CLightmapReceiver &recv, const CMeshLightmapper::CReceiverResult &result, std::string &error)
{
	// The receiver's materials, set up for its lightmaps (the export set them up in place)
	CMeshBase::CMeshBaseBuild baseBuild = recv.BaseBuild;
	result.applyToBaseBuild(baseBuild);
	CMesh::CMeshBuild meshBuild = result.MeshBuild;

	// Finish the shape build from the recipe (the reference flow continues into the
	// ordinary build whether or not the lightmap computation produced lightmaps).
	CMeshBase *meshBase = nullptr;
	std::vector<sint> materialRemap;
	try
	{
		if (recv.WantMrm)
		{
			CMRMParameters parameters;
			parameters.NLods = recv.MrmNLods;
			parameters.Divisor = recv.MrmDivisor;
			parameters.SkinReduction = (CMRMParameters::TSkinReduction)recv.MrmSkinReduction;
			parameters.DistanceFinest = recv.MrmDistanceFinest;
			parameters.DistanceMiddle = recv.MrmDistanceMiddle;
			parameters.DistanceCoarsest = recv.MrmDistanceCoarsest;
			std::vector<CMesh::CMeshBuild *> bsList; // morph+MRM+lightmap: zero corpus
			CMeshMRM *meshMRM = new CMeshMRM;
			meshBase = meshMRM;
			meshMRM->build(baseBuild, meshBuild, bsList, parameters);
			meshMRM->optimizeMaterialUsage(materialRemap);
		}
		else
		{
			CMesh *m = new CMesh;
			meshBase = m;
			m->build(baseBuild, meshBuild);
			m->optimizeMaterialUsage(materialRemap);
		}
	}
	catch (const Exception &e)
	{
		error = e.what();
		delete meshBase;
		return nullptr;
	}

	// Animated materials (pre-remap names carried in the recipe)
	if (recv.AnimatedMaterials)
	{
		for (uint i = 0; i < recv.MaterialNames.size() && i < materialRemap.size(); ++i)
		{
			sint dst = materialRemap[i];
			if (dst >= 0)
				meshBase->setAnimatedMaterial(dst, recv.MaterialNames[i]);
		}
	}
	if (recv.AutoAnim)
		meshBase->setAutoAnim(true);
	if (!recv.MultiLod) // a multi-lod shape keeps the dist max its build takes from the last lod
		meshBase->setDistMax(recv.DistMax);
	return meshBase;
}

// ---------------------------------------------------------------------------------------------
std::string receiverShapePath(const CLightmapReceiver &recv, const std::string &outDir, const std::string &outDirCoarse)
{
	return (recv.CoarseOutput ? outDirCoarse : outDir) + "/" + NLMISC::toLowerAscii(recv.NodeName) + ".shape";
}

// ---------------------------------------------------------------------------------------------
// Shape stream writer with the export-era version patches — the same discipline as
// pipeline_max_export_shape's exportFile (see the comments there): serialize through a real
// temp file (CMeshMRMGeom::save seeks past the CMemStream write position), then patch the
// CMeshBase version byte 10 -> 9 (the reference corpus era).
bool writeShapeCompat(IShape *shape, const std::string &outPath, const std::string &tmpPath)
{
	{
		COFile ofile;
		if (!ofile.open(tmpPath))
		{
			fprintf(stderr, "ERROR: cannot open %s for writing\n", tmpPath.c_str());
			return false;
		}
		CShapeStream shapeStream(shape);
		shapeStream.serial(ofile);
		ofile.close();
	}
	std::vector<uint8> memBuf;
	{
		CIFile ifile;
		if (!ifile.open(tmpPath))
		{
			fprintf(stderr, "ERROR: cannot open %s for reading\n", tmpPath.c_str());
			return false;
		}
		memBuf.resize(ifile.getFileSize());
		if (!memBuf.empty())
			ifile.serialBuffer(&memBuf[0], (uint)memBuf.size());
		ifile.close();
	}
	CFile::deleteFile(tmpPath);
	uint8 *buf = memBuf.empty() ? nullptr : &memBuf[0];
	uint32 len = (uint32)memBuf.size();
	{
		std::string className = shape->getClassName();
		uint32 meshBaseVerOff = 4 + 8 + 4 + (uint32)className.size() + 1;
		if ((className == "CMesh" || className == "CMeshMRM" || className == "CMeshMRMSkinned"
		        || className == "CMeshMultiLod")
		    && meshBaseVerOff < len && buf[meshBaseVerOff] == 10)
			buf[meshBaseVerOff] = 9;
	}
	COFile file;
	if (!file.open(outPath))
	{
		fprintf(stderr, "ERROR: cannot open %s for writing\n", outPath.c_str());
		return false;
	}
	file.serialBuffer(buf, len);
	file.close();
	return true;
}

} // namespace SLMWRITER

/* end of file */
