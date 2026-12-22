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

#include "../3d/nel_gltf/gltf_node_props.h"
#include "../3d/nel_gltf/json_value.h"
#include "../3d/nel_scene_props/scene_props.h"

#include "ut_pipeline_scratch.h"
#include "ut_max_edit_copy.h"
#include "ut_max_material_block.h"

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

/// Renames a node of a .max file in place: its name, stored once as UTF-16, replaced by another of the same length. False
/// with the reason when the name is not stored exactly once
bool renameNode(const std::string &path, const std::string &from, const std::string &to, std::string &why)
{
	std::vector<uint8> bytes = readBytes(path);
	std::vector<uint8> a, b;
	for (size_t i = 0; i < from.size(); ++i)
	{
		a.push_back((uint8)from[i]);
		a.push_back(0);
	}
	for (size_t i = 0; i < to.size(); ++i)
	{
		b.push_back((uint8)to[i]);
		b.push_back(0);
	}
	if (a.size() != b.size())
	{
		why = "'" + to + "' is not of the length of '" + from + "'";
		return false;
	}
	std::vector<uint8>::iterator at = std::search(bytes.begin(), bytes.end(), a.begin(), a.end());
	if (at == bytes.end() || std::search(at + 1, bytes.end(), a.begin(), a.end()) != bytes.end())
	{
		why = "the name '" + from + "' is not stored once in " + path;
		return false;
	}
	std::copy(b.begin(), b.end(), at);
	FILE *f = NLMISC::nlfopen(path, "wb");
	if (!f || fwrite(&bytes[0], 1, bytes.size(), f) != bytes.size())
	{
		if (f)
			fclose(f);
		why = "cannot write " + path;
		return false;
	}
	fclose(f);
	return true;
}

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

	/// The copy edited makes, in which the node shows its Boolean object (booleanCopy)
	std::string editedWithBoolean(const CScratchDir &scratch, const std::string &file, const std::string &name, const std::string &node,
	    const std::vector<SPropEdit> &edits)
	{
		const std::string whole = edited(scratch, file, "whole_" + name, edits);
		const std::string path = scratch.dir() + name;
		std::string why;
		EXPECT_TRUE(NLUTPIPELINE::booleanCopy(whole, path, node, why)) << why;
		return path;
	}

	/// A copy of a file of the graphics folder as edited makes it, whose NeL Materials do not hold the block 'slot6' of the
	/// definition the file stores (materialsWithoutBlockCopy): their stored data does not match it, and they are not read
	std::string editedWithoutSlot6(const CScratchDir &scratch, const std::string &file, const std::string &name, const std::vector<SPropEdit> &edits)
	{
		const std::string whole = edited(scratch, file, "whole_" + name, edits);
		const std::string path = scratch.dir() + name;
		uint changed = 0;
		std::string why;
		EXPECT_TRUE(NLUTPIPELINE::materialsWithoutBlockCopy(whole, path, "slot6", changed, why)) << why;
		EXPECT_LT(0u, changed);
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
// the same length; Box02 fails the run as well, ANodeNameThatCannotNameItsShapeFileFailsAnotherwiseGoodRun has the exit code
// of the rule alone)
TEST(CUTMaxGltfConverter, ANodeNameThatCannotNameItsShapeFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_unusable_name");
	const std::string maxPath = scratch.dir() + "renamed.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(maxPath, s_Street));
	std::string why;
	ASSERT_TRUE(renameNode(maxPath, "Sphere01", "..\\..\\e1", why)) << why;
	SConversion c;
	convert("", maxPath, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + maxPath + ": node '..\\..\\e1': its name cannot name its shape file (it holds '\\', which a file name "
	                                                                 "cannot hold on every system): rename the node"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("..\\..\\e1"));
}

// The sample has no node flagged for skeleton weights, no collision geometry and no PACS primitive: a file that has nothing
// of a kind is no warning of the conversion, which takes every kind (the editor shows the warnings of the converter as
// those of the file), and the converter says nothing of it; each tool asked for that kind says so, and ends with its exit
// code 3 (nothing to export)
TEST(CUTMaxGltfConverter, NothingOfAKindIsNoWarningOfTheConversion)
{
	CScratchDir scratch("max_gltf_converter_nothing_of_a_kind");
	SConversion c;
	convert("", s_Street, scratch, "out", c);
	ASSERT_TRUE(c.Written) << c.Output;
	for (const char *words : { "no node flagged for swt export", "no collision geometry", "no PACS primitives" })
		EXPECT_EQ(std::string::npos, c.Output.find(words)) << c.Output;
	std::string output;
	EXPECT_EQ(3, NLUTPIPELINE::runProgram(PMB_PACS_EXPORTER, "\"" + s_Street + "\" \"" + scratch.dir() + "street.pacs_prim\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: no PACS primitives in " + s_Street + "\n")) << output;
#ifdef PMB_SWT_EXPORTER
	output.clear();
	EXPECT_EQ(3, NLUTPIPELINE::runProgram(PMB_SWT_EXPORTER, "\"" + s_Street + "\" \"" + scratch.dir() + "street.swt\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: no node flagged for swt export in " + s_Street + "\n")) << output;
#endif
#ifdef PMB_CMB_EXPORTER
	output.clear();
	EXPECT_EQ(3, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "\"" + s_Street + "\" \"" + scratch.mkdir("cmb") + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: no collision geometry in " + s_Street + "\n")) << output;
#endif
	// the skeleton and the zone of the zone process too: 3, as every tool (2 is the code of a command line the tool refuses)
#ifdef PMB_SKEL_EXPORTER
	output.clear();
	EXPECT_EQ(3, NLUTPIPELINE::runProgram(PMB_SKEL_EXPORTER, "\"" + s_Street + "\" \"" + scratch.dir() + "street.skel\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: Bip01 not found in " + s_Street + ": no skeleton to export\n")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(scratch.dir() + "street.skel"));
#endif
#ifdef PMB_ZONE_EXPORTER
	output.clear();
	EXPECT_EQ(3, NLUTPIPELINE::runProgram(PMB_ZONE_EXPORTER, "--zone \"" + scratch.dir() + "street.zone\" \"" + s_Street + "\"", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: no zone found in project " + s_Street + ": no patch of the scene is exported as a zone\n")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(scratch.dir() + "street.zone"));
#endif
}

// pr_web.max, a mesh and a helper, converts without a line the editor would show as a warning of the file (WARNING or
// SKIP): it has nothing of most kinds of output, which is no warning of the conversion
TEST_F(CUTMaxGltfConverterCorpus, AFileWithNothingOfMostKindsConvertsWithoutAWarning)
{
	CScratchDir scratch("max_gltf_converter_no_warning");
	SConversion c;
	convert(m_Graphics, m_Graphics + "landscape/microveget/primes_racines/pr_web.max", scratch, "out", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> lines;
	NLMISC::explode(c.Output, std::string("\n"), lines, true);
	for (size_t i = 0; i < lines.size(); ++i)
		EXPECT_TRUE(lines[i].compare(0, 7, "WARNING") != 0 && lines[i].compare(0, 4, "SKIP") != 0) << lines[i];
}

// The path of the file in another spelling the system takes, its folders separated by '/' and then by '\' (on Windows,
// where both separate the folders of a path): the converter names the glTF after the file, as with one kind of
// separator, and its lines name the file with '/'
// A .max file saved with the time slider at frame 50 (the file of the probe P_keyed_default) is converted at that time,
// which the glTF says with the layout that says it; a file saved at tick 0 is written as before, with the layout before
// that one and no time. The node of K2_twokeys stands where the program printed its position at frame 50
TEST(CUTMaxGltfConverter, AFileIsConvertedAtTheTimeItWasSavedAt)
{
	CScratchDir scratch("max_gltf_converter_time");
	SConversion keyed;
	convert("", PIPELINE_MAX_TEST_KEYED_50, scratch, "keyed", keyed);
	EXPECT_EQ(0, keyed.ExitCode) << keyed.Output;
	ASSERT_TRUE(keyed.Written) << keyed.Output;
	const NLGLTF::CJsonValue *extras = keyed.Doc.get("asset") ? keyed.Doc.get("asset")->get("extras") : nullptr;
	ASSERT_TRUE(extras != nullptr);
	EXPECT_EQ(7, NLGLTF::FileTimeLayout);
	EXPECT_EQ(NLGLTF::FileTimeLayout, extras->getInt("nel_layout", 0));
	EXPECT_EQ(8000, extras->getInt("nel_time", -1));
	EXPECT_EQ(30, extras->getInt("nel_frame_rate", -1));
	const NLGLTF::CJsonValue *nodes = keyed.Doc.get("nodes");
	bool found = false;
	for (size_t i = 0; nodes && i < nodes->size(); ++i)
	{
		if (nodes->at(i)->getString("name", "") != "K2_twokeys")
			continue;
		found = true;
		const NLGLTF::CJsonValue *t = nodes->at(i)->get("translation");
		ASSERT_TRUE(t && t->size() == 3) << "no translation";
		EXPECT_EQ(2.0, t->at(0)->asDouble());
		EXPECT_EQ(0.0, t->at(1)->asDouble());
		EXPECT_EQ(0.0, t->at(2)->asDouble());
	}
	EXPECT_TRUE(found);

	SConversion street;
	convert("", s_Street, scratch, "street", street);
	ASSERT_TRUE(street.Written) << street.Output;
	extras = street.Doc.get("asset") ? street.Doc.get("asset")->get("extras") : nullptr;
	ASSERT_TRUE(extras != nullptr);
	EXPECT_EQ(NLGLTF::FileTimeLayout - 1, extras->getInt("nel_layout", 0));
	EXPECT_TRUE(extras->get("nel_time") == nullptr);
	EXPECT_TRUE(extras->get("nel_frame_rate") == nullptr);
}

// The time a file is converted at is the frame given, where one is: at frame 0 the file saved at frame 50 is written as a file
// saved at frame 0 (the layout 6, no time), K2_twokeys at its key of frame 0; at frame 50 as without the option, the time
// written; at frame 25 with K2_twokeys between its keys (5/32 of the way from x 1 to 3, by its level tangents), the time written
TEST(CUTMaxGltfConverter, AFileIsConvertedAtTheFrameGiven)
{
	CScratchDir scratch("max_gltf_converter_frame");
	SConversion at0;
	convert("", PIPELINE_MAX_TEST_KEYED_50, scratch, "at0", at0, "--frame 0");
	EXPECT_EQ(0, at0.ExitCode) << at0.Output;
	ASSERT_TRUE(at0.Written) << at0.Output;
	const NLGLTF::CJsonValue *extras = at0.Doc.get("asset") ? at0.Doc.get("asset")->get("extras") : nullptr;
	ASSERT_TRUE(extras != nullptr);
	EXPECT_EQ(NLGLTF::FileTimeLayout - 1, extras->getInt("nel_layout", 0));
	EXPECT_TRUE(extras->get("nel_time") == nullptr);
	EXPECT_TRUE(extras->get("nel_frame_rate") == nullptr);
	const NLGLTF::CJsonValue *nodes = at0.Doc.get("nodes");
	bool found = false;
	for (size_t i = 0; nodes && i < nodes->size(); ++i)
	{
		if (nodes->at(i)->getString("name", "") != "K2_twokeys")
			continue;
		found = true;
		const NLGLTF::CJsonValue *t = nodes->at(i)->get("translation");
		ASSERT_TRUE(t && t->size() == 3) << "no translation";
		EXPECT_EQ(1.0, t->at(0)->asDouble());
	}
	EXPECT_TRUE(found);

	SConversion at50;
	convert("", PIPELINE_MAX_TEST_KEYED_50, scratch, "at50", at50, "--frame 50");
	EXPECT_EQ(0, at50.ExitCode) << at50.Output;
	ASSERT_TRUE(at50.Written) << at50.Output;
	extras = at50.Doc.get("asset") ? at50.Doc.get("asset")->get("extras") : nullptr;
	ASSERT_TRUE(extras != nullptr);
	EXPECT_EQ(NLGLTF::FileTimeLayout, extras->getInt("nel_layout", 0));
	EXPECT_EQ(8000, extras->getInt("nel_time", -1));

	SConversion at25;
	convert("", PIPELINE_MAX_TEST_KEYED_50, scratch, "at25", at25, "--frame 25");
	EXPECT_EQ(0, at25.ExitCode) << at25.Output;
	ASSERT_TRUE(at25.Written) << at25.Output;
	extras = at25.Doc.get("asset") ? at25.Doc.get("asset")->get("extras") : nullptr;
	ASSERT_TRUE(extras != nullptr);
	EXPECT_EQ(4000, extras->getInt("nel_time", -1));
	nodes = at25.Doc.get("nodes");
	found = false;
	for (size_t i = 0; nodes && i < nodes->size(); ++i)
	{
		if (nodes->at(i)->getString("name", "") != "K2_twokeys")
			continue;
		found = true;
		const NLGLTF::CJsonValue *t = nodes->at(i)->get("translation");
		ASSERT_TRUE(t && t->size() == 3) << "no translation";
		EXPECT_EQ(1.3125, t->at(0)->asDouble());
	}
	EXPECT_TRUE(found);

	// a frame that is no whole number of frames is a usage error
	SConversion bad;
	convert("", PIPELINE_MAX_TEST_KEYED_50, scratch, "bad", bad, "--frame 2.5");
	EXPECT_EQ(2, bad.ExitCode) << bad.Output;
	EXPECT_NE(std::string::npos, bad.Output.find("--frame takes a whole number of frames, 0 or more, not '2.5'")) << bad.Output;
	EXPECT_FALSE(bad.Written);
}

TEST(CUTMaxGltfConverter, APathThatMixesSeparatorsNamesTheGltfAfterTheFile)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "a '\\' separates the folders of a path on Windows only";
#else
	CScratchDir scratch("max_gltf_converter_mixed_separators");
	const std::string folder = scratch.mkdir("in");
	ASSERT_TRUE(NLMISC::CFile::copyFile(folder + "street.max", s_Street));
	const std::string outDir = scratch.mkdir("out");
	std::string output;
	const int exitCode = NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "\"" + scratch.dir() + "in\\street.max\" \"" + outDir + "\"", output);
	// (Box02 of the sample fails the run: ANodeWhoseObjectIsNotReadAsAMeshFailsTheRun)
	EXPECT_EQ(1, exitCode) << output;
	EXPECT_EQ(std::string::npos, output.find("cannot write")) << output;
	EXPECT_NE(std::string::npos, output.find("ERROR: " + folder + "street.max: node 'Box02': its shape is not carried")) << output;
	EXPECT_FALSE(readBytes(outDir + "street.gltf").empty()) << output;
#endif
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

// Six nodes of a copy of ma_hof_armor01.max whose NeL Materials do not hold the block 'slot6' (editedWithoutSlot6) have a
// material that is not read (its stored data does not match the definition the file stores); MA_HOF_visage is flagged
// not to export, and the other five are flagged so in the copy: the shape exporter is asked to write none of them and
// does not fail, and neither does the converter, which says each with a SKIP line
TEST_F(CUTMaxGltfConverterCorpus, AMaterialThatIsNotReadOfANodeASwitchKeepsOutDoesNotFailTheRun)
{
	CScratchDir scratch("max_gltf_converter_unread_switched_off");
	const char *switchedOff[] = { "MA_HOF_armor01_gilet", "MA_HOF_armor01_bottes", "MA_HOF_armor01_pantabottes", "MA_HOF_armor01_armpad", "MA_HOF_armor01_hand" };
	std::vector<SPropEdit> edits;
	for (const char *node : switchedOff)
		edits.push_back(SPropEdit(node, "instance.dont_export", CPropValue::fromBool(true)));
	const std::string copy = editedWithoutSlot6(scratch, "stuff/matis/agents/actors/female/ma_hof_armor01.max", "ma_hof_armor01.max", edits);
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

// The nodes of the copy of ma_hof_armor01.max without the block 'slot6' the shape exporter is asked to write with a material
// that is not read, MA_HOF_armor01_gilet flagged for its default animation as well: the shape exporter fails its run, and so
// does the converter, with an error line for each node and one for the default animation, each naming the file
TEST_F(CUTMaxGltfConverterCorpus, AMaterialThatIsNotReadFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_unread");
	const std::string copy = editedWithoutSlot6(scratch, "stuff/matis/agents/actors/female/ma_hof_armor01.max", "ma_hof_armor01.max",
	    std::vector<SPropEdit>(1, SPropEdit("MA_HOF_armor01_gilet", "animation.automatic", CPropValue::fromBool(true))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	for (const char *node : { "MA_HOF_armor01_gilet", "MA_HOF_armor01_bottes", "MA_HOF_armor01_pantabottes", "MA_HOF_armor01_armpad", "MA_HOF_armor01_hand" })
		EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node '" + node + "': it is not carried: its material 'Material #25' is not read: ")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'MA_HOF_armor01_gilet': its default animation is not carried: its material 'Material #25' "
	                                                              "is not read: "))
	    << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'MA_HOF_visage': its material 'Material #45' is not read: ")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_FALSE(c.hasMesh("MA_HOF_armor01_gilet"));
}

// The copy of ma_hof_armor01.max without the block 'slot6' with four of the nodes whose material is not read flagged not
// to export, and the fifth, MA_HOF_armor01_hand, a LOD node of MA_HOF_visage: no node that lists it gives a shape (the
// switch of MA_HOF_visage keeps it out), so the shape exporter is not asked for it, and the converter says with a SKIP line
// that it is not carried for the material of the node that lists it
TEST_F(CUTMaxGltfConverterCorpus, ALodNodeOfANodeASwitchKeepsOutIsSaidWithASkipLine)
{
	CScratchDir scratch("max_gltf_converter_unread_lod_switched_off");
	std::vector<SPropEdit> edits;
	for (const char *node : { "MA_HOF_armor01_gilet", "MA_HOF_armor01_bottes", "MA_HOF_armor01_pantabottes", "MA_HOF_armor01_armpad" })
		edits.push_back(SPropEdit(node, "instance.dont_export", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("MA_HOF_visage", "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, "MA_HOF_armor01_hand"))));
	const std::string copy = editedWithoutSlot6(scratch, "stuff/matis/agents/actors/female/ma_hof_armor01.max", "ma_hof_armor01.max", edits);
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

// pr_web.max converts without an error; with Pr_Web renamed with a '\' its shape file cannot be named: the shape exporter
// fails its run, and so does the converter, for that alone
TEST_F(CUTMaxGltfConverterCorpus, ANodeNameThatCannotNameItsShapeFileFailsAnOtherwiseGoodRun)
{
	CScratchDir scratch("max_gltf_converter_unusable_name_alone");
	const std::string copy = scratch.dir() + "pr_web.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(copy, m_Graphics + "landscape/microveget/primes_racines/pr_web.max"));
	{
		SConversion c;
		convert(m_Graphics, copy, scratch, "before", c);
		ASSERT_EQ(0, c.ExitCode) << c.Output;
	}
	std::string why;
	ASSERT_TRUE(renameNode(copy, "Pr_Web", "Pr\\Web", why)) << why;
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'Pr\\Web': its name cannot name its shape file (it holds '\\', which a file name cannot hold "
	                                                              "on every system): rename the node\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("Pr\\Web"));
}

// Dummy01 of pr_web.max flagged for its default animation and renamed with a '\': the shape exporter fails its run on a
// name that cannot name the file of that animation, and so does the converter, which carries the animation
TEST_F(CUTMaxGltfConverterCorpus, ANodeNameThatCannotNameItsAnimationFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_unusable_anim_name");
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max",
	    std::vector<SPropEdit>(1, SPropEdit("Dummy01", "animation.automatic", CPropValue::fromBool(true))));
	{
		SConversion c;
		convert(m_Graphics, copy, scratch, "before", c);
		ASSERT_EQ(0, c.ExitCode) << c.Output;
	}
	std::string why;
	ASSERT_TRUE(renameNode(copy, "Dummy01", "Dum\\y01", why)) << why;
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'Dum\\y01': its name cannot name the file of its default animation (it holds '\\', which a "
	                                                              "file name cannot hold on every system): rename the node\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_shape_anims", names));
	EXPECT_EQ(std::vector<std::string>(1, "Dum\\y01"), names);
}

// ma_annexe_debris1 of ma_mairie_annexe.max listing ma_annexe_col_int, with the Boolean object it was made with, and then
// ma_annexe_Omni08, with ma_annexe_Omni09 renamed ma_annexe_Omni08: a LOD list that names a name several nodes have; the
// shape exporter builds no shape of the node and fails its run, and so does the converter, which carries the node; the LOD
// node before that name whose mesh is not read keeps its SKIP line
TEST_F(CUTMaxGltfConverterCorpus, ALodListThatNamesANameSeveralNodesHaveFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_ambiguous_lod");
	std::vector<std::string> lods;
	lods.push_back("ma_annexe_col_int");
	lods.push_back("ma_annexe_Omni08");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("ma_annexe_col_int", "collision.mesh", CPropValue::fromBool(false)));
	edits.push_back(SPropEdit("ma_annexe_debris1", "lod.names", CPropValue::fromStringList(lods)));
	const std::string copy = editedWithBoolean(scratch, "stuff/matis/decors/constructions/ma_mairie_annexe.max", "ma_mairie_annexe.max", "ma_annexe_col_int", edits);
	std::string why;
	ASSERT_TRUE(renameNode(copy, "ma_annexe_Omni09", "ma_annexe_Omni08", why)) << why;
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'ma_annexe_debris1': its shape is not built: its LOD list names 'ma_annexe_Omni08', and 2 "
	                                                              "nodes of the scene have that name (the ASSET ERROR of this node says which); the glTF carries "
	                                                              "the node as the .max file holds it\n"))
	    << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("SKIP gltf 'ma_annexe_col_int': its object is not read as a mesh")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_TRUE(c.hasMesh("ma_annexe_debris1"));
}

// ma_annexe_col_int of ma_mairie_annexe.max with the Boolean object it was made with, as a mesh of its own (not a collision
// mesh, not flagged not to export) with the light ma_annexe_Omni03 in its LOD list: the shape exporter reads neither as a
// mesh, builds no shape of the node and fails its run; the converter carries no level of it, and fails as well, with each
// level and why
TEST_F(CUTMaxGltfConverterCorpus, AMultiLodShapeWithNoLevelCarriedFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_no_level");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("ma_annexe_col_int", "collision.mesh", CPropValue::fromBool(false)));
	edits.push_back(SPropEdit("ma_annexe_col_int", "instance.dont_export", CPropValue::fromBool(false)));
	edits.push_back(SPropEdit("ma_annexe_col_int", "lod.names", CPropValue::fromStringList(std::vector<std::string>(1, "ma_annexe_Omni03"))));
	const std::string copy = editedWithBoolean(scratch, "stuff/matis/decors/constructions/ma_mairie_annexe.max", "ma_mairie_annexe.max", "ma_annexe_col_int", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": node 'ma_annexe_col_int': its shape is not carried: no level of it is: its own level: its object "
	                                                              "is not read as a mesh (object:(0x51db4f2f, 0x1c596b1a)); its LOD 'ma_annexe_Omni03': its object "
	                                                              "is not read as a mesh"))
	    << c.Output;
	EXPECT_EQ(std::string::npos, c.Output.find("SKIP gltf 'ma_annexe_col_int'")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	EXPECT_FALSE(c.hasMesh("ma_annexe_col_int"));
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

// FY_S2_palmtreeA_X of fy_s2_palmtree_a.max flagged as a vegetable (and as an exterior collision mesh, which gives no
// shape and no collision mesh) and renamed with a '\': the veget tool fails its run on a name that cannot name its file, and
// so does the converter, which carries the vegetable, with the file, the name and why
TEST_F(CUTMaxGltfConverterCorpus, AVegetableNameThatCannotNameItsFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_veget_name");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("FY_S2_palmtreeA_X", "vegetable.enabled", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("FY_S2_palmtreeA_X", "collision.exterior", CPropValue::fromBool(true)));
	const std::string copy = edited(scratch, "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max", "fy_s2_palmtree_a.max", edits);
	{
		SConversion c;
		convert(m_Graphics, copy, scratch, "before", c);
		ASSERT_EQ(0, c.ExitCode) << c.Output;
	}
	std::string why;
	ASSERT_TRUE(renameNode(copy, "FY_S2_palmtreeA_X", "FY_S2_palm\\reeA_X", why)) << why;
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": veget 'FY_S2_palm\\reeA_X': its name cannot name its file (it holds '\\', which a file name "
	                                                              "cannot hold on every system): rename the node\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_vegets", names));
	EXPECT_EQ(std::vector<std::string>(1, "FY_S2_palm\\reeA_X"), names);
}

// TR_MO_sagass_selle of tr_mo_sagass_selle_lod.max (its character LOD) flagged as an exterior collision mesh, which gives no
// shape and no collision mesh, and renamed with a '\': the clod tool fails its run on a name that cannot name its file, and
// so does the converter, which carries the character LOD, with the file, the name and why
TEST_F(CUTMaxGltfConverterCorpus, ACharacterLodNameThatCannotNameItsFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_clod_name");
	const std::string copy = edited(scratch, "stuff/lod_actors/lod_fauna/tr_mo_sagass_selle_lod.max", "tr_mo_sagass_selle_lod.max",
	    std::vector<SPropEdit>(1, SPropEdit("TR_MO_sagass_selle", "collision.exterior", CPropValue::fromBool(true))));
	{
		SConversion c;
		convert(m_Graphics, copy, scratch, "before", c);
		ASSERT_EQ(0, c.ExitCode) << c.Output;
	}
	std::string why;
	ASSERT_TRUE(renameNode(copy, "TR_MO_sagass_selle", "TR_MO_sa\\ass_selle", why)) << why;
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": clod 'TR_MO_sa\\ass_selle': its name cannot name its file (it holds '\\', which a file name "
	                                                              "cannot hold on every system): rename the node\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_clods", names));
	EXPECT_EQ(std::vector<std::string>(1, "TR_MO_sa\\ass_selle"), names);
}

// Pr_Web of pr_web.max flagged as a collision mesh of the instance group 'pr\web': the collision tool fails its run on a
// group name that cannot name its file, and so does the converter, which carries the collision mesh, with the file, the
// name and why
TEST_F(CUTMaxGltfConverterCorpus, ACollisionGroupNameThatCannotNameItsFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_cmb_name");
	std::vector<SPropEdit> edits;
	edits.push_back(SPropEdit("Pr_Web", "collision.mesh", CPropValue::fromBool(true)));
	edits.push_back(SPropEdit("Pr_Web", "instance.group", CPropValue::fromString("pr\\web")));
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max", edits);
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": instance group 'pr\\web': its name cannot name its collision file (it holds '\\', which a file "
	                                                              "name cannot hold on every system): rename it on its nodes\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_cmbs", names));
	EXPECT_EQ(std::vector<std::string>(1, "pr\\web"), names);
}

