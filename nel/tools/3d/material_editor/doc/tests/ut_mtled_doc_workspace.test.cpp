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

SParsed parseBytes(const QByteArray &text)
{
	SParsed parsed;
	parsed.Project.Name = "test/project";
	parsed.Project.File = "C:/workspace/test/project/directories.py";
	parsed.Complete = parseWorkspaceDirectories(text, parsed.Project, parsed.Skipped, parsed.Error);
	return parsed;
}

SParsed parse(const char *text)
{
	return parseBytes(QByteArray(text));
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

namespace {

/// A list literal of count folders named prefix0, prefix1, ...
QByteArray folderList(const char *prefix, int count)
{
	QByteArray text = "[ ";
	for (int i = 0; i < count; ++i)
		text += "\"" + QByteArray(prefix) + QByteArray::number(i) + "\", ";
	return text + "]";
}

} // namespace

TEST(CUTMtledDocWorkspace, hostileFilesStayWithinTheBounds)
{
	// a string doubled line after line: past WorkspaceStringChars the name is unknown, with the reason
	{
		QByteArray text = "S = \"0123456789abcdef\"\n";
		for (int i = 0; i < 30; ++i)
			text += "S = S + S\n";
		text += "MapSourceDirectories = [ S ]\n";
		const SParsed p = parseBytes(text);
		EXPECT_TRUE(folders(p, WorkspaceMap).isEmpty());
		EXPECT_TRUE(skipsText(p.Skipped).contains("longer than 4096 characters")) << skipsText(p.Skipped).toStdString();
	}
	// a list doubled: it keeps its first WorkspaceListEntries entries, the rest said
	{
		QByteArray text = "MapSourceDirectories = [ \"a\", \"b\", \"c\", \"d\" ]\n";
		for (int i = 0; i < 40; ++i)
			text += "MapSourceDirectories = MapSourceDirectories + MapSourceDirectories\n";
		const SParsed p = parseBytes(text);
		EXPECT_EQ(folders(p, WorkspaceMap).size(), WorkspaceListEntries);
		EXPECT_TRUE(skipsText(p.Skipped).contains("more than 2000 entries")) << skipsText(p.Skipped).left(500).toStdString();
		// another name doubled the same way becomes unknown
		QByteArray other = "L = [ \"a\", \"b\" ]\n";
		for (int i = 0; i < 40; ++i)
			other += "L = L + L + [ ]\n";
		other += "MapSourceDirectories = [ ]\nfor x in L: MapSourceDirectories += [ x ]\n";
		const SParsed q = parseBytes(other);
		EXPECT_TRUE(folders(q, WorkspaceMap).isEmpty());
		EXPECT_TRUE(skipsText(q.Skipped).contains("more than 2000 entries")) << skipsText(q.Skipped).left(500).toStdString();
	}
	// the entries of a file in all: past WorkspaceFileEntries the rest is said, not taken
	{
		QByteArray text;
		for (const char *list : { "MapSourceDirectories", "MapUncompressedSourceDirectories", "ShapeSourceDirectories" })
			text += QByteArray(list) + " = " + folderList("f", 1900) + "\n";
		const SParsed p = parseBytes(text);
		EXPECT_EQ((int)p.Project.Entries.size(), WorkspaceFileEntries);
		EXPECT_TRUE(skipsText(p.Skipped).contains("more than 5000 entries in all")) << skipsText(p.Skipped).left(500).toStdString();
	}
	// the passes of the loops: a loop over more than WorkspaceLoopPasses entries, and more than WorkspaceFilePasses
	// passes in all, are not followed
	{
		QByteArray text = "Long = " + folderList("l", 1900) + " + " + folderList("m", 200) + "\n";
		text += "L = " + folderList("p", 1900) + "\n";
		for (int i = 0; i < 6; ++i)
			text += "M" + QByteArray::number(i) + " = [ ]\nfor x in L: M" + QByteArray::number(i) + " += [ x ]\n";
		text += "MapSourceDirectories = [ ]\nfor x in L: MapSourceDirectories += [ x ]\n";
		text += "ShapeSourceDirectories = [ ]\nfor x in Long: ShapeSourceDirectories += [ x ]\n";
		const SParsed p = parseBytes(text);
		const QString skips = skipsText(p.Skipped);
		EXPECT_TRUE(skips.contains("more than 10000 passes in all")) << skips.left(500).toStdString();
		EXPECT_TRUE(folders(p, WorkspaceMap).isEmpty());
		EXPECT_TRUE(skips.contains("more than 2000 entries") || skips.contains("passes, more than 2000")) << skips.left(500).toStdString();
		EXPECT_TRUE(folders(p, WorkspaceShape).isEmpty());
	}
	// a file larger than WorkspaceFileBytes: not read
	{
		QByteArray text = "MapSourceDirectories = [ \"a\" ]\n# ";
		text += QByteArray((int)WorkspaceFileBytes, 'x');
		const SParsed p = parseBytes(text);
		EXPECT_FALSE(p.Complete);
		EXPECT_TRUE(p.Error.contains("larger than")) << p.Error.toStdString();
		EXPECT_TRUE(p.Project.Entries.empty());
	}
}

TEST(CUTMtledDocWorkspace, aWorkspaceKeepsItsBounds)
{
	// a file too large is said as a skip and not read; the entries of the workspace in all are bounded
	MTLEDTEST::CScratchProject project("workspace_bounds");
	const QString folder = QString::fromStdString(project.root()) + "/workspace";
	writeText(folder + "/big/directories.py", "MapSourceDirectories = [ \"a\" ]\n# " + QByteArray((int)WorkspaceFileBytes, 'x'));
	const QByteArray many = "MapSourceDirectories = " + folderList("w", 1900) + "\nShapeSourceDirectories = " + folderList("s", 1900) + "\n";
	for (int i = 0; i < 14; ++i)
		writeText(folder + QString("/p%1/directories.py").arg(i, 2, 10, QChar('0')), many);
	const SWorkspace workspace = readWorkspace(folder);
	int entries = 0;
	for (const SWorkspaceProject &one : workspace.Projects)
		entries += (int)one.Entries.size();
	EXPECT_EQ(entries, WorkspaceEntries);
	const QString skips = skipsText(workspace.Skipped);
	EXPECT_TRUE(skips.contains("larger than")) << skips.left(500).toStdString();
	EXPECT_TRUE(skips.contains("the workspace holds more than 50000 entries")) << skips.left(500).toStdString();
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

TEST(CUTMtledDocWorkspace, whatIsNotUnderstoodIsSkippedWithItsLineAndReason)
{
	const SParsed p = parse("ContinentName = \"fyros\"\n"
	                        "MapSourceDirectories = [ ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + ContinentName + \"/sky\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/kept\", \"stuff/\" + EcosystemName ]\n"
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
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/fyros/sky"
	                                                  << "stuff/kept"
	                                                  << "stuff/after/loop");
	EXPECT_TRUE(folders(p, WorkspaceWaterMap).isEmpty());
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 9u) << all.toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 4);
	EXPECT_EQ(p.Skipped[0].List, QString("MapSourceDirectories"));
	EXPECT_EQ(p.Skipped[0].Text, QString("\"stuff/\" + EcosystemName"));
	EXPECT_TRUE(p.Skipped[0].Reason.contains("EcosystemName is unknown: this file does not assign it before line 4")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 5);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("the list OtherDirectories")) << p.Skipped[1].Reason.toStdString();
	EXPECT_EQ(p.Skipped[2].Line, 6);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("a string, not a list")) << p.Skipped[2].Reason.toStdString();
	EXPECT_EQ(p.Skipped[3].Line, 7);
	EXPECT_TRUE(p.Skipped[3].Reason.contains("not an assignment")) << p.Skipped[3].Reason.toStdString();
	// a loop over a list written in place is not the loop the reader follows
	EXPECT_EQ(p.Skipped[4].Line, 9);
	EXPECT_TRUE(p.Skipped[4].Reason.contains("inside the 'for' loop of line 8, which the editor does not follow: it is not of the form")) << p.Skipped[4].Reason.toStdString();
	EXPECT_EQ(p.Skipped[5].Line, 10);
	EXPECT_EQ(p.Skipped[6].Line, 12);
	EXPECT_EQ(p.Skipped[6].List, QString("WaterMapSourceDirectories"));
	EXPECT_TRUE(p.Skipped[6].Reason.contains("inside the 'if' block of line 12")) << p.Skipped[6].Reason.toStdString();
	EXPECT_EQ(p.Skipped[7].Line, 13);
	EXPECT_TRUE(p.Skipped[7].Reason.contains("formatted")) << p.Skipped[7].Reason.toStdString();
	// a change of the list the reader does not follow is said, and the entries taken before it stay listed: Python
	// would give [ "stuff/chained" ], the reader cannot tell
	EXPECT_EQ(p.Skipped[8].Line, 15);
	EXPECT_TRUE(p.Skipped[8].Reason.contains("one of several targets")) << p.Skipped[8].Reason.toStdString();
	for (const SWorkspaceSkip &skip : p.Skipped)
		EXPECT_EQ(skip.Project, QString("test/project"));
}

