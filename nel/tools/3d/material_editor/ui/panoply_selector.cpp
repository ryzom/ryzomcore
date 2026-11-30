/**
 * \file panoply_selector.cpp
 * \brief The Panoply drop-down of the toolbar.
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

#include "ui/panoply_selector.h"

#include "viewport/panoply_view.h"

#include <QActionGroup>
#include <QMenu>

namespace {

const char *s_What = "The colors of the character textures as the build's panoply makes them for the game, from the panoply settings of the project's build "
                     "workspace (MapPanoplySourceDirectories): each texture with masks is shown colored for the skin, user color, hair and eyes chosen here, as "
                     "the game shows the file of that variant. Off shows the textures as they are. Only the view changes: nothing is saved.";

} // namespace

CPanoplySelector::CPanoplySelector(QWidget *parent)
    : QToolButton(parent)
{
	setObjectName("panoplyButton");
	setPopupMode(QToolButton::InstantPopup);
	setToolButtonStyle(Qt::ToolButtonTextOnly);
	setAutoRaise(true);
	setText("Off");
	m_Menu = new QMenu(this);
	m_Menu->setObjectName("panoplyMenu");
	setMenu(m_Menu);
	connect(m_Menu, &QMenu::triggered, this, &CPanoplySelector::choose);
	setEnabled(false);
	setToolTip(QString("%1\n\nNo scene is open.").arg(s_What));
}

void CPanoplySelector::setView(CPanoplyView *view)
{
	if (m_View)
		disconnect(m_View, nullptr, this, nullptr);
	m_View = view;
	if (m_View)
		connect(m_View, &CPanoplyView::stateChanged, this, &CPanoplySelector::rebuild);
	rebuild();
}

void CPanoplySelector::rebuild()
{
	if (!m_View)
		return;
	const std::vector<CPanoplyView::SSlot> &colorSlots = m_View->colorSlots();
	QString made;
	for (const CPanoplyView::SSlot &slot : colorSlots)
	{
		QStringList colors;
		for (const std::string &color : slot.Colors)
			colors << QString::fromStdString(color);
		made += QString::fromStdString(slot.Mask) + ":" + colors.join(",") + "|";
	}
	if (made != m_Made || m_Menu->isEmpty())
	{
		m_Made = made;
		m_Menu->clear();
		QAction *off = m_Menu->addAction("Off");
		off->setCheckable(true);
		off->setData(QStringList() << QString() << QString());
		off->setToolTip("The textures as they are.");
		QActionGroup *offGroup = new QActionGroup(m_Menu);
		offGroup->addAction(off);
		for (const CPanoplyView::SSlot &slot : colorSlots)
		{
			m_Menu->addSection(slot.Title);
			QActionGroup *group = new QActionGroup(m_Menu);
			for (const std::string &color : slot.Colors)
			{
				QAction *action = m_Menu->addAction(QString::fromStdString(color));
				action->setCheckable(true);
				action->setData(QStringList() << QString::fromStdString(slot.Mask) << QString::fromStdString(color));
				group->addAction(action);
			}
		}
	}
	// the checks: Off, or the color shown of each slot
	const bool on = m_View->enabled() && !colorSlots.empty();
	for (QAction *action : m_Menu->actions())
	{
		const QStringList data = action->data().toStringList();
		if (data.size() != 2)
			continue;
		if (data[0].isEmpty())
		{
			action->setChecked(!on);
			continue;
		}
		for (const CPanoplyView::SSlot &slot : colorSlots)
		{
			if (slot.Mask == data[0].toStdString())
				action->setChecked(slot.Chosen == data[1].toStdString());
		}
	}
	setText(m_View->variantText());
	setEnabled(!colorSlots.empty());
	setToolTip(QString("%1\n\n%2").arg(s_What, m_View->stateText()));
}

QAction *CPanoplySelector::action(const std::string &mask, const std::string &color) const
{
	for (QAction *action : m_Menu->actions())
	{
		const QStringList data = action->data().toStringList();
		if (data.size() == 2 && data[0].toStdString() == mask && (mask.empty() || data[1].toStdString() == color))
			return action;
	}
	return nullptr;
}

void CPanoplySelector::choose(QAction *action)
{
	if (!m_View || !action)
		return;
	const QStringList data = action->data().toStringList();
	if (data.size() != 2)
		return;
	if (data[0].isEmpty())
	{
		m_View->setChoice(false, NLMTLDOC::TPanoplyChoice());
	}
	else
	{
		NLMTLDOC::TPanoplyChoice colors;
		colors[data[0].toStdString()] = data[1].toStdString();
		m_View->setChoice(true, colors);
	}
	emit chosen();
}
