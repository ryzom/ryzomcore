/**
 * \file ut_max_tool_arguments.test.cpp
 * \brief The command lines of the export tools, run as the scripts and the build pipeline run them: an option a tool does
 * not know, an option given without its value, an input or an output missing, an argument too many are usage errors
 * (exit code 2, a line that names the argument, nothing read or written); --help and -h print the usage text on the
 * standard output (exit code 0). The inputs are the test scene of the repository and copies of it in scratch folders.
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
#include <nel/misc/algo.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <map>
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"
#include "ut_max_edit_copy.h"
#include "../3d/pipeline_max/stored_paths.h"
#include "../3d/pipeline_max/builtin/storage/app_data.h"
#include "../3d/pipeline_max_export_common/tool_contracts.h"

using NLUTPIPELINE::CScratchDir;

namespace {

std::string quoted(const std::string &s)
{
	return "\"" + s + "\"";
}

/// The bytes of a file
std::string bytesOf(const std::string &path)
{
	std::string bytes;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
		return bytes;
	char buffer[4096];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		bytes.append(buffer, n);
	fclose(f);
	return bytes;
}

/// The number of files under a folder
size_t filesUnder(const std::string &dir)
{
	std::vector<std::string> files;
	NLMISC::CPath::getPathContent(dir, true, false, true, files);
	return files.size();
}

/// The cases of one tool. Its command line is the program, then the arguments of a run; "{in}" stands for an input (a
/// copy of the test scene), "{in2}" for a second copy, "{out}" for the output (a folder or a file in the folder "out" of
/// the scratch folder, which is empty before each run)
class CToolCases
{
public:
	CToolCases(const char *program, const char *tool, const std::string &scratchName)
	    : m_Program(program)
	    , m_Tool(tool)
	    , m_Scratch(scratchName)
	{
		m_In = m_Scratch.dir() + "in.max";
		m_In2 = m_Scratch.dir() + "in2.max";
		NLMISC::CFile::copyFile(m_In, PIPELINE_MAX_TEST_SCENE);
		NLMISC::CFile::copyFile(m_In2, PIPELINE_MAX_TEST_SCENE);
		m_Scene = bytesOf(PIPELINE_MAX_TEST_SCENE);
	}

	/// Runs the tool with the arguments (each quoted); returns its exit code, the output in output
	int run(const std::vector<std::string> &args, std::string &output)
	{
		NLUTPIPELINE::removeTree(m_Scratch.dir() + "out");
		m_Scratch.mkdir("out");
		std::string line;
		for (size_t i = 0; i < args.size(); ++i)
		{
			std::string a = args[i];
			NLMISC::strFindReplace(a, "{in}", m_In);
			NLMISC::strFindReplace(a, "{in2}", m_In2);
			NLMISC::strFindReplace(a, "{out}", m_Scratch.dir() + "out");
			line += (i ? " " : "") + quoted(a);
		}
		output.clear();
		return NLUTPIPELINE::runProgram(m_Program, line, output);
	}

	/// A usage error: exit code 2, the line said, nothing written into the output folder, the inputs as they were
	void expectUsageError(const std::vector<std::string> &args, const std::string &said)
	{
		std::string output;
		EXPECT_EQ(2, run(args, output)) << m_Tool << ": " << output;
		EXPECT_NE(std::string::npos, output.find(said)) << m_Tool << ": " << output;
		EXPECT_EQ(0u, filesUnder(m_Scratch.dir() + "out")) << m_Tool << ": " << output;
		EXPECT_TRUE(bytesOf(m_In) == m_Scene && bytesOf(m_In2) == m_Scene) << m_Tool << ": an input is written over: " << output;
	}

	/// The line of an unknown option, of an option without its value, of an argument too many, of an option after the input
	/// of a tool that takes its options first
	std::string unknown(const std::string &option) const { return "ERROR: unknown option '" + option + "' (" + m_Tool + " --help lists what it takes)\n"; }
	std::string withoutValue(const std::string &option) const { return "ERROR: the option '" + option + "' is given without its value (" + m_Tool + " --help lists what it takes)\n"; }
	std::string unexpected(const std::string &arg) const { return "ERROR: unexpected argument '" + arg + "' (" + m_Tool + " --help lists what it takes)\n"; }
	std::string afterInput(const std::string &option) const { return "ERROR: the option '" + option + "' is given after the input: " + m_Tool + " takes its options first (--help lists them)\n"; }
	std::string outPath(const std::string &rel = std::string()) const { return m_Scratch.dir() + "out" + rel; }
	const std::string &in2() const { return m_In2; }

	/// The cases every tool has: normal is a command line the tool takes (with {in} and {out}); an option it does not know
	/// before it, nothing, --help and -h
	void expectCommonCases(const std::vector<std::string> &normal)
	{
		// an option the tool does not know
		std::vector<std::string> args(1, "--bogus-option");
		args.insert(args.end(), normal.begin(), normal.end());
		expectUsageError(args, unknown("--bogus-option"));
		// nothing: the usage text
		expectUsageError(std::vector<std::string>(), std::string("usage: ") + m_Tool);
		// --help and -h: the usage text on the standard output, exit code 0
		const char *help[] = { "--help", "-h" };
		for (size_t h = 0; h < 2; ++h)
		{
			std::string output;
			EXPECT_EQ(0, run(std::vector<std::string>(1, help[h]), output)) << m_Tool << " " << help[h] << ": " << output;
			EXPECT_NE(std::string::npos, output.find(std::string("usage: ") + m_Tool)) << m_Tool << " " << help[h] << ": " << output;
			EXPECT_NE(std::string::npos, output.find("exit codes: 0 ")) << m_Tool << " " << help[h] << ": " << output;
			EXPECT_NE(std::string::npos, output.find(", 2 usage error")) << m_Tool << " " << help[h] << ": " << output;
		}
	}

private:
	std::string m_Program;
	std::string m_Tool;
	CScratchDir m_Scratch;
	std::string m_In;
	std::string m_In2;
	std::string m_Scene;
};

std::vector<std::string> argsOf(const char *a0, const char *a1 = NULL, const char *a2 = NULL, const char *a3 = NULL)
{
	std::vector<std::string> args;
	const char *all[] = { a0, a1, a2, a3 };
	for (size_t i = 0; i < 4 && all[i]; ++i)
		args.push_back(all[i]);
	return args;
}

} /* anonymous namespace */

