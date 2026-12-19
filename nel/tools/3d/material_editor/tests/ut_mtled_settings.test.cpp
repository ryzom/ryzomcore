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

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScreen>
#include <QSettings>
#include <QSplitter>
#include <QTabBar>

#include "editor_settings.h"
#include "project.h"
#include "test_tree.h"
#include "ui/main_window.h"
#include "widgets/tabbed_panel.h"

#include <gtest/gtest.h>

TEST(CUTMtledSettings, roundTrip)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("settings.ini");
	SViewportOptions options;
	options.Background = NLMISC::CRGBA(10, 20, 30);
	const QByteArray geometry("geometry\x01\x02\x00\xff", 12);
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		settings.setWindowGeometry(geometry);
		settings.setSplitterSizes("columns", QList<int>() << 320 << 576 << 384);
		settings.setSplitterSizes("centre", QList<int>() << 500 << 0 << 200);
		settings.setOpenFolder("C:/p1/graphics/b c");
		for (int i = 0; i < 15; ++i)
			settings.addRecentFile(QString("C:/p1/graphics/model%1.max").arg(i));
		settings.addRecentFile("C:/p1/graphics/model3.max");
		settings.setMaterialSectionOpen("notOnNode", true);
		settings.setSceneKinds(0x5);
		settings.setSceneMeshesOnly(true);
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
		EXPECT_EQ(settings.openFolder(), QString("C:/p1/graphics/b c"));
		// the most recent first, once each, as many as the menu holds
		const QStringList files = settings.recentFiles();
		ASSERT_EQ(files.size(), CEditorSettings::MaxRecentFiles);
		EXPECT_EQ(files[0], QString("C:/p1/graphics/model3.max"));
		EXPECT_EQ(files[1], QString("C:/p1/graphics/model14.max"));
		EXPECT_EQ(files.count("C:/p1/graphics/model3.max"), 1);
		EXPECT_TRUE(settings.materialSectionOpen("notOnNode", false));
		EXPECT_TRUE(settings.materialSectionOpen("onNodes", true));
		EXPECT_EQ(settings.sceneKinds(), 0x5u);
		EXPECT_TRUE(settings.sceneMeshesOnly());
		EXPECT_EQ(settings.driver(), ViewportDirect3d);
		EXPECT_TRUE(settings.viewportOptions() == options);
		EXPECT_EQ(settings.theme(), ThemeDark);

		settings.clearLayout();
		EXPECT_TRUE(settings.windowGeometry().isEmpty());
		EXPECT_TRUE(settings.splitterSizes("columns").isEmpty());
		// the files and folders are not layout
		EXPECT_EQ(settings.openFolder(), QString("C:/p1/graphics/b c"));
		EXPECT_EQ(settings.recentFiles().size(), CEditorSettings::MaxRecentFiles);
		settings.clearRecentFiles();
		EXPECT_TRUE(settings.recentFiles().isEmpty());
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
	EXPECT_TRUE(settings.recentFiles().isEmpty());
	EXPECT_TRUE(settings.openFolder().isEmpty());
	EXPECT_TRUE(settings.windowGeometry().isEmpty());
	EXPECT_FALSE(settings.materialSectionOpen("notOnNode", false)) << "'Not on a node' starts closed";
	EXPECT_FALSE(settings.sceneMeshesOnly());
}

TEST(CUTMtledSettings, unreadableValues)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("broken.ini"), QSettings::IniFormat);
	store.setValue("viewport/background", "not a colour");
	store.setValue("viewport/driver", "vulkan");
	store.setValue("view/theme", 17);
	store.setValue("view/panoplyColors", QStringList() << "user=U3" << "skin" << "=FY");
	CEditorSettings settings(&store);
	const SViewportOptions options = settings.viewportOptions();
	EXPECT_TRUE(options.Background == SViewportOptions().Background);
	EXPECT_EQ(settings.driver(), ViewportOpenGl);
	EXPECT_EQ(settings.theme(), ThemeSystem);
	EXPECT_EQ(settings.panoplyColors().size(), 1);
	EXPECT_EQ(settings.panoplyColors().value("user"), QString("U3"));
	// each value that could not be used is told once, with its key, its value and the file
	settings.viewportOptions();
	const QStringList problems = settings.takeProblems();
	EXPECT_EQ(5, problems.size()) << problems.join("\n").toStdString();
	const char *keys[] = { "viewport/background", "vulkan", "theme 17", "'skin' in 'view/panoplyColors'", "'=FY' in 'view/panoplyColors'" };
	for (const char *key : keys)
	{
		bool found = false;
		for (const QString &problem : problems)
			found = found || (problem.contains(key) && problem.contains("broken.ini"));
		EXPECT_TRUE(found) << key;
	}
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// usable values are no problem
	store.setValue("viewport/background", "#102030");
	store.remove("viewport/driver");
	store.remove("view/theme");
	store.setValue("view/panoplyColors", QStringList() << "user=U3");
	settings.panoplyColors();
	EXPECT_TRUE(settings.viewportOptions().Background == NLMISC::CRGBA(16, 32, 48));
	EXPECT_TRUE(settings.takeProblems().isEmpty());
}

