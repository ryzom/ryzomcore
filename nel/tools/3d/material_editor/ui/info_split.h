/**
 * \file info_split.h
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

#ifndef NL_MATERIAL_EDITOR_INFO_SPLIT_H
#define NL_MATERIAL_EDITOR_INFO_SPLIT_H

#include <QSplitter>
#include <QString>

class CPanelFrame;
class QScrollArea;
class QVBoxLayout;

/**
 * The rollouts of a page and, under them, the section of what there is to say of the material, the nodes or the lights they show:
 * the errors, the warnings, the notes, what the export makes of it. Nothing is put between the name at the top of the page and its
 * rollouts, nor between these, so that they stay where they are whatever is selected.
 *
 * The section is shown while there is something in it (setInfoShown), else the rollouts have the whole height. The user sets its
 * height at the handle between them; it is kept while the section is hidden, while the window is too low for it, and from one
 * start to the next (infoHeight, which the window saves), as the width of Multi/Sub-Object beside the samples is. A higher
 * window gives its height to the rollouts. The section scrolls by itself, up and down only.
 */
class CInfoSplit : public QSplitter
{
	Q_OBJECT

public:
	/// The object names are "<name>Split", "<name>Info" (the section) and "<name>InfoScroll".
	CInfoSplit(const QString &name, const QString &title, QWidget *rollouts, QWidget *parent = nullptr);

	/// Where the content of the section goes, from its top.
	QVBoxLayout *infoLayout() const { return m_InfoLayout; }
	CPanelFrame *info() const { return m_Info; }
	QScrollArea *infoScroll() const { return m_Scroll; }

	void setInfoShown(bool shown);
	bool isInfoShown() const;

	/// The height the user gave the section; 0 for none yet, which is its share of the page.
	int infoHeight() const { return m_InfoHeight; }
	void setInfoHeight(int height);
	/// What the handle leaves of the rollouts and of the section at the least, for a page that has not the whole height of the
	/// window (120 and 56 pixels by default): the section never makes the window higher by being shown.
	void setLeastHeights(int rollouts, int info);

protected:
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;

private:
	void place();

	CPanelFrame *m_Info;
	QScrollArea *m_Scroll;
	QVBoxLayout *m_InfoLayout;
	int m_InfoHeight = 0;
	int m_RolloutsLeast;
	int m_InfoLeast;
	/// The section was shown or given a height while the page had no size (its tab is not shown): placed when it gets one.
	bool m_Unplaced = true;
};

#endif // NL_MATERIAL_EDITOR_INFO_SPLIT_H
