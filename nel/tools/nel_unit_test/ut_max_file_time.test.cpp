/**
 * \file ut_max_file_time.test.cpp
 * \brief The exports of a scene file at the time it was saved at: the file of the probe P_keyed_default saved with the
 * time slider at frame 50 (pipeline_max/test_scene/keyed_default_50.max, whose README holds what the modelling program
 * printed of it), and a copy of it whose stored time says frame 25, where its controllers with keys hold no value; and an
 * object shown from another file saved at another time (files of the graphics folder, NEL_GRAPHICS_DIR).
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
#include <nel/3d/scene_group.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"
#include "ut_max_edit_copy.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_math.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/scene_class.h"
#include "../3d/pipeline_max/builtin/control_keyframer.h"
#include "../3d/pipeline_max/builtin/node_impl.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using NLUTPIPELINE::CScratchDir;

namespace {

CNodeImpl *nodeNamed(CScene *scene, const std::string &name)
{
	CSceneClassContainer *container = scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
		if (node && ucstring(node->userName()).toUtf8() == name)
			return node;
	}
	return NULL;
}

std::string bitsOf(const float *v, uint n)
{
	std::string s;
	for (uint i = 0; i < n; ++i)
	{
		uint32 u;
		memcpy(&u, &v[i], 4);
		s += NLMISC::toString(i ? " %x" : "%x", u);
	}
	return s;
}

// A leaf of four bytes of the time configuration of the Config stream (id, size 10: its header and the four bytes): the
// value the file stores, and the one the copy gets
struct SLeafEdit
{
	uint16 Id;
	sint32 Stored;
	sint32 Copy;
};

// A copy of a scene file whose Config stream says other values of its time configuration: each leaf given another value,
// every other byte as the program saved it. A leaf is found once in the stream. The nodes named in linked are linked under
// the node named under
bool copyWithLeaves(const std::string &source, const std::vector<SLeafEdit> &edits, const std::string &target, std::string &err,
    const std::vector<std::string> &linked = std::vector<std::string>(), const std::string &under = std::string())
{
	CMaxDocument doc;
	if (!doc.load(source, err, false)) return false;
	if (!linked.empty())
	{
		CNodeImpl *parent = nodeNamed(doc.scene(), under);
		if (!parent)
		{
			err = "no node " + under;
			return false;
		}
		for (size_t i = 0; i < linked.size(); ++i)
		{
			CNodeImpl *node = nodeNamed(doc.scene(), linked[i]);
			if (!node)
			{
				err = "no node " + linked[i];
				return false;
			}
			node->setParent(parent);
		}
	}
	const std::vector<uint8> *stored = doc.stream("Config");
	if (!stored)
	{
		err = "no Config stream";
		return false;
	}
	std::vector<uint8> config = *stored;
	for (size_t e = 0; e < edits.size(); ++e)
	{
		uint8 leaf[10] = { (uint8)(edits[e].Id & 0xff), (uint8)(edits[e].Id >> 8), 0x0a, 0x00, 0x00, 0x00 };
		memcpy(&leaf[6], &edits[e].Stored, 4);
		size_t found = std::string::npos, count = 0;
		for (size_t i = 0; i + sizeof(leaf) <= config.size(); ++i)
		{
			if (memcmp(&config[i], leaf, sizeof(leaf)) == 0)
			{
				found = i;
				++count;
			}
		}
		if (count != 1)
		{
			err = NLMISC::toString("the leaf 0x%04x is found %u times in the Config stream", (uint)edits[e].Id, (uint)count);
			return false;
		}
		memcpy(&config[found + 6], &edits[e].Copy, 4);
	}
	CMaxDocument::SSaveOptions options;
	options.ReplaceStreams.push_back(CMaxDocument::TStream("Config", config));
	return doc.saveCopy(target, err, options);
}

// A copy of the file of the probe whose Config stream says it was saved at another time (in ticks): the leaf 0x0070 of
// the time configuration given another value. Its key controllers hold the values of frame 50 (8000 ticks) over 8000 to
// 8000, so that at the time the copy says they hold none
bool copyAtTime(const std::string &target, sint32 ticks, std::string &err)
{
	SLeafEdit time = { 0x0070, 8000, ticks };
	return copyWithLeaves(PIPELINE_MAX_TEST_KEYED_50, std::vector<SLeafEdit>(1, time), target, err);
}

} /* anonymous namespace */

