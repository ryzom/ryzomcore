/**
 * \file panel_frame.h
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

#ifndef NL_MATERIAL_EDITOR_PANEL_FRAME_H
#define NL_MATERIAL_EDITOR_PANEL_FRAME_H

#include <QFrame>
#include <QString>

class QLabel;
class QVBoxLayout;

class CPanelFrame : public QFrame
{
	Q_OBJECT

public:
	/// The panel takes `content` (may be null: setContent later).
	CPanelFrame(const QString &title, QWidget *content, QWidget *parent = nullptr);

	void setTitle(const QString &title);
	QString title() const;
	/// Without its title strip and its frame: a panel that is the page of a tab is named and framed by the tabbed panel.
	void setBare(bool bare);

	QWidget *content() const { return m_Content; }
	/// Replaces the content; the previous one is handed back to the caller (unparented), or null.
	QWidget *setContent(QWidget *content);

private:
	QLabel *m_Title;
	QVBoxLayout *m_Layout;
	QWidget *m_Content = nullptr;
};

#endif // NL_MATERIAL_EDITOR_PANEL_FRAME_H
