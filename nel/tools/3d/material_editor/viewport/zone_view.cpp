/**
 * \file zone_view.cpp
 * \brief The zones of a scene in the view: the zone CLandscape draws, and a mesh of its patches for picking.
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

#include "zone_view.h"

#include <nel/3d/mesh.h>

void buildViewZone(const std::vector<NL3D::CPatchInfo> &patches, sint32 exportId, uint16 viewId, NL3D::CZone &zone)
{
	std::vector<NL3D::CPatchInfo> bound = patches;
	for (NL3D::CPatchInfo &patch : bound)
	{
		for (uint e = 0; e < 4; ++e)
		{
			if (patch.BindEdges[e].ZoneId == exportId)
				patch.BindEdges[e].ZoneId = viewId;
		}
	}
	zone.build(viewId, bound, std::vector<NL3D::CBorderVertex>());
}

NLMISC::CSmartPtr<NL3D::IShape> buildZoneMesh(const std::vector<NL3D::CPatchInfo> &patches, const NL3D::CMaterial &material)
{
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	for (uint stage = 0; stage < NL3D::CVertexBuffer::MaxStage; ++stage)
	{
		build.NumCoords[stage] = 2;
		build.UVRouting[stage] = (uint8)stage;
	}
	for (const NL3D::CPatchInfo &patch : patches)
	{
		const uint orderS = std::max<uint>(patch.OrderS, 1);
		const uint orderT = std::max<uint>(patch.OrderT, 1);
		const sint32 first = (sint32)build.Vertices.size();
		std::vector<NLMISC::CVector> normals;
		// the Bezier normal follows the order of the patch's corners: the ground faces up
		const float facing = patch.Patch.evalNormal(0.5f, 0.5f).z < 0.f ? -1.f : 1.f;
		for (uint t = 0; t <= orderT; ++t)
		{
			for (uint s = 0; s <= orderS; ++s)
			{
				const float ps = (float)s / (float)orderS;
				const float pt = (float)t / (float)orderT;
				build.Vertices.push_back(patch.Patch.eval(ps, pt));
				normals.push_back(patch.Patch.evalNormal(ps, pt) * facing);
			}
		}
		const uint row = orderS + 1;
		for (uint t = 0; t < orderT; ++t)
		{
			for (uint s = 0; s < orderS; ++s)
			{
				// a patch is counter-clockwise from its first corner (s, t) = (0, 0), (0, 1), (1, 1), (1, 0)
				const uint corners[4] = { t * row + s, (t + 1) * row + s, (t + 1) * row + s + 1, t * row + s + 1 };
				const uint triangles[2][3] = { { corners[0], corners[1], corners[2] }, { corners[0], corners[2], corners[3] } };
				for (const uint(&triangle)[3] : triangles)
				{
					NL3D::CMesh::CFace face;
					face.MaterialId = 0;
					face.SmoothGroup = 1;
					for (uint k = 0; k < 3; ++k)
					{
						const uint index = triangle[k];
						face.Corner[k].Vertex = first + (sint32)index;
						face.Corner[k].Normal = normals[index];
						face.Corner[k].Uvws[0] = NLMISC::CUVW((float)(index % row) / (float)orderS, (float)(index / row) / (float)orderT, 0.f);
					}
					build.Faces.push_back(face);
				}
			}
		}
	}
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.push_back(material);
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, build);
	return NLMISC::CSmartPtr<NL3D::IShape>(mesh);
}
