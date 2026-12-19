/**
 * \file ut_max_spline_extrude.test.cpp
 * \brief The mesh an Extrude modifier makes of a shape (SPLINEMESH::buildExtrudedMesh): the points of each curve at each
 * level, two faces per piece and segment, their edges, material ids, smoothing groups and mapping coordinates, on
 * made-up curves (always run). And the two shoulder rings of the male body interface file of the graphics folder, curves
 * the modelling program extrudes and an Edit Mesh above caps by hand, evaluated through their stacks
 * (MESHEVAL::evalNodeMesh): the graphics folder (NEL_GRAPHICS_DIR), skipped without it.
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
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/vector.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/pipeline_max/builtin/derived_object.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/spline_shape.h"
#include "../3d/pipeline_max_export_common/spline_mesh.h"
#include "../3d/pipeline_max_export_shape/mesh_eval.h"

using NLMISC::CVector;
using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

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

/// The bits of a float, and the float of the given bits
uint32 floatBits(float f)
{
	uint32 bits;
	memcpy(&bits, &f, 4);
	return bits;
}
float bitsFloat(uint32 bits)
{
	float f;
	memcpy(&f, &bits, 4);
	return f;
}

/// A knot of the given type from the bits of its point, its in handle and its out handle (x, y and z of each), as the
/// reference's listings give them
SPLINESHAPE::SKnot knotOfBits(const uint32 (&bits)[9], sint32 type)
{
	SPLINESHAPE::SKnot k = knot(0.f, 0.f, 0.f, type);
	k.Knot = CVector(bitsFloat(bits[0]), bitsFloat(bits[1]), bitsFloat(bits[2]));
	k.InVec = CVector(bitsFloat(bits[3]), bitsFloat(bits[4]), bitsFloat(bits[5]));
	k.OutVec = CVector(bitsFloat(bits[6]), bitsFloat(bits[7]), bitsFloat(bits[8]));
	return k;
}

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

	// the u of the seven map vertices of a level, bit for bit as the reference's figure eight lists them (the lengths of
	// the pieces taken in double precision and added in single precision)
	ASSERT_EQ(21u, mesh.MapVerts.size());
	const uint32 uBits[7] = { 0x00000000, 0x3de04cad, 0x3ea83982, 0x3ee04cad, 0x3f1c7b18, 0x3f63f66b, 0x3f800000 };
	for (uint tp = 0; tp < 7; ++tp)
	{
		for (uint level = 0; level < 3; ++level)
		{
			const CVector &t = mesh.MapVerts[level * 7 + tp];
			EXPECT_EQ(NLMISC::toString("%08x", uBits[tp]), NLMISC::toString("%08x", floatBits(t.x))) << "level " << level << " map vertex " << tp;
			EXPECT_EQ(0.5f * level, t.y) << "level " << level << " map vertex " << tp;
			EXPECT_EQ(0.f, t.z) << "level " << level << " map vertex " << tp;
		}
	}
}

namespace {

/// The reference's square of Bezier knots with their handles on them, the second knot a corner (curve segments, no steps)
SPLINESHAPE::SShape bezierSquare()
{
	const uint32 knots[4][9] = {
		{ 0x00000000, 0x00000000, 0, 0x00000000, 0x00000000, 0, 0x00000000, 0x00000000, 0 },
		{ 0x3f800000, 0x00000000, 0, 0x3f000000, 0x00000000, 0, 0x3f800000, 0x3f000000, 0 },
		{ 0x3f800000, 0x3f800000, 0, 0x3f800000, 0x3f800000, 0, 0x3f800000, 0x3f800000, 0 },
		{ 0x00000000, 0x3f800000, 0, 0x00000000, 0x3f800000, 0, 0x00000000, 0x3f800000, 0 }
	};
	SPLINESHAPE::SShape shape = curve(s_Square, 0, true, 0);
	for (uint k = 0; k < 4; ++k)
		shape.Curves[0].Knots.push_back(knotOfBits(knots[k], k == 1 ? 1 : 2));
	return shape;
}

} // namespace

// Caps on a curve the program caps are not built: the extrusion is refused, with why (the reference's square with its end
// cap has two cap triangles); without caps it is made, the sides of the four pieces, no material id and no mapping where
// they are not asked for, and the smoothing groups of the reference's square without caps, 1, 4, 2, 4: a Bezier knot with
// its handles on it is a corner, the group changes at every knot
TEST(CUTMaxSplineExtrude, CapsTheProgramMakesAreRefusedAndKnotsWithTheirHandlesOnThemAreCorners)
{
	const SPLINESHAPE::SShape shape = bezierSquare();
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
	for (uint v = 0; v < 4; ++v)
	{
		EXPECT_EQ(CVector(s_Square[v][0], s_Square[v][1], 0.f), mesh.Verts[v]) << "point " << v;
		EXPECT_EQ(CVector(s_Square[v][0], s_Square[v][1], 1.f), mesh.Verts[4 + v]) << "point " << v;
	}
	ASSERT_EQ(8u, mesh.Faces.size());
	EXPECT_TRUE(mesh.MapVerts.empty());
	const uint32 groups[4] = { 1, 4, 2, 4 };
	for (uint k = 0; k < 4; ++k)
	{
		const std::string what = NLMISC::toString("piece %u", k);
		expectFace(mesh.Faces[k * 2], k, (k + 1) % 4, (k + 1) % 4 + 4, 3, what);
		expectFace(mesh.Faces[k * 2 + 1], k, (k + 1) % 4 + 4, k + 4, 6, what);
		EXPECT_EQ(groups[k], mesh.Faces[k * 2].SmGroup) << what;
		EXPECT_EQ(groups[k], mesh.Faces[k * 2 + 1].SmGroup) << what;
		EXPECT_EQ(0u, mesh.Faces[k * 2].MatId) << what;
	}
}

// A Bezier knot of a closed curve with one handle on it and the other off it: whether the sides are smooth across it is
// not known, so with smoothing asked for the extrusion is refused, with why; without smoothing it is made
TEST(CUTMaxSplineExtrude, AKnotWithOneHandleOnItIsRefusedWhereSmoothingIsAsked)
{
	SPLINESHAPE::SShape shape = bezierSquare();
	shape.Curves[0].Knots[2].OutVec = CVector(0.5f, 1.f, 0.f);
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 1.f;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why));
	EXPECT_FALSE(why.empty());

	extrusion.Smooth = false;
	why.clear();
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << why;
	ASSERT_EQ(8u, mesh.Faces.size());
	for (uint f = 0; f < 8; ++f)
		EXPECT_EQ(0u, mesh.Faces[f].SmGroup) << "face " << f;
}

// A negative amount: the first level at the amount, the last at 0; an open curve: one piece fewer than its points and no
// piece from the last point back to the first, its pieces smooth across its smooth points, and its last piece without the
// group of the first. The reference's open square of smooth knots (curve segments, no steps, amount -2): the knots and
// their handles as listed there, groups 1, 3, 2
TEST(CUTMaxSplineExtrude, AnOpenCurveAndANegativeAmount)
{
	const uint32 knots[4][9] = {
		{ 0x00000000, 0x00000000, 0, 0x00000000, 0x00000000, 0, 0x3f000000, 0xbe2aaaab, 0 },
		{ 0x3f800000, 0x00000000, 0, 0x3f555555, 0xbe2aaaab, 0, 0x3f955555, 0x3e2aaaab, 0 },
		{ 0x3f800000, 0x3f800000, 0, 0x3f955555, 0x3f555555, 0, 0x3f555555, 0x3f955555, 0 },
		{ 0x00000000, 0x3f800000, 0, 0x3f000000, 0x3f955555, 0, 0x00000000, 0x3f800000, 0 }
	};
	SPLINESHAPE::SShape shape = curve(s_Square, 0, false, 0);
	for (uint k = 0; k < 4; ++k)
		shape.Curves[0].Knots.push_back(knotOfBits(knots[k], 0));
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
	const uint32 groups[3] = { 1, 3, 2 };
	for (uint k = 0; k < 3; ++k)
	{
		const std::string what = NLMISC::toString("piece %u", k);
		expectFace(mesh.Faces[k * 2], k, k + 1, k + 5, 3, what);
		expectFace(mesh.Faces[k * 2 + 1], k, k + 5, k + 4, 6, what);
		EXPECT_EQ(groups[k], mesh.Faces[k * 2].SmGroup) << what;
		EXPECT_EQ(groups[k], mesh.Faces[k * 2 + 1].SmGroup) << what;
		EXPECT_EQ(0u, mesh.Faces[k * 2].MatId) << what;
	}
}

namespace {

/// The reference's pentagon of corner knots and line segments, counter-clockwise or clockwise (the same first knot, the
/// others in the reverse order), in the ground plane (x, y, 0), in a vertical plane (x, 0, y) or in that plane 1 % off the
/// vertical (x, 0.01 y, y, those y as the bits listed there)
SPLINESHAPE::SShape pentagon(char plane, bool ccw)
{
	const float pent[5][2] = { { 0.f, 0.f }, { 2.f, 0.f }, { 2.5f, 1.5f }, { 1.f, 2.5f }, { -0.5f, 1.2f } };
	const uint32 tiltedY[5] = { 0x00000000, 0x00000000, 0x3c75c28f, 0x3ccccccc, 0x3c449ba6 };
	SPLINESHAPE::SShape shape = curve(s_Square, 0, true, 1);
	for (uint i = 0; i < 5; ++i)
	{
		const uint k = ccw || !i ? i : 5 - i;
		const float a = pent[k][0], b = pent[k][1];
		SPLINESHAPE::SKnot kn = plane == 'g' ? knot(a, b, 0.f, 1) : plane == 'v' ? knot(a, 0.f, b, 1)
		                                                                         : knot(a, bitsFloat(tiltedY[k]), b, 1);
		kn.LType = 1;
		shape.Curves[0].Knots.push_back(kn);
	}
	return shape;
}

/// Extruded by 1 in one segment, caps off, material ids and smoothing on: the knots each level holds in order (the
/// first level at 0, the second at 1), two faces per piece in the laid order, material id 2, the groups of a curve of
/// corners
void expectExtrudedInOrder(const SPLINESHAPE::SShape &shape, const uint (&order)[5], const std::string &what)
{
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 1.f;
	extrusion.GenMatIds = true;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << what << ": " << why;
	ASSERT_EQ(10u, mesh.Verts.size()) << what;
	for (uint v = 0; v < 5; ++v)
	{
		const CVector &k = shape.Curves[0].Knots[order[v]].Knot;
		EXPECT_EQ(k, mesh.Verts[v]) << what << " vertex " << v;
		EXPECT_EQ(CVector(k.x, k.y, k.z + 1.f), mesh.Verts[5 + v]) << what << " vertex " << 5 + v;
	}
	ASSERT_EQ(10u, mesh.Faces.size()) << what;
	const uint32 groups[5] = { 1, 4, 2, 4, 2 };
	for (uint k = 0; k < 5; ++k)
	{
		const std::string piece = NLMISC::toString("%s piece %u", what.c_str(), k);
		expectFace(mesh.Faces[k * 2], k, (k + 1) % 5, (k + 1) % 5 + 5, 3, piece);
		expectFace(mesh.Faces[k * 2 + 1], k, (k + 1) % 5 + 5, k + 5, 6, piece);
		EXPECT_EQ(groups[k], mesh.Faces[k * 2].SmGroup) << piece;
		EXPECT_EQ(groups[k], mesh.Faces[k * 2 + 1].SmGroup) << piece;
		EXPECT_EQ(2u, mesh.Faces[k * 2].MatId) << piece;
	}
}

} // namespace

// The direction a closed curve is laid in, from the turn of its projection on XY, as the reference's pentagons show it: in
// the ground plane, clockwise, reversed as a whole (its vertices the knots 5 4 3 2 1), counter-clockwise as stored; in a
// vertical plane, on a line in XY, as stored whichever way it turns; 1 % off the vertical, clockwise, reversed (that case
// is listed with caps, which do not change the sides). The figure eight, as stored, is the first test.
TEST(CUTMaxSplineExtrude, AClosedCurveIsReversedWhereItTurnsClockwiseInXY)
{
	const uint stored[5] = { 0, 1, 2, 3, 4 };
	const uint reversed[5] = { 4, 3, 2, 1, 0 };
	expectExtrudedInOrder(pentagon('g', true), stored, "ground, counter-clockwise");
	expectExtrudedInOrder(pentagon('g', false), reversed, "ground, clockwise");
	expectExtrudedInOrder(pentagon('v', true), stored, "vertical, counter-clockwise");
	expectExtrudedInOrder(pentagon('v', false), stored, "vertical, clockwise");
	expectExtrudedInOrder(pentagon('t', false), reversed, "tilted, clockwise");
}

// A curve whose projection on XY crosses itself and turns as much one way as the other keeps its order whatever the sign
// of its area, as the figure eight and the two shoulder rings: here a crossed quad of a negative area, which ear cutting in
// XY would cap. A curve whose projection touches itself without crossing, or lies on a line only up to rounding (a
// pentagon in a vertical plane turned about z), is refused, with why, which says which of the two: the direction is not
// known there.
TEST(CUTMaxSplineExtrude, ACurveThatCrossesItselfInXYKeepsItsOrder)
{
	const float crossed[4][2] = { { 0.f, 0.f }, { 0.f, 2.f }, { 1.f, 0.f }, { 1.f, 1.f } };
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 1.f;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	std::string why;
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(curve(crossed, 4, true, 1), 0, true, false, extrusion, mesh, why)) << why;
	ASSERT_EQ(8u, mesh.Verts.size());
	for (uint v = 0; v < 4; ++v)
		EXPECT_EQ(CVector(crossed[v][0], crossed[v][1], 0.f), mesh.Verts[v]) << "vertex " << v;

	const float touching[4][2] = { { 0.f, 0.f }, { 2.f, 0.f }, { 2.f, 2.f }, { 1.f, 0.f } };
	why.clear();
	EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(curve(touching, 4, true, 1), 0, true, false, extrusion, mesh, why));
	EXPECT_NE(std::string::npos, why.find("touches itself without crossing")) << why;
	EXPECT_EQ(std::string::npos, why.find("rounding")) << why;

	SPLINESHAPE::SShape turned = pentagon('v', true);
	for (uint k = 0; k < 5; ++k)
	{
		CVector &p = turned.Curves[0].Knots[k].Knot;
		p = CVector(p.x * 0.6f, p.x * 0.8f, p.z);
	}
	why.clear();
	EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(turned, 0, true, false, extrusion, mesh, why));
	EXPECT_NE(std::string::npos, why.find("on a line only up to the rounding")) << why;
	EXPECT_EQ(std::string::npos, why.find("touches")) << why;
}

// Caps asked for: the program caps the reference's pentagons, in the ground plane, in a vertical plane (whose projection
// on XY lies on a line) and 1 % off the vertical, both ways: caps are not built here, so the extrusion is refused, with
// why. Its cap fails on a curve that crosses itself in XY (the figure eight, the first test, and the shoulder rings): the
// sides alone, here of the crossed quad, which ear cutting in XY would cap. Beside another curve, whether such a curve is
// capped is not known: refused.
TEST(CUTMaxSplineExtrude, CapsAreRefusedWhereTheProgramCapsAndLeftOutWhereTheCurveCrossesItself)
{
	SPLINEMESH::SExtrusion extrusion;
	extrusion.Amount = 1.f;
	extrusion.CapStart = extrusion.CapEnd = true;
	extrusion.GenMatIds = true;
	extrusion.Smooth = true;
	SPLINEMESH::SExtrudedMesh mesh;
	const char planes[3] = { 'g', 'v', 't' };
	for (uint p = 0; p < 3; ++p)
	{
		for (uint ccw = 0; ccw < 2; ++ccw)
		{
			std::string why;
			EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(pentagon(planes[p], ccw != 0), 0, true, false, extrusion, mesh, why))
			    << "plane " << planes[p] << (ccw ? " counter-clockwise" : " clockwise");
			EXPECT_FALSE(why.empty()) << "plane " << planes[p] << (ccw ? " counter-clockwise" : " clockwise");
		}
	}

	const float crossed[4][2] = { { 0.f, 0.f }, { 0.f, 2.f }, { 1.f, 0.f }, { 1.f, 1.f } };
	SPLINESHAPE::SShape shape = curve(crossed, 4, true, 1);
	std::string why;
	ASSERT_TRUE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why)) << why;
	ASSERT_EQ(8u, mesh.Verts.size());
	for (uint v = 0; v < 4; ++v)
		EXPECT_EQ(CVector(crossed[v][0], crossed[v][1], 0.f), mesh.Verts[v]) << "vertex " << v;
	ASSERT_EQ(8u, mesh.Faces.size());

	const SPLINESHAPE::SShape open = curve(s_Square, 4, false, 1);
	shape.Curves.push_back(open.Curves[0]);
	why.clear();
	EXPECT_FALSE(SPLINEMESH::buildExtrudedMesh(shape, 0, true, false, extrusion, mesh, why));
	EXPECT_FALSE(why.empty());
}

namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

/// The node of the loaded file by its name, NULL where it has none
CNodeImpl *nodeNamed(PMAXLOAD::SLoadedMax *lm, const std::string &name)
{
	CSceneClassContainer *ssc = lm->Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == name)
			return n;
	}
	return nullptr;
}

/// The curves of the shape at the bottom of the node's modifiers, false where it is not a decoded shape
bool shapeOf(CNodeImpl *node, SPLINESHAPE::SShape &shape)
{
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node->getReference(1));
	while (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
		obj = derived->baseObject();
	return obj && SPLINESHAPE::decodeShapeObject(obj, shape);
}

} // namespace

// The shoulder rings of the male body interface file: a closed curve of ten knots in a vertical plane (its cap in XY
// fails), extruded with caps asked for, and an Edit Mesh recorded on the 20 vertices and 20 faces of the extrusion that
// deletes the upper ten vertices and twelve faces and moves corners of the other eight onto the lower ring. The stack
// gives a disc of the ten knots as stored, whose border is the ring the interface weld takes; evaluated without the
// Extrude, the node has no mesh and the file no shoulder ring.
TEST(CUTMaxSplineExtrude, TheShoulderRingsOfTheMaleBodyInterfaceFileAreDiscsOfTheirKnots)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string file = "stuff/generique/agents/actors/gabarit+interface/ge_hom_interfaces_pantabottes.max";
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(graphicsFolder() + file);
	ASSERT_TRUE(lm && lm->Scene) << file << " does not load";
	// the faces each Edit Mesh leaves: the first face (v1, v2, v4) of each of the first eight pieces, corners moved onto the
	// ring (the two shoulders are triangulated otherwise)
	const uint32 faces[2][8][3] = {
		{ { 0, 1, 8 }, { 1, 2, 7 }, { 2, 3, 7 }, { 3, 4, 6 }, { 4, 5, 6 }, { 3, 6, 7 }, { 1, 7, 8 }, { 0, 8, 9 } },
		{ { 0, 1, 9 }, { 1, 2, 9 }, { 7, 3, 6 }, { 3, 4, 6 }, { 4, 5, 6 }, { 2, 3, 7 }, { 2, 7, 8 }, { 2, 8, 9 } }
	};
	const char *names[2] = { "Shape02", "Shape03" };
	for (uint s = 0; s < 2; ++s)
	{
		CNodeImpl *node = nodeNamed(lm, names[s]);
		ASSERT_TRUE(node) << file << " has no node " << names[s];
		SPLINESHAPE::SShape shape;
		ASSERT_TRUE(shapeOf(node, shape)) << names[s];
		ASSERT_EQ(1u, shape.Curves.size()) << names[s];
		ASSERT_EQ(10u, shape.Curves[0].Knots.size()) << names[s];

		MESHEVAL::SEvalMesh mesh;
		ASSERT_TRUE(MESHEVAL::evalNodeMesh(*node, mesh)) << names[s];
		ASSERT_EQ(10u, mesh.Verts.size()) << names[s];
		for (uint v = 0; v < 10; ++v)
		{
			const CVector &k = shape.Curves[0].Knots[v].Knot;
			EXPECT_EQ(k.x, mesh.Verts[v].x) << names[s] << " vertex " << v;
			EXPECT_EQ(k.y, mesh.Verts[v].y) << names[s] << " vertex " << v;
			EXPECT_EQ(k.z, mesh.Verts[v].z) << names[s] << " vertex " << v;
		}
		ASSERT_EQ(8u, mesh.Faces.size()) << names[s];
		for (uint f = 0; f < 8; ++f)
			for (uint c = 0; c < 3; ++c)
				EXPECT_EQ(faces[s][f][c], mesh.Faces[f].V[c]) << names[s] << " face " << f << " corner " << c;
	}
}

/* end of file */
