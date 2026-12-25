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

#ifndef NL_SHAPE_BOTTOM_H
#define NL_SHAPE_BOTTOM_H

#include "nel/misc/types_nl.h"
#include "nel/misc/vector.h"
#include "nel/misc/triangle.h"

#include <vector>
#include <utility>

namespace NLMISC {
class CMatrix;
}

namespace NL3D {

class IShape;
class IMeshGeom;

/**
 * The bottom of a shape that stands in the ground.
 *
 * A tree is modelled with its origin at the height of the ground and with
 * some of its trunk or roots below it, where the mesh ends: with a flat cut,
 * with the wavy edge of its roots, with a cut for each of its trunks, or with
 * a closed tip. On a steep slope the ground can pass under that end, and the
 * end shows. The bottom is the set of points that have to be under the ground
 * for it not to show:
 * - the vertices of the open edge rings that lie under the height of the
 *   origin, an open edge being an edge that only one triangle has;
 * - the vertices at the lowest height of the mesh.
 *
 * An open edge ring that rises above the height of the origin is not an end
 * in the ground: it is the outline of an open surface, such as a leaf or the
 * strip of a bamboo. A mesh that has nothing under the height of the origin
 * does not stand in the ground and has no bottom.
 */
class CShapeBottom
{
public:
	/// The vertices of the bottom in the space of the shape, each position once
	std::vector<NLMISC::CVector> Vertices;
	/// The edges of the mesh between two vertices of the bottom, as indices in Vertices
	std::vector<std::pair<uint32, uint32> > Edges;
	/// The lowest height among the vertices of the bottom
	float MinZ;
	/// The highest height among the vertices of the meshes the bottom is of
	float MaxZ;
	/// The largest distance of a vertex of the bottom to the vertical through the origin
	float Radius;
	/// The number of open edge rings under the height of the origin
	uint NumRings;

	/// Vertices no higher than this above the lowest one are at the lowest height
	static const float LevelTolerance;
	/// What is no higher than this above the origin is under its height
	static const float GroundTolerance;

	CShapeBottom();

	/// Build from a shape: a mesh, a MRM mesh, or a multi lod mesh (the bottom of each of its meshes but the coarse mesh). False when the shape has no bottom.
	bool build(const IShape &shape);

	/// Add the bottom of a mesh given as triangles. Vertices of different triangles are the same vertex when they are at the same position.
	void addTriangles(const std::vector<NLMISC::CTriangle> &tris);

	/**
	 * The points of the bottom of an instance: the vertices, then points along the edges no further apart than edgeStep.
	 * Give the matrix of the instance without its position, for points relative to the point of the instance.
	 */
	void getPoints(const NLMISC::CMatrix &matrix, float edgeStep, std::vector<NLMISC::CVector> &points) const;

	void clear();

private:
	void addMeshGeom(const IMeshGeom &meshGeom);
};

/**
 * The ground round an instance, to put the bottom of its shape under.
 *
 * The triangles of the ground and the points of the bottom are relative to
 * the point where the instance stands on the ground: the numbers stay small,
 * and the heights are exact.
 */
class CShapeBottomGround
{
public:
	/// The triangles of the ground, facing up where one can stand
	std::vector<NLMISC::CTriangle> Triangles;

	/**
	 * How far the instance has to go straight down for all the points to be at least margin under the ground, 0 if they are.
	 * The ground under a point is the triangle facing up over or under it, the one nearest to the height of the origin when
	 * there are several. A point with no such triangle counts for nothing. This is exact on a slope. Where the ground has
	 * an edge or a wall, the ground under a point past the edge is another ground far below, and the result is large.
	 */
	float getPull(const std::vector<NLMISC::CVector> &points, float margin) const;

	/**
	 * The shortest move of the instance, in any direction but up, that puts all the points at least margin inside the ground.
	 * Takes the ground as a solid: a point is inside when the straight line to it from just under the origin crosses the
	 * triangles an even number of times, walls included, and there is ground over it. The move is found by taking the point
	 * that is the furthest out through the nearest place of the ground, again and again; it is short, and not always the
	 * shortest there is. False when no move within maxMove was found: the ground has no room for the bottom within reach,
	 * or the steps went back and forth between two sides of it.
	 */
	bool getMove(const std::vector<NLMISC::CVector> &points, float margin, float maxMove, NLMISC::CVector &move) const;
};

} // NL3D

#endif // NL_SHAPE_BOTTOM_H

/* end of file */
