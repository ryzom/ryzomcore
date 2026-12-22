/**
 * \file info_split.cpp
 * \brief A page of rollouts in two parts: the rollouts, and under them, at a height of the user's, what there is to say of what they show.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#include "ui/info_split.h"

#include <QResizeEvent>
#include <QScrollArea>
#include <QVBoxLayout>

#include "ui/panel_frame.h"

namespace {

/// The share of the page the section takes until the user gives it a height, in percent, and its least in that case
const int s_InfoShare = 22;
const int s_InfoDefault = 110;
/// What the handle leaves of the section and of the rollouts at least
const int s_InfoLeast = 56;
const int s_RolloutsLeast = 120;

} // namespace

CInfoSplit::CInfoSplit(const QString &name, const QString &title, QWidget *rollouts, QWidget *parent)
    : QSplitter(Qt::Vertical, parent)
    , m_RolloutsLeast(s_RolloutsLeast)
    , m_InfoLeast(s_InfoLeast)
{
	setObjectName(name + "Split");
	setChildrenCollapsible(false);
	rollouts->setMinimumHeight(s_RolloutsLeast);
	addWidget(rollouts);

	QWidget *content = new QWidget();
	m_InfoLayout = new QVBoxLayout(content);
	m_InfoLayout->setContentsMargins(4, 4, 4, 4);
	m_InfoLayout->setSpacing(4);
	m_Scroll = new QScrollArea();
	m_Scroll->setObjectName(name + "InfoScroll");
	m_Scroll->setFrameShape(QFrame::NoFrame);
	m_Scroll->setWidgetResizable(true);
	m_Scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_Scroll->setWidget(content);
	m_Info = new CPanelFrame(title, m_Scroll);
	m_Info->setObjectName(name + "Info");
	m_Info->setMinimumHeight(s_InfoLeast);
	m_Info->hide();
	addWidget(m_Info);
	setStretchFactor(0, 1);
	setStretchFactor(1, 0);
	// (the height is the user's alone: not what a low window leaves of it)
	connect(this, &QSplitter::splitterMoved, this, [this]() {
		if (isInfoShown() && sizes().value(1) > 0)
			m_InfoHeight = sizes().value(1);
	});
}

void CInfoSplit::setLeastHeights(int rollouts, int info)
{
	m_RolloutsLeast = rollouts;
	m_InfoLeast = info;
	widget(0)->setMinimumHeight(rollouts);
	m_Info->setMinimumHeight(info);
	place();
}

bool CInfoSplit::isInfoShown() const
{
	return !m_Info->isHidden();
}

void CInfoSplit::setInfoShown(bool shown)
{
	if (shown == isInfoShown())
		return;
	m_Info->setVisible(shown);
	m_Unplaced = shown;
	place();
}

void CInfoSplit::setInfoHeight(int height)
{
	m_InfoHeight = qMax(0, height);
	m_Unplaced = true;
	place();
}

void CInfoSplit::place()
{
	const int total = height() - handleWidth();
	if (!m_Unplaced || !isInfoShown() || !isVisible() || total <= 0)
		return;
	m_Unplaced = false;
	// the height it had, else its share, in a low page a third at the most; the rollouts keep their least height
	const int most = qMax(m_InfoLeast, total - m_RolloutsLeast);
	const int info = qBound(m_InfoLeast, m_InfoHeight > 0 ? m_InfoHeight : qMin(qMax(s_InfoDefault, total * s_InfoShare / 100), total / 3), most);
	setSizes(QList<int>() << total - info << info);
}

void CInfoSplit::showEvent(QShowEvent *event)
{
	QSplitter::showEvent(event);
	place();
}

void CInfoSplit::resizeEvent(QResizeEvent *event)
{
	QSplitter::resizeEvent(event);
	// a page that gets its size, and one that has the room for the height of the user again
	if (isInfoShown() && m_InfoHeight > 0 && sizes().value(1) < m_InfoHeight)
		m_Unplaced = true;
	place();
}
