/**
 * \file ut_mtled_settings.test.cpp
 * \brief The settings through a scratch QSettings file: every value, and the layout of the window.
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

#include <QApplication>
#include <QSettings>
#include <QSplitter>

#include "editor_settings.h"
#include "project.h"
#include "test_tree.h"
#include "ui/main_window.h"

#include <gtest/gtest.h>

TEST(CUTMtledSettings, roundTrip)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("settings.ini");
	SViewportOptions options;
	options.Background = NLMISC::CRGBA(10, 20, 30);
	options.KeyLight = false;
	options.KeyColor = NLMISC::CRGBA(200, 100, 50);
	options.AmbientColor = NLMISC::CRGBA(5, 6, 7);
	options.LightAzimuth = -40.f;
	options.LightElevation = 80.f;
	const QByteArray geometry("geometry\x01\x02\x00\xff", 12);
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		settings.setWindowGeometry(geometry);
		settings.setSplitterSizes("columns", QList<int>() << 320 << 576 << 384);
		settings.setSplitterSizes("centre", QList<int>() << 500 << 0 << 200);
		settings.setLastFolder("C:/p1", "C:/p1/graphics/a");
		settings.setLastFolder("C:/p2", "C:/p2/graphics/b c");
		for (int i = 0; i < 10; ++i)
			settings.addRecentRoot(QString("C:/root%1").arg(i));
		settings.addRecentRoot("C:/root3");
		settings.setDriver(ViewportDirect3d);
		settings.setViewportOptions(options);
		settings.setTheme(ThemeDark);
		settings.sync();
	}
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		EXPECT_EQ(settings.windowGeometry(), geometry);
		EXPECT_EQ(settings.splitterSizes("columns"), QList<int>() << 320 << 576 << 384);
		EXPECT_EQ(settings.splitterSizes("centre"), QList<int>() << 500 << 0 << 200);
		EXPECT_TRUE(settings.splitterSizes("left").isEmpty());
		EXPECT_EQ(settings.lastFolder("C:/p1"), QString("C:/p1/graphics/a"));
		EXPECT_EQ(settings.lastFolder("C:/p2"), QString("C:/p2/graphics/b c"));
		EXPECT_TRUE(settings.lastFolder("C:/p3").isEmpty());
		const QStringList roots = settings.recentRoots();
		ASSERT_EQ(roots.size(), CEditorSettings::MaxRecentRoots);
		EXPECT_EQ(roots[0], QString("C:/root3"));
		EXPECT_EQ(roots[1], QString("C:/root9"));
		EXPECT_EQ(roots.count("C:/root3"), 1);
		EXPECT_EQ(settings.driver(), ViewportDirect3d);
		EXPECT_TRUE(settings.viewportOptions() == options);
		EXPECT_EQ(settings.theme(), ThemeDark);

		settings.clearLayout();
		EXPECT_TRUE(settings.windowGeometry().isEmpty());
		EXPECT_TRUE(settings.splitterSizes("columns").isEmpty());
		// the folders are not layout
		EXPECT_EQ(settings.lastFolder("C:/p1"), QString("C:/p1/graphics/a"));
	}
}

TEST(CUTMtledSettings, defaults)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("empty.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	EXPECT_EQ(settings.driver(), ViewportOpenGl);
	EXPECT_EQ(settings.theme(), ThemeSystem);
	EXPECT_TRUE(settings.viewportOptions() == SViewportOptions());
	EXPECT_TRUE(settings.recentRoots().isEmpty());
	EXPECT_TRUE(settings.windowGeometry().isEmpty());
}

TEST(CUTMtledSettings, unreadableValues)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("broken.ini"), QSettings::IniFormat);
	store.setValue("viewport/background", "not a colour");
	store.setValue("viewport/driver", "vulkan");
	store.setValue("view/theme", 17);
	store.setValue("viewport/keyLight", "maybe");
	store.setValue("viewport/lightAzimuth", "north");
	store.setValue("viewport/lightElevation", 400);
	CEditorSettings settings(&store);
	const SViewportOptions options = settings.viewportOptions();
	EXPECT_TRUE(options.Background == SViewportOptions().Background);
	EXPECT_EQ(options.KeyLight, SViewportOptions().KeyLight);
	EXPECT_EQ(options.LightAzimuth, SViewportOptions().LightAzimuth);
	EXPECT_EQ(options.LightElevation, SViewportOptions().LightElevation);
	EXPECT_EQ(settings.driver(), ViewportOpenGl);
	EXPECT_EQ(settings.theme(), ThemeSystem);
	// each value that could not be used is told once, with its key, its value and the file
	settings.viewportOptions();
	const QStringList problems = settings.takeProblems();
	EXPECT_EQ(6, problems.size()) << problems.join("\n").toStdString();
	const char *keys[] = { "viewport/background", "viewport/keyLight", "viewport/lightAzimuth", "viewport/lightElevation", "vulkan", "theme 17" };
	for (const char *key : keys)
	{
		bool found = false;
		for (const QString &problem : problems)
			found = found || (problem.contains(key) && problem.contains("broken.ini"));
		EXPECT_TRUE(found) << key;
	}
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// usable values are no problem
	store.setValue("viewport/keyLight", "false");
	store.setValue("viewport/lightAzimuth", -45);
	store.setValue("viewport/lightElevation", 30);
	store.remove("viewport/background");
	store.remove("viewport/driver");
	store.remove("view/theme");
	EXPECT_FALSE(settings.viewportOptions().KeyLight);
	EXPECT_FLOAT_EQ(-45.f, settings.viewportOptions().LightAzimuth);
	EXPECT_TRUE(settings.takeProblems().isEmpty());
}

TEST(CUTMtledSettings, windowLayoutAndFolderRoundTrip)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::discover(scratch.filePath("project"), QString(), QString());
	ASSERT_TRUE(project.canBrowse());
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);

	// a size that fits the screen of the offscreen platform (800 by 800), which a restored geometry
	// is kept inside
	QList<int> columns;
	{
		CMainWindow window(&settings, ViewportOpenGl);
		window.setProject(project);
		window.resize(760, 560);
		window.show();
		QApplication::processEvents();
		ASSERT_TRUE(window.selectFolder(scratch.filePath("project/graphics/landscape")));
		window.columnsSplitter()->setSizes(QList<int>() << 200 << 270 << 280);
		QApplication::processEvents();
		columns = window.columnsSplitter()->sizes();
		window.close();
	}
	EXPECT_FALSE(settings.windowGeometry().isEmpty());
	EXPECT_EQ(settings.splitterSizes("columns"), columns);

	{
		CMainWindow window(&settings, ViewportOpenGl);
		window.setProject(project);
		window.show();
		QApplication::processEvents();
		EXPECT_EQ(window.width(), 760);
		EXPECT_EQ(window.height(), 560);
		EXPECT_EQ(window.columnsSplitter()->sizes(), columns);
		// the last folder of the project comes back
		EXPECT_EQ(window.currentFolder(), scratch.filePath("project/graphics/landscape"));
		window.close();
	}
}
