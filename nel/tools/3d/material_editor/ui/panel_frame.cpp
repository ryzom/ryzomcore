/**
 * \file panel_frame.cpp
 * \brief A panel of the main window: a title strip over its content, as in the sketch.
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

#include "ui/panel_frame.h"

#include <QLabel>
#include <QVBoxLayout>

CPanelFrame::CPanelFrame(const QString &title, QWidget *content, QWidget *parent)
    : QFrame(parent)
{
	setFrameShape(QFrame::StyledPanel);
	setFrameShadow(QFrame::Plain);
	m_Layout = new QVBoxLayout(this);
	m_Layout->setContentsMargins(1, 1, 1, 1);
	m_Layout->setSpacing(0);

	// the title strip: the button shade of the palette, so it follows the theme
	m_Title = new QLabel(title, this);
	m_Title->setObjectName("panelTitle");
	m_Title->setAutoFillBackground(true);
	m_Title->setBackgroundRole(QPalette::Button);
	m_Title->setForegroundRole(QPalette::ButtonText);
	m_Title->setContentsMargins(6, 3, 6, 3);
	QFont font = m_Title->font();
	font.setBold(true);
	m_Title->setFont(font);
	m_Layout->addWidget(m_Title);

	if (content)
		setContent(content);
}

void CPanelFrame::setTitle(const QString &title)
{
	m_Title->setText(title);
}

QString CPanelFrame::title() const
{
	return m_Title->text();
}

void CPanelFrame::setBare(bool bare)
{
	m_Title->setVisible(!bare);
	setFrameShape(bare ? QFrame::NoFrame : QFrame::StyledPanel);
	const int margin = bare ? 0 : 1;
	m_Layout->setContentsMargins(margin, margin, margin, margin);
}

QWidget *CPanelFrame::setContent(QWidget *content)
{
	QWidget *previous = m_Content;
	if (previous)
	{
		m_Layout->removeWidget(previous);
		previous->setParent(nullptr);
	}
	m_Content = content;
	if (content)
		m_Layout->addWidget(content, 1);
	return previous;
}
