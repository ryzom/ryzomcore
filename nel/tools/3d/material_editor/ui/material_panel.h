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

#include <QPointer>
#include <QString>
#include <QWidget>

#include "ui/edit_interfaces.h"

class CMaterialRollouts;
class QAction;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;

namespace NLMTLUI {
class CRolloutStack;
class IRolloutStateStore;
}

/**
 * The container of the rollouts: a title naming the selected (sub-)material, under it the reason
 * why the material cannot be edited and what is wrong with it, an inline bar when the file changed
 * on disk (Reload, Overwrite), the rollouts of the NeL Material script in a scroll area, and
 * Revert and Save at the bottom. The buttons trigger the window's actions and follow their enabled
 * state and tooltip.
 */
class CMaterialPanel : public QWidget
{
	Q_OBJECT

public:
	/// How much wider than the legacy rollout the rollouts become in a wide panel.
	static constexpr double MaximumWidthFactor = 1.4;

	/// The open state of each rollout is kept in the store (not owned; may be null). scale: of the rollout
	/// layouts; 0 is 1, the display scale being the device pixel ratio Qt applies.
	explicit CMaterialPanel(NLMTLUI::IRolloutStateStore *store, QWidget *parent = nullptr, double scale = 0.0);
	~CMaterialPanel() override;

	/// The material shown; null shows none. A Standard material shows its reason and no rollouts.
	void setTarget(IMaterialEditTarget *target);
	IMaterialEditTarget *target() const { return m_Target; }

	/// The title, the material's own when one is shown.
	void setTitle(const QString &title);
	QString title() const;
	/// The text under the title: the read-only reason, the problems and the notes of the last save;
	/// empty when none.
	QString messageText() const;
	/// What the last save of the shown model reported (IEditorDocument::saveNotes): listed under the
	/// material's own messages until the next save, a revert or another model.
	void setSaveNotes(const QStringList &lines);
	const QStringList &saveNotes() const { return m_SaveNotes; }

	/// The bar of a file that changed on disk since it was loaded; Overwrite needs edits to write. writableAgain: the
	/// file did not change but was made writable since it was loaded read-only: the bar offers Reload alone.
	void setDiskChanged(bool changed, const QString &fileName = QString(), bool hasEdits = true, bool writableAgain = false);
	bool isDiskBarVisible() const;
	QPushButton *reloadButton() const { return m_Reload; }
	QPushButton *overwriteButton() const { return m_Overwrite; }
	/// "Convert to NeL Material", shown for a Standard material.
	QPushButton *convertButton() const { return m_Convert; }

	CMaterialRollouts *rollouts() const { return m_Rollouts; }
	NLMTLUI::CRolloutStack *rolloutStack() const { return m_Stack; }
	QPushButton *revertButton() const { return m_Revert; }
	QPushButton *saveButton() const { return m_Save; }

	/// The buttons trigger these and follow their state; once, by the window that owns the actions.
	void setActions(QAction *revert, QAction *save);

	/// Where the shown model keeps its NeL data: the small selector of the header ("NeL data: in file /
	/// sidecar"), disabled with the reason as its tooltip when the model has no choice, and the note under
	/// it; hidden for a model without the choice (a .max file) and without a model.
	void setStorage(const IEditorDocument::SStorageState &state);
	QComboBox *storageSelector() const { return m_StorageSelector; }
	QLabel *storageNote() const { return m_StorageNote; }

signals:
	void reloadRequested();
	void overwriteRequested();
	/// The user chose where the NeL data goes.
	void storageRequested(bool inFile);

private:
	void updateState();

	QPointer<IMaterialEditTarget> m_Target;
	QWidget *m_StorageRow;
	QComboBox *m_StorageSelector;
	QLabel *m_StorageNote;
	QLabel *m_Title;
	QLabel *m_Message;
	/// The text of m_Message without its colours.
	QString m_MessageText;
	QStringList m_SaveNotes;
	QFrame *m_DiskBar;
	QLabel *m_DiskText;
	QPushButton *m_Reload;
	QPushButton *m_Overwrite;
	QPushButton *m_Convert;
	NLMTLUI::CRolloutStack *m_Stack;
	CMaterialRollouts *m_Rollouts;
	QLabel *m_Placeholder;
	QPushButton *m_Revert;
	QPushButton *m_Save;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_PANEL_H
