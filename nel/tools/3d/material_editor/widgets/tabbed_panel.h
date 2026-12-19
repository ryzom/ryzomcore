/**
 * \file tabbed_panel.h
 * \brief A panel of pages behind a tab bar on one of its edges, which can fold to its tab bar.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#ifndef MTLED_TABBED_PANEL_H
#define MTLED_TABBED_PANEL_H

#include <QIcon>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QWidget>

class QBoxLayout;
class QFrame;
class QLabel;
class QStackedWidget;
class QTabBar;
class QToolButton;

namespace NLMTLUI {

/**
 * Pages behind a tab bar that runs along one edge of the panel: at the left or the right edge the tabs stand upright,
 * their text turned and their icon kept upright; at the bottom or the top edge they lie. Each tab has an icon, a text
 * and a name: the name is what the settings and the scripts know the page by, and is never shown.
 *
 * A click on a tab shows its page and leaves the keyboard focus where it is (the bar and the fold button take no
 * focus). The title line above the pages, off by default, shows the text of the tab shown.
 *
 * A panel that folds (setFoldable) closes its pages at a click on the tab that is shown, and opens them at a click on
 * any tab; the strip of the tabs stays, with a button at its end that folds and unfolds. Folded, the panel is as
 * high (or as wide) as its strip and no higher; the owner of a splitter it is in gives the room it leaves to the other
 * parts at foldedChanged (a splitter keeps the place of a part whose limit got lower).
 */
class CTabbedPanel : public QWidget
{
	Q_OBJECT

public:
	enum TEdge
	{
		EdgeWest,
		EdgeEast,
		EdgeSouth,
		EdgeNorth
	};

	explicit CTabbedPanel(TEdge edge, QWidget *parent = nullptr);

	TEdge edge() const { return m_Edge; }
	/// The tabs stand upright (the left and the right edge).
	bool isUpright() const { return m_Edge == EdgeWest || m_Edge == EdgeEast; }

	/// Adds a page (taken) behind a new tab; returns its index. The first page added is the one shown.
	int addTab(QWidget *page, const QIcon &icon, const QString &text, const QString &name);
	int count() const;
	QWidget *page(int index) const;
	/// The name of a tab; empty for an index out of range.
	QString tabName(int index) const;
	/// The tab of a name, or of a page; -1 when there is none.
	int indexOf(const QString &name) const;
	int indexOf(QWidget *page) const;
	/// The icon of a tab as it was given (the bar of an upright strip holds it turned, so that it is drawn upright).
	QIcon tabIcon(int index) const;
	void setTabIcon(int index, const QIcon &icon);
	QString tabText(int index) const;
	void setTabText(int index, const QString &text);
	void setTabToolTip(int index, const QString &toolTip);

	int currentIndex() const;
	QString currentName() const;
	QWidget *currentPage() const;
	/// Shows a page; a folded panel stays folded.
	void setCurrentIndex(int index);
	/// False when no tab has the name: the page shown stays.
	bool setCurrentName(const QString &name);

	/// The title line above the pages: the text of the tab shown.
	void setTitleShown(bool shown);
	bool isTitleShown() const { return m_TitleShown; }

	/// Whether a click on the tab shown folds the panel to its strip; the fold button shows with it.
	void setFoldable(bool foldable);
	bool isFoldable() const { return m_Foldable; }
	/// Folds or unfolds the panel, whether it is foldable by a click or not.
	void setFolded(bool folded);
	bool isFolded() const { return m_Folded; }
	/// The size the panel had as it was last folded (invalid when it never was): the size to give it back.
	QSize unfoldedSize() const { return m_UnfoldedSize; }

	/// The parts: the tab bar, the strip it is in (with the fold button), the frame of the pages with the title line, the
	/// pages. The owner names them (object names).
	QTabBar *tabBar() const { return m_Bar; }
	QWidget *strip() const { return m_Strip; }
	QToolButton *foldButton() const { return m_Fold; }
	QFrame *body() const { return m_Body; }
	QLabel *titleLabel() const { return m_Title; }
	QStackedWidget *pages() const { return m_Pages; }

signals:
	/// Another page is shown.
	void currentChanged(int index);
	/// The panel was folded or unfolded.
	void foldedChanged(bool folded);

private:
	void onTabClicked(int index);
	void updateTitle();
	void updateFold();

	TEdge m_Edge;
	QTabBar *m_Bar;
	QWidget *m_Strip;
	QToolButton *m_Fold;
	QFrame *m_Body;
	QLabel *m_Title;
	QStackedWidget *m_Pages;
	QStringList m_Names;
	QList<QIcon> m_Icons;
	bool m_TitleShown = false;
	bool m_Foldable = false;
	bool m_Folded = false;
	QSize m_UnfoldedSize;
};

} // namespace NLMTLUI

#endif // MTLED_TABBED_PANEL_H