// The node matrices at the time of the file, frame 50, and at tick 0 for what the export plugin evaluates there (the
// instances of an instance group): the positions the program printed for K2_twokeys at frames 50 and 0
TEST(CUTMaxFileTime, NodeMatricesAtTheTimeOfTheFileAndAtTick0)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_KEYED_50, lm));
	sint32 ticks = -1;
	std::string why;
	ASSERT_TRUE(lm.Scene->fileTime(ticks, why)) << why;
	EXPECT_EQ(8000, ticks);
	CNodeImpl *k2 = nodeNamed(lm.Scene, "K2_twokeys");
	ASSERT_TRUE(k2 != NULL);

	MAXSCENE::SNodeTMCache atFileTime;
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(k2, atFileTime);
	EXPECT_EQ("40000000 0 0", bitsOf(&tm.m[3][0], 3));
	// a uniform scale of 1.5 at frame 50
	for (int r = 0; r < 3; ++r)
		EXPECT_NEAR(1.5, sqrt((double)tm.m[r][0] * tm.m[r][0] + (double)tm.m[r][1] * tm.m[r][1] + (double)tm.m[r][2] * tm.m[r][2]), 1e-6) << r;

	MAXSCENE::SNodeTMCache atTick0;
	atTick0.KeyValue = MAXSCENE::KeyValueAtTick0;
	const MAXMATH::Matrix3M tm0 = MAXSCENE::getNodeTM(k2, atTick0);
	EXPECT_EQ("3f800000 0 0", bitsOf(&tm0.m[3][0], 3));
	for (int r = 0; r < 3; ++r)
		EXPECT_NEAR(1.0, sqrt((double)tm0.m[r][0] * tm0.m[r][0] + (double)tm0.m[r][1] * tm0.m[r][1] + (double)tm0.m[r][2] * tm0.m[r][2]), 1e-6) << r;

	// the skeleton export's reading: in a file saved at another time than tick 0, the value at that time
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(k2, MAXSCENE::KeyValueStored, prs, gaps);
	EXPECT_TRUE(gaps.empty());
	EXPECT_EQ("40000000 0 0", bitsOf(&prs.Pos.x, 3));
	EXPECT_EQ("0 0 bed8616c 3f6803c9", bitsOf(&prs.Rot.x, 4));
	PMAXLOAD::freeLoadedMax(lm);
}