TEST(CUTMtledDocWorkspace, namesHaveTheValueOfTheirLastAssignmentAbove)
{
	const SParsed p = parse("EcosystemName = \"desert\"\n"
	                        "EcosystemPath = \"ecosystems/\" + EcosystemName\n"
	                        "ContinentName = \"fyros\"\n"
	                        "ContinentPath = \"continents/\" + ContinentName\n"
	                        "CommonName = ContinentName\n"
	                        "CommonPath = ContinentPath\n"
	                        "AliasOfAlias = CommonName\n"
	                        "ShapeSourceDirectories = [ \"stuff/\" + CommonName + \"/decors/constructions\" ]\n"
	                        "MapSourceDirectories = [ \"stuff/\" + ContinentName ]\n"
	                        "ContinentName = \"matis\"\n"
	                        "MapSourceDirectories += [ \"stuff/\" + ContinentName, \"stuff/\" + AliasOfAlias + \"/alias\" ]\n"
	                        "MapSourceDirectories += [ CommonPath + \"/\" + EcosystemPath ]\n"
	                        "WaterMapSourceDirectories = [ \"landscape/water/meshes/\" + EcosystemName ]\n");
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	// the reassigned name changes the lines below it only; an alias keeps the value it took
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/fyros"
	                                                  << "stuff/matis"
	                                                  << "stuff/fyros/alias"
	                                                  << "continents/fyros/ecosystems/desert");
	EXPECT_EQ(folders(p, WorkspaceShape), QStringList() << "stuff/fyros/decors/constructions");
	EXPECT_EQ(folders(p, WorkspaceWaterMap), QStringList() << "landscape/water/meshes/desert");
}

