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

#include "test_tree.h"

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
	const QList<int> columns = numbers(run.Lines, "layout: columnsSplitter ");
	ASSERT_EQ(columns.size(), 3);
	const double total = columns[0] + columns[1] + columns[2];
	EXPECT_NEAR(columns[0] / total, 0.25, 0.02);
	EXPECT_NEAR(columns[2] / total, 0.30, 0.02);
}

} // namespace

TEST(CUTMtledScript, openSelectResizeQuit)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const QString picture = testOutputDir() + "/script_window.png";
	QFile::remove(picture);
	const SRun run = runEditor(scratch,
	    QStringList() << "# a folder, its models, one of them"
	                  << "open characters/fyros"
	                  << "expect-models 4"
	                  << "list-models"
	                  << "select-model fy_hom_armor.MAX"
	                  << "resize 1280 800"
	                  << "layout"
	                  << "grab " + picture
	                  << "quit",
	    QStringList() << scratch.filePath("project/graphics"));
	ASSERT_EQ(run.ExitCode, 0) << run.Lines.join('\n').toStdString() << run.Errors.toStdString();
	EXPECT_TRUE(run.Lines.contains("ok: open characters/fyros"));
	EXPECT_TRUE(run.Lines.contains("model: fy_cape.fbx clean"));
	EXPECT_TRUE(run.Lines.contains("model: tree.obj clean"));
	EXPECT_TRUE(run.Lines.contains("model-activated: " + scratch.filePath("project/graphics/characters/fyros/fy_hom_armor.MAX")));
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
	    QStringList() << "open landscape"
	                  << "select-model missing.max"
	                  << "quit",
	    QStringList() << scratch.filePath("project/graphics"));
	EXPECT_EQ(run.ExitCode, 1);
	EXPECT_TRUE(run.Lines.contains("ok: open landscape"));
	ASSERT_FALSE(run.Lines.isEmpty());
	EXPECT_TRUE(run.Lines.last().startsWith("error: select-model missing.max"));
	EXPECT_FALSE(run.Lines.contains("ok: quit"));
}

TEST(CUTMtledScript, neverWritesIntoTheGraphicsFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const SRun run = runEditor(scratch, QStringList() << "grab " + scratch.filePath("project/graphics/shot.png"),
	    QStringList() << scratch.filePath("project/graphics"));
	EXPECT_EQ(run.ExitCode, 1);
	EXPECT_FALSE(QFileInfo::exists(scratch.filePath("project/graphics/shot.png")));
}

TEST(CUTMtledScript, layoutAtAScaleOf125Percent)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const QString picture = testOutputDir() + "/script_window_125.png";
	QFile::remove(picture);
	const SRun run = runEditor(scratch,
	    QStringList() << "open characters/fyros"
	                  << "select-model fy_hof_armor.max"
	                  << "resize 1280 800"
	                  << "layout"
	                  << "grab " + picture,
	    QStringList() << scratch.filePath("project/graphics"), "1.25");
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
