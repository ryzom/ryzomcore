/**
 * \file ut_rollout.test.cpp
 * \brief Tests of CRollout and CRolloutStack: toggling, remembered states, drag scrolling.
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

#include <map>

#include <QApplication>
#include <QPointer>
#include <QScrollBar>
#include <QSettings>

#include "test_rollouts.h"
#include "test_support.h"
#include "widgets/elided_label.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/spinner.h"

using namespace NLMTLUI;
using namespace NLMTLTEST;

namespace {

/// A state store in memory that counts what it is asked
class CMemoryStore : public IRolloutStateStore
{
public:
	bool isOpen(const QString &stack, const QString &title, bool defaultOpen) const override
	{
		++Reads;
		const std::map<QString, bool>::const_iterator it = States.find(stack + QLatin1Char('/') + title);
		return it == States.end() ? defaultOpen : it->second;
	}

	void setOpen(const QString &stack, const QString &title, bool open) override
	{
		++Writes;
		States[stack + QLatin1Char('/') + title] = open;
	}

	std::map<QString, bool> States;
	mutable int Reads = 0;
	int Writes = 0;
};

/// The panel of a rollout of the fixture, as the content of a rollout
QWidget *panelFor(const QString &title, double scale = 1.0, CRolloutLayout **layout = nullptr)
{
	return createPanel(title, scale, layout);
}

void fillStack(CRolloutStack *stack, bool open)
{
	for (const QString &title : rolloutTitles())
		stack->addRollout(title, panelFor(title), open);
}

} // namespace

TEST(CUTMtlRollout, titleClickTogglesTheBody)
{
	CRollout rollout(QStringLiteral("NeL Material"));
	rollout.setContent(panelFor(QStringLiteral("NeL Basic Parameters")));
	QList<bool> toggles;
	QObject::connect(&rollout, &CRollout::toggled, [&toggles](bool open) { toggles << open; });
	prepare(&rollout);
	EXPECT_TRUE(rollout.isOpen());
	const int openHeight = rollout.height();

	rollout.titleButton()->click();
	EXPECT_FALSE(rollout.isOpen());
	EXPECT_FALSE(rollout.body()->isVisibleTo(&rollout));
	rollout.setFixedWidth(rollout.width());
	prepare(&rollout, QSize(rollout.width(), rollout.sizeHint().height()));
	EXPECT_LT(rollout.sizeHint().height(), openHeight);
	EXPECT_EQ(rollout.titleButton()->height(), rollout.sizeHint().height()) << "closed, only the title bar is left";

	rollout.titleButton()->click();
	EXPECT_TRUE(rollout.isOpen());
	EXPECT_TRUE(rollout.body()->isVisibleTo(&rollout));
	EXPECT_EQ((QList<bool>() << false << true), toggles);

	rollout.setOpen(true);
	EXPECT_EQ(2, toggles.size()) << "no signal without a change";
}

TEST(CUTMtlRollout, contentIsOwnedAndReplaced)
{
	CRollout rollout(QStringLiteral("x"));
	QWidget *first = new QWidget;
	rollout.setContent(first);
	EXPECT_EQ(first, rollout.content());
	EXPECT_EQ(rollout.body(), first->parentWidget());
	QPointer<QWidget> guard(first);
	rollout.setContent(new QWidget);
	EXPECT_TRUE(guard.isNull()) << "the earlier content is deleted";
	EXPECT_EQ(QStringLiteral("x"), rollout.title());
	rollout.setTitle(QStringLiteral("y"));
	EXPECT_EQ(QStringLiteral("y"), rollout.title());
}

TEST(CUTMtlRolloutStack, startsAsTheDefaultSaysWithoutAStore)
{
	CRolloutStack stack;
	stack.addRollout(QStringLiteral("NeL Basic Parameters"), panelFor(QStringLiteral("NeL Basic Parameters")), true);
	stack.addRollout(QStringLiteral("NeL Material"), panelFor(QStringLiteral("NeL Material")), false);
	EXPECT_EQ(2, stack.count());
	EXPECT_TRUE(stack.rollout(QStringLiteral("NeL Basic Parameters"))->isOpen());
	EXPECT_FALSE(stack.rollout(QStringLiteral("NeL Material"))->isOpen());
	EXPECT_EQ(nullptr, stack.rollout(QStringLiteral("none")));
	EXPECT_EQ(stack.rolloutAt(1), stack.rollout(QStringLiteral("NeL Material")));
	EXPECT_EQ(nullptr, stack.rolloutAt(5));
}

TEST(CUTMtlRolloutStack, remembersTheStatePerTitleThroughTheStore)
{
	CMemoryStore store;
	{
		CRolloutStack stack;
		stack.setName(QStringLiteral("material"));
		stack.setStateStore(&store);
		fillStack(&stack, false);
		EXPECT_EQ(4, store.Reads);
		EXPECT_EQ(0, store.Writes) << "building the stack writes nothing";

		stack.rollout(QStringLiteral("NeL Textures"))->setOpen(true);
		stack.rollout(QStringLiteral("NeL Slot 1"))->titleButton()->click();
		EXPECT_EQ(2, store.Writes);
		EXPECT_TRUE(store.States[QStringLiteral("material/NeL Textures")]);
		EXPECT_TRUE(store.States[QStringLiteral("material/NeL Slot 1")]);
		stack.rollout(QStringLiteral("NeL Slot 1"))->titleButton()->click();
		EXPECT_FALSE(store.States[QStringLiteral("material/NeL Slot 1")]);
	}

	// another stack of the same name, built later (the panel for another material): the same titles, the same states
	CRolloutStack again;
	again.setName(QStringLiteral("material"));
	again.setStateStore(&store);
	fillStack(&again, false);
	EXPECT_TRUE(again.rollout(QStringLiteral("NeL Textures"))->isOpen());
	EXPECT_FALSE(again.rollout(QStringLiteral("NeL Slot 1"))->isOpen());
	EXPECT_FALSE(again.rollout(QStringLiteral("NeL Basic Parameters"))->isOpen());

	// a stack of another name does not share them
	CRolloutStack other;
	other.setName(QStringLiteral("other"));
	other.setStateStore(&store);
	fillStack(&other, false);
	EXPECT_FALSE(other.rollout(QStringLiteral("NeL Textures"))->isOpen());
}

// A rollout whose title bar shows another title for some of what it shows (the first one, for a Standard material) keeps one
// state, the one it is made with again at the next start
TEST(CUTMtlRolloutStack, theStateOfARetitledRolloutIsKept)
{
	CMemoryStore store;
	{
		CRolloutStack stack;
		stack.setName(QStringLiteral("material"));
		stack.setStateStore(&store);
		fillStack(&stack, true);
		CRollout *first = stack.rollout(QStringLiteral("NeL Basic Parameters"));
		ASSERT_TRUE(first);
		first->setTitle(QStringLiteral("Standard Material"));
		first->titleButton()->click();
		EXPECT_FALSE(first->isOpen());
		EXPECT_EQ(0u, store.States.count(QStringLiteral("material/Standard Material")));
	}
	CRolloutStack again;
	again.setName(QStringLiteral("material"));
	again.setStateStore(&store);
	fillStack(&again, true);
	EXPECT_FALSE(again.rollout(QStringLiteral("NeL Basic Parameters"))->isOpen()) << "closed when it was left";
}

TEST(CUTMtlRolloutStack, clearAndRebuildKeepsTheStates)
{
	CMemoryStore store;
	CRolloutStack stack;
	stack.setStateStore(&store);
	fillStack(&stack, true);
	stack.rollout(QStringLiteral("NeL Material"))->setOpen(false);
	stack.clear();
	EXPECT_EQ(0, stack.count());
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	fillStack(&stack, true);
	EXPECT_FALSE(stack.rollout(QStringLiteral("NeL Material"))->isOpen());
	EXPECT_TRUE(stack.rollout(QStringLiteral("NeL Textures"))->isOpen());
}

TEST(CUTMtlRolloutStack, settingsStoreWritesOneKeyPerStackAndTitle)
{
	CScratchDir dir;
	const QString path = dir.file(QStringLiteral("states.ini"));
	{
		QSettings settings(path, QSettings::IniFormat);
		CSettingsRolloutStateStore store(&settings);
		EXPECT_TRUE(store.isOpen(QStringLiteral("material"), QStringLiteral("NeL Slot 1"), true));
		EXPECT_FALSE(store.isOpen(QStringLiteral("material"), QStringLiteral("NeL Slot 1"), false));
		store.setOpen(QStringLiteral("material"), QStringLiteral("NeL Slot 1"), false);
		store.setOpen(QStringLiteral("material"), QStringLiteral("A/B"), true);
		settings.sync();
	}
	QSettings settings(path, QSettings::IniFormat);
	CSettingsRolloutStateStore store(&settings);
	EXPECT_FALSE(store.isOpen(QStringLiteral("material"), QStringLiteral("NeL Slot 1"), true));
	EXPECT_TRUE(store.isOpen(QStringLiteral("material"), QStringLiteral("A/B"), false));
	EXPECT_TRUE(settings.contains(QStringLiteral("rollouts/material/NeL Slot 1")));
	EXPECT_TRUE(settings.contains(QStringLiteral("rollouts/material/A|B"))) << "a slash in a title is not a group of the settings";
}

TEST(CUTMtlRolloutStack, dragOnTheBackgroundScrollsWithTheHandCursor)
{
	CRolloutStack stack;
	CRolloutLayout *layout = nullptr;
	stack.addRollout(QStringLiteral("NeL Basic Parameters"), panelFor(QStringLiteral("NeL Basic Parameters"), 1.0, &layout), true);
	stack.addRollout(QStringLiteral("NeL Material"), panelFor(QStringLiteral("NeL Material")), true);
	stack.resize(360, 260);
	stack.show();
	QCoreApplication::processEvents();
	QScrollBar *bar = stack.verticalScrollBar();
	ASSERT_GT(bar->maximum(), 100) << "more content than the view shows";
	EXPECT_EQ(0, bar->value());

	CRollout *rollout = stack.rolloutAt(0);
	QWidget *body = rollout->body();
	EXPECT_EQ(Qt::OpenHandCursor, body->cursor().shape());
	QWidget *panel = rollout->content();

	// the margin of the panel is empty background: a press there starts the drag
	const QPoint spot(2, 2);
	const QPoint start(100, 200);
	sendMouseGlobal(panel, QEvent::MouseButtonPress, spot, start, Qt::LeftButton, Qt::LeftButton);
	EXPECT_EQ(Qt::ClosedHandCursor, body->cursor().shape());
	sendMouseGlobal(panel, QEvent::MouseMove, spot, start + QPoint(0, -40), Qt::NoButton, Qt::LeftButton);
	EXPECT_EQ(40, bar->value()) << "dragging up moves the content up";
	sendMouseGlobal(panel, QEvent::MouseMove, spot, start + QPoint(0, -25), Qt::NoButton, Qt::LeftButton);
	EXPECT_EQ(25, bar->value()) << "and back down";
	sendMouseGlobal(panel, QEvent::MouseButtonRelease, spot, start + QPoint(0, -25), Qt::LeftButton, Qt::NoButton);
	EXPECT_EQ(Qt::OpenHandCursor, body->cursor().shape());

	// moving without the button down does nothing
	sendMouseGlobal(panel, QEvent::MouseMove, spot, start, Qt::NoButton, Qt::NoButton);
	EXPECT_EQ(25, bar->value());

	// a label is background too: dragging from it scrolls
	CElidedLabel *label = layout->find<CElidedLabel>(QStringLiteral("lblNlbpA"));
	ASSERT_NE(nullptr, label);
	sendMouseGlobal(label, QEvent::MouseButtonPress, QPoint(3, 3), start, Qt::LeftButton, Qt::LeftButton);
	sendMouseGlobal(label, QEvent::MouseMove, QPoint(3, 3), start + QPoint(0, 10), Qt::NoButton, Qt::LeftButton);
	EXPECT_EQ(15, bar->value());
	sendMouseGlobal(label, QEvent::MouseButtonRelease, QPoint(3, 3), start + QPoint(0, 10), Qt::LeftButton, Qt::NoButton);

	// the drag is limited to the scroll range
	sendMouseGlobal(panel, QEvent::MouseButtonPress, spot, start, Qt::LeftButton, Qt::LeftButton);
	sendMouseGlobal(panel, QEvent::MouseMove, spot, start + QPoint(0, 5000), Qt::NoButton, Qt::LeftButton);
	EXPECT_EQ(0, bar->value());
	sendMouseGlobal(panel, QEvent::MouseMove, spot, start + QPoint(0, -5000), Qt::NoButton, Qt::LeftButton);
	EXPECT_EQ(bar->maximum(), bar->value());
	sendMouseGlobal(panel, QEvent::MouseButtonRelease, spot, start, Qt::LeftButton, Qt::NoButton);
}

TEST(CUTMtlRolloutStack, dragOnAControlDoesNotScroll)
{
	CRolloutStack stack;
	CRolloutLayout *layout = nullptr;
	stack.addRollout(QStringLiteral("NeL Basic Parameters"), panelFor(QStringLiteral("NeL Basic Parameters"), 1.0, &layout), true);
	stack.addRollout(QStringLiteral("NeL Material"), panelFor(QStringLiteral("NeL Material")), true);
	stack.resize(360, 260);
	stack.show();
	QCoreApplication::processEvents();
	ASSERT_GT(stack.verticalScrollBar()->maximum(), 100);

	CSpinner *spinner = layout->find<CSpinner>(QStringLiteral("spOpacity"));
	ASSERT_NE(nullptr, spinner);
	spinner->setValue(50);
	const QPoint arrow = spinner->upArrowRect().center();
	const QPoint start(100, 200);
	sendMouseGlobal(spinner, QEvent::MouseButtonPress, arrow, start, Qt::LeftButton, Qt::LeftButton);
	sendMouseGlobal(spinner, QEvent::MouseMove, arrow - QPoint(0, 10), start + QPoint(0, -10), Qt::NoButton, Qt::LeftButton);
	sendMouseGlobal(spinner, QEvent::MouseButtonRelease, arrow - QPoint(0, 10), start + QPoint(0, -10), Qt::LeftButton, Qt::NoButton);
	EXPECT_EQ(0, stack.verticalScrollBar()->value()) << "the spinner took the drag";
	EXPECT_GT(spinner->value(), 50.0);
	EXPECT_EQ(Qt::ArrowCursor, spinner->cursor().shape());
}

TEST(CUTMtlRolloutStack, sizeHintFitsTheLegacyRolloutAndItsScrollBar)
{
	CRolloutStack stack;
	fillStack(&stack, true);
	EXPECT_GE(stack.sizeHint().width(), 328 + 2 + stack.verticalScrollBar()->sizeHint().width());
	EXPECT_GT(stack.sizeHint().height(), 100);
}

TEST(CUTMtlRolloutStack, reviewImages)
{
	for (double scale : { 1.0, 1.25 })
	{
		CRolloutStack stack;
		QFont font = QApplication::font();
		font.setPointSizeF(font.pointSizeF() * scale);
		stack.setFont(font);
		for (const QString &title : rolloutTitles())
			stack.addRollout(title, panelFor(title, scale), title == QLatin1String("NeL Basic Parameters"));
		stack.resize(int(360 * scale), int(560 * scale));
		stack.show();
		QCoreApplication::processEvents();
		saveWidget(&stack, QStringLiteral("rollout_stack_%1").arg(int(scale * 100)));
		stack.rollout(QStringLiteral("NeL Textures"))->setOpen(true);
		QCoreApplication::processEvents();
		saveWidget(&stack, QStringLiteral("rollout_stack_textures_%1").arg(int(scale * 100)));
	}
	SUCCEED();
}

TEST(CUTMtlRolloutStack, allRolloutsHaveTheWidthOfTheStackWhetherOpenOrClosed)
{
	CRolloutStack stack;
	fillStack(&stack, false);
	stack.rolloutAt(0)->setOpen(true);
	stack.resize(380, 400);
	stack.show();
	QCoreApplication::processEvents();
	const int width = stack.rolloutAt(0)->width();
	EXPECT_GE(width, 330);
	for (int i = 1; i < stack.count(); ++i)
		EXPECT_EQ(width, stack.rolloutAt(i)->width());
	// the title bars span the rollout
	for (int i = 0; i < stack.count(); ++i)
		EXPECT_EQ(width, stack.rolloutAt(i)->titleButton()->width());
}

// The width a stack says the content of its rollouts has is the width it has: beside the scroll bar and without it, up to the most
// the rollouts may be wide, and of a closed rollout what it has once it opens
TEST(CUTMtlRolloutStack, theWidthOfTheContent)
{
	CRolloutStack stack;
	stack.setFillWidth(true);
	QWidget *content = new QWidget();
	content->setMinimumSize(40, 300);
	CRollout *open = stack.addRollout(QStringLiteral("Open"), content, true);
	QWidget *other = new QWidget();
	other->setMinimumSize(40, 20);
	CRollout *closed = stack.addRollout(QStringLiteral("Closed"), other, false);
	const auto show = [&stack](int width, int height) {
		stack.resize(width, height);
		stack.show();
		for (int i = 0; i < 4; ++i)
			QCoreApplication::processEvents();
	};
	const int around = stack.widthAroundContent();
	EXPECT_EQ(stack.widthForContent(200), 200 + around + 2 * stack.frameWidth() + stack.verticalScrollBar()->sizeHint().width());
	for (const QSize &size : { QSize(240, 600), QSize(240, 200), QSize(500, 600) })
	{
		SCOPED_TRACE(size.width() * 1000 + size.height());
		show(size.width(), size.height());
		EXPECT_EQ(stack.verticalScrollBar()->isVisible(), size.height() < 300);
		EXPECT_EQ(content->width(), stack.contentWidth());
		EXPECT_EQ(stack.contentWidth(), stack.viewport()->width() - around);
	}
	stack.setMaximumContentWidth(300);
	show(500, 600);
	EXPECT_EQ(stack.contentWidth(), 300 - around);
	EXPECT_EQ(content->width(), stack.contentWidth());
	closed->setOpen(true);
	open->setOpen(false);
	show(500, 600);
	EXPECT_EQ(other->width(), stack.contentWidth());
}
