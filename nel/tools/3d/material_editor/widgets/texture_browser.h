/**
 * \file texture_browser.h
 * \brief The thumbnail grid of the texture selection: a model of the texture files of a folder and its view.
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

#ifndef MTLED_TEXTURE_BROWSER_H
#define MTLED_TEXTURE_BROWSER_H

#include <QAbstractListModel>
#include <QHash>
#include <QListView>
#include <QPixmap>
#include <QStringList>
#include <QVector>

#include "widgets/thumbnail_cache.h"

class QSortFilterProxyModel;

namespace NLMTLUI {

class CThumbnailProvider;

/// The texture files of one folder as a list model. Every row is a file; its thumbnail is requested from the
/// provider when a view first asks for it, so the files on the screen are made first and a file that is never shown
/// is never decoded. A change of folder cancels what was requested for the old one.
///
/// Roles: DisplayRole is the file name; FilePathRole the absolute path; DecorationRole and ThumbnailRole the thumbnail
/// as a QPixmap (an empty one until it is made); BrokenRole whether the file could not be read; ToolTipRole the path,
/// the size of the picture and, for a broken file, the reason.
class CTextureListModel : public QAbstractListModel
{
	Q_OBJECT

public:
	enum TRole
	{
		FilePathRole = Qt::UserRole + 1,
		ThumbnailRole,
		BrokenRole,
		LoadedRole
	};

	/// \param provider makes the thumbnails; it must outlive the model
	explicit CTextureListModel(CThumbnailProvider *provider, QObject *parent = nullptr);

	/// The file extensions that are listed (lower case, without the dot): what NLMISC::CBitmap reads
	static QStringList supportedExtensions();
	static bool isSupportedFile(const QString &fileName);

	/// Lists the texture files of a folder, by name. A folder that is not an absolute path or does not exist is an error:
	/// the list is emptied and errorOccurred() says what was asked.
	/// \return false after an error
	bool setDirectory(const QString &absoluteDirectory);
	QString directory() const { return m_Directory; }

	/// The absolute path of a row, empty for a row that does not exist
	QString filePath(int row) const;
	/// The row of a file, -1 when the folder does not list it
	int rowOfFile(const QString &absolutePath) const;
	/// The number of thumbnails that arrived
	int loadedCount() const;
	/// The generation of the work for the folder shown
	quint64 generation() const { return m_Generation; }
	/// Device pixels per pixel of the thumbnails (their size over the 128 pixels of the grid's box): a
	/// thumbnail made at the display scale is drawn sharp at its logical size
	void setThumbnailPixelRatio(qreal ratio) { m_PixelRatio = ratio; }

	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

signals:
	void errorOccurred(const QString &message);

private slots:
	void onThumbnail(quint64 generation, const QString &file, const NLMTLUI::SThumbnail &thumbnail);

private:
	struct SEntry
	{
		QString Path;
		QString Name;
		bool Requested = false;
		bool Loaded = false;
		bool Broken = false;
		QString Error;
		QSize SourceSize;
		QPixmap Pixmap;
	};

	void requestThumbnail(int row) const;

	CThumbnailProvider *m_Provider;
	QString m_Directory;
	quint64 m_Generation = 0;
	qreal m_PixelRatio = 1.0;
	mutable QVector<SEntry> m_Entries;
	QHash<QString, int> m_Rows;
};

/// The thumbnail grid: the 128 pixel thumbnails with the file names under them (the grid of the 2016 dialog), one
/// selected at most, a double click or Enter chooses. A filter on the file name narrows the grid.
class CTextureBrowser : public QListView
{
	Q_OBJECT

public:
	/// The size of a cell of the grid in device independent pixels
	static QSize cellSize();

	/// \param provider makes the thumbnails; it must outlive the browser
	explicit CTextureBrowser(CThumbnailProvider *provider, QWidget *parent = nullptr);

	CTextureListModel *textureModel() const { return m_Model; }
	QSortFilterProxyModel *filterModel() const { return m_Proxy; }

	/// Shows the texture files of a folder (an absolute path); \return false when that is not possible
	bool setDirectory(const QString &absoluteDirectory);
	QString directory() const;

	/// Only the files whose name contains the text (any case) are shown; an empty text shows all
	void setNameFilter(const QString &text);
	QString nameFilter() const { return m_Filter; }

	/// The absolute path of the selected file, empty when none is selected
	QString selectedFile() const;
	/// Selects a file of the folder and scrolls to it; \return false when the folder does not list it or the filter hides it
	bool selectFile(const QString &absolutePath);
	/// The number of files shown (after the filter)
	int fileCount() const;

signals:
	/// A file was chosen with a double click or Enter
	void fileActivated(const QString &absolutePath);
	/// The selected file changed, by any means (the path is empty when nothing is selected)
	void currentFileChanged(const QString &absolutePath);
	void errorOccurred(const QString &message);

protected:
	void keyPressEvent(QKeyEvent *event) override;

private slots:
	void onDoubleClicked(const QModelIndex &index);
	void onSelectionChanged();

private:
	QString pathOf(const QModelIndex &proxyIndex) const;

	CTextureListModel *m_Model = nullptr;
	QSortFilterProxyModel *m_Proxy = nullptr;
	QString m_Filter;
	QString m_SelectedFile; ///< what currentFileChanged last said
};

} // namespace NLMTLUI

#endif // MTLED_TEXTURE_BROWSER_H
