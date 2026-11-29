/**
 * \file material_panel.cpp
 * \brief The Material panel: the rollouts of the selected material, with Revert and Save.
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

#include "ui/material_panel.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {

void bindButton(QPushButton *button, QAction *action)
{
	if (!action)
	{
		button->setEnabled(false);
		return;
	}
	button->setEnabled(action->isEnabled());
	button->setToolTip(action->toolTip());
	QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
	QObject::connect(action, &QAction::changed, button, [button, action]() {
		button->setEnabled(action->isEnabled());
		button->setToolTip(action->toolTip());
	});
}

} // namespace

CMaterialPanel::CMaterialPanel(QWidget *parent)
    : QWidget(parent)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);

	m_Title = new QLabel(this);
	m_Title->setObjectName("materialTitle");
	m_Title->setTextInteractionFlags(Qt::TextSelectableByMouse);
	QFont font = m_Title->font();
	font.setBold(true);
	m_Title->setFont(font);
	layout->addWidget(m_Title);

	m_Scroll = new QScrollArea(this);
	m_Scroll->setObjectName("rolloutScroll");
	m_Scroll->setWidgetResizable(true);
	m_Scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_Scroll->setFrameShape(QFrame::NoFrame);
	m_Rollouts = new QWidget(m_Scroll);
	m_RolloutLayout = new QVBoxLayout(m_Rollouts);
	m_RolloutLayout->setContentsMargins(0, 0, 0, 0);
	m_RolloutLayout->setSpacing(2);
	m_Placeholder = new QLabel("Select a material in the Materials panel or in the view.", m_Rollouts);
	m_Placeholder->setWordWrap(true);
	m_Placeholder->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	m_Placeholder->setForegroundRole(QPalette::PlaceholderText);
	m_RolloutLayout->addWidget(m_Placeholder);
	m_RolloutLayout->addStretch(1);
	m_Scroll->setWidget(m_Rollouts);
	layout->addWidget(m_Scroll, 1);

	QHBoxLayout *buttons = new QHBoxLayout();
	buttons->addStretch(1);
	m_Revert = new QPushButton("Revert", this);
	m_Revert->setObjectName("revertButton");
	m_Save = new QPushButton("Save", this);
	m_Save->setObjectName("saveButton");
	buttons->addWidget(m_Revert);
	buttons->addWidget(m_Save);
	layout->addLayout(buttons);

	setTitle(QString());
	m_Revert->setEnabled(false);
	m_Save->setEnabled(false);
}

void CMaterialPanel::setTitle(const QString &title)
{
	m_Title->setText(title.isEmpty() ? QString("No material selected") : title);
}

QString CMaterialPanel::title() const
{
	return m_Title->text();
}

void CMaterialPanel::addRollout(QWidget *rollout)
{
	// above the stretch
	m_RolloutLayout->insertWidget(m_RolloutLayout->count() - 1, rollout);
	m_Placeholder->hide();
}

void CMaterialPanel::clearRollouts()
{
	while (rolloutCount() > 0)
		delete rolloutAt(0);
	m_Placeholder->show();
}

int CMaterialPanel::rolloutCount() const
{
	// the placeholder and the stretch are not rollouts
	return m_RolloutLayout->count() - 2;
}

QWidget *CMaterialPanel::rolloutAt(int index) const
{
	if (index < 0 || index >= rolloutCount())
		return nullptr;
	return m_RolloutLayout->itemAt(index + 1)->widget();
}

void CMaterialPanel::setActions(QAction *revert, QAction *save)
{
	bindButton(m_Revert, revert);
	bindButton(m_Save, save);
}