TEST(CUTMtledDocWorkspace, nestedConcatenationsAndParentheses)
{
	const SParsed p = parse("DatabaseRootName = \"desert\"\n"
	                        "DatabaseRootPath = \"stuff/\" + DatabaseRootName\n"
	                        "Decors = DatabaseRootPath + \"/decors\"\n"
	                        "MapSourceDirectories = [ Decors + \"/_textures\" ]\n"
	                        "MapSourceDirectories += [ (\"stuff/\" + (DatabaseRootName + \"/decors\")) + \"/_textures/vegetations\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" \"implicit\" + \"/\" + DatabaseRootName ]\n"
	                        "MapSourceDirectories += [ (DatabaseRootPath) ]\n");
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/desert/decors/_textures"
	                                                  << "stuff/desert/decors/_textures/vegetations"
	                                                  << "stuff/implicit/desert"
	                                                  << "stuff/desert");
}

TEST(CUTMtledDocWorkspace, unknownNamesAndConstructsSayWhatTheyAre)
{
	const SParsed p = parse("from buildsite import *\n"
	                        "import os\n"
	                        "MapSourceDirectories = [ ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + ContinentName ]\n"
	                        "Root = os.path.join(\"stuff\", \"x\")\n"
	                        "MapSourceDirectories += [ Root + \"/maps\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/%s\" % Name ]\n"
	                        "Name = \"fyros\"\n"
	                        "MapSourceDirectories += [ \"stuff/{}\".format(Name) ]\n"
	                        "MapSourceDirectories += [ Name[1:] ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + Later ]\n"
	                        "Later = \"late\"\n"
	                        "Count = 3\n"
	                        "MapSourceDirectories += [ \"stuff/\" + Count ]\n"
	                        "Shapes = [ \"stuff/a\" ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + Shapes ]\n"
	                        "MapSourceDirectories += [ \"stuff/\" + Name ]\n"
	                        "from buildsite_local import (DatabaseRoot, Other as Renamed)\n"
	                        "MapSourceDirectories += [ DatabaseRoot + \"/maps\", Renamed ]\n"
	                        "Annotated: str = \"stuff/annotated\"\n"
	                        "MapSourceDirectories += [ Annotated ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/fyros");
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 11u) << all.toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 4);
	EXPECT_TRUE(p.Skipped[0].Reason.contains("ContinentName is unknown")) << p.Skipped[0].Reason.toStdString();
	EXPECT_TRUE(p.Skipped[0].Reason.contains("from buildsite import *")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 6);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("Root is not understood")) << p.Skipped[1].Reason.toStdString();
	EXPECT_TRUE(p.Skipped[1].Reason.contains("line 5")) << p.Skipped[1].Reason.toStdString();
	EXPECT_EQ(p.Skipped[2].Line, 7);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("the % operator")) << p.Skipped[2].Reason.toStdString();
	EXPECT_EQ(p.Skipped[3].Line, 9);
	EXPECT_TRUE(p.Skipped[3].Reason.contains(".format")) << p.Skipped[3].Reason.toStdString();
	EXPECT_EQ(p.Skipped[4].Line, 10);
	EXPECT_TRUE(p.Skipped[4].Reason.contains("subscript or a slice")) << p.Skipped[4].Reason.toStdString();
	// a name assigned below the line is not known there
	EXPECT_EQ(p.Skipped[5].Line, 11);
	EXPECT_TRUE(p.Skipped[5].Reason.contains("Later is unknown: this file does not assign it before line 11")) << p.Skipped[5].Reason.toStdString();
	EXPECT_EQ(p.Skipped[6].Line, 14);
	EXPECT_TRUE(p.Skipped[6].Reason.contains("Count is not understood: the number 3")) << p.Skipped[6].Reason.toStdString();
	EXPECT_EQ(p.Skipped[7].Line, 16);
	EXPECT_TRUE(p.Skipped[7].Reason.contains("Shapes is a list")) << p.Skipped[7].Reason.toStdString();
	// names imported by their name
	EXPECT_EQ(p.Skipped[8].Line, 19);
	EXPECT_TRUE(p.Skipped[8].Reason.contains("DatabaseRoot is not understood: it is imported from buildsite_local")) << p.Skipped[8].Reason.toStdString();
	EXPECT_EQ(p.Skipped[9].Line, 19);
	EXPECT_TRUE(p.Skipped[9].Reason.contains("Renamed is not understood: it is imported from buildsite_local")) << p.Skipped[9].Reason.toStdString();
	// an annotated assignment is not followed: the name holds what the reader cannot know
	EXPECT_EQ(p.Skipped[10].Line, 21);
	EXPECT_TRUE(p.Skipped[10].Reason.contains("Annotated is not understood")) << p.Skipped[10].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, theLoopThatCopiesAList)
{
	const SParsed p = parse("ShapeSourceDirectories = [ ]\n"
	                        "ShapeSourceDirectories += [ \"stuff/zorai/decors/constructions/salle\" ]\n"
	                        "ShapeSourceDirectories += [ \"stuff/zorai/decors/constructions/hall\" ]\n"
	                        "IgOtherSourceDirectories = [ ]\n"
	                        "for dir in ShapeSourceDirectories:\n"
	                        "\tIgOtherSourceDirectories += [ dir ]\n"
	                        "RBankCmbSourceDirectories = [ ]\n"
	                        "for dir in ShapeSourceDirectories:\n"
	                        "\tRBankCmbSourceDirectories += [ dir ]\n"
	                        "MapSourceDirectories = [ ]\n"
	                        "for d in ShapeSourceDirectories: MapSourceDirectories += [ d + \"/_textures\", \"stuff/common\" ]\n"
	                        "WaterMapSourceDirectories = [ dir + \"/water\" ]\n");
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(folders(p, WorkspaceIgOther), QStringList() << "stuff/zorai/decors/constructions/salle"
	                                                      << "stuff/zorai/decors/constructions/hall");
	// the copies are written by the body of the loop
	for (const SWorkspaceEntry &entry : p.Project.Entries)
	{
		if (entry.List == WorkspaceIgOther)
			EXPECT_EQ(entry.Line, 6);
	}
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/zorai/decors/constructions/salle/_textures"
	                                                  << "stuff/common"
	                                                  << "stuff/zorai/decors/constructions/hall/_textures"
	                                                  << "stuff/common");
	// after the loop, its variable holds the last entry
	EXPECT_EQ(folders(p, WorkspaceWaterMap), QStringList() << "stuff/zorai/decors/constructions/hall/water");
}

