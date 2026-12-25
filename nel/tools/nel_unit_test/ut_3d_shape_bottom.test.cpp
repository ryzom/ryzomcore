// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include <nel/misc/matrix.h>
#include <nel/misc/triangle.h>
#include <nel/misc/vector.h>
#include <nel/3d/shape_bottom.h>

using NL3D::CShapeBottom;
using NL3D::CShapeBottomGround;
using NLMISC::CMatrix;
using NLMISC::CTriangle;
using NLMISC::CVector;

namespace {

const float Margin = 0.01f;

// A trunk: a tube round a vertical line, closed at the top, open at the bottom or closed there by a tip.
// The height of each vertex of the bottom ring is given by bottomZ and, for every other vertex, bottomZ + wave.
void addTrunk(std::vector<CTriangle> &tris, float cx, float cy, float radius, float bottomZ, float topZ, uint sides, float wave = 0.f, bool tip = false, float tipZ = 0.f)
{
	std::vector<CVector> bottom(sides), top(sides);
	for (uint i = 0; i < sides; ++i)
	{
		const float angle = 2.f * (float)NLMISC::Pi * (float)i / (float)sides;
		const float x = cx + radius * cosf(angle);
		const float y = cy + radius * sinf(angle);
		bottom[i] = CVector(x, y, bottomZ + ((i & 1) ? wave : 0.f));
		top[i] = CVector(x, y, topZ);
	}
	const CVector topCentre(cx, cy, topZ);
	const CVector tipPoint(cx, cy, tipZ);
	for (uint i = 0; i < sides; ++i)
	{
		const uint next = (i + 1) % sides;
		tris.push_back(CTriangle(bottom[i], bottom[next], top[next]));
		tris.push_back(CTriangle(top[next], top[i], bottom[i]));
		tris.push_back(CTriangle(top[i], top[next], topCentre));
		if (tip)
			tris.push_back(CTriangle(bottom[next], bottom[i], tipPoint));
	}
}

// A quad seen from above, its corners given counter clockwise
void addQuad(std::vector<CTriangle> &tris, const CVector &a, const CVector &b, const CVector &c, const CVector &d)
{
	tris.push_back(CTriangle(a, b, c));
	tris.push_back(CTriangle(c, d, a));
}

// Ground from x0 to x1, 40 wide, at the heights z0 and z1
void addGround(std::vector<CTriangle> &tris, float x0, float x1, float z0, float z1)
{
	addQuad(tris, CVector(x0, -20.f, z0), CVector(x1, -20.f, z1), CVector(x1, 20.f, z1), CVector(x0, 20.f, z0));
}

// A ring of points round the origin
std::vector<CVector> makeRing(float radius, float z, uint count = 16)
{
	std::vector<CVector> points(count);
	for (uint i = 0; i < count; ++i)
	{
		const float angle = 2.f * (float)NLMISC::Pi * (float)i / (float)count;
		points[i] = CVector(radius * cosf(angle), radius * sinf(angle), z);
	}
	return points;
}

std::vector<CVector> moved(const std::vector<CVector> &points, const CVector &move)
{
	std::vector<CVector> result(points.size());
	for (uint i = 0; i < points.size(); ++i)
		result[i] = points[i] + move;
	return result;
}

} // anonymous namespace

// ***************************************************************************
// The bottom of a shape
// ***************************************************************************

TEST(CUT3DShapeBottom, TheCutOfATrunkUnderTheOriginIsItsRing)
{
	std::vector<CTriangle> tris;
	addTrunk(tris, 0.f, 0.f, 0.5f, -1.f, 5.f, 8);
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_EQ(bottom.Vertices.size(), 8u);
	EXPECT_EQ(bottom.Edges.size(), 8u);
	EXPECT_EQ(bottom.NumRings, 1u);
	EXPECT_FLOAT_EQ(bottom.MinZ, -1.f);
	EXPECT_FLOAT_EQ(bottom.MaxZ, 5.f);
	EXPECT_NEAR(bottom.Radius, 0.5f, 1e-5f);
	for (uint i = 0; i < bottom.Vertices.size(); ++i)
		EXPECT_FLOAT_EQ(bottom.Vertices[i].z, -1.f);
}

