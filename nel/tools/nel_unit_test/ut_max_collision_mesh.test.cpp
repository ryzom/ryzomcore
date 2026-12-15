/**
 * \file ut_max_collision_mesh.test.cpp
 * \brief The meshes of the splines the collision nodes of ligo bricks are made of, against what the modelling program
 * recorded of them: the vertex and face counts an Edit Mesh keeps of the mesh it was made on. Files of the graphics
 * folder (NEL_GRAPHICS_DIR, skipped without it).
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
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>

#include <cstdlib>
#include <string>
#include <vector>

#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/pipeline_max/builtin/derived_object.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/edit_mesh_mod.h"
#include "../3d/pipeline_max_export_common/spline_shape.h"
#include "../3d/pipeline_max_export_common/spline_mesh.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

/// The mesh of the spline at the bottom of a node's modifiers, and the vertex and face counts the lowest Edit Mesh of
/// the node recorded of the mesh it was made on
struct SSplineUnderEditMesh
{
	SPLINEMESH::SSplineMesh Mesh;
	uint32 RecordedVerts = 0;
	uint32 RecordedFaces = 0;
};

/// Reads the node of the file (relative to the graphics folder); false with the reason
bool splineUnderEditMesh(const std::string &file, const std::string &nodeName, SSplineUnderEditMesh &out, std::string &why)
{
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(graphicsFolder() + file);
	if (!lm || !lm->Scene)
	{
		why = file + " does not load";
		return false;
	}
	CSceneClassContainer *ssc = lm->Scene->container();
	CNodeImpl *node = nullptr;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end() && !node; ++it)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(it->second);
		if (n && ucstring(n->userName()).toUtf8() == nodeName)
			node = n;
	}
	if (!node)
	{
		why = file + " has no node " + nodeName;
		return false;
	}
	// the modifiers from the top; the last Edit Mesh met is the lowest
	CStorageContainer *lowestEditMesh = nullptr;
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node->getReference(1));
	while (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
	{
		for (uint m = 0; m < derived->modifierCount(); ++m)
			if (derived->modifier(m)->classDesc()->classId() == NLMISC::CClassId(0x00000050, 0x00000000))
				lowestEditMesh = derived->modApp(m);
		obj = derived->baseObject();
	}
	SPLINESHAPE::SShape shape;
	if (!obj || !SPLINESHAPE::decodeShapeObject(obj, shape))
	{
		why = nodeName + " is not a spline under its modifiers";
		return false;
	}
	EDITMESH::SEdits edits;
	if (!lowestEditMesh || !EDITMESH::readModApp(lowestEditMesh, edits) || !edits.HasInputCounts)
	{
		why = nodeName + " has no Edit Mesh that recorded the counts of its mesh";
		return false;
	}
	out.RecordedVerts = edits.InputVertCount;
	out.RecordedFaces = edits.InputFaceCount;
	if (!SPLINEMESH::buildSplineMesh(shape, shape.HaveSteps ? shape.Steps : 0, true, false, out.Mesh))
	{
		why = "the mesh of the spline of " + nodeName + " is not built";
		return false;
	}
	return true;
}

} // namespace

// The mesh of a spline of five curves (an open one first, then four closed ones apart from each other) has the points
// of every curve as vertices and a cap of each closed curve: the 81 vertices and 62 faces the program's Edit Mesh over
// it recorded (the collision node Ruine_Matis_COL01 of the brick zonematerial-foret-ruines_newbieland)
TEST(CUTMaxCollisionMesh, TheMeshOfASplineHasThePointsOfEveryCurveAndACapOfEachClosedOne)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	SSplineUnderEditMesh s;
	std::string why;
	ASSERT_TRUE(splineUnderEditMesh("landscape/ligo/jungle/max/zonematerial-foret-ruines_newbieland.max", "Ruine_Matis_COL01", s, why)) << why;
	EXPECT_EQ(81u, s.RecordedVerts);
	EXPECT_EQ(62u, s.RecordedFaces);
	EXPECT_EQ(s.RecordedVerts, s.Mesh.Verts.size());
	EXPECT_EQ(s.RecordedFaces, s.Mesh.Faces.size());
	EXPECT_EQ(0u, s.Mesh.NestedCurves);
}

// A closed curve inside another one is a hole of the program's cap, which is not built: it is said
// (SSplineMesh::NestedCurves), and the program's count of faces (one cap of 72 vertices with a hole: 72 faces) is not
// reached (the collision node zo_mairie_col_ext of the zorai town hall)
TEST(CUTMaxCollisionMesh, ACurveInsideAnotherIsSaid)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	SSplineUnderEditMesh s;
	std::string why;
	ASSERT_TRUE(splineUnderEditMesh("stuff/zorai/decors/constructions/zo_cn_mairie.max", "zo_mairie_col_ext", s, why)) << why;
	EXPECT_EQ(72u, s.RecordedVerts);
	EXPECT_EQ(72u, s.RecordedFaces);
	EXPECT_EQ(1u, s.Mesh.NestedCurves);
	EXPECT_NE(s.RecordedFaces, s.Mesh.Faces.size());
}