// What of the scene the view shows (View > Show, the view filter): the exported shapes until set; the categories by
// their words; the two words the switch before the filter wrote mean what they meant; a word that is no category is
// said, and the view shows the exported shapes
TEST(CUTMtledSettings, theViewFilter)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("show.ini");
	const uint32 three = showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPacs);
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		EXPECT_EQ(ShowExportedOnly, settings.viewportOptions().Shown);
		SViewportOptions options = settings.viewportOptions();
		options.Shown = three;
		settings.setViewportOptions(options);
		settings.sync();
	}
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		EXPECT_EQ(three, settings.viewportOptions().Shown);
		// the values the switch Exported / Everything wrote (without a version: "exported" showed the landscape too)
		store.remove("viewport/show_version");
		store.setValue("viewport/show", "everything");
		EXPECT_EQ(ShowEverything, settings.viewportOptions().Shown);
		store.setValue("viewport/show", "exported");
		EXPECT_EQ(ShowExportedOnly, settings.viewportOptions().Shown);
		store.setValue("viewport/show", "none");
		EXPECT_EQ(0u, settings.viewportOptions().Shown);
		// a list as an ini file gives words with commas that are not quoted (as this build writes it)
		store.setValue("viewport/show_version", (int)ShowTextVersion);
		store.setValue("viewport/show", QStringList() << "exported" << "collision_interior");
		EXPECT_EQ(showBit(ShowExported) | showBit(ShowCollisionInterior), settings.viewportOptions().Shown);
		EXPECT_TRUE(settings.takeProblems().isEmpty());
		// a word that is no category
		store.setValue("viewport/show", "exported,furniture");
		EXPECT_EQ(ShowExportedOnly, settings.viewportOptions().Shown);
		const QStringList problems = settings.takeProblems();
		ASSERT_EQ(problems.size(), 1) << problems.join("\n").toStdString();
		EXPECT_TRUE(problems[0].contains("'furniture'") && problems[0].contains("show.ini") && problems[0].contains("View > Show")) << problems[0].toStdString();
		// every category is written as the word, so that a category of a later version is shown too
		SViewportOptions options = settings.viewportOptions();
		options.Shown = ShowEverything;
		settings.setViewportOptions(options);
		EXPECT_EQ(QString("everything"), store.value("viewport/show").toString());
	}
}

// The level of detail the view draws: the settings keep finest or distance; a numbered level is of the session, so the key keeps
// what it had; a word that is neither is said, and the view shows the finest level until one is chosen
TEST(CUTMtledSettings, theLodLevel)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("lod.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);
	EXPECT_EQ(LodFinest, settings.viewportOptions().Lod) << "finest until one is chosen";
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	SViewportOptions options = settings.viewportOptions();
	options.Lod = LodByDistance;
	settings.setViewportOptions(options);
	EXPECT_EQ(QString("distance"), store.value("viewport/lod").toString());
	EXPECT_EQ(LodByDistance, settings.viewportOptions().Lod);
	// a numbered level is not written: the key keeps what it had
	options.Lod = 3;
	settings.setViewportOptions(options);
	EXPECT_EQ(QString("distance"), store.value("viewport/lod").toString());
	EXPECT_EQ(LodByDistance, settings.viewportOptions().Lod);
	options.Lod = LodFinest;
	settings.setViewportOptions(options);
	EXPECT_EQ(QString("finest"), store.value("viewport/lod").toString());
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// a word the build does not write, a level number among them
	store.setValue("viewport/lod", "level_3");
	EXPECT_EQ(LodFinest, settings.viewportOptions().Lod);
	QStringList problems = settings.takeProblems();
	ASSERT_EQ(1, problems.size()) << problems.join('\n').toStdString();
	EXPECT_TRUE(problems[0].startsWith("Settings: the LOD level 'level_3' in '")) << problems[0].toStdString();
	EXPECT_TRUE(problems[0].contains("is not one of finest, distance; the view shows the finest level until one is chosen")) << problems[0].toStdString();
	store.setValue("viewport/lod", "3");
	EXPECT_EQ(LodFinest, settings.viewportOptions().Lod);
	EXPECT_EQ(1, settings.takeProblems().size());
}