// Where the file holds no value of a controller at its time, the node that is made of it is not exported, and the error
// says the node, the controller and the time; the nodes without keys are exported as at any time
TEST(CUTMaxFileTime, AValueTheFileDoesNotGiveAtItsTimeFailsTheExportOfItsNode)
{
	CScratchDir scratch("max_file_time");
	const std::string copy = scratch.dir() + "keyed_default_25.max";
	std::string err;
	ASSERT_TRUE(copyAtTime(copy, 4000, err)) << err;

	// the reader of the scene: the node is named, with its controller and the time
	{
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(copy, lm));
		CNodeImpl *k2 = nodeNamed(lm.Scene, "K2_twokeys");
		ASSERT_TRUE(k2 != NULL);
		MAXSCENE::SNodeTMCache cache;
		try
		{
			MAXSCENE::getNodeTM(k2, cache);
			ADD_FAILURE() << "a matrix at frame 25";
		}
		catch (const EValueAtTime &e)
		{
			EXPECT_EQ("K2_twokeys", e.Node);
			EXPECT_EQ("Bezier Position", e.Controller);
			EXPECT_EQ("frame 25", e.TimeText);
		}
		// what the cache holds afterwards is not changed by the failure: the node fails again, and another node is placed
		EXPECT_THROW(MAXSCENE::getNodeTM(k2, cache), EValueAtTime);
		CNodeImpl *k5 = nodeNamed(lm.Scene, "K5_nokeys");
		ASSERT_TRUE(k5 != NULL);
		const MAXMATH::Matrix3M tm5 = MAXSCENE::getNodeTM(k5, cache);
		EXPECT_EQ("41400000 0 0", bitsOf(&tm5.m[3][0], 3));
		PMAXLOAD::freeLoadedMax(lm);
	}

	// the shape export: the boxes with keys are not written, their errors say why; the others are
	{
		const std::string outDir = scratch.mkdir("out25");
		std::string output;
		EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "\"" + copy + "\" \"" + outDir + "\"", output));
		EXPECT_NE(std::string::npos, output.find("ERROR: node 'K2_twokeys': its shape is not built: a value it is made of is not read at the time of the "
		                                         "file (its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the "
		                                         "tools read: it has 2 keys, from frame 0 to frame 100"))
		    << output;
		for (const char *name : { "k2_twokeys", "k3_key100", "k4_editoff" })
			EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + name + ".shape")) << name << ": " << output;
		for (const char *name : { "k1_prekey", "k5_nokeys" })
			EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + name + ".shape")) << name << ": " << output;
	}

	// the file as the program saved it, at frame 50: every box is written
	{
		const std::string outDir = scratch.mkdir("out50");
		std::string output;
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, std::string("\"") + PIPELINE_MAX_TEST_KEYED_50 + "\" \"" + outDir + "\"", output)) << output;
		for (const char *name : { "k1_prekey", "k2_twokeys", "k3_key100", "k4_editoff", "k5_nokeys" })
			EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + name + ".shape")) << name << ": " << output;
	}
}

// A value of a PACS primitive that the file does not give at its time names the node: the test scene, saved at tick 0, with
// its stored time moved to frame 25, where the radius of the cylinder pacs_cyl_anim (a Bezier Float controller with keys at
// frames 0 and 10, whose stored value holds at frame 0 only) holds none. The PACS primitive export fails with that error
TEST(CUTMaxFileTime, APacsPrimitiveNotReadAtTheTimeOfTheFileNamesItsNode)
{
	CScratchDir scratch("max_file_time_pacs");
	const std::string copy = scratch.dir() + "test_scene_25.max";
	std::string err;
	SLeafEdit time = { 0x0070, 0, 4000 };
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, time), copy, err)) << err;
	std::string output;
	EXPECT_NE(0, NLUTPIPELINE::runProgram(PMB_PACS_EXPORTER, "\"" + copy + "\" \"" + scratch.dir() + "test_scene_25.pacs_prim\"", output));
	EXPECT_NE(std::string::npos, output.find("ERROR: node 'pacs_cyl_anim': its Bezier Float controller (0x00002007, 0x00000000) has no value at "
	                                         "frame 25 that the tools read: it has 2 keys, from frame 0 to frame 10"))
	    << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(scratch.dir() + "test_scene_25.pacs_prim"));
}

// A value of a material that the file does not give at its time is named as a value of the material and of its parameter,
// not as one of the node that uses it: the test scene with its stored time moved to frame 25, where the Export texture matrix
// switch of the NeL Material nel_onoff (an On/Off controller with a key at frame 10) is read at frame 0 only. The shape of its
// node nel_onoff_node is not built, and the error names the node, the parameter and the material
TEST(CUTMaxFileTime, AValueOfAMaterialNotReadAtTheTimeOfTheFileNamesTheMaterialAndTheParameter)
{
	CScratchDir scratch("max_file_time_material");
	const std::string copy = scratch.dir() + "test_scene_25.max";
	std::string err;
	SLeafEdit time = { 0x0070, 0, 4000 };
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, time), copy, err)) << err;
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "\"" + copy + "\" \"" + outDir + "\"", output));
	EXPECT_NE(std::string::npos, output.find("ERROR: node 'nel_onoff_node': its shape is not built: a value it is made of is not read at the time of "
	                                         "the file (the parameter 'bExportTextureMatrix' of the material 'nel_onoff': its On/Off controller"))
	    << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + "nel_onoff_node.shape"));
}