TEST(CUTMtledDocWorkspace, aLoopTheReaderDoesNotFollowIsSaid)
{
	const SParsed p = parse("ShapeSourceDirectories = [ \"stuff/a\", \"stuff/\" + Unknown ]\n"
	                        "IgOtherSourceDirectories = [ ]\n"
	                        "for dir in ShapeSourceDirectories:\n"
	                        "\tIgOtherSourceDirectories += [ dir ]\n"
	                        "VegetSourceDirectories = [ ]\n"
	                        "for dir in ShapeSourceDirectories:\n"
	                        "\tif dir.startswith(\"stuff\"):\n"
	                        "\t\tVegetSourceDirectories += [ dir ]\n"
	                        "for dir in ShapeSourceDirectories:\n"
	                        "\tVegetSourceDirectories.append(dir)\n"
	                        "for dir in sorted(ShapeSourceDirectories):\n"
	                        "\tVegetSourceDirectories += [ dir ]\n"
	                        "for dir in NotBuilt:\n"
	                        "\tVegetSourceDirectories += [ dir ]\n"
	                        "ClodSourceDirectories = [ dir ]\n");
	EXPECT_EQ(folders(p, WorkspaceShape), QStringList() << "stuff/a");
	// the copy of what was understood, and a line that says what is missing from it
	EXPECT_EQ(folders(p, WorkspaceIgOther), QStringList() << "stuff/a");
	EXPECT_TRUE(folders(p, WorkspaceVeget).isEmpty());
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 7u) << all.toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 1);
	EXPECT_EQ(p.Skipped[1].Line, 3);
	EXPECT_EQ(p.Skipped[1].List, QString("IgOtherSourceDirectories"));
	EXPECT_TRUE(p.Skipped[1].Reason.contains("the loop copies ShapeSourceDirectories, of which 1 entry was not understood")) << p.Skipped[1].Reason.toStdString();
	// a block in the body
	EXPECT_EQ(p.Skipped[2].Line, 8);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("its body holds another block")) << p.Skipped[2].Reason.toStdString();
	// a method in the body
	EXPECT_EQ(p.Skipped[3].Line, 10);
	EXPECT_TRUE(p.Skipped[3].Reason.contains("its body does more than append to a list")) << p.Skipped[3].Reason.toStdString();
	// over a call, over a name the file does not build
	EXPECT_EQ(p.Skipped[4].Line, 12);
	EXPECT_TRUE(p.Skipped[4].Reason.contains("not of the form 'for NAME in LIST:'")) << p.Skipped[4].Reason.toStdString();
	EXPECT_EQ(p.Skipped[5].Line, 14);
	EXPECT_TRUE(p.Skipped[5].Reason.contains("it goes over NotBuilt, which is unknown")) << p.Skipped[5].Reason.toStdString();
	// the variable of a loop the reader does not follow is not known after it
	EXPECT_EQ(p.Skipped[6].Line, 15);
	EXPECT_TRUE(p.Skipped[6].Reason.contains("dir is not understood")) << p.Skipped[6].Reason.toStdString();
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
	EXPECT_TRUE(p.Skipped[1].Reason.contains("this one is a string")) << p.Skipped[1].Reason.toStdString();
	EXPECT_EQ(p.Skipped[2].Line, 6);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("Race")) << p.Skipped[2].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, aListAssignedWithItselfKeepsWhatItHeld)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/a\" ]\n"
	                        "MapSourceDirectories = MapSourceDirectories + [ \"stuff/b\" ]\n"
	                        "MapSourceDirectories = [ \"stuff/c\" ] + MapSourceDirectories\n");
	EXPECT_TRUE(p.Skipped.empty()) << skipsText(p.Skipped).toStdString();
	// in the order Python gives
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/c"
	                                                  << "stuff/a"
	                                                  << "stuff/b");
}

