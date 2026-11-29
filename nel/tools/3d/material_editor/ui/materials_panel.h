/**
 * \file materials_panel.h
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

#ifndef NL_MATERIAL_EDITOR_MATERIALS_PANEL_H
#define NL_MATERIAL_EDITOR_MATERIALS_PANEL_H

#include <QStyledItemDelegate>
#include <QWidget>

class CMaterialListModel;
class QListView;

/// The sample slot of the legacy material editor: a square with a frame around the sample, white
/// for the selected slot, the name under it, and a mark in a corner for a Multi/Sub-Object (top
/// right) and for a material that cannot be edited (bottom right).
class CSampleSlotDelegate : public QStyledItemDelegate
{
	Q_OBJECT

public:
	explicit CSampleSlotDelegate(QObject *parent = nullptr);

	void setSampleSize(int size) { m_SampleSize = size; }
	int sampleSize() const { return m_SampleSize; }
	/// The square of the sample in a cell.
	QRect slotRect(const QRect &cell) const;

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
	int m_SampleSize = 64;
};

/// The grid of sample slots. Selecting a slot reports the material id; the model comes from the
/// document (CMaterialListModel).
class CMaterialsPanel : public QWidget
{
	Q_OBJECT

public:
	explicit CMaterialsPanel(QWidget *parent = nullptr);

	/// The model is not taken; null empties the grid.
	void setModel(CMaterialListModel *model);
	CMaterialListModel *model() const { return m_Model; }
	QListView *view() const { return m_View; }
	CSampleSlotDelegate *delegate() const { return m_Delegate; }

	/// The side of the samples, in device independent pixels; the model is told.
	void setSampleSize(int size);
	int sampleSize() const { return m_SampleSize; }

	/// Selects the slot of a material; false when the model has no such material.
	bool selectMaterial(quint64 id);
	/// The selected material; false when none is.
	bool selectedMaterial(quint64 &id) const;

signals:
	void materialSelected(quint64 id);
	void selectionCleared();

private:
	void updateGrid();
	void onCurrentChanged();

	QListView *m_View;
	CSampleSlotDelegate *m_Delegate;
	CMaterialListModel *m_Model = nullptr;
	int m_SampleSize = 64;
};

#endif // NL_MATERIAL_EDITOR_MATERIALS_PANEL_H
