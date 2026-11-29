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

#include "ui/sample_cache.h"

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

// ---------------------------------------------------------------------------------------------

CMaterialGridModel::CMaterialGridModel(CSampleCache *cache, QObject *parent)
    : CMaterialListModel(parent)
    , m_Cache(cache)
{
	connect(m_Cache, &CSampleCache::sampleReady, this, &CMaterialGridModel::onSampleReady);
}

void CMaterialGridModel::setList(IMaterialList *list)
{
	if (m_List)
		disconnect(m_List, nullptr, this, nullptr);
	m_List = list;
	if (list)
	{
		connect(list, &IMaterialList::listChanged, this, &CMaterialGridModel::reload);
		connect(list, &IMaterialList::materialChanged, this, [this](TMaterialId id) { onMaterialChanged(id); });
		connect(list, &QObject::destroyed, this, [this]() {
			m_List = nullptr;
			reload();
		});
	}
	reload();
}

void CMaterialGridModel::setPixelRatio(qreal ratio)
{
	if (qFuzzyCompare(ratio, m_PixelRatio) || ratio <= 0.0)
		return;
	m_PixelRatio = ratio;
	if (rowCount() > 0)
		emit dataChanged(index(0), index(rowCount() - 1));
}

void CMaterialGridModel::reload()
{
	beginResetModel();
	m_Rows = m_List ? m_List->topLevel() : QVector<TMaterialId>();
	endResetModel();
}

void CMaterialGridModel::onMaterialChanged(TMaterialId id)
{
	if (!m_List)
		return;
	// a sub-material changes the sample of its Multi/Sub-Object
	SMaterialEntry entry;
	TMaterialId shown = id;
	while (m_List->entry(shown, entry) && entry.Parent != 0)
		shown = entry.Parent;
	m_Cache->noteEdited(shown);
	const int row = m_Rows.indexOf(shown);
	if (row >= 0)
		emit dataChanged(index(row), index(row));
}

void CMaterialGridModel::onSampleReady(TMaterialId id)
{
	const int row = m_Rows.indexOf(id);
	if (row >= 0)
		emit dataChanged(index(row), index(row), QVector<int>() << Qt::DecorationRole << SampleRole);
}

quint64 CMaterialGridModel::materialIdAt(int row) const
{
	return row >= 0 && row < m_Rows.size() ? m_Rows[row] : 0;
}

int CMaterialGridModel::rowOfMaterial(quint64 id) const
{
	return m_Rows.indexOf(id);
}

int CMaterialGridModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : m_Rows.size();
}

QVariant CMaterialGridModel::data(const QModelIndex &index, int role) const
{
	if (!m_List || !index.isValid() || index.row() >= m_Rows.size())
		return QVariant();
	SMaterialEntry entry;
	if (!m_List->entry(m_Rows[index.row()], entry))
		return QVariant();
	switch (role)
	{
	case Qt::DisplayRole:
		return entry.Name.isEmpty() ? QString("(no name)") : entry.Name;
	case Qt::DecorationRole:
	case SampleRole: {
		const int pixels = qMax(1, qRound(sampleSize() * m_PixelRatio));
		QImage image = m_Cache->sample(entry.Id, entry.Revision, pixels);
		image.setDevicePixelRatio(m_PixelRatio);
		return image;
	}
	case Qt::ToolTipRole: {
		QString text = QString("%1\n%2").arg(entry.Name, SMaterialEntry::kindName(entry.Kind));
		if (!entry.Problem.isEmpty())
			text += "\n" + entry.Problem;
		const QString sampleError = m_Cache->error(entry.Id);
		if (!sampleError.isEmpty())
			text += "\nSample: " + sampleError;
		return text;
	}
	case MaterialIdRole:
		return entry.Id;
	case ProblemRole:
		return entry.Problem;
	case MultiSubRole:
		return entry.Kind == SMaterialEntry::KindMultiSub;
	case ReadOnlyRole:
		return entry.ReadOnly;
	default:
		return QVariant();
	}
}
