/**
 * \file ut_mtled_doc_workspace.test.cpp
 * \brief The reader of the build workspace (directories.py) and the texture folders of the Select
 * Texture dialog: hand-written edge cases, the real workspace of the test root (NEL_GRAPHICS_DIR's
 * project), the groups, the model's project, missing folders and the case of the disk.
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

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>

#include <gtest/gtest.h>

#include <iostream>

#include "doc/session.h"
#include "doc/workspace.h"

#include "doc_test_util.h"

using namespace NLMTLDOC;

namespace {

struct SParsed
{
	SWorkspaceProject Project;
	std::vector<SWorkspaceSkip> Skipped;
	bool Complete = false;
	QString Error;
};

SParsed parse(const char *text)
{
	SParsed parsed;
	parsed.Project.Name = "test/project";
	parsed.Project.File = "C:/workspace/test/project/directories.py";
	parsed.Complete = parseWorkspaceDirectories(QByteArray(text), parsed.Project, parsed.Skipped, parsed.Error);
	return parsed;
}

QStringList folders(const SParsed &parsed, TWorkspaceList list)
{
	QStringList result;
	for (const SWorkspaceEntry &entry : parsed.Project.Entries)
	{
		if (entry.List == list)
			result << entry.Folder;
	}
	return result;
}

QString skipsText(const std::vector<SWorkspaceSkip> &skipped)
{
	QStringList lines;
	for (const SWorkspaceSkip &skip : skipped)
		lines << QString("%1: %2: '%3': %4").arg(skip.Line).arg(skip.List, skip.Text, skip.Reason);
	return lines.join("\n");
}

void writeText(const QString &path, const QByteArray &text)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile file(path);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate)) << path.toStdString();
	file.write(text);
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The reader on written cases

TEST(CUTMtledDocWorkspace, literalsAssignedAndAppended)
{
	const SParsed p = parse("# a comment: MapSourceDirectories += [ \"commented/out\" ]\n"
	                        "MapSourceDirectories = [ ]\n"
	                        "MapSourceDirectories += [ \"stuff/a/_textures\" ]\n"
	                        "MapSourceDirectories += [ 'stuff/b', \"stuff/c\" ] # two in one bracket\n"
	                        "MapSourceDirectories += [\n"
	                        "\t\"stuff/d\", # a comment inside\n"
	                        "\t'stuff/e',\n"
	                        "]\n"
	                        "#MapSourceDirectories += [ \"stuff/off\" ]\n"
	                        "MapUncompressedSourceDirectories = [ \"stuff/u\\\\v\" ]\n"
	                        "WaterMapSourceDirectories = [ ]\n"
	                        "WaterMapSourceDirectories += [ \"landscape/water/meshes/desert/\" ]\n"
	                        "ShapeLookupDirectories += [ \"not/a/list/the/reader/takes\" ]\n"
	                        "ShapeSourceDirectories = [ \"stuff/a\" ] + [ \"stuff/b\" ]\n"
	                        "MapSourceDirectories += \\\n"
	                        "\t[ \"stuff/f\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" \"g\", \"stuff/\" + \"h\" ]\n"
	                        "MapSourceDirectories += [ r\"stuff\\i\", u'stuff/#j' ]\n");
	EXPECT_TRUE(p.Complete) << p.Error.toStdString();
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/a/_textures"
	                                                  << "stuff/b"
	                                                  << "stuff/c"
	                                                  << "stuff/d"
	                                                  << "stuff/e"
	                                                  << "stuff/f"
	                                                  << "stuff/g"
	                                                  << "stuff/h"
	                                                  << "stuff/i"
	                                                  << "stuff/#j");
	// a backslash is a separator, a final separator goes
	EXPECT_EQ(folders(p, WorkspaceMapUncompressed), QStringList() << "stuff/u/v");
	EXPECT_EQ(folders(p, WorkspaceWaterMap), QStringList() << "landscape/water/meshes/desert");
	EXPECT_EQ(folders(p, WorkspaceShape), QStringList() << "stuff/a"
	                                                    << "stuff/b");
	// the lines of the entries
	ASSERT_GE(p.Project.Entries.size(), 5u);
	EXPECT_EQ(p.Project.Entries[0].Line, 3);
	EXPECT_EQ(p.Project.Entries[1].Line, 4);
	EXPECT_EQ(p.Project.Entries[3].Line, 6);
	EXPECT_EQ(p.Project.Entries[4].Line, 7);
}

TEST(CUTMtledDocWorkspace, anAssignmentStartsTheListAgain)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/old\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/older\" ]\n"
	                        "MapSourceDirectories = [ \"stuff/new\" ]\n"
	                        "MapUncompressedSourceDirectories = [ \"stuff/kept\" ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/new");
	EXPECT_EQ(folders(p, WorkspaceMapUncompressed), QStringList() << "stuff/kept");
}

TEST(CUTMtledDocWorkspace, whatIsNotAPlainLiteralIsSkippedWithItsLine)
{
	const SParsed p = parse("ContinentName = \"fyros\"\n"
	                        "MapSourceDirectories = [ ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + ContinentName + \"/sky\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/kept\", \"stuff/\" + ContinentName ]\n"
	                        "MapSourceDirectories += OtherDirectories\n"
	                        "MapSourceDirectories += \"stuff/a/string\"\n"
	                        "MapSourceDirectories.append(\"stuff/appended\")\n"
	                        "for d in [ \"a\", \"b\" ]:\n"
	                        "\tMapSourceDirectories += [ \"stuff/\" + d ]\n"
	                        "\tMapSourceDirectories += [ \"stuff/in/loop\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/after/loop\" ]\n"
	                        "if ContinentName == \"fyros\": WaterMapSourceDirectories += [ \"stuff/w\" ]\n"
	                        "MapSourceDirectories += [ f\"stuff/{ContinentName}\" ]\n"
	                        "MapSourceDirectories += [ ]\n"
	                        "X = MapSourceDirectories = [ \"stuff/chained\" ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/kept"
	                                                  << "stuff/after/loop");
	EXPECT_TRUE(folders(p, WorkspaceWaterMap).isEmpty());
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 10u) << all.toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 3);
	EXPECT_EQ(p.Skipped[0].List, QString("MapSourceDirectories"));
	EXPECT_EQ(p.Skipped[0].Text, QString("\"stuff/\" + ContinentName + \"/sky\""));
	EXPECT_TRUE(p.Skipped[0].Reason.contains("ContinentName")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 4);
	EXPECT_EQ(p.Skipped[2].Line, 5);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("the list OtherDirectories")) << p.Skipped[2].Reason.toStdString();
	EXPECT_EQ(p.Skipped[3].Line, 6);
	EXPECT_TRUE(p.Skipped[3].Reason.contains("a string, not a list")) << p.Skipped[3].Reason.toStdString();
	EXPECT_EQ(p.Skipped[4].Line, 7);
	EXPECT_TRUE(p.Skipped[4].Reason.contains("not an assignment")) << p.Skipped[4].Reason.toStdString();
	EXPECT_EQ(p.Skipped[5].Line, 9);
	EXPECT_TRUE(p.Skipped[5].Reason.contains("inside a 'for' block")) << p.Skipped[5].Reason.toStdString();
	EXPECT_EQ(p.Skipped[6].Line, 10);
	EXPECT_TRUE(p.Skipped[6].Reason.contains("inside a 'for' block"));
	EXPECT_EQ(p.Skipped[7].Line, 12);
	EXPECT_EQ(p.Skipped[7].List, QString("WaterMapSourceDirectories"));
	EXPECT_TRUE(p.Skipped[7].Reason.contains("inside a 'if' block")) << p.Skipped[7].Reason.toStdString();
	EXPECT_EQ(p.Skipped[8].Line, 13);
	EXPECT_TRUE(p.Skipped[8].Reason.contains("formatted")) << p.Skipped[8].Reason.toStdString();
	EXPECT_EQ(p.Skipped[9].Line, 15);
	EXPECT_TRUE(p.Skipped[9].Reason.contains("not of the form")) << p.Skipped[9].Reason.toStdString();
	for (const SWorkspaceSkip &skip : p.Skipped)
		EXPECT_EQ(skip.Project, QString("test/project"));
}

TEST(CUTMtledDocWorkspace, aPanoplyGivesItsFolderOfTextures)
{
	const SParsed p = parse("MapPanoplySourceDirectories = [ ]\n"
	                        "MapPanoplySourceDirectories += [ [ \"panoply_common.cfg\" ] + [ \"panoply_matis.cfg\" ] + [ \"stuff/matis/agents/_textures/actors\" ] + [ "
	                        "\"stuff/matis/agents/_textures/actors/mask\" ] ]\n"
	                        "MapPanoplySourceDirectories += [ [ \"a.cfg\", \"b.cfg\", \"stuff/one/list\", \"stuff/one/list/mask\" ] ]\n"
	                        "MapPanoplySourceDirectories += [ [ \"a.cfg\" ] + [ \"b.cfg\" ] ]\n"
	                        "MapPanoplySourceDirectories += [ \"stuff/a/string\" ]\n"
	                        "MapPanoplySourceDirectories += [ [ \"a.cfg\" ] + [ \"b.cfg\" ] + [ \"stuff/\" + Race ] + [ \"m\" ] ]\n");
	EXPECT_EQ(folders(p, WorkspaceMapPanoply), QStringList() << "stuff/matis/agents/_textures/actors"
	                                                         << "stuff/one/list");
	ASSERT_EQ(p.Skipped.size(), 3u) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 4);
	EXPECT_TRUE(p.Skipped[0].Reason.contains("fewer entries")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 5);
	EXPECT_EQ(p.Skipped[2].Line, 6);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("Race")) << p.Skipped[2].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, aListAssignedWithItselfKeepsWhatItHeld)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/a\" ]\n"
	                        "MapSourceDirectories = MapSourceDirectories + [ \"stuff/b\" ]\n"
	                        "MapSourceDirectories = [ \"stuff/c\" ] + MapSourceDirectories\n");
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/a"
	                                                  << "stuff/b"
	                                                  << "stuff/c");
}

TEST(CUTMtledDocWorkspace, deletionsAndCallsAreListedReadsAreNot)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/a\", \"stuff/b\" ]\n"
	                        "del MapSourceDirectories[0]\n"
	                        "addDirectories(MapSourceDirectories, \"stuff/c\")\n"
	                        "Lookup = MapSourceDirectories + [ \"other\" ]\n"
	                        "Count = len(Other)\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/a"
	                                                  << "stuff/b");
	ASSERT_EQ(p.Skipped.size(), 2u) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 2);
	EXPECT_TRUE(p.Skipped[0].Reason.contains("deletion")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 3);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("passed to a function")) << p.Skipped[1].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, aBracketThatDoesNotCloseStopsTheReader)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/before\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/open\"\n"
	                        "WaterMapSourceDirectories = [ \"stuff/after\" ]\n");
	EXPECT_FALSE(p.Complete);
	EXPECT_TRUE(p.Error.contains("line 2")) << p.Error.toStdString();
	EXPECT_TRUE(p.Error.contains("bracket")) << p.Error.toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/before");
	EXPECT_TRUE(folders(p, WorkspaceWaterMap).isEmpty());
}

TEST(CUTMtledDocWorkspace, aStringThatDoesNotEndStopsTheReader)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/before\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/never\n"
	                        "MapSourceDirectories += [ \"stuff/after\" ]\n");
	EXPECT_FALSE(p.Complete);
	EXPECT_TRUE(p.Error.contains("line 2")) << p.Error.toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/before");
}

TEST(CUTMtledDocWorkspace, triplesAndCarriageReturns)
{
	const SParsed p = parse("MapSourceDirectories = [ ]\r\n"
	                        "MapSourceDirectories += [ \"\"\"stuff/triple\"\"\" ]\r\n"
	                        "Doc = '''a text\r\nMapSourceDirectories += [ \"inside/a/string\" ]\r\n'''\r\n"
	                        "MapSourceDirectories += [ 'stuff/last' ]\r\n");
	EXPECT_TRUE(p.Complete) << p.Error.toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/triple"
	                                                  << "stuff/last");
	// a backslash at the end of a line in a string goes on with the next line, \r\n as \n
	const SParsed continued = parse("MapSourceDirectories = [ \"stuff/\\\r\ngone/on\" ]\r\nMapUncompressedSourceDirectories = [ 'stuff/u' ]\r\n");
	EXPECT_TRUE(continued.Complete) << continued.Error.toStdString();
	EXPECT_EQ(folders(continued, WorkspaceMap), QStringList() << "stuff/gone/on");
	ASSERT_EQ(continued.Project.Entries.size(), 2u);
	EXPECT_EQ(continued.Project.Entries[1].Line, 3);
	ASSERT_EQ(p.Project.Entries.size(), 2u);
	EXPECT_EQ(p.Project.Entries[1].Line, 6);
}

// ---------------------------------------------------------------------------------------------
// The texture folders of the dialog, on a scratch project

TEST(CUTMtledDocWorkspace, foldersGroupedByProjectWithTheModelsFirst)
{
	MTLEDTEST::CScratchProject project("workspace_groups");
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(graphics + "/stuff/Alpha/Textures");
	QDir().mkpath(graphics + "/stuff/Alpha/Shapes");
	QDir().mkpath(graphics + "/stuff/beta/maps");
	QDir().mkpath(graphics + "/shared/maps");
	QDir().mkpath(graphics + "/cfg_only");
	writeText(root + "/leveldesign/workspace/common/alpha/directories.py",
	    "ShapeSourceDirectories = [ \"stuff/alpha/shapes\" ]\n"
	    "MapSourceDirectories = [ \"STUFF/alpha/textures\", \"shared/maps\" ]\n"
	    "WaterMapSourceDirectories = [ \"stuff/alpha/textures\" ]\n");
	writeText(root + "/leveldesign/workspace/common/beta/directories.py",
	    "MapSourceDirectories = [ \"stuff/beta/maps\", \"shared/maps\", \"stuff/beta/gone\" ]\n"
	    "MapUncompressedSourceDirectories = [ \"stuff/\" + Name ]\n");
	writeText(root + "/leveldesign/workspace/common/nothing/directories.py", "ShapeSourceDirectories = [ \"stuff/beta/maps\" ]\n");

	CWorkspaceFolders folders;
	folders.setProject(root, graphics, QStringList() << graphics + "/shared/maps" << graphics + "/cfg_only");
	const SWorkspace &workspace = folders.workspace();
	ASSERT_TRUE(workspace.Exists);
	ASSERT_EQ(workspace.Projects.size(), 3u);
	EXPECT_EQ(workspace.Projects[0].Name, QString("common/alpha"));

	// without a model: the projects by name, then the folder of nel.cfg no project names
	{
		const STextureFolderList list = folders.list(QString());
		ASSERT_EQ(list.Entries.size(), 6u);
		EXPECT_EQ(list.Entries[0].Group, QString("common/alpha"));
		// the case of the disk, both kinds on one entry
		EXPECT_EQ(list.Entries[0].Display, QString("stuff/Alpha/Textures/"));
		EXPECT_EQ(list.Entries[0].Absolute, graphics + "/stuff/Alpha/Textures");
		EXPECT_EQ(list.Entries[0].Marks, QStringList() << "map"
		                                               << "water");
		EXPECT_EQ(list.Entries[0].Sources.size(), 2);
		EXPECT_FALSE(list.Entries[0].ModelProject);
		EXPECT_EQ(list.Entries[1].Display, QString("shared/maps/"));
		EXPECT_EQ(list.Entries[2].Group, QString("common/beta"));
		EXPECT_EQ(list.Entries[2].Display, QString("stuff/beta/maps/"));
		// a folder two projects name is under each
		EXPECT_EQ(list.Entries[3].Group, QString("common/beta"));
		EXPECT_EQ(list.Entries[3].Display, QString("shared/maps/"));
		// a folder that does not exist, with the reason
		EXPECT_EQ(list.Entries[4].Display, QString("stuff/beta/gone/"));
		EXPECT_TRUE(list.Entries[4].Missing);
		EXPECT_TRUE(list.Entries[4].Reason.contains("not found")) << list.Entries[4].Reason.toStdString();
		EXPECT_EQ(list.Entries[5].Group, QString::fromLatin1(TextureSearchPathsGroup));
		EXPECT_EQ(list.Entries[5].Display, QString("cfg_only/"));
		// a project without texture folders has no group; the entry not understood is said
		EXPECT_EQ(list.Details.size(), 1);
		EXPECT_TRUE(list.Details[0].startsWith("common/beta/directories.py:2: MapUncompressedSourceDirectories")) << list.Details[0].toStdString();
		ASSERT_EQ(list.Messages.size(), 1);
		EXPECT_TRUE(list.Messages[0].contains("1 entry of the build workspace was not understood")) << list.Messages[0].toStdString();
	}
	// a model of alpha's shapes: alpha first and marked, the folder of the model last
	{
		const STextureFolderList list = folders.list(graphics + "/stuff/Alpha/Shapes/house.max");
		ASSERT_EQ(list.Entries.size(), 7u);
		EXPECT_EQ(list.Entries[0].Group, QString("common/alpha"));
		EXPECT_TRUE(list.Entries[0].ModelProject);
		EXPECT_FALSE(list.Entries[2].ModelProject);
		EXPECT_TRUE(list.Entries[6].ModelFolder);
		EXPECT_EQ(list.Entries[6].Display, QString("stuff/Alpha/Shapes/"));
		EXPECT_EQ(list.Entries[6].Marks, QStringList() << "folder of the model");
	}
	// a model of a folder the projects list for nothing: as without one, and its folder
	{
		const STextureFolderList list = folders.list(graphics + "/stuff/beta/maps/thing.max");
		EXPECT_EQ(list.Entries[0].Group, QString("common/alpha"));
		EXPECT_FALSE(list.Entries[0].ModelProject);
		// the folder of the model is a texture folder already: no entry of its own
		EXPECT_EQ(list.Entries.size(), 6u);
	}
}

TEST(CUTMtledDocWorkspace, withoutAWorkspaceTheSearchPathsAndOneMessage)
{
	MTLEDTEST::CScratchProject project("workspace_none");
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(graphics + "/textures");
	CWorkspaceFolders folders;
	folders.setProject(root, graphics, QStringList() << graphics + "/textures");
	const STextureFolderList list = folders.list(graphics + "/props/crate.obj");
	ASSERT_EQ(list.Messages.size(), 1);
	EXPECT_TRUE(list.Messages[0].contains(QDir::toNativeSeparators(root + "/leveldesign/workspace"))) << list.Messages[0].toStdString();
	EXPECT_TRUE(list.Messages[0].contains("does not exist")) << list.Messages[0].toStdString();
	ASSERT_EQ(list.Entries.size(), 2u);
	// as the dialog listed them before: no group
	EXPECT_TRUE(list.Entries[0].Group.isEmpty());
	EXPECT_EQ(list.Entries[0].Display, QString("textures/"));
	EXPECT_TRUE(list.Entries[1].ModelFolder);

	// a graphics folder without a project root
	CWorkspaceFolders bare;
	bare.setProject(QString(), graphics, QStringList() << graphics + "/textures");
	const STextureFolderList none = bare.list(QString());
	ASSERT_EQ(none.Messages.size(), 1);
	EXPECT_TRUE(none.Messages[0].contains("--graphics")) << none.Messages[0].toStdString();
	ASSERT_EQ(none.Entries.size(), 1u);

	// a workspace that appears is read at a reload
	writeText(root + "/leveldesign/workspace/p/directories.py", "MapSourceDirectories = [ \"textures\" ]\n");
	EXPECT_EQ(folders.list(QString()).Messages.size(), 1);
	folders.reload();
	const STextureFolderList again = folders.list(QString());
	EXPECT_TRUE(again.Messages.isEmpty()) << again.Messages.join("\n").toStdString();
	ASSERT_EQ(again.Entries.size(), 1u);
	EXPECT_EQ(again.Entries[0].Group, QString("p"));
}

TEST(CUTMtledDocWorkspace, aGraphicsFolderWithOtherLettersThanAscii)
{
	MTLEDTEST::CScratchProject project("workspace_letters");
	const QString root = QString::fromStdString(project.root());
	// a folder name with accented letters (U+00E1, U+00E9, U+00E0)
	const QString graphics = root + QString("/gr") + QChar(0xe1) + QString("ficos d") + QChar(0xe9) + QString("j") + QChar(0xe0);
	QDir().mkpath(graphics + "/stuff/Maps");
	writeText(root + "/leveldesign/workspace/p/directories.py", "MapSourceDirectories = [ \"stuff/maps\" ]\n");
	CWorkspaceFolders folders;
	folders.setProject(root, graphics, QStringList());
	const STextureFolderList list = folders.list(QString());
	ASSERT_EQ(list.Entries.size(), 1u);
	EXPECT_FALSE(list.Entries[0].Missing) << list.Entries[0].Reason.toStdString();
	EXPECT_EQ(list.Entries[0].Display, QString("stuff/Maps/"));
	EXPECT_EQ(list.Entries[0].Absolute, graphics + "/stuff/Maps");
}

TEST(CUTMtledDocWorkspace, theSessionReadsTheWorkspaceOfItsRoot)
{
	MTLEDTEST::CScratchProject project("workspace_session");
	const QString root = QString::fromStdString(project.root());
	writeText(root + "/leveldesign/workspace/common/x/directories.py", "MapSourceDirectories = [ \"textures\" ]\n");
	QDir().mkpath(QString::fromStdString(project.graphics()) + "/textures");
	NLMTLDOC::CSession session;
	ASSERT_TRUE(project.initSession(session));
	const STextureFolderList list = session.textureFolderList(QString());
	ASSERT_EQ(list.Entries.size(), 1u);
	EXPECT_EQ(list.Entries[0].Group, QString("common/x"));
	EXPECT_FALSE(list.Entries[0].Missing);
}

// ---------------------------------------------------------------------------------------------
// The workspace of the test root

TEST(CUTMtledDocWorkspace, theRealWorkspace)
{
	const std::string graphicsDir = MTLEDTEST::graphicsDir();
	if (graphicsDir.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const QString graphics = QDir::cleanPath(QString::fromStdString(graphicsDir));
	const QString root = QFileInfo(graphics).absolutePath();
	const QString folder = workspaceFolderOfRoot(root);
	if (!QFileInfo(folder).isDir())
		GTEST_SKIP() << "the project of NEL_GRAPHICS_DIR has no build workspace: " << folder.toStdString();

	const SWorkspace workspace = readWorkspace(folder);
	std::cout << "workspace " << folder.toStdString() << ": " << workspace.Projects.size() << " projects, read in " << workspace.ReadMs << " ms" << std::endl;
	for (int i = 0; i < WorkspaceListCount; ++i)
	{
		const std::map<QString, int> skipped = workspace.skippedPerList();
		const std::map<QString, int>::const_iterator s = skipped.find(QString::fromLatin1(workspaceListName((TWorkspaceList)i)));
		std::cout << "  " << workspaceListName((TWorkspaceList)i) << ": " << workspace.count((TWorkspaceList)i) << " taken, "
		          << (s == skipped.end() ? 0 : s->second) << " skipped" << std::endl;
	}
	for (const SWorkspaceSkip &skip : workspace.Skipped)
		std::cout << "  skipped " << skip.Project.toStdString() << ":" << skip.Line << " " << skip.List.toStdString() << ": " << skip.Text.toStdString() << ": "
		          << skip.Reason.toStdString() << std::endl;
	EXPECT_TRUE(workspace.Errors.isEmpty()) << workspace.Errors.join("\n").toStdString();

	// the copy of the workspace in the test root, counted with Python's own parser: the literals of each list,
	// and the entries that are not (concatenations with the names of the file, one assignment in a loop)
	EXPECT_EQ(workspace.Projects.size(), 48u);
	EXPECT_EQ(workspace.count(WorkspaceMap), 22);
	EXPECT_EQ(workspace.count(WorkspaceMapUncompressed), 9);
	EXPECT_EQ(workspace.count(WorkspaceMapPanoply), 5);
	EXPECT_EQ(workspace.count(WorkspaceWaterMap), 0);
	EXPECT_EQ(workspace.count(WorkspaceShape), 147);
	EXPECT_EQ(workspace.count(WorkspaceVeget), 0);
	EXPECT_EQ(workspace.count(WorkspaceIgOther), 4);
	EXPECT_EQ(workspace.count(WorkspaceIgLand), 0);
	EXPECT_EQ(workspace.count(WorkspaceClod), 1);
	const std::map<QString, int> skipped = workspace.skippedPerList();
	EXPECT_EQ(workspace.Skipped.size(), 119u);
	EXPECT_EQ(skipped.at("MapSourceDirectories"), 39);
	EXPECT_EQ(skipped.at("WaterMapSourceDirectories"), 23);
	EXPECT_EQ(skipped.at("ShapeSourceDirectories"), 30);
	EXPECT_EQ(skipped.at("VegetSourceDirectories"), 4);
	EXPECT_EQ(skipped.at("IgOtherSourceDirectories"), 22);
	EXPECT_EQ(skipped.at("ClodSourceDirectories"), 1);
	for (const SWorkspaceSkip &skip : workspace.Skipped)
	{
		EXPECT_GT(skip.Line, 0);
		EXPECT_FALSE(skip.Reason.isEmpty());
		EXPECT_FALSE(skip.Text.isEmpty());
	}

	// the folders of the dialog, in the case of the disk, and the time it takes
	CWorkspaceFolders folders;
	folders.setProject(root, graphics, QStringList());
	QElapsedTimer timer;
	timer.start();
	const STextureFolderList list = folders.list(graphics + "/stuff/generique/decors/constructions/gen_bt_atelier.max");
	const qint64 first = timer.elapsed();
	timer.restart();
	folders.list(graphics + "/stuff/generique/decors/constructions/gen_bt_atelier.max");
	const qint64 again = timer.elapsed();
	int missing = 0;
	QStringList groups;
	for (const STextureFolderEntry &entry : list.Entries)
	{
		missing += entry.Missing ? 1 : 0;
		if (!groups.contains(entry.Group))
			groups << entry.Group;
		if (entry.Missing)
			std::cout << "  missing " << entry.Group.toStdString() << ": " << entry.Display.toStdString() << ": " << entry.Reason.toStdString() << std::endl;
	}
	std::cout << "folders: " << list.Entries.size() << " in " << groups.size() << " groups, " << missing << " missing; the first list took " << first << " ms (the reading "
	          << folders.workspace().ReadMs << " ms), the next " << again << " ms" << std::endl;
	// the construction project exports the folder of the workshop: it comes first
	ASSERT_FALSE(list.Entries.empty());
	EXPECT_EQ(list.Entries.front().Group, QString("common/construction"));
	EXPECT_TRUE(list.Entries.front().ModelProject);
	EXPECT_EQ(list.Entries.front().Display.toLower(), QString("stuff/generique/decors/_textures/batiments/"));
	EXPECT_FALSE(list.Entries.front().Missing) << list.Entries.front().Reason.toStdString();
	EXPECT_EQ(list.Details.size(), 119);
}