TEST(CUTMtledDocWorkspace, aListByTwoNamesIsSaidWhenItChangesThroughTheOther)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff/a\" ]\n"
	                        "Dirs = MapSourceDirectories\n"
	                        "Dirs += [ \"stuff/b\" ]\n"
	                        "Dirs.append(\"stuff/c\")\n"
	                        "Other = [ \"stuff/x\" ]\n"
	                        "Same = Other\n"
	                        "Same += [ \"stuff/y\" ]\n"
	                        "ShapeSourceDirectories = [ ]\n"
	                        "for d in Other:\n"
	                        "\tShapeSourceDirectories += [ d ]\n"
	                        "Dirs = [ \"stuff/fresh\" ]\n"
	                        "Dirs += [ \"stuff/z\" ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/a");
	EXPECT_TRUE(folders(p, WorkspaceShape).isEmpty());
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 3u) << all.toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 3);
	EXPECT_EQ(p.Skipped[0].List, QString("MapSourceDirectories"));
	EXPECT_TRUE(p.Skipped[0].Reason.contains("a change through its other name Dirs")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 4);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("a change through its other name Dirs")) << p.Skipped[1].Reason.toStdString();
	// the other list changed through its second name: a loop over it is not followed
	EXPECT_EQ(p.Skipped[2].Line, 10);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("it goes over Other, which is not understood: a change through its other name Same")) << p.Skipped[2].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, whatALoopCopiesKeepsWhatWasNotUnderstood)
{
	// through a list that is not one of the reader's
	const SParsed copied = parse("Base = [ \"stuff/a\", \"stuff/\" + Unknown ]\n"
	                             "Copy = [ ]\n"
	                             "for d in Base:\n"
	                             "\tCopy += [ d ]\n"
	                             "ShapeSourceDirectories = [ ]\n"
	                             "for d in Copy:\n"
	                             "\tShapeSourceDirectories += [ d ]\n");
	EXPECT_EQ(folders(copied, WorkspaceShape), QStringList() << "stuff/a");
	ASSERT_EQ(copied.Skipped.size(), 1u) << skipsText(copied.Skipped).toStdString();
	EXPECT_EQ(copied.Skipped[0].Line, 6);
	EXPECT_TRUE(copied.Skipped[0].Reason.contains("the loop copies Copy, of which 1 entry was not understood")) << copied.Skipped[0].Reason.toStdString();
	EXPECT_TRUE(copied.Skipped[0].Reason.contains("Unknown is unknown")) << copied.Skipped[0].Reason.toStdString();

	// the variable after the loop: the last entry may be the one that was not understood
	const SParsed last = parse("ShapeSourceDirectories = [ \"stuff/a\", \"stuff/\" + Unknown ]\n"
	                           "IgOtherSourceDirectories = [ ]\n"
	                           "for d in ShapeSourceDirectories:\n"
	                           "\tIgOtherSourceDirectories += [ d ]\n"
	                           "ClodSourceDirectories = [ d ]\n");
	EXPECT_TRUE(folders(last, WorkspaceClod).isEmpty());
	ASSERT_EQ(last.Skipped.size(), 3u) << skipsText(last.Skipped).toStdString();
	EXPECT_EQ(last.Skipped[2].Line, 5);
	EXPECT_TRUE(last.Skipped[2].Reason.contains("d is not understood: the loop of line 3 leaves it with the last entry")) << last.Skipped[2].Reason.toStdString();

	// every pass says what it does not understand, with the value of the pass
	const SParsed passes = parse("Base = [ \"stuff/a\", \"\", \"stuff/b\" ]\n"
	                             "ShapeSourceDirectories = [ ]\n"
	                             "for d in Base:\n"
	                             "\tShapeSourceDirectories += [ d ]\n");
	EXPECT_EQ(folders(passes, WorkspaceShape), QStringList() << "stuff/a"
	                                                         << "stuff/b");
	ASSERT_EQ(passes.Skipped.size(), 1u) << skipsText(passes.Skipped).toStdString();
	EXPECT_EQ(passes.Skipped[0].Text, QString("d (in the pass with d = '')"));
	EXPECT_TRUE(passes.Skipped[0].Reason.contains("an empty folder name")) << passes.Skipped[0].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, namesGivenAnotherValueTheReaderDoesNotFollow)
{
	const SParsed p = parse("ContinentName = \"fyros\"\n"
	                        "(ContinentName, Other) = (\"matis\", \"x\")\n"
	                        "MapSourceDirectories = [ \"stuff/\" + ContinentName ]\n"
	                        "Name = \"a\"\n"
	                        "X = (Name := \"b\")\n"
	                        "MapSourceDirectories += [ Name ]\n"
	                        "Path = \"p\"\n"
	                        "import some.module as Path\n"
	                        "MapSourceDirectories += [ Path ]\n"
	                        "Tmp = \"t\"\n"
	                        "with open(\"f\") as Tmp:\n"
	                        "\tpass\n"
	                        "MapSourceDirectories += [ Tmp ]\n"
	                        "if check(MapSourceDirectories):\n"
	                        "\tpass\n"
	                        "[A, B] = [ \"a\", \"b\" ]\n"
	                        "MapSourceDirectories += [ A ]\n"
	                        "Kept = \"k\"\n"
	                        "if Kept:\n"
	                        "\tKept = \"changed\"\n"
	                        "MapSourceDirectories += [ Kept ]\n"
	                        "for d in sorted(MapSourceDirectories):\n"
	                        "\tpass\n"
	                        "match = \"m\"\n"
	                        "MapSourceDirectories += [ \"stuff/\" + match ]\n"
	                        "match Kept:\n"
	                        "\tcase \"k\":\n"
	                        "\t\tMapSourceDirectories += [ \"stuff/case\" ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/m");
	const QString all = skipsText(p.Skipped);
	ASSERT_EQ(p.Skipped.size(), 8u) << all.toStdString();
	// a tuple of targets in parentheses
	EXPECT_EQ(p.Skipped[0].Line, 3);
	EXPECT_TRUE(p.Skipped[0].Reason.contains("ContinentName is not understood: an assignment the editor does not follow")) << p.Skipped[0].Reason.toStdString();
	// :=
	EXPECT_EQ(p.Skipped[1].Line, 6);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("Name is not understood: an assignment with :=")) << p.Skipped[1].Reason.toStdString();
	// import ... as
	EXPECT_EQ(p.Skipped[2].Line, 9);
	EXPECT_TRUE(p.Skipped[2].Reason.contains("Path is not understood: it is imported from some.module")) << p.Skipped[2].Reason.toStdString();
	// with ... as
	EXPECT_EQ(p.Skipped[3].Line, 13);
	EXPECT_TRUE(p.Skipped[3].Reason.contains("Tmp is not understood: inside the 'with' block of line 11")) << p.Skipped[3].Reason.toStdString();
	// the header of a block runs: the list handed to a function there
	EXPECT_EQ(p.Skipped[4].Line, 14);
	EXPECT_TRUE(p.Skipped[4].Reason.contains("passed to a function")) << p.Skipped[4].Reason.toStdString();
	// a list of targets
	EXPECT_EQ(p.Skipped[5].Line, 17);
	EXPECT_TRUE(p.Skipped[5].Reason.contains("A is not understood")) << p.Skipped[5].Reason.toStdString();
	// a string given another value in a block the reader does not run
	EXPECT_EQ(p.Skipped[6].Line, 21);
	EXPECT_TRUE(p.Skipped[6].Reason.contains("Kept is not understood: inside the 'if' block of line 19")) << p.Skipped[6].Reason.toStdString();
	// sorted() only reads the list; `match = ...` is an assignment, `match Kept:` a block
	EXPECT_EQ(p.Skipped[7].Line, 28);
	EXPECT_TRUE(p.Skipped[7].Reason.contains("inside the 'case' block of line 27")) << p.Skipped[7].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, aStarImportMayGiveTheNamesKnownBeforeAnotherValue)
{
	const SParsed p = parse("Name = \"a\"\n"
	                        "MapSourceDirectories = [ \"stuff/x\" ]\n"
	                        "from buildsite import *\n"
	                        "MapSourceDirectories += [ Name ]\n");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << "stuff/x");
	ASSERT_EQ(p.Skipped.size(), 2u) << skipsText(p.Skipped).toStdString();
	EXPECT_EQ(p.Skipped[0].Line, 3);
	EXPECT_TRUE(p.Skipped[0].Reason.contains("'from buildsite import *' at line 3 may give it another value")) << p.Skipped[0].Reason.toStdString();
	EXPECT_EQ(p.Skipped[1].Line, 4);
	EXPECT_TRUE(p.Skipped[1].Reason.contains("Name is not understood: 'from buildsite import *'")) << p.Skipped[1].Reason.toStdString();
}