#ifdef PMB_CMB_EXPORTER
// The collision export: an option it does not know is not taken for the input (it was: "not an OLE compound file:
// --ps-path"), nor an option given last for nothing, nor a third argument
TEST(CUTMaxToolArguments, TheCollisionExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_CMB_EXPORTER, "pipeline_max_export_cmb", "max_tool_args_cmb");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("--ps-path", "x", "{in}", "{out}"), tool.unknown("--ps-path"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--frame"), tool.withoutValue("--frame"));
	tool.expectUsageError(argsOf("--ligo", "{in}", "{out}", "--db"), tool.withoutValue("--db"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
	tool.expectUsageError(argsOf("--frame", "x", "{in}", "{out}"), "--frame takes a whole number of frames, 0 or more, not 'x'");
}
#endif

#ifdef PMB_IG_EXPORTER
// The instance group export, which takes its options before the input: an option it does not know is not taken for the
// input (it was: "not an OLE compound file: --ps-path"), nor are an option and an argument after the inputs passed over;
// --ligo and --dump take the input alone
TEST(CUTMaxToolArguments, TheInstanceGroupExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_IG_EXPORTER, "pipeline_max_export_ig", "max_tool_args_ig");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("--ps-path", "x", "{in}", "{out}"), tool.unknown("--ps-path"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--frame", "0"), tool.afterInput("--frame"));
	tool.expectUsageError(argsOf("--db"), tool.withoutValue("--db"));
	tool.expectUsageError(argsOf("--ligo"), tool.withoutValue("--ligo"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
	tool.expectUsageError(argsOf("--ligo", "{out}", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("--dump", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("--compare", "{in}", "{in2}", "--mask-everything"), tool.unknown("--mask-everything"));
	tool.expectUsageError(argsOf("--info", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("--frame", "x", "{in}", "{out}"), "--frame takes a whole number of frames, 0 or more, not 'x'");
}
#endif

// The PACS primitive export: a second input is not taken for the output (it was: the primitives written over it)
TEST(CUTMaxToolArguments, ThePacsPrimitiveExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_PACS_EXPORTER, "pipeline_max_export_pacs_prim", "max_tool_args_pacs_prim");
	tool.expectCommonCases(argsOf("{in}", "{out}/x.pacs_prim"));
	tool.expectUsageError(argsOf("{in}", "{out}/x.pacs_prim", "--frame"), tool.withoutValue("--frame"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}/x.pacs_prim"), tool.unexpected(tool.outPath("/x.pacs_prim")));
}

#ifdef PMB_SWT_EXPORTER
// The skeleton weight template export, which takes no option: a second input is not taken for the output (it was: the
// template written over it)
TEST(CUTMaxToolArguments, TheSkeletonWeightExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_SWT_EXPORTER, "pipeline_max_export_swt", "max_tool_args_swt");
	tool.expectCommonCases(argsOf("{in}", "{out}/x.swt"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}/x.swt"), tool.unexpected(tool.outPath("/x.swt")));
}
#endif

#ifdef PMB_ANIM_EXPORTER
// The animation export, which takes its options before the input: an option it does not know is not taken for the input,
// a second input is not taken for the output (it was: the animation written over it); its modes take their arguments
TEST(CUTMaxToolArguments, TheAnimationExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_ANIM_EXPORTER, "pipeline_max_export_anim", "max_tool_args_anim");
	tool.expectCommonCases(argsOf("{in}", "{out}/x.anim"));
	tool.expectUsageError(argsOf("{in}", "{out}/x.anim", "--bip", "x.bip"), tool.afterInput("--bip"));
	tool.expectUsageError(argsOf("--bip"), tool.withoutValue("--bip"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}/x.anim"), tool.unexpected(tool.outPath("/x.anim")));
	tool.expectUsageError(argsOf("--diff-rig", "{in}", "{in2}"),
	    "ERROR: the option '--diff-rig' is given without the arguments it takes (pipeline_max_export_anim --help lists what it takes)\n");
	tool.expectUsageError(argsOf("--dump-rig", "{in}", "{out}/x.txt", "{in2}"), tool.unexpected(tool.in2()));
}
#endif

#ifdef PMB_SKEL_EXPORTER
// The skeleton export, which takes its options before the input: an option it does not know is not taken for the input, a
// second input is not taken for the output (it was: the skeleton written over it)
TEST(CUTMaxToolArguments, TheSkeletonExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_SKEL_EXPORTER, "pipeline_max_export_skel", "max_tool_args_skel");
	tool.expectCommonCases(argsOf("{in}", "{out}/x.skel"));
	tool.expectUsageError(argsOf("{in}", "{out}/x.skel", "--frame", "0"), tool.afterInput("--frame"));
	tool.expectUsageError(argsOf("--frame"), tool.withoutValue("--frame"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}/x.skel"), tool.unexpected(tool.outPath("/x.skel")));
	tool.expectUsageError(argsOf("--frame", "x", "{in}", "{out}/x.skel"), "--frame takes a whole number of frames, 0 or more, not 'x'");
}
#endif

// The tools that took an option they do not know for the input or the output, then refused the argument past those (a
// usage error that named another argument), and gave no help: the shape export (its modes too), the character LOD and
// vegetable exports, the glTF converter
TEST(CUTMaxToolArguments, TheShapeExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_SHAPE_EXPORTER, "pipeline_max_export_shape", "max_tool_args_shape");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--coarse-out"), tool.withoutValue("--coarse-out"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
	tool.expectUsageError(argsOf("--compare", "{in}"),
	    "ERROR: the option '--compare' is given without the two shape files it takes (pipeline_max_export_shape --help lists what it takes)\n");
	tool.expectUsageError(argsOf("--compare", "{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
	tool.expectUsageError(argsOf("--dump-mesh", "{in}", "{in2}"), tool.unexpected(tool.in2()));
}

#ifdef PMB_CLOD_EXPORTER
TEST(CUTMaxToolArguments, TheCharacterLodExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_CLOD_EXPORTER, "pipeline_max_export_clod", "max_tool_args_clod");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--db"), tool.withoutValue("--db"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
}
#endif

#ifdef PMB_VEGET_EXPORTER
TEST(CUTMaxToolArguments, TheVegetableExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_VEGET_EXPORTER, "pipeline_max_export_veget", "max_tool_args_veget");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--path-alias"), tool.withoutValue("--path-alias"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
}
#endif

#ifdef PMB_ZONE_EXPORTER
// The zone export, which takes every argument that starts with '-' for an option: --help was an unknown option, an option
// given last was said unknown, a frame that is not one and an option it does not know ended it with exit code 1, and of two
// inputs it read the last
TEST(CUTMaxToolArguments, TheZoneExportRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_ZONE_EXPORTER, "pipeline_max_export_zone", "max_tool_args_zone");
	tool.expectCommonCases(argsOf("--zone", "{out}/x.zone", "{in}"));
	tool.expectUsageError(argsOf("-x", "--zone", "{out}/x.zone", "{in}"), tool.unknown("-x"));
	tool.expectUsageError(argsOf("--zone", "{out}/x.zone", "{in}", "--frame"), tool.withoutValue("--frame"));
	tool.expectUsageError(argsOf("--zone", "{out}/x.zone", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("--ligo", "{out}", "--zone", "{out}/x.zone"), "usage: pipeline_max_export_zone");
	std::vector<std::string> both = argsOf("--ligo", "{out}", "--zone", "{out}/x.zone");
	both.push_back("{in}");
	tool.expectUsageError(both, "ERROR: --ligo and --zone are two exports of a file: give one (pipeline_max_export_zone --help lists what it takes)\n");
	tool.expectUsageError(argsOf("--frame", "x", "--zone", "{out}/x.zone"), "--frame takes a whole number of frames, 0 or more, not 'x'");
}
#endif

#ifdef PMB_TOOL_PIPELINE_MAX_NODE_PROPS
// The node property tool: an option and an unknown command were refused with the usage text alone, an option where a file
// goes was read as the file, an argument past those of keys was passed over; --help printed the usage text as an error
TEST(CUTMaxToolArguments, TheNodePropertyToolRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_NODE_PROPS, "pipeline_max_node_props", "max_tool_args_node_props");
	tool.expectCommonCases(argsOf("references", "{in}"));
	tool.expectUsageError(argsOf("list", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("references", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("keys", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("frobnicate", "{in}"), "ERROR: unknown command 'frobnicate' (pipeline_max_node_props --help lists what it takes)\n");
}
#endif

#ifdef PMB_TOOL_PIPELINE_MAX_NODE_MESH
// The node mesh tool: its usage errors, and what it refuses in the file, the node or the text of the mesh (exit code 1, the
// error line names the file it is in, no file written)
TEST(CUTMaxToolArguments, TheNodeMeshToolRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_NODE_MESH, "pipeline_max_node_mesh", "max_tool_args_node_mesh");
	tool.expectCommonCases(argsOf("get", "{in}", "col_int"));
	tool.expectUsageError(argsOf("frobnicate", "{in}"), "ERROR: unknown command 'frobnicate' (pipeline_max_node_mesh --help lists what it takes)\n");
	tool.expectUsageError(argsOf("get", "--bogus-option", "col_int"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("get", "{in}", "col_int", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("get", "{in}"), "usage: pipeline_max_node_mesh");
	tool.expectUsageError(argsOf("set", "{in}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("set", "{in}", "{out}/a.max", "col_int"), "usage: pipeline_max_node_mesh");
	std::vector<std::string> args = argsOf("set", "{in}", "{in}", "col_int");
	args.push_back("{in2}");
	tool.expectUsageError(args, "ERROR: the edit is written to another file than '");

	CScratchDir scratch("max_tool_args_node_mesh_texts");
	const std::string good = scratch.write("good.txt", "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 2 0 0 1 1 1\n");
	const std::string bad = scratch.write("bad.txt", "node_mesh 1 3 1\nv 0 0 0 0\nv 1 1 0 0\nv 2 0 1 0\nf 0 0 1 3 0 0 1 1 1\n");
	const std::string none = scratch.dir() + "none.txt";
	const struct
	{
		const char *Node;
		std::string Mesh;
		std::string Said;
	} cases[] = {
		{ "col_int", bad, "ERROR: " + bad + ": the face 0 has the vertex 3, the mesh has 3 (0 to 2)\n" },
		{ "col_int", none, "ERROR: " + none + ": " },
		{ "no_such_node", good, ": no node is named 'no_such_node': give the name as the scene has it\n" },
		{ "Col_Int", good, ": no node is named 'Col_Int' (there is a 'col_int')\n" },
		{ "dupname", good, ": 2 nodes are named 'dupname', and one is needed: rename the others in the modelling program\n" },
		{ "light_omni", good, ": the node 'light_omni' is not given the mesh: the object of the node (Omni) is no geometry" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		std::string output;
		args = argsOf("set", "{in}", "{out}/a.max", cases[i].Node);
		args.push_back(cases[i].Mesh);
		EXPECT_EQ(1, tool.run(args, output)) << output;
		EXPECT_NE(std::string::npos, output.find(cases[i].Said)) << output;
		EXPECT_FALSE(NLMISC::CFile::fileExists(tool.outPath("/a.max"))) << output;
	}
	// get: a node whose object is no Editable Mesh, or one under a modifier
	std::string output;
	EXPECT_EQ(1, tool.run(argsOf("get", "{in}", "col_int"), output));
	EXPECT_NE(std::string::npos, output.find(": the object of the node 'col_int' is of the class Box: the mesh of an Editable Mesh without modifiers is written\n")) << output;
	// and the mesh is taken
	output.clear();
	args = argsOf("set", "{in}", "{out}/a.max", "col_int");
	args.push_back(good);
	EXPECT_EQ(0, tool.run(args, output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(tool.outPath("/a.max"))) << output;
}
#endif

#ifdef PMB_TOOL_PIPELINE_MAX_REWRITE_ASSETS
// The asset path tool: it took no argument, and rewrote the files below a folder named in its source whatever it was given;
// now that is the command tree alone, and the commands on one file say what they do not take
TEST(CUTMaxToolArguments, TheAssetPathToolRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_REWRITE_ASSETS, "pipeline_max_rewrite_assets", "max_tool_args_rewrite_assets");
	CScratchDir scratch("max_tool_args_rewrite_assets_db");
	const std::string db = scratch.dir();
	tool.expectCommonCases(argsOf("list", "--db", db.c_str(), "{in}"));
	tool.expectUsageError(argsOf("frobnicate", "{in}"), "ERROR: unknown command 'frobnicate' (pipeline_max_rewrite_assets --help lists what it takes)\n");
	tool.expectUsageError(argsOf("tree", "{in}"), "ERROR: unexpected argument '");
	tool.expectUsageError(argsOf("list", "{in}", "--db"), tool.withoutValue("--db"));
	tool.expectUsageError(argsOf("list", "--bogus-option", "{in}"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("list", "{in}", "{in2}"), tool.unexpected(tool.in2()));
	tool.expectUsageError(argsOf("share", "{in}"), "ERROR: share takes a file and the file it writes (pipeline_max_rewrite_assets --help lists what it takes)\n");
	tool.expectUsageError(argsOf("share", "{in}", "{in}"), "ERROR: the edit is written to another file than '");
	tool.expectUsageError(argsOf("share", "{in}", "{out}/a.max", "x"), tool.unexpected("x"));
	tool.expectUsageError(argsOf("textures", "{in}"), "ERROR: textures takes a file and the file it writes (pipeline_max_rewrite_assets --help lists what it takes)\n");
	tool.expectUsageError(argsOf("set", "{in}", "{out}/a.max", "a.ps"), "ERROR: set takes a stored path and its new path, one or more times (pipeline_max_rewrite_assets --help lists what it takes)\n");
}

// The asset path tool on the files of the particle systems and the interface files of the nodes. share stores the paths of
// the network share whose file the graphics folder has as paths of the graphics folder, leaves the one whose file is not
// there, with a warning, and writes nothing for a file without one to store; set stores one path in place of another, and
// refuses one no object stores and a new one that is no file of the graphics folder
TEST(CUTMaxToolArguments, TheAssetPathToolStoresThePathsOfTheShareAsPathsOfTheGraphicsFolder)
{
	using namespace PIPELINE::MAX;
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_REWRITE_ASSETS, "pipeline_max_rewrite_assets", "max_tool_args_rewrite_assets_share");
	CScratchDir scratch("max_tool_args_rewrite_assets_graphics");
	const std::string db = scratch.mkdir("graphics"), in = scratch.dir() + "in.max";
	scratch.write("graphics/sfx/buildings/braziera.ps", "a");
	scratch.write("graphics/stuff/interface.max", "b");
	{
		// ps_a on the share, its file there; ps_plain on the share, one folder too high; an interface file without its slashes
		CMaxDocument document;
		std::string why;
		ASSERT_TRUE(document.load(PIPELINE_MAX_TEST_SCENE, why)) << why;
		std::vector<SStoredPath> paths;
		CSceneClassContainer *container = document.scene()->container();
		for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
		{
			BUILTIN::CNodeImpl *node = dynamic_cast<BUILTIN::CNodeImpl *>(it->second);
			if (node && ucstring(node->userName()).toUtf8() == "col_int")
				ASSERT_TRUE(node->appData()->setScriptText(MeshInterfaceFileEntry, "amiga\\3d\\database\\stuff\\interface.max"));
		}
		storedPaths(document.scene(), paths);
		uint set = 0;
		for (size_t i = 0; i < paths.size(); ++i)
		{
			if (paths[i].Nodes == std::vector<std::string>(1, "ps_a"))
				set += setStoredPath(paths[i], "\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps", why) ? 1 : 0;
			else if (paths[i].Nodes == std::vector<std::string>(1, "ps_plain"))
				set += setStoredPath(paths[i], "\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps", why) ? 1 : 0;
		}
		ASSERT_EQ(2u, set) << why;
		ASSERT_TRUE(document.saveCopy(in, why)) << why;
	}
	std::string output;
	EXPECT_EQ(0, tool.run(argsOf("list", "--db", db.c_str(), in.c_str()), output)) << output;
	EXPECT_NE(std::string::npos, output.find("\tshare\t\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps\tps_a")) << output;
	EXPECT_NE(std::string::npos, output.find("\tmissing\t\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps\tps_plain")) << output;
	EXPECT_NE(std::string::npos, output.find("\tshare\tamiga\\3d\\database\\stuff\\interface.max\tcol_int")) << output;

	std::vector<std::string> args = argsOf("share", "--db", db.c_str(), in.c_str());
	args.push_back(scratch.dir() + "shared.max");
	output.clear();
	EXPECT_EQ(0, tool.run(args, output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: " + in + ": the path '\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps' (1 objects) stays as it is: the graphics folder '")) << output;
	output.clear();
	EXPECT_EQ(0, tool.run(argsOf("list", "--db", db.c_str(), (scratch.dir() + "shared.max").c_str()), output)) << output;
	EXPECT_NE(std::string::npos, output.find("\tgraphics\tR:\\graphics\\SFX\\buildings\\BrazierA.ps\tps_a")) << output;
	EXPECT_NE(std::string::npos, output.find("\tmissing\t\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps\tps_plain")) << output;
	EXPECT_NE(std::string::npos, output.find("\tgraphics\tR:\\graphics\\stuff\\interface.max\tcol_int")) << output;

	// nothing left to store: nothing written
	args = argsOf("share", "--db", db.c_str(), (scratch.dir() + "shared.max").c_str());
	args.push_back("{out}/again.max");
	output.clear();
	EXPECT_EQ(3, tool.run(args, output)) << output;
	EXPECT_NE(std::string::npos, output.find(": no path of the network share has its file in the graphics folder: nothing written\n")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(tool.outPath("/again.max"))) << output;

	const struct
	{
		const char *Stored, *New, *Said;
		int Code;
	} cases[] = {
		{ "\\\\Amiga\\3D\\Database\\SFX\\braziera.ps", "R:\\graphics\\SFX\\buildings\\BrazierA.ps", ": no particle system and no node stores the path '\\\\Amiga\\3D\\Database\\SFX\\braziera.ps'", 1 },
		{ "\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps", "R:\\graphics\\SFX\\BrazierA.ps", ": the new path 'R:\\graphics\\SFX\\BrazierA.ps' is no path of a file of the graphics folder '", 1 },
		{ "\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps", "\\\\Amiga\\3D\\Database\\SFX\\buildings\\BrazierA.ps", "' is no path of a file of the graphics folder '", 1 },
		{ "\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps", "R:\\graphics\\SFX\\buildings\\BrazierA.ps", "1\t\\\\Amiga\\3D\\Database\\SFX\\BrazierA.ps\tR:\\graphics\\SFX\\buildings\\BrazierA.ps\n", 0 },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		args = argsOf("set", "--db", db.c_str(), (scratch.dir() + "shared.max").c_str());
		args.push_back("{out}/set.max");
		args.push_back(cases[i].Stored);
		args.push_back(cases[i].New);
		output.clear();
		EXPECT_EQ(cases[i].Code, tool.run(args, output)) << output;
		NLMISC::strFindReplace(output, "\r", "");
		EXPECT_NE(std::string::npos, output.find(cases[i].Said)) << output;
		EXPECT_EQ(cases[i].Code == 0, NLMISC::CFile::fileExists(tool.outPath("/set.max"))) << output;
	}
}

// textures stores a texture as the path of the one texture of the graphics folder that has its base name, whatever its folder
// and its extension, in the letters it has on the disk: a bitmap whose file is elsewhere, a name of a NeL Multi Bitmap, a
// flare. One whose file is there as it is stored is kept, and one whose base name two textures have, or none, is kept and
// said. A file that is no texture counts for none
TEST(CUTMaxToolArguments, TheAssetPathToolStoresTheTexturesAsThePathsOfTheirFiles)
{
	using namespace PIPELINE::MAX;
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_REWRITE_ASSETS, "pipeline_max_rewrite_assets", "max_tool_args_rewrite_assets_textures");
	CScratchDir scratch("max_tool_args_rewrite_assets_texture_files");
	const std::string db = scratch.mkdir("graphics"), out = scratch.dir() + "out.max";
	scratch.write("graphics/other/Hall_1.png", "x");
	scratch.write("graphics/other/hall_1.max", "x");
	scratch.write("graphics/one/hall_2.png", "x");
	scratch.write("graphics/two/hall_2.tga", "x");
	scratch.write("graphics/test_scene/hall_3.tga", "x");
	scratch.write("graphics/other/hall_3.png", "x");
	scratch.write("graphics/other/multi_b.dds", "x");
	scratch.write("graphics/fx/flare.png", "x");
	std::vector<std::string> args = argsOf("textures", "--db", db.c_str(), "{in}");
	args.push_back(out);
	std::string output, why;
	EXPECT_EQ(0, tool.run(args, output)) << output;
	NLMISC::strFindReplace(output, "\r", "");
	EXPECT_NE(std::string::npos, output.find("1\tR:\\graphics\\test_scene\\hall_1.tga\tR:\\graphics\\other\\Hall_1.png\n")) << output;
	EXPECT_NE(std::string::npos, output.find(": the texture 'R:\\graphics\\test_scene\\hall_2.tga' (1 times) stays as it is: ")) << output;
	EXPECT_NE(std::string::npos, output.find(": the texture 'R:\\graphics\\test_scene\\alphablend.tga' (1 times) stays as it is: ")) << output;
	EXPECT_EQ(std::string::npos, output.find("hall_3")) << output;
	EXPECT_EQ(std::string::npos, output.find("'.tga'")) << output;
	std::map<std::string, uint> stored;
	{
		CMaxDocument document;
		ASSERT_TRUE(document.load(out, why)) << why;
		std::vector<SStoredPath> textures;
		storedTextures(document.scene(), textures);
		for (size_t i = 0; i < textures.size(); ++i)
			++stored[std::string(storedPathKindName(textures[i].Kind)) + " " + textures[i].Path];
	}
	EXPECT_EQ(1u, stored["bitmap R:\\graphics\\other\\Hall_1.png"]);
	EXPECT_EQ(1u, stored["bitmap R:\\graphics\\test_scene\\hall_2.tga"]);
	EXPECT_EQ(1u, stored["bitmap R:\\graphics\\test_scene\\hall_3.tga"]);
	EXPECT_EQ(1u, stored["multi bitmap R:\\graphics\\other\\multi_b.dds"]);
	EXPECT_EQ(1u, stored["flare R:\\graphics\\fx\\flare.png"]);
	// every texture that can be is stored: nothing written
	args = argsOf("textures", "--db", db.c_str(), out.c_str());
	args.push_back("{out}/again.max");
	output.clear();
	EXPECT_EQ(3, tool.run(args, output)) << output;
	EXPECT_NE(std::string::npos, output.find(": no texture to store by the path of its file: nothing written\n")) << output;
	EXPECT_FALSE(NLMISC::CFile::fileExists(tool.outPath("/again.max"))) << output;
}
#endif

#ifdef PMB_TOOL_PIPELINE_MAX_DUMP
// The dump tool: without an argument it read a file at a path of another machine, and --help and an option were taken for
// the file; a second file was passed over
TEST(CUTMaxToolArguments, TheDumpToolRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_DUMP, "pipeline_max_dump", "max_tool_args_dump");
	tool.expectCommonCases(argsOf("{in}"));
	tool.expectUsageError(argsOf("{in}", "{in2}"), tool.unexpected(tool.in2()));
}
#endif

#ifdef PMB_TOOL_PIPELINE_MAX_CLEAN_SAVER
// The clean saver: an option it does not know and --out without its folder were refused with the usage text alone, and
// --help printed it as an error
TEST(CUTMaxToolArguments, TheCleanSaverRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_TOOL_PIPELINE_MAX_CLEAN_SAVER, "pipeline_max_clean_saver", "max_tool_args_clean_saver");
	tool.expectCommonCases(argsOf("--check", "{in}"));
	tool.expectUsageError(argsOf("-x", "{in}"), tool.unknown("-x"));
	tool.expectUsageError(argsOf("{in}", "--out"), tool.withoutValue("--out"));
	tool.expectUsageError(argsOf("--check", "--out", "{out}", "{in}"),
	    "ERROR: --check writes nothing, and --out names the folder of what is written: give one (pipeline_max_clean_saver --help lists what it takes)\n");
}
#endif

#if defined(PMB_IG_EXPORTER) && defined(PMB_CMB_EXPORTER) && defined(PMB_ZONE_EXPORTER)
// The ligo modes take a file by its name, as the ligo export script does: a file whose name is no name of a brick is an
// error that says so, nothing written (the instance group and the collision exports ended with exit code 0, the first
// silent and nothing written, the second writing the collision meshes of the file; the zone export said it in a warning, exit
// code 0). On Windows the name is the part after the last separator of either kind: a brick's path whose folders are
// separated by '/' and then by '\' exports the brick (the instance group export took the part after the last '/' for the
// name, and exported nothing with exit code 0)
TEST(CUTMaxToolArguments, TheLigoModesKnowABrickByTheNameOfItsFile)
{
	CScratchDir scratch("max_tool_args_ligo");
	const std::string notBrick = scratch.dir() + "zonematerial-test.max";
	ASSERT_TRUE(NLMISC::CFile::copyFile(notBrick, PIPELINE_MAX_TEST_SCENE));
	const std::string said = "ERROR: " + notBrick + ": the ligo export takes a file by its name, and this is no name of a brick";
	std::string output;
	const std::string igOut = scratch.mkdir("ig_not");
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--ligo " + quoted(igOut) + " " + quoted(notBrick), output)) << output;
	EXPECT_NE(std::string::npos, output.find(said)) << output;
	EXPECT_EQ(0u, filesUnder(igOut));
	output.clear();
	const std::string cmbOut = scratch.mkdir("cmb_not");
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "--ligo " + quoted(notBrick) + " " + quoted(cmbOut), output)) << output;
	EXPECT_NE(std::string::npos, output.find(said)) << output;
	EXPECT_EQ(0u, filesUnder(cmbOut));
	output.clear();
	const std::string zoneOut = scratch.mkdir("zone_not");
	EXPECT_EQ(1, NLUTPIPELINE::runProgram(PMB_ZONE_EXPORTER, "--ligo " + quoted(zoneOut) + " " + quoted(notBrick), output)) << output;
	EXPECT_NE(std::string::npos, output.find(said)) << output;
	EXPECT_EQ(0u, filesUnder(zoneOut));

#ifdef NL_OS_WINDOWS
	// the brick in a folder of the scratch folder, named with '\'
	scratch.mkdir("sub");
	ASSERT_TRUE(NLMISC::CFile::copyFile(scratch.dir() + "sub/zonematerial-test-1_aa.max", PIPELINE_MAX_TEST_SCENE));
	const std::string mixed = scratch.dir() + "sub\\zonematerial-test-1_aa.max";
	output.clear();
	const std::string igBrick = scratch.mkdir("ig_brick");
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--ligo " + quoted(igBrick) + " " + quoted(mixed), output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(igBrick + "testscene.ig")) << output;
	output.clear();
	const std::string cmbBrick = scratch.mkdir("cmb_brick");
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_CMB_EXPORTER, "--ligo " + quoted(mixed) + " " + quoted(cmbBrick), output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(cmbBrick + "TestScene.cmb")) << output;
	output.clear();
	const std::string zoneBrick = scratch.mkdir("zone_brick");
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_ZONE_EXPORTER, "--ligo " + quoted(zoneBrick) + " " + quoted(mixed), output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(zoneBrick + "zoneligos/test-1_aa.ligozone")) << output;
#endif
}
#endif

// A run that writes nothing and ends with exit code 0 says so on a line that names the file and why: the shape export of a
// file whose nodes are all flagged not to export (a copy of the file of the probe P_keyed_default), the character LOD and
// vegetable exports, the ligo instance group and zone exports of a brick without groups or patches (copies of the sample
// street.max, which has neither), the node property list of a node the file does not have. They said nothing
TEST(CUTMaxToolArguments, ARunThatWritesNothingSaysSo)
{
	CScratchDir scratch("max_tool_args_nothing");
	const std::string street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	std::string output;
	{
		const std::string copy = scratch.dir() + "keyed_none.max";
		std::vector<NLUTPIPELINE::SPropEdit> edits;
		const char *boxes[] = { "K1_prekey", "K2_twokeys", "K3_key100", "K4_editoff", "K5_nokeys" };
		for (size_t i = 0; i < 5; ++i)
			edits.push_back(NLUTPIPELINE::SPropEdit(boxes[i], "instance.dont_export", NLSCENEPROPS::CPropValue::fromBool(true)));
		std::string why;
		ASSERT_TRUE(NLUTPIPELINE::editCopy(PIPELINE_MAX_TEST_KEYED_50, copy, edits, why)) << why;
		const std::string out = scratch.mkdir("shape");
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_SHAPE_EXPORTER, quoted(copy) + " " + quoted(out), output)) << output;
		EXPECT_NE(std::string::npos, output.find("Nothing to export in " + copy + ": no node of the scene is one the shape export takes\n")) << output;
		EXPECT_EQ(0u, filesUnder(out)) << output;
	}
#ifdef PMB_CLOD_EXPORTER
	output.clear();
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_CLOD_EXPORTER, quoted(street) + " " + quoted(scratch.mkdir("clod")), output)) << output;
	EXPECT_NE(std::string::npos, output.find("Nothing to export in " + street + ": no node at the top of the scene is flagged as a character LOD\n")) << output;
#endif
#ifdef PMB_VEGET_EXPORTER
	output.clear();
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_VEGET_EXPORTER, quoted(street) + " " + quoted(scratch.mkdir("veget")), output)) << output;
	EXPECT_NE(std::string::npos, output.find("Nothing to export in " + street + ": no node at the top of the scene is flagged as a vegetable\n")) << output;
#endif
#ifdef PMB_IG_EXPORTER
	{
		const std::string brick = scratch.dir() + "zonematerial-test-street.max";
		ASSERT_TRUE(NLMISC::CFile::copyFile(brick, street));
		const std::string out = scratch.mkdir("ig");
		output.clear();
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_IG_EXPORTER, "--ligo " + quoted(out) + " " + quoted(brick), output)) << output;
		EXPECT_NE(std::string::npos, output.find("Nothing to export in " + brick + ": no node of the brick is in an instance group the ligo export takes\n"))
		    << output;
		EXPECT_EQ(0u, filesUnder(out)) << output;
	}
