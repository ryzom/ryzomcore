/**
 * \file material_list_model.h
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

#ifndef NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H
#define NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H

#include <QAbstractListModel>
#include <QImage>
#include <QPointer>
#include <QString>
#include <QVector>

#include "ui/edit_interfaces.h"

class CSampleCache;

/**
 * One slot per row: a material of the open model, at one of the places the Materials panel lists it.
 * The roles:
 * - Qt::DisplayRole: the material name;
 * - Qt::DecorationRole and SampleRole: the sample, a QImage sampleSize() pixels square (times the
 *   pixel ratio): the last one drawn of the material, else the picture of a sample that waits or that
 *   cannot be drawn (CSampleCache); asking for it draws it before the samples not shown;
 * - SampleStateRole: CSampleCache::TState of the sample of the material as it is now;
 * - MaterialIdRole: the id of the material in the document (quint64, stable across edits);
 * - ProblemRole: why the material cannot be edited or is not what it should be, empty when all is well;
 * - Qt::ToolTipRole: the name, the kind, where the material is used, the problem;
 * - MultiSubRole: a Multi/Sub-Object (the slot shows a mark); ReadOnlyRole: it cannot be edited (a mark
 *   too); SubIdRole: the ID of the slot of a Multi/Sub-Object the row stands for (from 1), -1 for a
 *   material in a place of its own; SlotOffRole: that slot is switched off.
 * The model draws its samples at the sample size the panel gives (setSampleSize) through the sample cache
 * and signals dataChanged when one is ready or its material changed. Every slot's sample is asked for when
 * the slots are set (CSampleCache::prefetch): the slots scrolled away are drawn after the slots shown.
 */
class CMaterialListModel : public QAbstractListModel
{
	Q_OBJECT

public:
	enum TRole
	{
		MaterialIdRole = Qt::UserRole + 1,
		SampleRole,
		ProblemRole,
		MultiSubRole,
		ReadOnlyRole,
		SubIdRole,
		SlotOffRole,
		SampleStateRole
	};

	/// A slot: a material, and the slot of a Multi/Sub-Object it stands for.
	struct SSlot
	{
		TMaterialId Id = 0;
		/// The ID of the slot (from 1), -1 for a material in a place of its own.
		int SubId = -1;
		bool Off = false;
	};

	CMaterialListModel(CSampleCache *cache, QObject *parent = nullptr);

	void setSlots(IMaterialList *list, const QVector<SSlot> &slots_);
	IMaterialList *list() const { return m_List; }
	const QVector<SSlot> &slotList() const { return m_Slots; }

	quint64 materialIdAt(int row) const;
	/// The first row of a material id; -1.
	int rowOfMaterial(quint64 id) const;

	void setSampleSize(int size);
	int sampleSize() const { return m_SampleSize; }
	/// Samples are drawn at the sample size times this (the device pixel ratio of the view).
	void setPixelRatio(qreal ratio);

	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
	Qt::ItemFlags flags(const QModelIndex &index) const override;

signals:
	void sampleSizeChanged(int size);

private:
	void onMaterialChanged(TMaterialId id);
	void onSampleReady(TMaterialId id);
	void changedRows(TMaterialId id, const QVector<int> &roles);
	/// The samples of the slots (all, or of one material) asked for, to be drawn after those shown.
	void prefetch(TMaterialId only = 0);
	int samplePixels() const;

	QPointer<CSampleCache> m_Cache;
	QPointer<IMaterialList> m_List;
	QVector<SSlot> m_Slots;
	int m_SampleSize = 64;
	qreal m_PixelRatio = 1.0;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H
