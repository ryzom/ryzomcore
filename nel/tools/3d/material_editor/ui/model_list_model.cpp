/**
 * \file model_list_model.cpp
 * \brief The model files of a folder, with their state, for the Models panel.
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

#include "ui/model_list_model.h"
#include "icons.h"
#include "project.h"
#include "ui/folder_tree_model.h"
#include "ui/model_formats.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

CModelListModel::CModelListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

QString CModelListModel::key(const QString &path)
{
	const QString normalised = CProject::normalisePath(path);
#ifdef Q_OS_WIN
	return normalised.toLower();
#else
	return normalised;
#endif
}

void CModelListModel::setFolder(const QString &folder)
{
	beginResetModel();
	m_Folder = folder.isEmpty() ? QString() : CProject::normalisePath(folder);
	m_Paths.clear();
	if (!m_Folder.isEmpty())
	{
		QStringList names = QDir(m_Folder).entryList(QDir::Files | QDir::Hidden);
		// dot files are left out as dot folders are
		names.erase(std::remove_if(names.begin(), names.end(),
		                [](const QString &name) { return name.startsWith('.') || !isModelFileName(name); }),
		    names.end());
		std::sort(names.begin(), names.end(), CFolderTreeModel::lessName);
		for (const QString &name : names)
			m_Paths.append(m_Folder + "/" + name);
	}
	endResetModel();
}

void CModelListModel::refresh()
{
	setFolder(m_Folder);
}

QString CModelListModel::pathAt(int row) const
{
	if (row < 0 || row >= m_Paths.size())
		return QString();
	return m_Paths[row];
}

int CModelListModel::rowOfPath(const QString &path) const
{
	const QString wanted = key(path);
	for (int i = 0; i < m_Paths.size(); ++i)
	{
		if (key(m_Paths[i]) == wanted)
			return i;
	}
	return -1;
}

int CModelListModel::rowOfName(const QString &fileName) const
{
	if (m_Folder.isEmpty())
		return -1;
	return rowOfPath(m_Folder + "/" + fileName);
}

void CModelListModel::setFileState(const QString &path, TModelState state, const QString &detail)
{
	SState &entry = m_States[key(path)];
	entry.State = state;
	entry.Detail = detail;
	const int row = rowOfPath(path);
	if (row >= 0)
		emit dataChanged(index(row), index(row));
}

TModelState CModelListModel::fileState(const QString &path) const
{
	QHash<QString, SState>::const_iterator it = m_States.constFind(key(path));
	return it == m_States.constEnd() ? ModelClean : it->State;
}

QString CModelListModel::fileDetail(const QString &path) const
{
	QHash<QString, SState>::const_iterator it = m_States.constFind(key(path));
	return it == m_States.constEnd() ? QString() : it->Detail;
}

int CModelListModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : m_Paths.size();
}

QVariant CModelListModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() >= m_Paths.size())
		return QVariant();
	const QString &path = m_Paths[index.row()];
	switch (role)
	{
	case Qt::DisplayRole:
		// a star marks unsaved edits, as in the title bar
		return QFileInfo(path).fileName() + (fileState(path) == ModelDirty ? QString(" *") : QString());
	case Qt::DecorationRole:
		switch (fileState(path))
		{
		case ModelDirty:
			return Icons::modelDirty();
		case ModelFailed:
			return Icons::modelFailed();
		case ModelLoading:
			return Icons::modelLoading();
		default:
			return Icons::model();
		}
	case Qt::ToolTipRole: {
		QString state;
		switch (fileState(path))
		{
		case ModelDirty:
			state = "Unsaved edits";
			break;
		case ModelFailed:
			state = "Failed";
			break;
		case ModelLoading:
			state = "Opening";
			break;
		default:
			state = "No unsaved edits";
			break;
		}
		const QString detail = fileDetail(path);
		return path + "\n" + state + (detail.isEmpty() ? QString() : ": " + detail);
	}
	case PathRole:
		return path;
	case StateRole:
		return (int)fileState(path);
	case DetailRole:
		return fileDetail(path);
	default:
		return QVariant();
	}
}
