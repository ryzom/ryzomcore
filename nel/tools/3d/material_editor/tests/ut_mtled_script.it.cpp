/**
 * \file ut_mtled_script.it.cpp
 * \brief The program in its --script mode on the offscreen platform: open a folder, select a model,
 * resize, lay out, quit; at the normal display scale and at 125 percent.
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

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>

#include "integration_support.h"
#include "review_support.h"
#include "test_tree.h"
#include "viewport/viewport_options.h"

#include <gtest/gtest.h>

namespace {

struct SRun
{
	int ExitCode = -1;
	QStringList Lines;
	QString Errors;
};

/// Runs the editor on the offscreen platform with a script, its settings in the scratch folder.
SRun runEditor(const CScratchDir &scratch, const QStringList &commands, const QStringList &arguments, const QString &scaleFactor = QString())
{
	const QString script = scratch.filePath("script.txt");
	QFile file(script);
	if (file.open(QIODevice::WriteOnly))
		file.write(commands.join('\n').toUtf8());
	file.close();

	QProcess process;
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("QT_QPA_PLATFORM", "offscreen");
	environment.insert("NL_REPORT_TOOL", "0");
	// the log and the caches of the run in its scratch folder
	environment.insert("NL_MTLED_USER_DIR", scratch.filePath("user"));
	if (!scaleFactor.isEmpty())
		environment.insert("QT_SCALE_FACTOR", scaleFactor);
	process.setProcessEnvironment(environment);
	process.setWorkingDirectory(scratch.path());
	process.start(MTLED_EDITOR_EXE, QStringList() << "--offscreen"
	                                              << "--settings" << scratch.filePath("settings.ini") << "--script" << script << arguments);
	SRun run;
	if (!process.waitForStarted(30000) || !process.waitForFinished(120000))
	{
		process.kill();
		process.waitForFinished(5000);
		run.Errors = "the editor did not start or did not finish: " + process.errorString();
		return run;
	}
	run.ExitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -2;
	run.Lines = QString::fromUtf8(process.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts);
	for (QString &line : run.Lines)
		line = line.trimmed();
	run.Errors = QString::fromUtf8(process.readAllStandardError());
	return run;
}

QList<int> numbers(const QStringList &lines, const QString &prefix)
{
	QList<int> values;
	for (const QString &line : lines)
	{
		if (!line.startsWith(prefix))
			continue;
		for (const QString &part : line.mid(prefix.size()).split(' ', Qt::SkipEmptyParts))
			values.append(part.toInt());
	}
	return values;
}

/// The window line: logical size and device pixel ratio; zeros when it is missing.
void windowLine(const SRun &run, int &width, int &height, double &ratio)
{
	width = height = 0;
	ratio = 0.0;
	for (const QString &line : run.Lines)
	{
		const QStringList parts = line.split(' ', Qt::SkipEmptyParts);
		if (parts.size() == 4 && parts[0] == "window:")
		{
			width = parts[1].toInt();
			height = parts[2].toInt();
			ratio = parts[3].toDouble();
		}
	}
}

/// A picture of the window is in device pixels.
void checkPicture(const SRun &run, const QString &picture)
{
	int width, height;
	double ratio;
	windowLine(run, width, height, ratio);
	const QImage image(picture);
	EXPECT_EQ(image.size(), QSize(qRound(width * ratio), qRound(height * ratio)));
}

void checkSketchLayout(const SRun &run)
{
	// the panel at the right 30 percent of the width; in the rest, the left panel a quarter of the width beside the view, above
	// the panel of the tabs at the bottom
	const QList<int> columns = numbers(run.Lines, "layout: columnsSplitter ");
	ASSERT_EQ(columns.size(), 2);
	const double total = columns[0] + columns[1];
	EXPECT_NEAR(columns[1] / total, 0.30, 0.02);
	const QList<int> upper = numbers(run.Lines, "layout: upperSplitter ");
	ASSERT_EQ(upper.size(), 2);
	EXPECT_NEAR(upper[0] / total, 0.25, 0.02);
	const QList<int> rows = numbers(run.Lines, "layout: bottomSplitter ");
	ASSERT_EQ(rows.size(), 2);
	EXPECT_GT(rows[0], rows[1]) << "the view and the left panel have the larger part of the height";
	EXPECT_GT(rows[1], 0);
}

} // namespace

/// A script run writes nothing into the user's own folders: without a folder named for its settings, log and caches it
/// does not start.
TEST(CUTMtledScript, aScriptRunNeedsAFolderForItsFiles)
{
	CScratchDir scratch;
	const QString script = scratch.filePath("script.txt");
	QFile file(script);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly));
	file.write("quit");
	file.close();
	QProcess process;
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("QT_QPA_PLATFORM", "offscreen");
	environment.insert("NL_REPORT_TOOL", "0");
	environment.remove("NL_MTLED_USER_DIR");
	process.setProcessEnvironment(environment);
	process.setWorkingDirectory(scratch.path());
	process.start(MTLED_EDITOR_EXE, QStringList() << "--offscreen"
	                                              << "--settings" << scratch.filePath("settings.ini") << "--script" << script);
	ASSERT_TRUE(process.waitForStarted(30000));
	ASSERT_TRUE(process.waitForFinished(60000));
	EXPECT_EQ(process.exitCode(), 1);
	const QString errors = QString::fromUtf8(process.readAllStandardError());
	EXPECT_TRUE(errors.contains("NL_MTLED_USER_DIR")) << errors.toStdString();
	EXPECT_FALSE(QFileInfo::exists(scratch.filePath("settings.ini")));
}

TEST(CUTMtledScript, openSelectResizeQuit)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const QString picture = testOutputDir() + "/script_window.png";
	QFile::remove(picture);
	const SRun run = runEditor(scratch,
	    QStringList() << "# a file of the project the command line states"
	                  << "open characters/fyros/fy_hom_armor.MAX"
	                  << "resize 1280 800"
	                  << "layout"
	                  << "grab " + picture
	                  << "quit",
	    QStringList() << "--root" << scratch.filePath("project"));
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: open characters/fyros/fy_hom_armor.MAX"));
	EXPECT_TRUE(run.Lines.contains("scene: loading " + scratch.filePath("project/graphics/characters/fyros/fy_hom_armor.MAX")))
	    << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: quit"));
	checkSketchLayout(run);
	int width, height;
	double ratio;
	windowLine(run, width, height, ratio);
	EXPECT_EQ(width, 1280);
	EXPECT_EQ(height, 800);
	// the offscreen platform of Qt 6 is at 96 dots per inch, the one of Qt 5 at 100
	EXPECT_GE(ratio, 1.0);
	checkPicture(run, picture);
}

TEST(CUTMtledScript, firstErrorEndsTheRun)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const SRun run = runEditor(scratch,
	    QStringList() << "open landscape/canopy.max"
	                  << "open landscape/missing.max"
	                  << "quit",
	    QStringList() << "--root" << scratch.filePath("project"));
	EXPECT_EQ(run.ExitCode, 1);
	EXPECT_TRUE(run.Lines.contains("ok: open landscape/canopy.max"));
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: open landscape/missing.max")) << run.Lines.last().toStdString();
	EXPECT_TRUE(run.Lines.last().contains("is not a file")) << run.Lines.last().toStdString();
	EXPECT_FALSE(run.Lines.contains("ok: quit"));
}

// play-water is View > While Playing > Water: the settings of the run keep it; another argument ends the run
TEST(CUTMtledScript, playWaterIsTheCheckOfWhilePlaying)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const SRun run = runEditor(scratch,
	    QStringList() << "play-water off"
	                  << "play-water sometimes"
	                  << "quit",
	    QStringList() << "--root" << scratch.filePath("project"));
	EXPECT_EQ(run.ExitCode, 1);
	EXPECT_TRUE(run.Lines.contains("ok: play-water off")) << run.Lines.join('\n').toStdString();
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: play-water sometimes")) << run.Lines.last().toStdString();
	QSettings settings(scratch.filePath("settings.ini"), QSettings::IniFormat);
	EXPECT_EQ(settings.value("view/whilePlaying/water").toString(), QString("false"));
}

// show and show-preset are the view filter (View > Show): a category by its word on or off, a preset; the settings of
// the run keep it; a word that is no category ends the run with the words there are
TEST(CUTMtledScript, showIsTheViewFilter)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const SRun run = runEditor(scratch,
	    QStringList() << "show lights on"
	                  << "show pacs on"
	                  << "show exported off"
	                  << "show-preset everything"
	                  << "show collision_interior off"
	                  << "show clusters off"
	                  << "show furniture on"
	                  << "quit",
	    QStringList() << "--root" << scratch.filePath("project"));
	EXPECT_EQ(run.ExitCode, 1);
	EXPECT_TRUE(run.Lines.contains("show: exported,lights,particles,zones")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("show: exported,lights,pacs,particles,zones")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("show: lights,pacs,particles,zones")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("show: everything")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("show: exported,other,lights,collision_exterior,pacs,portals,clusters,cameras,bones,bone_scale,pivots,instances,particles,zones,ligo,lods")) << run.Lines.join('\n').toStdString();
	// the portals and the clusters are a category each
	EXPECT_TRUE(run.Lines.contains("show: exported,other,lights,collision_exterior,pacs,portals,cameras,bones,bone_scale,pivots,instances,particles,zones,ligo,lods")) << run.Lines.join('\n').toStdString();
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: show furniture on")) << run.Lines.last().toStdString();
	EXPECT_TRUE(run.Lines.last().contains("clusters")) << run.Lines.last().toStdString();
	EXPECT_TRUE(run.Lines.last().contains("collision_exterior")) << "the error names the categories: " << run.Lines.last().toStdString();
	QSettings settings(scratch.filePath("settings.ini"), QSettings::IniFormat);
	const QVariant kept = settings.value("viewport/show");
	EXPECT_EQ((kept.userType() == QMetaType::QStringList ? kept.toStringList().join(',') : kept.toString()),
	    QString("exported,other,lights,collision_exterior,pacs,portals,cameras,bones,bone_scale,pivots,instances,particles,zones,ligo,lods"));
	// the settings say which set of boxes the words are written for
	EXPECT_EQ(settings.value("viewport/show_version").toInt(), (int)ShowTextVersion);
}

// frame and frame selection frame the view as View > Frame All and Frame Selection, and say where the view looks: the
// selection framed is another view than the whole scene, and frame takes the view back to the whole scene; frame selection
// without a selection and another word are errors of the script
TEST(CUTMtledScript, frameIsFrameAllAndFrameSelection)
{
	CIntegrationProject project;
	project.writeGltfModel("models/quads.gltf");
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open models/quads.gltf"
	                  << "wait-loaded"
	                  << "frame"
	                  << "remember-view all"
	                  << "select-node Left"
	                  << "frame selection"
	                  << "expect-view different all"
	                  << "frame"
	                  << "frame sideways"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(run.ExitCode, 1) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: frame selection")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: expect-view different all")) << run.Lines.join('\n').toStdString();
	QStringList framed;
	for (const QString &line : run.Lines)
		if (line.startsWith("frame: target "))
			framed << line;
	ASSERT_EQ(3, framed.size()) << run.Lines.join('\n').toStdString();
	EXPECT_NE(framed[0], framed[1]) << "the selection is framed apart from the whole scene";
	EXPECT_EQ(framed[0], framed[2]) << "frame takes the view back to the whole scene";
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: frame sideways")) << run.Lines.last().toStdString();
	EXPECT_TRUE(run.Lines.last().contains("expected: frame, or frame selection")) << run.Lines.last().toStdString();
	// nothing selected: the view cannot be framed on the selection
	const SRun none = runEditor(project.scratch(), QStringList() << "open models/quads.gltf" << "wait-loaded" << "frame selection" << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(none.ExitCode, 1);
	ASSERT_FALSE(none.Lines.isEmpty());
	EXPECT_TRUE(none.Lines.last().startsWith("error: frame selection")) << none.Lines.last().toStdString();
}

// lod is the level selector: finest, distance or the number of a level, which the scene shown must have; another word and a level the
// scene has not are errors of the script
TEST(CUTMtledScript, lodIsTheLevelSelector)
{
	CIntegrationProject project;
	project.writeGltfModel("models/quads.gltf");
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "lod distance"
	                  << "lod finest"
	                  << "open models/quads.gltf"
	                  << "wait-loaded"
	                  << "lod distance"
	                  << "lod 2"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(run.ExitCode, 1) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_TRUE(run.Lines.contains("lod: distance")) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("lod: finest")) << run.Lines.join('\n').toStdString();
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: lod 2")) << run.Lines.last().toStdString();
	EXPECT_TRUE(run.Lines.last().contains("lod: the scene shown has no level 2 (its deepest shape has 1 levels)")) << run.Lines.last().toStdString();
	const SRun word = runEditor(project.scratch(), QStringList() << "lod coarse" << "quit", QStringList() << "--root" << project.root());
	ASSERT_FALSE(word.Lines.isEmpty());
	EXPECT_TRUE(word.Lines.last().startsWith("error: lod coarse")) << word.Lines.last().toStdString();
	EXPECT_TRUE(word.Lines.last().contains("is not finest, distance or a level number from 2")) << word.Lines.last().toStdString();
	const SRun one = runEditor(project.scratch(), QStringList() << "lod 1" << "quit", QStringList() << "--root" << project.root());
	ASSERT_FALSE(one.Lines.isEmpty());
	EXPECT_TRUE(one.Lines.last().contains("is not finest, distance or a level number from 2")) << one.Lines.last().toStdString();
}

TEST(CUTMtledScript, neverWritesIntoTheGraphicsFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	// the project the command line states, and the one the place is in when none is in use yet
	const SRun stated = runEditor(scratch, QStringList() << "grab " + scratch.filePath("project/graphics/shot.png"),
	    QStringList() << "--root" << scratch.filePath("project"));
	EXPECT_EQ(stated.ExitCode, 1);
	EXPECT_TRUE(stated.Lines.join('\n').contains("never writes into the graphics folder")) << stated.Lines.join('\n').toStdString();
	const SRun found = runEditor(scratch, QStringList() << "grab " + scratch.filePath("project/graphics/stuff/shot.png"), QStringList());
	EXPECT_EQ(found.ExitCode, 1);
	EXPECT_TRUE(found.Lines.join('\n').contains("never writes into the graphics folder")) << found.Lines.join('\n').toStdString();
	EXPECT_FALSE(QFileInfo::exists(scratch.filePath("project/graphics/shot.png")));
	EXPECT_FALSE(QFileInfo::exists(scratch.filePath("project/graphics/stuff/shot.png")));
}

TEST(CUTMtledScript, layoutAtAScaleOf125Percent)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const QString picture = testOutputDir() + "/script_window_125.png";
	QFile::remove(picture);
	const SRun run = runEditor(scratch,
	    QStringList() << "open characters/fyros/fy_hof_armor.max"
	                  << "resize 1280 800"
	                  << "layout"
	                  << "grab " + picture,
	    QStringList() << "--root" << scratch.filePath("project"), "1.25");
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	checkSketchLayout(run);
	// the layout is in device independent pixels, the picture in device pixels
	int width, height;
	double ratio;
	windowLine(run, width, height, ratio);
	EXPECT_EQ(width, 1280);
	EXPECT_EQ(height, 800);
	EXPECT_GE(ratio, 1.25 - 1e-6);
	checkPicture(run, picture);
}

TEST(CUTMtledScript, probeReportsAFileItCannotLoad)
{
	// the probe itself is tested with the document model (nl_material_editor_doc_test)
	QProcess process;
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("QT_QPA_PLATFORM", "offscreen");
	environment.insert("NL_REPORT_TOOL", "0");
	process.setProcessEnvironment(environment);
	process.start(MTLED_EDITOR_EXE, QStringList() << "--offscreen"
	                                              << "--probe"
	                                              << "model.max");
	ASSERT_TRUE(process.waitForFinished(60000));
	EXPECT_EQ(process.exitCode(), 1);
	EXPECT_TRUE(QString::fromUtf8(process.readAllStandardOutput()).startsWith("PROBE\tfailed\t"));
}

TEST(CUTMtledScript, realModelEditUndoSave)
{
	// the program as it runs: the session of the document model, the probe child, the backends
	CIntegrationProject project;
	project.writeObjModel("props/crate.obj");
	QFile broken(project.file("props/broken.fbx"));
	ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
	broken.write("this is not a model");
	broken.close();
	// no project stated: the file names its own (a path relative to the current folder)
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open project/graphics/props/crate.obj"
	                  << "wait-loaded"
	                  << "select-material Wood"
	                  << "expect-material Wood"
	                  << "expect-undo -"
	                  << "edit pOpacity 0.5"
	                  << "expect-param pOpacity 0.5"
	                  << "expect-dirty yes"
	                  << "expect-undo Undo Opacity"
	                  << "undo"
	                  << "expect-dirty no"
	                  << "expect-param pOpacity 1"
	                  << "redo"
	                  << "expect-param pOpacity 0.5"
	                  << "save"
	                  << "expect-dirty no"
	                  << "expect-file props/crate.obj.nel.gltf"
	                  << "open props/broken.fbx"
	                  << "wait-failed"
	                  << "quit",
	    QStringList());
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_TRUE(run.Lines.contains("document-ready: " + project.file("props/crate.obj")));
	EXPECT_TRUE(run.Lines.contains("scene: open " + project.file("props/crate.obj")));
	EXPECT_TRUE(run.Lines.contains("ok: save"));
	EXPECT_TRUE(run.Lines.contains("scene: failed " + project.file("props/broken.fbx")));
	// a model that does not load fails with the reason, and the run goes on
	bool failed = false;
	for (const QString &line : run.Lines)
		failed = failed || line.startsWith("document-failed: " + project.file("props/broken.fbx"));
	EXPECT_TRUE(failed);
	EXPECT_TRUE(QFileInfo::exists(project.file("props/crate.obj.nel.gltf")));
}

// node-prop says whether the edit stored something or changed nothing, and a refusal ends the run as an error of the
// script; try-node-prop answers the refusal and the run goes on
TEST(CUTMtledScript, nodePropSaysWhatTheDocumentMadeOfTheEdit)
{
	CIntegrationProject project;
	project.writeGltfModel("models/quads.gltf");
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open models/quads.gltf"
	                  << "wait-loaded"
	                  << "select-node Left"
	                  << "node-prop lod.dist_max 150"
	                  << "node-prop lod.dist_max 150"
	                  << "try-node-prop light.group 1"
	                  << "node-prop-reset lod.dist_max"
	                  << "try-node-prop-reset lod.dist_max"
	                  << "node-prop light.group 1"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(run.ExitCode, 1) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_EQ(run.Lines.count("node-prop: lod.dist_max: stored"), 2) << run.Lines.join('\n').toStdString();
	int unchanged = 0, refused = 0, errors = 0;
	for (const QString &line : run.Lines)
	{
		unchanged += line.startsWith("node-prop: lod.dist_max: unchanged: ") ? 1 : 0;
		refused += line.startsWith("node-prop: light.group: refused: The export does not read") ? 1 : 0;
		errors += line.startsWith("error: ") ? 1 : 0;
	}
	EXPECT_EQ(unchanged, 2) << "a value the node holds, and a property it does not store";
	EXPECT_EQ(refused, 1);
	EXPECT_TRUE(run.Lines.contains("ok: try-node-prop light.group 1"));
	// the refusal of node-prop is the error that ends the run
	EXPECT_EQ(errors, 1) << run.Lines.join('\n').toStdString();
	bool ended = false;
	for (const QString &line : run.Lines)
		ended = ended || line.startsWith("error: node-prop light.group 1: refused: The export does not read");
	EXPECT_TRUE(ended) << run.Lines.join('\n').toStdString();
	EXPECT_FALSE(run.Lines.contains("ok: quit"));
}

// convert says what the document made of the conversion: converted, with a line for each thing the conversion changes
// besides; a refusal ends the run as an error of the script, and try-convert answers it and the run goes on
TEST(CUTMtledScript, convertSaysWhatTheConversionChanges)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CIntegrationProject project;
	const QString file = "interfaces/anims_max/cp_zo_hom_view_face.max";
	QString error;
	ASSERT_TRUE(project.copyCorpusFile(file, error)) << error.toStdString();
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open " + file
	                  << "wait-loaded"
	                  << "select-material cheuv"
	                  << "convert"
	                  << "expect-undo Undo Convert 'cheuv' to a NeL Material"
	                  << "expect-dirty yes"
	                  << "try-convert"
	                  << "convert"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(run.ExitCode, 1) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_EQ(run.Lines.count("convert: converted"), 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("convert: consequence: 1 node takes the NeL Material, and the scene's material library lists it in place of the Standard material. "
	                               "The Standard material stays in the file as the material under it."))
	    << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: expect-undo Undo Convert 'cheuv' to a NeL Material")) << run.Lines.join('\n').toStdString();
	int refused = 0, errors = 0;
	bool ended = false;
	for (const QString &line : run.Lines)
	{
		refused += line.startsWith("convert: refused: ") ? 1 : 0;
		errors += line.startsWith("error: ") ? 1 : 0;
		// the refusal of convert is the error that ends the run
		ended = ended || line.startsWith("error: convert: refused: ");
	}
	// a NeL Material is not converted: try-convert answers it, convert ends the run with it
	EXPECT_EQ(refused, 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: try-convert"));
	EXPECT_EQ(errors, 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(ended) << run.Lines.join('\n').toStdString();
	EXPECT_FALSE(run.Lines.contains("ok: quit"));
}

// node-rename says what the document made of the rename: renamed, with a line for each thing the rename changes for the
// export beyond the name, or unchanged for the name the node has; a refusal ends the run as an error of the script, and
// try-node-rename answers it and the run goes on
TEST(CUTMtledScript, nodeRenameSaysWhatTheDocumentMadeOfTheRename)
{
	if (corpusGraphics().isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set: the graphics checkout is needed";
	CIntegrationProject project;
	const QString file = "stuff/fyros/decors/vegetations/fy_s2_palmtree_a.max";
	QString error;
	ASSERT_TRUE(project.copyCorpusFile(file, error)) << error.toStdString();
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open " + file
	                  << "wait-loaded"
	                  << "select-node FY_S2_palmtreeA_X"
	                  << "node-rename FY_S2_palmtreeA_X"
	                  << "try-node-rename fy_s2_palmtree_a"
	                  << "node-rename tree_lod1"
	                  << "expect-undo Undo Rename 'FY_S2_palmtreeA_X' to 'tree_lod1' (and in 1 LOD list)"
	                  << "select-node FY_S2_palmtree_A"
	                  << "node-rename palm_tree"
	                  << "node-rename tree_lod1"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	EXPECT_EQ(run.ExitCode, 1) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	// the name the node has: taken, nothing changes, and said so
	EXPECT_EQ(run.Lines.count("node-rename: unchanged: the node has this name already"), 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: node-rename FY_S2_palmtreeA_X"));
	// renamed twice, each with what it changes besides: of the LOD node that another file may show it as an XRef object, of
	// the tree the file of its shape too
	EXPECT_EQ(run.Lines.count("node-rename: renamed"), 2) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: expect-undo Undo Rename 'FY_S2_palmtreeA_X' to 'tree_lod1' (and in 1 LOD list)")) << run.Lines.join('\n').toStdString();
	int refused = 0, errors = 0, consequences = 0, xref = 0, shape = 0;
	bool ended = false;
	for (const QString &line : run.Lines)
	{
		refused += line.startsWith("node-rename: refused: Another node of the scene is named 'FY_S2_palmtree_A'") ? 1 : 0;
		errors += line.startsWith("error: ") ? 1 : 0;
		consequences += line.startsWith("node-rename: consequence: ") ? 1 : 0;
		xref += line.startsWith("node-rename: consequence: Another file can show 'FY_S2_palmtreeA_X' as an XRef object") ? 1 : 0;
		shape += line.startsWith("node-rename: consequence: The export names files after the node: renamed to 'palm_tree', it writes 'palm_tree.shape' in place "
		                         "of 'fy_s2_palmtree_a.shape' (its shape)")
		    ? 1
		    : 0;
		// the refusal of node-rename is the error that ends the run
		ended = ended || line.startsWith("error: node-rename tree_lod1: refused: Another node of the scene is named 'tree_lod1'");
	}
	EXPECT_EQ(refused, 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: try-node-rename fy_s2_palmtree_a"));
	EXPECT_EQ(consequences, 3) << run.Lines.join('\n').toStdString();
	EXPECT_EQ(xref, 1) << run.Lines.join('\n').toStdString();
	EXPECT_EQ(shape, 1) << run.Lines.join('\n').toStdString();
	EXPECT_EQ(errors, 1) << run.Lines.join('\n').toStdString();
	EXPECT_TRUE(ended) << run.Lines.join('\n').toStdString();
	EXPECT_FALSE(run.Lines.contains("ok: quit"));
}

TEST(CUTMtledScript, closingWithUnsavedEditsAsksTheScript)
{
	CIntegrationProject project;
	project.writeObjModel("props/crate.obj");
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open props/crate.obj"
	                  << "wait-loaded"
	                  << "select-material Stone"
	                  << "edit bTwoSided true"
	                  << "close-answer cancel"
	                  << "close"
	                  << "expect-dirty yes"
	                  << "close-answer save"
	                  << "close"
	                  << "quit",
	    QStringList() << "--root" << project.root());
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_EQ(run.Lines.count("close-question: crate.obj"), 2);
	EXPECT_TRUE(run.Lines.contains("closed: no"));
	EXPECT_TRUE(run.Lines.contains("closed: yes"));
	EXPECT_TRUE(QFileInfo::exists(project.file("props/crate.obj.nel.gltf")));
}

TEST(CUTMtledScript, reviewWindowAt125Percent)
{
	CIntegrationProject project;
	project.writeObjModel("props/crate.obj");
	const QString review = reviewDir();
	const SRun run = runEditor(project.scratch(),
	    QStringList() << "open props/crate.obj"
	                  << "wait-loaded"
	                  << "select-material Wood"
	                  << "resize 1280 800"
	                  << "grab " + review + "/window_1280x800_125.png"
	                  << "resize 1920 1080"
	                  << "open-rollouts"
	                  << "grab " + review + "/window_1920x1080_125.png"
	                  << "quit",
	    QStringList() << "--root" << project.root(), "1.25");
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_EQ(QImage(review + "/window_1280x800_125.png").size(), QSize(1600, 1000));
}

// --unique-program-sources reaches the OpenGL 3 driver of the view: the line of the log about the programs of its first
// frame, which every run has once, says that the shader texts were made unique, and the view draws the model as a run
// without the option does. The test runs only with NEL_TEST_UNIQUE_PROGRAM_SOURCES=1: with the option the graphics driver
// is handed shader texts it has never seen, so each run grows the on-disk shader caches of the graphics drivers of the
// machine, which a run of the tests that nobody asked that of must not do.
TEST(CUTMtledScript, uniqueProgramSourcesReachTheOpenGl3Driver)
{
#if defined(NL_OS_WINDOWS) && defined(MTLED_BUILT_OPENGL3)
	if (qEnvironmentVariable("NEL_TEST_UNIQUE_PROGRAM_SOURCES") != "1")
		GTEST_SKIP() << "NEL_TEST_UNIQUE_PROGRAM_SOURCES is not 1: this test starts the editor with --unique-program-sources, which has the graphics "
		                "driver compile shader texts it has never seen, and each run of it grows the on-disk shader caches of the graphics drivers of "
		                "this machine. Set NEL_TEST_UNIQUE_PROGRAM_SOURCES=1 to run it";
	const QString summary = "GL3: Programs until the first buffer swap of the display";
	QImage pictures[2];
	for (int unique = 0; unique < 2; ++unique)
	{
		SCOPED_TRACE(unique ? "with --unique-program-sources" : "without the option");
		CIntegrationProject project;
		project.writeObjModel("props/crate.obj");
		const QString picture = project.scratch().filePath("view.png");
		QStringList arguments = QStringList() << "--root" << project.root() << "--driver"
		                                      << "opengl3";
		if (unique)
			arguments << "--unique-program-sources";
		const SRun run = runEditor(project.scratch(),
		    QStringList() << "open props/crate.obj"
		                  << "wait-loaded"
		                  << "grab-view " + picture
		                  << "quit",
		    arguments);
		ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
		pictures[unique] = QImage(picture);
		ASSERT_FALSE(pictures[unique].isNull());
		QFile log(project.scratch().filePath("user/nl_material_editor.log"));
		ASSERT_TRUE(log.open(QIODevice::ReadOnly)) << log.fileName().toStdString();
		QStringList said;
		for (const QString &line : QString::fromUtf8(log.readAll()).split('\n'))
		{
			if (line.contains(summary))
				said.append(line.trimmed());
		}
		ASSERT_EQ(said.size(), 1) << said.join('\n').toStdString();
		EXPECT_EQ(said[0].contains("IDriver::DiagnosticUniqueProgramSources"), unique != 0) << said[0].toStdString();
		EXPECT_FALSE(said[0].contains(" 0 shader texts compiled")) << said[0].toStdString();
	}
	// the crate in front of the background, and the same picture of it
	EXPECT_GT(foregroundPixels(pictures[0], pictures[0].pixelColor(2, 2)), 500) << "the view shows nothing of the model";
	EXPECT_EQ(differingPixels(pictures[0], pictures[1], 2), 0) << "the view draws the model otherwise with the option";
#else
	GTEST_SKIP() << "the OpenGL 3 driver in the hidden native window of the offscreen platform: a Windows build with that driver";
#endif
}
