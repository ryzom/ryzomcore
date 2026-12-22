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
class CNoteList;
class QAction;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;

namespace NLMTLUI {
class CElidedLabel;
class CRolloutStack;
class IRolloutStateStore;
}

/**
 * The container of the rollouts: the name of the selected (sub-)material, a field that renames it
 * where the document allows it (one undo step; read-only with the reason as tooltip otherwise), with
 * the Multi/Sub-Object and slot of a sub-material beside it, and where the material is used ("on 3
 * nodes"); under it, a short line each with its mark (CNoteList), that the material cannot be edited and what is
 * wrong with it, the reasons and the remedies in the tooltips and behind Details; an inline
 * bar when the file changed on disk (Reload, Overwrite), and the rollouts of the NeL Material script in
 * a scroll area. Edits apply at once and Edit > Undo steps back; saving the file and reading it again
 * are actions of the file (the File menu and the toolbar).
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

	/// The title, the material's own when one is shown (its name and where a sub-material is).
	void setTitle(const QString &title);
	QString title() const;
	/// The name of the shown material, which renames it when the target can be renamed.
	QLineEdit *nameEdit() const { return m_NameEdit; }
	/// Where a sub-material is, after its name ("(Multi, ID 2)"); hidden for a top-level material.
	NLMTLUI::CElidedLabel *titleContext() const { return m_TitleContext; }
	/// What there is to say of the material, in full: the read-only reason, the problems and the notes of the last save, a
	/// line each; empty when none. The panel shows each in a few words (noteList).
	QString messageText() const;
	/// The lines under the title.
	CNoteList *noteList() const { return m_NoteList; }
	/// What the last save of the shown model reported (IEditorDocument::saveNotes): listed under the
	/// material's own messages until the next save, a revert or another model.
	void setSaveNotes(const QStringList &lines);
	const QStringList &saveNotes() const { return m_SaveNotes; }

	/// The bar of a file that changed on disk since it was loaded; Overwrite needs edits to write. writableAgain: the
	/// file did not change but was made writable since it was loaded read-only: the bar offers Reload alone.
	/// consequence: what Overwrite does to the version on disk now (its tooltip); withoutCopy: it would be replaced
	/// without a copy, which the bar says too in a few words, visible without hovering.
	void setDiskChanged(bool changed, const QString &fileName = QString(), bool hasEdits = true, bool writableAgain = false,
	    const QString &consequence = QString(), bool withoutCopy = false);
	/// The bar of a model that is loaded again before it takes edits (the editor's own copies of the file no longer agree):
	/// Reload alone, with what it costs; the text is the tooltip of the bar.
	void setReloadNeeded(const QString &text);
	bool isDiskBarVisible() const;
	QPushButton *reloadButton() const { return m_Reload; }
	QPushButton *overwriteButton() const { return m_Overwrite; }
	QLabel *diskText() const { return m_DiskText; }
	/// "Convert to NeL Material", shown for a Standard material.
	QPushButton *convertButton() const { return m_Convert; }
	/// What the export makes of a Standard material that is edited in place, in a line whose tooltip has the reasons (hidden for
	/// any other material).
	CNoteList *standardInfo() const { return m_StandardInfo; }

	CMaterialRollouts *rollouts() const { return m_Rollouts; }
	NLMTLUI::CRolloutStack *rolloutStack() const { return m_Stack; }
	/// Where the shown material is used (IMaterialEditTarget::useText), under its name.
	QLabel *useLabel() const { return m_Use; }

	/// The folders of the project: a path inside them is shown relative to them in the messages (the full
	/// path in the tooltip).
	void setPathBase(const QString &root, const QString &graphics);
	/// A text with the paths inside the project shown relative to it.
	QString shortenPaths(const QString &text) const;

	/// Where the shown model keeps its NeL data: the small selector of the header ("NeL data: in file /
	/// sidecar"), disabled with the reason as its tooltip when the model has no choice, and under it what the next save
	/// moves or replaces, a line each; hidden for a model without the choice (a .max file) and without a model. What holds of
	/// every save is in the tooltip of the selector.
	void setStorage(const IEditorDocument::SStorageState &state);
	QComboBox *storageSelector() const { return m_StorageSelector; }
	CNoteList *storageNote() const { return m_StorageNote; }

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;
	void changeEvent(QEvent *event) override;

signals:
	void reloadRequested();
	void overwriteRequested();
	/// The user chose where the NeL data goes.
	void storageRequested(bool inFile);

private:
	void updateState();
	/// The name typed into the field, to the target
	void commitName();
	/// The name field takes a name, or shows the name as a title with the reason as its tooltip
	void setNameEditable(bool editable, const QString &toolTip);

	QPointer<IMaterialEditTarget> m_Target;
	QWidget *m_StorageRow;
	QComboBox *m_StorageSelector;
	CNoteList *m_StorageNote;
	QLineEdit *m_NameEdit;
	NLMTLUI::CElidedLabel *m_TitleContext;
	QString m_TitleText;
	bool m_Renaming = false;
	CNoteList *m_NoteList;
	/// The texts of the notes in full.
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
	QLabel *m_Use;
	CNoteList *m_StandardInfo;
	QString m_Root;
	QString m_Graphics;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_PANEL_H
