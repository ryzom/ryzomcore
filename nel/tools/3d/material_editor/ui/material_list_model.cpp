/**
 * \file material_list_model.cpp
 * \brief What a grid of the Materials panel shows: sample slots of materials of the open model.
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

#include "ui/sample_cache.h"

CMaterialListModel::CMaterialListModel(CSampleCache *cache, QObject *parent)
    : QAbstractListModel(parent)
    , m_Cache(cache)
{
	if (cache)
		connect(cache, &CSampleCache::sampleReady, this, &CMaterialListModel::onSampleReady);
}

void CMaterialListModel::setSlots(IMaterialList *list, const QVector<SSlot> &slots_)
{
	if (m_List)
		disconnect(m_List, nullptr, this, nullptr);
	beginResetModel();
	m_List = list;
	m_Slots = slots_;
	endResetModel();
	if (list)
		connect(list, &IMaterialList::materialChanged, this, [this](TMaterialId id) { onMaterialChanged(id); });
	prefetch();
}

int CMaterialListModel::samplePixels() const
{
	return qMax(1, qRound(sampleSize() * m_PixelRatio));
}

void CMaterialListModel::prefetch(TMaterialId only)
{
	if (!m_List || !m_Cache)
		return;
	const int pixels = samplePixels();
	for (const SSlot &slot : m_Slots)
	{
		SMaterialEntry entry;
		if ((only == 0 || slot.Id == only) && m_List->entry(slot.Id, entry))
			m_Cache->prefetch(entry.Id, entry.Revision, pixels);
	}
}

void CMaterialListModel::setSampleSize(int size)
{
	if (size == m_SampleSize || size <= 0)
		return;
	m_SampleSize = size;
	emit sampleSizeChanged(size);
	if (rowCount() > 0)
		emit dataChanged(index(0), index(rowCount() - 1));
	prefetch();
}

void CMaterialListModel::setPixelRatio(qreal ratio)
{
	if (qFuzzyCompare(ratio, m_PixelRatio) || ratio <= 0.0)
		return;
	m_PixelRatio = ratio;
	if (rowCount() > 0)
		emit dataChanged(index(0), index(rowCount() - 1));
	prefetch();
}

void CMaterialListModel::changedRows(TMaterialId id, const QVector<int> &roles)
{
	for (int row = 0; row < m_Slots.size(); ++row)
	{
		if (m_Slots[row].Id == id)
			emit dataChanged(index(row), index(row), roles);
	}
}

void CMaterialListModel::onMaterialChanged(TMaterialId id)
{
	if (!m_List || !m_Cache)
		return;
	// the material, and the Multi/Sub-Objects whose sample shows it
	SMaterialEntry entry;
	TMaterialId shown = id;
	m_Cache->noteEdited(id);
	changedRows(id, QVector<int>());
	prefetch(id);
	while (m_List->entry(shown, entry) && entry.Parent != 0)
	{
		shown = entry.Parent;
		m_Cache->noteEdited(shown);
		changedRows(shown, QVector<int>());
		prefetch(shown);
	}
}

void CMaterialListModel::onSampleReady(TMaterialId id)
{
	changedRows(id, QVector<int>() << Qt::DecorationRole << SampleRole << SampleStateRole << Qt::ToolTipRole);
}

quint64 CMaterialListModel::materialIdAt(int row) const
{
	return row >= 0 && row < m_Slots.size() ? m_Slots[row].Id : 0;
}

int CMaterialListModel::rowOfMaterial(quint64 id) const
{
	for (int row = 0; row < m_Slots.size(); ++row)
	{
		if (m_Slots[row].Id == id)
			return row;
	}
	return -1;
}

int CMaterialListModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : m_Slots.size();
}

Qt::ItemFlags CMaterialListModel::flags(const QModelIndex &index) const
{
	if (!index.isValid())
		return Qt::NoItemFlags;
	// a sample is dragged onto a node of the Scene panel or a surface of the view
	return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

QVariant CMaterialListModel::data(const QModelIndex &index, int role) const
{
	if (!m_List || !index.isValid() || index.row() >= m_Slots.size())
		return QVariant();
	const SSlot &slot = m_Slots[index.row()];
	SMaterialEntry entry;
	if (!m_List->entry(slot.Id, entry))
		return QVariant();
	switch (role)
	{
	case Qt::DisplayRole:
		return entry.Name.isEmpty() ? QString("(no name)") : entry.Name;
	case Qt::DecorationRole:
	case SampleRole: {
		const int pixels = samplePixels();
		QImage image = m_Cache ? m_Cache->sample(entry.Id, entry.Revision, pixels) : CSampleCache::pendingPicture(pixels);
		image.setDevicePixelRatio(m_PixelRatio);
		return image;
	}
	case SampleStateRole:
		return (int)(m_Cache ? m_Cache->state(entry.Id, entry.Revision, samplePixels()) : CSampleCache::StatePending);
	case Qt::ToolTipRole: {
		QStringList lines;
		lines << (entry.Name.isEmpty() ? QString("(no name)") : entry.Name);
		lines << SMaterialEntry::kindName(entry.Kind);
		if (slot.SubId > 0)
			lines << QString("In slot ID %1 of its Multi/Sub-Object%2").arg(slot.SubId).arg(slot.Off ? QString(", switched off") : QString());
		const QString uses = m_List->useText(entry.Id);
		if (!uses.isEmpty())
			lines << QString("Used: %1").arg(uses);
		if (!entry.Problem.isEmpty())
			lines << entry.Problem;
		const QString sampleError = m_Cache ? m_Cache->error(entry.Id) : QString();
		if (!sampleError.isEmpty())
			lines << "Sample: " + sampleError;
		lines << "Drag it onto a node of the Scene panel or a surface of the view to assign it.";
		return lines.join("\n");
	}
	case MaterialIdRole:
		return entry.Id;
	case ProblemRole:
		return entry.Problem;
	case MultiSubRole:
		return entry.Kind == SMaterialEntry::KindMultiSub;
	case ReadOnlyRole:
		return entry.ReadOnly;
	case SubIdRole:
		return slot.SubId;
	case SlotOffRole:
		return slot.Off;
	default:
		return QVariant();
	}
}