TEST(CUTMtledDocWorkspace, escapesAreDecodedAsPythonDecodesThem)
{
	const SParsed p = parse("MapSourceDirectories = [ \"stuff\\fyros\", \"stuff\\x41\", \"oct\\101\", r\"raw\\fyros\", \"\\N{EN DASH}\" ]\n"
	                        "MapUncompressedSourceDirectories = [ r\"a\\\nb\" ]\n");
	// \f is a form feed in Python
	const QString formFeed = QString("stuff") + QChar(0x0c) + QString("yros");
	EXPECT_EQ(folders(p, WorkspaceMap), QStringList() << formFeed << "stuffA"
	                                                  << "octA"
	                                                  << "raw/fyros");
	// a raw string keeps the backslash and the line end
	EXPECT_EQ(folders(p, WorkspaceMapUncompressed), QStringList() << "a/\nb");
	ASSERT_EQ(p.Skipped.size(), 1u) << skipsText(p.Skipped).toStdString();
	EXPECT_TRUE(p.Skipped[0].Reason.contains("\\N{...}")) << p.Skipped[0].Reason.toStdString();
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
	MTLEDTEST::CScratchProject project("workspace_groups", false);
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(graphics + "/stuff/Alpha/Textures");
	QDir().mkpath(graphics + "/stuff/Alpha/Shapes");
	QDir().mkpath(graphics + "/stuff/beta/maps");
	QDir().mkpath(graphics + "/shared/maps");
	QDir().mkpath(graphics + "/unlisted");
	writeText(graphics + "/nel.cfg", "Identifier = \"NL_MTLED_WORKSPACE\";\nDatabaseTextureSearchPaths = { \"unlisted\" };\n");
	writeText(root + "/leveldesign/workspace/common/alpha/directories.py",
	    "ShapeSourceDirectories = [ \"stuff/alpha/shapes\" ]\n"
	    "MapSourceDirectories = [ \"STUFF/alpha/textures\", \"shared/maps\" ]\n"
	    "WaterMapSourceDirectories = [ \"stuff/alpha/textures\" ]\n");
	writeText(root + "/leveldesign/workspace/common/beta/directories.py",
	    "MapSourceDirectories = [ \"stuff/beta/maps\", \"shared/maps\", \"stuff/beta/gone\" ]\n"
	    "MapUncompressedSourceDirectories = [ \"stuff/\" + Name ]\n");
	writeText(root + "/leveldesign/workspace/common/nothing/directories.py", "ShapeSourceDirectories = [ \"stuff/beta/maps\" ]\n");

	CWorkspaceFolders folders;
	folders.setProject(root, graphics);
	const SWorkspace &workspace = folders.workspace();
	ASSERT_TRUE(workspace.Exists);
	ASSERT_EQ(workspace.Projects.size(), 3u);
	EXPECT_EQ(workspace.Projects[0].Name, QString("common/alpha"));

	// without a model: the projects by name, and no folder of nel.cfg, which the build does not read
	{
		const STextureFolderList list = folders.list(QString());
		ASSERT_EQ(list.Entries.size(), 5u);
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
		// a project without texture folders has no group; the entry not understood is said
		EXPECT_EQ(list.Details.size(), 1);
		EXPECT_TRUE(list.Details[0].startsWith("common/beta/directories.py:2: MapUncompressedSourceDirectories")) << list.Details[0].toStdString();
		ASSERT_EQ(list.Messages.size(), 1);
		EXPECT_TRUE(list.Messages[0].contains("1 entry of the build workspace was not understood")) << list.Messages[0].toStdString();
	}
	// a model of alpha's shapes: alpha first and marked, the folder of the model last
	{
		const STextureFolderList list = folders.list(graphics + "/stuff/Alpha/Shapes/house.max");
		ASSERT_EQ(list.Entries.size(), 6u);
		EXPECT_EQ(list.Entries[0].Group, QString("common/alpha"));
		EXPECT_TRUE(list.Entries[0].ModelProject);
		EXPECT_FALSE(list.Entries[2].ModelProject);
		EXPECT_TRUE(list.Entries[5].ModelFolder);
		EXPECT_EQ(list.Entries[5].Display, QString("stuff/Alpha/Shapes/"));
		EXPECT_EQ(list.Entries[5].Marks, QStringList() << "folder of the model");
	}
	// a model of a folder the projects list for nothing: as without one, and its folder
	{
		const STextureFolderList list = folders.list(graphics + "/stuff/beta/maps/thing.max");
		EXPECT_EQ(list.Entries[0].Group, QString("common/alpha"));
		EXPECT_FALSE(list.Entries[0].ModelProject);
		// the folder of the model is a texture folder already: no entry of its own
		EXPECT_EQ(list.Entries.size(), 5u);
	}
	// a texture is looked up by its name in the same folders: each once, those that are on disk, whatever the model
	EXPECT_EQ(folders.lookupFolders(), QStringList() << graphics + "/stuff/Alpha/Textures" << graphics + "/shared/maps" << graphics + "/stuff/beta/maps");
	EXPECT_TRUE(folders.lookupProblem().isEmpty()) << folders.lookupProblem().toStdString();
	EXPECT_EQ(folders.lookupText(), QString("the 3 texture folders of the build workspace"));
	// the entry of a texture list that is not understood may name one more
	ASSERT_EQ(folders.lookupUnknown().size(), 1);
	EXPECT_TRUE(folders.lookupUnknown()[0].startsWith("common/beta/directories.py:2: ")) << folders.lookupUnknown()[0].toStdString();
	// where a texture folder is added: to the one project that exports the folder of the model
	EXPECT_EQ(folders.lookupAdvice(graphics + "/stuff/Alpha/Shapes/house.max"), QString("MapSourceDirectories of common/alpha/directories.py"));
	EXPECT_EQ(folders.lookupAdvice(graphics + "/unlisted/thing.max"), QString("MapSourceDirectories of a project's directories.py in the build workspace"));
}

