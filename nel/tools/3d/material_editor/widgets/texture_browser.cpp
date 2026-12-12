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

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QPainter>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>

#include "widgets/thumbnail_provider.h"

namespace NLMTLUI {

const int CTextureListModel::PictureCacheKiB = 64 * 1024;
const int CTextureBrowser::SplitGap = 6;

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

/// The rectangle of a picture of this size centred in a box
QRect centredIn(const QRect &box, const QSize &size)
{
	return QRect(QPoint(box.center().x() - size.width() / 2, box.center().y() - size.height() / 2), size);
}

/// The thumbnail box that waits for its picture
void paintWaiting(QPainter *painter, const QStyleOptionViewItem &option, const QRect &box)
{
	painter->setPen(QPen(option.palette.color(QPalette::Mid), 1, Qt::DotLine));
	painter->setBrush(Qt::NoBrush);
	painter->drawRect(box.adjusted(0, 0, -1, -1));
}

} // namespace

/// The grid cells: the thumbnail, the file name under it, a frame of the selection; with the channels split, the color
/// and the alpha side by side
class CThumbnailDelegate : public QStyledItemDelegate
{
public:
	explicit CThumbnailDelegate(QObject *parent)
	    : QStyledItemDelegate(parent)
	{
	}

	void setSplit(bool split) { m_Split = split; }

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		Q_UNUSED(option);
		Q_UNUSED(index);
		return m_Split ? CTextureBrowser::splitCellSize() : CTextureBrowser::cellSize();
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
		const int width = m_Split ? 2 * thumbnail + CTextureBrowser::SplitGap : thumbnail;
		const QRect pictures(cell.left() + (cell.width() - width) / 2, cell.top() + 4, width, thumbnail);
		const QRect left(pictures.topLeft(), QSize(thumbnail, thumbnail));
		const QRect right = left.translated(thumbnail + CTextureBrowser::SplitGap, 0);
		// asking for the first picture of a row makes its thumbnail, the first time
		const QPixmap first = index.data(m_Split ? CTextureListModel::ColorThumbnailRole : CTextureListModel::ThumbnailRole).value<QPixmap>();
		if (!index.data(CTextureListModel::LoadedRole).toBool())
		{
			// not made yet
			paintWaiting(painter, option, m_Split ? left : pictures);
			if (m_Split)
				paintWaiting(painter, option, right);
		}
		else if (!m_Split || index.data(CTextureListModel::BrokenRole).toBool())
		{
			// the texture with its alpha as transparency; a broken file has one picture, also with the channels split
			const QPixmap pixmap = m_Split ? index.data(CTextureListModel::ThumbnailRole).value<QPixmap>() : first;
			const QRect image = centredIn(pictures, pixmap.size() / pixmap.devicePixelRatio());
			painter->fillRect(image, checker(option.palette));
			paintPicture(painter, option, image, pixmap);
		}
		else
		{
			// the two pictures as a pair, centred together: a picture smaller than its box stays beside the other; a grey
			// picture has its alpha only
			const bool hasColor = index.data(CTextureListModel::HasColorRole).toBool();
			const bool hasAlpha = index.data(CTextureListModel::HasAlphaRole).toBool();
			const QPixmap alpha = hasAlpha ? index.data(CTextureListModel::AlphaThumbnailRole).value<QPixmap>() : QPixmap();
			const QPixmap &sized = hasColor ? first : alpha;
			const QSize size = sized.size() / sized.devicePixelRatio();
			const QRect pair = centredIn(pictures, QSize(2 * size.width() + CTextureBrowser::SplitGap, size.height()));
			const QRect image(pair.topLeft(), size);
			if (hasColor)
				paintPicture(painter, option, image, first);
			else
				paintNone(painter, option, CTextureBrowser::tr("no color"), image, pictures, selected, true);
			const QRect alphaImage = image.translated(size.width() + CTextureBrowser::SplitGap, 0);
			if (hasAlpha)
				paintPicture(painter, option, alphaImage, alpha);
			else
				paintNone(painter, option, CTextureBrowser::tr("no alpha"), alphaImage, pictures, selected, false);
		}

		const QString name = index.data(Qt::DisplayRole).toString();
		const QRect text(pictures.left(), pictures.bottom() + 5, pictures.width(), option.fontMetrics.height());
		painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
		painter->setFont(option.font);
		painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, option.fontMetrics.elidedText(name, Qt::ElideRight, text.width()));
	}

