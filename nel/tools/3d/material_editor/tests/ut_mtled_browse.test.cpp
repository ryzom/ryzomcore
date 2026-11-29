/**
 * \file ut_mtled_browse.test.cpp
 * \brief The Browse and Models panels on a synthetic tree: folders, the model filter, the order, the
 * state marks; the placeholder of the Materials panel.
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

#include <QIcon>
#include <QImage>
#include <QList>
#include <QListView>
#include <QMap>

#include "icons.h"
#include "project.h"
#include "test_tree.h"
#include "ui/folder_tree_model.h"
#include "ui/material_list_model.h"
#include "ui/materials_panel.h"
#include "ui/model_formats.h"
#include "ui/model_list_model.h"

#include "doc/session.h"
#include "doc/sidecar.h"

#include <gtest/gtest.h>

namespace {

QStringList childNames(CFolderTreeModel &model, const QModelIndex &parent)
{
	if (model.canFetchMore(parent))
		model.fetchMore(parent);
	QStringList names;
	for (int row = 0; row < model.rowCount(parent); ++row)
		names.append(model.data(model.index(row, 0, parent)).toString());
	return names;
}

QStringList modelNames(const CModelListModel &model)
{
	QStringList names;
	for (int row = 0; row < model.rowCount(); ++row)
		names.append(model.data(model.index(row)).toString());
	return names;
}

} // namespace

TEST(CUTMtledBrowse, modelFileNames)
{
	EXPECT_TRUE(isModelFileName("armor.max"));
	EXPECT_TRUE(isModelFileName("ARMOR.MAX"));
	EXPECT_TRUE(isModelFileName("tree.obj"));
	EXPECT_TRUE(isModelFileName("scene.gltf"));
	EXPECT_TRUE(isModelFileName("scene.glb"));
	EXPECT_TRUE(isModelFileName("cape.fbx"));
	// a NeL sidecar is never a model, also the one of a glTF model (which ends in .gltf)
	EXPECT_FALSE(isModelFileName("tree.obj.nel.gltf"));
	EXPECT_FALSE(isModelFileName("TREE.OBJ.NEL.GLTF"));
	EXPECT_FALSE(isModelFileName("tree.nel.gltf"));
	EXPECT_FALSE(isModelFileName("Tree.Nel.Gltf"));
	EXPECT_FALSE(isModelFileName("armor.max.bak"));
	EXPECT_FALSE(isModelFileName("notes.txt"));
	EXPECT_FALSE(isModelFileName("max"));
	EXPECT_FALSE(isModelFileName("texture.dds"));
	EXPECT_EQ(modelFileExtensions().first(), QString("max"));
}

TEST(CUTMtledBrowse, folderTree)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CFolderTreeModel model;
	model.setRootFolder(scratch.filePath("project/graphics"), "graphics");
	ASSERT_EQ(model.rowCount(), 1);
	const QModelIndex top = model.index(0, 0);
	EXPECT_EQ(model.data(top).toString(), QString("graphics"));
	EXPECT_EQ(model.pathOf(top), scratch.filePath("project/graphics"));
	EXPECT_TRUE(model.hasChildren(top));
	// sorted without regard to case, the dot folder left out, folders only
	EXPECT_EQ(childNames(model, top), QStringList() << "characters"
	                                                << "landscape"
	                                                << "Zeta");
	const QModelIndex characters = model.index(0, 0, top);
	EXPECT_EQ(childNames(model, characters), QStringList() << "fyros"
	                                                       << "matis");
	const QModelIndex matis = model.index(1, 0, characters);
	EXPECT_FALSE(model.hasChildren(matis));
	EXPECT_EQ(model.parent(matis), characters);
}

TEST(CUTMtledBrowse, folderTreeFindsAPath)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CFolderTreeModel model;
	model.setRootFolder(scratch.filePath("project/graphics"), "graphics");
	const QModelIndex fyros = model.indexOf(scratch.filePath("project/graphics/characters/fyros"));
	ASSERT_TRUE(fyros.isValid());
	EXPECT_EQ(model.pathOf(fyros), scratch.filePath("project/graphics/characters/fyros"));
	EXPECT_EQ(model.indexOf(scratch.filePath("project/graphics")), model.index(0, 0));
	EXPECT_FALSE(model.indexOf(scratch.filePath("project/graphics/.svn")).isValid());
	EXPECT_FALSE(model.indexOf(scratch.filePath("project/graphics/nowhere")).isValid());
	EXPECT_FALSE(model.indexOf(scratch.filePath("project")).isValid());
#ifdef Q_OS_WIN
	EXPECT_TRUE(model.indexOf(scratch.filePath("project/graphics/CHARACTERS/Fyros")).isValid());
#endif
	model.setRootFolder(QString(), QString());
	EXPECT_EQ(model.rowCount(), 0);
}

TEST(CUTMtledBrowse, folderTreeAtTheTopOfADrive)
{
	// --graphics X:/: a graphics folder that is the top of a drive, with a drive letter none of this
	// machine's drives has; the folders are given as values, and every path the tree asks for is
	// recorded
	QMap<QString, QStringList> folders;
	folders.insert("Q:/", QStringList() << "landscape"
	                                    << "stuff");
	folders.insert("Q:/stuff", QStringList() << "fyros");
	folders.insert("Q:/stuff/fyros", QStringList());
	folders.insert("Q:/landscape", QStringList());
	QStringList asked;
	CFolderTreeModel model;
	model.setLister([&folders, &asked](const QString &folder) {
		asked << folder;
		return folders.value(folder);
	});
	model.setRootFolder("Q:/", "Q:");
	const QModelIndex top = model.index(0, 0);
	EXPECT_EQ(model.pathOf(top), QString("Q:/"));
	EXPECT_TRUE(model.hasChildren(top));
	EXPECT_EQ(childNames(model, top), QStringList() << "landscape"
	                                                << "stuff");
	const QModelIndex stuff = model.index(1, 0, top);
	EXPECT_EQ(model.pathOf(stuff), QString("Q:/stuff"));
	EXPECT_EQ(childNames(model, stuff), QStringList() << "fyros");
	EXPECT_EQ(model.pathOf(model.index(0, 0, stuff)), QString("Q:/stuff/fyros"));
	EXPECT_FALSE(model.hasChildren(model.index(0, 0, top)));

	// a path inside the drive finds its item; one of another drive, or the drive's own path, as given
	const QModelIndex fyros = model.indexOf("Q:/stuff/fyros");
	ASSERT_TRUE(fyros.isValid());
	EXPECT_EQ(model.pathOf(fyros), QString("Q:/stuff/fyros"));
	EXPECT_EQ(model.indexOf("Q:/"), top);
#ifdef Q_OS_WIN
	EXPECT_EQ(model.indexOf("Q:\\stuff\\fyros"), fyros);
#endif
	EXPECT_FALSE(model.indexOf("P:/stuff/fyros").isValid());
	EXPECT_FALSE(model.indexOf("Q:/nowhere").isValid());
	for (const QString &folder : asked)
		EXPECT_FALSE(folder.mid(2).contains("//")) << folder.toStdString();

	// the same rule as the project's paths
	EXPECT_EQ(CProject::childPath("Q:/", "stuff"), QString("Q:/stuff"));
	EXPECT_EQ(CProject::childPath("Q:/stuff", "fyros"), QString("Q:/stuff/fyros"));
	EXPECT_EQ(CProject::relativeTo("Q:/", "Q:/stuff/fyros"), QString("stuff/fyros"));
	EXPECT_EQ(CProject::relativeTo("Q:/", "Q:/"), QString(""));
	EXPECT_TRUE(CProject::relativeTo("Q:/stuff", "Q:/stuffing").isNull());
}

TEST(CUTMtledBrowse, modelsOfAFolder)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	scratch.make(QStringList() << "project/graphics/characters/fyros/.hidden.max"
	                           << "project/graphics/characters/fyros/fy_hof_armor.max.bak");
	CModelListModel model;
	model.setFolder(scratch.filePath("project/graphics/characters/fyros"));
	// the model extensions only, no sidecar, no backup, no dot file; without regard to case
	EXPECT_EQ(modelNames(model), QStringList() << "fy_cape.fbx"
	                                           << "fy_hof_armor.max"
	                                           << "fy_hom_armor.MAX"
	                                           << "tree.obj");
	EXPECT_EQ(model.pathAt(1), scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max"));
	EXPECT_EQ(model.rowOfName("tree.obj"), 3);
	EXPECT_EQ(model.rowOfName("missing.max"), -1);
	model.setFolder(scratch.filePath("project/graphics/characters/matis"));
	EXPECT_EQ(model.rowCount(), 0);
	model.setFolder(QString());
	EXPECT_EQ(model.rowCount(), 0);
}

TEST(CUTMtledBrowse, aFolderOfTwoModelsAndTheirSidecars)
{
	// tree.gltf has tree.nel.gltf, tree.obj has tree.obj.nel.gltf: the two models are listed, their
	// sidecars not, and each model names its own
	CScratchDir scratch;
	scratch.make(QStringList() << "folder/tree.gltf"
	                           << "folder/tree.obj"
	                           << "folder/tree.nel.gltf"
	                           << "folder/tree.obj.nel.gltf");
	CModelListModel model;
	model.setFolder(scratch.filePath("folder"));
	EXPECT_EQ(modelNames(model), QStringList() << "tree.gltf"
	                                           << "tree.obj");
	EXPECT_EQ(QString::fromStdString(NLMTLDOC::sidecarPathOf(scratch.filePath("folder/tree.gltf").toStdString())), scratch.filePath("folder/tree.nel.gltf"));
	EXPECT_EQ(QString::fromStdString(NLMTLDOC::sidecarPathOf(scratch.filePath("folder/tree.obj").toStdString())),
	    scratch.filePath("folder/tree.obj.nel.gltf"));
	EXPECT_FALSE(NLMTLDOC::CSession::isModelFile(scratch.filePath("folder/tree.nel.gltf")));
	EXPECT_TRUE(NLMTLDOC::CSession::isModelFile(scratch.filePath("folder/tree.gltf")));
}

TEST(CUTMtledBrowse, sortingTiesAreStable)
{
	EXPECT_TRUE(CFolderTreeModel::lessName("apple", "Banana"));
	EXPECT_TRUE(CFolderTreeModel::lessName("Apple", "apple"));
	EXPECT_FALSE(CFolderTreeModel::lessName("apple", "Apple"));
	EXPECT_FALSE(CFolderTreeModel::lessName("zeta", "Alpha"));
}

TEST(CUTMtledBrowse, stateMarks)
{
	CScratchDir scratch;
	makeTestProject(scratch);
	CModelListModel model;
	model.setFolder(scratch.filePath("project/graphics/characters/fyros"));
	const QString armor = scratch.filePath("project/graphics/characters/fyros/fy_hof_armor.max");
	const int row = model.rowOfPath(armor);
	ASSERT_GE(row, 0);

	EXPECT_EQ(model.fileState(armor), ModelClean);
	EXPECT_EQ(model.data(model.index(row), Qt::DecorationRole).value<QIcon>().cacheKey(), Icons::model().cacheKey());

	int changed = 0;
	QObject::connect(&model, &CModelListModel::dataChanged, [&changed]() { ++changed; });
	model.setFileState(armor, ModelDirty);
	EXPECT_EQ(changed, 1);
	EXPECT_EQ(model.data(model.index(row), Qt::DecorationRole).value<QIcon>().cacheKey(), Icons::modelDirty().cacheKey());
	EXPECT_TRUE(model.data(model.index(row), Qt::ToolTipRole).toString().contains("Unsaved"));

	model.setFileState(armor, ModelFailed, "the probe stopped: unexpected chunk");
	EXPECT_EQ(model.data(model.index(row), Qt::DecorationRole).value<QIcon>().cacheKey(), Icons::modelFailed().cacheKey());
	EXPECT_TRUE(model.data(model.index(row), Qt::ToolTipRole).toString().contains("unexpected chunk"));
	EXPECT_EQ(model.data(model.index(row), CModelListModel::StateRole).toInt(), (int)ModelFailed);

	// kept while another folder is shown, by path
	model.setFolder(scratch.filePath("project/graphics/landscape"));
	model.setFolder(scratch.filePath("project/graphics/characters/fyros"));
	EXPECT_EQ(model.fileState(armor), ModelFailed);
#ifdef Q_OS_WIN
	EXPECT_EQ(model.fileState(armor.toUpper()), ModelFailed);
#endif
	model.setFileState(armor, ModelClean);
	EXPECT_EQ(model.data(model.index(row), Qt::DecorationRole).value<QIcon>().cacheKey(), Icons::model().cacheKey());
}

TEST(CUTMtledBrowse, iconsArePainted)
{
	const QIcon icons[] = { Icons::app(), Icons::undo(), Icons::redo(), Icons::save(), Icons::saveAll(), Icons::revert(), Icons::frame(),
		Icons::background(), Icons::lighting(), Icons::folder(), Icons::model(), Icons::modelDirty(), Icons::modelFailed() };
	for (const QIcon &icon : icons)
	{
		const QImage image = icon.pixmap(32, 32).toImage().convertToFormat(QImage::Format_ARGB32);
		ASSERT_FALSE(image.isNull());
		// something opaque, something transparent
		int opaque = 0, clear = 0;
		for (int y = 0; y < image.height(); ++y)
		{
			for (int x = 0; x < image.width(); ++x)
			{
				const int alpha = qAlpha(image.pixel(x, y));
				opaque += alpha > 200 ? 1 : 0;
				clear += alpha == 0 ? 1 : 0;
			}
		}
		EXPECT_GT(opaque, 40);
		EXPECT_GT(clear, 0);
	}
	EXPECT_EQ(Icons::appPixmap(256).width(), 256);
}

TEST(CUTMtledBrowse, placeholderMaterials)
{
	CPlaceholderMaterialList list;
	CPlaceholderMaterialList::SEntry stone;
	stone.Id = 11;
	stone.Name = "stone";
	stone.Colour = QColor(120, 110, 100);
	CPlaceholderMaterialList::SEntry leaf;
	leaf.Id = 42;
	leaf.Name = "leaf";
	leaf.Colour = QColor(40, 160, 60);
	leaf.Problem = "unnamed in the source file";
	list.setEntries(QVector<CPlaceholderMaterialList::SEntry>() << stone << leaf);

	CMaterialsPanel panel;
	panel.setSampleSize(48);
	panel.setModel(&list);
	EXPECT_EQ(list.sampleSize(), 48);
	EXPECT_EQ(panel.view()->iconSize(), QSize(48, 48));
	const QImage sample = list.data(list.index(0), CMaterialListModel::SampleRole).value<QImage>();
	EXPECT_EQ(sample.size(), QSize(48, 48));
	EXPECT_NE(sample.pixel(24, 24), sample.pixel(1, 1));
	EXPECT_EQ(list.data(list.index(1), CMaterialListModel::MaterialIdRole).toULongLong(), 42u);
	EXPECT_TRUE(list.data(list.index(1), Qt::ToolTipRole).toString().contains("unnamed"));

	QList<quint64> selected;
	QObject::connect(&panel, &CMaterialsPanel::materialSelected, [&selected](quint64 id) { selected.append(id); });
	EXPECT_TRUE(panel.selectMaterial(42));
	ASSERT_EQ(selected.size(), 1);
	EXPECT_EQ(selected[0], 42u);
	quint64 id = 0;
	EXPECT_TRUE(panel.selectedMaterial(id));
	EXPECT_EQ(id, 42u);
	EXPECT_FALSE(panel.selectMaterial(7));
}
