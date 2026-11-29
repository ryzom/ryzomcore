/**
 * \file ut_mtled_project.test.cpp
 * \brief Project discovery on synthetic folder trees, and the command line.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "command_line.h"
#include "project.h"
#include "test_tree.h"

#include <QDir>

#include <gtest/gtest.h>

namespace {

/// Runs in another current directory and comes back.
class CCurrentDirectory
{
public:
	explicit CCurrentDirectory(const QString &path)
	    : m_Previous(QDir::currentPath())
	{
		QDir::setCurrent(path);
	}
	~CCurrentDirectory()
	{
		QDir::setCurrent(m_Previous);
	}

private:
	QString m_Previous;
};

} // namespace

TEST(CUTMtledProject, rootFromOpenedFile)
{
	CScratchDir scratch;
	ASSERT_TRUE(scratch.isValid());
	makeTestProject(scratch);
	const CProject project = CProject::discover(scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max"), QString(), QString());
	EXPECT_TRUE(project.canBrowse()) << project.problem().toStdString();
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.graphics(), scratch.filePath("project/graphics"));
}

TEST(CUTMtledProject, rootFromOpenedFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::discover(scratch.filePath("project/graphics/landscape"), QString(), QString());
	EXPECT_TRUE(project.canBrowse());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
}

TEST(CUTMtledProject, rootFromCurrentDirectory)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CCurrentDirectory current(scratch.filePath("project/graphics/characters"));
	const CProject project = CProject::discover(QString(), QString(), QString());
	EXPECT_TRUE(project.canBrowse());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.searchStart(), scratch.filePath("project/graphics/characters"));
}

TEST(CUTMtledProject, rootFromTheFolderOfTheToolsTerminal)
{
	// the tools terminal of the quick start (cmd_tools.bat) starts in <root>/.nel/tools, on the real path of the root
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "project/.nel/tools/");
	CCurrentDirectory current(scratch.filePath("project/.nel/tools"));
	const CProject project = CProject::discover(QString(), QString(), QString());
	EXPECT_TRUE(project.canBrowse()) << project.problem().toStdString();
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.graphics(), scratch.filePath("project/graphics"));
	EXPECT_EQ(project.relativePath(scratch.filePath("project/graphics/landscape/canopy.max")), QString("landscape/canopy.max"));
}

namespace {

/// The folders (ending with '/') and files given, and that current directory: the disk of a drive this machine does
/// not have, for CProject::discover
CProject::SFileSystem givenFileSystem(const QStringList &entries, const QString &currentDirectory)
{
	QStringList all;
	QStringList folders;
	for (const QString &entry : entries)
	{
		all << CProject::normalisePath(entry);
		if (entry.endsWith('/'))
			folders << CProject::normalisePath(entry);
	}
	CProject::SFileSystem fileSystem;
	fileSystem.CurrentDirectory = currentDirectory;
	fileSystem.Exists = [all](const QString &path) { return all.contains(CProject::normalisePath(path), Qt::CaseInsensitive); };
	fileSystem.IsDirectory = [folders](const QString &path) { return folders.contains(CProject::normalisePath(path), Qt::CaseInsensitive); };
	return fileSystem;
}

} // namespace

TEST(CUTMtledProject, noArgumentsBelowARootAtTheTopOfADrive)
{
	// The quick start maps its root to a drive (R:, _r_init.bat): in the tools terminal a developer goes to a folder of
	// the graphics there and starts the editor without arguments. The folders are those of a drive letter no drive of
	// this machine has, given as values.
	const QStringList tree = QStringList() << "Q:/"
	                                       << "Q:/.nel/"
	                                       << "Q:/.nel/tools/"
	                                       << "Q:/graphics/"
	                                       << "Q:/graphics/stuff/"
	                                       << "Q:/graphics/stuff/fyros/"
	                                       << "Q:/graphics/stuff/fyros/fy_hof_armor.max";
	CProject::SFileSystem fileSystem = givenFileSystem(tree, "Q:/graphics/stuff/fyros");
	const CProject project = CProject::discover(QString(), QString(), QString(), fileSystem);
	EXPECT_TRUE(project.canBrowse()) << project.problem().toStdString();
	EXPECT_EQ(project.searchStart(), QString("Q:/graphics/stuff/fyros"));
	EXPECT_EQ(project.root(), QString("Q:/"));
	EXPECT_EQ(project.graphics(), QString("Q:/graphics"));
	EXPECT_EQ(project.relativePath("Q:/graphics/stuff/fyros/fy_hof_armor.max"), QString("stuff/fyros/fy_hof_armor.max"));

	// a file named from there, the start folder of the terminal on the drive, and the top of the drive
	const CProject opened = CProject::discover("fy_hof_armor.max", QString(), QString(), fileSystem);
	EXPECT_EQ(opened.searchStart(), QString("Q:/graphics/stuff/fyros/fy_hof_armor.max"));
	EXPECT_EQ(opened.root(), QString("Q:/"));
	fileSystem.CurrentDirectory = "Q:/.nel/tools";
	EXPECT_EQ(CProject::discover(QString(), QString(), QString(), fileSystem).graphics(), QString("Q:/graphics"));
	fileSystem.CurrentDirectory = "Q:/";
	EXPECT_EQ(CProject::discover(QString(), QString(), QString(), fileSystem).root(), QString("Q:/"));
	EXPECT_EQ(CProject::discover(QString(), "Q:/", QString(), fileSystem).graphics(), QString("Q:/graphics"));

	// the same project at the real path of the root gives the same paths inside the graphics folder
	const QStringList real = QStringList() << "P:/"
	                                       << "P:/work/"
	                                       << "P:/work/ryzomcore/"
	                                       << "P:/work/ryzomcore/.nel/"
	                                       << "P:/work/ryzomcore/graphics/"
	                                       << "P:/work/ryzomcore/graphics/stuff/"
	                                       << "P:/work/ryzomcore/graphics/stuff/fyros/";
	const CProject atRealPath = CProject::discover(QString(), QString(), QString(), givenFileSystem(real, "P:/work/ryzomcore/graphics/stuff/fyros"));
	EXPECT_EQ(atRealPath.root(), QString("P:/work/ryzomcore"));
	EXPECT_EQ(atRealPath.relativePath("P:/work/ryzomcore/graphics/stuff/fyros/fy_hof_armor.max"), QString("stuff/fyros/fy_hof_armor.max"));
}

TEST(CUTMtledProject, theSearchStopsAtTheTopOfADrive)
{
	CProject::SFileSystem fileSystem = givenFileSystem(QStringList() << "Q:/"
	                                                                 << "Q:/graphics/"
	                                                                 << "Q:/graphics/stuff/",
	    "Q:/graphics/stuff");
	const CProject project = CProject::discover(QString(), QString(), QString(), fileSystem);
	EXPECT_FALSE(project.canBrowse());
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_TRUE(project.problem().contains("Q:/graphics/stuff")) << project.problem().toStdString();
	EXPECT_TRUE(project.problem().contains(".nel")) << project.problem().toStdString();
}

TEST(CUTMtledProject, rootOptionComesFirst)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "other/.nel/"
	                           << "other/graphics/");
	// --root wins over the opened path
	const CProject project = CProject::discover(scratch.filePath("project/graphics/landscape/canopy.max"), scratch.filePath("other"), QString());
	EXPECT_TRUE(project.canBrowse());
	EXPECT_EQ(project.root(), scratch.filePath("other"));
	EXPECT_EQ(project.graphics(), scratch.filePath("other/graphics"));
}

TEST(CUTMtledProject, nearestRootWins)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "outer/.nel/"
	                           << "outer/graphics/"
	                           << "outer/inner/.nel/"
	                           << "outer/inner/graphics/model.max");
	const CProject project = CProject::discover(scratch.filePath("outer/inner/graphics/model.max"), QString(), QString());
	EXPECT_EQ(project.root(), scratch.filePath("outer/inner"));
}

TEST(CUTMtledProject, nelFileIsNotARoot)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "fake/.nel"
	                           << "fake/graphics/model.max");
	// a file named .nel does not make a root
	EXPECT_NE(CProject::findRoot(scratch.filePath("fake/graphics/model.max")), scratch.filePath("fake"));
}

TEST(CUTMtledProject, noRootNamesTheRuleAndBothOptions)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "bare/graphics/model.max");
	// the scratch folder lies in the build tree, which has no .nel above it on this machine; the test
	// looks for that before relying on it
	if (!CProject::findRoot(scratch.path()).isEmpty())
		GTEST_SKIP() << "a folder above the build tree contains '.nel': " << CProject::findRoot(scratch.path()).toStdString();
	const CProject project = CProject::discover(scratch.filePath("bare/graphics/model.max"), QString(), QString());
	EXPECT_FALSE(project.canBrowse());
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_TRUE(project.graphics().isEmpty());
	EXPECT_TRUE(project.problem().contains(".nel"));
	EXPECT_TRUE(project.problem().contains("--root"));
	EXPECT_TRUE(project.problem().contains("--graphics"));
}

TEST(CUTMtledProject, rootWithoutGraphics)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "empty/.nel/"
	                           << "empty/code/");
	const CProject project = CProject::discover(scratch.filePath("empty/code"), QString(), QString());
	EXPECT_FALSE(project.canBrowse());
	EXPECT_EQ(project.root(), scratch.filePath("empty"));
	EXPECT_TRUE(project.problem().contains("graphics"));
}

TEST(CUTMtledProject, graphicsOptionWithoutRoot)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "checkout/stuff/model.max");
	if (!CProject::findRoot(scratch.path()).isEmpty())
		GTEST_SKIP() << "a folder above the build tree contains '.nel'";
	const CProject project = CProject::discover(QString(), scratch.filePath("checkout"), scratch.filePath("checkout"));
	EXPECT_TRUE(project.canBrowse()) << project.problem().toStdString();
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_EQ(project.graphics(), scratch.filePath("checkout"));
}

TEST(CUTMtledProject, graphicsOptionOverridesTheProjectGraphics)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "elsewhere/model.max");
	const CProject project = CProject::discover(scratch.filePath("project/graphics"), QString(), scratch.filePath("elsewhere"));
	EXPECT_TRUE(project.canBrowse());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.graphics(), scratch.filePath("elsewhere"));
}

TEST(CUTMtledProject, missingGraphicsOption)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::discover(scratch.filePath("project"), QString(), scratch.filePath("nowhere"));
	EXPECT_FALSE(project.canBrowse());
	EXPECT_TRUE(project.problem().contains("--graphics"));
}

TEST(CUTMtledProject, missingStart)
{
	CScratchDir scratch;
	const CProject project = CProject::discover(scratch.filePath("does/not/exist.max"), QString(), QString());
	EXPECT_FALSE(project.canBrowse());
	EXPECT_TRUE(project.problem().contains("does not exist"));
}

TEST(CUTMtledProject, neverCreatesNel)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "a/b/c/model.max"
	                           << "d/graphics/");
	makeTestProject(scratch);
	const int before = scratch.countNelDirectories();
	CProject::discover(scratch.filePath("a/b/c/model.max"), QString(), QString());
	CProject::discover(QString(), scratch.filePath("a/b"), QString());
	CProject::discover(QString(), scratch.filePath("d"), scratch.filePath("d/graphics"));
	CProject::discover(scratch.filePath("project/graphics/landscape/canopy.max"), QString(), QString());
	{
		CCurrentDirectory current(scratch.filePath("a/b/c"));
		CProject::discover(QString(), QString(), QString());
	}
	EXPECT_EQ(scratch.countNelDirectories(), before);
	EXPECT_EQ(before, 1);
}

TEST(CUTMtledProject, pathsInsideTheGraphicsFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::discover(scratch.filePath("project"), QString(), QString());
	ASSERT_TRUE(project.canBrowse());
	EXPECT_TRUE(project.containsPath(scratch.filePath("project/graphics")));
	EXPECT_TRUE(project.containsPath(scratch.filePath("project/graphics/landscape/canopy.max")));
	EXPECT_FALSE(project.containsPath(scratch.filePath("project")));
	EXPECT_FALSE(project.containsPath(scratch.filePath("project/graphics_old/x.max")));
	EXPECT_EQ(project.relativePath(scratch.filePath("project/graphics/landscape/canopy.max")), QString("landscape/canopy.max"));
	EXPECT_EQ(project.relativePath(scratch.filePath("project/graphics")), QString(""));
	EXPECT_TRUE(project.relativePath(scratch.filePath("project/code")).isNull());
}

TEST(CUTMtledProject, aRootAtTheTopOfADrive)
{
	// A drive mapped to the project root ('R:/' at NeL level) or a graphics folder at the top of a
	// drive (--graphics X:/), with a drive letter none of this machine's drives has: the path functions
	// on the folders as given, nothing looks at the disk
	EXPECT_EQ(CProject::normalisePath("Q:/"), QString("Q:/"));
	EXPECT_EQ(CProject::graphicsOfRoot("Q:/"), QString("Q:/graphics"));
	EXPECT_EQ(CProject::graphicsOfRoot("C:/projects/ryzom"), QString("C:/projects/ryzom/graphics"));

	const CProject root = CProject::forFolders("Q:/", CProject::graphicsOfRoot("Q:/"));
	EXPECT_EQ(root.root(), QString("Q:/"));
	EXPECT_EQ(root.graphics(), QString("Q:/graphics"));
	EXPECT_TRUE(root.containsPath("Q:/graphics"));
	EXPECT_TRUE(root.containsPath("Q:\\graphics\\stuff\\fyros\\x.max"));
	EXPECT_EQ(root.relativePath("Q:/graphics/stuff/fyros/x.max"), QString("stuff/fyros/x.max"));
	EXPECT_EQ(root.relativePath("Q:/graphics"), QString(""));
	EXPECT_FALSE(root.containsPath("Q:/leveldesign/x.max"));
	EXPECT_FALSE(root.containsPath("Q:/graphics_old/x.max"));
	EXPECT_TRUE(root.relativePath("Q:/leveldesign/x.max").isNull());

	const CProject graphics = CProject::forFolders(QString(), "Q:/");
	EXPECT_EQ(graphics.graphics(), QString("Q:/"));
	EXPECT_TRUE(graphics.containsPath("Q:/"));
	EXPECT_TRUE(graphics.containsPath("Q:/stuff/x.max"));
	EXPECT_EQ(graphics.relativePath("Q:/stuff/x.max"), QString("stuff/x.max"));
	EXPECT_EQ(graphics.relativePath("Q:/"), QString(""));
	EXPECT_FALSE(graphics.containsPath("C:/stuff/x.max"));
#ifndef Q_OS_WIN
	const CProject top = CProject::forFolders("/", CProject::graphicsOfRoot("/"));
	EXPECT_EQ(top.graphics(), QString("/graphics"));
	EXPECT_EQ(top.relativePath("/graphics/stuff/x.max"), QString("stuff/x.max"));
#endif
}

TEST(CUTMtledCommandLine, options)
{
	SCommandLine commandLine;
	QString error;
	ASSERT_TRUE(parseCommandLine(QStringList() << "editor"
	                                           << "--root"
	                                           << "R:/"
	                                           << "--graphics=G:/graphics"
	                                           << "--driver"
	                                           << "opengl3"
	                                           << "--script"
	                                           << "s.txt"
	                                           << "--offscreen"
	                                           << "--settings"
	                                           << "t.ini"
	                                           << "model.max",
	    commandLine, error))
	    << error.toStdString();
	EXPECT_EQ(commandLine.Root, QString("R:/"));
	EXPECT_EQ(commandLine.Graphics, QString("G:/graphics"));
	EXPECT_EQ(commandLine.Driver, QString("opengl3"));
	EXPECT_EQ(commandLine.Script, QString("s.txt"));
	EXPECT_EQ(commandLine.Settings, QString("t.ini"));
	EXPECT_EQ(commandLine.Open, QString("model.max"));
	EXPECT_TRUE(commandLine.Offscreen);
	EXPECT_TRUE(commandLine.Probe.isEmpty());
}

TEST(CUTMtledCommandLine, refusals)
{
	SCommandLine commandLine;
	QString error;
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--unknown",
	    commandLine, error));
	EXPECT_TRUE(error.contains("--unknown"));
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--root",
	    commandLine, error));
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "a.max"
	                                            << "b.max",
	    commandLine, error));
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--driver"
	                                            << "vulkan",
	    commandLine, error));
	EXPECT_TRUE(error.contains("vulkan"));
}

TEST(CUTMtledCommandLine, offscreenBeforeTheApplication)
{
	char program[] = "editor";
	char offscreen[] = "--offscreen";
	char model[] = "model.max";
	char *with[] = { program, model, offscreen };
	char *without[] = { program, model };
	EXPECT_TRUE(hasOffscreenArgument(3, with));
	EXPECT_FALSE(hasOffscreenArgument(2, without));
}
