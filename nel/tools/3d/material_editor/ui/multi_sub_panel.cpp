/**
 * \file multi_sub_panel.cpp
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

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "ui/multi_sub_panel.h"
#include "ui/sample_cache.h"
#include "widgets/derived_palette.h"
#include "widgets/spinner.h"

const int CMultiSubPanel::SampleSize;

namespace {

/// The width of the id column.
const int s_IdWidth = 30;

} // namespace

CMultiSubPanel::CMultiSubPanel(CSampleCache *cache, QWidget *parent)
    : QWidget(parent)
    , m_Cache(cache)
{
	setObjectName("multiSubContent");
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 4, 6, 4);
	layout->setSpacing(3);

	// "Number of Materials" as the legacy panel shows it
	QHBoxLayout *top = new QHBoxLayout();
	top->setSpacing(6);
	QLabel *countLabel = new QLabel("Number of Materials:", this);
	m_Count = new NLMTLUI::CSpinner(this);
	m_Count->setObjectName("subMaterialCount");
	m_Count->setKind(NLMTLUI::CSpinner::Integer);
	m_Count->setRange(1, 1000);
	m_Count->setFixedWidth(56);
	m_Count->setEnabled(false);
	top->addWidget(countLabel);
	top->addWidget(m_Count);
	top->addStretch(1);
	layout->addLayout(top);

	// the column titles
	QHBoxLayout *header = new QHBoxLayout();
	header->setContentsMargins(0, 0, 0, 0);
	header->setSpacing(4);
	QLabel *idTitle = new QLabel("ID", this);
	idTitle->setFixedWidth(SampleSize + 4 + s_IdWidth);
	idTitle->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	QLabel *materialTitle = new QLabel("Sub-Material", this);
	materialTitle->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
	QLabel *enableTitle = new QLabel("On/Off", this);
	header->addWidget(idTitle);
	header->addWidget(materialTitle, 1);
	header->addWidget(enableTitle);
	layout->addLayout(header);

	m_Scroll = new QScrollArea(this);
	m_Scroll->setObjectName("subMaterialSlots");
	m_Scroll->setWidgetResizable(true);
	m_Scroll->setFrameShape(QFrame::StyledPanel);
	m_Scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_RowsWidget = new QWidget(m_Scroll);
	m_RowsLayout = new QVBoxLayout(m_RowsWidget);
	m_RowsLayout->setContentsMargins(2, 2, 2, 2);
	m_RowsLayout->setSpacing(2);
	m_RowsLayout->addStretch(1);
	m_Scroll->setWidget(m_RowsWidget);
	layout->addWidget(m_Scroll, 1);

	connect(m_Cache, &CSampleCache::sampleReady, this, &CMultiSubPanel::onSampleReady);
}

void CMultiSubPanel::setMaterial(IMaterialList *list, TMaterialId multi)
{
	if (m_List)
		disconnect(m_List, nullptr, this, nullptr);
	m_List = list;
	m_Multi = list ? multi : 0;
	m_Selected = -1;
	if (list)
	{
		connect(list, &IMaterialList::listChanged, this, &CMultiSubPanel::rebuild);
		connect(list, &IMaterialList::materialChanged, this, [this](TMaterialId id) { onMaterialChanged(id); });
	}
	rebuild();
}

void CMultiSubPanel::rebuild()
{
	for (SRow &row : m_Rows)
		delete row.Row;
	m_Rows.clear();
	const QVector<SSubMaterialSlot> slots_ = m_List && m_Multi ? m_List->subMaterials(m_Multi) : QVector<SSubMaterialSlot>();
	QString reason;
	const bool structure = m_List && m_Multi && m_List->canEditStructure(m_Multi, reason);
	m_Count->setValue(slots_.size());
	m_Count->setEnabled(structure);
	m_Count->setToolTip(structure ? QString("The number of sub-materials") : reason);
	for (int i = 0; i < slots_.size(); ++i)
	{
		const SSubMaterialSlot &slot = slots_[i];
		SRow row;
		row.Material = slot.Material;
		row.Row = new QWidget(m_RowsWidget);
		row.Row->setAutoFillBackground(true);
		QHBoxLayout *line = new QHBoxLayout(row.Row);
		line->setContentsMargins(2, 1, 2, 1);
		line->setSpacing(4);
		row.Sample = new QLabel(row.Row);
		row.Sample->setFixedSize(SampleSize + 2, SampleSize + 2);
		row.Sample->setFrameShape(QFrame::Box);
		row.Id = new QLabel(QString::number(slot.StoredId), row.Row);
		row.Id->setFixedWidth(s_IdWidth);
		row.Id->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		row.Button = new QPushButton(row.Row);
		row.Button->setObjectName(QString("subMaterial_%1").arg(i + 1));
		row.Button->setCheckable(true);
		row.Button->setAutoDefault(false);
		row.Button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		row.Enable = new QCheckBox(row.Row);
		row.Enable->setChecked(slot.Enabled);
		row.Enable->setVisible(slot.HasEnable);
		row.Enable->setEnabled(structure);
		row.Enable->setToolTip(structure ? QString("Slot %1 on or off").arg(slot.StoredId) : reason);
		line->addWidget(row.Sample);
		line->addWidget(row.Id);
		line->addWidget(row.Button, 1);
		line->addWidget(row.Enable);
		const int index = i;
		connect(row.Button, &QPushButton::clicked, this, [this, index]() {
			setSelectedSlot(index);
			emit subMaterialSelected(m_Rows[index].Material, index);
		});
		connect(row.Enable, &QCheckBox::clicked, this, [this, index](bool on) {
			if (m_List)
				m_List->requestSubMaterialEnabled(m_Multi, index, on);
		});
		m_RowsLayout->insertWidget(m_RowsLayout->count() - 1, row.Row);
		m_Rows.append(row);
	}
	refreshRows();
}

void CMultiSubPanel::refreshRows()
{
	for (int i = 0; i < m_Rows.size(); ++i)
	{
		SRow &row = m_Rows[i];
		SMaterialEntry entry;
		if (row.Material != 0 && m_List && m_List->entry(row.Material, entry))
		{
			row.Button->setText(QString("%1 (%2)").arg(entry.Name.isEmpty() ? QString("(no name)") : entry.Name, SMaterialEntry::kindName(entry.Kind)));
			row.Button->setToolTip(entry.Problem.isEmpty() ? entry.Name : entry.Name + "\n" + entry.Problem);
		}
		else
		{
			row.Button->setText("None");
			row.Button->setToolTip("The slot holds no material");
		}
		const bool selected = i == m_Selected;
		row.Button->setChecked(selected);
		// (of the theme in force: made again at a change of the palette)
		NLMTLUI::setDerivedPalette(row.Row, [selected](const QPalette &inherited, QPalette &own) {
			own.setColor(QPalette::Window, inherited.color(selected ? QPalette::Highlight : QPalette::Base));
			own.setColor(QPalette::WindowText, inherited.color(selected ? QPalette::HighlightedText : QPalette::Text));
		});
		refreshSample(i);
	}
}

void CMultiSubPanel::refreshSample(int slot)
{
	SRow &row = m_Rows[slot];
	const qreal ratio = devicePixelRatioF();
	const int pixels = qMax(1, qRound(SampleSize * ratio));
	QImage image;
	SMaterialEntry entry;
	if (row.Material != 0 && m_List && m_List->entry(row.Material, entry))
	{
		image = m_Cache->sample(row.Material, entry.Revision, pixels);
		// a sample that waits or cannot be drawn says so (its picture is no material)
		const CSampleCache::TState state = m_Cache->state(row.Material, entry.Revision, pixels);
		row.Sample->setToolTip(state == CSampleCache::StateFailed ? QString("Sample: %1").arg(m_Cache->error(row.Material))
		        : state == CSampleCache::StatePending             ? QString("The sample is being drawn.")
		                                                          : QString());
	}
	else
	{
		image = QImage(pixels, pixels, QImage::Format_RGB32);
		image.fill(QColor(40, 40, 40));
		row.Sample->setToolTip(QString());
	}
	image.setDevicePixelRatio(ratio);
	row.Sample->setPixmap(QPixmap::fromImage(image));
}

void CMultiSubPanel::setSelectedSlot(int slot)
{
	m_Selected = slot >= 0 && slot < m_Rows.size() ? slot : -1;
	refreshRows();
	if (m_Selected >= 0)
	{
		// once the rows have their places (new rows have none yet); the whole row, without the margin
		// of other rows that cut the first one at the top
		QTimer::singleShot(0, this, [this]() {
			if (m_Selected >= 0 && m_Selected < m_Rows.size())
				m_Scroll->ensureWidgetVisible(m_Rows[m_Selected].Row, 0, 0);
		});
	}
}

QPushButton *CMultiSubPanel::slotButton(int slot) const
{
	return slot >= 0 && slot < m_Rows.size() ? m_Rows[slot].Button : nullptr;
}

QCheckBox *CMultiSubPanel::enableCheck(int slot) const
{
	return slot >= 0 && slot < m_Rows.size() ? m_Rows[slot].Enable : nullptr;
}

QLabel *CMultiSubPanel::idLabel(int slot) const
{
	return slot >= 0 && slot < m_Rows.size() ? m_Rows[slot].Id : nullptr;
}

void CMultiSubPanel::onMaterialChanged(TMaterialId id)
{
	for (int i = 0; i < m_Rows.size(); ++i)
	{
		if (m_Rows[i].Material == id)
		{
			m_Cache->noteEdited(id);
			refreshRows();
			return;
		}
	}
}

void CMultiSubPanel::onSampleReady(TMaterialId id)
{
	for (int i = 0; i < m_Rows.size(); ++i)
	{
		if (m_Rows[i].Material == id)
			refreshSample(i);
	}
}
