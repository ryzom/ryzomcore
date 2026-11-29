/**
 * \file material_list_model.cpp
 * \brief What the Materials panel shows: the interface the document implements, and a placeholder.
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

#include "ui/material_list_model.h"

#include <QPainter>
#include <QRadialGradient>

CMaterialListModel::CMaterialListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void CMaterialListModel::setSampleSize(int size)
{
	if (size == m_SampleSize || size <= 0)
		return;
	m_SampleSize = size;
	emit sampleSizeChanged(size);
	if (rowCount() > 0)
		emit dataChanged(index(0), index(rowCount() - 1));
}

CPlaceholderMaterialList::CPlaceholderMaterialList(QObject *parent)
    : CMaterialListModel(parent)
{
}

void CPlaceholderMaterialList::setEntries(const QVector<SEntry> &entries)
{
	beginResetModel();
	m_Entries = entries;
	endResetModel();
}

QImage CPlaceholderMaterialList::paintSwatch(const QColor &colour, int size)
{
	// the plain background of the samples (CSampleRenderer::Background)
	QImage image(size, size, QImage::Format_RGB32);
	image.fill(QColor(64, 64, 64));
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	const qreal radius = size * 0.44;
	const QPointF centre(size * 0.5, size * 0.5);
	QRadialGradient shading(centre - QPointF(radius * 0.35, radius * 0.35), radius * 1.4);
	shading.setColorAt(0.0, colour.lighter(160));
	shading.setColorAt(0.5, colour);
	shading.setColorAt(1.0, colour.darker(260));
	painter.setBrush(shading);
	painter.drawEllipse(centre, radius, radius);
	return image;
}

quint64 CPlaceholderMaterialList::materialIdAt(int row) const
{
	if (row < 0 || row >= m_Entries.size())
		return 0;
	return m_Entries[row].Id;
}

int CPlaceholderMaterialList::rowOfMaterial(quint64 id) const
{
	for (int i = 0; i < m_Entries.size(); ++i)
	{
		if (m_Entries[i].Id == id)
			return i;
	}
	return -1;
}

int CPlaceholderMaterialList::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : m_Entries.size();
}

QVariant CPlaceholderMaterialList::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() >= m_Entries.size())
		return QVariant();
	const SEntry &entry = m_Entries[index.row()];
	switch (role)
	{
	case Qt::DisplayRole:
		return entry.Name;
	case Qt::DecorationRole:
	case SampleRole:
		return paintSwatch(entry.Colour, sampleSize());
	case Qt::ToolTipRole:
		return entry.Problem.isEmpty() ? entry.Name : entry.Name + "\n" + entry.Problem;
	case MaterialIdRole:
		return entry.Id;
	case ProblemRole:
		return entry.Problem;
	default:
		return QVariant();
	}
}