// The words of the view filter are written with the version of the set of boxes they are for. A value an older build
// wrote has none: its one box "portals" was the portals and the clusters, and is read as both, so that who had it
// checked still sees the clusters; a box that did not exist then is unchecked; the two presets are whole. A value of
// this version is read word for word. A version the build does not know is said
TEST(CUTMtledSettings, theViewFilterOfAnOlderBuild)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("show_old.ini");
	QSettings store(file, QSettings::IniFormat);
	CEditorSettings settings(&store);
	// as the build before the Clusters box wrote it: no version
	store.setValue("viewport/show", "exported,lights,portals");
	ASSERT_FALSE(store.contains("viewport/show_version"));
	// (and the box of the exported shapes showed the landscape zones until version 3, and no box drew the particle systems, which the
	// game draws with its shapes, until version 4)
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPortals) | showBit(ShowClusters) | showBit(ShowZones) | showBit(ShowParticles),
	    settings.viewportOptions().Shown);
	store.setValue("viewport/show", "exported,lights");
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowZones) | showBit(ShowParticles), settings.viewportOptions().Shown)
	    << "without the old box the clusters are not shown";
	store.setValue("viewport/show", "lights");
	EXPECT_EQ(showBit(ShowLights), settings.viewportOptions().Shown) << "without the box of the exported shapes the zones are not shown";
	store.setValue("viewport/show", "everything");
	EXPECT_EQ(ShowEverything, settings.viewportOptions().Shown);
	store.setValue("viewport/show", "exported");
	EXPECT_EQ(ShowExportedOnly, settings.viewportOptions().Shown);
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// the same words with the version of this build: the portals alone, and no zones
	store.setValue("viewport/show", "exported,lights,portals");
	store.setValue("viewport/show_version", (int)ShowTextVersion);
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPortals), settings.viewportOptions().Shown);
	store.setValue("viewport/show_version", 3);
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPortals) | showBit(ShowParticles), settings.viewportOptions().Shown);
	store.setValue("viewport/show_version", 2);
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPortals) | showBit(ShowZones) | showBit(ShowParticles), settings.viewportOptions().Shown);
	store.setValue("viewport/show_version", 1);
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowLights) | showBit(ShowPortals) | showBit(ShowClusters) | showBit(ShowZones) | showBit(ShowParticles),
	    settings.viewportOptions().Shown);
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// written by this build: with its version, and read back as written
	{
		SViewportOptions options = settings.viewportOptions();
		options.Shown = showBit(ShowExported) | showBit(ShowPortals);
		settings.setViewportOptions(options);
		EXPECT_EQ((int)ShowTextVersion, store.value("viewport/show_version").toInt());
		EXPECT_EQ(showBit(ShowExported) | showBit(ShowPortals), settings.viewportOptions().Shown);
		options.Shown = showBit(ShowExported) | showBit(ShowClusters);
		settings.setViewportOptions(options);
		const QVariant kept = store.value("viewport/show");
		EXPECT_EQ(QString("exported,clusters"), kept.userType() == QMetaType::QStringList ? kept.toStringList().join(',') : kept.toString());
	}
	// a version this build does not know: said, and the words are read as this build writes them
	store.setValue("viewport/show", "exported,portals");
	store.setValue("viewport/show_version", 9);
	EXPECT_EQ(showBit(ShowExported) | showBit(ShowPortals), settings.viewportOptions().Shown);
	const QStringList problems = settings.takeProblems();
	ASSERT_EQ(problems.size(), 1) << problems.join("\n").toStdString();
	EXPECT_TRUE(problems[0].contains("'9'") && problems[0].contains("show_old.ini") && problems[0].contains("from 1 to 4")) << problems[0].toStdString();
}

