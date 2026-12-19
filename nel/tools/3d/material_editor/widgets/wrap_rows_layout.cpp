/**
 * \file wrap_rows_layout.cpp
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

#include "widgets/wrap_rows_layout.h"

#include <QWidget>

#include <algorithm>

namespace NLMTLUI {

CWrapRowsLayout::CWrapRowsLayout(QWidget *parent)
    : QLayout(parent)
{
	setContentsMargins(0, 0, 0, 0);
}

CWrapRowsLayout::~CWrapRowsLayout()
{
	while (QLayoutItem *item = takeAt(0))
		delete item;
}

void CWrapRowsLayout::setColumns(int count, int first)
{
	m_Widths.fill(0, std::max(0, count));
	m_Shrunk.fill(-1, std::max(0, count));
	m_First = std::max(0, std::min(first, count));
	invalidate();
}

void CWrapRowsLayout::setColumnWidth(int column, int width, int shrunk)
{
	if (column < 0 || column >= columnCount())
		return;
	m_Widths[column] = std::max(0, width);
	m_Shrunk[column] = shrunk;
	invalidate();
}

void CWrapRowsLayout::setSecondLineIndent(int indent)
{
	m_Indent = std::max(0, indent);
	invalidate();
}

void CWrapRowsLayout::setSpacings(int columns, int rows, int lines)
{
	m_ColumnSpacing = std::max(0, columns);
	m_RowSpacing = std::max(0, rows);
	m_LineSpacing = std::max(0, lines);
	invalidate();
}

void CWrapRowsLayout::setWrap(TWrap wrap)
{
	if (wrap == m_Wrap)
		return;
	m_Wrap = wrap;
	invalidate();
}

void CWrapRowsLayout::addWidget(QWidget *widget, int row, int column, int span, Qt::Alignment alignment)
{
	addChildWidget(widget);
	SCell cell;
	cell.Item = new QWidgetItem(widget);
	cell.Item->setAlignment(alignment);
	cell.Row = std::max(0, row);
	cell.Column = std::max(0, std::min(column, std::max(0, columnCount() - 1)));
	cell.Span = std::max(1, std::min(span, columnCount() - cell.Column));
	m_Cells.append(cell);
	invalidate();
}

int CWrapRowsLayout::rowCount() const
{
	int rows = 0;
	for (const SCell &cell : m_Cells)
		rows = std::max(rows, cell.Row + 1);
	return rows;
}

void CWrapRowsLayout::addItem(QLayoutItem *item)
{
	// a row of its own, over every column
	SCell cell;
	cell.Item = item;
	cell.Row = rowCount();
	cell.Column = 0;
	cell.Span = std::max(1, columnCount());
	m_Cells.append(cell);
	invalidate();
}

int CWrapRowsLayout::count() const
{
	return (int)m_Cells.size();
}

QLayoutItem *CWrapRowsLayout::itemAt(int index) const
{
	return index >= 0 && index < m_Cells.size() ? m_Cells[index].Item : nullptr;
}

QLayoutItem *CWrapRowsLayout::takeAt(int index)
{
	if (index < 0 || index >= m_Cells.size())
		return nullptr;
	QLayoutItem *item = m_Cells[index].Item;
	m_Cells.removeAt(index);
	invalidate();
	return item;
}

void CWrapRowsLayout::invalidate()
{
	QLayout::invalidate();
	m_NaturalValid = false;
	m_Rows.Valid = false;
}

const QVector<int> &CWrapRowsLayout::naturalWidths() const
{
	if (m_NaturalValid)
		return m_Natural;
	m_Natural = m_Widths;
	for (const SCell &cell : m_Cells)
	{
		// a column that is not set is as wide as the widest of its cells of one column
		if (cell.Span != 1 || cell.Column >= m_Natural.size() || m_Widths[cell.Column] > 0 || cell.Item->isEmpty())
			continue;
		const int width = std::max(cell.Item->sizeHint().width(), cell.Item->minimumSize().width());
		m_Natural[cell.Column] = std::max(m_Natural[cell.Column], width);
	}
	m_NaturalValid = true;
	return m_Natural;
}

int CWrapRowsLayout::lineWidth(int from, int to, bool shrunk) const
{
	const QVector<int> &natural = naturalWidths();
	int width = 0;
	for (int c = from; c < to; ++c)
		width += shrunk && m_Shrunk[c] >= 0 ? std::min(m_Shrunk[c], natural[c]) : natural[c];
	return width + std::max(0, to - from - 1) * m_ColumnSpacing;
}

int CWrapRowsLayout::oneLineWidth() const
{
	return lineWidth(0, columnCount(), false);
}

int CWrapRowsLayout::wrappedWidth() const
{
	if (m_First <= 0 || m_First >= columnCount())
		return lineWidth(0, columnCount(), true);
	return std::max(lineWidth(0, m_First, true), m_Indent + lineWidth(m_First, columnCount(), true));
}

bool CWrapRowsLayout::wrapsAt(int width) const
{
	// nothing to put on a second line: one line
	if (m_First <= 0 || m_First >= columnCount() || m_Wrap == WrapNever)
		return false;
	if (m_Wrap == WrapAlways)
		return true;
	const QMargins margins = contentsMargins();
	return width - margins.left() - margins.right() < oneLineWidth();
}

CWrapRowsLayout::SColumns CWrapRowsLayout::placeColumns(int width, bool wrapped) const
{
	const QVector<int> &natural = naturalWidths();
	const int count = columnCount();
	SColumns columns;
	columns.X.fill(0, count);
	columns.Width = natural;
	// a line from a column to another, from a place: a line wider than the layout takes the room from the columns that
	// may shrink, in their order
	const auto placeLine = [&](int from, int to, int start) {
		int over = start + lineWidth(from, to, false) - width;
		for (int c = from; c < to && over > 0; ++c)
		{
			if (m_Shrunk[c] < 0 || m_Shrunk[c] >= natural[c])
				continue;
			const int taken = std::min(over, natural[c] - m_Shrunk[c]);
			columns.Width[c] -= taken;
			over -= taken;
		}
		int x = start;
		for (int c = from; c < to; ++c)
		{
			columns.X[c] = x;
			x += columns.Width[c] + m_ColumnSpacing;
		}
	};
	if (wrapped)
	{
		placeLine(0, m_First, 0);
		placeLine(m_First, count, m_Indent);
	}
	else
	{
		placeLine(0, count, 0);
	}
	return columns;
}

int CWrapRowsLayout::lineOfCell(const SCell &cell, bool wrapped) const
{
	return wrapped && cell.Column >= m_First ? 1 : 0;
}

int CWrapRowsLayout::endOfCell(const SCell &cell, bool wrapped) const
{
	const int end = std::min(cell.Column + cell.Span, columnCount());
	return wrapped && cell.Column < m_First ? std::min(end, m_First) : end;
}

const CWrapRowsLayout::SRows &CWrapRowsLayout::measureRows(int width, bool wrapped) const
{
	if (m_Rows.Valid && m_Rows.Wrapped == wrapped && m_Rows.Width == width)
		return m_Rows;
	const SColumns columns = placeColumns(width, wrapped);
	const int rows = rowCount();
	m_Rows.First.fill(0, rows);
	m_Rows.Second.fill(0, rows);
	for (const SCell &cell : m_Cells)
	{
		if (cell.Item->isEmpty() || columnCount() == 0)
			continue;
		const int end = endOfCell(cell, wrapped);
		const int room = columns.X[end - 1] + columns.Width[end - 1] - columns.X[cell.Column];
		int height = cell.Item->hasHeightForWidth() ? cell.Item->heightForWidth(room) : cell.Item->sizeHint().height();
		height = std::max(height, cell.Item->minimumSize().height());
		QVector<int> &line = lineOfCell(cell, wrapped) == 1 ? m_Rows.Second : m_Rows.First;
		line[cell.Row] = std::max(line[cell.Row], height);
	}
	m_Rows.Valid = true;
	m_Rows.Wrapped = wrapped;
	m_Rows.Width = width;
	return m_Rows;
}

int CWrapRowsLayout::heightFor(int width, bool wrapped) const
{
	const QMargins margins = contentsMargins();
	const SRows &rows = measureRows(width - margins.left() - margins.right(), wrapped);
	int height = 0;
	bool any = false;
	for (int r = 0; r < rows.First.size(); ++r)
	{
		const int first = rows.First[r], second = rows.Second[r];
		if (first == 0 && second == 0)
			continue;
		if (any)
			height += m_RowSpacing;
		any = true;
		height += first + second + (first > 0 && second > 0 ? m_LineSpacing : 0);
	}
	return height + margins.top() + margins.bottom();
}

int CWrapRowsLayout::heightForWidth(int width) const
{
	return heightFor(width, wrapsAt(width));
}

QSize CWrapRowsLayout::sizeHint() const
{
	const QMargins margins = contentsMargins();
	const bool wrapped = m_Wrap == WrapAlways && m_First > 0 && m_First < columnCount();
	const int content = wrapped ? std::max(lineWidth(0, m_First, false), m_Indent + lineWidth(m_First, columnCount(), false)) : oneLineWidth();
	const int width = content + margins.left() + margins.right();
	return QSize(width, heightFor(width, wrapped));
}

QSize CWrapRowsLayout::minimumSize() const
{
	// as narrow as its two lines with what may shrink shrunk, whatever wrap is set: the owner that sets the wrap of several
	// layouts from their width must be able to give them less than one line takes
	const QMargins margins = contentsMargins();
	const int oneLine = oneLineWidth() + margins.left() + margins.right();
	return QSize(wrappedWidth() + margins.left() + margins.right(), heightFor(oneLine, false));
}

void CWrapRowsLayout::setGeometry(const QRect &rect)
{
	QLayout::setGeometry(rect);
	const QRect area = rect.marginsRemoved(contentsMargins());
	m_Wrapped = wrapsAt(rect.width());
	if (columnCount() == 0)
		return;
	const SColumns columns = placeColumns(area.width(), m_Wrapped);
	const SRows &rows = measureRows(area.width(), m_Wrapped);
	// where each row starts
	QVector<int> tops(rows.First.size(), 0);
	int y = area.top();
	bool any = false;
	for (int r = 0; r < rows.First.size(); ++r)
	{
		const int first = rows.First[r], second = rows.Second[r];
		if (first == 0 && second == 0)
		{
			tops[r] = y;
			continue;
		}
		if (any)
			y += m_RowSpacing;
		any = true;
		tops[r] = y;
		y += first + second + (first > 0 && second > 0 ? m_LineSpacing : 0);
	}
	for (const SCell &cell : m_Cells)
	{
		if (cell.Item->isEmpty())
			continue;
		const int end = endOfCell(cell, m_Wrapped);
		const int left = columns.X[cell.Column];
		const int room = columns.X[end - 1] + columns.Width[end - 1] - left;
		const bool second = lineOfCell(cell, m_Wrapped) == 1;
		const int first = rows.First[cell.Row];
		const int top = tops[cell.Row] + (second ? first + (first > 0 ? m_LineSpacing : 0) : 0);
		const int height = second ? rows.Second[cell.Row] : first;
		cell.Item->setGeometry(QRect(area.left() + left, top, room, height));
	}
}

int CWrapRowsLayout::lineOf(const QWidget *widget) const
{
	for (const SCell &cell : m_Cells)
	{
		if (cell.Item->widget() == widget)
			return lineOfCell(cell, m_Wrapped);
	}
	return -1;
}

} // namespace NLMTLUI