#endif
#ifdef PMB_ZONE_EXPORTER
	{
		const std::string brick = scratch.dir() + "zonetransition-a-b-1.max";
		ASSERT_TRUE(NLMISC::CFile::copyFile(brick, street));
		const std::string out = scratch.mkdir("zone");
		output.clear();
		EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_ZONE_EXPORTER, "--ligo " + quoted(out) + " " + quoted(brick), output)) << output;
		EXPECT_NE(std::string::npos, output.find("WARNING: zonetransition-a-b-1: no NelPatchMesh to export\n")) << output;
		EXPECT_EQ(0u, filesUnder(out)) << output;
	}
#endif
#ifdef PMB_TOOL_PIPELINE_MAX_NODE_PROPS
	output.clear();
	EXPECT_EQ(0, NLUTPIPELINE::runProgram(PMB_TOOL_PIPELINE_MAX_NODE_PROPS, "list " + quoted(street) + " no_such_node", output)) << output;
	EXPECT_NE(std::string::npos, output.find("WARNING: " + street + ": no node is named 'no_such_node': nothing listed\n")) << output;
#endif
}

namespace {

/// The line of the output that holds text (without its end), empty when none does
std::string lineHolding(const std::string &output, const std::string &text)
{
	const std::string::size_type at = output.find(text);
	if (at == std::string::npos)
		return std::string();
	const std::string::size_type begin = output.rfind('\n', at) == std::string::npos ? 0 : output.rfind('\n', at) + 1;
	const std::string::size_type end = output.find_first_of("\r\n", at);
	return output.substr(begin, (end == std::string::npos ? output.size() : end) - begin);
}

} /* anonymous namespace */

