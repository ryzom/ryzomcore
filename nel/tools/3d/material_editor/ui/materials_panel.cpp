/**
 * \file materials_panel.cpp
 * \brief The Materials panel: the samples of the open model's materials in a grid.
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

#include "ui/materials_panel.h"
#include "ui/material_list_model.h"

#include <QItemSelectionModel>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace {

/// Room around the sample for its frame.
const int s_Frame = 3;

} // namespace

CSampleSlotDelegate::CSampleSlotDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QRect CSampleSlotDelegate::slotRect(const QRect &cell) const
{
	const int side = m_SampleSize + 2 * s_Frame;
	return QRect(cell.x() + (cell.width() - side) / 2, cell.y() + 3, side, side);
}

QSize CSampleSlotDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	Q_UNUSED(index);
	const int text = option.fontMetrics.height();
	return QSize(m_SampleSize + 2 * s_Frame + 10, m_SampleSize + 2 * s_Frame + text + 10);
}

void CSampleSlotDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	painter->save();
	const QPalette &palette = option.palette;
	const bool selected = (option.state & QStyle::State_Selected) != 0;
	const QRect slot = slotRect(option.rect);

	// the slot: a dark well with the sample, framed like the old sample slots
	painter->fillRect(slot, QColor(24, 24, 24));
	const QRect inner = slot.adjusted(s_Frame, s_Frame, -s_Frame, -s_Frame);
	const QImage sample = index.data(CMaterialListModel::SampleRole).value<QImage>();
	if (!sample.isNull())
		painter->drawImage(inner, sample);
	if (selected)
	{
		// the active slot of the old editor: white, with a dark line around so that it shows on any background
		painter->setBrush(Qt::NoBrush);
		painter->setPen(QColor(0, 0, 0));
		painter->drawRect(slot.adjusted(-1, -1, 0, 0));
		painter->setPen(QPen(QColor(255, 255, 255), 2));
		painter->drawRect(QRectF(slot).adjusted(1, 1, -1, -1));
	}
	else
	{
		painter->setPen(palette.color(QPalette::Mid));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(slot.adjusted(0, 0, -1, -1));
		painter->setPen(QColor(10, 10, 10));
		painter->drawRect(slot.adjusted(1, 1, -2, -2));
	}

	// the marks in the corners
	painter->setRenderHint(QPainter::Antialiasing);
	const qreal mark = qMax(7.0, m_SampleSize * 0.18);
	if (index.data(CMaterialListModel::MultiSubRole).toBool())
	{
		// three small stacked squares: the slot holds several materials
		const qreal step = mark * 0.28;
		for (int i = 2; i >= 0; --i)
		{
			const QRectF square(inner.right() - mark + 1 - i * step, inner.top() + i * step + 1, mark * 0.55, mark * 0.55);
			painter->setPen(QPen(QColor(0, 0, 0), 1));
			painter->setBrush(i == 0 ? QColor(255, 255, 255) : QColor(190, 190, 190));
			painter->drawRect(square);
		}
	}
	if (index.data(CMaterialListModel::ReadOnlyRole).toBool())
	{
		// a triangle in the corner, as the old slots marked a material
		QPainterPath corner;
		corner.moveTo(inner.right() + 1, inner.bottom() + 1 - mark);
		corner.lineTo(inner.right() + 1, inner.bottom() + 1);
		corner.lineTo(inner.right() + 1 - mark, inner.bottom() + 1);
		corner.closeSubpath();
		painter->setPen(Qt::NoPen);
		painter->setBrush(QColor(235, 150, 30));
		painter->drawPath(corner);
	}
	painter->setRenderHint(QPainter::Antialiasing, false);

	// the name under the slot, on the highlight when selected
	const int lineHeight = option.fontMetrics.height();
	const QRect textRect(option.rect.x() + 1, slot.bottom() + 3, option.rect.width() - 2, lineHeight + 1);
	const QString name = index.data(Qt::DisplayRole).toString();
	const QString shown = option.fontMetrics.elidedText(name, Qt::ElideMiddle, textRect.width() - 4);
	if (selected)
	{
		const int width = qMin(textRect.width(), option.fontMetrics.horizontalAdvance(shown) + 6);
		const QRect back(textRect.x() + (textRect.width() - width) / 2, textRect.y(), width, textRect.height());
		painter->fillRect(back, palette.color(QPalette::Highlight));
		painter->setPen(palette.color(QPalette::HighlightedText));
	}
	else
	{
		painter->setPen(palette.color(QPalette::Text));
	}
	painter->drawText(textRect, Qt::AlignHCenter | Qt::AlignVCenter, shown);
	if ((option.state & QStyle::State_HasFocus) && !selected)
	{
		painter->setPen(QPen(palette.color(QPalette::Highlight), 1, Qt::DotLine));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(slot.adjusted(-2, -2, 1, 1));
	}
	painter->restore();
}

CMaterialsPanel::CMaterialsPanel(QWidget *parent)
    : QWidget(parent)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	m_View = new QListView(this);
	m_View->setObjectName("materialsView");
	m_View->setViewMode(QListView::IconMode);
	m_View->setMovement(QListView::Static);
	m_View->setResizeMode(QListView::Adjust);
	m_View->setFlow(QListView::LeftToRight);
	m_View->setWrapping(true);
	m_View->setUniformItemSizes(true);
	m_View->setWordWrap(true);
	m_View->setTextElideMode(Qt::ElideMiddle);
	m_View->setSelectionMode(QAbstractItemView::SingleSelection);
	m_View->setFrameShape(QFrame::NoFrame);
	m_Delegate = new CSampleSlotDelegate(m_View);
	m_View->setItemDelegate(m_Delegate);
	// the slots sit on the panel's colour, a shade darker, as in the old editor
	QPalette viewPalette = m_View->palette();
	viewPalette.setColor(QPalette::Base, viewPalette.color(QPalette::Window).darker(108));
	m_View->setPalette(viewPalette);
	layout->addWidget(m_View);
	updateGrid();
}

void CMaterialsPanel::setModel(CMaterialListModel *model)
{
	if (m_View->selectionModel())
		disconnect(m_View->selectionModel(), nullptr, this, nullptr);
	m_Model = model;
	m_View->setModel(model);
	if (model)
	{
		model->setSampleSize(m_SampleSize);
		connect(m_View->selectionModel(), &QItemSelectionModel::currentChanged, this, &CMaterialsPanel::onCurrentChanged);
	}
	emit selectionCleared();
}

void CMaterialsPanel::setSampleSize(int size)
{
	m_SampleSize = size;
	if (m_Model)
		m_Model->setSampleSize(size);
	updateGrid();
}

void CMaterialsPanel::updateGrid()
{
	// a framed sample with a line of name under it
	const int text = m_View->fontMetrics().height();
	m_Delegate->setSampleSize(m_SampleSize);
	m_View->setIconSize(QSize(m_SampleSize, m_SampleSize));
	m_View->setGridSize(QSize(m_SampleSize + 18, m_SampleSize + text + 16));
}

bool CMaterialsPanel::selectMaterial(quint64 id)
{
	if (!m_Model)
		return false;
	const int row = m_Model->rowOfMaterial(id);
	if (row < 0)
		return false;
	m_View->setCurrentIndex(m_Model->index(row));
	return true;
}

bool CMaterialsPanel::selectedMaterial(quint64 &id) const
{
	if (!m_Model || !m_View->selectionModel())
		return false;
	const QModelIndex current = m_View->selectionModel()->currentIndex();
	if (!current.isValid())
		return false;
	id = m_Model->materialIdAt(current.row());
	return true;
}

void CMaterialsPanel::onCurrentChanged()
{
	quint64 id = 0;
	if (selectedMaterial(id))
		emit materialSelected(id);
	else
		emit selectionCleared();
}
