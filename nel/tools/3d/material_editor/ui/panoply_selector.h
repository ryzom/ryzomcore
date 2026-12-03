/**
 * \file panoply_selector.h
 * \brief The Panoply drop-down of the toolbar: Off, and the colors of each color slot the textures of the scene
 * have (skin, user color, hair, eyes), as the build workspace's panoply settings define them.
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

#ifndef NL_MATERIAL_EDITOR_PANOPLY_SELECTOR_H
#define NL_MATERIAL_EDITOR_PANOPLY_SELECTOR_H

#include <QToolButton>

#include <string>

class CPanoplyView;
class QAction;
class QMenu;

/**
 * Shows the state of a CPanoplyView: the variant shown ("Off", "FY U3") as its text, the slots in its menu. The
 * menu holds Off, then per slot a section with its colors, one checked: a color of a slot turns the colors on with
 * that color for the slot and the colors of the other slots as they are. Without slots it is disabled, the
 * reason in its tooltip.
 */
class CPanoplySelector : public QToolButton
{
	Q_OBJECT

public:
	explicit CPanoplySelector(QWidget *parent = nullptr);

	/// Follows the state of the view (its slots, the choice, the progress), and sends choices to it.
	void setView(CPanoplyView *view);
	QMenu *panoplyMenu() const { return m_Menu; }
	/// The action of a color of a slot (the menu's), or Off for an empty mask; null when the menu has none.
	QAction *action(const std::string &mask, const std::string &color) const;

signals:
	/// The user chose (the view has the choice already).
	void chosen();

private:
	void rebuild();
	void choose(QAction *action);

	CPanoplyView *m_View = nullptr;
	QMenu *m_Menu = nullptr;
	/// The slots the menu was made for ("skin:FY,MA|user:U1,..."), so that it is made again only when they change.
	QString m_Made;
};

#endif // NL_MATERIAL_EDITOR_PANOPLY_SELECTOR_H
