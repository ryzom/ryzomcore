/**
 * \file texture_browser.cpp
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

#include "widgets/texture_browser.h"

#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QPainter>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>

#include "widgets/thumbnail_provider.h"

namespace NLMTLUI {

namespace {

/// One file has one key, whatever the spelling of its path
QString rowKey(const QString &absolutePath)
{
	QString path = QDir::cleanPath(QFileInfo(absolutePath).absoluteFilePath());
#ifdef Q_OS_WIN
	path = path.toLower();
#endif
	return path;
}

/// The grid cells: the thumbnail, the file name under it, a frame of the selection
class CThumbnailDelegate : public QStyledItemDelegate
{
public:
	explicit CThumbnailDelegate(QObject *parent)
	    : QStyledItemDelegate(parent)
	{
	}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		Q_UNUSED(option);
		Q_UNUSED(index);
		return CTextureBrowser::cellSize();
	}

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		const bool selected = option.state & QStyle::State_Selected;
		const QRect cell = option.rect.adjusted(2, 2, -2, -2);
		if (selected)
		{
			// the whole cell in the highlight colour, so that the name under the thumbnail is in the colour made for it
			painter->fillRect(cell, option.palette.color(QPalette::Highlight));
		}
		else if (option.state & QStyle::State_MouseOver)
		{
			QColor fill = option.palette.color(QPalette::Highlight);
			fill.setAlpha(40);
			painter->fillRect(cell, fill);
		}

		const int thumbnail = 128;
		const QRect box(cell.left() + (cell.width() - thumbnail) / 2, cell.top() + 4, thumbnail, thumbnail);
		const QPixmap pixmap = index.data(CTextureListModel::ThumbnailRole).value<QPixmap>();
		if (!pixmap.isNull())
		{
			const QSize size = pixmap.size() / pixmap.devicePixelRatio();
			const QRect image(QPoint(box.center().x() - size.width() / 2, box.center().y() - size.height() / 2), size);
			painter->fillRect(image, checker(option.palette));
			painter->drawPixmap(image, pixmap);
			painter->setPen(option.palette.color(QPalette::Mid));
			painter->setBrush(Qt::NoBrush);
			painter->drawRect(image.adjusted(-1, -1, 0, 0));
		}
		else
		{
			// not made yet
			painter->setPen(QPen(option.palette.color(QPalette::Mid), 1, Qt::DotLine));
			painter->setBrush(Qt::NoBrush);
			painter->drawRect(box.adjusted(0, 0, -1, -1));
		}

		const QString name = index.data(Qt::DisplayRole).toString();
		const QRect text(box.left(), box.bottom() + 5, thumbnail, option.fontMetrics.height());
		painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
		painter->setFont(option.font);
		painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, option.fontMetrics.elidedText(name, Qt::ElideRight, text.width()));
	}

private:
	/// The squares that show through a transparent picture; the two brushes are made when first needed
	QBrush checker(const QPalette &palette) const
	{
		const bool dark = palette.color(QPalette::Base).lightness() < 128;
		QBrush &brush = dark ? m_DarkChecker : m_LightChecker;
		if (brush.style() == Qt::NoBrush)
		{
			const QColor a = dark ? QColor(58, 58, 58) : QColor(224, 224, 224);
			const QColor b = dark ? QColor(80, 80, 80) : QColor(250, 250, 250);
			QPixmap tile(16, 16);
			QPainter painter(&tile);
			painter.fillRect(0, 0, 16, 16, a);
			painter.fillRect(0, 0, 8, 8, b);
			painter.fillRect(8, 8, 8, 8, b);
			painter.end();
			brush = QBrush(tile);
		}
		return brush;
	}

	mutable QBrush m_DarkChecker;
	mutable QBrush m_LightChecker;
};

} // namespace

CTextureListModel::CTextureListModel(CThumbnailProvider *provider, QObject *parent)
    : QAbstractListModel(parent)
    , m_Provider(provider)
{
	connect(provider, &CThumbnailProvider::thumbnailReady, this, &CTextureListModel::onThumbnail);
}

QStringList CTextureListModel::supportedExtensions()
{
	return QStringList() << QStringLiteral("tga") << QStringLiteral("png") << QStringLiteral("dds") << QStringLiteral("jpg") << QStringLiteral("jpeg");
}

bool CTextureListModel::isSupportedFile(const QString &fileName)
{
	return supportedExtensions().contains(QFileInfo(fileName).suffix().toLower());
}

bool CTextureListModel::setDirectory(const QString &absoluteDirectory)
{
	beginResetModel();
	m_Generation = m_Provider->newGeneration();
	m_Entries.clear();
	m_Rows.clear();
	m_Directory.clear();

	QString problem;
	if (!QDir::isAbsolutePath(absoluteDirectory))
		problem = tr("The texture folder '%1' is not an absolute path; the folders of the dialog are given as absolute paths.").arg(absoluteDirectory);
	else if (!QFileInfo(absoluteDirectory).isDir())
		problem = tr("The texture folder '%1' does not exist.").arg(QDir::toNativeSeparators(absoluteDirectory));
	if (problem.isEmpty())
	{
		m_Directory = QDir::cleanPath(absoluteDirectory);
		const QDir dir(m_Directory);
		const QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
		for (const QFileInfo &info : files)
		{
			if (!isSupportedFile(info.fileName()))
				continue;
			SEntry entry;
			entry.Path = QDir::cleanPath(info.absoluteFilePath());
			entry.Name = info.fileName();
			m_Rows.insert(rowKey(entry.Path), m_Entries.size());
			m_Entries.append(entry);
		}
	}
	endResetModel();
	if (!problem.isEmpty())
		emit errorOccurred(problem);
	return problem.isEmpty();
}

QString CTextureListModel::filePath(int row) const
{
	return row >= 0 && row < m_Entries.size() ? m_Entries[row].Path : QString();
}

int CTextureListModel::rowOfFile(const QString &absolutePath) const
{
	return m_Rows.value(rowKey(absolutePath), -1);
}

int CTextureListModel::loadedCount() const
{
	int count = 0;
	for (const SEntry &entry : m_Entries)
		if (entry.Loaded)
			++count;
	return count;
}

int CTextureListModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : m_Entries.size();
}

void CTextureListModel::requestThumbnail(int row) const
{
	SEntry &entry = m_Entries[row];
	if (entry.Requested)
		return;
	entry.Requested = true;
	m_Provider->request(m_Generation, entry.Path);
}

QVariant CTextureListModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= m_Entries.size() || index.column() != 0)
		return QVariant();
	const SEntry &entry = m_Entries[index.row()];
	switch (role)
	{
	case Qt::DisplayRole:
		return entry.Name;
	case FilePathRole:
		return entry.Path;
	case Qt::DecorationRole:
	case ThumbnailRole:
		// the first time a view asks for the picture of a row, the row is on the screen: it is made now
		requestThumbnail(index.row());
		return entry.Pixmap;
	case BrokenRole:
		return entry.Broken;
	case LoadedRole:
		return entry.Loaded;
	case Qt::ToolTipRole: {
		QString text = QDir::toNativeSeparators(entry.Path);
		if (entry.Loaded && entry.SourceSize.isValid())
			text += QStringLiteral("\n%1 x %2").arg(entry.SourceSize.width()).arg(entry.SourceSize.height());
		if (entry.Broken)
			text += QStringLiteral("\n") + entry.Error;
		return text;
	}
	default:
		return QVariant();
	}
}

void CTextureListModel::onThumbnail(quint64 generation, const QString &file, const SThumbnail &thumbnail)
{
	if (generation != m_Generation)
		return;
	const int row = m_Rows.value(rowKey(file), -1);
	if (row < 0)
		return;
	SEntry &entry = m_Entries[row];
	entry.Loaded = true;
	entry.Broken = thumbnail.Broken;
	entry.Error = thumbnail.Error;
	entry.SourceSize = thumbnail.SourceSize;
	entry.Pixmap = QPixmap::fromImage(thumbnail.Image);
	entry.Pixmap.setDevicePixelRatio(m_PixelRatio);
	const QModelIndex changed = index(row, 0);
	emit dataChanged(changed, changed);
}

QSize CTextureBrowser::cellSize()
{
	return QSize(144, 160);
}

CTextureBrowser::CTextureBrowser(CThumbnailProvider *provider, QWidget *parent)
    : QListView(parent)
{
	m_Model = new CTextureListModel(provider, this);
	m_Proxy = new QSortFilterProxyModel(this);
	m_Proxy->setSourceModel(m_Model);
	m_Proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_Proxy->setFilterRole(Qt::DisplayRole);
	setModel(m_Proxy);

	setViewMode(QListView::IconMode);
	setMovement(QListView::Static);
	setResizeMode(QListView::Adjust);
	setWrapping(true);
	setUniformItemSizes(true);
	setSelectionMode(QAbstractItemView::SingleSelection);
	setEditTriggers(QAbstractItemView::NoEditTriggers);
	setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	setSpacing(0);
	setGridSize(cellSize());
	setMouseTracking(true);
	setItemDelegate(new CThumbnailDelegate(this));

	connect(this, &QAbstractItemView::doubleClicked, this, &CTextureBrowser::onDoubleClicked);
	// The selected file follows the selection, not the current item: a mouse press moves the current
	// item before it selects it. A new folder or the filter can take the selection away without a
	// selection signal.
	connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, &CTextureBrowser::onSelectionChanged);
	connect(m_Proxy, &QAbstractItemModel::modelReset, this, &CTextureBrowser::onSelectionChanged);
	connect(m_Proxy, &QAbstractItemModel::rowsRemoved, this, &CTextureBrowser::onSelectionChanged);
	connect(m_Proxy, &QAbstractItemModel::layoutChanged, this, &CTextureBrowser::onSelectionChanged);
	connect(m_Model, &CTextureListModel::errorOccurred, this, &CTextureBrowser::errorOccurred);
}

bool CTextureBrowser::setDirectory(const QString &absoluteDirectory)
{
	return m_Model->setDirectory(absoluteDirectory);
}

QString CTextureBrowser::directory() const
{
	return m_Model->directory();
}

void CTextureBrowser::setNameFilter(const QString &text)
{
	m_Filter = text;
	m_Proxy->setFilterFixedString(text);
}

int CTextureBrowser::fileCount() const
{
	return m_Proxy->rowCount();
}

QString CTextureBrowser::pathOf(const QModelIndex &proxyIndex) const
{
	return proxyIndex.isValid() ? proxyIndex.data(CTextureListModel::FilePathRole).toString() : QString();
}

QString CTextureBrowser::selectedFile() const
{
	const QModelIndexList selected = selectionModel()->selectedIndexes();
	return selected.isEmpty() ? QString() : pathOf(selected.first());
}

bool CTextureBrowser::selectFile(const QString &absolutePath)
{
	const int row = m_Model->rowOfFile(absolutePath);
	if (row < 0)
		return false;
	const QModelIndex proxyIndex = m_Proxy->mapFromSource(m_Model->index(row, 0));
	if (!proxyIndex.isValid())
		return false;
	setCurrentIndex(proxyIndex);
	scrollTo(proxyIndex, QAbstractItemView::PositionAtCenter);
	return true;
}

void CTextureBrowser::onDoubleClicked(const QModelIndex &index)
{
	const QString path = pathOf(index);
	if (!path.isEmpty())
		emit fileActivated(path);
}

void CTextureBrowser::onSelectionChanged()
{
	const QString file = selectedFile();
	if (file == m_SelectedFile)
		return;
	m_SelectedFile = file;
	emit currentFileChanged(file);
}

void CTextureBrowser::keyPressEvent(QKeyEvent *event)
{
	if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && currentIndex().isValid())
	{
		event->accept();
		emit fileActivated(pathOf(currentIndex()));
		return;
	}
	QListView::keyPressEvent(event);
}

} // namespace NLMTLUI
