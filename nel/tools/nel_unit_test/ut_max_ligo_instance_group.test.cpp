/**
 * \file ut_max_ligo_instance_group.test.cpp
 * \brief The instance groups the instance group export makes of ligo bricks of the graphics folder (NEL_GRAPHICS_DIR,
 * skipped without it), against the reference instance groups: the clusters an instance is linked to; and the meshes it
 * builds of primitives, against the generator the other exports share.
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
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/scene_group.h>

#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ut_max_edit_copy.h"
#include "ut_pipeline_scratch.h"
#include "../3d/pipeline_max_export_common/parametric_mesh.h"

#ifdef PMB_IG_EXPORTER
namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

/// Exports the instance groups of the file of a ligo brick into the scratch folder and reads the one named; false with the
/// output of the tool
bool exportBrickFile(const NLUTPIPELINE::CScratchDir &scratch, const std::string &file, const std::string &group,
    NL3D::CInstanceGroup &ig, std::string &output)
{
	const int rc = NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--ligo \"" + scratch.dir() + "\" --db \"" + graphicsFolder() + "\" \"" + file + "\"", output);
	if (rc != 0)
		return false;
	NLMISC::CIFile f;
	if (!f.open(scratch.dir() + group + ".ig"))
		return false;
	f.serial(ig);
	return true;
}

/// The same of a brick of the graphics folder (relative to it)
bool exportBrickGroup(const NLUTPIPELINE::CScratchDir &scratch, const std::string &brick, const std::string &group,
    NL3D::CInstanceGroup &ig, std::string &output)
{
	return exportBrickFile(scratch, graphicsFolder() + brick, group, ig, output);
}

/// The index of the instance of the name, or -1
sint instanceNamed(const NL3D::CInstanceGroup &ig, const std::string &name)
{
	for (uint i = 0; i < ig.getNumInstance(); ++i)
		if (ig.getInstanceName(i) == name)
			return (sint)i;
	return -1;
}

} // namespace

// An instance whose object is a Boolean is tested against no cluster with the mesh of the Boolean's first operand, which
// is not its mesh: the tool says the object as the asset error the other exports say it as. Box01 of a scene of the
// graphics folder, a Boolean of Booleans, given an instance group in a copy
TEST(CUTMaxLigoInstanceGroup, ABooleanObjectIsNotTestedWithTheMeshOfItsOperand)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ig_boolean");
	const std::string copy = scratch.dir() + "boolean.max";
	std::vector<NLUTPIPELINE::SPropEdit> edits;
	edits.push_back(NLUTPIPELINE::SPropEdit("Box01", "instance.group", NLSCENEPROPS::CPropValue::fromString("boolean_group")));
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::editCopy(graphicsFolder() + "interfaces/r2_wk/road_flag.max", copy, edits, why)) << why;
	std::string output;
	NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "\"" + copy + "\" \"" + scratch.dir() + "\"", output);
	EXPECT_TRUE(NLMISC::CFile::fileExists(scratch.dir() + "boolean_group.ig")) << output;
	EXPECT_NE(std::string::npos, output.find("ASSET ERROR: node 'Box01' in " + copy + ": its object is a Boolean compound object (0x51db4f2f, 0x1c596b1a): "))
	    << output;
}

// The XForm modifier of an instance's node moves the mesh the clusters are tested with: the interior parts of the
// fortress of the brandon brick (editable meshes under an XForm) are linked to the clusters of the reference
TEST(CUTMaxLigoInstanceGroup, TheXFormOfANodeMovesTheMeshItsClustersAreTestedWith)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ligo_ig_brandon");
	NL3D::CInstanceGroup ig;
	std::string output;
	ASSERT_TRUE(exportBrickGroup(scratch, "landscape/ligo/desert/max/zonematerial-converted-brandon.max", "fy_cn_fortress_a_brandon", ig, output)) << output;
	const sint int03 = instanceNamed(ig, "FY_CN_fortress_int_03");
	const sint int04 = instanceNamed(ig, "FY_CN_fortress_int_04");
	ASSERT_GE(int03, 0);
	ASSERT_GE(int04, 0);
	const uint32 clusters03[] = { 3, 7, 8 };
	const uint32 clusters04[] = { 3, 5 };
	EXPECT_EQ(std::vector<uint32>(clusters03, clusters03 + 3), ig.getInstance(int03).Clusters);
	EXPECT_EQ(std::vector<uint32>(clusters04, clusters04 + 2), ig.getInstance(int04).Clusters);
}

// The file of a particle system is read where the system stores it, as the export plugin opens it: a path of the
// graphics folder (R:/graphics/SFX/buildings/BrazierA.ps) gives the shape, whose box is tested against the clusters; a
// path of the graphics folder without the file, by the drive (R:/graphics/SFX/Lucioles.ps) or by the historical network
// share of the database (//Amiga/3D/Database/SFX/BrazierB.ps), and a bare file name (BrazierE.ps) give none, and the
// helper's mesh is tested. The instances are linked to the clusters of the reference (the city brick's sheriff and street,
// each system given the path in a copy: the reference was made with these)
TEST(CUTMaxLigoInstanceGroup, AParticleSystemFileIsReadWhereTheSystemStoresIt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ligo_ig_city");
	const std::string copy = scratch.dir() + "zonematerial-converted-1_mz_city.max";
	std::vector<std::pair<std::string, std::string> > paths;
	paths.push_back(std::make_pair("Nel particle system17_fy_sheriff02", "R:\\graphics\\SFX\\buildings\\BrazierA.ps"));
	paths.push_back(std::make_pair("Nel particle system16_fy_sheriff", "\\\\Amiga\\3D\\Database\\SFX\\BrazierB.ps"));
	paths.push_back(std::make_pair("Nel particle Lucioles41", "R:\\graphics\\SFX\\Lucioles.ps"));
	paths.push_back(std::make_pair("Nel particle system13", "BrazierE.ps"));
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::pathCopy(graphicsFolder() + "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max", copy, paths, why)) << why;
	NL3D::CInstanceGroup sheriff;
	std::string output;
	ASSERT_TRUE(exportBrickFile(scratch, copy, "fy_sheriff", sheriff, output)) << output;
	NL3D::CInstanceGroup street;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "street.ig"));
	f.serial(street);
	const sint shape = instanceNamed(sheriff, "Nel particle system17_fy_sheriff02");
	const sint notThereByTheShare = instanceNamed(sheriff, "Nel particle system16_fy_sheriff");
	const sint notThere = instanceNamed(street, "Nel particle Lucioles41");
	const sint bareName = instanceNamed(street, "Nel particle system13");
	ASSERT_GE(shape, 0);
	ASSERT_GE(notThereByTheShare, 0);
	ASSERT_GE(notThere, 0);
	ASSERT_GE(bareName, 0);
	const uint32 shapeClusters[] = { 1, 4 };
	EXPECT_EQ(std::vector<uint32>(shapeClusters, shapeClusters + 2), sheriff.getInstance(shape).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 3), sheriff.getInstance(notThereByTheShare).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 121), street.getInstance(notThere).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 95), street.getInstance(bareName).Clusters);
}

// A particle system whose file is stored on the historical network share of the database
// (//Amiga/3D/Database/SFX/buildings/BrazierA.ps) has its shape read in the graphics folder, as one stored by the drive has:
// two braziers of the war school of the city brick stand where the hall meets the side rooms, and their flames, 0.4 m wide
// and 1.6 m high, reach into the rooms. The mesh of the helper, a cube of 0.15 m at the foot of the flame, is in the
// clusters 0 and 2 of the one and in the cluster 0 of the other. The two are given the path of the share in a copy
TEST(CUTMaxLigoInstanceGroup, AParticleSystemFileOfTheNetworkShareIsReadInTheGraphicsFolder)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ligo_ig_share");
	const std::string copy = scratch.dir() + "zonematerial-converted-1_mz_city.max";
	std::vector<std::pair<std::string, std::string> > paths;
	paths.push_back(std::make_pair("Nel particle system37_warschool", "\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps"));
	paths.push_back(std::make_pair("Nel particle system38_warschool", "\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps"));
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::pathCopy(graphicsFolder() + "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max", copy, paths, why)) << why;
	NL3D::CInstanceGroup school;
	std::string output;
	ASSERT_TRUE(exportBrickFile(scratch, copy, "fy_warschool", school, output)) << output;
	const sint brazier37 = instanceNamed(school, "Nel particle system37_warschool");
	const sint brazier38 = instanceNamed(school, "Nel particle system38_warschool");
	ASSERT_GE(brazier37, 0);
	ASSERT_GE(brazier38, 0);
	const uint32 clusters37[] = { 0, 2, 3 };
	const uint32 clusters38[] = { 0, 1, 2 };
	EXPECT_EQ(std::vector<uint32>(clusters37, clusters37 + 3), school.getInstance(brazier37).Clusters);
	EXPECT_EQ(std::vector<uint32>(clusters38, clusters38 + 3), school.getInstance(brazier38).Clusters);
}

// A particle system that stores the share without the two backslashes before its name, which opens nowhere: the warning says
// the form and the path to store. The system ps_a of the test scene, linked to clusters in a copy
TEST(CUTMaxLigoInstanceGroup, AShareWithoutItsBackslashesIsSaidWithThePathToStore)
{
	NLUTPIPELINE::CScratchDir scratch("max_ig_share_form");
	const std::string grouped = scratch.dir() + "grouped.max", copy = scratch.dir() + "share.max";
	std::vector<NLUTPIPELINE::SPropEdit> edits;
	edits.push_back(NLUTPIPELINE::SPropEdit("ps_a", "instance.group", NLSCENEPROPS::CPropValue::fromString("ps_group")));
	edits.push_back(NLUTPIPELINE::SPropEdit("ps_a", "accel.clusterize", NLSCENEPROPS::CPropValue::fromBool(true)));
	std::string why, output;
	ASSERT_TRUE(NLUTPIPELINE::editCopy(PIPELINE_MAX_TEST_SCENE, grouped, edits, why)) << why;
	const std::vector<std::pair<std::string, std::string> > paths(1, std::make_pair("ps_a", "amiga\\3d\\database\\sfx\\a.ps"));
	ASSERT_TRUE(NLUTPIPELINE::pathCopy(grouped, copy, paths, why)) << why;
	const std::string db = scratch.mkdir("graphics");
	scratch.write("graphics/sfx/a.ps", "x");
	NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--db \"" + db + "\" \"" + copy + "\" \"" + scratch.dir() + "\"", output);
	EXPECT_NE(std::string::npos, output.find("WARNING: particle system 'ps_a': its helper's mesh is tested against the clusters")) << output;
	EXPECT_NE(std::string::npos, output.find("its file 'amiga\\3d\\database\\sfx\\a.ps' is a path of the network share of the database without the two backslashes before its name")) << output;
	EXPECT_NE(std::string::npos, output.find("store its path there, 'R:\\graphics\\sfx\\a.ps' (pipeline_max_rewrite_assets share does it)")) << output;
}

// The instance group export evaluates the mesh of a node as the shape export does, every modifier of its stack: the palm
// trees, coconuts and baobabs of the brandon brick (clusterized instances under a NeL VertexTreePaint, some under a
// Map Extender), whose modifiers the tool's own evaluation left out with a warning each, are evaluated without one, and the
// interior parts of the fortress keep the clusters of the reference
TEST(CUTMaxLigoInstanceGroup, TheMeshOfANodeIsTheShapeExportsEvaluationOfIt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ligo_ig_brandon_eval");
	NL3D::CInstanceGroup ig;
	std::string output;
	ASSERT_TRUE(exportBrickGroup(scratch, "landscape/ligo/desert/max/zonematerial-converted-brandon.max", "fy_cn_fortress_a_brandon", ig, output)) << output;
	EXPECT_EQ(std::string::npos, output.find("unhandled modifier")) << output;
	const sint int03 = instanceNamed(ig, "FY_CN_fortress_int_03");
	ASSERT_GE(int03, 0);
	const uint32 clusters03[] = { 3, 7, 8 };
	EXPECT_EQ(std::vector<uint32>(clusters03, clusters03 + 3), ig.getInstance(int03).Clusters);
}

namespace {

/// The vertices and the triangles the instance group export builds of a primitive (its --dump-prim: "V index x y z" and
/// "F index a b c" lines, counted from 1), and those of the generator the other exports build it with, from the same
/// parameters (a parameter with a point a float, an integer otherwise, as the option reads them)
void primitiveOfBoth(const std::string &kind, const NLMISC::CClassId &cid, const std::vector<std::string> &values,
    std::vector<NLMISC::CVector> &igVerts, std::vector<uint32> &igFaces, std::vector<NLMISC::CVector> &verts,
    std::vector<PRIMMESH::SPrimTri> &tris, std::string &output)
{
	std::string arguments = "--dump-prim " + kind;
	std::map<sint32, OLDPBLOCK::SParam> params;
	for (size_t k = 0; k < values.size(); ++k)
	{
		arguments += " " + values[k];
		OLDPBLOCK::SParam &p = params[(sint32)k];
		p.IsPoint3 = false;
		p.IsInt = values[k].find('.') == std::string::npos;
		p.V[0] = (float)atof(values[k].c_str());
		p.V[1] = p.V[2] = 0.0f;
		p.I = atoi(values[k].c_str());
	}
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, arguments, output)) << output;
	std::istringstream lines(output);
	std::string line;
	while (std::getline(lines, line))
	{
		std::istringstream fields(line);
		std::string tag;
		uint32 index;
		fields >> tag >> index;
		if (tag == "V")
		{
			NLMISC::CVector v;
			fields >> v.x >> v.y >> v.z;
			igVerts.push_back(v);
		}
		else if (tag == "F")
		{
			for (uint c = 0; c < 3; ++c)
			{
				uint32 corner;
				fields >> corner;
				igFaces.push_back(corner - 1);
			}
		}
	}
	ASSERT_TRUE(PRIMMESH::buildParametricMesh(cid, params, verts, tris)) << kind;
}

} // namespace

// The instance group export builds a primitive as the shape and the collision exports build it: the vertices and the
// triangles it builds of the cylinders of the clusters of the matis npc hall (radius 7.80407, height 7.34064, 16 sides) and
// of the lacustre village c (radius 31.35, height -30.73, 12 sides, whose rings run clockwise) and of a box of negative
// height are those of the shared generator, to the bit
TEST(CUTMaxLigoInstanceGroup, APrimitiveIsBuiltAsTheOtherExportsBuildIt)
{
	struct SCase
	{
		const char *Kind;
		NLMISC::CClassId ClassId;
		// the parameters of the block, by index (a cylinder: radius, height, height and cap segments, sides, smooth, slice on,
		// from and to, generate mapping coordinates; a box: length, width, height, width, length and height segments,
		// generate mapping coordinates)
		const char *Values[10];
	};
	const SCase cases[] = {
		{ "cylinder", PRIMMESH::CLASSID_CYLINDER, { "7.80407", "7.34064", "1", "1", "16", "1", "0", "0.0", "0.0", "0" } },
		{ "cylinder", PRIMMESH::CLASSID_CYLINDER, { "31.35", "-30.73", "1", "1", "12", "1", "0", "0.0", "0.0", "0" } },
		{ "box", PRIMMESH::CLASSID_BOX, { "1.0", "2.0", "-0.5", "1", "1", "2", "0", nullptr, nullptr, nullptr } },
	};
	for (size_t c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		std::vector<std::string> values;
		for (uint k = 0; k < 10 && cases[c].Values[k]; ++k)
			values.push_back(cases[c].Values[k]);
		std::vector<NLMISC::CVector> igVerts, verts;
		std::vector<uint32> igFaces;
		std::vector<PRIMMESH::SPrimTri> tris;
		std::string output;
		primitiveOfBoth(cases[c].Kind, cases[c].ClassId, values, igVerts, igFaces, verts, tris, output);
		ASSERT_EQ(verts.size(), igVerts.size()) << "case " << c << "\n" << output;
		ASSERT_EQ(tris.size() * 3, igFaces.size()) << "case " << c << "\n" << output;
		for (size_t v = 0; v < verts.size(); ++v)
		{
			// (the option prints nine significant digits, which give a float back to the bit)
			EXPECT_EQ(verts[v].x, igVerts[v].x) << "case " << c << " vertex " << v;
			EXPECT_EQ(verts[v].y, igVerts[v].y) << "case " << c << " vertex " << v;
			EXPECT_EQ(verts[v].z, igVerts[v].z) << "case " << c << " vertex " << v;
		}
		for (size_t t = 0; t < tris.size(); ++t)
			for (uint k = 0; k < 3; ++k)
				EXPECT_EQ(tris[t].V[k], igFaces[t * 3 + k]) << "case " << c << " triangle " << t;
	}
}
#endif
