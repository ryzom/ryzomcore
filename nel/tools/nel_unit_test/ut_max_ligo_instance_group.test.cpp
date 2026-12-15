/**
 * \file ut_max_ligo_instance_group.test.cpp
 * \brief The instance groups the instance group export makes of ligo bricks of the graphics folder (NEL_GRAPHICS_DIR,
 * skipped without it), against the reference instance groups: the clusters an instance is linked to.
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
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"

#ifdef PMB_IG_EXPORTER
namespace {

/// The graphics folder with a closing slash, empty when NEL_GRAPHICS_DIR is not set
std::string graphicsFolder()
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	return graphics && *graphics ? NLMISC::CPath::standardizePath(graphics, true) : std::string();
}

/// Exports the instance groups of a ligo brick (relative to the graphics folder) into the scratch folder and reads the
/// one named; false with the output of the tool
bool exportBrickGroup(const NLUTPIPELINE::CScratchDir &scratch, const std::string &brick, const std::string &group,
    NL3D::CInstanceGroup &ig, std::string &output)
{
	const std::string graphics = graphicsFolder();
	const int rc = NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--ligo \"" + scratch.dir() + "\" --db \"" + graphics + "\" \"" + graphics + brick + "\"", output);
	if (rc != 0)
		return false;
	NLMISC::CIFile f;
	if (!f.open(scratch.dir() + group + ".ig"))
		return false;
	f.serial(ig);
	return true;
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
// file of another machine (//Amiga/3D/Database/SFX/BrazierB.ps), a path of the graphics folder without the file
// (R:/graphics/SFX/Lucioles.ps) and a bare file name (BrazierE.ps) give none, and the helper's mesh is tested. The
// instances are linked to the clusters of the reference (the city brick's sheriff and street)
TEST(CUTMaxLigoInstanceGroup, AParticleSystemFileIsReadWhereTheSystemStoresIt)
{
	if (graphicsFolder().empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	NLUTPIPELINE::CScratchDir scratch("max_ligo_ig_city");
	NL3D::CInstanceGroup sheriff;
	std::string output;
	ASSERT_TRUE(exportBrickGroup(scratch, "landscape/ligo/desert/max/zonematerial-converted-1_mz_city.max", "fy_sheriff", sheriff, output)) << output;
	NL3D::CInstanceGroup street;
	NLMISC::CIFile f;
	ASSERT_TRUE(f.open(scratch.dir() + "street.ig"));
	f.serial(street);
	const sint shape = instanceNamed(sheriff, "Nel particle system17_fy_sheriff02");
	const sint otherMachine = instanceNamed(sheriff, "Nel particle system16_fy_sheriff");
	const sint notThere = instanceNamed(street, "Nel particle Lucioles41");
	const sint bareName = instanceNamed(street, "Nel particle system13");
	ASSERT_GE(shape, 0);
	ASSERT_GE(otherMachine, 0);
	ASSERT_GE(notThere, 0);
	ASSERT_GE(bareName, 0);
	const uint32 shapeClusters[] = { 1, 4 };
	EXPECT_EQ(std::vector<uint32>(shapeClusters, shapeClusters + 2), sheriff.getInstance(shape).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 3), sheriff.getInstance(otherMachine).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 121), street.getInstance(notThere).Clusters);
	EXPECT_EQ(std::vector<uint32>(1, 95), street.getInstance(bareName).Clusters);
}
#endif
