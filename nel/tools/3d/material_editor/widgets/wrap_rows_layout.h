/**
 * \file wrap_rows_layout.h
 * \brief A layout of rows in shared columns, whose rows take two lines each where the width does not hold them in one.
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

#ifndef MTLED_WRAP_ROWS_LAYOUT_H
#define MTLED_WRAP_ROWS_LAYOUT_H

#include <QLayout>
#include <QList>
#include <QVector>

namespace NLMTLUI {

/**
 * Rows of cells in columns, as a table: every row has its cells at the places of the columns, so the rows line up. The
 * first columns are what a row is known by; the others are the rest of it. A layout as wide as all its columns has each
 * row on one line. A narrower one has every row on two lines: the first columns on the first line, the others on a second
 * line under it, indented. The rows wrap together or not at all, exactly where the one line no longer fits (oneLineWidth):
 * no width is guessed. A row without a cell in the other columns keeps one line.
 *
 * A column is as wide as it is set, or as the widest size hint of its cells when it is set to 0. In a wrapped row a line
 * wider than the layout takes the room from the columns that may shrink (setColumnWidth), whose cells then cut their text:
 * the layout is never narrower than both lines with those columns shrunk (minimumSize), and never needs more.
 *
 * Several layouts with the same columns are one table in pieces (a piece in a scroll area of its own): their owner makes
 * them wrap together with setWrap, from the narrowest of them.
 */
class CWrapRowsLayout : public QLayout
{
public:
	enum TWrap
	{
		/// One line where the width holds the columns, two lines where it does not (the default).
		WrapByWidth,
		WrapNever,
		WrapAlways
	};

	explicit CWrapRowsLayout(QWidget *parent = nullptr);
	~CWrapRowsLayout() override;

	/// The number of columns, and how many of them, the first ones, make the first line of a wrapped row.
	void setColumns(int count, int first);
	int columnCount() const { return (int)m_Widths.size(); }
	int firstLineColumns() const { return m_First; }
	/// The width of a column (0: the widest size hint of its cells of one column), and the width it may shrink to in a
	/// line of a wrapped row that is wider than the layout (-1: it does not shrink).
	void setColumnWidth(int column, int width, int shrunk = -1);
	/// The indent of the second line of a wrapped row.
	void setSecondLineIndent(int indent);
	/// The room between two columns, between two rows, and between the two lines of a wrapped row.
	void setSpacings(int columns, int rows, int lines);
	void setWrap(TWrap wrap);
	TWrap wrap() const { return m_Wrap; }

	/// A cell: a widget (taken) in a row, from a column over some columns, aligned in them as in a grid (no alignment:
	/// it fills them). In a wrapped row a cell ends with the line of its first column.
	void addWidget(QWidget *widget, int row, int column, int span = 1, Qt::Alignment alignment = Qt::Alignment());
	int rowCount() const;

	/// The width of all the columns in one line, without the margins: the rows wrap in a layout narrower than this.
	int oneLineWidth() const;
	/// The least width of the two lines of a wrapped row, without the margins.
	int wrappedWidth() const;
	/// Whether the rows are wrapped in a layout of a width (with its margins), by the wrap that is set.
	bool wrapsAt(int width) const;
	/// The height at a width (with the margins), wrapped or not.
	int heightFor(int width, bool wrapped) const;
	/// As the layout was last laid out: whether its rows were wrapped, and the line (0, or 1 for the second line of a
	/// wrapped row) of a widget of it; -1 for a widget that is not in the layout.
	bool isWrapped() const { return m_Wrapped; }
	int lineOf(const QWidget *widget) const;

	void addItem(QLayoutItem *item) override;
	int count() const override;
	QLayoutItem *itemAt(int index) const override;
	QLayoutItem *takeAt(int index) override;
	QSize sizeHint() const override;
	QSize minimumSize() const override;
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;
	void setGeometry(const QRect &rect) override;
	Qt::Orientations expandingDirections() const override { return Qt::Horizontal; }
	void invalidate() override;

private:
	struct SCell
	{
		QLayoutItem *Item = nullptr;
		int Row = 0;
		int Column = 0;
		int Span = 1;
	};
	/// The places of the columns: where each starts in its line and how wide it is.
	struct SColumns
	{
		QVector<int> X;
		QVector<int> Width;
	};
	/// The heights of the lines of the rows (the second 0 for a row of one line), for the places of the columns they were
	/// measured at.
	struct SRows
	{
		bool Valid = false;
		bool Wrapped = false;
		int Width = -1;
		QVector<int> First;
		QVector<int> Second;
	};

	/// The widths of the columns as set or as measured.
	const QVector<int> &naturalWidths() const;
	int lineWidth(int from, int to, bool shrunk) const;
	SColumns placeColumns(int width, bool wrapped) const;
	/// The line of a cell and the column after its last one, in a row wrapped or not.
	int lineOfCell(const SCell &cell, bool wrapped) const;
	int endOfCell(const SCell &cell, bool wrapped) const;
	const SRows &measureRows(int width, bool wrapped) const;

	QList<SCell> m_Cells;
	QVector<int> m_Widths;
	QVector<int> m_Shrunk;
	int m_First = 0;
	int m_Indent = 0;
	int m_ColumnSpacing = 6;
	int m_RowSpacing = 2;
	int m_LineSpacing = 2;
	TWrap m_Wrap = WrapByWidth;
	bool m_Wrapped = false;
	mutable QVector<int> m_Natural;
	mutable bool m_NaturalValid = false;
	mutable SRows m_Rows;
};

} // namespace NLMTLUI

#endif // MTLED_WRAP_ROWS_LAYOUT_H