TEST(CUT3DShapeBottom, TheWavyEdgeOfRootsUnderTheOriginIsWholeInTheBottom)
{
	// The lowest vertices are 3 under the origin, every other vertex of the edge only 1
	std::vector<CTriangle> tris;
	addTrunk(tris, 0.f, 0.f, 4.f, -3.f, 30.f, 12, 2.f);
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_EQ(bottom.Vertices.size(), 12u);
	EXPECT_EQ(bottom.NumRings, 1u);
	EXPECT_FLOAT_EQ(bottom.MinZ, -3.f);
}

TEST(CUT3DShapeBottom, EachTrunkHasItsCut)
{
	std::vector<CTriangle> tris;
	addTrunk(tris, 0.f, 0.f, 0.15f, -0.345f, 14.f, 6);
	addTrunk(tris, 0.6f, 0.f, 0.15f, -0.334f, 14.f, 6);
	addTrunk(tris, 0.f, 0.6f, 0.15f, -0.321f, 14.f, 6);
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_EQ(bottom.Vertices.size(), 18u);
	EXPECT_EQ(bottom.NumRings, 3u);
}

TEST(CUT3DShapeBottom, TheOutlineOfALeafIsNotACut)
{
	// A card that stands in the ground: its outline is an open edge ring, and it rises above the origin
	std::vector<CTriangle> tris;
	addQuad(tris, CVector(-1.f, 0.f, -0.5f), CVector(1.f, 0.f, -0.5f), CVector(1.f, 0.f, 3.f), CVector(-1.f, 0.f, 3.f));
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_EQ(bottom.NumRings, 0u);
	ASSERT_EQ(bottom.Vertices.size(), 2u);
	EXPECT_FLOAT_EQ(bottom.Vertices[0].z, -0.5f);
	EXPECT_FLOAT_EQ(bottom.Vertices[1].z, -0.5f);
	EXPECT_EQ(bottom.Edges.size(), 1u);
}

TEST(CUT3DShapeBottom, AClosedEndIsItsLowestVertices)
{
	std::vector<CTriangle> tris;
	addTrunk(tris, 0.f, 0.f, 1.f, -2.f, 20.f, 8, 0.f, true, -6.f);
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_EQ(bottom.NumRings, 0u);
	ASSERT_EQ(bottom.Vertices.size(), 1u);
	EXPECT_FLOAT_EQ(bottom.Vertices[0].z, -6.f);
	EXPECT_TRUE(bottom.Edges.empty());
}

TEST(CUT3DShapeBottom, AMeshOverTheOriginHasNoBottom)
{
	std::vector<CTriangle> tris;
	addTrunk(tris, 0.f, 0.f, 0.5f, 1.f, 3.f, 8);
	CShapeBottom bottom;
	bottom.addTriangles(tris);
	EXPECT_TRUE(bottom.Vertices.empty());
	EXPECT_EQ(bottom.NumRings, 0u);
}

TEST(CUT3DShapeBottom, TheBottomsOfSeveralMeshesAddUp)
{
	// Two lods of a tree: the second has fewer sides and a cut a little higher
	std::vector<CTriangle> lod0, lod1;
	addTrunk(lod0, 0.f, 0.f, 0.5f, -1.f, 5.f, 8);
	addTrunk(lod1, 0.f, 0.f, 0.5f, -0.8f, 5.f, 4);
	CShapeBottom bottom;
	bottom.addTriangles(lod0);
	bottom.addTriangles(lod1);
	EXPECT_EQ(bottom.Vertices.size(), 12u);
	EXPECT_EQ(bottom.Edges.size(), 12u);
	EXPECT_EQ(bottom.NumRings, 2u);
	EXPECT_FLOAT_EQ(bottom.MinZ, -1.f);
}