// Pr_Web of pr_web.max in the instance group 'pr\web': the instance group tool fails its run on a group name that cannot
// name its file, and so does the converter, which carries the group, with the file, the name and why
TEST_F(CUTMaxGltfConverterCorpus, AnInstanceGroupNameThatCannotNameItsFileFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_ig_name");
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max",
	    std::vector<SPropEdit>(1, SPropEdit("Pr_Web", "instance.group", CPropValue::fromString("pr\\web"))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "out", c);
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + copy + ": instance group 'pr\\web': its name cannot name its file (it holds '\\', which a file name "
	                                                              "cannot hold on every system): rename it on its nodes\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_igs", names));
	EXPECT_EQ(std::vector<std::string>(1, "pr\\web"), names);
}

// The instance groups of a ligo brick are those of the ligo process, whose export script names each in lower case:
// zonematerial-converted-154_dz.max carries converted-154_dz and fy_oasis_inn_a, which its nodes name converted-154_DZ
// and FY_Oasis_inn_A, and its collision mesh keeps the name of the nodes, as that process writes it. The ig process,
// which takes no brick, names the groups of an ordinary scene as its nodes do, and so does the converter for a file that
// is no brick (a copy of pr_web.max with Pr_Web in the group Pr_Web_Group)
TEST_F(CUTMaxGltfConverterCorpus, TheInstanceGroupsOfALigoBrickHaveTheNamesTheLigoProcessGivesThem)
{
	CScratchDir scratch("max_gltf_converter_ig_names");
	{
		SConversion c;
		convert(m_Graphics, m_Graphics + "landscape/ligo/desert/max/zonematerial-converted-154_dz.max", scratch, "brick", c);
		ASSERT_TRUE(c.Written) << c.Output;
		std::vector<std::string> names;
		EXPECT_TRUE(c.listNames("nel_igs", names));
		std::sort(names.begin(), names.end());
		std::vector<std::string> expected;
		expected.push_back("converted-154_dz");
		expected.push_back("fy_oasis_inn_a");
		EXPECT_EQ(expected, names);
		EXPECT_TRUE(c.listNames("nel_cmbs", names));
		EXPECT_EQ(std::vector<std::string>(1, "FY_Oasis_inn_A"), names);
	}
	const std::string copy = edited(scratch, "landscape/microveget/primes_racines/pr_web.max", "pr_web.max",
	    std::vector<SPropEdit>(1, SPropEdit("Pr_Web", "instance.group", CPropValue::fromString("Pr_Web_Group"))));
	SConversion c;
	convert(m_Graphics, copy, scratch, "scene", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_TRUE(c.listNames("nel_igs", names));
	EXPECT_EQ(std::vector<std::string>(1, "Pr_Web_Group"), names);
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

// The same transition with a temporary folder that does not exist: the zone flow of the converter cannot make the folder
// of its run, says the path and the remedy, and the converter carries no zone and fails its run (a fault of the run, not
// of the file)
TEST_F(CUTMaxGltfConverterCorpus, ALigoZoneFlowWithoutAFolderOfItsRunFailsTheRun)
{
	CScratchDir scratch("max_gltf_converter_zone_no_folder");
	const std::string temp = scratch.dir() + "missing/";
	SConversion c;
	{
		CScopedEnvironment tempVariable("TEMP", temp), tmpVariable("TMP", temp);
		convert(m_Graphics, m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max", scratch, "out", c);
	}
	EXPECT_EQ(1, c.ExitCode) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: ligo zone flow: cannot create " + temp + "pipeline_max_export_gltf_zone.")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find(": set TEMP to a folder that exists and that this account can write to\n")) << c.Output;
	EXPECT_NE(std::string::npos, c.Output.find("ERROR: " + m_Graphics + "landscape/ligo/desert/max/zonetransition-desert-hautdesert-desert_hautdesert.max: the ligo "
	                                                                    "zones of the file are not in the glTF (the lines above say why)\n"))
	    << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	EXPECT_FALSE(c.listNames("nel_zones", names));
}

// A ligo brick with its patch and a copy of it under an Edit Mesh modifier, which gives a mesh: the export script selects
// the patches by the class the modifiers give, so the copy is no patch of the brick; the zone tool builds the zone of the
// patch, and the converter carries it
TEST_F(CUTMaxGltfConverterCorpus, ALigoBrickWithACopyOfItsPatchUnderAnEditMeshCarriesTheZoneOfThePatch)
{
	CScratchDir scratch("max_gltf_converter_zone_edit_mesh");
	const std::string file = m_Graphics + "landscape/ligo/lacustre/max/zonematerial-converted-202_dy.max";
	SConversion c;
	convert(m_Graphics, file, scratch, "out", c);
	EXPECT_EQ(0, c.ExitCode) << c.Output;
	EXPECT_EQ(std::string::npos, c.Output.find("multiple NelPatchMesh")) << c.Output;
	ASSERT_TRUE(c.Written) << c.Output;
	std::vector<std::string> names;
	ASSERT_TRUE(c.listNames("nel_zones", names)) << c.Output;
	bool zone = false;
	for (size_t i = 0; i < names.size(); ++i)
		zone = zone || names[i].find("converted-202_dy.zone") != std::string::npos;
	EXPECT_TRUE(zone) << c.Output;
}

/* end of file */
