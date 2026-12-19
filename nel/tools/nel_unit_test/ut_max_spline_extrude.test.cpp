/**
 * \file ut_max_spline_extrude.test.cpp
 * \brief The mesh an Extrude modifier makes of a shape (SPLINEMESH::buildExtrudedMesh): the points of each curve at each
 * level, two faces per piece and segment, their edges, material ids, smoothing groups and mapping coordinates, on
 * made-up curves (always run).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/vector.h>

#include <string>
#include <vector>

#include "../3d/pipeline_max_export_common/spline_shape.h"
#include "../3d/pipeline_max_export_common/spline_mesh.h"

using NLMISC::CVector;

namespace {

/// A knot of the given type (0 auto, 1 corner, 2 Bezier, 3 Bezier corner) with its handles on it
SPLINESHAPE::SKnot knot(float x, float y, float z, sint32 type)
{
	SPLINESHAPE::SKnot k;
	k.KType = type;
	k.LType = 0;
	k.Du = 0.f;
	k.Knot = CVector(x, y, z);
	k.InVec = k.Knot;
	k.OutVec = k.Knot;
	k.Flags = 0;
	return k;
}

/// A shape of one curve through the points (z 0), all knots of the given type
SPLINESHAPE::SShape curve(const float (*xy)[2], uint count, bool closed, sint32 type)
{
	SPLINESHAPE::SShape shape;
	shape.Curves.resize(1);
	shape.Curves[0].Closed = closed;
	for (uint i = 0; i < count; ++i)
		shape.Curves[0].Knots.push_back(knot(xy[i][0], xy[i][1], 0.f, type));
	shape.Steps = 0;
	shape.HaveSteps = true;
	return shape;
}

/// A figure eight in XY: its area is negative (it would run clockwise) and its morph cap fails, as for the shoulder rings
const float s_FigureEight[6][2] = { { 0.f, 0.f }, { 1.f, 1.f }, { -1.f, 3.f }, { 0.f, 4.f }, { 2.f, 3.f }, { -1.f, 1.f } };

/// A square in XY, counter-clockwise: its cap is made
const float s_Square[4][2] = { { 0.f, 0.f }, { 1.f, 0.f }, { 1.f, 1.f }, { 0.f, 1.f } };

void expectFace(const SPLINEMESH::SExtrudedFace &f, uint32 a, uint32 b, uint32 c, uint32 edgeVis, const std::string &what)
{
	EXPECT_EQ(a, f.V[0]) << what;
	EXPECT_EQ(b, f.V[1]) << what;
	EXPECT_EQ(c, f.V[2]) << what;
	EXPECT_EQ(edgeVis, f.EdgeVis) << what;
}

} // namespace

// A closed curve whose cap fails, extruded with caps asked for, in two segments: its points as stored at the three levels
// (not reversed, though its XY area is negative), the sides alone, two faces per piece and segment with their visible
// edges and material id 2, the smoothing groups of a curve of corners, and per level a map vertex per point and one
// closing the curve, u the length along the curve over its whole length, v the level over the segments
TEST(CUTMaxSplineExtrude, ACurveWhoseCapFailsIsExtrudedAsStoredWithItsSidesAlone)
{
	const SPLINESHAPE::SShape shape = curve(s_FigureEight, 6, true, 1);
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 0.5f;
	extrusion.Segments = 2;
	extrusion.CapStart = extrusion.CapEnd = true;
	extrusion.GenMatIds = true;
	extrusion.Smooth = true;
	extrusion.Mapping = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << why;

	ASSERT_EQ(18u, mesh.Verts.size());
	for (uint level = 0; level < 3; ++level)
		for (uint v = 0; v < 6; ++v)
			EXPECT_EQ(CVector(s_FigureEight[v][0], s_FigureEight[v][1], 0.25f * level), mesh.Verts[level * 6 + v])
			    << "level " << level << " point " << v;

	ASSERT_EQ(24u, mesh.Faces.size());
	// of a curve of corners, the first piece group 0, then the group changes at every point, between 1 and 2
	const uint32 groups[6] = { 1, 4, 2, 4, 2, 4 };
	for (uint level = 0; level < 2; ++level)
	{
		for (uint k = 0; k < 6; ++k)
		{
			const std::string what = NLMISC::toString("level %u piece %u", level, k);
			const uint32 v1 = level * 6 + k, v2 = level * 6 + (k + 1) % 6;
			const SPLINEMESH::SExtrudedFace &f1 = mesh.Faces[(level * 6 + k) * 2];
			const SPLINEMESH::SExtrudedFace &f2 = mesh.Faces[(level * 6 + k) * 2 + 1];
			expectFace(f1, v1, v2, v2 + 6, 3, what);
			expectFace(f2, v1, v2 + 6, v1 + 6, 6, what);
			EXPECT_EQ(2u, f1.MatId) << what;
			EXPECT_EQ(2u, f2.MatId) << what;
			EXPECT_EQ(groups[k], f1.SmGroup) << what;
			EXPECT_EQ(groups[k], f2.SmGroup) << what;
			// the map faces: 7 map vertices per level, the piece k from k to k + 1
			const uint32 t1 = level * 7 + k;
			EXPECT_EQ(t1, f1.T[0]) << what;
			EXPECT_EQ(t1 + 1, f1.T[1]) << what;
			EXPECT_EQ(t1 + 8, f1.T[2]) << what;
			EXPECT_EQ(t1, f2.T[0]) << what;
			EXPECT_EQ(t1 + 8, f2.T[1]) << what;
			EXPECT_EQ(t1 + 7, f2.T[2]) << what;
		}
	}

	ASSERT_EQ(21u, mesh.MapVerts.size());
	float total = 0.f;
	for (uint i = 0; i < 6; ++i)
		total += (mesh.Verts[(i + 1) % 6] - mesh.Verts[i]).norm();
	float length = 0.f;
	for (uint tp = 0; tp < 7; ++tp)
	{
		if (tp > 0 && tp < 6)
			length += (mesh.Verts[tp] - mesh.Verts[tp - 1]).norm();
		const float u = tp == 6 ? 1.f : length / total;
		for (uint level = 0; level < 3; ++level)
			EXPECT_EQ(CVector(u, 0.5f * level, 0.f), mesh.MapVerts[level * 7 + tp]) << "level " << level << " map vertex " << tp;
	}
}

// Caps on a curve the program caps are not built: the extrusion is refused, with why; without caps it is made, the
// sides of the four pieces, the smoothing groups across the smooth points (the first point smooth: the last piece shares
// group 0 with the first), no material id and no mapping where they are not asked for
TEST(CUTMaxSplineExtrude, CapsTheProgramMakesAreRefusedAndSmoothPointsShareAGroup)
{
	SPLINESHAPE::SShape shape = curve(s_Square, 4, true, 2);
	shape.Curves[0].Knots[1].KType = 1;
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 1.f;
	extrusion.CapEnd = true;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why));
	EXPECT_FALSE(why.empty());

	extrusion.CapEnd = false;
	why.clear();
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << why;
	ASSERT_EQ(8u, mesh.Verts.size());
	ASSERT_EQ(8u, mesh.Faces.size());
	EXPECT_TRUE(mesh.MapVerts.empty());
	// point 1 is a corner: the group changes there; the last piece takes group 0 too, the first point being smooth
	const uint32 groups[4] = { 1, 4, 4, 5 };
	for (uint k = 0; k < 4; ++k)
	{
		EXPECT_EQ(groups[k], mesh.Faces[k * 2].SmGroup) << "piece " << k;
		EXPECT_EQ(groups[k], mesh.Faces[k * 2 + 1].SmGroup) << "piece " << k;
		EXPECT_EQ(0u, mesh.Faces[k * 2].MatId) << "piece " << k;
	}
}

// A negative amount: the first level at the amount, the last at 0; an open curve: one piece fewer than its points and no
// piece from the last point back to the first, its pieces smooth across its smooth points
TEST(CUTMaxSplineExtrude, AnOpenCurveAndANegativeAmount)
{
	const SPLINESHAPE::SShape shape = curve(s_Square, 4, false, 0);
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = -2.f;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << why;
	ASSERT_EQ(8u, mesh.Verts.size());
	for (uint v = 0; v < 4; ++v)
	{
		EXPECT_EQ(CVector(s_Square[v][0], s_Square[v][1], -2.f), mesh.Verts[v]) << "point " << v;
		EXPECT_EQ(CVector(s_Square[v][0], s_Square[v][1], 0.f), mesh.Verts[4 + v]) << "point " << v;
	}
	ASSERT_EQ(6u, mesh.Faces.size());
	const uint32 groups[3] = { 1, 3, 3 };
	for (uint k = 0; k < 3; ++k)
	{
		const std::string what = NLMISC::toString("piece %u", k);
		expectFace(mesh.Faces[k * 2], k, k + 1, k + 5, 3, what);
		expectFace(mesh.Faces[k * 2 + 1], k, k + 5, k + 4, 6, what);
		EXPECT_EQ(groups[k], mesh.Faces[k * 2].SmGroup) << what;
	}
}

/* end of file */
