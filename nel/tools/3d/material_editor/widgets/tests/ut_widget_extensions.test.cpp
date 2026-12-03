/**
 * \file ut_widget_extensions.test.cpp
 * \brief Tests of what the Material panel needs from the widgets: the kind switch and the placement
 * triangle of the map button, rollouts that take a wider panel's width, collapsed rows.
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

#include <gtest/gtest.h>

#include <memory>

#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QPushButton>

#include "test_rollouts.h"
#include "test_support.h"
#include "widgets/map_button.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

QAction *actionOf(QMenu *menu, const QString &text)
{
	for (QAction *action : menu->actions())
	{
		if (action->text() == text)
			return action;
	}
	return nullptr;
}

} // namespace

TEST(CUTMtlMapButtonKind, theKindEntriesFollowWhatTheApplicationSays)
{
	CMapButton button;
	button.setMap(QStringLiteral("Map #1"), QStringLiteral("wall.tga"), QStringLiteral("C:/graphics/wall.tga"));
	// another kind of map: no entries
	std::unique_ptr<QMenu> menu(button.createMenu());
	EXPECT_EQ(actionOf(menu.get(), QStringLiteral("Bitmap")), nullptr);

	button.setKind(CMapButton::KindBitmap, true);
	menu.reset(button.createMenu());
	QAction *bitmap = actionOf(menu.get(), QStringLiteral("Bitmap"));
	QAction *multi = actionOf(menu.get(), QStringLiteral("Multi Bitmap"));
	ASSERT_TRUE(bitmap && multi);
	EXPECT_TRUE(bitmap->isChecked());
	EXPECT_FALSE(bitmap->isEnabled()) << "the kind it has already";
	EXPECT_TRUE(multi->isEnabled());
	QList<bool> asked;
	QObject::connect(&button, &CMapButton::kindRequested, [&asked](bool toMulti) { asked.append(toMulti); });
	multi->trigger();
	ASSERT_EQ(asked.size(), 1);
	EXPECT_TRUE(asked[0]);

	// the backend cannot convert: both disabled, with the reason
	button.setKind(CMapButton::KindMultiBitmap, false, QStringLiteral("not in this file version"));
	menu.reset(button.createMenu());
	bitmap = actionOf(menu.get(), QStringLiteral("Bitmap"));
	multi = actionOf(menu.get(), QStringLiteral("Multi Bitmap"));
	ASSERT_TRUE(bitmap && multi);
	EXPECT_TRUE(multi->isChecked());
	EXPECT_FALSE(bitmap->isEnabled());
	EXPECT_EQ(bitmap->toolTip(), QStringLiteral("not in this file version"));
}

TEST(CUTMtlMapButtonKind, theTriangleOpensThePlacementAndSelectsNothing)
{
	QWidget window;
	CMapButton *button = new CMapButton(&window);
	button->setGeometry(0, 0, 160, 24);
	button->setMap(QStringLiteral("Map #1"), QStringLiteral("wall.tga"));
	int selects = 0;
	QList<bool> expanded;
	QObject::connect(button, &CMapButton::selectRequested, [&selects]() { ++selects; });
	QObject::connect(button, &CMapButton::expandedChanged, [&expanded](bool open) { expanded.append(open); });

	EXPECT_TRUE(button->expanderRect().isEmpty()) << "no triangle until the application asks for one";
	button->setExpandable(true);
	const QRect triangle = button->expanderRect();
	ASSERT_FALSE(triangle.isEmpty());
	EXPECT_LT(triangle.right(), 40);

	mousePress(button, triangle.center());
	mouseRelease(button, triangle.center());
	EXPECT_EQ(selects, 0);
	ASSERT_EQ(expanded.size(), 1);
	EXPECT_TRUE(expanded[0]);
	EXPECT_TRUE(button->isExpanded());
	mousePress(button, triangle.center());
	mouseRelease(button, triangle.center());
	EXPECT_FALSE(button->isExpanded());

	// the rest of the button still asks for a texture
	mousePress(button, QPoint(100, 12));
	mouseRelease(button, QPoint(100, 12));
	EXPECT_EQ(selects, 1);
	EXPECT_EQ(expanded.size(), 2);

	// not expandable any more: closed
	button->setExpanded(true);
	button->setExpandable(false);
	EXPECT_FALSE(button->isExpanded());
	button->setExpanded(true);
	EXPECT_FALSE(button->isExpanded()) << "a button without a triangle cannot be open";
}

TEST(CUTMtlRolloutLayoutWidth, aFillingPanelTakesTheWidthItIsGiven)
{
	QWidget panel;
	CRolloutLayout *layout = new CRolloutLayout(&panel, 1.0);
	buildNelMaterial(layout);
	layout->setFillWidth(true);
	EXPECT_TRUE(layout->hasHeightForWidth());
	EXPECT_EQ(layout->minimumSize().width(), CRolloutLayout::LegacyWidth) << "never narrower than the legacy rollout";

	panel.resize(CRolloutLayout::LegacyWidth, layout->heightForWidth(CRolloutLayout::LegacyWidth));
	layout->activate();
	layout->setGeometry(QRect(0, 0, CRolloutLayout::LegacyWidth, layout->heightForWidth(CRolloutLayout::LegacyWidth)));
	const QRect narrow = layout->placement(QStringLiteral("btSetAlphaAdd")).ControlRect;
	const int narrowHeight = layout->heightForWidth(CRolloutLayout::LegacyWidth);

	const int wide = 460;
	layout->setGeometry(QRect(0, 0, wide, layout->heightForWidth(wide)));
	const QRect wider = layout->placement(QStringLiteral("btSetAlphaAdd")).ControlRect;
	EXPECT_GT(wider.width(), narrow.width() + 30);
	EXPECT_LE(wider.right(), wide);
	EXPECT_LE(layout->heightForWidth(wide), narrowHeight) << "a wider panel is never taller";

	// narrower than the legacy rollout: laid out at the legacy width
	layout->setGeometry(QRect(0, 0, 200, narrowHeight));
	EXPECT_EQ(layout->placement(QStringLiteral("btSetAlphaAdd")).ControlRect, narrow);

	// the fixed mode is the old one
	layout->setFillWidth(false);
	EXPECT_FALSE(layout->hasHeightForWidth());
}

TEST(CUTMtlRolloutLayoutWidth, aCollapsedRowLeavesTheArrangement)
{
	QWidget panel;
	CRolloutLayout *layout = new CRolloutLayout(&panel, 1.0);
	layout->addCheckBox(QStringLiteral("first"), QStringLiteral("First"));
	QLabel *extra = new QLabel(QStringLiteral("a panel under the first row"));
	extra->setMinimumHeight(60);
	layout->addWidget(QStringLiteral("extra"), extra);
	layout->addCheckBox(QStringLiteral("second"), QStringLiteral("Second"));
	const int open = layout->sizeHint().height();
	const int secondOpen = layout->placement(QStringLiteral("second")).Rect.top();

	layout->setCollapsed(QStringLiteral("extra"), true);
	EXPECT_TRUE(layout->isCollapsed(QStringLiteral("extra")));
	EXPECT_TRUE(extra->isHidden());
	EXPECT_LT(layout->sizeHint().height(), open - 50);
	EXPECT_EQ(layout->placement(QStringLiteral("extra")).Id, QString()) << "no placement while collapsed";
	EXPECT_LT(layout->placement(QStringLiteral("second")).Rect.top(), secondOpen - 50);
	EXPECT_EQ(layout->rowCount(), 2);

	layout->setCollapsed(QStringLiteral("extra"), false);
	EXPECT_FALSE(extra->isHidden());
	EXPECT_EQ(layout->sizeHint().height(), open);
	EXPECT_EQ(layout->placement(QStringLiteral("second")).Rect.top(), secondOpen);
	EXPECT_FALSE(layout->isCollapsed(QStringLiteral("nothing")));
}

TEST(CUTMtlRolloutStackWidth, rolloutsFillTheStackUpToTheirMaximum)
{
	CRolloutStack stack;
	stack.setFillWidth(true);
	stack.setMaximumContentWidth(420);
	QWidget *content = new QWidget;
	CRolloutLayout *layout = new CRolloutLayout(content, 1.0);
	layout->setFillWidth(true);
	buildBasicParameters(layout);
	CRollout *rollout = stack.addRollout(QStringLiteral("NeL Basic Parameters"), content, true);
	EXPECT_TRUE(rollout->fillWidth());

	stack.resize(380, 400);
	stack.show();
	QCoreApplication::processEvents();
	EXPECT_GT(content->width(), CRolloutLayout::LegacyWidth);
	EXPECT_LE(content->width(), 380);

	stack.resize(900, 400);
	QCoreApplication::processEvents();
	EXPECT_LE(rollout->width(), 420);
	EXPECT_GE(content->width(), 400);

	// the content keeps the legacy minimum in a narrow stack (the stack scrolls)
	stack.resize(250, 400);
	QCoreApplication::processEvents();
	EXPECT_GE(content->width(), CRolloutLayout::LegacyWidth);
}