TEST(CUTMtledDocWorkspace, withoutAWorkspaceTheFolderOfTheModelAndOneMessage)
{
	MTLEDTEST::CScratchProject project("workspace_none", false);
	const QString root = QString::fromStdString(project.root());
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(graphics + "/textures");
	writeText(graphics + "/nel.cfg", "Identifier = \"NL_MTLED_WORKSPACE\";\nDatabaseTextureSearchPaths = { \"textures\" };\n");
	CWorkspaceFolders folders;
	folders.setProject(root, graphics);
	const STextureFolderList list = folders.list(graphics + "/props/crate.obj");
	ASSERT_EQ(list.Messages.size(), 1);
	EXPECT_TRUE(list.Messages[0].contains(QDir::toNativeSeparators(root + "/leveldesign/workspace"))) << list.Messages[0].toStdString();
	EXPECT_TRUE(list.Messages[0].contains("does not exist")) << list.Messages[0].toStdString();
	// no folder of nel.cfg in its place
	ASSERT_EQ(list.Entries.size(), 1u);
	EXPECT_TRUE(list.Entries[0].Group.isEmpty());
	EXPECT_TRUE(list.Entries[0].ModelFolder);
	// nothing is looked up by its name: the path, the rule and the remedy
	EXPECT_TRUE(folders.lookupFolders().isEmpty());
	EXPECT_TRUE(folders.lookupProblem().contains(QDir::toNativeSeparators(root + "/leveldesign/workspace"))) << folders.lookupProblem().toStdString();
	EXPECT_TRUE(folders.lookupProblem().contains("MapSourceDirectories")) << folders.lookupProblem().toStdString();
	EXPECT_TRUE(folders.lookupProblem().contains("Check out the leveldesign folder")) << folders.lookupProblem().toStdString();

	// a graphics folder without a project root
	CWorkspaceFolders bare;
	bare.setProject(QString(), graphics);
	const STextureFolderList none = bare.list(QString());
	ASSERT_EQ(none.Messages.size(), 1);
	EXPECT_TRUE(none.Messages[0].contains("--graphics")) << none.Messages[0].toStdString();
	EXPECT_TRUE(none.Entries.empty());
	EXPECT_TRUE(bare.lookupProblem().contains("Start it with --root instead")) << bare.lookupProblem().toStdString();

	// a workspace that appears is read at a reload
	writeText(root + "/leveldesign/workspace/p/directories.py", "MapSourceDirectories = [ \"textures\" ]\n");
	EXPECT_EQ(folders.list(QString()).Messages.size(), 1);
	folders.reload();
	const STextureFolderList again = folders.list(QString());
	EXPECT_TRUE(again.Messages.isEmpty()) << again.Messages.join("\n").toStdString();
	ASSERT_EQ(again.Entries.size(), 1u);
	EXPECT_EQ(again.Entries[0].Group, QString("p"));
	EXPECT_EQ(folders.lookupFolders(), QStringList() << graphics + "/textures");
	EXPECT_TRUE(folders.lookupProblem().isEmpty()) << folders.lookupProblem().toStdString();
}

