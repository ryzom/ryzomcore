/**
 * \file ut_pipeline_project_config.test.cpp
 * \brief NLPIPELINE::CProjectConfig on synthetic project roots: '.nel' discovery, the asset and
 * project roots, DatabaseTextureSearchPaths, and that release and a re-init for another project
 * remove only the search paths the configuration added.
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
#include <nel/misc/app_context.h>
#include <nel/misc/config_file.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/project_config.h>

#include <cstdlib>
#include <string>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ut_pipeline_scratch.h"

using NLPIPELINE::CProjectConfig;
using NLUTPIPELINE::CScratchDir;

// One NeL context for the whole executable
static NLMISC::CApplicationContext s_Context;

namespace {

const CProjectConfig::Flags s_TextureFlags = CProjectConfig::DatabaseTextureSearchPaths;

std::string lookup(const std::string &name)
{
	return NLMISC::CPath::lookup(name, false, false, false);
}

class CUTProjectConfig : public testing::Test
{
protected:
	CUTProjectConfig()
	    : m_Scratch("project_config")
	{
	}

	void SetUp() override
	{
		// Project A: <a>/.nel, <a>/graphics/nel.cfg with relative entries (one twice, one missing)
		m_Scratch.mkdir("a/.nel");
		m_Scratch.write("a/graphics/nel.cfg",
		    "Identifier = \"NL_UT_PROJECT_A\";\n"
		    "DatabaseTextureSearchPaths = {\n"
		    "\t\"textures/one\",\n"
		    "\t\"textures/two\",\n"
		    "\t\"textures/one\",\n"
		    "\t\"textures/missing\",\n"
		    "};\n");
		m_Scratch.write("a/graphics/textures/one/ut_pc_one.tga", "1");
		m_Scratch.write("a/graphics/textures/two/ut_pc_two.tga", "2");
		m_Scratch.write("a/graphics/stuff/model.max", "max");
		m_Scratch.write("a/leveldesign/sheet.txt", "sheet");
		// Project B
		m_Scratch.mkdir("b/.nel");
		m_Scratch.write("b/graphics/nel.cfg",
		    "Identifier = \"NL_UT_PROJECT_B\";\n"
		    "DatabaseTextureSearchPaths = { \"maps\" };\n");
		m_Scratch.write("b/graphics/maps/ut_pc_b.tga", "b");
		m_Scratch.write("b/graphics/model.max", "max");
		// A layout without .nel: nel.cfg in the asset tree itself
		m_Scratch.write("flat/nel.cfg",
		    "Identifier = \"NL_UT_PROJECT_FLAT\";\n"
		    "DatabaseTextureSearchPaths = { \"tex\" };\n");
		m_Scratch.write("flat/tex/ut_pc_flat.tga", "f");
		m_Scratch.write("flat/model.max", "max");
		// Somebody else's search paths: an alternative one and an indexed one
		m_Scratch.write("unrelated/alt/ut_pc_unrelated_alt.tga", "u");
		m_Scratch.write("unrelated/map/ut_pc_unrelated_map.tga", "m");
		m_A = m_Scratch.dir() + "a/";
		m_B = m_Scratch.dir() + "b/";
		m_Flat = m_Scratch.dir() + "flat/";
		CProjectConfig::release();
		NLMISC::CPath::addSearchPath(m_Scratch.dir() + "unrelated/alt", false, true);
		NLMISC::CPath::addSearchPath(m_Scratch.dir() + "unrelated/map", false, false);
	}

	void TearDown() override
	{
		CProjectConfig::release();
		NLMISC::CPath::removeAlternativeSearchPath(m_Scratch.dir() + "unrelated/alt");
		NLMISC::CPath::clearMap();
	}

	void expectUnrelatedIntact()
	{
		EXPECT_FALSE(lookup("ut_pc_unrelated_alt.tga").empty());
		EXPECT_FALSE(lookup("ut_pc_unrelated_map.tga").empty());
		EXPECT_TRUE(NLMISC::CPath::isAlternativeSearchPath(m_Scratch.dir() + "unrelated/alt"));
	}

	CScratchDir m_Scratch;
	std::string m_A, m_B, m_Flat;
};

} // namespace

TEST_F(CUTProjectConfig, RootsOfTheNelLayout)
{
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	EXPECT_EQ(m_A + "graphics/", CProjectConfig::getAssetRoot());
	EXPECT_EQ(m_A, CProjectConfig::getProjectRoot());
	// An asset outside graphics finds the root by .nel, and the same graphics/nel.cfg
	ASSERT_TRUE(CProjectConfig::init(m_A + "leveldesign/sheet.txt", s_TextureFlags, true));
	EXPECT_EQ(m_A + "graphics/", CProjectConfig::getAssetRoot());
	EXPECT_EQ(m_A, CProjectConfig::getProjectRoot());
}

TEST_F(CUTProjectConfig, RootsWithoutNel)
{
	const std::string enclosing = NLUTPIPELINE::enclosingProject(m_Scratch.dir());
	if (!enclosing.empty())
		GTEST_SKIP() << "the scratch folder lies in the project " << enclosing << ", whose root every layout here finds";
	ASSERT_TRUE(CProjectConfig::init(m_Flat + "model.max", s_TextureFlags, true));
	EXPECT_EQ(m_Flat, CProjectConfig::getAssetRoot());
	EXPECT_EQ(std::string(), CProjectConfig::getProjectRoot());
}

TEST_F(CUTProjectConfig, NoConfiguration)
{
	// A .nel root without graphics/nel.cfg, and a tree with neither
	m_Scratch.mkdir("empty/.nel");
	m_Scratch.write("empty/graphics/model.max", "max");
	EXPECT_FALSE(CProjectConfig::init(m_Scratch.dir() + "empty/graphics/model.max", s_TextureFlags, true));
	m_Scratch.write("none/model.max", "max");
	const std::string enclosing = NLUTPIPELINE::enclosingProject(m_Scratch.dir());
	if (!enclosing.empty())
		GTEST_SKIP() << "the scratch folder lies in the project " << enclosing << ", whose configuration a tree without one finds";
	EXPECT_FALSE(CProjectConfig::init(m_Scratch.dir() + "none/model.max", s_TextureFlags, true));
}

TEST_F(CUTProjectConfig, AFailedInitLeavesNothingOfThePreviousOne)
{
	// a project, then a .nel root without graphics/nel.cfg: false, and nothing of the project is left
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	ASSERT_FALSE(lookup("ut_pc_one.tga").empty());
	m_Scratch.mkdir("empty/.nel");
	m_Scratch.write("empty/graphics/model.max", "max");
	EXPECT_FALSE(CProjectConfig::init(m_Scratch.dir() + "empty/graphics/model.max", s_TextureFlags, true));
	EXPECT_TRUE(CProjectConfig::getAssetRoot().empty());
	EXPECT_TRUE(CProjectConfig::getProjectRoot().empty());
	EXPECT_TRUE(lookup("ut_pc_one.tga").empty()) << "the search paths of the previous configuration";
	std::vector<std::string> paths;
	CProjectConfig::getDatabaseTextureSearchPaths(paths);
	EXPECT_TRUE(paths.empty());
	expectUnrelatedIntact();
}

TEST_F(CUTProjectConfig, AConfigurationItCannotReadLeavesItReleased)
{
	// the reader throws: nothing is kept, and a later init of the same file reads it again (before, it found
	// the file "the same" and returned true with no configuration)
	m_Scratch.mkdir("broken/.nel");
	m_Scratch.write("broken/graphics/nel.cfg", "Identifier = \"NL_UT_BROKEN\"\nDatabaseTextureSearchPaths = { \"tex\" ;\n");
	m_Scratch.write("broken/graphics/model.max", "max");
	const std::string asset = m_Scratch.dir() + "broken/graphics/model.max";
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	for (int pass = 0; pass < 2; ++pass)
	{
		SCOPED_TRACE(pass);
		EXPECT_THROW(CProjectConfig::init(asset, s_TextureFlags, true), NLMISC::EConfigFile);
		EXPECT_TRUE(CProjectConfig::getAssetRoot().empty());
		EXPECT_TRUE(CProjectConfig::getProjectRoot().empty());
		EXPECT_TRUE(lookup("ut_pc_one.tga").empty());
	}
	// repaired, it is read
	m_Scratch.write("broken/graphics/nel.cfg", "Identifier = \"NL_UT_BROKEN\";\nDatabaseTextureSearchPaths = { \"tex\" };\n");
	EXPECT_TRUE(CProjectConfig::init(asset, s_TextureFlags, true));
	EXPECT_EQ(m_Scratch.dir() + "broken/graphics/", CProjectConfig::getAssetRoot());
	expectUnrelatedIntact();
}

TEST_F(CUTProjectConfig, DatabaseTextureSearchPaths)
{
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	std::vector<std::string> paths;
	CProjectConfig::getDatabaseTextureSearchPaths(paths);
	// In order, each once, absolute, relative to the nel.cfg folder; a missing folder is listed too
	ASSERT_EQ(3u, paths.size());
	EXPECT_EQ(m_A + "graphics/textures/one/", paths[0]);
	EXPECT_EQ(m_A + "graphics/textures/two/", paths[1]);
	EXPECT_EQ(m_A + "graphics/textures/missing/", paths[2]);
	// They are search paths of CPath now
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	EXPECT_FALSE(lookup("ut_pc_two.tga").empty());
	EXPECT_TRUE(NLMISC::CPath::isAlternativeSearchPath(m_A + "graphics/textures/one"));
	EXPECT_FALSE(NLMISC::CPath::isAlternativeSearchPath(m_A + "graphics/textures/missing"));
	// The environment variable named by the identifier
	const char *env = getenv("NL_UT_PROJECT_A");
#ifdef NL_OS_WINDOWS
	// SetEnvironmentVariable does not update the C runtime's copy
	char buffer[1024];
	DWORD n = GetEnvironmentVariableA("NL_UT_PROJECT_A", buffer, sizeof(buffer));
	ASSERT_GT(n, 0u);
	EXPECT_EQ(m_A + "graphics/", std::string(buffer, n));
	(void)env;
#else
	ASSERT_TRUE(env != NULL);
	EXPECT_EQ(m_A + "graphics/", std::string(env));
#endif
}

TEST_F(CUTProjectConfig, AConfigurationWithoutIdentifierIsUsedAndTold)
{
	m_Scratch.mkdir("noid/.nel");
	m_Scratch.write("noid/graphics/nel.cfg", "DatabaseTextureSearchPaths = { \"tex\" };\n");
	m_Scratch.write("noid/graphics/tex/ut_pc_noid.tga", "n");
	m_Scratch.write("noid/graphics/model.max", "max");
	const std::string config = m_Scratch.dir() + "noid/graphics/nel.cfg";
	ASSERT_TRUE(CProjectConfig::init(m_Scratch.dir() + "noid/graphics/model.max", s_TextureFlags, true));
	EXPECT_FALSE(lookup("ut_pc_noid.tga").empty()) << "the rest of the file is used";
	std::vector<std::string> paths, problems;
	CProjectConfig::getDatabaseTextureSearchPaths(paths);
	ASSERT_EQ(1u, paths.size());
	CProjectConfig::getProblems(problems);
	ASSERT_EQ(1u, problems.size());
	EXPECT_EQ("'" + config + "' has no Identifier, so the environment variable that names its folder is not set; "
	                         "add a line Identifier = \"<project name>\"; to the file",
	    problems[0]);
	// the same configuration again: not reloaded, still told
	ASSERT_TRUE(CProjectConfig::init(m_Scratch.dir() + "noid/graphics/model.max", s_TextureFlags, true));
	problems.clear();
	CProjectConfig::getProblems(problems);
	EXPECT_EQ(1u, problems.size());
	// a project with one: nothing to tell
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	problems.clear();
	CProjectConfig::getProblems(problems);
	EXPECT_TRUE(problems.empty());
	CProjectConfig::release();
	problems.clear();
	CProjectConfig::getProblems(problems);
	EXPECT_TRUE(problems.empty());
}

TEST_F(CUTProjectConfig, ListedWithoutTheFlag)
{
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", (CProjectConfig::Flags)0, true));
	std::vector<std::string> paths;
	CProjectConfig::getDatabaseTextureSearchPaths(paths);
	EXPECT_EQ(3u, paths.size());
	// Nothing added to CPath without the flag
	EXPECT_TRUE(lookup("ut_pc_one.tga").empty());
	expectUnrelatedIntact();
}

TEST_F(CUTProjectConfig, ReleaseRemovesOnlyItsOwnPaths)
{
	expectUnrelatedIntact();
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	expectUnrelatedIntact();
	CProjectConfig::release();
	EXPECT_TRUE(lookup("ut_pc_one.tga").empty());
	EXPECT_TRUE(lookup("ut_pc_two.tga").empty());
	EXPECT_FALSE(NLMISC::CPath::isAlternativeSearchPath(m_A + "graphics/textures/one"));
	expectUnrelatedIntact();
	EXPECT_EQ(std::string(), CProjectConfig::getAssetRoot());
	std::vector<std::string> paths;
	CProjectConfig::getDatabaseTextureSearchPaths(paths);
	EXPECT_TRUE(paths.empty());
}

TEST_F(CUTProjectConfig, ReinitForAnotherProject)
{
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	ASSERT_TRUE(CProjectConfig::init(m_B + "graphics/model.max", s_TextureFlags, true));
	EXPECT_EQ(m_B + "graphics/", CProjectConfig::getAssetRoot());
	EXPECT_EQ(m_B, CProjectConfig::getProjectRoot());
	// A's paths are gone, B's are there, the unrelated ones stayed
	EXPECT_TRUE(lookup("ut_pc_one.tga").empty());
	EXPECT_FALSE(lookup("ut_pc_b.tga").empty());
	expectUnrelatedIntact();
	// And back
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	EXPECT_TRUE(lookup("ut_pc_b.tga").empty());
	expectUnrelatedIntact();
}

TEST_F(CUTProjectConfig, APathSomebodyElseAddedStays)
{
	// The same folder added by another part of the process before init is not removed by release
	std::string one = m_A + "graphics/textures/one";
	NLMISC::CPath::addSearchPath(one, false, true);
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	CProjectConfig::release();
	EXPECT_TRUE(NLMISC::CPath::isAlternativeSearchPath(one));
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	EXPECT_TRUE(lookup("ut_pc_two.tga").empty());
	NLMISC::CPath::removeAlternativeSearchPath(one);
}

TEST_F(CUTProjectConfig, SameConfigIsNotReloaded)
{
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/stuff/model.max", s_TextureFlags, true));
	// One of its folders is taken out behind its back: a reload would put it in again
	ASSERT_TRUE(NLMISC::CPath::removeAlternativeSearchPath(m_A + "graphics/textures/two"));
	EXPECT_TRUE(lookup("ut_pc_two.tga").empty());
	// A second asset of the same project: unchanged configuration, nothing read again
	ASSERT_TRUE(CProjectConfig::init(m_A + "graphics/model.max", s_TextureFlags, true));
	EXPECT_FALSE(lookup("ut_pc_one.tga").empty());
	EXPECT_TRUE(lookup("ut_pc_two.tga").empty()) << "the configuration was loaded again";
	CProjectConfig::release();
	EXPECT_TRUE(lookup("ut_pc_one.tga").empty());
	expectUnrelatedIntact();
}

TEST(CUTPipelineScratch, TheProjectAroundAFolder)
{
	// what the tests that expect no project around their scratch folder skip on
	CScratchDir scratch("enclosing_project");
	scratch.mkdir("p/.nel");
	scratch.mkdir("p/graphics/stuff");
	scratch.write("q/nel.cfg", "Identifier = \"NL_UT_Q\";\n");
	scratch.mkdir("q/a/b");
	EXPECT_EQ(scratch.dir() + "p/", NLUTPIPELINE::enclosingProject(scratch.dir() + "p/graphics/stuff"));
	EXPECT_EQ(scratch.dir() + "p/", NLUTPIPELINE::enclosingProject(scratch.dir() + "p/graphics"));
	EXPECT_EQ(scratch.dir() + "q/", NLUTPIPELINE::enclosingProject(scratch.dir() + "q/a/b/"));
	// the folder itself does not count
	EXPECT_EQ(NLUTPIPELINE::enclosingProject(scratch.dir()), NLUTPIPELINE::enclosingProject(scratch.dir() + "p"));
}

TEST(CUTPathAlternative, RemoveOneAlternativeSearchPath)
{
	CScratchDir scratch("path_alternative");
	scratch.write("x/ut_alt_x.tga", "x");
	scratch.write("y/ut_alt_y.tga", "y");
	std::string x = scratch.dir() + "x";
	std::string y = scratch.dir() + "y/";
	NLMISC::CPath::addSearchPath(x, false, true);
	NLMISC::CPath::addSearchPath(y, false, true);
	EXPECT_TRUE(NLMISC::CPath::isAlternativeSearchPath(x));
	EXPECT_TRUE(NLMISC::CPath::isAlternativeSearchPath(scratch.dir() + "x/"));
	EXPECT_TRUE(NLMISC::CPath::removeAlternativeSearchPath(x + "/"));
	EXPECT_FALSE(NLMISC::CPath::isAlternativeSearchPath(x));
	EXPECT_FALSE(NLMISC::CPath::removeAlternativeSearchPath(x));
	EXPECT_TRUE(lookup("ut_alt_x.tga").empty());
	EXPECT_FALSE(lookup("ut_alt_y.tga").empty());
	EXPECT_TRUE(NLMISC::CPath::removeAlternativeSearchPath(y));
	EXPECT_TRUE(lookup("ut_alt_y.tga").empty());
}

/* end of file */
