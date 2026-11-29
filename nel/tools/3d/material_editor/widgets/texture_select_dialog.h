/**
 * \file texture_select_dialog.h
 * \brief The Select Texture dialog: texture folders on the left, thumbnails on the right.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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
#include <QList>
#include <QString>

class QFileIconProvider;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSplitter;
class QTreeView;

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
};

/// A folder of the list on the left: the text shown and the folder it stands for
struct STextureFolder
{
	QString DisplayPath;
	QString AbsolutePath;
};

/// The Select Texture dialog, rebuilt from the 2016 one: the folders to take textures from in a list on the left (the
/// application supplies them: the texture search paths of the project, the folder of the current file), a last entry
/// that opens a folder tree to pick any folder under a base folder, and on the right the thumbnails of the folder with
/// a filter field above them. Select or Enter takes the selected texture, a double click does too, Cancel leaves.
/// The result is the absolute path of the file.
///
/// The size of the dialog and the folder shown last are kept through ITextureDialogSettings. The thumbnails are made
/// on worker threads and kept in the cache.
class CTextureSelectDialog : public QDialog
{
	Q_OBJECT

public:
	/// \param cache makes the thumbnails; it must outlive the dialog
	explicit CTextureSelectDialog(CThumbnailCache *cache, QWidget *parent = nullptr);
	~CTextureSelectDialog() override;

	/// The folders of the list, in this order. The first one is shown unless the last folder of the settings or the
	/// current file says otherwise.
	void setFolders(const QList<STextureFolder> &folders);
	QList<STextureFolder> folders() const { return m_Folders; }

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
	/// The folder shown in the grid
	QString currentDirectory() const;

	/// \name The parts, for tests and for a shell that wants to place them
	///@{
	CTextureBrowser *browser() const { return m_Browser; }
	QListWidget *folderList() const { return m_FolderList; }
	QTreeView *folderTree() const { return m_Tree; }
	QLineEdit *filterEdit() const { return m_Filter; }
	QPushButton *selectButton() const { return m_SelectButton; }
	QPushButton *cancelButton() const { return m_CancelButton; }
	CThumbnailProvider *provider() const { return m_Provider; }
	/// The row of the entry that opens the folder tree; -1 when there is none
	int browseRow() const { return m_BrowseRow; }
	///@}

protected:
	void done(int result) override;

private slots:
	void onFolderRowChanged(int row);
	void onTreeCurrentChanged();
	void onFilterChanged(const QString &text);
	void onFileChosen(const QString &absolutePath);
	void onSelectionChanged(const QString &absolutePath);
	void onSelectClicked();
	void onBrowserError(const QString &message);
	void updateStatus();

private:
	void rebuildFolderList();
	/// Shows a folder in the grid and in the list or the tree; \return false when the dialog has no place for it
	bool showFolder(const QString &absolutePath);
	void applyInitialSelection();

	CThumbnailProvider *m_Provider = nullptr;
	CTextureBrowser *m_Browser = nullptr;
	QListWidget *m_FolderList = nullptr;
	QTreeView *m_Tree = nullptr;
	QFileSystemModel *m_FsModel = nullptr;
	QFileIconProvider *m_IconProvider = nullptr;
	QSplitter *m_LeftSplitter = nullptr;
	QLineEdit *m_Filter = nullptr;
	QLabel *m_Status = nullptr;
	QPushButton *m_SelectButton = nullptr;
	QPushButton *m_CancelButton = nullptr;

	QList<STextureFolder> m_Folders;
	QString m_BrowseBase;
	QString m_BrowseText;
	int m_BrowseRow = -1;
	ITextureDialogSettings *m_Settings = nullptr;
	QString m_CurrentFile;
	QString m_Selected;
	QString m_Error;
};

} // namespace NLMTLUI

#endif // MTLED_TEXTURE_SELECT_DIALOG_H