#ifdef PMB_CMB_EXPORTER
// A collision node that the file does not give at its time is left out of the collision mesh of its group, as a node
// whose mesh is not read: the error names it, the controller and the time, the other groups and nodes are written, exit
// code 1 (the error ended the run, and nothing more of the file was written). The test scene with its stored time moved
// to frame 25 and its collision node col_int, of the group TestScene, linked under the keyed box anim_box; at frame 0 the
// same file is written whole
TEST(CUTMaxFileTime, ACollisionNodeNotReadAtTheTimeOfTheFileIsLeftOutOfItsGroup)
{
	CScratchDir scratch("max_file_time_cmb");
	const std::string at25 = scratch.dir() + "test_scene_25.max", at0 = scratch.dir() + "test_scene_0.max";
	const std::vector<std::string> linked(1, "col_int");
	std::string err;
	SLeafEdit time = { 0x0070, 0, 4000 }, same = { 0x0070, 0, 0 };
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, time), at25, err, linked, "anim_box")) << err;
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, same), at0, err, linked, "anim_box")) << err;
	const std::string out = scratch.mkdir("out25");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "\"" + at25 + "\" \"" + out + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: collision node 'col_int': its mesh is not read: a value it is made of is not read at the time of the file "
	                                         "(node 'anim_box': its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the "
	                                         "tools read: it has 3 keys, from frame 0 to frame 10"))
	    << output;
	EXPECT_NE(std::string::npos, output.find("; the collision mesh of 'TestScene' is written without it\n")) << output;
	EXPECT_EQ(std::string::npos, output.find("nothing more of the file is written")) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(out + "TestScene.cmb")) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(out + "unknown_ig.cmb")) << output;
	const std::string out0 = scratch.mkdir("out0");
	output.clear();
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "\"" + at0 + "\" \"" + out0 + "\"", output)) << output;
	EXPECT_NE(NLMISC::CFile::getFileSize(out + "TestScene.cmb"), NLMISC::CFile::getFileSize(out0 + "TestScene.cmb")) << "col_int is in the mesh at frame 0";
}
#endif

#ifdef PMB_IG_EXPORTER
namespace {

// The number of instances and of point lights of an instance group file, and whether an instance of the name is in it
bool readGroup(const std::string &path, uint &instances, uint &lights, const std::string &instance, bool &hasInstance)
{
	NL3D::CInstanceGroup ig;
	NLMISC::CIFile f;
	if (!f.open(path))
		return false;
	f.serial(ig);
	instances = ig.getNumInstance();
	lights = (uint)ig.getPointLightList().size();
	hasInstance = false;
	for (uint i = 0; i < instances; ++i)
		hasInstance = hasInstance || ig.getInstanceName(i) == instance;
	return true;
}

} /* anonymous namespace */