private:
	void paintPicture(QPainter *painter, const QStyleOptionViewItem &option, const QRect &image, const QPixmap &pixmap) const
	{
		painter->drawPixmap(image, pixmap);
		painter->setPen(option.palette.color(QPalette::Mid));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(image.adjusted(-1, -1, 0, 0));
	}

	/// In the place of a picture the texture has no channels for ("no alpha", "no color"): a hatched box of the size of
	/// the other picture (wider and taller when the text needs it, growing away from the other picture, within the
	/// pictures of the cell), marked with the label
	void paintNone(QPainter *painter, const QStyleOptionViewItem &option, const QString &label, const QRect &image, const QRect &bounds, bool selected, bool growLeft) const
	{
		const QSize needed(option.fontMetrics.horizontalAdvance(label) + 10, option.fontMetrics.height() + 8);
		const QSize size = image.size().expandedTo(needed);
		const QPoint topLeft(growLeft ? image.right() + 1 - size.width() : image.left(), image.center().y() - size.height() / 2);
		const QRect place = QRect(topLeft, size).intersected(bounds);
		const QColor ink = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
		QColor hatch = ink;
		hatch.setAlpha(50);
		painter->fillRect(place, QBrush(hatch, Qt::BDiagPattern));
		painter->setPen(QPen(option.palette.color(QPalette::Mid), 1, Qt::DashLine));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(place.adjusted(0, 0, -1, -1));
		// the text on a plain strip, so that the hatching does not cross it
		const QRect strip = centredIn(place, QSize(needed.width() - 4, needed.height() - 4)).intersected(place.adjusted(1, 1, -1, -1));
		painter->fillRect(strip, option.palette.color(selected ? QPalette::Highlight : QPalette::Base));
		painter->setPen(ink);
		painter->setFont(option.font);
		painter->drawText(strip, Qt::AlignCenter | Qt::TextSingleLine, label);
	}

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
	bool m_Split = false;
};

CTextureListModel::CTextureListModel(CThumbnailProvider *provider, QObject *parent)
    : QAbstractListModel(parent)
    , m_Provider(provider)
{
	m_Pictures.setMaxCost(PictureCacheKiB);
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
	m_Pictures.clear();
	m_Directory.clear();

	QString problem;
	if (!QDir::isAbsolutePath(absoluteDirectory))
		problem = tr("The texture folder '%1' is not an absolute path.").arg(absoluteDirectory);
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
		return picture(index.row(), PictureComposite);
	case ColorThumbnailRole:
		requestThumbnail(index.row());
		return entry.HasColor ? picture(index.row(), PictureColor) : QPixmap();
	case AlphaThumbnailRole:
		requestThumbnail(index.row());
		return entry.HasAlpha ? picture(index.row(), PictureAlpha) : QPixmap();
	case HasAlphaRole:
		return entry.HasAlpha;
	case HasColorRole:
		return entry.HasColor;
	case BrokenRole:
		return entry.Broken;
	case LoadedRole:
		return entry.Loaded;
	case Qt::ToolTipRole: {
		QString text = QDir::toNativeSeparators(entry.Path);
		if (entry.Loaded && entry.SourceSize.isValid())
			text += QStringLiteral("\n%1 x %2").arg(entry.SourceSize.width()).arg(entry.SourceSize.height());
		if (entry.Loaded && !entry.Broken && !entry.HasColor)
			text += QStringLiteral("\n") + tr("A grey picture: NeL loads it as an alpha channel, without color");
		else if (entry.Loaded && !entry.Broken)
			text += QStringLiteral("\n") + (entry.HasAlpha ? tr("With an alpha channel") : tr("No alpha channel"));
		if (entry.Broken)
			text += QStringLiteral("\n") + entry.Error;
		return text;
	}
	default:
		return QVariant();
	}
}

QPixmap CTextureListModel::picture(int row, TPicture kind) const
{
	const SEntry &entry = m_Entries[row];
	if (!entry.Loaded || entry.Image.isNull())
		return QPixmap();
	const quint64 key = pictureKey(row, kind);
	if (const QPixmap *made = m_Pictures.object(key))
		return *made;
	QImage image;
	switch (kind)
	{
	case PictureColor:
		image = CThumbnailCache::colorPicture(entry.Image);
		break;
	case PictureAlpha:
		image = CThumbnailCache::alphaPicture(entry.Image);
		break;
	default:
		image = entry.Image;
		break;
	}
	QPixmap *pixmap = new QPixmap(QPixmap::fromImage(image));
	pixmap->setDevicePixelRatio(m_PixelRatio);
	const QPixmap result = *pixmap;
	// the cost in KiB; the cache takes the pixmap, and drops the ones used least long ago past its bound
	m_Pictures.insert(key, pixmap, std::max(1, int(qint64(image.width()) * image.height() * 4 / 1024)));
	return result;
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
	entry.HasAlpha = thumbnail.HasAlpha && !thumbnail.Broken;
	entry.HasColor = thumbnail.HasColor || thumbnail.Broken;
	entry.Error = thumbnail.Error;
	entry.SourceSize = thumbnail.SourceSize;
	entry.Image = thumbnail.Image;
	for (int kind = PictureComposite; kind <= PictureAlpha; ++kind)
		m_Pictures.remove(pictureKey(row, (TPicture)kind));
	const QModelIndex changed = index(row, 0);
	emit dataChanged(changed, changed);
}

QSize CTextureBrowser::cellSize()
{
	return QSize(144, 160);
}

QSize CTextureBrowser::splitCellSize()
{
	// two thumbnail boxes of 128 and the gap between them, with narrow margins: two cells take 536 pixels, so that a
	// grid as wide as the dialog's at its usual size holds two of them
	return QSize(2 * 128 + SplitGap + 6, 160);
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
	m_Delegate = new CThumbnailDelegate(this);
	setItemDelegate(m_Delegate);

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

void CTextureBrowser::setSplitChannels(bool split)
{
	if (split == m_Split)
		return;
	m_Split = split;
	m_Delegate->setSplit(split);
	// the cells change their size: the grid is laid out again, the selected texture kept in view
	setGridSize(split ? splitCellSize() : cellSize());
	doItemsLayout();
	if (currentIndex().isValid())
		scrollTo(currentIndex());
	viewport()->update();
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
