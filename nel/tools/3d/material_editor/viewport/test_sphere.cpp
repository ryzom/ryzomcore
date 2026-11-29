/**
 * \file test_sphere.cpp
 * \brief A UV sphere built in code: the object the view shows before a model is loaded, and the
 * shape the material samples are drawn on.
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

#include "viewport/test_sphere.h"

#include <nel/misc/common.h>
#include <nel/misc/debug.h>

#include <nel/3d/material.h>
#include <nel/3d/mesh.h>

#include <algorithm>
#include <cmath>

void buildSphereGeometry(float radius, uint slices, uint stacks, SSphereGeometry &geometry)
{
	geometry = SSphereGeometry();
	const uint columns = slices + 1;
	for (uint i = 0; i <= stacks; ++i)
	{
		const float theta = (float)NLMISC::Pi * (float)i / (float)stacks;
		for (uint j = 0; j <= slices; ++j)
		{
			const float phi = 2.f * (float)NLMISC::Pi * (float)j / (float)slices;
			const NLMISC::CVector normal(sinf(theta) * cosf(phi), sinf(theta) * sinf(phi), cosf(theta));
			geometry.Positions.push_back(normal * radius);
			geometry.Normals.push_back(normal);
			geometry.UVs.push_back(NLMISC::CUV((float)j / (float)slices, (float)i / (float)stacks));
		}
	}
	// counter clockwise seen from outside: along a row the angle goes to the right, down the rows
	// the pole angle goes down
	for (uint i = 0; i < stacks; ++i)
	{
		for (uint j = 0; j < slices; ++j)
		{
			const uint32 topLeft = i * columns + j;
			const uint32 topRight = topLeft + 1;
			const uint32 bottomLeft = topLeft + columns;
			const uint32 bottomRight = bottomLeft + 1;
			if (i != 0)
			{
				geometry.Indices.push_back(topLeft);
				geometry.Indices.push_back(bottomLeft);
				geometry.Indices.push_back(topRight);
			}
			if (i != stacks - 1)
			{
				geometry.Indices.push_back(topRight);
				geometry.Indices.push_back(bottomLeft);
				geometry.Indices.push_back(bottomRight);
			}
		}
	}
}

NL3D::CMaterial testObjectMaterial()
{
	NL3D::CMaterial material;
	material.initLighted();
	material.setLighting(true);
	material.setAmbient(NLMISC::CRGBA(160, 160, 166));
	material.setDiffuse(NLMISC::CRGBA(160, 160, 166));
	material.setSpecular(NLMISC::CRGBA(140, 140, 140));
	material.setShininess(40.f);
	return material;
}

NL3D::CMesh *buildSphereMesh(float radius, uint slices, uint stacks, const NL3D::CMaterial &material)
{
	return buildBandedSphereMesh(radius, slices, stacks, std::vector<NL3D::CMaterial>(1, material));
}

NL3D::CMesh *buildBandedSphereMesh(float radius, uint slices, uint stacks, const std::vector<NL3D::CMaterial> &materials)
{
	nlassert(!materials.empty());
	SSphereGeometry geometry;
	buildSphereGeometry(radius, slices, stacks, geometry);

	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	for (uint stage = 0; stage < NL3D::CVertexBuffer::MaxStage; ++stage)
	{
		build.NumCoords[stage] = 2;
		build.UVRouting[stage] = (uint8)stage;
	}
	build.Vertices = geometry.Positions;
	const size_t triangles = geometry.Indices.size() / 3;
	build.Faces.resize(triangles);
	const uint bands = (uint)materials.size();
	for (size_t t = 0; t < triangles; ++t)
	{
		NL3D::CMesh::CFace &face = build.Faces[t];
		// the band of the triangle's centre, from the north pole
		const float z = (geometry.Positions[geometry.Indices[t * 3]].z + geometry.Positions[geometry.Indices[t * 3 + 1]].z
		                    + geometry.Positions[geometry.Indices[t * 3 + 2]].z)
		    / (3.f * radius);
		const float down = acosf(std::max(-1.f, std::min(1.f, z))) / (float)NLMISC::Pi;
		face.MaterialId = (sint32)std::min(bands - 1, (uint)(down * (float)bands));
		face.SmoothGroup = 1;
		for (uint k = 0; k < 3; ++k)
		{
			const uint32 index = geometry.Indices[t * 3 + k];
			face.Corner[k].Vertex = (sint32)index;
			face.Corner[k].Normal = geometry.Normals[index];
			face.Corner[k].Uvws[0] = NLMISC::CUVW(geometry.UVs[index].U, geometry.UVs[index].V, 0.f);
		}
	}

	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials = materials;

	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, build);
	return mesh;
}