// A node of an instance group that the file does not give at its time is left out of the group: the error names it, the
// group, the controller and the time; the group is written without it, exit code 1 (the error ended the run, and nothing
// more of the file was written). The test scene with its stored time moved to frame 25 and two nodes of the group TestScene
// linked under the keyed box anim_box: ig_in_cluster, an instance placed at tick 0 whose clusterize flag tests its mesh
// at the time of the file against the clusters, and the light light_omni, read at that time; at frame 0 the same file is
// written whole
TEST(CUTMaxFileTime, AnInstanceGroupNodeNotReadAtTheTimeOfTheFileIsLeftOutOfItsGroup)
{
	CScratchDir scratch("max_file_time_ig");
	const std::string at25 = scratch.dir() + "test_scene_25.max", at0 = scratch.dir() + "test_scene_0.max";
	std::vector<std::string> linked;
	linked.push_back("ig_in_cluster");
	linked.push_back("light_omni");
	std::string err;
	SLeafEdit time = { 0x0070, 0, 4000 }, same = { 0x0070, 0, 0 };
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, time), at25, err, linked, "anim_box")) << err;
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_SCENE, std::vector<SLeafEdit>(1, same), at0, err, linked, "anim_box")) << err;
	const std::string out = scratch.mkdir("out25");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "\"" + at25 + "\" \"" + out + "\"", output)) << output;
	const std::string box = "(node 'anim_box': its Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25 that the tools read: it has 3 "
	                        "keys, from frame 0 to frame 10";
	for (size_t i = 0; i < linked.size(); ++i)
	{
		const std::string said = "ERROR: node '" + linked[i] + "' of the instance group 'TestScene': a value it is made of is not read at the time of the file ";
		EXPECT_NE(std::string::npos, output.find(said + box)) << linked[i] << ": " << output;
	}
	EXPECT_NE(std::string::npos, output.find("; the instance group is written without it\n")) << output;
	EXPECT_EQ(std::string::npos, output.find("nothing more of the file is written")) << output;
	const std::string out0 = scratch.mkdir("out0");
	std::string output0;
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "\"" + at0 + "\" \"" + out0 + "\"", output0)) << output0;
	uint instances = 0, lights = 0, instances0 = 0, lights0 = 0;
	bool has = true, has0 = false;
	ASSERT_TRUE(readGroup(out + "TestScene.ig", instances, lights, "ig_in_cluster", has)) << output;
	ASSERT_TRUE(readGroup(out0 + "TestScene.ig", instances0, lights0, "ig_in_cluster", has0)) << output0;
	EXPECT_FALSE(has);
	EXPECT_TRUE(has0);
	EXPECT_EQ(instances0 - 1, instances);
	EXPECT_EQ(lights0 - 1, lights);
}
#endif

// An object shown from another file is refused where both files store their times and they differ: the modelling program
// shows it at the time of the file that shows it, and the tools read the other file at its own. A brick of a jungle village
// (graphics folder, NEL_GRAPHICS_DIR) whose node ma_imm_ext-NB_01 shows MA_immeuble_exterieur of ma_immeuble_exterieur.max,
// both saved at tick 0, copied into a graphics folder of its own with the stored time of the building moved to frame 25: the
// node gives no shape, and its error says both times
TEST(CUTMaxFileTime, AnObjectShownFromAFileSavedAtAnotherTimeIsRefused)
{
	const char *env = getenv("NEL_GRAPHICS_DIR");
	if (!env || !*env)
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string graphics = NLMISC::CPath::standardizePath(env, true);
	const std::string brick = "landscape/ligo/jungle/max/zonematerial-foret-village_nb_01.max";
	const std::string building = "stuff/matis/decors/constructions/immeuble_exterieur/ma_immeuble_exterieur.max";
	CScratchDir scratch("max_file_time_xref");
	const std::string root = scratch.mkdir("graphics");
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(root + brick));
	NLMISC::CFile::createDirectoryTree(NLMISC::CFile::getPath(root + building));
	ASSERT_TRUE(NLMISC::CFile::copyFile(root + brick, graphics + brick));
	std::string err;
	SLeafEdit time = { 0x0070, 0, 4000 };
	ASSERT_TRUE(copyWithLeaves(graphics + building, std::vector<SLeafEdit>(1, time), root + building, err)) << err;

	const std::string outDir = scratch.mkdir("out");
	std::string output;
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--db \"" + root + "\" \"" + root + brick + "\" \"" + outDir + "\"", output));
	const size_t at = output.find("ERROR: node 'ma_imm_ext-NB_01': the XRef object shows the node 'MA_immeuble_exterieur' of '");
	ASSERT_NE(std::string::npos, at) << output;
	const std::string line = output.substr(at, output.find('\n', at) - at);
	EXPECT_NE(std::string::npos, line.find("which was saved at frame 25, while this file was saved at frame 0: the modelling program shows the "
	                                       "object at the time of this file, and the tools read the other file at its own"))
	    << line;
	EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + "ma_imm_ext-nb_01.shape"));
}

