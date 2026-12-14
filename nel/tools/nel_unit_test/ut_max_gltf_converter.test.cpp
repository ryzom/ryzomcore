/**
 * \file ut_max_gltf_converter.test.cpp
 * \brief The run of the converter of a .max file to a glTF (pipeline_max_export_gltf) fails where the export tools fail
 * on the file: a node a tool is asked to write and does not build fails its run, and the conversion writes the glTF
 * with what was built and fails the same way, with an error line that names the file, the node and why. On the
 * in-repository sample (always run) and on copies of files of the graphics folder with properties of their nodes set
 * (NEL_GRAPHICS_DIR).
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

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "../3d/nel_gltf/json_value.h"
#include "../3d/nel_scene_props/scene_props.h"

#include "ut_pipeline_scratch.h"
#include "ut_max_edit_copy.h"

using NLSCENEPROPS::CPropValue;
using NLUTPIPELINE::CScratchDir;
using NLUTPIPELINE::editCopy;
using NLUTPIPELINE::SPropEdit;

namespace {

const std::string s_Street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";

std::vector<uint8> readBytes(const std::string &path)
{
	std::vector<uint8> res;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return res;
	uint8 buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		res.insert(res.end(), buffer, buffer + n);
	fclose(f);
	return res;
}

/// What the converter did with a file: its exit code, its output, and the glTF it wrote (an empty document when none)
struct SConversion
{
	int ExitCode;
	std::string Output;
	NLGLTF::CJsonValue Doc;
	bool Written;
	SConversion()
	    : ExitCode(-1)
	    , Written(false)
	{
	}

	/// The extras of the node of the glTF of that name, NULL when it has none
	const NLGLTF::CJsonValue *nodeExtras(const std::string &name) const
	{
		const NLGLTF::CJsonValue *nodes = Doc.get("nodes");
		for (size_t i = 0; nodes && i < nodes->size(); ++i)
			if (nodes->at(i)->getString("name", "") == name)
				return nodes->at(i)->get("extras");
		return nullptr;
	}

	/// Whether the node of the glTF of that name has a mesh
	bool hasMesh(const std::string &name) const
	{
		const NLGLTF::CJsonValue *nodes = Doc.get("nodes");
		for (size_t i = 0; nodes && i < nodes->size(); ++i)
			if (nodes->at(i)->getString("name", "") == name)
				return nodes->at(i)->get("mesh") != nullptr;
		return false;
	}

	/// The names of the entries of a list of the outputs of a process the glTF carries (nel_vegets, nel_clods, ...); absent
	/// when the glTF carries none
	bool listNames(const char *key, std::vector<std::string> &names) const
	{
		names.clear();
		const NLGLTF::CJsonValue *asset = Doc.get("asset");
		const NLGLTF::CJsonValue *list = asset && asset->get("extras") ? asset->get("extras")->get(key) : nullptr;
		if (!list)
			return false;
		for (size_t i = 0; i < list->size(); ++i)
			names.push_back(list->at(i)->getString("name", ""));
		return true;
	}

	/// Whether a line of the output starts with ERROR
	bool anyError() const
	{
		std::vector<std::string> lines;
		NLMISC::explode(Output, std::string("\n"), lines, true);
		for (size_t i = 0; i < lines.size(); ++i)
			if (lines[i].compare(0, 5, "ERROR") == 0)
				return true;
		return false;
	}
};

/// An environment variable set for the programs a test runs, put back as it was when the object goes
class CScopedEnvironment
{
public:
	CScopedEnvironment(const char *name, const std::string &value)
	    : m_Name(name)
	{
		const char *old = getenv(name);
		m_Had = old != nullptr;
		if (old)
			m_Old = old;
		set(value);
	}
	~CScopedEnvironment()
	{
		if (m_Had)
			set(m_Old);
		else
		{
#ifdef NL_OS_WINDOWS
			_putenv_s(m_Name.c_str(), "");
#else
			unsetenv(m_Name.c_str());
#endif
		}
	}

private:
	void set(const std::string &value)
	{
#ifdef NL_OS_WINDOWS
		_putenv_s(m_Name.c_str(), value.c_str());
#else
		setenv(m_Name.c_str(), value.c_str(), 1);
#endif
	}

	std::string m_Name;
	std::string m_Old;
	bool m_Had;
};

/// Whether a file of that path can be made (it is removed again)
bool canMakeFile(const std::string &path)
{
	FILE *f = NLMISC::nlfopen(path, "wb");
	if (!f)
		return false;
	fclose(f);
	NLMISC::CFile::deleteFile(path);
	return true;
}

/// Runs the converter on a file into a folder of the scratch (with the graphics folder as its database when given, and
/// the arguments given before the file)
void convert(const std::string &graphics, const std::string &maxPath, const CScratchDir &scratch, const std::string &sub, SConversion &out,
    const std::string &arguments = std::string())
{
	const std::string outDir = scratch.mkdir(sub);
	std::string args = arguments.empty() ? std::string() : arguments + " ";
	if (!graphics.empty())
		args += "--db \"" + graphics + "\" ";
	args += "\"" + maxPath + "\" \"" + outDir + "\"";
	out.ExitCode = NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, args, out.Output);
	const std::vector<uint8> bytes = readBytes(outDir + NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(maxPath)) + ".gltf");
	if (bytes.empty())
		return;
	std::string error;
	out.Written = out.Doc.parse(std::string(bytes.begin(), bytes.end()), &error);
	EXPECT_TRUE(out.Written) << error;
}

class CUTMaxGltfConverterCorpus : public testing::Test
{
protected:
	void SetUp() override
	{
		const char *graphics = getenv("NEL_GRAPHICS_DIR");
		if (!graphics || !*graphics)
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Graphics = NLMISC::CPath::standardizePath(graphics, true);
	}

	/// A copy of a file of the graphics folder with the properties set, in the scratch, under the name given
	std::string edited(const CScratchDir &scratch, const std::string &file, const std::string &name, const std::vector<SPropEdit> &edits)
	{
		const std::string path = scratch.dir() + name;
		std::string why;
		EXPECT_TRUE(editCopy(m_Graphics + file, path, edits, why)) << why;
		return path;
	}

	std::string m_Graphics;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// Shapes

// Box02 of the sample is a Boolean object, which the shape export does not read as a mesh (the reference plugin builds it),
// and the shape exporter fails its run on it: the converter writes the glTF with the meshes of the other nodes, says the
// node with the file and why, and fails its run
TEST(CUTMaxGltfConverter, ANodeWhoseObjectIsNotReadAsAMeshFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_street");
	SConversion c;
	convert("", s_Street, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + s_Street + ": node 'Box02': its shape is not carried: its object is not read as a mesh")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	const NLGLTF::CJsonValue *box = c.nodeExtras("Box02");
	ASSERT_TRUE(box != nullptr);
	EXPECT_FALSE(c.hasMesh("Box02"));
	EXPECT_EQ("mesh-eval", box->getString("nel_skip_class", ""));
	EXPECT_TRUE(box->get("nel_shape") == nullptr);
	EXPECT_TRUE(c.hasMesh("Sphere01"));
	EXPECT_TRUE(c.nodeExtras("Sphere01")->getBool("nel_shape", false));
}

// A node whose name cannot name its shape file: the shape exporter fails its run, and so does the converter, which carries
// the node, with the file, the node and why (a copy of the sample with a node renamed, the name stored once, as UTF-16, of
// the same length)
TEST(CUTMaxGltfConverter, ANodeNameThatCannotNameItsShapeFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_unusable_name");
	std::vector<uint8> bytes = readBytes(s_Street);
	ASSERT_FALSE(bytes.empty());
	const char *from = "Sphere01", *to = "..\\..\\e1";
	std::vector<uint8> a, b;
	for (size_t i = 0; from[i]; ++i)
	{
		a.push_back((uint8)from[i]);
		a.push_back(0);
		b.push_back((uint8)to[i]);
		b.push_back(0);
	}
	std::vector<uint8>::iterator at = std::search(bytes.begin(), bytes.end(), a.begin(), a.end());
	ASSERT_TRUE(at != bytes.end());
	std::copy(b.begin(), b.end(), at);
	const std::string maxPath = scratch.dir() + "renamed.max";
	{
		FILE *f = NLMISC::nlfopen(maxPath, "wb");
		ASSERT_TRUE(f != nullptr);
		fwrite(&bytes[0], 1, bytes.size(), f);
		fclose(f);
	}
	SConversion c;
	convert("", maxPath, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + maxPath + ": node '..\\..\\e1': its name cannot name its shape file (it holds '\\', which a file name "
	                                                                 "cannot hold on every system): rename the node"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("..\\..\\e1"));
}

// Box01 of road_flag.max is a Boolean object as well: flagged not to export, the shape exporter is not asked for it and
// does not fail, and neither does the converter, which says with a SKIP line that the node's mesh is not carried
TEST_F(CUTMaxGltfConverterCorpus, ANodeASwitchKeepsOutDoesNotFailTheRun)
{
	CScratchDir scratch("max_gltf_converter_switched_off");
	const std::string copy = edited(scratch, "interfaces/r2_wk/road_flag.max", "road_flag.max",
	    std::vector<SPropEdit>(1, SPropEdit("Box01", "instance.dont_export", CPropValue::fromBool(true))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	EXPECT_FALSE(c.anyError()) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'Box01': its object is not read as a mesh")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_FALSE(c.hasMesh("Box01"));
}

// Six nodes of ma_hof_armor01.max have a material that is not read (its stored data does not match the definition the
// file stores); MA_HOF_visage is flagged not to export, and the other five are flagged so in the copy: the shape exporter
// is asked to write none of them and does not fail, and neither does the converter, which says each with a SKIP line
TEST_F(CUTMaxGltfConverterCorpus, AMaterialThatIsNotReadOfANodeASwitchKeepsOutDoesNotFailTheRun)
{
	CScratchDir scratch("max_gltf_converter_unread_switched_off");
	const char *switchedOff[] = { "MA_HOF_armor01_gilet", "MA_HOF_armor01_bottes", "MA_HOF_armor01_pantabottes", "MA_HOF_armor01_armpad", "MA_HOF_armor01_hand" };
	std::vector<SPropEdit> edits;
	for (const char *node : switchedOff)
		edits.push_back(SPropEdit(node, "instance.dont_export", CPropValue::fromBool(true)));
	const std::string copy = edited(scratch, "stuff/matis/agents/actors/female/ma_hof_armor01.max", "ma_hof_armor01.max", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	EXPECT_FALSE(c.anyError()) << c.Output;
	for (const char *node : switchedOff)
		EXPECT_NE(std::string::npos, c.Output.find(std::string("SKIP gltf '") + node + "': its material 'Material #25' is not read: its stored data does not match")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'MA_HOF_visage': its material 'Material #45' is not read: its stored data does not match")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_EQ("unread-material", c.nodeExtras("MA_HOF_visage")->getString("nel_skip_class", ""));
	EXPECT_FALSE(c.hasMesh("MA_HOF_visage"));
}

// The same with MA_HOF_armor01_hand a LOD node of MA_HOF_visage: no node that lists it gives a shape (the switch of
// MA_HOF_visage keeps it out), so the shape exporter is not asked for it, and the converter says with a SKIP line that it
// is not carried for the material of the node that lists it
TEST_F(CUTMaxGltfConverterCorpus, ALodNodeOfANodeASwitchKeepsOutIsSaidWithASkipLine)
{
	CScratchDir scratch("max_gltf_converter_unread_lod_switched_off");
	std::vector<SPropEdit> edits;
	for (const char *node : { "MA_HOF_armor01_gilet", "MA_HOF_armor01_bottes", "MA_HOF_armor01_pantabottes", "MA_HOF_armor01_armpad" })
		edits.push_back(SPropEdit(node, "instance.dont_export", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("MA_HOF_visage", "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, "MA_HOF_armor01_hand"))));
	const std::string copy = edited(scratch, "stuff/matis/agents/actors/female/ma_hof_armor01.max", "ma_hof_armor01.max", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	EXPECT_FALSE(c.anyError()) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'MA_HOF_armor01_hand': it is a LOD of the node 'MA_HOF_visage', which gives no shape: its material "
	                                           "'Material #45' is not read"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_FALSE(c.hasMesh("MA_HOF_armor01_hand"));
}

// PapillonA01 of papillona.max flagged as a remanence: its object is a mesh, not the curve a remanence is built of, so the
// remanence is not built (the reference plugin refuses it as well) and the shape exporter fails its run; the converter
// carries the shape of PapillonA02 and fails as well
TEST_F(CUTMaxGltfConverterCorpus, ARemanenceThatIsNotBuiltFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_remanence");
	const std::string copy = edited(scratch, "sfx/meshtoparticle/papillona.max", "papillona.max",
	    std::vector<SPropEdit>(1, SPropEdit("PapillonA01", "remanence.enabled", CPropValue::fromBool(true))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'PapillonA01': its shape is not carried: its remanence is not built\n")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_FALSE(c.hasMesh("PapillonA01"));
	EXPECT_TRUE(c.hasMesh("PapillonA02"));
}

// Pr_Web of pr_web.max with the helper Dummy01 in its LOD list: the shape exporter evaluates the helper as a level, does
// not read it as a mesh, writes the shape without it and fails its run; the converter carries the shape of Pr_Web with
// its own level and fails as well, with the level and why
TEST_F(CUTMaxGltfConverterCorpus, ALevelThatIsNotReadAsAMeshFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_lod_helper");
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max",
	    std::vector<SPropEdit>(1, SPropEdit("Pr_Web", "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, "Dummy01")))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'Pr_Web': a level of its shape is not carried: its LOD 'Dummy01': its object is not read "
	                                                              "as a mesh (object:(0x00876234, 0x00000000)); the glTF carries its shape without it\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("Pr_Web"));
	EXPECT_TRUE(c.nodeExtras("Pr_Web")->getBool("nel_shape", false));
}

// Pr_Web of pr_web.max as an MRM whose middle distance is below its finest: the builder does not take such numbers, the
// shape exporter builds no shape of the node and fails its run, and so does the converter, which carries the node as the
// .max file holds it (the build from the glTF refuses it as well)
TEST_F(CUTMaxGltfConverterCorpus, NumbersOfAnMrmTheBuilderDoesNotTakeFailTheRun)
{
	CScratchDir scratch("max_gltf_converter_mrm");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("Pr_Web", "mrm.active", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("Pr_Web", "mrm.dist_middle", CPropValue::fromFloat(1.f)));
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'Pr_Web': its shape is not built: the distances of its MRM are not in order (finest 5, "
	                                                              "middle 1, coarsest 200)"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("Pr_Web"));
}

// ---------------------------------------------------------------------------------------------
// The outputs of the other processes

// The two meshes of fy_s2_palmtree_a.max flagged as vegetables: FY_S2_palmtree_A, whose three materials give three render
// passes, is not built (the reference plugin refuses it as well) and the veget tool fails its run with the file of the
// other; the converter carries the vegetable of the other, says the file, and fails as well
TEST_F(CUTMaxGltfConverterCorpus, AVegetableThatIsNotBuiltFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_veget");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("FY_S2_palmtree_A", "vegetable.enabled", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("FY_S2_palmtreeA_X", "vegetable.enabled", CPropValue::fromBool(true)));
	const std::string copy = edited(scratch, "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max", "fy_s2_palmtree_a.max", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: veget 'FY_S2_palmtree_A' must have exactly 1 render pass (has 3)\n")) << c.Output;
	EXPECT_NE(std::string::npos,
	    c.Output.find("ERROR: " + copy + ": not every node flagged as a vegetable is in the glTF (the lines above say which is not, and why): it carries 1\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_vegets", names));
	EXPECT_EQ(std::vector<std::string>(1, "FY_S2_palmtreeA_X"), names);
}

// tr_mo_sagass_selle_lod.max with Bip01 flagged as a character LOD as well: Bip01 has no skinning, which the reference
// plugin's character LOD build requires, and the clod tool fails its run with the character LOD of the skinned node; the
// converter carries that one, says the file, and fails as well
TEST_F(CUTMaxGltfConverterCorpus, ACharacterLodThatIsNotBuiltFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_clod");
	const std::string copy = edited(scratch, "stuff/lod_actors/lod_fauna/tr_mo_sagass_selle_lod.max", "tr_mo_sagass_selle_lod.max",
	    std::vector<SPropEdit>(1, SPropEdit("Bip01", "lod.character", CPropValue::fromBool(true))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: clod 'Bip01' has no skinning (Physique/Skin required)\n")) << c.Output;
	EXPECT_NE(std::string::npos,
	    c.Output.find("ERROR: " + copy + ": not every node flagged as a character LOD is in the glTF (the lines above say which is not, and why): it carries 1\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_clods", names));
	EXPECT_EQ(std::vector<std::string>(1, "TR_MO_sagass_selle"), names);
}

// Box01 of road_flag.max, a Boolean object, flagged as a collision mesh: the collision export does not read a Boolean
// object (the reference plugin does), builds the collision mesh of its group without it and fails its run; the converter
// carries that collision mesh, says the file, and fails as well (the shape export is not asked for a collision mesh, so
// the mesh of the node not carried is said by a SKIP line)
TEST_F(CUTMaxGltfConverterCorpus, ACollisionNodeWhoseMeshIsNotReadFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_cmb");
	const std::string copy = edited(scratch, "interfaces/r2_wk/road_flag.max", "road_flag.max",
	    std::vector<SPropEdit>(1, SPropEdit("Box01", "collision.mesh", CPropValue::fromBool(true))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: collision node 'Box01': its mesh is not read")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": a collision node of the file is not read (the line above says which, and why): the glTF "
	                                                              "carries the collision mesh of its group without it\n"))
	    << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'Box01': its object is not read as a mesh")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_cmbs", names));
	EXPECT_EQ(std::vector<std::string>(1, "unknown_ig"), names);
}

// A transition of the ligo zones with a tile bank that is not there: the zone tool builds the five bricks that need the bank
// (turned or mirrored) without it, refuses them, writes the four others and fails its run; the converter carries the files
// of those four, says the file, and fails as well
TEST_F(CUTMaxGltfConverterCorpus, ALigoZoneThatIsNotBuiltFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_zone");
	const std::string bank = scratch.dir() + "missing.smallbank";
	SConversion c;
	convert(m_Graphics, m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max", scratch, "out", c,
	    "--zone-bank \"" + bank + "\"");
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: desert-hautdesert-desert_hautdesert-0: cannot open bank " + bank + "\n")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max: not "
	                                                                    "every ligo zone of the file is in the glTF (the lines above say which is not, and why): "
	                                                                    "it carries 8 files\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_zones", names));
	std::vector<std::string> expected;
	for (const char *brick : { "3", "6", "7", "8" })
		expected.push_back(std::string("zones/desert-hautdesert-desert_hautdesert-") + brick + ".zone");
	for (const char *brick : { "3", "6", "7", "8" })
		expected.push_back(std::string("zoneligos/desert-hautdesert-desert_hautdesert-") + brick + ".ligozone");
	EXPECT_EQ(expected, names);
}

// The same transition with the temporary folder, where the zone flow of the converter writes its files, at a depth where
// the path of each .zone file is short enough for the system and the path of each .ligozone file is not (a path of 260
// characters or more is refused where the system does not take long paths; the test is skipped where it takes them): the
// flow writes the .zone files of the four bricks, says which .ligozone file it does not write, and the converter carries
// the four .zone files and fails its run
TEST_F(CUTMaxGltfConverterCorpus, ALigoZoneFileThatIsNotWrittenFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_zone_unwritten");
	// the folder of the run is <temp>pipeline_max_export_gltf_zone.<process>.<seconds>.<n>, 43 characters and the
	// process number (of 3 to 7 digits) after the temporary folder; a .zone file is 49 characters after it, a .ligozone
	// file 57: with a temporary folder of 159 characters (its last '/' included) every .zone path has 258 characters at
	// most and every .ligozone path 262 at least
	std::string temp = scratch.dir();
	if (temp.size() + 2 > 159)
		GTEST_SKIP() << "the path of the scratch folder is too long for this test: " << temp;
	while (159 - temp.size() > 42)
		temp += std::string(40, 'd') + "/";
	temp += std::string(159 - temp.size() - 1, 'd') + "/";
	ASSERT_TRUE(NLMISC::CFile::createDirectoryTree(temp)) << temp;
	ASSERT_TRUE(canMakeFile(temp + std::string(258 - temp.size(), 'a'))) << "a path of 258 characters is refused here";
	if (canMakeFile(temp + std::string(262 - temp.size(), 'b')))
		GTEST_SKIP() << "the system takes paths of 260 characters or more here";
	const std::string bank = scratch.dir() + "missing.smallbank";
	SConversion c;
	{
		CScopedEnvironment tempVariable("TEMP", temp), tmpVariable("TMP", temp);
		convert(m_Graphics, m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max", scratch, "out", c,
		    "--zone-bank \"" + bank + "\"");
	}
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	for (const char *brick : { "3", "6", "7", "8" })
	{
		const std::string name = std::string("desert-hautdesert-desert_hautdesert-") + brick;
		const std::string::size_type at = c.Output.find("ERROR: " + name + ": cannot write " + temp + "pipeline_max_export_gltf_zone.");
		ASSERT_NE(std::string::npos, at) << c.Output;
		const std::string line = c.Output.substr(at, c.Output.find('\n', at) - at);
		const std::string end = "/zoneligos/" + name + ".ligozone";
		EXPECT_EQ(end, line.substr(line.size() - std::min(line.size(), end.size()))) << line;
	}
	EXPECT_EQ(std::string::npos, c.Output.find("cannot read back")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max: not "
	                                                                    "every ligo zone of the file is in the glTF (the lines above say which is not, and why): "
	                                                                    "it carries 4 files\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_zones", names));
	std::vector<std::string> expected;
	for (const char *brick : { "3", "6", "7", "8" })
		expected.push_back(std::string("zones/desert-hautdesert-desert_hautdesert-") + brick + ".zone");
	EXPECT_EQ(expected, names);
}

// A ligo brick with two patches to export: the zone tool refuses the file and writes nothing; the converter carries no
// zone, says the file, and fails as well
TEST_F(CUTMaxGltfConverterCorpus, ALigoBrickTheZoneToolRefusesFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_zone_refused");
	const std::string file = m_Graphics + "landscape/ligo/lacustre/max/zonematerial-converted-202_dy.max";
	SConversion c;
	convert(m_Graphics, file, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: zonematerial-converted-202_dy: multiple NelPatchMesh (2), can't export\n")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + file + ": not every ligo zone of the file is in the glTF (the lines above say which is not, and why): it "
	                                                              "carries 0 files\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_FALSE(c.listNames("nel_zones", names));
}

/* end of file */