TEST(CUT3DShapeBottom, ThePointsOfAnInstanceAreItsVerticesAndPointsAlongItsEdges)
{
	std::vector<CTriangle> tris;
	addQuad(tris, CVector(-1.f, 0.f, -0.5f), CVector(1.f, 0.f, -0.5f), CVector(1.f, 0.f, 3.f), CVector(-1.f, 0.f, 3.f));
	CShapeBottom bottom;
	bottom.addTriangles(tris);

	// An edge of 2 in steps of 0.5: three points between its ends
	CMatrix matrix;
	matrix.identity();
	std::vector<CVector> points;
	bottom.getPoints(matrix, 0.5f, points);
	ASSERT_EQ(points.size(), 5u);
	for (uint i = 0; i < points.size(); ++i)
	{
		EXPECT_FLOAT_EQ(points[i].z, -0.5f);
		EXPECT_LE(fabsf(points[i].x), 1.f);
	}

	// At twice the size the edge is 4 long
	matrix.scale(2.f);
	bottom.getPoints(matrix, 0.5f, points);
	ASSERT_EQ(points.size(), 9u);
	for (uint i = 0; i < points.size(); ++i)
		EXPECT_FLOAT_EQ(points[i].z, -1.f);
}

// ***************************************************************************
// Straight down
// ***************************************************************************

TEST(CUT3DShapeBottom, ABottomDeepEnoughStaysWhereItIs)
{
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 20.f, 0.f, 0.f);
	EXPECT_EQ(ground.getPull(makeRing(1.f, -0.5f), Margin), 0.f);
	// A slope of 1 in 4: the ground is 0.25 lower at the lowest side of the ring
	ground.Triangles.clear();
	addGround(ground.Triangles, -20.f, 20.f, -5.f, 5.f);
	EXPECT_EQ(ground.getPull(makeRing(1.f, -0.5f), Margin), 0.f);
}

TEST(CUT3DShapeBottom, OnASlopeTheBottomGoesDownUntilItIsTheMarginUnderTheGround)
{
	// A slope of 1 in 2: at the lowest side of the ring the ground is at -0.5, and the ring at -0.2
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 20.f, -10.f, 10.f);
	const std::vector<CVector> points = makeRing(1.f, -0.2f);
	const float pull = ground.getPull(points, Margin);
	EXPECT_NEAR(pull, 0.3f + Margin, 1e-4f);
	EXPECT_NEAR(ground.getPull(moved(points, CVector(0.f, 0.f, -pull)), Margin), 0.f, 1e-5f);
}

TEST(CUT3DShapeBottom, ABottomJustUnderFlatGroundGoesDownToTheMargin)
{
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 20.f, 0.f, 0.f);
	EXPECT_NEAR(ground.getPull(makeRing(1.f, -0.004f), Margin), 0.006f, 1e-5f);
}

TEST(CUT3DShapeBottom, TheGroundUnderAPointIsTheOneNearestToTheHeightOfTheInstance)
{
	// Ground 10 under the ground the instance stands on
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 20.f, 0.f, 0.f);
	addGround(ground.Triangles, -20.f, 20.f, -10.f, -10.f);
	EXPECT_EQ(ground.getPull(makeRing(1.f, -0.5f), Margin), 0.f);
}

TEST(CUT3DShapeBottom, APointWithNoGroundCountsForNothing)
{
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 0.5f, 0.f, 0.f);
	EXPECT_EQ(ground.getPull(makeRing(1.f, -0.5f), Margin), 0.f);
}

TEST(CUT3DShapeBottom, PastAnEdgeTheGroundStraightDownIsFarBelow)
{
	// The instance stands 0.5 from the edge of a ledge, 10 over the ground below
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 0.5f, 0.f, 0.f);
	addGround(ground.Triangles, 0.5f, 20.f, -10.f, -10.f);
	EXPECT_NEAR(ground.getPull(makeRing(1.f, -0.5f), Margin), 9.5f + Margin, 1e-4f);
}

// ***************************************************************************
// The shortest move
// ***************************************************************************

TEST(CUT3DShapeBottom, AtAWallTheInstanceGoesSideways)
{
	// A ledge with its wall. The bottom reaches 0.5 past the wall.
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 0.5f, 0.f, 0.f);
	addGround(ground.Triangles, 0.5f, 20.f, -10.f, -10.f);
	addQuad(ground.Triangles, CVector(0.5f, -20.f, -10.f), CVector(0.5f, 20.f, -10.f), CVector(0.5f, 20.f, 0.f), CVector(0.5f, -20.f, 0.f));
	const std::vector<CVector> points = makeRing(1.f, -0.5f);
	CVector move;
	ASSERT_TRUE(ground.getMove(points, Margin, 2.f, move));
	EXPECT_NEAR(move.x, -(0.5f + Margin), 0.005f);
	EXPECT_NEAR(move.y, 0.f, 0.005f);
	EXPECT_NEAR(move.z, 0.f, 0.005f);
	EXPECT_EQ(ground.getPull(moved(points, move), Margin), 0.f);
}