// What moves while the animation plays (View > While Playing): on until set, kept, a value that is no switch said
TEST(CUTMtledSettings, whilePlaying)
{
	CScratchDir scratch;
	const QString file = scratch.filePath("playing.ini");
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		EXPECT_TRUE(settings.whilePlaying("water")) << "the water moves while playing until the check is taken off";
		settings.setWhilePlaying("water", false);
		settings.sync();
	}
	{
		QSettings store(file, QSettings::IniFormat);
		CEditorSettings settings(&store);
		EXPECT_FALSE(settings.whilePlaying("water"));
		store.setValue("view/whilePlaying/water", "sometimes");
		EXPECT_TRUE(settings.whilePlaying("water"));
		const QStringList problems = settings.takeProblems();
		ASSERT_EQ(problems.size(), 1) << problems.join("\n").toStdString();
		EXPECT_TRUE(problems[0].contains("view/whilePlaying/water") && problems[0].contains("sometimes")) << problems[0].toStdString();
	}
}

/// The window's layout kept by the settings and given back to the next window: CUTMtledSettings.windowLayoutRoundTrip runs it
/// in a child process of this program whose offscreen screen is 1920 by 1200 (the platform's own, 800 by 800, is narrower
/// than the least width of the window, and a restored geometry is fitted into the screen)
TEST(CUTMtledSettingsWideScreen, DISABLED_windowLayoutRoundTrip)
{
	const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
	if (screen.width() < 1600 || screen.height() < 1000)
		GTEST_SKIP() << "runs in a child process with a screen of 1920 by 1200 (CUTMtledSettings.windowLayoutRoundTrip), not on a screen of "
		             << screen.width() << " by " << screen.height();
	CScratchDir scratch;
	makeTestProject(scratch);
	const CProject project = CProject::stated(scratch.filePath("project"), QString());
	ASSERT_TRUE(project.isValid()) << project.problem().toStdString();
	QSettings store(scratch.filePath("window.ini"), QSettings::IniFormat);
	CEditorSettings settings(&store);

	// a size that fits the screen, which a restored geometry is kept inside, wider and higher than the least size of the window
	QList<int> columns, upper, materials;
	int bottom = 0;
	{
		CMainWindow window(&settings, ViewportOpenGl);
		window.setProject(project);
		window.resize(1100, 640);
		window.show();
		QApplication::processEvents();
		ASSERT_GT(1100, window.minimumSizeHint().width());
		ASSERT_GT(640, window.minimumSizeHint().height());
		ASSERT_EQ(window.size(), QSize(1100, 640));
		// the panel at the right wider than it starts, the left panel wider, the panel of the tabs lower, on its Messages tab;
		// then Multi/Sub-Object beside the samples, narrower than its share
		window.columnsSplitter()->setSizes(QList<int>() << 640 << 440);
		QApplication::processEvents();
		window.upperSplitter()->setSizes(QList<int>() << 300 << 340);
		const int rows = window.bottomSplitter()->height() - window.bottomSplitter()->handleWidth();
		window.bottomSplitter()->setSizes(QList<int>() << rows - 170 << 170);
		QApplication::processEvents();
		window.setMultiSubVisible(true);
		QApplication::processEvents();
		const int samples = window.materialsSplitter()->width() - window.materialsSplitter()->handleWidth();
		window.materialsSplitter()->setSizes(QList<int>() << samples - 225 << 225);
		QApplication::processEvents();
		window.showBottomTab(CMainWindow::BottomMessages);
		QApplication::processEvents();
		columns = window.columnsSplitter()->sizes();
		upper = window.upperSplitter()->sizes();
		materials = QList<int>() << samples - 225 << 225;
		bottom = window.bottomTabsPanel()->height();
		EXPECT_EQ(bottom, 170);
		window.close();
	}
	EXPECT_FALSE(settings.windowGeometry().isEmpty());
	EXPECT_EQ(settings.splitterSizes("columns"), columns);
	EXPECT_EQ(settings.splitterSizes("upper"), upper);
	EXPECT_EQ(settings.splitterSizes("materials"), materials);
	EXPECT_EQ(settings.bottomPanelHeight(), bottom);
	EXPECT_EQ(settings.panelTab("bottom"), QString("messages"));
	EXPECT_TRUE(settings.bottomPanelShown());

	{
		CMainWindow window(&settings, ViewportOpenGl);
		window.setProject(project);
		window.show();
		QApplication::processEvents();
		EXPECT_EQ(window.width(), 1100);
		EXPECT_EQ(window.height(), 640);
		EXPECT_EQ(window.columnsSplitter()->sizes(), columns);
		EXPECT_EQ(window.upperSplitter()->sizes(), upper);
		EXPECT_EQ(window.bottomTabsPanel()->height(), bottom);
		EXPECT_EQ(window.bottomTabs()->currentIndex(), (int)CMainWindow::BottomMessages);
		EXPECT_TRUE(window.isBottomPanelShown());
		// Multi/Sub-Object comes at the width it was left at
		window.showBottomTab(CMainWindow::BottomMaterials);
		window.setMultiSubVisible(true);
		QApplication::processEvents();
		EXPECT_EQ(window.materialsSplitter()->sizes(), materials);
		window.close();
	}
}

