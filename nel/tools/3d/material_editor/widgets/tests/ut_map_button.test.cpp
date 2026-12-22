/**
 * \file ut_map_button.test.cpp
 * \brief Tests of CMapButton: texts, click, error state, menu, dropped files.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#include <gtest/gtest.h>

#include <memory>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDir>
#include <QDropEvent>
#include <QFileInfo>
#include <QMenu>
#include <QMimeData>
#include <QUrl>
#include <QVBoxLayout>

#include "test_support.h"
#include "widgets/map_button.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

/// Sends the enter and the drop of a drag to the button; \return true when the button took the drop
bool dropOn(CMapButton *button, const QMimeData *data)
{
	QDragEnterEvent enter(QPoint(5, 5), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(button, &enter);
	if (!enter.isAccepted())
		return false;
	QDropEvent drop(QPointF(5, 5), Qt::CopyAction, data, Qt::LeftButton, Qt::NoModifier);
	QApplication::sendEvent(button, &drop);
	return drop.isAccepted();
}

QAction *actionNamed(QMenu *menu, const QString &text)
{
	for (QAction *action : menu->actions())
		if (action->text() == text)
			return action;
	return nullptr;
}

} // namespace

TEST(CUTMtlMapButton, showsNoneUntilItHasAMap)
{
	CMapButton button;
	EXPECT_TRUE(button.isNone());
	EXPECT_EQ(QStringLiteral("None"), button.displayText());
	EXPECT_FALSE(button.hasError());
}

TEST(CUTMtlMapButton, showsTheMapAndItsFile)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("wall_stone.png"), QStringLiteral("C:/graphics/stone/wall_stone.png"));
	EXPECT_FALSE(button.isNone());
	EXPECT_EQ(QStringLiteral("Map #1 (wall_stone.png)"), button.displayText());
	EXPECT_EQ(QStringLiteral("Map #1"), button.mapName());
	EXPECT_EQ(QStringLiteral("C:/graphics/stone/wall_stone.png"), button.file());
	EXPECT_EQ(QStringLiteral("C:/graphics/stone/wall_stone.png"), button.toolTip());

	// a map that is not a bitmap shows its class in the brackets
	button.setMap(QStringLiteral("Map #2"), QStringLiteral("NeL Multi Bitmap"));
	EXPECT_EQ(QStringLiteral("Map #2 (NeL Multi Bitmap)"), button.displayText());

	// no detail, no brackets
	button.setMap(QStringLiteral("Map #3"), QString());
	EXPECT_EQ(QStringLiteral("Map #3"), button.displayText());

	button.setNone();
	EXPECT_EQ(QStringLiteral("None"), button.displayText());
	EXPECT_TRUE(button.file().isEmpty());
}

TEST(CUTMtlMapButton, hintIsTheTooltipOfAnEmptyButton)
{
	CMapButton button;
	button.setHint(QStringLiteral("Select the texture 1"));
	EXPECT_EQ(QStringLiteral("Select the texture 1"), button.toolTip());
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("a.png"), QStringLiteral("/x/a.png"));
	EXPECT_EQ(QStringLiteral("/x/a.png"), button.toolTip());
	button.setNone();
	EXPECT_EQ(QStringLiteral("Select the texture 1"), button.toolTip());
}

TEST(CUTMtlMapButton, clickRequestsTheSelection)
{
	CMapButton button;
	button.resize(160, 24);
	int requests = 0;
	QObject::connect(&button, &CMapButton::selectRequested, [&requests]() { ++requests; });
	mousePress(&button, QPoint(20, 10));
	mouseRelease(&button, QPoint(20, 10));
	EXPECT_EQ(1, requests);
	mousePress(&button, QPoint(20, 10), Qt::RightButton);
	mouseRelease(&button, QPoint(20, 10), Qt::RightButton);
	EXPECT_EQ(1, requests) << "the right button is for the menu";
}

TEST(CUTMtlMapButton, errorStateShowsTheReasonAsTheTooltip)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("wall_stone.png"), QStringLiteral("R:\\graphics\\stone\\wall_stone.png"));
	const QString reason = QStringLiteral("'R:\\graphics\\stone\\wall_stone.png' was not found in the graphics folder (looked for wall_stone with png, tga, dds, jpg); fix the path or choose the texture again");
	button.setError(reason);
	EXPECT_TRUE(button.hasError());
	EXPECT_EQ(reason, button.toolTip());
	EXPECT_EQ(QStringLiteral("Map #1 (wall_stone.png)"), button.displayText()) << "the button still says what the file is";

	button.setError(QString());
	EXPECT_FALSE(button.hasError());
	EXPECT_EQ(QStringLiteral("R:\\graphics\\stone\\wall_stone.png"), button.toolTip());
}

TEST(CUTMtlMapButton, menuOffersClearCopyPasteShowInFolder)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("wall.png"), QStringLiteral("/g/wall.png"));
	QApplication::clipboard()->setText(QStringLiteral("not a texture"));
	std::unique_ptr<QMenu> menu(button.createMenu());
	QStringList names;
	for (QAction *action : menu->actions())
		if (!action->isSeparator())
			names << action->text();
	EXPECT_EQ((QStringList() << QStringLiteral("Clear") << QStringLiteral("Copy") << QStringLiteral("Paste") << QStringLiteral("Show in Folder")), names);
	EXPECT_TRUE(actionNamed(menu.get(), QStringLiteral("Clear"))->isEnabled());
	EXPECT_TRUE(actionNamed(menu.get(), QStringLiteral("Copy"))->isEnabled());
	EXPECT_FALSE(actionNamed(menu.get(), QStringLiteral("Paste"))->isEnabled()) << "the clipboard holds no texture file";
	EXPECT_TRUE(actionNamed(menu.get(), QStringLiteral("Show in Folder"))->isEnabled());

	// an empty button can only paste
	button.setNone();
	QApplication::clipboard()->setText(QStringLiteral("/g/other.tga"));
	std::unique_ptr<QMenu> empty(button.createMenu());
	EXPECT_FALSE(actionNamed(empty.get(), QStringLiteral("Clear"))->isEnabled());
	EXPECT_FALSE(actionNamed(empty.get(), QStringLiteral("Copy"))->isEnabled());
	EXPECT_TRUE(actionNamed(empty.get(), QStringLiteral("Paste"))->isEnabled());
	EXPECT_FALSE(actionNamed(empty.get(), QStringLiteral("Show in Folder"))->isEnabled());
}

// Clear is offered only where the map can be taken out of its slot; its tooltip says why it is not
TEST(CUTMtlMapButton, clearIsOfferedWhereTheMapCanBeTakenOut)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #27"), QStringLiteral("Cube Map"));
	button.setClearable(false, QStringLiteral("The cube map is changed elsewhere."));
	std::unique_ptr<QMenu> menu(button.createMenu());
	QAction *clear = actionNamed(menu.get(), QStringLiteral("Clear"));
	EXPECT_FALSE(clear->isEnabled());
	EXPECT_EQ("The cube map is changed elsewhere.", clear->toolTip().toStdString());
	EXPECT_TRUE(menu->toolTipsVisible());
	button.setClearable(true);
	menu.reset(button.createMenu());
	EXPECT_TRUE(actionNamed(menu.get(), QStringLiteral("Clear"))->isEnabled());
	// an empty slot has nothing to clear
	button.setNone();
	menu.reset(button.createMenu());
	EXPECT_FALSE(actionNamed(menu.get(), QStringLiteral("Clear"))->isEnabled());
}

TEST(CUTMtlMapButton, menuActionsReportWhatWasAsked)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("wall.png"), QStringLiteral("/g/wall.png"));
	QStringList seen;
	QObject::connect(&button, &CMapButton::clearRequested, [&seen]() { seen << QStringLiteral("clear"); });
	QObject::connect(&button, &CMapButton::copyRequested, [&seen]() { seen << QStringLiteral("copy"); });
	QObject::connect(&button, &CMapButton::fileDropped, [&seen](const QString &path) { seen << QStringLiteral("file:") + path; });
	QObject::connect(&button, &CMapButton::showInFolderRequested, [&seen](const QString &path) { seen << QStringLiteral("show:") + path; });

	QApplication::clipboard()->clear();
	std::unique_ptr<QMenu> menu(button.createMenu());
	actionNamed(menu.get(), QStringLiteral("Clear"))->trigger();
	actionNamed(menu.get(), QStringLiteral("Copy"))->trigger();
	EXPECT_EQ(QStringLiteral("/g/wall.png"), QApplication::clipboard()->text()) << "Copy puts the file on the clipboard";
	actionNamed(menu.get(), QStringLiteral("Show in Folder"))->trigger();
	menu.reset(button.createMenu());
	EXPECT_TRUE(actionNamed(menu.get(), QStringLiteral("Paste"))->isEnabled()) << "the copied file can be pasted";
	actionNamed(menu.get(), QStringLiteral("Paste"))->trigger();

	EXPECT_EQ((QStringList() << QStringLiteral("clear") << QStringLiteral("copy") << QStringLiteral("show:/g/wall.png") << QStringLiteral("file:") + QFileInfo(QStringLiteral("/g/wall.png")).absoluteFilePath()), seen);
}

TEST(CUTMtlMapButton, droppedFileIsOffered)
{
	CScratchDir dir;
	CMapButton button;
	QStringList files;
	QObject::connect(&button, &CMapButton::fileDropped, [&files](const QString &path) { files << path; });

	QMimeData data;
	data.setUrls(QList<QUrl>() << QUrl::fromLocalFile(dir.file(QStringLiteral("wall.PNG"))));
	EXPECT_TRUE(dropOn(&button, &data));
	ASSERT_EQ(1, files.size());
	EXPECT_EQ(QFileInfo(dir.file(QStringLiteral("wall.PNG"))).absoluteFilePath(), files[0]);
	EXPECT_TRUE(QDir::isAbsolutePath(files[0]));
}

TEST(CUTMtlMapButton, otherDropsAreRefused)
{
	CScratchDir dir;
	CMapButton button;
	int dropped = 0;
	QObject::connect(&button, &CMapButton::fileDropped, [&dropped](const QString &) { ++dropped; });

	QMimeData text;
	text.setText(QStringLiteral("hello"));
	EXPECT_FALSE(dropOn(&button, &text));

	QMimeData wrongExtension;
	wrongExtension.setUrls(QList<QUrl>() << QUrl::fromLocalFile(dir.file(QStringLiteral("model.max"))));
	EXPECT_FALSE(dropOn(&button, &wrongExtension));

	QMimeData two;
	two.setUrls(QList<QUrl>() << QUrl::fromLocalFile(dir.file(QStringLiteral("a.png"))) << QUrl::fromLocalFile(dir.file(QStringLiteral("b.png"))));
	EXPECT_FALSE(dropOn(&button, &two)) << "one texture per button";

	QMimeData remote;
	remote.setUrls(QList<QUrl>() << QUrl(QStringLiteral("https://example.invalid/a.png")));
	EXPECT_FALSE(dropOn(&button, &remote));

	button.setEnabled(false);
	QMimeData good;
	good.setUrls(QList<QUrl>() << QUrl::fromLocalFile(dir.file(QStringLiteral("a.png"))));
	EXPECT_FALSE(dropOn(&button, &good)) << "a disabled button takes nothing";
	EXPECT_EQ(0, dropped);
}

TEST(CUTMtlMapButton, acceptedExtensionsCanBeChanged)
{
	CScratchDir dir;
	CMapButton button;
	EXPECT_TRUE(button.acceptedExtensions().contains(QStringLiteral("tga")));
	EXPECT_TRUE(button.acceptedExtensions().contains(QStringLiteral("dds")));
	button.setAcceptedExtensions(QStringList() << QStringLiteral("dds"));
	QMimeData png;
	png.setUrls(QList<QUrl>() << QUrl::fromLocalFile(dir.file(QStringLiteral("a.png"))));
	EXPECT_FALSE(dropOn(&button, &png));
}

TEST(CUTMtlMapButton, reviewImage)
{
	QWidget panel;
	QVBoxLayout *layout = new QVBoxLayout(&panel);
	layout->setSpacing(4);
	CMapButton *none = new CMapButton(&panel);
	CMapButton *map = new CMapButton(&panel);
	map->setMap(QStringLiteral("Map #1"), QStringLiteral("wall_stone.png"), QStringLiteral("/g/wall_stone.png"));
	CMapButton *multi = new CMapButton(&panel);
	multi->setMap(QStringLiteral("Map #2"), QStringLiteral("NeL Multi Bitmap"));
	CMapButton *error = new CMapButton(&panel);
	error->setMap(QStringLiteral("Map #3"), QStringLiteral("missing_texture_with_a_long_name_that_is_cut.png"), QStringLiteral("/g/missing.png"));
	error->setError(QStringLiteral("not found"));
	for (CMapButton *button : { none, map, multi, error })
		layout->addWidget(button);
	panel.setFixedWidth(200);
	panel.show();
	QCoreApplication::processEvents();
	saveWidget(&panel, QStringLiteral("map_buttons"));
	EXPECT_FALSE(panel.grab().isNull());
}
