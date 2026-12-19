/**
 * \file ut_tabbed_panel.test.cpp
 * \brief Tests of CTabbedPanel: the tab bar on each edge, the page of the tab shown, folding to the strip, the focus.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include <QCoreApplication>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

#include "test_support.h"
#include "widgets/tabbed_panel.h"

using namespace NLMTLUI;

namespace {

/// An icon whose upper half is red and whose lower half is blue: which way up it is drawn shows in a picture.
QIcon twoHalvesIcon()
{
	QIcon icon;
	for (int size : { 16, 32 })
	{
		QPixmap pixmap(size, size);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.fillRect(QRect(0, 0, size, size / 2), QColor(255, 0, 0));
		painter.fillRect(QRect(0, size / 2, size, size - size / 2), QColor(0, 0, 255));
		painter.end();
		icon.addPixmap(pixmap);
	}
	return icon;
}

/// A panel with three pages, each a label of its name.
struct SPanel
{
	explicit SPanel(CTabbedPanel::TEdge edge)
	    : Panel(edge)
	{
		const char *names[3] = { "first", "second", "third" };
		const char *texts[3] = { "First", "Second", "Third" };
		for (int i = 0; i < 3; ++i)
		{
			Pages[i] = new QLabel(QString::fromLatin1(names[i]));
			Panel.addTab(Pages[i], twoHalvesIcon(), QString::fromLatin1(texts[i]), QString::fromLatin1(names[i]));
		}
	}

	void clickTab(int index)
	{
		const QPoint at = Panel.tabBar()->tabRect(index).center();
		NLMTLTEST::mousePress(Panel.tabBar(), at);
		NLMTLTEST::mouseRelease(Panel.tabBar(), at);
		QCoreApplication::processEvents();
	}

	CTabbedPanel Panel;
	QLabel *Pages[3];
};

/// The mean row of the pixels of a picture that are mostly of one channel (0 red, 2 blue), in a rectangle; -1 when none.
double meanRowOf(const QImage &image, const QRect &rect, int channel)
{
	qint64 rows = 0, count = 0;
	for (int y = qMax(0, rect.top()); y <= qMin(image.height() - 1, rect.bottom()); ++y)
	{
		for (int x = qMax(0, rect.left()); x <= qMin(image.width() - 1, rect.right()); ++x)
		{
			const QColor c = image.pixelColor(x, y);
			const int strong = channel == 0 ? c.red() : c.blue();
			const int weak = channel == 0 ? c.blue() : c.red();
			if (strong > 200 && weak < 60 && c.green() < 60)
			{
				rows += y;
				++count;
			}
		}
	}
	return count ? (double)rows / (double)count : -1.0;
}

} // namespace

// The strip of the tabs runs along the edge the panel is made for, the pages take the rest; the tabs of the left and
// the right edge stand upright
TEST(CUTMtlTabbedPanel, theTabsRunAlongTheEdge)
{
	struct SCase
	{
		CTabbedPanel::TEdge Edge;
		QTabBar::Shape Shape;
	};
	const SCase cases[] = { { CTabbedPanel::EdgeWest, QTabBar::RoundedWest }, { CTabbedPanel::EdgeEast, QTabBar::RoundedEast },
		{ CTabbedPanel::EdgeSouth, QTabBar::RoundedSouth }, { CTabbedPanel::EdgeNorth, QTabBar::RoundedNorth } };
	for (const SCase &entry : cases)
	{
		SCOPED_TRACE(entry.Edge);
		SPanel f(entry.Edge);
		NLMTLTEST::prepare(&f.Panel, QSize(320, 260));
		f.Panel.show();
		QCoreApplication::processEvents();
		EXPECT_EQ(f.Panel.tabBar()->shape(), entry.Shape);
		EXPECT_EQ(f.Panel.tabBar()->count(), 3);
		const QRect strip = f.Panel.strip()->geometry();
		const QRect body = f.Panel.body()->geometry();
		const QRect tab = f.Panel.tabBar()->tabRect(0);
		switch (entry.Edge)
		{
		case CTabbedPanel::EdgeWest:
			EXPECT_EQ(strip.left(), 0);
			EXPECT_EQ(body.left(), strip.right() + 1);
			EXPECT_EQ(body.right(), f.Panel.width() - 1);
			EXPECT_EQ(strip.height(), f.Panel.height());
			EXPECT_GT(tab.height(), tab.width()) << "an upright tab";
			break;
		case CTabbedPanel::EdgeEast:
			EXPECT_EQ(body.left(), 0);
			EXPECT_EQ(strip.left(), body.right() + 1);
			EXPECT_EQ(strip.right(), f.Panel.width() - 1);
			EXPECT_GT(tab.height(), tab.width()) << "an upright tab";
			break;
		case CTabbedPanel::EdgeSouth:
			EXPECT_EQ(body.top(), 0);
			EXPECT_EQ(strip.top(), body.bottom() + 1);
			EXPECT_EQ(strip.bottom(), f.Panel.height() - 1);
			EXPECT_EQ(strip.width(), f.Panel.width());
			EXPECT_GT(tab.width(), tab.height());
			break;
		default:
			EXPECT_EQ(strip.top(), 0);
			EXPECT_EQ(body.top(), strip.bottom() + 1);
			EXPECT_EQ(body.bottom(), f.Panel.height() - 1);
			EXPECT_GT(tab.width(), tab.height());
			break;
		}
		EXPECT_EQ(f.Panel.isUpright(), entry.Edge == CTabbedPanel::EdgeWest || entry.Edge == CTabbedPanel::EdgeEast);
		NLMTLTEST::saveWidget(&f.Panel, QStringLiteral("tabbed_panel_edge_%1").arg((int)entry.Edge));
	}
}

// The icon of an upright tab is drawn upright (the style turns what a tab holds with its text); the panel gives back
// the icon as it was given
TEST(CUTMtlTabbedPanel, theIconOfAnUprightTabIsUpright)
{
	for (CTabbedPanel::TEdge edge : { CTabbedPanel::EdgeWest, CTabbedPanel::EdgeEast, CTabbedPanel::EdgeSouth })
	{
		SCOPED_TRACE(edge);
		SPanel f(edge);
		NLMTLTEST::prepare(&f.Panel, QSize(320, 260));
		f.Panel.show();
		QCoreApplication::processEvents();
		const QImage picture = f.Panel.tabBar()->grab().toImage();
		const QRect tab = f.Panel.tabBar()->tabRect(1);
		const double red = meanRowOf(picture, tab, 0), blue = meanRowOf(picture, tab, 2);
		ASSERT_GE(red, 0.0) << "the icon is drawn in its tab";
		ASSERT_GE(blue, 0.0);
		EXPECT_LT(red + 3.0, blue) << "its red half above its blue half";
		// as given: red above blue
		const QImage given = f.Panel.tabIcon(1).pixmap(16, 16).toImage();
		EXPECT_EQ(given.pixelColor(8, 2), QColor(255, 0, 0));
		EXPECT_EQ(given.pixelColor(8, 13), QColor(0, 0, 255));
		EXPECT_FALSE(f.Panel.tabBar()->tabIcon(1).isNull());
	}
}

// The pages follow the tabs: by a click, by index and by name; the title line says the tab shown
TEST(CUTMtlTabbedPanel, thePageOfTheTabShown)
{
	SPanel f(CTabbedPanel::EdgeWest);
	NLMTLTEST::prepare(&f.Panel, QSize(320, 260));
	f.Panel.show();
	QCoreApplication::processEvents();
	QList<int> changes;
	QObject::connect(&f.Panel, &CTabbedPanel::currentChanged, [&changes](int index) { changes.append(index); });

	EXPECT_EQ(f.Panel.count(), 3);
	EXPECT_EQ(f.Panel.currentIndex(), 0) << "the first page added is shown";
	EXPECT_EQ(f.Panel.currentPage(), f.Pages[0]);
	EXPECT_EQ(f.Panel.currentName(), QString("first"));
	EXPECT_EQ(f.Panel.tabName(2), QString("third"));
	EXPECT_EQ(f.Panel.tabName(7), QString());
	EXPECT_EQ(f.Panel.indexOf(QString("second")), 1);
	EXPECT_EQ(f.Panel.indexOf(QString("none")), -1);
	EXPECT_EQ(f.Panel.indexOf(QString()), -1);
	EXPECT_EQ(f.Panel.indexOf(f.Pages[2]), 2);
	EXPECT_EQ(f.Panel.page(1), f.Pages[1]);

	f.clickTab(1);
	EXPECT_EQ(f.Panel.currentIndex(), 1);
	EXPECT_EQ(f.Panel.pages()->currentWidget(), f.Pages[1]);
	EXPECT_EQ(f.Panel.tabBar()->currentIndex(), 1);
	EXPECT_FALSE(f.Panel.isFolded()) << "a panel that does not fold stays open at any click";
	f.clickTab(1);
	EXPECT_FALSE(f.Panel.isFolded());
	EXPECT_EQ(f.Panel.currentIndex(), 1);

	f.Panel.setCurrentIndex(2);
	EXPECT_EQ(f.Panel.currentPage(), f.Pages[2]);
	EXPECT_TRUE(f.Panel.setCurrentName("first"));
	EXPECT_EQ(f.Panel.currentIndex(), 0);
	EXPECT_FALSE(f.Panel.setCurrentName("none")) << "an unknown name changes nothing";
	EXPECT_EQ(f.Panel.currentIndex(), 0);
	f.Panel.setCurrentIndex(9);
	EXPECT_EQ(f.Panel.currentIndex(), 0);
	EXPECT_EQ(changes, QList<int>() << 1 << 2 << 0);

	// the title line: off by default, the text of the tab shown
	EXPECT_FALSE(f.Panel.isTitleShown());
	EXPECT_TRUE(f.Panel.titleLabel()->isHidden());
	f.Panel.setTitleShown(true);
	EXPECT_FALSE(f.Panel.titleLabel()->isHidden());
	EXPECT_EQ(f.Panel.titleLabel()->text(), QString("First"));
	f.Panel.setCurrentIndex(1);
	EXPECT_EQ(f.Panel.titleLabel()->text(), QString("Second"));
	f.Panel.setTabText(1, "Second (4)");
	EXPECT_EQ(f.Panel.titleLabel()->text(), QString("Second (4)"));
	EXPECT_EQ(f.Panel.tabText(1), QString("Second (4)"));
	f.Panel.setTabToolTip(1, "the second page");
	EXPECT_EQ(f.Panel.tabBar()->tabToolTip(1), QString("the second page"));
}

// A panel that folds: a click on the tab shown closes the pages and leaves the strip, a click on any tab opens them
// there, the button at the end of the strip does both; folded, the panel is no higher than its strip
TEST(CUTMtlTabbedPanel, aClickOnTheTabShownFoldsThePanel)
{
	SPanel f(CTabbedPanel::EdgeSouth);
	EXPECT_TRUE(f.Panel.foldButton()->isHidden()) << "no fold button on a panel that does not fold";
	f.Panel.setFoldable(true);
	NLMTLTEST::prepare(&f.Panel, QSize(400, 240));
	f.Panel.show();
	QCoreApplication::processEvents();
	QList<bool> folds;
	QObject::connect(&f.Panel, &CTabbedPanel::foldedChanged, [&folds](bool folded) { folds.append(folded); });
	EXPECT_FALSE(f.Panel.foldButton()->isHidden());
	EXPECT_FALSE(f.Panel.isFolded());
	EXPECT_EQ(f.Panel.foldButton()->arrowType(), Qt::DownArrow);
	EXPECT_EQ(f.Panel.maximumHeight(), QWIDGETSIZE_MAX);

	// another tab: its page, still open
	f.clickTab(2);
	EXPECT_EQ(f.Panel.currentIndex(), 2);
	EXPECT_FALSE(f.Panel.isFolded());
	// the tab shown: folded, the strip stays
	f.clickTab(2);
	EXPECT_TRUE(f.Panel.isFolded());
	EXPECT_TRUE(f.Panel.body()->isHidden());
	EXPECT_FALSE(f.Panel.strip()->isHidden());
	EXPECT_EQ(f.Panel.currentIndex(), 2) << "the tab stays the one shown";
	EXPECT_EQ(f.Panel.foldButton()->arrowType(), Qt::UpArrow);
	EXPECT_EQ(f.Panel.maximumHeight(), f.Panel.strip()->sizeHint().height());
	EXPECT_LT(f.Panel.height(), 240) << "the limit takes its height at once";
	EXPECT_EQ(f.Panel.unfoldedSize(), QSize(400, 240)) << "the size it had, to give it back";
	// any tab: open at that tab
	f.clickTab(0);
	EXPECT_FALSE(f.Panel.isFolded());
	EXPECT_FALSE(f.Panel.body()->isHidden());
	EXPECT_EQ(f.Panel.currentIndex(), 0);
	EXPECT_EQ(f.Panel.currentPage(), f.Pages[0]);
	EXPECT_EQ(f.Panel.maximumHeight(), QWIDGETSIZE_MAX);
	// the button
	f.Panel.foldButton()->click();
	EXPECT_TRUE(f.Panel.isFolded());
	// a page chosen by the program while folded: it stays folded
	f.Panel.setCurrentIndex(1);
	EXPECT_TRUE(f.Panel.isFolded());
	EXPECT_EQ(f.Panel.currentIndex(), 1);
	f.Panel.foldButton()->click();
	EXPECT_FALSE(f.Panel.isFolded());
	EXPECT_EQ(f.Panel.currentPage(), f.Pages[1]);
	f.Panel.setFolded(false);
	EXPECT_EQ(folds, QList<bool>() << true << false << true << false);

	// an upright panel folds to the width of its strip
	SPanel west(CTabbedPanel::EdgeWest);
	west.Panel.setFoldable(true);
	NLMTLTEST::prepare(&west.Panel, QSize(300, 300));
	EXPECT_EQ(west.Panel.foldButton()->arrowType(), Qt::LeftArrow);
	west.Panel.setFolded(true);
	EXPECT_EQ(west.Panel.maximumWidth(), west.Panel.strip()->sizeHint().width());
	EXPECT_EQ(west.Panel.maximumHeight(), QWIDGETSIZE_MAX);
	EXPECT_EQ(west.Panel.foldButton()->arrowType(), Qt::RightArrow);
}

// A click on a tab or on the fold button leaves the keys to the widget that has them
TEST(CUTMtlTabbedPanel, theTabsTakeNoFocus)
{
	QWidget window;
	QVBoxLayout *layout = new QVBoxLayout(&window);
	QLineEdit *field = new QLineEdit(&window);
	layout->addWidget(field);
	CTabbedPanel *panel = new CTabbedPanel(CTabbedPanel::EdgeSouth, &window);
	panel->setFoldable(true);
	panel->addTab(new QLabel("a"), twoHalvesIcon(), "First", "first");
	panel->addTab(new QLabel("b"), twoHalvesIcon(), "Second", "second");
	layout->addWidget(panel);
	EXPECT_EQ(panel->tabBar()->focusPolicy(), Qt::NoFocus);
	EXPECT_EQ(panel->foldButton()->focusPolicy(), Qt::NoFocus);

	window.resize(360, 240);
	window.show();
	window.activateWindow();
	field->setFocus();
	QCoreApplication::processEvents();
	if (!field->hasFocus())
		GTEST_SKIP() << "the window of the test did not become active on this platform";
	const QPoint at = panel->tabBar()->tabRect(1).center();
	NLMTLTEST::mousePress(panel->tabBar(), at);
	NLMTLTEST::mouseRelease(panel->tabBar(), at);
	QCoreApplication::processEvents();
	EXPECT_EQ(panel->currentIndex(), 1);
	EXPECT_TRUE(field->hasFocus());
	const QPoint button = panel->foldButton()->rect().center();
	NLMTLTEST::mousePress(panel->foldButton(), button);
	NLMTLTEST::mouseRelease(panel->foldButton(), button);
	QCoreApplication::processEvents();
	EXPECT_TRUE(panel->isFolded());
	EXPECT_TRUE(field->hasFocus());
}