// A run on a file with nothing of the tool's kind ends with the exit code of the tool's contract (TOOLCONTRACTS), writes
// nothing, and says so on a warning line that holds the text of the contract and names the input: the NeL Material Editor
// tells a step that had nothing to do by the code and the text, so a line reworded in a tool fails here and not in the
// editor's export. The seven tools that end so, on the sample street.max, which has none of their kinds
TEST(CUTMaxToolArguments, ARunOnAFileWithNothingOfTheToolsKindEndsAsItsContractSays)
{
	CScratchDir scratch("max_tool_args_contracts");
	const std::string street = std::string(NEL_REPO_SOURCE) + "nel/samples/3d/cluster_viewer/max/street.max";
	struct SCase
	{
		const char *Program;
		const char *Name;
		const TOOLCONTRACTS::SNothing *Nothing;
		/// The output: a file of this name in the output folder, the folder itself when empty
		const char *File;
		/// The zone export takes its output with --zone, before the input
		bool ZoneOption;
	};
	std::vector<SCase> cases;
#ifdef PMB_SKEL_EXPORTER
	{ SCase c = { PMB_SKEL_EXPORTER, "skel", &TOOLCONTRACTS::SkelNothing, "street.skel", false }; cases.push_back(c); }
#endif
#ifdef PMB_ANIM_EXPORTER
	{ SCase c = { PMB_ANIM_EXPORTER, "anim", &TOOLCONTRACTS::AnimNothing, "street.anim", false }; cases.push_back(c); }
#endif
#ifdef PMB_SWT_EXPORTER
	{ SCase c = { PMB_SWT_EXPORTER, "swt", &TOOLCONTRACTS::SwtNothing, "street.swt", false }; cases.push_back(c); }
#endif
#ifdef PMB_IG_EXPORTER
	{ SCase c = { PMB_IG_EXPORTER, "ig", &TOOLCONTRACTS::IgNothing, "", false }; cases.push_back(c); }
#endif
#ifdef PMB_CMB_EXPORTER
	{ SCase c = { PMB_CMB_EXPORTER, "cmb", &TOOLCONTRACTS::CmbNothing, "", false }; cases.push_back(c); }
#endif
	{ SCase c = { PMB_PACS_EXPORTER, "pacs_prim", &TOOLCONTRACTS::PacsPrimNothing, "street.pacs_prim", false }; cases.push_back(c); }
#ifdef PMB_ZONE_EXPORTER
	{ SCase c = { PMB_ZONE_EXPORTER, "zone", &TOOLCONTRACTS::ZoneNothing, "street.zone", true }; cases.push_back(c); }
#endif
	for (size_t i = 0; i < cases.size(); ++i)
	{
		const SCase &c = cases[i];
		SCOPED_TRACE(c.Name);
		const std::string outDir = scratch.mkdir(c.Name);
		const std::string out = outDir + c.File;
		const std::string args = c.ZoneOption ? "--zone " + quoted(out) + " " + quoted(street) : quoted(street) + " " + quoted(out);
		std::string output;
		EXPECT_EQ(c.Nothing->Code, NLUTPIPELINE::runProgram(c.Program, args, output)) << output;
		const std::string line = lineHolding(output, c.Nothing->Text);
		EXPECT_EQ(0u, line.find("WARNING: ")) << output;
		EXPECT_NE(std::string::npos, line.find(street)) << output;
		EXPECT_EQ(0u, filesUnder(outDir)) << output;
	}
}

