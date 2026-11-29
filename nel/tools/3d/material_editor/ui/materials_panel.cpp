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
#include <QVBoxLayout>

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
	// a sample with two lines of name under it
	const int text = m_View->fontMetrics().height();
	m_View->setIconSize(QSize(m_SampleSize, m_SampleSize));
	m_View->setGridSize(QSize(m_SampleSize + 16, m_SampleSize + text * 2 + 10));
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
