/**
 * \file ut_mtled_project.test.cpp
 * \brief The project of a file (the nearest folder above it that holds '.nel'), the project the command
 * line states (--root, --graphics), the files a project admits, the path functions, and the command line.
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

/// The folders (ending with '/') and files given, and that current directory: the disk of a drive this machine does
/// not have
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

TEST(CUTMtledProject, theProjectOfAFile)
{
	CScratchDir scratch;
	ASSERT_TRUE(scratch.isValid());
	makeTestProject(scratch);
	const QString file = scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	const CProject project = CProject::ofFile(file);
	EXPECT_TRUE(project.isValid()) << project.problem().toStdString();
	EXPECT_FALSE(project.isStated());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.graphics(), scratch.filePath("project/graphics"));
	EXPECT_EQ(project.foundFrom(), file);
	QString reason;
	EXPECT_TRUE(project.admits(file, reason)) << reason.toStdString();
	EXPECT_EQ(project.relativePath(file), QString("characters/fyros/fy_hof_armor.max"));
}

TEST(CUTMtledProject, aDefaultProjectIsNoneAndSaysNothing)
{
	const CProject none;
	EXPECT_FALSE(none.isValid());
	EXPECT_TRUE(none.problem().isEmpty());
	QString reason;
	EXPECT_FALSE(none.admits("C:/somewhere/model.max", reason));
	EXPECT_FALSE(reason.isEmpty());
}

TEST(CUTMtledProject, theNearestRootWins)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "outer/.nel/"
	                           << "outer/graphics/"
	                           << "outer/inner/.nel/"
	                           << "outer/inner/graphics/model.max");
	const CProject project = CProject::ofFile(scratch.filePath("outer/inner/graphics/model.max"));
	EXPECT_TRUE(project.isValid()) << project.problem().toStdString();
	EXPECT_EQ(project.root(), scratch.filePath("outer/inner"));
}

TEST(CUTMtledProject, aNelFileIsNotARoot)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "fake/.nel"
	                           << "fake/graphics/model.max");
	// a file named .nel does not make a root
	EXPECT_NE(CProject::findRoot(scratch.filePath("fake/graphics/model.max")), scratch.filePath("fake"));
}

TEST(CUTMtledProject, aFileInNoProjectNamesTheFileTheRuleAndTheRemedy)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "bare/graphics/model.max");
	// the scratch folder lies in the build tree, which has no .nel above it on this machine; the test
	// looks for that before relying on it
	if (!CProject::findRoot(scratch.path()).isEmpty())
		GTEST_SKIP() << "a folder above the build tree contains '.nel': " << CProject::findRoot(scratch.path()).toStdString();
	const QString file = scratch.filePath("bare/graphics/model.max");
	const CProject project = CProject::ofFile(file);
	EXPECT_FALSE(project.isValid());
	// never a guessed root
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_TRUE(project.graphics().isEmpty());
	EXPECT_TRUE(project.problem().contains(QDir::toNativeSeparators(file))) << project.problem().toStdString();
	EXPECT_TRUE(project.problem().contains("holds a '.nel' folder")) << project.problem().toStdString();
	EXPECT_TRUE(project.problem().contains("--root"));
	EXPECT_TRUE(project.problem().contains("--graphics"));
	QString reason;
	EXPECT_FALSE(project.admits(file, reason));
	EXPECT_EQ(reason, project.problem());
}

TEST(CUTMtledProject, aFileBesideTheGraphicsFolderOfItsProject)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "project/leveldesign/model.max");
	const CProject project = CProject::ofFile(scratch.filePath("project/leveldesign/model.max"));
	EXPECT_FALSE(project.isValid());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_TRUE(project.problem().contains("not in its graphics folder")) << project.problem().toStdString();
	// a root without a graphics folder says so
	scratch.make(QStringList() << "empty/.nel/"
	                           << "empty/code/model.obj");
	const CProject empty = CProject::ofFile(scratch.filePath("empty/code/model.obj"));
	EXPECT_FALSE(empty.isValid());
	EXPECT_TRUE(empty.problem().contains("which does not exist")) << empty.problem().toStdString();
}

TEST(CUTMtledProject, aFileThatDoesNotExist)
{
	CScratchDir scratch;
	const CProject project = CProject::ofFile(scratch.filePath("does/not/exist.max"));
	EXPECT_FALSE(project.isValid());
	EXPECT_TRUE(project.problem().contains("does not exist"));
}

TEST(CUTMtledProject, aRootAtTheTopOfADrive)
{
	// The quick start maps its root to a drive (R:, _r_init.bat): a file of the graphics there finds the root at
	// the top of the drive. The folders are those of a drive letter no drive of this machine has, given as values.
	const QStringList tree = QStringList() << "Q:/"
	                                       << "Q:/.nel/"
	                                       << "Q:/.nel/tools/"
	                                       << "Q:/graphics/"
	                                       << "Q:/graphics/stuff/"
	                                       << "Q:/graphics/stuff/fyros/"
	                                       << "Q:/graphics/stuff/fyros/fy_hof_armor.max";
	CProject::SFileSystem fileSystem = givenFileSystem(tree, "Q:/graphics/stuff/fyros");
	const CProject project = CProject::ofFile("fy_hof_armor.max", fileSystem);
	EXPECT_TRUE(project.isValid()) << project.problem().toStdString();
	EXPECT_EQ(project.foundFrom(), QString("Q:/graphics/stuff/fyros/fy_hof_armor.max"));
	EXPECT_EQ(project.root(), QString("Q:/"));
	EXPECT_EQ(project.graphics(), QString("Q:/graphics"));
	EXPECT_EQ(project.relativePath("Q:/graphics/stuff/fyros/fy_hof_armor.max"), QString("stuff/fyros/fy_hof_armor.max"));
	// --root at the top of the drive
	const CProject stated = CProject::stated("Q:/", QString(), fileSystem);
	EXPECT_TRUE(stated.isValid()) << stated.problem().toStdString();
	EXPECT_EQ(stated.graphics(), QString("Q:/graphics"));

	// the same project at the real path of the root gives the same paths inside the graphics folder
	const QStringList real = QStringList() << "P:/"
	                                       << "P:/work/"
	                                       << "P:/work/ryzomcore/"
	                                       << "P:/work/ryzomcore/.nel/"
	                                       << "P:/work/ryzomcore/graphics/"
	                                       << "P:/work/ryzomcore/graphics/stuff/"
	                                       << "P:/work/ryzomcore/graphics/stuff/fyros/"
	                                       << "P:/work/ryzomcore/graphics/stuff/fyros/fy_hof_armor.max";
	const CProject atRealPath = CProject::ofFile("P:/work/ryzomcore/graphics/stuff/fyros/fy_hof_armor.max", givenFileSystem(real, "P:/"));
	EXPECT_EQ(atRealPath.root(), QString("P:/work/ryzomcore"));
	EXPECT_EQ(atRealPath.relativePath("P:/work/ryzomcore/graphics/stuff/fyros/fy_hof_armor.max"), QString("stuff/fyros/fy_hof_armor.max"));
	EXPECT_FALSE(atRealPath.sameAs(project));
#ifdef Q_OS_WIN
	// the case of a path does not make another project on Windows
	EXPECT_TRUE(atRealPath.sameAs(CProject::forFolders("P:/work/RyzomCore", "P:/work/ryzomcore/Graphics")));
#endif
}

TEST(CUTMtledProject, theSearchStopsAtTheTopOfADrive)
{
	CProject::SFileSystem fileSystem = givenFileSystem(QStringList() << "Q:/"
	                                                                 << "Q:/graphics/"
	                                                                 << "Q:/graphics/stuff/"
	                                                                 << "Q:/graphics/stuff/model.max",
	    "Q:/graphics/stuff");
	const CProject project = CProject::ofFile("model.max", fileSystem);
	EXPECT_FALSE(project.isValid());
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_TRUE(project.problem().contains("Q:")) << project.problem().toStdString();
	EXPECT_TRUE(project.problem().contains(".nel")) << project.problem().toStdString();
}

TEST(CUTMtledProject, aStatedRootHoldsEveryFileOfTheRun)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "other/.nel/"
	                           << "other/graphics/model.max");
	const CProject stated = CProject::stated(scratch.filePath("other"), QString());
	EXPECT_TRUE(stated.isValid()) << stated.problem().toStdString();
	EXPECT_TRUE(stated.isStated());
	EXPECT_EQ(stated.root(), scratch.filePath("other"));
	EXPECT_EQ(stated.graphics(), scratch.filePath("other/graphics"));
	QString reason;
	EXPECT_TRUE(stated.admits(scratch.filePath("other/graphics/model.max"), reason));
	// a file of another project is refused with the reason: the stated project holds for the run
	EXPECT_FALSE(stated.admits(scratch.filePath("project/graphics/landscape/canopy.max"), reason));
	EXPECT_TRUE(reason.contains("--root or --graphics")) << reason.toStdString();
	EXPECT_TRUE(reason.contains(QDir::toNativeSeparators(scratch.filePath("other/graphics")))) << reason.toStdString();
	// --root names a folder inside a project: the root is searched upward from it
	const CProject inside = CProject::stated(scratch.filePath("project/graphics/landscape"), QString());
	EXPECT_EQ(inside.root(), scratch.filePath("project"));
}

TEST(CUTMtledProject, aStatedGraphicsFolderWithoutARoot)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "checkout/stuff/model.max");
	if (!CProject::findRoot(scratch.path()).isEmpty())
		GTEST_SKIP() << "a folder above the build tree contains '.nel'";
	const CProject project = CProject::stated(QString(), scratch.filePath("checkout"));
	EXPECT_TRUE(project.isValid()) << project.problem().toStdString();
	EXPECT_TRUE(project.root().isEmpty());
	EXPECT_EQ(project.graphics(), scratch.filePath("checkout"));
	QString reason;
	EXPECT_TRUE(project.admits(scratch.filePath("checkout/stuff/model.max"), reason));
}

TEST(CUTMtledProject, aStatedGraphicsFolderOverridesTheProjectGraphics)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "elsewhere/model.max");
	const CProject project = CProject::stated(scratch.filePath("project"), scratch.filePath("elsewhere"));
	EXPECT_TRUE(project.isValid());
	EXPECT_EQ(project.root(), scratch.filePath("project"));
	EXPECT_EQ(project.graphics(), scratch.filePath("elsewhere"));
}

TEST(CUTMtledProject, statedFoldersThatAreNotThere)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject noGraphics = CProject::stated(scratch.filePath("project"), scratch.filePath("nowhere"));
	EXPECT_FALSE(noGraphics.isValid());
	EXPECT_TRUE(noGraphics.problem().contains("--graphics"));
	const CProject noRoot = CProject::stated(scratch.filePath("missing"), QString());
	EXPECT_FALSE(noRoot.isValid());
	EXPECT_TRUE(noRoot.problem().contains("--root"));
	scratch.make(QStringList() << "empty/.nel/");
	const CProject rootWithoutGraphics = CProject::stated(scratch.filePath("empty"), QString());
	EXPECT_FALSE(rootWithoutGraphics.isValid());
	EXPECT_TRUE(rootWithoutGraphics.problem().contains("no graphics folder")) << rootWithoutGraphics.problem().toStdString();
}

TEST(CUTMtledProject, neverCreatesNel)
{
	CScratchDir scratch;
	scratch.make(QStringList() << "a/b/c/model.max"
	                           << "d/graphics/");
	makeTestProject(scratch);
	const int before = scratch.countNelDirectories();
	CProject::ofFile(scratch.filePath("a/b/c/model.max"));
	CProject::stated(scratch.filePath("a/b"), QString());
	CProject::stated(scratch.filePath("d"), scratch.filePath("d/graphics"));
	CProject::ofFile(scratch.filePath("project/graphics/landscape/canopy.max"));
	EXPECT_EQ(scratch.countNelDirectories(), before);
	EXPECT_EQ(before, 1);
}

TEST(CUTMtledProject, pathsInsideTheGraphicsFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::stated(scratch.filePath("project"), QString());
	ASSERT_TRUE(project.isValid());
	EXPECT_TRUE(project.containsPath(scratch.filePath("project/graphics")));
	EXPECT_TRUE(project.containsPath(scratch.filePath("project/graphics/landscape/canopy.max")));
	EXPECT_FALSE(project.containsPath(scratch.filePath("project")));
	EXPECT_FALSE(project.containsPath(scratch.filePath("project/graphics_old/x.max")));
	EXPECT_EQ(project.relativePath(scratch.filePath("project/graphics/landscape/canopy.max")), QString("landscape/canopy.max"));
	EXPECT_EQ(project.relativePath(scratch.filePath("project/graphics")), QString(""));
	EXPECT_TRUE(project.relativePath(scratch.filePath("project/code")).isNull());
	// for messages: relative to the graphics folder, to the root, else whole
	EXPECT_EQ(project.displayPath(scratch.filePath("project/graphics/landscape/canopy.max")), QDir::toNativeSeparators("landscape/canopy.max"));
	EXPECT_EQ(project.displayPath(scratch.filePath("project/leveldesign/x.primitive")), QDir::toNativeSeparators("leveldesign/x.primitive"));
	EXPECT_EQ(project.displayPath(scratch.filePath("elsewhere/x.max")), QDir::toNativeSeparators(scratch.filePath("elsewhere/x.max")));
}

TEST(CUTMtledProject, theSamePath)
{
	// as normalisePath gives them; the case counts where the file system tells it apart
	EXPECT_TRUE(CProject::samePath("Q:/graphics/x.max", "Q:/graphics/stuff/../x.max"));
	EXPECT_TRUE(CProject::samePath("Q:/graphics/", "Q:/graphics"));
	EXPECT_FALSE(CProject::samePath("Q:/graphics/x.max", "Q:/graphics/y.max"));
	EXPECT_FALSE(CProject::samePath(QString(), QString()));
	EXPECT_FALSE(CProject::samePath("Q:/graphics/x.max", QString()));
#ifdef Q_OS_WIN
	EXPECT_TRUE(CProject::samePath("Q:/Graphics/X.max", "q:/graphics/x.MAX"));
	EXPECT_TRUE(CProject::samePath("Q:/graphics/x.max", "Q:\\graphics\\x.max"));
#else
	EXPECT_FALSE(CProject::samePath("/graphics/X.max", "/graphics/x.max"));
#endif
}

TEST(CUTMtledProject, thePathFunctionsAtTheTopOfADrive)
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
	EXPECT_FALSE(commandLine.UniqueProgramSources);
	// the programs of the OpenGL 3 driver compiled anew: with that driver named
	ASSERT_TRUE(parseCommandLine(QStringList() << "editor"
	                                           << "--driver=opengl3"
	                                           << "--unique-program-sources",
	    commandLine, error))
	    << error.toStdString();
	EXPECT_TRUE(commandLine.UniqueProgramSources);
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
	// one scene at a time
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "a.max"
	                                            << "b.max",
	    commandLine, error));
	EXPECT_TRUE(error.contains("one scene at a time")) << error.toStdString();
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--driver"
	                                            << "vulkan",
	    commandLine, error));
	EXPECT_TRUE(error.contains("vulkan"));
	// --ctrl-trusted is about the files of the project the command line states
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--ctrl-listen"
	                                            << "--ctrl-trusted",
	    commandLine, error));
	EXPECT_TRUE(error.contains("--root or --graphics")) << error.toStdString();
	// --unique-program-sources is the OpenGL 3 driver's: not with the driver of the settings, nor with another one
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--unique-program-sources",
	    commandLine, error));
	EXPECT_TRUE(error.contains("--driver opengl3")) << error.toStdString();
	EXPECT_FALSE(parseCommandLine(QStringList() << "editor"
	                                            << "--driver"
	                                            << "direct3d"
	                                            << "--unique-program-sources",
	    commandLine, error));
	EXPECT_TRUE(error.contains("--driver opengl3")) << error.toStdString();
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
