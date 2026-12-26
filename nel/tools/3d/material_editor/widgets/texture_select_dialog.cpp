/**
 * \file texture_select_dialog.cpp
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

#include "widgets/texture_select_dialog.h"

#include <QCheckBox>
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
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "widgets/derived_palette.h"
#include "widgets/severity_colours.h"
#include "widgets/texture_browser.h"
#include "widgets/thumbnail_cache.h"
#include "widgets/thumbnail_provider.h"

namespace NLMTLUI {

namespace {

/// The row of a folder item (the index in the folders, the browse entry after them); -1 for a group
const int s_RowRole = Qt::UserRole + 1;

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

	/// The tree lists folders alone and hides the column of the type: one fixed word, without the lookup of the type of an entry
	/// the toolkit makes otherwise (the MIME data of a file in the languages of the user interface, which it asks of the system),
	/// which the model makes for every entry it reads, in its own thread
	QString type(const QFileInfo &info) const override
	{
		Q_UNUSED(info);
		return QStringLiteral("Folder");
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

bool itemMatches(const QTreeWidgetItem *item, const QString &needle)
{
	return item->text(0).contains(needle, Qt::CaseInsensitive) || item->text(1).contains(needle, Qt::CaseInsensitive);
}

} // namespace

CTextureSelectDialog::CTextureSelectDialog(CThumbnailCache *cache, QWidget *parent)
    : QDialog(parent)
{
	setWindowTitle(tr("Select Texture"));
	resize(1080, 620);

	m_Provider = new CThumbnailProvider(cache, 0, this);

	QVBoxLayout *outer = new QVBoxLayout(this);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(6);

	QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setChildrenCollapsible(false);
	outer->addWidget(splitter, 1);

	// the left side: the folders in their groups with a filter above them, and under them the folder tree when the
	// browse entry is chosen
	m_LeftSplitter = new QSplitter(Qt::Vertical, splitter);
	m_LeftSplitter->setChildrenCollapsible(false);
	QWidget *folders = new QWidget(m_LeftSplitter);
	QVBoxLayout *foldersLayout = new QVBoxLayout(folders);
	foldersLayout->setContentsMargins(0, 0, 0, 0);
	foldersLayout->setSpacing(4);
	QHBoxLayout *folderTools = new QHBoxLayout;
	folderTools->setSpacing(4);
	m_FolderFilter = new QLineEdit(folders);
	m_FolderFilter->setObjectName(QStringLiteral("folderFilter"));
	m_FolderFilter->setPlaceholderText(tr("Filter folders and projects"));
	m_FolderFilter->setClearButtonEnabled(true);
	folderTools->addWidget(m_FolderFilter, 1);
	m_Refresh = new QToolButton(folders);
	m_Refresh->setObjectName(QStringLiteral("refreshFolders"));
	m_Refresh->setText(tr("Refresh"));
	m_Refresh->setToolTip(tr("Read the texture folders of the project again and list the textures of the folder shown again"));
	folderTools->addWidget(m_Refresh);
	foldersLayout->addLayout(folderTools);
	m_Notes = new QLabel(folders);
	m_Notes->setObjectName(QStringLiteral("folderNotes"));
	m_Notes->setWordWrap(true);
	m_Notes->setTextFormat(Qt::RichText);
	m_Notes->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
	// (each is a folder or an entry of the workspace that is missing or not understood)
	setDerivedPalette(m_Notes, [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::WindowText, severityColour(inherited, TSeverity::Warning)); });
	m_Notes->hide();
	foldersLayout->addWidget(m_Notes);
	m_NoteDetails = new QPlainTextEdit(folders);
	m_NoteDetails->setObjectName(QStringLiteral("folderNoteDetails"));
	m_NoteDetails->setReadOnly(true);
	m_NoteDetails->setLineWrapMode(QPlainTextEdit::NoWrap);
	m_NoteDetails->setMaximumHeight(110);
	m_NoteDetails->hide();
	foldersLayout->addWidget(m_NoteDetails);
	m_FolderList = new QTreeWidget(folders);
	m_FolderList->setObjectName(QStringLiteral("folderList"));
	m_FolderList->setColumnCount(2);
	m_FolderList->setHeaderHidden(true);
	m_FolderList->setIconSize(QSize(16, 16));
	m_FolderList->setTextElideMode(Qt::ElideMiddle);
	m_FolderList->setUniformRowHeights(true);
	m_FolderList->setSelectionMode(QAbstractItemView::SingleSelection);
	m_FolderList->setIndentation(14);
	m_FolderList->header()->setStretchLastSection(false);
	m_FolderList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_FolderList->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	foldersLayout->addWidget(m_FolderList, 1);
	m_LeftSplitter->addWidget(folders);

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
	QHBoxLayout *fileTools = new QHBoxLayout;
	fileTools->setSpacing(8);
	m_Filter = new QLineEdit(right);
	m_Filter->setPlaceholderText(tr("Filter by file name"));
	m_Filter->setClearButtonEnabled(true);
	fileTools->addWidget(m_Filter, 1);
	m_SplitChannels = new QCheckBox(tr("Split RGB and Alpha"), right);
	m_SplitChannels->setObjectName(QStringLiteral("splitChannels"));
	m_SplitChannels->setToolTip(tr("Show the color of each texture as stored, without its alpha, beside its alpha channel in grey. A texture without an alpha channel says so, and so does a grey one, which is an alpha channel without color."));
	fileTools->addWidget(m_SplitChannels);
	rightLayout->addLayout(fileTools);
	m_Browser = new CTextureBrowser(m_Provider, right);
	// a cache made at the display scale (a size above the grid's 128 pixels) is drawn at its logical size
	if (cache)
		m_Browser->textureModel()->setThumbnailPixelRatio(qMax(1.0, (qreal)cache->thumbnailSize() / (qreal)CThumbnailCache::DefaultSize));
	rightLayout->addWidget(m_Browser, 1);
	splitter->addWidget(right);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	splitter->setSizes(QList<int>() << 420 << 660);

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

	connect(m_FolderList, &QTreeWidget::currentItemChanged, this, &CTextureSelectDialog::onFolderItemChanged);
	connect(m_FolderFilter, &QLineEdit::textChanged, this, &CTextureSelectDialog::onFolderFilterChanged);
	connect(m_Refresh, &QToolButton::clicked, this, &CTextureSelectDialog::refreshRequested);
	connect(m_Notes, &QLabel::linkActivated, this, [this]() {
		m_NoteDetails->setVisible(m_NoteDetails->isHidden());
		setNotes(m_NoteMessages, m_NoteDetailLines);
	});
	connect(m_Tree->selectionModel(), &QItemSelectionModel::currentChanged, this, &CTextureSelectDialog::onTreeCurrentChanged);
	connect(m_Filter, &QLineEdit::textChanged, this, &CTextureSelectDialog::onFilterChanged);
	connect(m_SplitChannels, &QCheckBox::toggled, this, &CTextureSelectDialog::onSplitChannelsToggled);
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
	m_FolderItems.clear();
	m_GroupItems.clear();
	m_BrowseItem = nullptr;
	const QIcon icon = folderIcon();
	const QColor markColour = palette().color(QPalette::Disabled, QPalette::Text);
	QHash<QString, int> groupCounts;
	for (int row = 0; row < m_Folders.size(); ++row)
	{
		const STextureFolder &folder = m_Folders[row];
		QTreeWidgetItem *parent = nullptr;
		if (!folder.Group.isEmpty())
		{
			parent = m_GroupItems.value(folder.Group, nullptr);
			if (!parent)
			{
				// a group: its name, and for the project of the model the mark that says so
				parent = new QTreeWidgetItem(m_FolderList);
				parent->setText(0, folder.Group);
				parent->setData(0, s_RowRole, -1);
				parent->setFlags(Qt::ItemIsEnabled);
				QFont font = parent->font(0);
				font.setBold(true);
				parent->setFont(0, font);
				if (folder.ModelProject)
				{
					parent->setText(1, tr("exports this scene"));
					parent->setForeground(1, palette().color(QPalette::Highlight));
				}
				m_GroupItems.insert(folder.Group, parent);
			}
			++groupCounts[folder.Group];
		}
		QTreeWidgetItem *item = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(m_FolderList);
		item->setIcon(0, icon);
		item->setText(0, folder.DisplayPath);
		QStringList marks = folder.Marks;
		if (folder.Missing)
			marks << tr("missing");
		item->setText(1, marks.join(QStringLiteral(", ")));
		item->setForeground(1, markColour);
		QFont small = item->font(1);
		if (small.pointSizeF() > 0)
			small.setPointSizeF(small.pointSizeF() * 0.85);
		item->setFont(1, small);
		item->setData(0, s_RowRole, row);
		const QString where = folder.ToolTip.isEmpty() ? folder.DisplayPath : folder.ToolTip;
		item->setToolTip(0, where + QStringLiteral("\n") + QDir::toNativeSeparators(folder.AbsolutePath));
		item->setToolTip(1, item->toolTip(0));
		if (folder.Missing)
		{
			QFont italic = item->font(0);
			italic.setItalic(true);
			item->setFont(0, italic);
			item->setForeground(0, markColour);
		}
		m_FolderItems.append(item);
	}
	for (QHash<QString, QTreeWidgetItem *>::const_iterator it = m_GroupItems.constBegin(); it != m_GroupItems.constEnd(); ++it)
	{
		const int count = groupCounts.value(it.key());
		QString tip = count == 1 ? tr("%1: 1 texture folder").arg(it.key()) : tr("%1: %2 texture folders").arg(it.key(), QString::number(count));
		if (!it.value()->text(1).isEmpty())
			tip += tr("\nThis project of the build workspace exports the scene: the folder of the scene is among its .max folders.");
		it.value()->setToolTip(0, tip);
		it.value()->setToolTip(1, tip);
	}
	m_BrowseRow = -1;
	if (!m_BrowseBase.isEmpty())
	{
		m_BrowseItem = new QTreeWidgetItem(m_FolderList);
		m_BrowseItem->setIcon(0, icon);
		m_BrowseItem->setText(0, m_BrowseText.isEmpty() ? tr("Browse folders...") : m_BrowseText);
		m_BrowseItem->setToolTip(0, tr("Choose any folder under %1").arg(QDir::toNativeSeparators(m_BrowseBase)));
		QFont font = m_BrowseItem->font(0);
		font.setItalic(true);
		m_BrowseItem->setFont(0, font);
		m_BrowseRow = m_Folders.size();
		m_BrowseItem->setData(0, s_RowRole, m_BrowseRow);
	}
	// the project of the model is open, the others closed until a folder of theirs is shown or filtered for
	for (int i = 0; i < m_FolderList->topLevelItemCount(); ++i)
	{
		QTreeWidgetItem *top = m_FolderList->topLevelItem(i);
		if (top->childCount() > 0)
			top->setExpanded(!top->text(1).isEmpty());
	}
	m_Filtering = false;
	m_OpenBeforeFilter.clear();
	applyFolderFilter();
}

void CTextureSelectDialog::setFolders(const QList<STextureFolder> &folders)
{
	m_Folders = folders;
	rebuildFolderList();
	applyInitialSelection();
}

void CTextureSelectDialog::replaceFolders(const QList<STextureFolder> &folders)
{
	const QString directory = m_Browser->directory();
	const QString selected = m_Browser->selectedFile();
	const int row = currentFolderRow();
	const QString group = row >= 0 && row < m_Folders.size() ? m_Folders[row].Group : QString();
	// the groups the user opened, not those a filter of the folders opened
	QSet<QString> open = m_OpenBeforeFilter;
	if (!m_Filtering)
	{
		open.clear();
		for (QHash<QString, QTreeWidgetItem *>::const_iterator it = m_GroupItems.constBegin(); it != m_GroupItems.constEnd(); ++it)
		{
			if (it.value()->isExpanded())
				open.insert(it.key());
		}
	}
	m_Folders = folders;
	rebuildFolderList();
	if (m_Filtering)
	{
		m_OpenBeforeFilter = open;
	}
	else
	{
		for (QHash<QString, QTreeWidgetItem *>::const_iterator it = m_GroupItems.constBegin(); it != m_GroupItems.constEnd(); ++it)
			it.value()->setExpanded(open.contains(it.key()));
	}
	// the folder in the group it was shown in
	const QString previousGroup = m_PreferredGroup;
	m_PreferredGroup = group;
	const quint64 listed = m_Browser->textureModel()->generation();
	if (directory.isEmpty() || !showFolder(directory))
		applyInitialSelection();
	m_PreferredGroup = previousGroup;
	// the files of the folder read again once (placing the folder may have listed it already), the texture that was
	// selected selected again
	if (!m_Browser->directory().isEmpty() && m_Browser->textureModel()->generation() == listed)
		m_Browser->setDirectory(m_Browser->directory());
	if (!selected.isEmpty())
		m_Browser->selectFile(selected);
	updateStatus();
}

void CTextureSelectDialog::setNotes(const QStringList &messages, const QStringList &details)
{
	m_NoteMessages = messages;
	m_NoteDetailLines = details;
	QStringList html;
	for (const QString &message : messages)
		html << message.toHtmlEscaped();
	QString text = html.join(QStringLiteral("<br>"));
	if (!details.isEmpty())
		text += QStringLiteral(" <a href=\"details\">%1</a>").arg(!m_NoteDetails->isHidden() ? tr("Hide them") : tr("Show them"));
	m_Notes->setText(text);
	m_Notes->setToolTip(details.isEmpty() ? QString() : details.mid(0, 40).join(QStringLiteral("\n")) + (details.size() > 40 ? tr("\n... and %1 more").arg(details.size() - 40) : QString()));
	m_Notes->setVisible(!messages.isEmpty());
	const QString detailText = details.join(QStringLiteral("\n"));
	if (m_NoteDetails->toPlainText() != detailText)
		m_NoteDetails->setPlainText(detailText);
	if (details.isEmpty())
		m_NoteDetails->hide();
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
		m_PreferredGroup = m_Settings->lastGroup();
		setSplitChannels(m_Settings->splitChannels());
	}
	applyInitialSelection();
}

bool CTextureSelectDialog::splitChannels() const
{
	return m_SplitChannels->isChecked();
}

void CTextureSelectDialog::setSplitChannels(bool split)
{
	m_SplitChannels->setChecked(split);
}

void CTextureSelectDialog::onSplitChannelsToggled(bool split)
{
	m_Browser->setSplitChannels(split);
	// kept at once: a view option, whatever becomes of the dialog
	if (m_Settings)
		m_Settings->setSplitChannels(split);
	emit splitChannelsChanged(split);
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

int CTextureSelectDialog::rowOf(const QTreeWidgetItem *item) const
{
	return item ? item->data(0, s_RowRole).toInt() : -1;
}

int CTextureSelectDialog::folderRowCount() const
{
	return m_FolderItems.size() + (m_BrowseItem ? 1 : 0);
}

QTreeWidgetItem *CTextureSelectDialog::folderItem(int row) const
{
	if (row >= 0 && row < m_FolderItems.size())
		return m_FolderItems[row];
	return row >= 0 && row == m_BrowseRow ? m_BrowseItem : nullptr;
}

QString CTextureSelectDialog::folderText(int row) const
{
	const QTreeWidgetItem *item = folderItem(row);
	return item ? item->text(0) : QString();
}

QString CTextureSelectDialog::folderMarks(int row) const
{
	const QTreeWidgetItem *item = folderItem(row);
	return item ? item->text(1) : QString();
}

QString CTextureSelectDialog::folderGroup(int row) const
{
	return row >= 0 && row < m_Folders.size() ? m_Folders[row].Group : QString();
}

int CTextureSelectDialog::currentFolderRow() const
{
	return rowOf(m_FolderList->currentItem());
}

void CTextureSelectDialog::setCurrentFolderRow(int row)
{
	QTreeWidgetItem *item = folderItem(row);
	if (!item)
	{
		m_FolderList->setCurrentItem(nullptr);
		return;
	}
	if (item->parent())
		item->parent()->setExpanded(true);
	m_FolderList->setCurrentItem(item);
	scrollToCurrentFolder();
}

void CTextureSelectDialog::scrollToCurrentFolder()
{
	QTreeWidgetItem *item = m_FolderList->currentItem();
	if (!item)
		return;
	// the header of the group first (its name and its mark, "exports this scene"), then the folder
	if (item->parent())
		m_FolderList->scrollToItem(item->parent());
	m_FolderList->scrollToItem(item);
}

QStringList CTextureSelectDialog::groups() const
{
	QStringList names;
	for (int i = 0; i < m_FolderList->topLevelItemCount(); ++i)
	{
		const QTreeWidgetItem *top = m_FolderList->topLevelItem(i);
		if (rowOf(top) < 0)
			names << top->text(0);
	}
	return names;
}

bool CTextureSelectDialog::isFolderRowHidden(int row) const
{
	const QTreeWidgetItem *item = folderItem(row);
	if (!item)
		return true;
	return item->isHidden() || (item->parent() && item->parent()->isHidden());
}

bool CTextureSelectDialog::showFolder(const QString &absolutePath)
{
	if (absolutePath.isEmpty())
		return false;
	const QString wanted = folderKey(absolutePath);

	// a folder of the list: in the group of the settings when it is there, else where it comes first (the project
	// of the model first)
	int found = -1;
	for (int row = 0; row < m_Folders.size(); ++row)
	{
		if (folderKey(m_Folders[row].AbsolutePath) != wanted)
			continue;
		if (found < 0)
			found = row;
		if (!m_PreferredGroup.isEmpty() && m_Folders[row].Group == m_PreferredGroup)
		{
			found = row;
			break;
		}
	}
	if (found >= 0)
	{
		if (currentFolderRow() != found)
			setCurrentFolderRow(found);
		else if (folderKey(m_Browser->directory()) != wanted)
			m_Browser->setDirectory(m_Folders[found].AbsolutePath);
		return true;
	}

	// a folder under the base of the browse entry
	if (m_BrowseRow >= 0)
	{
		const QString base = folderKey(m_BrowseBase);
		if (wanted == base || wanted.startsWith(base + QLatin1Char('/')))
		{
			const QModelIndex index = m_FsModel->index(QDir::cleanPath(absolutePath));
			if (currentFolderRow() != m_BrowseRow)
				setCurrentFolderRow(m_BrowseRow);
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
	// nothing asked for, or the folder is not one of ours: the first folder of the list that exists
	if (m_Folders.isEmpty() && m_BrowseRow < 0)
		return;
	if (!m_CurrentFile.isEmpty() && QFileInfo(wanted).isDir())
	{
		// a folder the dialog has no place for: still show what the slot has
		m_FolderList->setCurrentItem(nullptr);
		m_Browser->setDirectory(wanted);
		m_Browser->selectFile(m_CurrentFile);
		return;
	}
	if (!m_Folders.isEmpty() && (m_Browser->directory().isEmpty() || currentFolderRow() < 0))
	{
		int first = 0;
		for (int row = 0; row < m_Folders.size(); ++row)
		{
			if (!m_Folders[row].Missing)
			{
				first = row;
				break;
			}
		}
		setCurrentFolderRow(first);
	}
}

void CTextureSelectDialog::onFolderItemChanged(QTreeWidgetItem *current)
{
	const int row = rowOf(current);
	const bool browse = row >= 0 && row == m_BrowseRow;
	m_Tree->setVisible(browse);
	if (browse)
	{
		const QModelIndex index = m_Tree->currentIndex();
		if (index.isValid())
			m_Browser->setDirectory(m_FsModel->filePath(index));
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
	if (current.isValid() && currentFolderRow() == m_BrowseRow)
		m_Browser->setDirectory(m_FsModel->filePath(current));
}

void CTextureSelectDialog::onFolderFilterChanged(const QString &text)
{
	Q_UNUSED(text);
	applyFolderFilter();
}

void CTextureSelectDialog::applyFolderFilter()
{
	const QString needle = m_FolderFilter->text().trimmed();
	if (!needle.isEmpty() && !m_Filtering)
	{
		// the groups the user opened come back when the filter is cleared
		m_OpenBeforeFilter.clear();
		for (QHash<QString, QTreeWidgetItem *>::const_iterator it = m_GroupItems.constBegin(); it != m_GroupItems.constEnd(); ++it)
		{
			if (it.value()->isExpanded())
				m_OpenBeforeFilter.insert(it.key());
		}
	}
	const bool restore = needle.isEmpty() && m_Filtering;
	m_Filtering = !needle.isEmpty();
	for (int i = 0; i < m_FolderList->topLevelItemCount(); ++i)
	{
		QTreeWidgetItem *top = m_FolderList->topLevelItem(i);
		if (top == m_BrowseItem)
			continue;
		if (rowOf(top) >= 0)
		{
			top->setHidden(!needle.isEmpty() && !itemMatches(top, needle));
			continue;
		}
		const bool groupMatches = needle.isEmpty() || top->text(0).contains(needle, Qt::CaseInsensitive);
		int shown = 0;
		for (int c = 0; c < top->childCount(); ++c)
		{
			QTreeWidgetItem *child = top->child(c);
			const bool show = groupMatches || itemMatches(child, needle);
			child->setHidden(!show);
			shown += show ? 1 : 0;
		}
		top->setHidden(shown == 0);
		if (!needle.isEmpty())
			top->setExpanded(shown > 0 && !groupMatches);
		else if (restore)
			top->setExpanded(m_OpenBeforeFilter.contains(top->text(0)) || (m_FolderList->currentItem() && m_FolderList->currentItem()->parent() == top));
	}
	if (restore)
	{
		m_OpenBeforeFilter.clear();
		scrollToCurrentFolder();
	}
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
		// a folder of the list that is missing says why, from its entry
		const int row = currentFolderRow();
		const QString text = row >= 0 && row < m_Folders.size() && m_Folders[row].Missing ? tr("This folder cannot be used (its tooltip in the list says why): %1").arg(QDir::toNativeSeparators(m_Folders[row].AbsolutePath)) : m_Error;
		m_Status->setText(text);
		m_Status->setToolTip(row >= 0 && row < m_Folders.size() && !m_Folders[row].ToolTip.isEmpty() ? m_Folders[row].ToolTip : m_Error);
		return;
	}
	m_Error.clear();
	const int shown = m_Browser->fileCount();
	const int total = m_Browser->textureModel()->rowCount();
	QString text = total == 1 ? tr("1 texture") : tr("%1 textures").arg(total);
	if (shown != total)
		text = tr("%1 of %2 textures").arg(shown).arg(total);
	const int loaded = m_Browser->textureModel()->loadedCount();
	if (loaded < total)
		text += tr(", %1 thumbnails made").arg(loaded);
	m_Status->setText(text);
	m_Status->setToolTip(QDir::toNativeSeparators(m_Browser->directory()));
}

void CTextureSelectDialog::showEvent(QShowEvent *event)
{
	QDialog::showEvent(event);
	// the folder was placed before the list had its size: in view again with the size it has now (once, when the
	// dialog opens, not when its window comes back from minimized with the place the user scrolled to)
	if (!event->spontaneous())
		scrollToCurrentFolder();
}

void CTextureSelectDialog::done(int result)
{
	if (result != Accepted)
		m_Selected.clear();
	if (m_Settings)
	{
		m_Settings->setDialogGeometry(saveGeometry());
		m_Settings->setLastFolder(m_Browser->directory());
		const int row = currentFolderRow();
		m_Settings->setLastGroup(row >= 0 && row < m_Folders.size() ? m_Folders[row].Group : QString());
	}
	QDialog::done(result);
}

} // namespace NLMTLUI
