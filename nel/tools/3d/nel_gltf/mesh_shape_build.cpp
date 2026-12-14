/**
 * \file mesh_shape_build.cpp
 * \brief See mesh_shape_build.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>
#include "mesh_shape_build.h"

#include <nel/misc/common.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_geom.h>
#include <nel/3d/meshvp_wind_tree.h>

#include "../nel_scene_props/scene_props.h"

using namespace NL3D;

namespace NLGLTF {

IMeshVertexProgram *nodeVertexProgram(const NLSCENEPROPS::INodePropSource &props, bool materialProgram, std::string *problem)
{
	using namespace NLSCENEPROPS;
	if (problem)
		problem->clear();
	const sint32 program = nodePropInt(props, VertexProgram);
	if (program != 0 && program != 1)
	{
		if (problem)
			*problem = NLMISC::toString("its vertex program (%s) is %d, which is no program: the programs are 0 (none) and 1 (the wind tree), and the "
			                            "reference export stops on another number. Its mesh has no vertex program: set the property to 0 or 1",
			    nodePropDesc(VertexProgram).Key, (int)program);
		return NULL;
	}
	if (program == 0 || materialProgram)
		return NULL;
	static const TNodeProp frequency[CMeshVPWindTree::HrcDepth] = { WindFrequency0, WindFrequency1, WindFrequency2 };
	static const TNodeProp windFactor[CMeshVPWindTree::HrcDepth] = { WindFrequencyWindFactor0, WindFrequencyWindFactor1, WindFrequencyWindFactor2 };
	static const TNodeProp distXY[CMeshVPWindTree::HrcDepth] = { WindDistXY0, WindDistXY1, WindDistXY2 };
	static const TNodeProp distZ[CMeshVPWindTree::HrcDepth] = { WindDistZ0, WindDistZ1, WindDistZ2 };
	static const TNodeProp bias[CMeshVPWindTree::HrcDepth] = { WindBias0, WindBias1, WindBias2 };
	CMeshVPWindTree *windTree = new CMeshVPWindTree;
	windTree->SpecularLighting = nodePropBool(props, WindSpecular);
	// (each tick count goes to a float first, then the quotient and the product are taken in double and rounded to float
	// once, as the 32-bit build of the plugin computes them in its registers)
	const double ticks = 100.0;
	const double frequencyScale = nodePropFloat(props, WindFrequencyScale);
	const double distanceScale = nodePropFloat(props, WindDistanceScale);
	for (uint i = 0; i < CMeshVPWindTree::HrcDepth; ++i)
	{
		windTree->Frequency[i] = (float)((double)(float)nodePropInt(props, frequency[i]) / ticks * frequencyScale);
		windTree->FrequencyWindFactor[i] = (float)((double)(float)nodePropInt(props, windFactor[i]) / ticks * frequencyScale);
		windTree->PowerXY[i] = (float)((double)(float)nodePropInt(props, distXY[i]) / ticks * distanceScale);
		windTree->PowerZ[i] = (float)((double)(float)nodePropInt(props, distZ[i]) / ticks * distanceScale);
		windTree->Bias[i] = (float)((double)(float)nodePropInt(props, bias[i]) / ticks * 4.0 - 2.0);
	}
	return windTree;
}

std::string mrmParametersProblem(const CMRMParameters &params)
{
	if (!(params.DistanceFinest >= 0) || !(params.DistanceMiddle > params.DistanceFinest) || !(params.DistanceCoarsest > params.DistanceMiddle))
		return NLMISC::toString("the distances of its MRM are not in order (finest %g, middle %g, coarsest %g): the finest is 0 or more, the "
		                        "middle is above the finest and the coarsest is above the middle",
		    params.DistanceFinest, params.DistanceMiddle, params.DistanceCoarsest);
	// (a negative number of the file reads as a very large one here)
	if ((sint32)params.NLods < 1 || (sint32)params.Divisor < 1)
		return NLMISC::toString("the steps count (%d) and the divisor (%d) of its MRM are 1 or more", (sint32)params.NLods, (sint32)params.Divisor);
	return std::string();
}

IMeshGeom *buildMeshGeom(CMesh::CMeshBuild &mb, uint numMaxMaterial,
                         bool wantMrm, const CMRMParameters &params)
{
	if (wantMrm)
	{
		std::vector<CMesh::CMeshBuild *> bsList; // morph targets: never on multilod slots
		CMeshMRMGeom *g = new CMeshMRMGeom;
		g->build(mb, bsList, numMaxMaterial, params);
		return g;
	}
	CMeshGeom *g = new CMeshGeom;
	g->build(mb, numMaxMaterial);
	return g;
}

uint8 lodSlotOpacityFlags(const std::vector<CMaterial> &materials, uint first, uint count)
{
	uint8 flags = 0;
	for (uint i = first; i < first + count && i < materials.size(); ++i)
		flags |= materials[i].getBlend() ? (uint8)CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsTransparent
		                                 : (uint8)CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
	return flags;
}

CMeshBase *buildMeshShape(CMeshBase::CMeshBaseBuild &bbm,
                          CMesh::CMeshBuild &mb,
                          std::vector<CMesh::CMeshBuild *> &bsList,
                          bool wantMrm, const CMRMParameters &params,
                          std::vector<sint> &materialRemap,
                          std::string *skipReason)
{
	// LOD_MRM alone selects the MRM branch, matching the reference plugin
	// (export_mesh.cpp:360): a skinned node without it exports as a plain CMesh carrying
	// SkinWeights (ca_spaceship2/ship_tank_karavan in the reference corpus).
	if (wantMrm)
	{
		if (CMeshMRMSkinned::isCompatible(mb) && bsList.empty())
		{
			CMeshMRMSkinned *meshMRMSkinned = new CMeshMRMSkinned;
			meshMRMSkinned->build(bbm, mb, params);
			// CMeshMRMSkinned::isCompatible gates the INPUT vertex count, but MRM construction
			// can grow the vertex count at smoothing-group/material/bone boundaries past
			// NL3D_MESH_SKIN_MANAGER_MAXVERTICES=5000 (the skin-manager's fixed shared VB
			// size). CMeshMRMSkinnedGeom::compileRunTime logs the failure and clears
			// _RuntimeCompiled when that happens.
			if (!meshMRMSkinned->isRuntimeCompiled())
			{
				delete meshMRMSkinned;
				if (skipReason) *skipReason = "skinned-maxverts";
				return nullptr;
			}
			meshMRMSkinned->optimizeMaterialUsage(materialRemap);
			return meshMRMSkinned;
		}
		CMeshMRM *meshMRM = new CMeshMRM;
		meshMRM->build(bbm, mb, bsList, params);
		meshMRM->optimizeMaterialUsage(materialRemap);
		return meshMRM;
	}
	CMesh *m = new CMesh;
	m->build(bbm, mb);
	m->optimizeMaterialUsage(materialRemap);
	return m;
}

} /* namespace NLGLTF */

/* end of file */
