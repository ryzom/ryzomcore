/**
 * \file folder_tree_model.cpp
 * \brief The folders of the graphics folder, for the Browse panel.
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

#include "ui/folder_tree_model.h"
#include "icons.h"
#include "project.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include <algorithm>

namespace {

Qt::CaseSensitivity pathCase()
{
#ifdef Q_OS_WIN
	return Qt::CaseInsensitive;
#else
	return Qt::CaseSensitive;
#endif
}

} // namespace

CFolderTreeModel::CFolderTreeModel(QObject *parent)
    : QAbstractItemModel(parent)
    , m_Top(new SNode())
{
	m_Top->Listed = true;
}

CFolderTreeModel::~CFolderTreeModel()
{
}

bool CFolderTreeModel::lessName(const QString &left, const QString &right)
{
	const int folded = QString::compare(left, right, Qt::CaseInsensitive);
	if (folded != 0)
		return folded < 0;
	return QString::compare(left, right, Qt::CaseSensitive) < 0;
}

QStringList CFolderTreeModel::subfolders(const QString &folder)
{
	QStringList names = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
	names.erase(std::remove_if(names.begin(), names.end(), [](const QString &name) { return name.startsWith('.'); }), names.end());
	std::sort(names.begin(), names.end(), lessName);
	return names;
}

void CFolderTreeModel::setRootFolder(const QString &folder, const QString &label)
{
	beginResetModel();
	m_Top.reset(new SNode());
	m_Top->Listed = true;
	m_RootFolder = folder.isEmpty() ? QString() : CProject::normalisePath(folder);
	if (!m_RootFolder.isEmpty())
	{
		std::unique_ptr<SNode> root(new SNode());
		root->Name = label;
		root->Path = m_RootFolder;
		root->Parent = m_Top.get();
		root->Row = 0;
		m_Top->Children.push_back(std::move(root));
	}
	endResetModel();
}

CFolderTreeModel::SNode *CFolderTreeModel::nodeOf(const QModelIndex &index) const
{
	if (!index.isValid())
		return m_Top.get();
	return static_cast<SNode *>(index.internalPointer());
}

QModelIndex CFolderTreeModel::indexOfNode(SNode *node) const
{
	if (!node || node == m_Top.get())
		return QModelIndex();
	return createIndex(node->Row, 0, node);
}

QString CFolderTreeModel::pathOf(const QModelIndex &index) const
{
	if (!index.isValid())
		return QString();
	return nodeOf(index)->Path;
}

QModelIndex CFolderTreeModel::index(int row, int column, const QModelIndex &parent) const
{
	SNode *node = nodeOf(parent);
	if (column != 0 || row < 0 || row >= (int)node->Children.size())
		return QModelIndex();
	return createIndex(row, 0, node->Children[row].get());
}

QModelIndex CFolderTreeModel::parent(const QModelIndex &child) const
{
	if (!child.isValid())
		return QModelIndex();
	return indexOfNode(nodeOf(child)->Parent);
}

int CFolderTreeModel::rowCount(const QModelIndex &parent) const
{
	if (parent.column() > 0)
		return 0;
	return (int)nodeOf(parent)->Children.size();
}

int CFolderTreeModel::columnCount(const QModelIndex &parent) const
{
	Q_UNUSED(parent);
	return 1;
}

QVariant CFolderTreeModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid())
		return QVariant();
	const SNode *node = nodeOf(index);
	switch (role)
	{
	case Qt::DisplayRole:
		return node->Name;
	case Qt::DecorationRole:
		return Icons::folder();
	case Qt::ToolTipRole:
	case PathRole:
		return node->Path;
	default:
		return QVariant();
	}
}

bool CFolderTreeModel::hasChildren(const QModelIndex &parent) const
{
	const SNode *node = nodeOf(parent);
	if (node->Listed)
		return !node->Children.empty();
	// a quick look for one folder that is not hidden, without listing the branch
	QDirIterator it(node->Path, QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
	while (it.hasNext())
	{
		it.next();
		if (!it.fileName().startsWith('.'))
			return true;
	}
	return false;
}

bool CFolderTreeModel::canFetchMore(const QModelIndex &parent) const
{
	return !nodeOf(parent)->Listed;
}

void CFolderTreeModel::fetchMore(const QModelIndex &parent)
{
	list(nodeOf(parent));
}

void CFolderTreeModel::list(SNode *node)
{
	if (node->Listed)
		return;
	node->Listed = true;
	const QStringList names = subfolders(node->Path);
	if (names.isEmpty())
		return;
	beginInsertRows(indexOfNode(node), 0, names.size() - 1);
	for (int i = 0; i < names.size(); ++i)
	{
		std::unique_ptr<SNode> child(new SNode());
		child->Name = names[i];
		child->Path = node->Path + "/" + names[i];
		child->Parent = node;
		child->Row = i;
		node->Children.push_back(std::move(child));
	}
	endInsertRows();
}

void CFolderTreeModel::refresh(const QModelIndex &index)
{
	SNode *node = nodeOf(index);
	if (node == m_Top.get())
		return;
	if (!node->Children.empty())
	{
		beginRemoveRows(index, 0, (int)node->Children.size() - 1);
		node->Children.clear();
		endRemoveRows();
	}
	node->Listed = false;
	list(node);
}

QModelIndex CFolderTreeModel::indexOf(const QString &path)
{
	if (m_RootFolder.isEmpty() || m_Top->Children.empty())
		return QModelIndex();
	const QString target = CProject::normalisePath(path);
	SNode *node = m_Top->Children[0].get();
	if (target.compare(m_RootFolder, pathCase()) == 0)
		return indexOfNode(node);
	if (!target.startsWith(m_RootFolder + "/", pathCase()))
		return QModelIndex();
	const QStringList parts = target.mid(m_RootFolder.size() + 1).split('/', Qt::SkipEmptyParts);
	for (const QString &part : parts)
	{
		list(node);
		SNode *next = nullptr;
		for (const std::unique_ptr<SNode> &child : node->Children)
		{
			if (child->Name.compare(part, pathCase()) == 0)
			{
				next = child.get();
				break;
			}
		}
		if (!next)
			return QModelIndex();
		node = next;
	}
	return indexOfNode(node);
}