TEST(CUTMtledDocWorkspace, aGraphicsFolderWithOtherLettersThanAscii)
{
	MTLEDTEST::CScratchProject project("workspace_letters", false);
	const QString root = QString::fromStdString(project.root());
	// a folder name with accented letters (U+00E1, U+00E9, U+00E0)
	const QString graphics = root + QString("/gr") + QChar(0xe1) + QString("ficos d") + QChar(0xe9) + QString("j") + QChar(0xe0);
	QDir().mkpath(graphics + "/stuff/Maps");
	writeText(root + "/leveldesign/workspace/p/directories.py", "MapSourceDirectories = [ \"stuff/maps\" ]\n");
	CWorkspaceFolders folders;
	folders.setProject(root, graphics);
	const STextureFolderList list = folders.list(QString());
	ASSERT_EQ(list.Entries.size(), 1u);
	EXPECT_FALSE(list.Entries[0].Missing) << list.Entries[0].Reason.toStdString();
	EXPECT_EQ(list.Entries[0].Display, QString("stuff/Maps/"));
	EXPECT_EQ(list.Entries[0].Absolute, graphics + "/stuff/Maps");
}

TEST(CUTMtledDocWorkspace, theSessionReadsTheWorkspaceOfItsRoot)
{
	MTLEDTEST::CScratchProject project("workspace_session", false);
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

	// the copy of the workspace in the test root, counted with an evaluation of the same assignments on Python's own
	// parser: everything is understood (the names each file assigns, the indoors loop that copies its shape folders)
	EXPECT_EQ(workspace.Projects.size(), 48u);
	EXPECT_EQ(workspace.count(WorkspaceMap), 61);
	EXPECT_EQ(workspace.count(WorkspaceMapUncompressed), 9);
	EXPECT_EQ(workspace.count(WorkspaceMapPanoply), 5);
	EXPECT_EQ(workspace.count(WorkspaceWaterMap), 23);
	EXPECT_EQ(workspace.count(WorkspaceShape), 177);
	EXPECT_EQ(workspace.count(WorkspaceVeget), 4);
	EXPECT_EQ(workspace.count(WorkspaceIgOther), 41);
	EXPECT_EQ(workspace.count(WorkspaceIgLand), 0);
	EXPECT_EQ(workspace.count(WorkspaceClod), 2);
	EXPECT_TRUE(workspace.Skipped.empty());
	for (const SWorkspaceSkip &skip : workspace.Skipped)
	{
		EXPECT_GT(skip.Line, 0);
		EXPECT_FALSE(skip.Reason.isEmpty());
		EXPECT_FALSE(skip.Text.isEmpty());
	}

	// the folders of the dialog, in the case of the disk, and the time it takes
	CWorkspaceFolders folders;
	folders.setProject(root, graphics);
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
	EXPECT_TRUE(list.Details.isEmpty()) << list.Details.join(" | ").toStdString();

	// a texture is looked up by its name in the folders the dialog shows under the projects, each once, but for those that are
	// not on disk
	QStringList offered;
	for (const STextureFolderEntry &entry : list.Entries)
		if (!entry.Group.isEmpty() && !entry.Missing && !offered.contains(entry.Absolute, Qt::CaseInsensitive))
			offered << entry.Absolute;
	QStringList looked = folders.lookupFolders();
	offered.sort();
	looked.sort();
	EXPECT_EQ(looked, offered);
	// 71 of them hold files of the repository; a checkout may have kept an empty folder more, which is on disk and looked in
	EXPECT_GE(looked.size(), 71);
	EXPECT_TRUE(folders.lookupProblem().isEmpty() && folders.lookupUnknown().isEmpty()) << folders.lookupProblem().toStdString();
	EXPECT_EQ(folders.lookupAdvice(graphics + "/stuff/generique/agents/accessories/ge_wea_fusil.max"), QString("MapSourceDirectories of common/objects/directories.py"));

	// a building of a continent: the continent's project lists its folder of constructions with the name of the
	// continent ("stuff/" + ContinentName + "/decors/constructions"), and comes first with its textures
	const STextureFolderList fyros = folders.list(graphics + "/stuff/fyros/decors/constructions/fy_cn_sheriff.max");
	ASSERT_FALSE(fyros.Entries.empty());
	EXPECT_EQ(fyros.Entries.front().Group, QString("continents/fyros"));
	EXPECT_TRUE(fyros.Entries.front().ModelProject);
	QStringList fyrosFolders;
	for (const STextureFolderEntry &entry : fyros.Entries)
	{
		if (entry.Group == QString("continents/fyros"))
			fyrosFolders << entry.Display.toLower();
	}
	EXPECT_TRUE(fyrosFolders.contains("stuff/fyros/decors/_textures/batiments/")) << fyrosFolders.join(" | ").toStdString();
}
