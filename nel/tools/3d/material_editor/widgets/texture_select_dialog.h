/**
 * \file texture_select_dialog.h
 * \brief The Select Texture dialog: texture folders on the left, thumbnails on the right.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#ifndef MTLED_TEXTURE_SELECT_DIALOG_H
#define MTLED_TEXTURE_SELECT_DIALOG_H

#include <QByteArray>
#include <QDialog>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

class QCheckBox;
class QFileIconProvider;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class QToolButton;
class QTreeView;
class QTreeWidget;
class QTreeWidgetItem;

namespace NLMTLUI {

class CTextureBrowser;
class CThumbnailCache;
class CThumbnailProvider;

/// What the dialog remembers between two uses; the application implements it with its settings
class ITextureDialogSettings
{
public:
	virtual ~ITextureDialogSettings() = default;
	/// The size and position of the dialog as saved by QWidget::saveGeometry(); empty when there is none yet
	virtual QByteArray dialogGeometry() const = 0;
	virtual void setDialogGeometry(const QByteArray &geometry) = 0;
	/// The absolute path of the folder that was shown last; empty when there is none yet
	virtual QString lastFolder() const = 0;
	virtual void setLastFolder(const QString &absoluteFolder) = 0;
	/// The group the folder was shown in (a folder may be listed in several); empty when none
	virtual QString lastGroup() const { return QString(); }
	virtual void setLastGroup(const QString &group) { Q_UNUSED(group); }
	/// Whether the thumbnails show the color and the alpha of each texture side by side
	virtual bool splitChannels() const { return false; }
	virtual void setSplitChannels(bool split) { Q_UNUSED(split); }
};

/// A folder of the list on the left: the text shown and the folder it stands for, and where it is listed
struct STextureFolder
{
	QString DisplayPath;
	QString AbsolutePath;
	/// The group it is listed under (a project of the build workspace); empty: an entry of its own
	QString Group = QString();
	/// The group is the project of the model being edited (it comes first): the group says so
	bool ModelProject = false;
	/// The small marks after the folder: the kinds of the lists that name it ("map", "water")
	QStringList Marks = QStringList();
	/// The folder does not exist: shown greyed with the mark "missing"
	bool Missing = false;
	/// Where it is named and why it is missing; the folder on disk is added
	QString ToolTip = QString();
};

/// The Select Texture dialog, rebuilt from the 2016 one: on the left the folders to take textures from (the
/// application supplies them: the texture folders of the projects of the build workspace, grouped by project
/// with the kind of each list as a mark, the texture search paths of the project, the folder of the current
/// file), a filter field above them, a line with what the application says about the folders once (a
/// workspace that is not there, entries it did not understand), and a last entry that opens a folder tree to
/// pick any folder under a base folder; on the right the thumbnails of the folder with a filter field above
/// them, and beside that filter the switch Split RGB and Alpha, which shows the color channels of every texture
/// as stored, opaque, beside its alpha channel in grey (CTextureBrowser::setSplitChannels). Select or Enter takes the
/// selected texture, a double click does too, Cancel leaves. The result is the absolute path of the file.
///
/// The folders are addressed by their row: the index in folders(), the browse entry after them. The size of the
/// dialog, the folder shown last and its group, and the switch are kept through ITextureDialogSettings. The
/// thumbnails are made on worker threads and kept in the cache.
class CTextureSelectDialog : public QDialog
{
	Q_OBJECT

public:
	/// \param cache makes the thumbnails; it must outlive the dialog
	explicit CTextureSelectDialog(CThumbnailCache *cache, QWidget *parent = nullptr);
	~CTextureSelectDialog() override;

	/// The folders of the list, in this order (a group where its first folder is). The first one that exists is
	/// shown unless the last folder of the settings or the current file says otherwise.
	void setFolders(const QList<STextureFolder> &folders);
	QList<STextureFolder> folders() const { return m_Folders; }
	/// New folders for the list, keeping the folder and the group shown (the Refresh of the application)
	void replaceFolders(const QList<STextureFolder> &folders);
	/// What the application says about the folders, above them; the details are listed under a link
	void setNotes(const QStringList &messages, const QStringList &details = QStringList());
	QStringList notes() const { return m_NoteMessages; }
	QStringList noteDetails() const { return m_NoteDetailLines; }

	/// Adds the entry that lets the user choose any folder under the base folder with a folder tree. An empty base
	/// takes the entry away.
	void setBrowseBase(const QString &baseFolder, const QString &entryText = QString());
	QString browseBase() const { return m_BrowseBase; }

	/// The settings are not owned. The saved size is restored now; the dialog saves it and the folder when it closes.
	void setSettings(ITextureDialogSettings *settings);

	/// Shows the folder of the file the slot has now and selects the file in it
	void setCurrentFile(const QString &absolutePath);

	/// The file chosen: the absolute path, empty until the dialog was accepted
	QString selectedFile() const { return m_Selected; }

	/// The thumbnails show the color and the alpha of each texture side by side (the switch Split RGB and Alpha)
	bool splitChannels() const;
	/// Sets the switch, as a click on it does (the settings follow, splitChannelsChanged is emitted on a change)
	void setSplitChannels(bool split);
	/// The folder shown in the grid
	QString currentDirectory() const;

	/// \name The folder rows: the folders, then the browse entry
	///@{
	int folderRowCount() const;
	/// The text of a row as the list shows it
	QString folderText(int row) const;
	/// The marks of a row ("map, water", "missing")
	QString folderMarks(int row) const;
	/// The group a row is listed under; empty for an entry of its own
	QString folderGroup(int row) const;
	/// The row of the folder shown; -1 when the current item is a group or there is none
	int currentFolderRow() const;
	/// Shows the folder of a row (its group is opened)
	void setCurrentFolderRow(int row);
	QTreeWidgetItem *folderItem(int row) const;
	/// The groups in their order
	QStringList groups() const;
	/// The row is hidden by the filter of the folders
	bool isFolderRowHidden(int row) const;
	///@}

	/// \name The parts, for tests and for a shell that wants to place them
	///@{
	CTextureBrowser *browser() const { return m_Browser; }
	/// The folders and their groups
	QTreeWidget *folderList() const { return m_FolderList; }
	QLineEdit *folderFilterEdit() const { return m_FolderFilter; }
	QToolButton *refreshButton() const { return m_Refresh; }
	QLabel *notesLabel() const { return m_Notes; }
	QPlainTextEdit *notesDetails() const { return m_NoteDetails; }
	/// The folder tree of the browse entry
	QTreeView *folderTree() const { return m_Tree; }
	QLineEdit *filterEdit() const { return m_Filter; }
	/// The switch Split RGB and Alpha
	QCheckBox *splitChannelsCheck() const { return m_SplitChannels; }
	QPushButton *selectButton() const { return m_SelectButton; }
	QPushButton *cancelButton() const { return m_CancelButton; }
	CThumbnailProvider *provider() const { return m_Provider; }
	/// The row of the entry that opens the folder tree; -1 when there is none
	int browseRow() const { return m_BrowseRow; }
	///@}

signals:
	/// Refresh was pressed: the application reads its folders again and gives them with replaceFolders()
	void refreshRequested();
	/// The switch Split RGB and Alpha changed
	void splitChannelsChanged(bool split);

protected:
	void done(int result) override;
	void showEvent(QShowEvent *event) override;

private slots:
	void onFolderItemChanged(QTreeWidgetItem *current);
	void onTreeCurrentChanged();
	void onFilterChanged(const QString &text);
	void onFolderFilterChanged(const QString &text);
	void onFileChosen(const QString &absolutePath);
	void onSelectionChanged(const QString &absolutePath);
	void onSelectClicked();
	void onBrowserError(const QString &message);
	void onSplitChannelsToggled(bool split);
	void updateStatus();

private:
	void rebuildFolderList();
	/// The current folder of the list in view, under the header of its group.
	void scrollToCurrentFolder();
	/// Shows a folder in the grid and in the list or the tree; \return false when the dialog has no place for it
	bool showFolder(const QString &absolutePath);
	void applyInitialSelection();
	/// Hides what the filter of the folders does not match and opens the groups it matches in
	void applyFolderFilter();
	int rowOf(const QTreeWidgetItem *item) const;

	CThumbnailProvider *m_Provider = nullptr;
	CTextureBrowser *m_Browser = nullptr;
	QTreeWidget *m_FolderList = nullptr;
	QLineEdit *m_FolderFilter = nullptr;
	QToolButton *m_Refresh = nullptr;
	QLabel *m_Notes = nullptr;
	QPlainTextEdit *m_NoteDetails = nullptr;
	QTreeView *m_Tree = nullptr;
	QFileSystemModel *m_FsModel = nullptr;
	QFileIconProvider *m_IconProvider = nullptr;
	QSplitter *m_LeftSplitter = nullptr;
	QLineEdit *m_Filter = nullptr;
	QCheckBox *m_SplitChannels = nullptr;
	QLabel *m_Status = nullptr;
	QPushButton *m_SelectButton = nullptr;
	QPushButton *m_CancelButton = nullptr;

	QList<STextureFolder> m_Folders;
	QList<QTreeWidgetItem *> m_FolderItems;
	QHash<QString, QTreeWidgetItem *> m_GroupItems;
	QTreeWidgetItem *m_BrowseItem = nullptr;
	/// The groups that were open before the filter of the folders opened its own
	QSet<QString> m_OpenBeforeFilter;
	bool m_Filtering = false;
	QStringList m_NoteMessages;
	QStringList m_NoteDetailLines;
	QString m_BrowseBase;
	QString m_BrowseText;
	int m_BrowseRow = -1;
	ITextureDialogSettings *m_Settings = nullptr;
	QString m_CurrentFile;
	/// The group a folder listed in several is shown in (the one of the settings)
	QString m_PreferredGroup;
	QString m_Selected;
	QString m_Error;
};

} // namespace NLMTLUI

#endif // MTLED_TEXTURE_SELECT_DIALOG_H