#ifdef PMB_MESH_EXPORT
// The build from a glTF, on NeL's argument parser in its strict mode: an option it does not know was passed over with a
// warning, and without an input the help was printed with exit code 0
TEST(CUTMaxToolArguments, TheBuildFromAGltfRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_MESH_EXPORT, "mesh_export", "max_tool_args_mesh_export");
	tool.expectUsageError(argsOf("--bogus-option", "-d", "{out}", "{in}"), "ERROR: unknown option '--bogus-option' (mesh_export");
	tool.expectUsageError(argsOf("-d", "{out}"), "ERROR: the argument <input> is missing (mesh_export");
	const char *help[] = { "--help", "-h" };
	for (size_t h = 0; h < 2; ++h)
	{
		std::string output;
		EXPECT_EQ(0, tool.run(std::vector<std::string>(1, help[h]), output)) << help[h] << ": " << output;
		EXPECT_NE(std::string::npos, output.find("Usage: mesh_export")) << help[h] << ": " << output;
	}
}

// An option without its value is refused before it is read (the build read the first value of none and ended on an access
// violation)
TEST(CUTMaxToolArguments, TheBuildFromAGltfRefusesAnOptionWithoutItsValue)
{
	CToolCases tool(PMB_MESH_EXPORT, "mesh_export", "max_tool_args_mesh_export_value");
	tool.expectUsageError(argsOf("-d", "{out}", "{in}", "--coarse-dst"), "ERROR: the option '--coarse-dst' is given without its value (mesh_export");
}
#endif

TEST(CUTMaxToolArguments, TheGltfConverterRefusesWhatItDoesNotTake)
{
	CToolCases tool(PMB_GLTF_CONVERTER, "pipeline_max_export_gltf", "max_tool_args_gltf");
	tool.expectCommonCases(argsOf("{in}", "{out}"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--bogus-option"), tool.unknown("--bogus-option"));
	tool.expectUsageError(argsOf("{in}", "{out}", "--zone-bank"), tool.withoutValue("--zone-bank"));
	tool.expectUsageError(argsOf("{in}", "{in2}", "{out}"), tool.unexpected(tool.outPath()));
}

/* end of file */
