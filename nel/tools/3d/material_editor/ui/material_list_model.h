/**
 * \file material_list_model.h
 * \brief What the Materials panel shows: the interface the document implements, and a placeholder.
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

#ifndef NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H
#define NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H

#include <QAbstractListModel>
#include <QColor>
#include <QImage>
#include <QString>
#include <QVector>

#include "ui/edit_interfaces.h"

class CSampleCache;

/**
 * One row per top level material of the open model (a Multi/Sub-Object is one row). The roles:
 * - Qt::DisplayRole: the material name;
 * - Qt::DecorationRole and SampleRole: the sample, a QImage sampleSize() pixels square, or a null
 *   image while it is not drawn yet;
 * - MaterialIdRole: the id of the material in the document (quint64, stable across edits); the
 *   panel selects and reports materials by this id;
 * - ProblemRole and Qt::ToolTipRole: why the material cannot be edited (no name, a name used twice),
 *   empty when it can.
 * - MultiSubRole: the material is a Multi/Sub-Object (the slot shows a mark); ReadOnlyRole: it cannot
 *   be edited (a mark too).
 * The panel tells the model the sample size it shows (setSampleSize); the model draws its samples
 * at that size (CSampleRenderer) and signals dataChanged when one is ready.
 */
class CMaterialListModel : public QAbstractListModel
{
	Q_OBJECT

public:
	enum TRole
	{
		MaterialIdRole = Qt::UserRole + 1,
		SampleRole,
		ProblemRole,
		MultiSubRole,
		ReadOnlyRole
	};

	explicit CMaterialListModel(QObject *parent = nullptr);

	virtual quint64 materialIdAt(int row) const = 0;
	/// The row of a material id; -1.
	virtual int rowOfMaterial(quint64 id) const = 0;

	void setSampleSize(int size);
	int sampleSize() const { return m_SampleSize; }

signals:
	void sampleSizeChanged(int size);

private:
	int m_SampleSize = 64;
};

/**
 * A list of named colours shown as painted swatches: the Materials panel's content until the
 * document provides its own, and the model of the tests.
 */
class CPlaceholderMaterialList : public CMaterialListModel
{
	Q_OBJECT

public:
	struct SEntry
	{
		quint64 Id = 0;
		QString Name;
		QColor Colour;
		QString Problem;
	};

	explicit CPlaceholderMaterialList(QObject *parent = nullptr);

	void setEntries(const QVector<SEntry> &entries);
	const QVector<SEntry> &entries() const { return m_Entries; }

	/// A shaded ball of a colour on the plain sample background.
	static QImage paintSwatch(const QColor &colour, int size);

	quint64 materialIdAt(int row) const override;
	int rowOfMaterial(quint64 id) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
	QVector<SEntry> m_Entries;
};

/**
 * The top level materials of an open document (IMaterialList), with their samples from the sample
 * cache: a row is told changed when its material (or a sub-material of it) changes and again when
 * its new sample is drawn.
 */
class CMaterialGridModel : public CMaterialListModel
{
	Q_OBJECT

public:
	explicit CMaterialGridModel(CSampleCache *cache, QObject *parent = nullptr);

	/// The materials shown; null shows none.
	void setList(IMaterialList *list);
	IMaterialList *list() const { return m_List; }
	/// Samples are drawn at the sample size times this (the device pixel ratio of the view).
	void setPixelRatio(qreal ratio);

	quint64 materialIdAt(int row) const override;
	int rowOfMaterial(quint64 id) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
	void reload();
	void onMaterialChanged(TMaterialId id);
	void onSampleReady(TMaterialId id);

	CSampleCache *m_Cache;
	IMaterialList *m_List = nullptr;
	QVector<TMaterialId> m_Rows;
	qreal m_PixelRatio = 1.0;
};

#endif // NL_MATERIAL_EDITOR_MATERIAL_LIST_MODEL_H
