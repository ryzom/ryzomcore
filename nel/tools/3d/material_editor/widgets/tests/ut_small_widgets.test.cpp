/**
 * \file ut_small_widgets.test.cpp
 * \brief Tests of the small shared widgets: CElidedLabel, CGroupBox and CSplitToolButton.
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

#include <QAction>
#include <QCoreApplication>
#include <QMenu>
#include <QTimer>

#include "test_support.h"
#include "widgets/elided_controls.h"
#include "widgets/elided_label.h"
#include "widgets/group_box.h"
#include "widgets/split_tool_button.h"

using namespace NLMTLUI;

TEST(CUTMtlSmallWidgets, elidedLabelCutsAtItsWidth)
{
	CElidedLabel label(QStringLiteral("Reflectivity fresnel (bias/scale/power)"));
	const int full = label.sizeHint().width();
	ASSERT_GT(full, 60);

	label.resize(full, label.sizeHint().height());
	EXPECT_FALSE(label.isElided());
	EXPECT_EQ(label.text(), label.displayedText());

	label.resize(full / 2, label.sizeHint().height());
	EXPECT_TRUE(label.isElided());
	EXPECT_LT(label.displayedText().size(), label.text().size());
	EXPECT_TRUE(label.displayedText().endsWith(QChar(0x2026)) || label.displayedText().endsWith(QStringLiteral("...")));
	EXPECT_EQ(full, label.sizeHint().width()) << "the size hint is the whole text whatever the width is";
	EXPECT_LT(label.minimumSizeHint().width(), full / 2);
}

TEST(CUTMtlSmallWidgets, elidedLabelTextChange)
{
	CElidedLabel label;
	EXPECT_EQ(0, label.sizeHint().width());
	label.setText(QStringLiteral("Ambient"));
	EXPECT_GT(label.sizeHint().width(), 0);
	EXPECT_EQ(QStringLiteral("Ambient"), label.text());
}

TEST(CUTMtlSmallWidgets, groupBoxPaintsItsCaption)
{
	CGroupBox box(QStringLiteral("Standard Lighting"));
	NLMTLTEST::prepare(&box, QSize(200, 60));
	const QImage image = box.grab().toImage();
	ASSERT_FALSE(image.isNull());
	EXPECT_EQ(QSize(200, 60), image.size());
	EXPECT_GE(box.minimumSizeHint().width(), box.fontMetrics().horizontalAdvance(box.title()));
	EXPECT_GT(box.titleHeight(), 0);
	NLMTLTEST::saveWidget(&box, QStringLiteral("group_box"));
}

TEST(CUTMtlSmallWidgets, elidedCheckBoxCutsItsText)
{
	CElidedCheckBox box(QStringLiteral("Calc reflectivity on envmap"));
	box.resize(box.sizeHint());
	EXPECT_FALSE(box.isElided());
	box.resize(80, box.sizeHint().height());
	EXPECT_TRUE(box.isElided());
	EXPECT_LT(box.minimumSizeHint().width(), box.sizeHint().width());
	box.setChecked(true);
	EXPECT_TRUE(box.isChecked()) << "still an ordinary check box";
	// cut at its end, or in its middle so that the end of the text stays
	EXPECT_EQ(box.elideMode(), Qt::ElideRight);
	EXPECT_TRUE(box.shownText().startsWith(QStringLiteral("Calc")));
	EXPECT_FALSE(box.shownText().endsWith(QStringLiteral("map")));
	box.setElideMode(Qt::ElideMiddle);
	EXPECT_TRUE(box.shownText().startsWith(QStringLiteral("Ca")));
	EXPECT_TRUE(box.shownText().endsWith(QStringLiteral("ap"))) << box.shownText().toStdString();
	EXPECT_LT(box.shownText().size(), box.text().size());
	box.resize(box.sizeHint());
	EXPECT_EQ(box.shownText(), box.text());
	box.resize(80, box.sizeHint().height());
	NLMTLTEST::saveWidget(&box, QStringLiteral("elided_check_box"));
}

TEST(CUTMtlSmallWidgets, elidedPushButtonCutsItsText)
{
	CElidedPushButton button(QStringLiteral("Setup Alpha Additive"));
	button.resize(button.sizeHint());
	EXPECT_FALSE(button.isElided());
	button.resize(60, button.sizeHint().height());
	EXPECT_TRUE(button.isElided());
	EXPECT_LT(button.minimumSizeHint().width(), button.sizeHint().width());
	int clicks = 0;
	QObject::connect(&button, &QPushButton::clicked, [&clicks]() { ++clicks; });
	button.click();
	EXPECT_EQ(1, clicks);
}

// A split tool button follows its action as any tool button does, until its menu is said to be reachable: then the
// button stays enabled while the action is disabled, its face takes no click, and its arrow opens the menu
TEST(CUTMtlSmallWidgets, splitToolButtonKeepsItsMenuWhileItsActionIsDisabled)
{
	QWidget host;
	QAction action(QStringLiteral("Play"), &host);
	action.setCheckable(true);
	int triggered = 0;
	QObject::connect(&action, &QAction::triggered, [&triggered]() { ++triggered; });
	QMenu menu(&host);
	QAction *check = menu.addAction(QStringLiteral("Water"));
	check->setCheckable(true);
	CSplitToolButton button(&host);
	button.setMenu(&menu);
	button.setDefaultAction(&action);
	NLMTLTEST::prepare(&button, QSize(64, 28));
	const QRect arrow = button.menuArrowRect();
	ASSERT_TRUE(arrow.isValid());
	ASSERT_TRUE(button.rect().contains(arrow));
	const QPoint onFace(arrow.left() / 2, button.height() / 2);
	ASSERT_FALSE(arrow.contains(onFace));
	// opens the menu by a press on the arrow, and says whether it came up (the press returns when the menu is closed)
	const auto arrowOpensTheMenu = [&]() {
		bool opened = false;
		QTimer::singleShot(0, &menu, [&]() {
			opened = menu.isVisible();
			menu.close();
		});
		NLMTLTEST::mousePress(&button, arrow.center());
		NLMTLTEST::mouseRelease(&button, arrow.center());
		QCoreApplication::processEvents();
		return opened;
	};

	// the action enabled: a tool button
	EXPECT_TRUE(button.isEnabled());
	EXPECT_FALSE(button.faceDisabled());
	NLMTLTEST::mousePress(&button, onFace);
	NLMTLTEST::mouseRelease(&button, onFace);
	EXPECT_EQ(1, triggered);
	EXPECT_TRUE(action.isChecked());
	action.setChecked(false);
	EXPECT_TRUE(arrowOpensTheMenu());

	// the action disabled: the whole button with it, as a QToolButton does
	action.setEnabled(false);
	EXPECT_FALSE(button.isEnabled());
	EXPECT_FALSE(button.faceDisabled());

	// its menu reachable: the button is enabled for its arrow, the face is that of a disabled button
	button.setMenuReachable(true);
	EXPECT_TRUE(button.isEnabled());
	EXPECT_TRUE(button.faceDisabled());
	// (every change of the action makes a QToolButton take the action's enabled state again)
	action.setToolTip(QStringLiteral("Nothing to play"));
	action.setChecked(false);
	EXPECT_TRUE(button.isEnabled());
	EXPECT_TRUE(button.faceDisabled());
	triggered = 0;
	NLMTLTEST::mousePress(&button, onFace);
	EXPECT_FALSE(button.isDown()) << "the face of a disabled action is pressed";
	NLMTLTEST::mouseRelease(&button, onFace);
	EXPECT_EQ(0, triggered);
	EXPECT_FALSE(action.isChecked());
	EXPECT_TRUE(arrowOpensTheMenu());
	// the face is drawn as that of a disabled button: not as the same button with its action enabled
	const QImage greyed = button.grab().toImage();
	action.setEnabled(true);
	EXPECT_FALSE(button.faceDisabled());
	const QImage live = button.grab().toImage();
	EXPECT_NE(greyed, live);
	NLMTLTEST::saveImage(greyed, QStringLiteral("split_tool_button_face_disabled"));
	NLMTLTEST::saveImage(live, QStringLiteral("split_tool_button"));

	// the menu no longer reachable: disabled with its action again
	action.setEnabled(false);
	EXPECT_TRUE(button.isEnabled());
	button.setMenuReachable(false);
	EXPECT_FALSE(button.isEnabled());
	action.setEnabled(true);
	EXPECT_TRUE(button.isEnabled());
}

// The greyed face takes no press of any kind, not that of the mouse alone: click(), which the press action of the
// accessible interface calls, and the Space key. A tool button triggers its default action from nextCheckState() without
// asking whether the action is enabled. Qt 6 ignores the trigger of an action that setEnabled(false) disabled, Qt 5.15 does
// not; neither ignores the one of an action disabled otherwise, so the action of this test is disabled by being made
// invisible: the press itself is seen under either Qt
TEST(CUTMtlSmallWidgets, splitToolButtonFaceTakesNoPressWhileItsActionIsDisabled)
{
	QWidget host;
	QAction action(QStringLiteral("Play"), &host);
	action.setCheckable(true);
	int triggered = 0;
	QObject::connect(&action, &QAction::triggered, [&triggered]() { ++triggered; });
	QMenu menu(&host);
	menu.addAction(QStringLiteral("Water"));
	CSplitToolButton button(&host);
	button.setMenu(&menu);
	button.setDefaultAction(&action);
	button.setMenuReachable(true);
	NLMTLTEST::prepare(&button, QSize(64, 28));
	int pressed = 0, clicked = 0;
	QObject::connect(&button, &QAbstractButton::pressed, [&pressed]() { ++pressed; });
	QObject::connect(&button, &QAbstractButton::clicked, [&clicked]() { ++clicked; });

	// the action enabled: click() and the Space key press the face
	button.click();
	EXPECT_EQ(1, triggered);
	EXPECT_TRUE(action.isChecked());
	button.setFocus();
	NLMTLTEST::keyClick(&button, Qt::Key_Space);
	EXPECT_EQ(2, triggered);
	EXPECT_FALSE(action.isChecked());
	EXPECT_EQ(2, pressed);
	EXPECT_EQ(2, clicked);

	// disabled without setEnabled(false): the button stays for its menu, and no press of the face reaches the action
	action.setVisible(false);
	ASSERT_FALSE(action.isEnabled());
	ASSERT_TRUE(button.isEnabled());
	ASSERT_TRUE(button.faceDisabled());
	triggered = pressed = clicked = 0;
	button.click();
	EXPECT_EQ(0, triggered) << "click() on the greyed face triggered the action";
	EXPECT_FALSE(action.isChecked());
	button.setFocus();
	NLMTLTEST::keyClick(&button, Qt::Key_Space);
	EXPECT_EQ(0, triggered) << "the Space key on the greyed face triggered the action";
	EXPECT_FALSE(action.isChecked());
	EXPECT_FALSE(button.isDown());
	// the keys do not press the face at all: it is not drawn down, and says no click
	EXPECT_EQ(1, pressed) << "click() says its press; the Space key says none on the greyed face";
	EXPECT_EQ(1, clicked);

	// disabled by setEnabled(false), as the window disables Play: the same
	action.setVisible(true);
	action.setEnabled(false);
	ASSERT_TRUE(button.faceDisabled());
	triggered = pressed = clicked = 0;
	button.click();
	NLMTLTEST::keyClick(&button, Qt::Key_Space);
	EXPECT_EQ(0, triggered);
	EXPECT_FALSE(action.isChecked());
	EXPECT_EQ(1, pressed);

	// enabled again: the face takes its presses
	action.setEnabled(true);
	EXPECT_FALSE(button.faceDisabled());
	NLMTLTEST::keyClick(&button, Qt::Key_Space);
	EXPECT_EQ(1, triggered);
	EXPECT_TRUE(action.isChecked());
}
