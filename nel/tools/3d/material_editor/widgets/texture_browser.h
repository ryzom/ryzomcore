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
#include <QCache>
#include <QHash>
#include <QImage>
#include <QListView>
#include <QPixmap>
#include <QStringList>
#include <QVector>

#include "widgets/thumbnail_cache.h"

class QSortFilterProxyModel;

namespace NLMTLUI {

class CThumbnailDelegate;
class CThumbnailProvider;

/// The texture files of one folder as a list model. Every row is a file; its thumbnail is requested from the
/// provider when a view first asks for it, so the files on the screen are made first and a file that is never shown
/// is never decoded. A change of folder cancels what was requested for the old one.
///
/// Roles: DisplayRole is the file name; FilePathRole the absolute path; DecorationRole and ThumbnailRole the thumbnail
/// as a QPixmap, its alpha drawn as transparency (an empty one until it is made); ColorThumbnailRole the color channels
/// as stored, opaque (an empty one for a grey picture, which NeL loads as an alpha texture without color);
/// AlphaThumbnailRole the alpha channel as a grey picture (an empty one for a texture without an alpha channel);
/// HasAlphaRole and HasColorRole whether the file has them; BrokenRole whether the file could not be read; ToolTipRole
/// the path, the size of the picture, its channels and, for a broken file, the reason.
///
/// The model keeps the thumbnail as the cache gives it (straight alpha) and makes the pictures of a row from it when a
/// view asks for them, so that both presentations come from one thumbnail without reading the file again; the
/// pictures made are kept in a bounded cache of their own.
class CTextureListModel : public QAbstractListModel
{
	Q_OBJECT

public:
	enum TRole
	{
		FilePathRole = Qt::UserRole + 1,
		ThumbnailRole,
		BrokenRole,
		LoadedRole,
		ColorThumbnailRole,
		AlphaThumbnailRole,
		HasAlphaRole,
		HasColorRole
	};

	/// The memory the pictures made from the thumbnails may take, in KiB
	static const int PictureCacheKiB = 64 * 1024;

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
		bool HasAlpha = false;
		bool HasColor = true;
		QString Error;
		QSize SourceSize;
		/// The thumbnail as it came, 8 bit RGBA with straight alpha
		QImage Image;
	};

	enum TPicture
	{
		PictureComposite,
		PictureColor,
		PictureAlpha
	};

	void requestThumbnail(int row) const;
	/// A picture of a row made from its thumbnail, kept in the picture cache; empty until the thumbnail is there
	QPixmap picture(int row, TPicture kind) const;
	static quint64 pictureKey(int row, TPicture kind) { return (quint64(row) << 2) | quint64(kind); }

	CThumbnailProvider *m_Provider;
	QString m_Directory;
	quint64 m_Generation = 0;
	qreal m_PixelRatio = 1.0;
	mutable QVector<SEntry> m_Entries;
	QHash<QString, int> m_Rows;
	mutable QCache<quint64, QPixmap> m_Pictures;
};

/// The thumbnail grid: the 128 pixel thumbnails with the file names under them (the grid of the 2016 dialog), one
/// selected at most, a double click or Enter chooses. A filter on the file name narrows the grid.
///
/// With the channels split, each cell holds two pictures side by side: the color channels as stored, opaque, and the
/// alpha channel in grey. A texture without an alpha channel shows a hatched box marked "no alpha" in the place of the
/// second picture, so that it is never taken for an alpha of 255; a grey picture, which NeL loads as an alpha texture,
/// shows a hatched box marked "no color" in the place of the first; a broken file shows its broken picture once.
class CTextureBrowser : public QListView
{
	Q_OBJECT

public:
	/// The size of a cell of the grid in device independent pixels
	static QSize cellSize();
	/// The size of a cell with the channels split: two thumbnail boxes side by side
	static QSize splitCellSize();
	/// The gap between the two pictures of a cell with the channels split
	static const int SplitGap = 6;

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

	/// Each cell shows the color and the alpha of its texture side by side (true), or the texture with its alpha as
	/// transparency (false, the default). The thumbnails are not made again.
	void setSplitChannels(bool split);
	bool splitChannels() const { return m_Split; }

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
	CThumbnailDelegate *m_Delegate = nullptr;
	QString m_Filter;
	QString m_SelectedFile; ///< what currentFileChanged last said
	bool m_Split = false;
};

} // namespace NLMTLUI

#endif // MTLED_TEXTURE_BROWSER_H
