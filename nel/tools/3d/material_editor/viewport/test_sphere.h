/**
 * \file test_sphere.h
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

#ifndef NL_MATERIAL_EDITOR_TEST_SPHERE_H
#define NL_MATERIAL_EDITOR_TEST_SPHERE_H

#include <nel/misc/types_nl.h>
#include <nel/misc/uv.h>
#include <nel/misc/vector.h>

#include <vector>

namespace NL3D {
class CMaterial;
class CMesh;
}

/// The vertices and triangles of a UV sphere around the origin, Z up. U runs once around, V from the
/// north pole (0) to the south pole (1); the seam and the poles have their own vertices.
struct SSphereGeometry
{
	std::vector<NLMISC::CVector> Positions;
	std::vector<NLMISC::CVector> Normals;
	std::vector<NLMISC::CUV> UVs;
	/// Three indices per triangle, counter clockwise seen from outside.
	std::vector<uint32> Indices;
};

void buildSphereGeometry(float radius, uint slices, uint stacks, SSphereGeometry &geometry);

/// The default material of the test object: lit, light grey, with a highlight.
NL3D::CMaterial testObjectMaterial();

/// A mesh of the sphere with one material; the caller owns it (or hands it to the viewport).
NL3D::CMesh *buildSphereMesh(float radius, uint slices, uint stacks, const NL3D::CMaterial &material);

/// A mesh of the sphere in bands from the north pole down, one band and material index per
/// material: the upper half material 0 and the lower half material 1 for two materials.
NL3D::CMesh *buildBandedSphereMesh(float radius, uint slices, uint stacks, const std::vector<NL3D::CMaterial> &materials);

#endif // NL_MATERIAL_EDITOR_TEST_SPHERE_H
