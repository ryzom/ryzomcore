/**
 * \file material_panel.h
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

#ifndef NL_MATERIAL_EDITOR_MATERIAL_PANEL_H
#define NL_MATERIAL_EDITOR_MATERIAL_PANEL_H

#include <QString>
#include <QWidget>

class QAction;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

/**
 * The container of the rollouts: a title naming the selected (sub-)material, a scroll area the
 * rollouts stack in from the top, and Revert and Save at the bottom. The buttons trigger the
 * window's actions and follow their enabled state and tooltip.
 */
class CMaterialPanel : public QWidget
{
	Q_OBJECT

public:
	explicit CMaterialPanel(QWidget *parent = nullptr);

	/// The selected material; an empty title shows that none is.
	void setTitle(const QString &title);
	QString title() const;

	/// Adds a rollout under the others; the panel takes it.
	void addRollout(QWidget *rollout);
	/// Deletes every rollout.
	void clearRollouts();
	int rolloutCount() const;
	QWidget *rolloutAt(int index) const;

	QScrollArea *scrollArea() const { return m_Scroll; }
	QPushButton *revertButton() const { return m_Revert; }
	QPushButton *saveButton() const { return m_Save; }

	/// The buttons trigger these and follow their state; once, by the window that owns the actions.
	void setActions(QAction *revert, QAction *save);

private:
	QLabel *m_Title;
	QScrollArea *m_Scroll;
	QWidget *m_Rollouts;
	QVBoxLayout *m_RolloutLayout;
	QLabel *m_Placeholder;
	QPushButton *m_Revert;
	QPushButton *m_Save;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_PANEL_H
