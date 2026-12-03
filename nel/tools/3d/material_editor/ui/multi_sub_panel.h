/**
 * \file multi_sub_panel.h
 * \brief The Multi/Sub-Object panel under the view: the number of sub-materials and their slots, as
 * the legacy Multi/Sub-Object basic parameters.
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

#ifndef NL_MATERIAL_EDITOR_MULTI_SUB_PANEL_H
#define NL_MATERIAL_EDITOR_MULTI_SUB_PANEL_H

#include "ui/edit_interfaces.h"

#include <QPointer>
#include <QVector>
#include <QWidget>

class CSampleCache;
class QCheckBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace NLMTLUI {
class CSpinner;
}

/**
 * The slots of the selected Multi/Sub-Object: "Number of Materials" with the count (a spinner that
 * takes edits only when the document can change the structure), then one row per slot in the
 * exporter's order: a small sample, the stored id, a wide button with the sub-material's name and
 * type, and the on/off switch where the slot has one. A click on a row's button selects that
 * sub-material for the Material panel; the selected row is marked. The rows scroll.
 */
class CMultiSubPanel : public QWidget
{
	Q_OBJECT

public:
	/// The size of the samples of the rows, in device independent pixels.
	static const int SampleSize = 22;

	explicit CMultiSubPanel(CSampleCache *cache, QWidget *parent = nullptr);

	/// The Multi/Sub-Object shown (0 shows nothing).
	void setMaterial(IMaterialList *list, TMaterialId multi);
	IMaterialList *list() const { return m_List; }
	TMaterialId material() const { return m_Multi; }

	/// Marks a slot (-1 none) without asking for the sub-material.
	void setSelectedSlot(int slot);
	int selectedSlot() const { return m_Selected; }

	int rowCount() const { return m_Rows.size(); }
	QPushButton *slotButton(int slot) const;
	QCheckBox *enableCheck(int slot) const;
	QLabel *idLabel(int slot) const;
	NLMTLUI::CSpinner *countSpinner() const { return m_Count; }

signals:
	/// A slot's button was clicked: the sub-material (0 for an empty slot) and the slot.
	void subMaterialSelected(TMaterialId id, int slot);

private:
	struct SRow
	{
		QWidget *Row = nullptr;
		QLabel *Sample = nullptr;
		QLabel *Id = nullptr;
		QPushButton *Button = nullptr;
		QCheckBox *Enable = nullptr;
		TMaterialId Material = 0;
	};

	void rebuild();
	void refreshRows();
	void refreshSample(int slot);
	void onMaterialChanged(TMaterialId id);
	void onSampleReady(TMaterialId id);

	CSampleCache *m_Cache;
	QPointer<IMaterialList> m_List;
	TMaterialId m_Multi = 0;
	int m_Selected = -1;
	NLMTLUI::CSpinner *m_Count;
	QScrollArea *m_Scroll;
	QWidget *m_RowsWidget;
	QVBoxLayout *m_RowsLayout;
	QVector<SRow> m_Rows;
};

#endif // NL_MATERIAL_EDITOR_MULTI_SUB_PANEL_H
