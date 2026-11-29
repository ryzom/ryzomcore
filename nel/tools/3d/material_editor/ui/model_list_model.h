/**
 * \file model_list_model.h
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

#ifndef NL_MATERIAL_EDITOR_MODEL_LIST_MODEL_H
#define NL_MATERIAL_EDITOR_MODEL_LIST_MODEL_H

#include <QAbstractListModel>
#include <QHash>
#include <QString>
#include <QStringList>

/// The state of a model file as the Models panel marks it.
enum TModelState
{
	/// Opened or not, nothing unsaved.
	ModelClean = 0,
	/// Edits not saved yet.
	ModelDirty,
	/// The last load or save failed; the detail says why.
	ModelFailed,
	/// Being opened (the detail says how far).
	ModelLoading
};

/**
 * The model files directly in one folder (isModelFileName; names starting with a dot are left out),
 * sorted as the folders are. A state set
 * for a file is kept by path while other folders are shown, so a dirty file stays marked.
 */
class CModelListModel : public QAbstractListModel
{
	Q_OBJECT

public:
	enum TRole
	{
		PathRole = Qt::UserRole + 1,
		StateRole,
		DetailRole
	};

	explicit CModelListModel(QObject *parent = nullptr);

	/// Lists the folder; an empty path empties the list.
	void setFolder(const QString &folder);
	const QString &folder() const { return m_Folder; }
	/// Lists the folder again.
	void refresh();

	QString pathAt(int row) const;
	int rowOfPath(const QString &path) const;
	/// The row of a file name in the folder (any case on Windows); -1.
	int rowOfName(const QString &fileName) const;

	void setFileState(const QString &path, TModelState state, const QString &detail = QString());
	TModelState fileState(const QString &path) const;
	QString fileDetail(const QString &path) const;

	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
	struct SState
	{
		TModelState State = ModelClean;
		QString Detail;
	};

	static QString key(const QString &path);

	QString m_Folder;
	QStringList m_Paths;
	QHash<QString, SState> m_States;
};

#endif // NL_MATERIAL_EDITOR_MODEL_LIST_MODEL_H