/// The window's layout round trip on a screen wider than the window: CUTMtledSettingsWideScreen in a child process of this
/// program, whose offscreen platform takes its screen from a file in the child's working folder
TEST(CUTMtledSettings, windowLayoutRoundTrip)
{
	CScratchDir scratch;
	QFile config(scratch.filePath("offscreen_screen.json"));
	ASSERT_TRUE(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
	config.write("{ \"screens\": [ { \"name\": \"OffscreenScreen\", \"x\": 0, \"y\": 0, \"width\": 1920, \"height\": 1200, \"logicalDpi\": 96, "
	             "\"logicalBaseDpi\": 96, \"dpr\": 1 } ] }\n");
	config.close();
	QProcess child;
	QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
	environment.insert("MTLED_TEST_OFFSCREEN_CONFIG", "offscreen_screen.json");
	child.setProcessEnvironment(environment);
	child.setWorkingDirectory(scratch.path());
	child.setProcessChannelMode(QProcess::MergedChannels);
	child.start(QCoreApplication::applicationFilePath(), QStringList() << "--gtest_filter=CUTMtledSettingsWideScreen.*" << "--gtest_also_run_disabled_tests");
	ASSERT_TRUE(child.waitForStarted(30000)) << child.errorString().toStdString();
	if (!child.waitForFinished(120000))
	{
		child.kill();
		child.waitForFinished(5000);
		FAIL() << "the child did not finish in 2 minutes: " << QString::fromUtf8(child.readAll()).toStdString();
	}
	const QString output = QString::fromUtf8(child.readAll());
	EXPECT_EQ(child.exitStatus(), QProcess::NormalExit) << output.toStdString();
	EXPECT_EQ(child.exitCode(), 0) << output.toStdString();
	EXPECT_TRUE(output.contains("[  PASSED  ] 1 test")) << output.toStdString();
	EXPECT_FALSE(output.contains("SKIPPED")) << output.toStdString();
}

// What the window before the tabbed panels kept (three columns, Scene above Materials at the left, Multi/Sub-Object under the
// view, the Messages and Log tabs closed under the view) starts the window in the layout of settings never used: a list of sizes
// of another number of parts is not taken, the keys of the panels that went are dropped, and nothing is complained about
TEST(CUTMtledSettings, theSettingsOfTheWindowBeforeTheTabbedPanelsStartTheWindow)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	QSettings store(scratch.filePath("old.ini"), QSettings::IniFormat);
	store.setValue("splitters/columns", QVariantList() << 150 << 400 << 210);
	store.setValue("splitters/sceneMaterials", QVariantList() << 300 << 200);
	store.setValue("splitters/centre", QVariantList() << 300 << 40 << 160);
	store.setValue("splitters/bottomPanelHeight", 120);
	store.setValue("view/bottomPanel/shown", false);
	store.setValue("view/bottomPanel/tab", 1);
	store.sync();
	CEditorSettings settings(&store);
	EXPECT_FALSE(store.contains("splitters/sceneMaterials"));
	EXPECT_FALSE(store.contains("splitters/bottomPanelHeight"));
	EXPECT_FALSE(store.contains("view/bottomPanel/shown"));
	EXPECT_FALSE(store.contains("view/bottomPanel/tab"));
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	EXPECT_TRUE(settings.bottomPanelShown());
	EXPECT_EQ(settings.bottomPanelHeight(), 0);
	EXPECT_TRUE(settings.panelTab("bottom").isEmpty());

	QList<int> columns, upper, rows;
	{
		// settings never used
		QSettings fresh(scratch.filePath("fresh.ini"), QSettings::IniFormat);
		CEditorSettings never(&fresh);
		CMainWindow window(&never, ViewportOpenGl);
		// (a size the window takes: wider and higher than its least size)
		window.resize(1000, 600);
		window.show();
		QApplication::processEvents();
		ASSERT_EQ(window.size(), QSize(1000, 600));
		columns = window.columnsSplitter()->sizes();
		upper = window.upperSplitter()->sizes();
		rows = window.bottomSplitter()->sizes();
		window.close();
	}
	CMainWindow window(&settings, ViewportOpenGl);
	window.resize(1000, 600);
	window.show();
	QApplication::processEvents();
	ASSERT_EQ(window.size(), QSize(1000, 600));
	EXPECT_EQ(window.columnsSplitter()->sizes(), columns);
	EXPECT_EQ(window.upperSplitter()->sizes(), upper);
	EXPECT_EQ(window.bottomSplitter()->sizes(), rows);
	EXPECT_EQ(window.centreSplitter()->count(), 2);
	EXPECT_TRUE(window.isBottomPanelShown());
	EXPECT_EQ(window.bottomTabs()->currentIndex(), (int)CMainWindow::BottomMaterials);
	window.close();
}

