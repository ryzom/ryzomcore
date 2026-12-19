/**
 * \file ut_wrap_rows_layout.test.cpp
 * \brief Tests of CWrapRowsLayout and CVerticalScrollArea: rows that take two lines where one does not fit, in an area that scrolls up and down only.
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
#include <QLabel>
#include <QScrollBar>
#include <QVBoxLayout>

#include "test_support.h"
#include "widgets/elided_label.h"
#include "widgets/vertical_scroll_area.h"
#include "widgets/wrap_rows_layout.h"

using namespace NLMTLUI;

namespace {

/// A widget of a fixed size.
QWidget *fixedWidget(int width, int height, QWidget *parent)
{
	QWidget *widget = new QWidget(parent);
	widget->setFixedSize(width, height);
	return widget;
}

/// A table of three rows in five columns, the first two the first line of a wrapped row: a name that may shrink (120, down
/// to 40) and a mark (20); then a kind that may shrink (60, down to 30) and two fields (50 each). The last row has no cell
/// in the other columns.
struct STable
{
	STable()
	{
		Layout = new CWrapRowsLayout(&Host);
		Layout->setColumns(5, 2);
		Layout->setColumnWidth(0, 120, 40);
		Layout->setColumnWidth(1, 20);
		Layout->setColumnWidth(2, 60, 30);
		Layout->setColumnWidth(3, 50);
		Layout->setColumnWidth(4, 50);
		Layout->setSpacings(6, 2, 1);
		Layout->setSecondLineIndent(16);
		for (int r = 0; r < 3; ++r)
		{
			Name[r] = new CElidedLabel(QStringLiteral("a name of some length"), &Host);
			Name[r]->setFixedHeight(18);
			Mark[r] = fixedWidget(20, 16, &Host);
			Layout->addWidget(Name[r], r, 0);
			Layout->addWidget(Mark[r], r, 1);
			if (r == 2)
				continue;
			Kind[r] = new CElidedLabel(QStringLiteral("a kind"), &Host);
			Kind[r]->setFixedHeight(18);
			FieldA[r] = fixedWidget(50, 20, &Host);
			FieldB[r] = fixedWidget(50, 20, &Host);
			Layout->addWidget(Kind[r], r, 2);
			Layout->addWidget(FieldA[r], r, 3);
			Layout->addWidget(FieldB[r], r, 4);
		}
	}

	void resize(int width)
	{
		Host.resize(width, Layout->heightForWidth(width));
		Layout->setGeometry(QRect(0, 0, width, Layout->heightForWidth(width)));
		QCoreApplication::processEvents();
	}

	QWidget Host;
	CWrapRowsLayout *Layout;
	CElidedLabel *Name[3] = {};
	QWidget *Mark[3] = {};
	CElidedLabel *Kind[2] = {};
	QWidget *FieldA[2] = {};
	QWidget *FieldB[2] = {};
};

} // namespace

// Wide enough, every row is one line and the cells of a column line up; a pixel narrower than the columns take, every row is
// two lines, the other columns under the first ones, indented. The rows wrap together, at the width of the columns and no
// other
TEST(CUTMtlWrapRowsLayout, theRowsWrapWhereOneLineNoLongerFits)
{
	STable t;
	// 120 + 20 + 60 + 50 + 50 and four spaces of 6
	EXPECT_EQ(t.Layout->oneLineWidth(), 324);
	// the first line shrunk: 40 + 6 + 20; the second: 16 + 30 + 6 + 50 + 6 + 50
	EXPECT_EQ(t.Layout->wrappedWidth(), 158);
	EXPECT_EQ(t.Layout->sizeHint().width(), 324);
	EXPECT_EQ(t.Layout->minimumSize().width(), 158);
	EXPECT_TRUE(t.Layout->hasHeightForWidth());
	EXPECT_FALSE(t.Layout->wrapsAt(324));
	EXPECT_FALSE(t.Layout->wrapsAt(400));
	EXPECT_TRUE(t.Layout->wrapsAt(323));

	// one line: three rows of 20, 20 and 18 with two spaces of 2
	EXPECT_EQ(t.Layout->heightForWidth(324), 20 + 2 + 20 + 2 + 18);
	t.resize(400);
	EXPECT_FALSE(t.Layout->isWrapped());
	for (int r = 0; r < 2; ++r)
	{
		EXPECT_EQ(t.Layout->lineOf(t.Name[r]), 0);
		EXPECT_EQ(t.Layout->lineOf(t.FieldB[r]), 0);
		EXPECT_EQ(t.Name[r]->geometry().left(), 0);
		EXPECT_EQ(t.Name[r]->width(), 120);
		EXPECT_EQ(t.Mark[r]->geometry().left(), 126);
		EXPECT_EQ(t.Kind[r]->geometry().left(), 152);
		EXPECT_EQ(t.FieldA[r]->geometry().left(), 218);
		EXPECT_EQ(t.FieldB[r]->geometry().left(), 274);
		// in one line: the cells of a row share its height
		EXPECT_EQ(t.FieldA[r]->geometry().center().y(), t.Name[r]->geometry().center().y());
	}
	EXPECT_EQ(t.Name[1]->geometry().top() - t.Name[0]->geometry().top(), 22);
	EXPECT_LE(t.FieldB[0]->geometry().right(), 399);

	// a pixel too narrow: two lines each, the last row one
	EXPECT_EQ(t.Layout->heightForWidth(323), (18 + 1 + 20) + 2 + (18 + 1 + 20) + 2 + 18);
	t.resize(323);
	EXPECT_TRUE(t.Layout->isWrapped());
	for (int r = 0; r < 2; ++r)
	{
		EXPECT_EQ(t.Layout->lineOf(t.Name[r]), 0);
		EXPECT_EQ(t.Layout->lineOf(t.Mark[r]), 0);
		EXPECT_EQ(t.Layout->lineOf(t.Kind[r]), 1);
		EXPECT_EQ(t.Layout->lineOf(t.FieldA[r]), 1);
		EXPECT_EQ(t.Layout->lineOf(t.FieldB[r]), 1);
		EXPECT_EQ(t.Name[r]->geometry().left(), 0);
		EXPECT_EQ(t.Name[r]->width(), 120) << "nothing shrinks while the lines fit";
		EXPECT_EQ(t.Mark[r]->geometry().left(), 126);
		// the second line under the first, indented
		EXPECT_EQ(t.Kind[r]->geometry().left(), 16);
		EXPECT_EQ(t.Kind[r]->width(), 60);
		EXPECT_EQ(t.FieldA[r]->geometry().left(), 82);
		EXPECT_EQ(t.FieldB[r]->geometry().left(), 138);
		EXPECT_GT(t.Kind[r]->geometry().top(), t.Name[r]->geometry().bottom());
		EXPECT_EQ(t.FieldA[r]->geometry().top(), t.Name[r]->geometry().top() + 18 + 1);
	}
	EXPECT_EQ(t.Layout->lineOf(t.Name[2]), 0);
	EXPECT_EQ(t.Name[2]->geometry().top(), 2 * (18 + 1 + 20) + 2 * 2);
	EXPECT_EQ(t.Layout->lineOf(&t.Host), -1);
}

// A wrapped row whose line is wider than the layout takes the room from the columns that may shrink, down to their least:
// the layout is never narrower than that, and nothing is placed beyond its width at any width from there up
TEST(CUTMtlWrapRowsLayout, aLineWiderThanTheLayoutShrinksTheColumnsThatMay)
{
	STable t;
	for (int width = t.Layout->minimumSize().width(); width <= 340; ++width)
	{
		t.resize(width);
		for (int r = 0; r < 3; ++r)
		{
			for (QWidget *cell : { (QWidget *)t.Name[r], t.Mark[r], r < 2 ? (QWidget *)t.Kind[r] : nullptr, r < 2 ? t.FieldA[r] : nullptr, r < 2 ? t.FieldB[r] : nullptr })
			{
				if (!cell)
					continue;
				ASSERT_GE(cell->geometry().left(), 0) << "at " << width;
				ASSERT_LE(cell->geometry().right(), width - 1) << "a cell is placed beyond the width at " << width;
			}
		}
	}
	// at the least width: the name at 158 - 6 - 20, the kind at its least
	t.resize(158);
	EXPECT_TRUE(t.Layout->isWrapped());
	EXPECT_EQ(t.Name[0]->width(), 120) << "the first line fits: the name keeps its width";
	EXPECT_EQ(t.Kind[0]->width(), 30);
	EXPECT_EQ(t.FieldB[0]->geometry().right(), 157);
	EXPECT_TRUE(t.Kind[0]->isElided() || t.Kind[0]->sizeHint().width() <= 30);
	// a first line that does not fit takes the room from the name
	t.Layout->setColumnWidth(0, 200, 40);
	EXPECT_EQ(t.Layout->wrappedWidth(), 158);
	t.resize(180);
	EXPECT_EQ(t.Name[0]->width(), 180 - 6 - 20);
	EXPECT_EQ(t.Mark[0]->geometry().right(), 179);
}

// The wrap can be set: several layouts of the same columns are made to wrap together by their owner. A column set to 0 is
// as wide as the widest of its cells; margins count in the widths; a cell over several columns ends with its line
TEST(CUTMtlWrapRowsLayout, setWrapMeasuredColumnsMarginsAndSpans)
{
	STable t;
	t.Layout->setWrap(CWrapRowsLayout::WrapAlways);
	EXPECT_TRUE(t.Layout->wrapsAt(1000));
	t.resize(400);
	EXPECT_TRUE(t.Layout->isWrapped());
	EXPECT_EQ(t.Layout->lineOf(t.Kind[0]), 1);
	t.Layout->setWrap(CWrapRowsLayout::WrapNever);
	EXPECT_FALSE(t.Layout->wrapsAt(100));
	EXPECT_EQ(t.Layout->minimumSize().width(), 158) << "the least width stays the one of two lines: the owner that sets the wrap gives the width";
	t.Layout->setWrap(CWrapRowsLayout::WrapByWidth);

	// margins
	t.Layout->setContentsMargins(5, 3, 7, 4);
	EXPECT_EQ(t.Layout->sizeHint().width(), 324 + 12);
	EXPECT_FALSE(t.Layout->wrapsAt(336));
	EXPECT_TRUE(t.Layout->wrapsAt(335));
	EXPECT_EQ(t.Layout->heightForWidth(336), 20 + 2 + 20 + 2 + 18 + 7);
	t.resize(336);
	EXPECT_EQ(t.Name[0]->geometry().topLeft(), QPoint(5, 3 + 1)) << "the name, 18 high, in the middle of a line of 20";
	t.Layout->setContentsMargins(0, 0, 0, 0);

	// a cell over the whole row (a title), and one over the three other columns
	QWidget host;
	CWrapRowsLayout *layout = new CWrapRowsLayout(&host);
	layout->setColumns(4, 1);
	layout->setColumnWidth(0, 0);
	layout->setColumnWidth(1, 30);
	layout->setColumnWidth(2, 30);
	layout->setColumnWidth(3, 30);
	layout->setSpacings(4, 0, 0);
	QWidget *title = new QWidget(&host);
	title->setFixedHeight(10);
	title->setMinimumWidth(10);
	layout->addWidget(title, 0, 0, 4);
	QWidget *first = fixedWidget(70, 12, &host);
	QWidget *narrow = fixedWidget(40, 12, &host);
	QWidget *wide = new QWidget(&host);
	wide->setFixedHeight(12);
	layout->addWidget(first, 1, 0);
	layout->addWidget(wide, 1, 1, 3);
	layout->addWidget(narrow, 2, 0);
	// the first column: its widest cell of one column (the title is over four)
	EXPECT_EQ(layout->oneLineWidth(), 70 + 3 * 34);
	layout->setGeometry(QRect(0, 0, 200, layout->heightForWidth(200)));
	EXPECT_EQ(title->geometry(), QRect(0, 0, 172, 10)) << "over every column";
	EXPECT_EQ(wide->geometry(), QRect(74, 10, 98, 12)) << "over the three other columns";
	// wrapped: the title ends with its line, the first column; the cell over the others has its line
	layout->setGeometry(QRect(0, 0, 150, layout->heightForWidth(150)));
	EXPECT_TRUE(layout->isWrapped());
	EXPECT_EQ(title->geometry(), QRect(0, 0, 70, 10));
	EXPECT_EQ(wide->geometry(), QRect(0, 22, 98, 12));
	// a hidden cell takes no room
	wide->hide();
	EXPECT_EQ(layout->heightForWidth(150), 10 + 12 + 12);

	// the items as a layout gives them: count, itemAt, takeAt
	EXPECT_EQ(layout->count(), 4);
	EXPECT_EQ(layout->rowCount(), 3);
	QLayoutItem *taken = layout->takeAt(3);
	ASSERT_TRUE(taken != nullptr);
	EXPECT_EQ(taken->widget(), narrow);
	delete taken;
	EXPECT_EQ(layout->count(), 3);
	EXPECT_EQ(layout->rowCount(), 2);
	EXPECT_EQ(layout->itemAt(7), nullptr);
}

// The scroll area that scrolls up and down only is never narrower than its widget can be made, with the bar at its side:
// its widget is as wide as it shows at every width, wrapped where it has to be, and it has no way to scroll sideways
TEST(CUTMtlWrapRowsLayout, theVerticalScrollAreaIsAsNarrowAsItsWidgetCanBeMade)
{
	QWidget window;
	QVBoxLayout *outer = new QVBoxLayout(&window);
	outer->setContentsMargins(0, 0, 0, 0);
	CVerticalScrollArea *area = new CVerticalScrollArea(&window);
	area->setFrameShape(QFrame::NoFrame);
	outer->addWidget(area);
	STable *t = new STable();
	QLabel *note = new QLabel(QStringLiteral("a line of words that wraps where the width asks it to, as the lines of a panel do"));
	note->setWordWrap(true);
	note->setSizePolicy(QSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum));
	QWidget *content = new QWidget();
	QVBoxLayout *column = new QVBoxLayout(content);
	column->setContentsMargins(4, 4, 4, 4);
	column->addWidget(note);
	column->addWidget(&t->Host);
	column->addStretch(1);
	area->setWidget(content);
	EXPECT_EQ(area->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
	EXPECT_TRUE(area->widgetResizable());

	const int bar = area->verticalScrollBar()->sizeHint().width();
	EXPECT_EQ(area->minimumSizeHint().width(), 158 + 8 + bar) << "the least width of the table, the margins around it and the bar";
	EXPECT_EQ(window.minimumSizeHint().width(), area->minimumSizeHint().width());

	const int widths[] = { area->minimumSizeHint().width(), 250, 324 + 8 + bar - 1, 324 + 8 + bar, 500 };
	for (int width : widths)
	{
		SCOPED_TRACE(width);
		window.resize(width, 70);
		window.show();
		for (int i = 0; i < 4; ++i)
			QCoreApplication::processEvents();
		EXPECT_EQ(area->horizontalScrollBar()->maximum(), 0);
		EXPECT_EQ(content->width(), area->viewport()->width());
		EXPECT_TRUE(area->verticalScrollBar()->isVisible()) << "the widget is higher than the area";
		EXPECT_EQ(t->Layout->isWrapped(), width < 324 + 8 + bar);
		for (int r = 0; r < 2; ++r)
			EXPECT_LE(t->FieldB[r]->mapTo(area->viewport(), QPoint(t->FieldB[r]->width(), 0)).x(), area->viewport()->width());
	}
	delete t;
}
