/**
 * \file texture_select_dialog.cpp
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

#include "widgets/texture_select_dialog.h"

#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTreeView>
#include <QVBoxLayout>

#include "widgets/texture_browser.h"
#include "widgets/thumbnail_cache.h"
#include "widgets/thumbnail_provider.h"

namespace NLMTLUI {

namespace {

QPixmap paintFolder(int size)
{
	QPixmap pixmap(size, size);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing, true);
	const double u = size / 16.0;

	// the tab at the back, the body in front, a light edge along the top of the body
	QPainterPath tab;
	tab.addRoundedRect(QRectF(1 * u, 2.5 * u, 6.5 * u, 4 * u), 1 * u, 1 * u);
	painter.setPen(QPen(QColor(160, 110, 25, 230), qMax(1.0, 0.8 * u)));
	painter.setBrush(QColor(224, 170, 60));
	painter.drawPath(tab);

	QPainterPath body;
	body.addRoundedRect(QRectF(1 * u, 5 * u, 14 * u, 9 * u), 1.2 * u, 1.2 * u);
	QLinearGradient gradient(0, 5 * u, 0, 14 * u);
	gradient.setColorAt(0.0, QColor(255, 232, 140));
	gradient.setColorAt(0.5, QColor(246, 200, 80));
	gradient.setColorAt(1.0, QColor(228, 165, 40));
	painter.setBrush(gradient);
	painter.drawPath(body);
	painter.setPen(QPen(QColor(255, 250, 215, 200), qMax(1.0, 0.8 * u)));
	painter.drawLine(QPointF(2.2 * u, 6.2 * u), QPointF(13.8 * u, 6.2 * u));
	return pixmap;
}

QIcon folderIcon()
{
	QIcon icon;
	for (int size : { 16, 20, 24, 32 })
		icon.addPixmap(paintFolder(size));
	return icon;
}

/// Gives the folder tree the same painted folder as the list, and nothing from the system shell
class CFolderIconProvider : public QFileIconProvider
{
public:
	CFolderIconProvider()
	    : m_Icon(folderIcon())
	{
	}

	QIcon icon(IconType type) const override
	{
		Q_UNUSED(type);
		return m_Icon;
	}

	QIcon icon(const QFileInfo &info) const override
	{
		Q_UNUSED(info);
		return m_Icon;
	}

private:
	QIcon m_Icon;
};

/// Two spellings of one folder are one folder
QString folderKey(const QString &path)
{
	QString key = QDir::cleanPath(path);
#ifdef Q_OS_WIN
	key = key.toLower();
#endif
	return key;
}

} // namespace

CTextureSelectDialog::CTextureSelectDialog(CThumbnailCache *cache, QWidget *parent)
    : QDialog(parent)
{
	setWindowTitle(tr("Select Texture"));
	resize(900, 580);

	m_Provider = new CThumbnailProvider(cache, 0, this);

	QVBoxLayout *outer = new QVBoxLayout(this);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(6);

	QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setChildrenCollapsible(false);
	outer->addWidget(splitter, 1);

	// the left side: the folders, and under them the folder tree when the browse entry is chosen
	m_LeftSplitter = new QSplitter(Qt::Vertical, splitter);
	m_LeftSplitter->setChildrenCollapsible(false);
	m_FolderList = new QListWidget(m_LeftSplitter);
	m_FolderList->setIconSize(QSize(16, 16));
	m_FolderList->setTextElideMode(Qt::ElideMiddle);
	m_FolderList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_FolderList->setUniformItemSizes(true);
	m_FolderList->setSelectionMode(QAbstractItemView::SingleSelection);
	m_LeftSplitter->addWidget(m_FolderList);

	m_FsModel = new QFileSystemModel(this);
	m_IconProvider = new CFolderIconProvider;
	m_FsModel->setIconProvider(m_IconProvider);
	m_FsModel->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot);
	m_Tree = new QTreeView(m_LeftSplitter);
	m_Tree->setModel(m_FsModel);
	m_Tree->setHeaderHidden(true);
	m_Tree->setUniformRowHeights(true);
	m_Tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	for (int column = 1; column < 4; ++column)
		m_Tree->setColumnHidden(column, true);
	m_Tree->setVisible(false);
	m_LeftSplitter->addWidget(m_Tree);
	m_LeftSplitter->setStretchFactor(0, 1);
	m_LeftSplitter->setStretchFactor(1, 1);
	splitter->addWidget(m_LeftSplitter);

	// the right side: the filter and the thumbnails
	QWidget *right = new QWidget(splitter);
	QVBoxLayout *rightLayout = new QVBoxLayout(right);
	rightLayout->setContentsMargins(0, 0, 0, 0);
	rightLayout->setSpacing(4);
	m_Filter = new QLineEdit(right);
	m_Filter->setPlaceholderText(tr("Filter by file name"));
	m_Filter->setClearButtonEnabled(true);
	rightLayout->addWidget(m_Filter);
	m_Browser = new CTextureBrowser(m_Provider, right);
	// a cache made at the display scale (a size above the grid's 128 pixels) is drawn at its logical size
	if (cache)
		m_Browser->textureModel()->setThumbnailPixelRatio(qMax(1.0, (qreal)cache->thumbnailSize() / (qreal)CThumbnailCache::DefaultSize));
	rightLayout->addWidget(m_Browser, 1);
	splitter->addWidget(right);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	splitter->setSizes(QList<int>() << 230 << 670);

	// the buttons
	QHBoxLayout *buttons = new QHBoxLayout;
	buttons->setSpacing(6);
	m_Status = new QLabel(this);
	buttons->addWidget(m_Status, 1);
	m_SelectButton = new QPushButton(tr("Select"), this);
	m_CancelButton = new QPushButton(tr("Cancel"), this);
	m_SelectButton->setDefault(true);
	m_SelectButton->setEnabled(false);
	buttons->addWidget(m_SelectButton);
	buttons->addWidget(m_CancelButton);
	outer->addLayout(buttons);

	connect(m_FolderList, &QListWidget::currentRowChanged, this, &CTextureSelectDialog::onFolderRowChanged);
	connect(m_Tree->selectionModel(), &QItemSelectionModel::currentChanged, this, &CTextureSelectDialog::onTreeCurrentChanged);
	connect(m_Filter, &QLineEdit::textChanged, this, &CTextureSelectDialog::onFilterChanged);
	connect(m_Browser, &CTextureBrowser::fileActivated, this, &CTextureSelectDialog::onFileChosen);
	connect(m_Browser, &CTextureBrowser::currentFileChanged, this, &CTextureSelectDialog::onSelectionChanged);
	connect(m_Browser, &CTextureBrowser::errorOccurred, this, &CTextureSelectDialog::onBrowserError);
	connect(m_Provider, &CThumbnailProvider::thumbnailReady, this, &CTextureSelectDialog::updateStatus);
	connect(m_Browser->filterModel(), &QAbstractItemModel::modelReset, this, &CTextureSelectDialog::updateStatus);
	connect(m_Browser->filterModel(), &QAbstractItemModel::rowsInserted, this, &CTextureSelectDialog::updateStatus);
	connect(m_Browser->filterModel(), &QAbstractItemModel::rowsRemoved, this, &CTextureSelectDialog::updateStatus);
	connect(m_SelectButton, &QPushButton::clicked, this, &CTextureSelectDialog::onSelectClicked);
	connect(m_CancelButton, &QPushButton::clicked, this, &QDialog::reject);
	updateStatus();
}

CTextureSelectDialog::~CTextureSelectDialog()
{
	// the model of the tree uses the icon provider until it is gone; the thumbnail provider is a child of the dialog and
	// waits for its workers when the children are deleted
	delete m_FsModel;
	m_FsModel = nullptr;
	delete m_IconProvider;
}

void CTextureSelectDialog::rebuildFolderList()
{
	QSignalBlocker blocker(m_FolderList);
	m_FolderList->clear();
	const QIcon icon = folderIcon();
	for (const STextureFolder &folder : m_Folders)
	{
		QListWidgetItem *item = new QListWidgetItem(icon, folder.DisplayPath);
		item->setData(Qt::UserRole, folder.AbsolutePath);
		item->setToolTip(folder.DisplayPath + QStringLiteral("\n") + QDir::toNativeSeparators(folder.AbsolutePath));
		m_FolderList->addItem(item);
	}
	m_BrowseRow = -1;
	if (!m_BrowseBase.isEmpty())
	{
		QListWidgetItem *item = new QListWidgetItem(icon, m_BrowseText.isEmpty() ? tr("Browse folders...") : m_BrowseText);
		item->setToolTip(tr("Choose any folder under %1").arg(QDir::toNativeSeparators(m_BrowseBase)));
		QFont font = item->font();
		font.setItalic(true);
		item->setFont(font);
		m_FolderList->addItem(item);
		m_BrowseRow = m_FolderList->count() - 1;
	}
}

void CTextureSelectDialog::setFolders(const QList<STextureFolder> &folders)
{
	m_Folders = folders;
	rebuildFolderList();
	applyInitialSelection();
}

void CTextureSelectDialog::setBrowseBase(const QString &baseFolder, const QString &entryText)
{
	m_BrowseBase = baseFolder.isEmpty() ? QString() : QDir::cleanPath(baseFolder);
	m_BrowseText = entryText;
	if (!m_BrowseBase.isEmpty())
	{
		m_FsModel->setRootPath(m_BrowseBase);
		m_Tree->setRootIndex(m_FsModel->index(m_BrowseBase));
	}
	rebuildFolderList();
	applyInitialSelection();
}

void CTextureSelectDialog::setSettings(ITextureDialogSettings *settings)
{
	m_Settings = settings;
	if (m_Settings)
	{
		const QByteArray geometry = m_Settings->dialogGeometry();
		if (!geometry.isEmpty())
			restoreGeometry(geometry);
	}
	applyInitialSelection();
}

void CTextureSelectDialog::setCurrentFile(const QString &absolutePath)
{
	m_CurrentFile = absolutePath;
	applyInitialSelection();
}

QString CTextureSelectDialog::currentDirectory() const
{
	return m_Browser->directory();
}

bool CTextureSelectDialog::showFolder(const QString &absolutePath)
{
	if (absolutePath.isEmpty())
		return false;
	const QString wanted = folderKey(absolutePath);

	// a folder of the list
	for (int row = 0; row < m_Folders.size(); ++row)
	{
		if (folderKey(m_Folders[row].AbsolutePath) == wanted)
		{
			if (m_FolderList->currentRow() != row)
				m_FolderList->setCurrentRow(row);
			else if (folderKey(m_Browser->directory()) != wanted)
				m_Browser->setDirectory(m_Folders[row].AbsolutePath);
			return true;
		}
	}

	// a folder under the base of the browse entry
	if (m_BrowseRow >= 0)
	{
		const QString base = folderKey(m_BrowseBase);
		if (wanted == base || wanted.startsWith(base + QLatin1Char('/')))
		{
			const QModelIndex index = m_FsModel->index(QDir::cleanPath(absolutePath));
			if (m_FolderList->currentRow() != m_BrowseRow)
				m_FolderList->setCurrentRow(m_BrowseRow);
			if (index.isValid())
			{
				m_Tree->setCurrentIndex(index);
				m_Tree->scrollTo(index);
			}
			if (folderKey(m_Browser->directory()) != wanted)
				m_Browser->setDirectory(QDir::cleanPath(absolutePath));
			return true;
		}
	}
	return false;
}

void CTextureSelectDialog::applyInitialSelection()
{
	QString wanted;
	if (!m_CurrentFile.isEmpty())
		wanted = QFileInfo(m_CurrentFile).absolutePath();
	else if (m_Settings)
		wanted = m_Settings->lastFolder();

	if (showFolder(wanted))
	{
		if (!m_CurrentFile.isEmpty())
			m_Browser->selectFile(m_CurrentFile);
		return;
	}
	// nothing asked for, or the folder is not one of ours: the first folder of the list
	if (m_Folders.isEmpty() && m_BrowseRow < 0)
		return;
	if (!m_CurrentFile.isEmpty() && QFileInfo(wanted).isDir())
	{
		// a folder the dialog has no place for: still show what the slot has
		m_FolderList->setCurrentRow(-1);
		m_Browser->setDirectory(wanted);
		m_Browser->selectFile(m_CurrentFile);
		return;
	}
	if (!m_Folders.isEmpty() && (m_Browser->directory().isEmpty() || m_FolderList->currentRow() < 0))
		m_FolderList->setCurrentRow(0);
}

void CTextureSelectDialog::onFolderRowChanged(int row)
{
	const bool browse = row >= 0 && row == m_BrowseRow;
	m_Tree->setVisible(browse);
	if (browse)
	{
		const QModelIndex current = m_Tree->currentIndex();
		if (current.isValid())
			m_Browser->setDirectory(m_FsModel->filePath(current));
		else
			m_Browser->setDirectory(m_BrowseBase);
		return;
	}
	if (row >= 0 && row < m_Folders.size())
		m_Browser->setDirectory(m_Folders[row].AbsolutePath);
}

void CTextureSelectDialog::onTreeCurrentChanged()
{
	const QModelIndex current = m_Tree->currentIndex();
	if (current.isValid() && m_FolderList->currentRow() == m_BrowseRow)
		m_Browser->setDirectory(m_FsModel->filePath(current));
}

void CTextureSelectDialog::onFilterChanged(const QString &text)
{
	m_Browser->setNameFilter(text);
	updateStatus();
}

void CTextureSelectDialog::onFileChosen(const QString &absolutePath)
{
	m_Selected = absolutePath;
	accept();
}

void CTextureSelectDialog::onSelectionChanged(const QString &absolutePath)
{
	m_SelectButton->setEnabled(!absolutePath.isEmpty());
}

void CTextureSelectDialog::onSelectClicked()
{
	const QString file = m_Browser->selectedFile();
	if (file.isEmpty())
		return;
	m_Selected = file;
	accept();
}

void CTextureSelectDialog::onBrowserError(const QString &message)
{
	m_Error = message;
	updateStatus();
}

void CTextureSelectDialog::updateStatus()
{
	if (!m_Error.isEmpty() && m_Browser->directory().isEmpty())
	{
		m_Status->setText(m_Error);
		m_Status->setToolTip(m_Error);
		return;
	}
	m_Error.clear();
	const int shown = m_Browser->fileCount();
	const int total = m_Browser->textureModel()->rowCount();
	QString text = shown == total ? tr("%n texture(s)", nullptr, total) : tr("%1 of %2 textures").arg(shown).arg(total);
	const int loaded = m_Browser->textureModel()->loadedCount();
	if (loaded < total)
		text += tr(", %1 thumbnails made").arg(loaded);
	m_Status->setText(text);
	m_Status->setToolTip(QDir::toNativeSeparators(m_Browser->directory()));
}

void CTextureSelectDialog::done(int result)
{
	if (result != Accepted)
		m_Selected.clear();
	if (m_Settings)
	{
		m_Settings->setDialogGeometry(saveGeometry());
		m_Settings->setLastFolder(m_Browser->directory());
	}
	QDialog::done(result);
}

} // namespace NLMTLUI