TEST(CUTMtledSettings, theSettingsOfTheWindowWithBrowseAndModelsStartTheWindow)
{
	CScratchDir scratch;
	QSettings store(scratch.filePath("old.ini"), QSettings::IniFormat);
	// what the window with the Browse and Models panels left: the folder of each project, the recent project
	// roots, a left column of three panes
	QVariantMap folders;
	folders.insert("C:/p1", "C:/p1/graphics/a");
	store.setValue("browse/lastFolders", folders);
	store.setValue("project/recentRoots", QStringList() << "C:/p1" << "C:/p2");
	store.setValue("splitters/left", QVariantList() << 200 << 300 << 250);
	store.setValue("splitters/columns", QVariantList() << 250 << 300 << 210);
	store.setValue("viewport/grid", false);
	store.sync();
	CEditorSettings settings(&store);
	// the keys of the panels that went are dropped, the others kept, nothing to complain about
	EXPECT_FALSE(store.contains("browse/lastFolders"));
	EXPECT_FALSE(store.contains("project/recentRoots"));
	EXPECT_FALSE(store.contains("splitters/left"));
	EXPECT_EQ(settings.splitterSizes("columns"), QList<int>() << 250 << 300 << 210);
	EXPECT_FALSE(settings.viewportOptions().Grid);
	EXPECT_TRUE(settings.takeProblems().isEmpty());
	// the window starts with its panels shown: the left panel beside the view, the panel of the tabs under them, the panel at
	// the right (the three columns kept are of another layout and are not taken)
	CMainWindow window(&settings, ViewportOpenGl);
	// (a size the window takes: wider and higher than its least size)
	window.resize(1000, 600);
	window.show();
	QApplication::processEvents();
	ASSERT_EQ(window.size(), QSize(1000, 600));
	ASSERT_EQ(window.upperSplitter()->count(), 2);
	for (int size : window.upperSplitter()->sizes())
		EXPECT_GT(size, 50);
	ASSERT_EQ(window.columnsSplitter()->count(), 2);
	for (int size : window.columnsSplitter()->sizes())
		EXPECT_GT(size, 50);
	for (int size : window.bottomSplitter()->sizes())
		EXPECT_GT(size, 50);
	EXPECT_FALSE(window.gridAction()->isChecked());
	EXPECT_TRUE(window.recentMenu()->actions().size() <= 2) << "no recent file yet";
	window.close();
}