TEST(CUT3DShapeBottom, AtAnEdgeWithoutAWallTheInstanceGoesSidewaysToo)
{
	// The same ledge, open between its two grounds
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 0.5f, 0.f, 0.f);
	addGround(ground.Triangles, 0.5f, 20.f, -10.f, -10.f);
	const std::vector<CVector> points = makeRing(1.f, -0.5f);
	CVector move;
	ASSERT_TRUE(ground.getMove(points, Margin, 2.f, move));
	EXPECT_LT(move.x, -0.5f);
	EXPECT_GT(move.x, -1.f);
	EXPECT_NEAR(move.y, 0.f, 0.005f);
	EXPECT_LE(move.z, 0.f);
	EXPECT_GT(move.z, -0.05f);
	EXPECT_EQ(ground.getPull(moved(points, move), Margin), 0.f);
}

TEST(CUT3DShapeBottom, OnAVerySteepSlopeTheInstanceGoesIntoTheSlope)
{
	// A slope of 2 in 1, down towards x. Straight down the ring would go 1.7; into the slope it is less than half of that.
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 20.f, 40.f, -40.f);
	const std::vector<CVector> points = makeRing(1.f, -0.3f);
	const float pull = ground.getPull(points, Margin);
	EXPECT_NEAR(pull, 1.7f + Margin, 1e-3f);
	CVector move;
	ASSERT_TRUE(ground.getMove(points, Margin, 3.f, move));
	EXPECT_LT(move.norm(), 0.5f * pull);
	EXPECT_LT(move.x, 0.f);
	EXPECT_LT(move.z, 0.f);
	EXPECT_NEAR(ground.getPull(moved(points, move), Margin), 0.f, 0.002f);
}

TEST(CUT3DShapeBottom, AMoveOutOfReachIsNoMove)
{
	CShapeBottomGround ground;
	addGround(ground.Triangles, -20.f, 0.5f, 0.f, 0.f);
	addGround(ground.Triangles, 0.5f, 20.f, -10.f, -10.f);
	addQuad(ground.Triangles, CVector(0.5f, -20.f, -10.f), CVector(0.5f, 20.f, -10.f), CVector(0.5f, 20.f, 0.f), CVector(0.5f, -20.f, 0.f));
	CVector move;
	EXPECT_FALSE(ground.getMove(makeRing(1.f, -0.5f), Margin, 0.25f, move));
}

TEST(CUT3DShapeBottom, WithoutGroundUnderTheInstanceThereIsNoMove)
{
	CShapeBottomGround ground;
	addGround(ground.Triangles, 5.f, 20.f, 0.f, 0.f);
	CVector move;
	EXPECT_FALSE(ground.getMove(makeRing(1.f, -0.5f), Margin, 2.f, move));
	ground.Triangles.clear();
	EXPECT_FALSE(ground.getMove(makeRing(1.f, -0.5f), Margin, 2.f, move));
}

TEST(CUT3DShapeBottom, ALineThroughTheEdgeOfTwoTrianglesCrossesTheGroundOnce)
{
	// The two triangles of the ground meet on the diagonal through the origin, and the point is straight over it:
	// the line to it from under the origin goes through that edge
	CShapeBottomGround ground;
	addQuad(ground.Triangles, CVector(-20.f, -20.f, 0.f), CVector(20.f, -20.f, 0.f), CVector(20.f, 20.f, 0.f), CVector(-20.f, 20.f, 0.f));
	std::vector<CVector> points(1, CVector(0.f, 0.f, 0.5f));
	CVector move;
	ASSERT_TRUE(ground.getMove(points, Margin, 2.f, move));
	EXPECT_NEAR(move.z, -(0.5f + Margin), 0.005f);
	EXPECT_NEAR(move.x, 0.f, 1e-4f);
	EXPECT_NEAR(move.y, 0.f, 1e-4f);
}

/* end of file */
