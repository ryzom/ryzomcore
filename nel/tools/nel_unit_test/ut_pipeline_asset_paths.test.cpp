/**
 * \file ut_pipeline_asset_paths.test.cpp
 * \brief NLPIPELINE::CAssetPaths on a synthetic project tree: every rule, every failure kind,
 * case handling, the bare-name search and the reverse direction.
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
#include <nel/pipeline/asset_paths.h>

#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"

using NLPIPELINE::CAssetPathResult;
using NLPIPELINE::CAssetPaths;
using NLUTPIPELINE::CScratchDir;

namespace {

class CUTAssetPaths : public testing::Test
{
protected:
	CUTAssetPaths()
	    : m_Scratch("asset_paths")
	{
	}

	void SetUp() override
	{
		// <root>/.nel, <root>/graphics with mixed-case folders, a leveldesign folder beside it
		m_Scratch.mkdir("proj/.nel");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/a.png", "a png");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/b.tga", "b tga");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/c.png", "c png");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/c.dds", "c dds");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/d.tga", "d tga");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/d.dds", "d dds");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/e.jpg", "e jpg");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/Mixed_Case.PNG", "mixed");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/same.tga", "same");
		m_Scratch.write("proj/graphics/Stuff/Fyros/_Textures/diff.tga", "diff one");
		m_Scratch.write("proj/graphics/Stuff/Fyros/Max/house.max", "max");
		m_Scratch.write("proj/graphics/sfx/maps/fx_only.tga", "fx");
		m_Scratch.write("proj/graphics/sfx/maps/same.tga", "same");
		m_Scratch.write("proj/graphics/sfx/maps/diff.tga", "diff two");
		m_Scratch.write("proj/graphics/sfx/maps/other_ext.dds", "dds");
		m_Scratch.write("proj/leveldesign/x.primitive", "prim");
		m_Root = m_Scratch.dir() + "proj/";
		m_Graphics = m_Root + "graphics/";
		std::string error;
		ASSERT_TRUE(m_Paths.initFromRoot(m_Root, error)) << error;
		std::vector<std::string> folders;
		folders.push_back("stuff/fyros/_textures");
		folders.push_back(m_Graphics + "sfx/maps");
		m_Paths.setTextureFolders(folders);
	}

	CScratchDir m_Scratch;
	std::string m_Root;
	std::string m_Graphics;
	CAssetPaths m_Paths;
};

} // namespace

TEST_F(CUTAssetPaths, FindProjectRoot)
{
	EXPECT_EQ(m_Root, CAssetPaths::findProjectRoot(m_Graphics + "Stuff/Fyros/Max/house.max"));
	EXPECT_EQ(m_Root, CAssetPaths::findProjectRoot(m_Graphics + "Stuff/Fyros"));
	EXPECT_EQ(m_Root, CAssetPaths::findProjectRoot(m_Root));
	const std::string enclosing = NLUTPIPELINE::enclosingProject(m_Scratch.dir());
	if (!enclosing.empty())
		GTEST_SKIP() << "the scratch folder lies in the project " << enclosing << ", so a folder outside every project cannot be tried";
	EXPECT_EQ(std::string(), CAssetPaths::findProjectRoot(m_Scratch.dir()));
}

TEST_F(CUTAssetPaths, InitFailures)
{
	std::string error;
	CAssetPaths p;
	EXPECT_FALSE(p.valid());
	// No .nel
	EXPECT_FALSE(p.initFromRoot(m_Graphics, error));
	EXPECT_NE(std::string::npos, error.find(".nel")) << error;
	EXPECT_FALSE(p.valid());
	// .nel but no graphics folder
	m_Scratch.mkdir("bare/.nel");
	error.clear();
	EXPECT_FALSE(p.initFromRoot(m_Scratch.dir() + "bare", error));
	EXPECT_NE(std::string::npos, error.find("graphics")) << error;
	// Missing graphics folder given directly
	error.clear();
	EXPECT_FALSE(p.initFromGraphicsFolder(m_Scratch.dir() + "nowhere", error));
	EXPECT_FALSE(error.empty());
	// Not initialised: every call fails with that reason
	CAssetPathResult r = p.resolveFile("R:\\graphics\\stuff\\fyros\\_textures\\a.png");
	EXPECT_EQ(CAssetPathResult::FailureNotInitialised, r.Failure);
	EXPECT_EQ(CAssetPathResult::FailureNotInitialised, p.findTexture("a.png", nullptr).Failure);
	EXPECT_EQ(CAssetPathResult::FailureNotInitialised, p.toAuthoredPath(m_Graphics + "sfx/maps/fx_only.tga").Failure);
}

TEST_F(CUTAssetPaths, Accessors)
{
	EXPECT_EQ(m_Root, m_Paths.projectRoot());
	EXPECT_EQ(m_Graphics, m_Paths.graphicsFolder());
	ASSERT_EQ(2u, m_Paths.textureFolders().size());
	EXPECT_EQ(m_Graphics + "Stuff/Fyros/_Textures/", m_Paths.textureFolders()[0]);
	EXPECT_EQ(m_Graphics + "sfx/maps/", m_Paths.textureFolders()[1]);
	EXPECT_TRUE(m_Paths.textureFolderErrors().empty());
}

TEST_F(CUTAssetPaths, GraphicsPrefixWithAnyDriveAndCase)
{
	const char *forms[] = {
		"R:\\graphics\\stuff\\fyros\\_textures\\a.png",
		"R:\\database\\stuff\\fyros\\_textures\\a.png",
		"W:\\Database\\STUFF\\Fyros\\_TEXTURES\\A.PNG",
		"w:/database/stuff/fyros/_textures/a.png",
		"E:/graphics/stuff/fyros/_textures/a.png",
		"/graphics/stuff/fyros/_textures/a.png",
	};
	for (uint i = 0; i < sizeof(forms) / sizeof(forms[0]); ++i)
	{
		CAssetPathResult r = m_Paths.resolveFile(forms[i]);
		ASSERT_TRUE(r.ok()) << r.Message;
		EXPECT_EQ(CAssetPathResult::RuleGraphicsPrefix, r.Rule) << forms[i];
		EXPECT_EQ("Stuff/Fyros/_Textures/a.png", r.Relative) << forms[i];
		EXPECT_EQ(m_Graphics + "Stuff/Fyros/_Textures/a.png", r.Path) << forms[i];
		EXPECT_EQ(std::string(forms[i]), r.Authored);
	}
	// The case of the file system is kept, the authored case does not matter
	CAssetPathResult r = m_Paths.resolveFile("R:\\graphics\\stuff\\fyros\\_textures\\mixed_case.png");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("Stuff/Fyros/_Textures/Mixed_Case.PNG", r.Relative);
}

TEST_F(CUTAssetPaths, NetworkDatabaseForms)
{
	const char *forms[] = {
		"\\\\Amiga\\3D\\Database\\stuff\\fyros\\_textures\\a.png",
		"//amiga/3d/database/stuff/fyros/_textures/a.png",
		"\\\\Database\\stuff\\fyros\\_textures\\a.png",
	};
	for (uint i = 0; i < sizeof(forms) / sizeof(forms[0]); ++i)
	{
		CAssetPathResult r = m_Paths.resolveFile(forms[i]);
		ASSERT_TRUE(r.ok()) << r.Message;
		EXPECT_EQ(CAssetPathResult::RuleNetworkDatabase, r.Rule) << forms[i];
		EXPECT_EQ("Stuff/Fyros/_Textures/a.png", r.Relative);
	}
	CAssetPathResult r = m_Paths.resolveFile("\\\\server\\share\\a.png");
	EXPECT_EQ(CAssetPathResult::FailureUnknownPrefix, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleUnknownPrefix, r.Rule);
	EXPECT_EQ("//server/share/a.png", r.Normalised);
}

TEST_F(CUTAssetPaths, RelativeForms)
{
	CAssetPathResult r = m_Paths.resolveFile("stuff\\fyros\\max\\house.max");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleRelative, r.Rule);
	EXPECT_EQ("Stuff/Fyros/Max/house.max", r.Relative);
	r = m_Paths.resolveFile("graphics/stuff/fyros/max/house.max");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleGraphicsPrefix, r.Rule);
	EXPECT_EQ("Stuff/Fyros/Max/house.max", r.Relative);
}

TEST_F(CUTAssetPaths, Cleaning)
{
	// Bytes past a NUL, trailing spaces, repeated separators and '.' components
	std::string withNul = std::string("R:\\graphics\\stuff\\fyros\\_textures\\a.png") + '\0' + "garbage";
	CAssetPathResult r = m_Paths.resolveFile(withNul);
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("R:/graphics/stuff/fyros/_textures/a.png", r.Normalised);
	r = m_Paths.resolveFile("R:\\\\graphics\\\\stuff//fyros\\.\\_textures\\a.png   ");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("R:/graphics/stuff/fyros/_textures/a.png", r.Normalised);
	EXPECT_EQ("Stuff/Fyros/_Textures/a.png", r.Relative);
}

TEST_F(CUTAssetPaths, ParentComponentIsRejected)
{
	CAssetPathResult r = m_Paths.resolveFile("R:\\graphics\\stuff\\..\\..\\leveldesign\\x.primitive");
	EXPECT_EQ(CAssetPathResult::FailureParentComponent, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleClean, r.Rule);
	EXPECT_TRUE(r.Path.empty());
	EXPECT_FALSE(r.Remedy.empty());
	EXPECT_NE(std::string::npos, r.Message.find("..")) << r.Message;
	// Not searched for as a texture either
	r = m_Paths.resolveTexture("R:\\graphics\\..\\sfx\\maps\\fx_only.tga");
	EXPECT_EQ(CAssetPathResult::FailureParentComponent, r.Failure);
}

TEST_F(CUTAssetPaths, EmptyForms)
{
	const char *forms[] = { "", "   ", "R:\\", "R:\\graphics", "R:\\graphics\\", "\\\\amiga\\3d\\database\\" };
	for (uint i = 0; i < sizeof(forms) / sizeof(forms[0]); ++i)
	{
		CAssetPathResult r = m_Paths.resolveFile(forms[i]);
		EXPECT_EQ(CAssetPathResult::FailureEmpty, r.Failure) << "'" << forms[i] << "': " << r.Message;
	}
	EXPECT_EQ(CAssetPathResult::FailureEmpty, m_Paths.findTexture("", nullptr).Failure);
}

TEST_F(CUTAssetPaths, OutsideGraphics)
{
	CAssetPathResult r = m_Paths.resolveFile("R:\\leveldesign\\x.primitive");
	EXPECT_EQ(CAssetPathResult::FailureOutsideGraphics, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleOutsideGraphics, r.Rule);
	EXPECT_TRUE(r.Path.empty());
	// Names where it points, and the authored and normalised strings
	EXPECT_NE(std::string::npos, r.Message.find(m_Root + "leveldesign/x.primitive")) << r.Message;
	EXPECT_NE(std::string::npos, r.Message.find("R:\\leveldesign\\x.primitive")) << r.Message;
	EXPECT_NE(std::string::npos, r.Message.find("R:/leveldesign/x.primitive")) << r.Message;
	const char *others[] = { "R:\\code\\a.png", "R:\\sound\\a.wav", "R:\\pipeline\\export\\a.shape", "R:\\build_win32\\a.exe", "R:\\patchman\\a", "R:\\redist\\a" };
	for (uint i = 0; i < sizeof(others) / sizeof(others[0]); ++i)
		EXPECT_EQ(CAssetPathResult::FailureOutsideGraphics, m_Paths.resolveFile(others[i]).Failure) << others[i];
	// Never searched for by bare name
	EXPECT_EQ(CAssetPathResult::FailureOutsideGraphics, m_Paths.resolveTexture("R:\\leveldesign\\fx_only.tga").Failure);

	// Without a project root it is still outside the graphics folder
	CAssetPaths g;
	std::string error;
	ASSERT_TRUE(g.initFromGraphicsFolder(m_Graphics, error)) << error;
	EXPECT_TRUE(g.projectRoot().empty());
	r = g.resolveFile("R:\\leveldesign\\x.primitive");
	EXPECT_EQ(CAssetPathResult::FailureOutsideGraphics, r.Failure);
	EXPECT_TRUE(g.resolveFile("R:\\graphics\\sfx\\maps\\fx_only.tga").ok());
}

TEST_F(CUTAssetPaths, UnknownPrefix)
{
	CAssetPathResult r = m_Paths.resolveFile("E:\\Work\\fx_only.tga");
	EXPECT_EQ(CAssetPathResult::FailureUnknownPrefix, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleUnknownPrefix, r.Rule);
	EXPECT_NE(std::string::npos, r.Message.find("Work")) << r.Message;
	// A texture goes on to the bare-name search, and the result says why
	r = m_Paths.resolveTexture("E:\\Work\\fx_only.tga");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleBareName, r.Rule);
	EXPECT_EQ(CAssetPathResult::FailureUnknownPrefix, r.PathFailure);
	EXPECT_EQ(CAssetPathResult::RuleUnknownPrefix, r.PathRule);
	EXPECT_EQ("sfx/maps/fx_only.tga", r.Relative);
	EXPECT_NE(std::string::npos, r.Message.find("Work")) << r.Message;
}

TEST_F(CUTAssetPaths, NotFound)
{
	CAssetPathResult r = m_Paths.resolveFile("R:\\graphics\\stuff\\nothere\\a.png");
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleComponentMatch, r.Rule);
	EXPECT_TRUE(r.Path.empty());
	EXPECT_NE(std::string::npos, r.Message.find("nothere")) << r.Message;
	EXPECT_FALSE(r.Remedy.empty());
	r = m_Paths.resolveFile("R:\\graphics\\stuff\\fyros\\_textures\\zz.png");
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.Failure);
	// A folder is not a file
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.resolveFile("R:\\graphics\\stuff\\fyros").Failure);
	// A texture found nowhere: both the path and the bare name are reported
	r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\zz.png");
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.Failure);
	EXPECT_EQ(CAssetPathResult::RuleBareName, r.Rule);
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.PathFailure);
	EXPECT_EQ(CAssetPathResult::RuleComponentMatch, r.PathRule);
	EXPECT_NE(std::string::npos, r.Message.find("zz.png")) << r.Message;
	EXPECT_NE(std::string::npos, r.Message.find("texture folders")) << r.Message;
}

TEST_F(CUTAssetPaths, AmbiguousCase)
{
	// Two folders that differ only in case: only a case-sensitive file system can hold them
	m_Scratch.mkdir("proj/graphics/dup");
	m_Scratch.mkdir("proj/graphics/DUP");
	std::vector<std::string> dirs;
	NLMISC::CPath::getPathContent(m_Graphics, false, true, false, dirs, nullptr, true);
	uint dups = 0;
	for (uint i = 0; i < dirs.size(); ++i)
		if (NLMISC::toLowerAscii(dirs[i]) == NLMISC::toLowerAscii(m_Graphics + "dup/"))
			++dups;
	if (dups < 2)
		GTEST_SKIP() << "the file system of " << m_Graphics << " is case-insensitive";
	m_Scratch.write("proj/graphics/dup/t.tga", "1");
	m_Paths.clearCache();
	CAssetPathResult r = m_Paths.resolveFile("R:\\graphics\\Dup\\t.tga");
	EXPECT_EQ(CAssetPathResult::FailureAmbiguousCase, r.Failure);
	EXPECT_EQ(2u, r.Candidates.size());
	// An exact match is not ambiguous
	EXPECT_TRUE(m_Paths.resolveFile("R:\\graphics\\dup\\t.tga").ok());
}

TEST_F(CUTAssetPaths, OtherExtension)
{
	// b.png is authored, b.tga exists
	CAssetPathResult r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\b.png");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleOtherExtension, r.Rule);
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.PathFailure);
	EXPECT_EQ("Stuff/Fyros/_Textures/b.tga", r.Relative);
	EXPECT_NE(std::string::npos, r.Message.find("b.tga")) << r.Message;
	// The order is png, tga, dds, jpg
	r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\c.tga"); // c.png and c.dds exist
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("Stuff/Fyros/_Textures/c.png", r.Relative);
	r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\d.png"); // d.tga and d.dds exist
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("Stuff/Fyros/_Textures/d.tga", r.Relative);
	r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\e.tga");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("Stuff/Fyros/_Textures/e.jpg", r.Relative);
	// The exact file wins over the other extensions
	r = m_Paths.resolveTexture("R:\\graphics\\stuff\\fyros\\_textures\\c.dds");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleGraphicsPrefix, r.Rule);
	EXPECT_EQ("Stuff/Fyros/_Textures/c.dds", r.Relative);
	// resolveFile never substitutes an extension
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.resolveFile("R:\\graphics\\stuff\\fyros\\_textures\\b.png").Failure);
}

TEST_F(CUTAssetPaths, BareNameFallbackFromAPath)
{
	// The authored folder is wrong, the bare name is in a texture folder
	CAssetPathResult r = m_Paths.resolveTexture("R:\\graphics\\stuff\\tryker\\_textures\\fx_only.tga");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleBareName, r.Rule);
	EXPECT_EQ(CAssetPathResult::FailureNotFound, r.PathFailure);
	EXPECT_EQ("sfx/maps/fx_only.tga", r.Relative);
	// A bare name as authored
	r = m_Paths.resolveTexture("fx_only.tga");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(CAssetPathResult::RuleBareName, r.Rule);
	// The stem with another extension in a texture folder
	r = m_Paths.resolveTexture("other_ext.tga");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("sfx/maps/other_ext.dds", r.Relative);
}

TEST_F(CUTAssetPaths, BareNameAmbiguity)
{
	// The same name in two folders with different contents is reported, not picked
	CAssetPathResult r = m_Paths.findTexture("diff.tga", nullptr);
	EXPECT_EQ(CAssetPathResult::FailureAmbiguous, r.Failure);
	ASSERT_EQ(2u, r.Candidates.size());
	EXPECT_EQ(m_Graphics + "Stuff/Fyros/_Textures/diff.tga", r.Candidates[0]);
	EXPECT_EQ(m_Graphics + "sfx/maps/diff.tga", r.Candidates[1]);
	EXPECT_TRUE(r.Path.empty());
	EXPECT_FALSE(r.Remedy.empty());
	// Identical copies are no ambiguity; the copies are listed
	r = m_Paths.findTexture("SAME.TGA", nullptr);
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ(2u, r.Candidates.size());
	EXPECT_EQ(m_Graphics + "Stuff/Fyros/_Textures/same.tga", r.Path);
	// A path is cut to its bare name
	r = m_Paths.findTexture("C:\\elsewhere\\fx_only.tga", nullptr);
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("sfx/maps/fx_only.tga", r.Relative);
}

TEST_F(CUTAssetPaths, ExtraFolders)
{
	m_Scratch.write("proj/graphics/Stuff/Fyros/Max/local.tga", "local");
	m_Scratch.write("proj/graphics/Stuff/Fyros/Max/diff.tga", "diff three");
	m_Paths.clearCache();
	std::vector<std::string> extra;
	extra.push_back(m_Graphics + "Stuff/Fyros/Max");
	extra.push_back(m_Scratch.dir() + "proj/leveldesign"); // not inside graphics: skipped, and said so
	CAssetPathResult r = m_Paths.findTexture("local.tga", &extra);
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("Stuff/Fyros/Max/local.tga", r.Relative);
	EXPECT_NE(std::string::npos, r.Message.find("extra folder skipped")) << r.Message;
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.findTexture("local.tga", nullptr).Failure);
	r = m_Paths.findTexture("diff.tga", &extra);
	EXPECT_EQ(CAssetPathResult::FailureAmbiguous, r.Failure);
	EXPECT_EQ(3u, r.Candidates.size());
}

TEST_F(CUTAssetPaths, TextureFolderErrors)
{
	std::vector<std::string> folders;
	folders.push_back("stuff/fyros/_textures");
	folders.push_back("STUFF/FYROS/_TEXTURES"); // the same folder once
	folders.push_back("stuff/missing");
	folders.push_back(m_Root + "leveldesign");
	folders.push_back("../leveldesign");
	m_Paths.setTextureFolders(folders);
	ASSERT_EQ(1u, m_Paths.textureFolders().size());
	EXPECT_EQ(m_Graphics + "Stuff/Fyros/_Textures/", m_Paths.textureFolders()[0]);
	ASSERT_EQ(3u, m_Paths.textureFolderErrors().size());
	EXPECT_NE(std::string::npos, m_Paths.textureFolderErrors()[0].find("missing"));
	EXPECT_NE(std::string::npos, m_Paths.textureFolderErrors()[1].find("not inside the graphics folder"));
	EXPECT_NE(std::string::npos, m_Paths.textureFolderErrors()[2].find(".."));
}

TEST_F(CUTAssetPaths, Reverse)
{
	// The case of the file system, backslashes, R:\graphics
	CAssetPathResult r = m_Paths.toAuthoredPath(m_Graphics + "stuff/fyros/_textures/mixed_case.png");
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("R:\\graphics\\Stuff\\Fyros\\_Textures\\Mixed_Case.PNG", r.Authored);
	EXPECT_EQ(CAssetPathResult::RuleReverse, r.Rule);
	EXPECT_EQ("Stuff/Fyros/_Textures/Mixed_Case.PNG", r.Relative);
	// It resolves back to the same file
	CAssetPathResult back = m_Paths.resolveTexture(r.Authored);
	ASSERT_TRUE(back.ok()) << back.Message;
	EXPECT_EQ(r.Path, back.Path);
	// Backslashes in the input
	std::string dos = m_Graphics + "sfx\\maps\\fx_only.tga";
	r = m_Paths.toAuthoredPath(dos);
	ASSERT_TRUE(r.ok()) << r.Message;
	EXPECT_EQ("R:\\graphics\\sfx\\maps\\fx_only.tga", r.Authored);
	// Outside the graphics folder, missing, the folder itself
	r = m_Paths.toAuthoredPath(m_Root + "leveldesign/x.primitive");
	EXPECT_EQ(CAssetPathResult::FailureNotUnderGraphics, r.Failure);
	EXPECT_FALSE(r.Remedy.empty());
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.toAuthoredPath(m_Graphics + "sfx/maps/nothere.tga").Failure);
	EXPECT_EQ(CAssetPathResult::FailureNotUnderGraphics, m_Paths.toAuthoredPath(m_Graphics).Failure);
	EXPECT_EQ(CAssetPathResult::FailureParentComponent, m_Paths.toAuthoredPath(m_Graphics + "sfx/../../leveldesign/x.primitive").Failure);
	// The bare name NeL data stores
	EXPECT_EQ("Mixed_Case.PNG", CAssetPaths::bareName(m_Graphics + "Stuff/Fyros/_Textures/Mixed_Case.PNG"));
	EXPECT_EQ("a.png", CAssetPaths::bareName("R:\\graphics\\stuff\\a.png"));
}

TEST_F(CUTAssetPaths, ListingCache)
{
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.resolveFile("R:\\graphics\\sfx\\maps\\late.tga").Failure);
	m_Scratch.write("proj/graphics/sfx/maps/late.tga", "late");
	// The listing is cached until clearCache
	EXPECT_EQ(CAssetPathResult::FailureNotFound, m_Paths.resolveFile("R:\\graphics\\sfx\\maps\\late.tga").Failure);
	m_Paths.clearCache();
	EXPECT_TRUE(m_Paths.resolveFile("R:\\graphics\\sfx\\maps\\late.tga").ok());
}

TEST_F(CUTAssetPaths, NoProcessWideState)
{
	// Two objects on two projects do not see each other
	m_Scratch.mkdir("other/.nel");
	m_Scratch.write("other/graphics/sfx/maps/only_other.tga", "other");
	CAssetPaths other;
	std::string error;
	ASSERT_TRUE(other.initFromRoot(m_Scratch.dir() + "other", error)) << error;
	EXPECT_TRUE(other.resolveFile("R:\\graphics\\sfx\\maps\\only_other.tga").ok());
	EXPECT_FALSE(m_Paths.resolveFile("R:\\graphics\\sfx\\maps\\only_other.tga").ok());
	EXPECT_FALSE(other.resolveFile("R:\\graphics\\sfx\\maps\\fx_only.tga").ok());
	EXPECT_TRUE(m_Paths.resolveFile("R:\\graphics\\sfx\\maps\\fx_only.tga").ok());
}

TEST(CUTAssetPathNames, EveryRuleAndFailureHasAName)
{
	for (int i = CAssetPathResult::RuleNone; i <= CAssetPathResult::RuleReverse; ++i)
		EXPECT_STRNE("?", CAssetPathResult::ruleName((CAssetPathResult::TRule)i));
	for (int i = CAssetPathResult::FailureNone; i <= CAssetPathResult::FailureNotUnderGraphics; ++i)
		EXPECT_STRNE("?", CAssetPathResult::failureName((CAssetPathResult::TFailure)i));
}

/* end of file */