// Tick 0 is "frame 0" at any frame rate; another time at a rate whose frames are no whole number of ticks is said in ticks
// with its frame: a copy of the file of the probe at 7 frames a second (the leaf 0x0010), saved at 4000 ticks
TEST(CUTMaxFileTime, TheTimeOfAFileIsSaidAtAnyFrameRate)
{
	CScratchDir scratch("max_file_time_rate");
	const std::string copy = scratch.dir() + "keyed_7fps.max";
	std::string err;
	std::vector<SLeafEdit> edits;
	SLeafEdit rate = { 0x0010, 30, 7 }, time = { 0x0070, 8000, 4000 };
	edits.push_back(rate);
	edits.push_back(time);
	ASSERT_TRUE(copyWithLeaves(PIPELINE_MAX_TEST_KEYED_50, edits, copy, err)) << err;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(copy, lm));
	sint32 ticks = -1;
	std::string why;
	EXPECT_TRUE(lm.Scene->fileTime(ticks, why)) << why;
	EXPECT_EQ(4000, ticks);
	EXPECT_EQ(7, lm.Scene->frameRate());
	EXPECT_EQ("frame 0", lm.Scene->timeText(0));
	EXPECT_EQ("tick 4000 (frame 5.83)", lm.Scene->timeText(4000));
	PMAXLOAD::freeLoadedMax(lm);
}

// The value of --frame: whole frames, 0 or more, in decimal digits; anything else is a usage error that says so
TEST(CUTMaxFileTime, TheFrameOptionTakesAWholeNumberOfFrames)
{
	uint32 frame = 99;
	std::string why;
	EXPECT_TRUE(PMAXLOAD::parseFrameOption("0", frame, why));
	EXPECT_EQ(0u, frame);
	EXPECT_TRUE(PMAXLOAD::parseFrameOption("25", frame, why));
	EXPECT_EQ(25u, frame);
	EXPECT_TRUE(PMAXLOAD::parseFrameOption("2147483647", frame, why));
	EXPECT_EQ(2147483647u, frame);
	const char *refused[] = { "", "-1", "+3", "2.5", "1e3", "x", " 5", "0x10" };
	for (size_t i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i)
	{
		EXPECT_FALSE(PMAXLOAD::parseFrameOption(refused[i], frame, why)) << refused[i];
		EXPECT_EQ(std::string("--frame takes a whole number of frames, 0 or more, not '") + refused[i] + "'", why);
	}
	EXPECT_FALSE(PMAXLOAD::parseFrameOption("2147483648", frame, why));
	EXPECT_EQ("--frame 2147483648 is past the last frame a file holds", why);
}

// The shape export of the probe's file at a frame it is given: at frame 0 every box is written, the boxes with keys at
// their keys of frame 0, as a scripted build of the export plugin exports the file; also of the copy whose stored time
// says frame 25, which is refused without the option; at frame 25 the boxes with keys are refused, the given frame named;
// a frame that is no whole number of frames is a usage error
TEST(CUTMaxFileTime, TheShapeExportReadsTheFrameGiven)
{
	CScratchDir scratch("max_file_time_frame");
	std::string err;
	const std::string copy = scratch.dir() + "keyed_default_25.max";
	ASSERT_TRUE(copyAtTime(copy, 4000, err)) << err;
	const char *all[] = { "k1_prekey", "k2_twokeys", "k3_key100", "k4_editoff", "k5_nokeys" };
	const std::string sources[] = { PIPELINE_MAX_TEST_KEYED_50, copy };
	for (uint f = 0; f < 2; ++f)
	{
		const std::string outDir = scratch.mkdir(NLMISC::toString("frame0_%u", f));
		std::string output;
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, "--frame 0 \"" + sources[f] + "\" \"" + outDir + "\"", output)) << output;
		for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i)
			EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + all[i] + ".shape")) << all[i] << ": " << output;
	}
	{
		const std::string outDir = scratch.mkdir("frame25");
		std::string output;
		EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, std::string("--frame 25 \"") + PIPELINE_MAX_TEST_KEYED_50 + "\" \"" + outDir + "\"", output));
		EXPECT_NE(std::string::npos, output.find("ERROR: node 'K2_twokeys': its shape is not built: a value it is made of is not read at the given frame (its "
		                                         "Bezier Position controller (0x00002008, 0x00000000) has no value at frame 25, the given frame, that the "
		                                         "tools read"))
		    << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(outDir + "k2_twokeys.shape"));
		EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + "k5_nokeys.shape"));
	}
	{
		const std::string outDir = scratch.mkdir("bad");
		std::string output;
		EXPECT_EQ(2, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, std::string("--frame -1 \"") + PIPELINE_MAX_TEST_KEYED_50 + "\" \"" + outDir + "\"", output));
		EXPECT_NE(std::string::npos, output.find("--frame takes a whole number of frames, 0 or more, not '-1'")) << output;
	}
}

