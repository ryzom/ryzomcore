/**
 * \file folder_tree_model.h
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

#ifndef NL_MATERIAL_EDITOR_FOLDER_TREE_MODEL_H
#define NL_MATERIAL_EDITOR_FOLDER_TREE_MODEL_H

#include <QAbstractItemModel>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <vector>

/**
 * Folders only, listed when a branch is opened (the graphics checkout has thousands), sorted by name
 * without regard to case. Folders whose name starts with a dot are left out. The root folder is the
 * one item at the top, so the files directly in it can be selected too. Nothing is watched: refresh()
 * lists a branch again. The paths of the items are made with the project's path rules
 * (CProject::childPath, relativeTo), so a root at the top of a drive ('X:/') gives 'X:/name'.
 */
class CFolderTreeModel : public QAbstractItemModel
{
	Q_OBJECT

public:
	enum TRole
	{
		PathRole = Qt::UserRole + 1
	};

	explicit CFolderTreeModel(QObject *parent = nullptr);
	~CFolderTreeModel() override;

	/// The folder at the top, shown as `label`; an empty folder empties the model.
	void setRootFolder(const QString &folder, const QString &label);
	const QString &rootFolder() const { return m_RootFolder; }

	QString pathOf(const QModelIndex &index) const;
	/// The item of a folder inside the root, listing the branches on the way; invalid outside the
	/// root or for a folder that does not exist.
	QModelIndex indexOf(const QString &path);
	/// Lists the folders under an item again.
	void refresh(const QModelIndex &index);

	/// The folders directly in a folder, in the order of the tree.
	static QStringList subfolders(const QString &folder);
	/// What lists the folders directly in a folder (their names, in the order of the tree): subfolders()
	/// on the disk by default; the tests give folders as values. Applies to the branches listed after
	/// the call.
	typedef std::function<QStringList(const QString &folder)> TLister;
	void setLister(const TLister &lister) { m_Lister = lister; }
	/// The order of names in the editor's lists: without regard to case, then with.
	static bool lessName(const QString &left, const QString &right);

	QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
	QModelIndex parent(const QModelIndex &child) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	int columnCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
	bool hasChildren(const QModelIndex &parent = QModelIndex()) const override;
	bool canFetchMore(const QModelIndex &parent) const override;
	void fetchMore(const QModelIndex &parent) override;

private:
	struct SNode
	{
		QString Name;
		QString Path;
		SNode *Parent = nullptr;
		int Row = 0;
		bool Listed = false;
		std::vector<std::unique_ptr<SNode>> Children;
	};

	SNode *nodeOf(const QModelIndex &index) const;
	QModelIndex indexOfNode(SNode *node) const;
	void list(SNode *node);

	/// Holds the one top item.
	std::unique_ptr<SNode> m_Top;
	QString m_RootFolder;
	TLister m_Lister;
};

#endif // NL_MATERIAL_EDITOR_FOLDER_TREE_MODEL_H