#ifdef PMB_ANIM_EXPORTER
namespace {

/// The bytes of a file, none when it cannot be read
std::vector<uint8> fileBytesOf(const std::string &path)
{
	std::vector<uint8> bytes;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return bytes;
	uint8 buffer[4096];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		bytes.insert(bytes.end(), buffer, buffer + n);
	fclose(f);
	return bytes;
}

} /* anonymous namespace */

// The animation export reads the file at the time it was saved at, and at the frame of --frame (it read every file at
// frame 0): the animation of the test scene saved at frame 50, the box with two keys and the box without keys flagged to
// export their animation, is the same at the time of the file, at frame 50 and at frame 0, where the tools read every
// controller; at frame 25 the box with keys gives no track, its error names it, the controller and the given frame, and
// the run fails with the animation of the other box written; a frame that is no whole number of frames is a usage error
TEST(CUTMaxFileTime, TheAnimationExportReadsAtTheTimeOfTheFileOrAtTheFrameGiven)
{
	CScratchDir scratch("max_file_time_anim");
	const std::string copy = scratch.dir() + "keyed_animated.max";
	std::vector<NLUTPIPELINE::SPropEdit> edits;
	edits.push_back(NLUTPIPELINE::SPropEdit("K2_twokeys", "animation.export_node", NLSCENEPROPS::CPropValue::fromBool(true)));
	edits.push_back(NLUTPIPELINE::SPropEdit("K5_nokeys", "animation.export_node", NLSCENEPROPS::CPropValue::fromBool(true)));
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::editCopy(PIPELINE_MAX_TEST_KEYED_50, copy, edits, why)) << why;
	const char *frames[] = { "", "--frame 50 ", "--frame 0 " };
	std::vector<uint8> atFileTime;
	for (size_t f = 0; f < sizeof(frames) / sizeof(frames[0]); ++f)
	{
		SCOPED_TRACE(frames[f]);
		const std::string out = scratch.dir() + NLMISC::toString("at_%u.anim", (uint)f);
		std::string output;
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_ANIM_EXPORTER, std::string(frames[f]) + "\"" + copy + "\" \"" + out + "\"", output)) << output;
		const std::vector<uint8> bytes = fileBytesOf(out);
		EXPECT_FALSE(bytes.empty()) << output;
		if (f == 0)
			atFileTime = bytes;
		else
			EXPECT_TRUE(bytes == atFileTime) << output;
	}
	{
		const std::string out = scratch.dir() + "at_25.anim";
		std::string output;
		EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_ANIM_EXPORTER, "--frame 25 \"" + copy + "\" \"" + out + "\"", output));
		EXPECT_NE(std::string::npos, output.find("ERROR: node 'K2_twokeys': a value it is made of is not read at the given frame (its Bezier Position "
		                                         "controller (0x00002008, 0x00000000) has no value at frame 25, the given frame, that the tools read"))
		    << output;
		EXPECT_NE(std::string::npos, output.find("; its tracks are not written\n")) << output;
		const std::vector<uint8> bytes = fileBytesOf(out);
		EXPECT_FALSE(bytes.empty()) << output;
		EXPECT_FALSE(bytes == atFileTime) << output;
	}
	{
		std::string output;
		EXPECT_EQ(2, NLUTPIPELINE::runProgram(PMB_ANIM_EXPORTER, "--frame -1 \"" + copy + "\" \"" + scratch.dir() + "bad.anim\"", output));
		EXPECT_NE(std::string::npos, output.find("--frame takes a whole number of frames, 0 or more, not '-1'")) << output;
	}
}
#endif

/* end of file */
