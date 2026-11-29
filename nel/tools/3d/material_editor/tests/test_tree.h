/**
 * \file test_tree.h
 * \brief Scratch folders and synthetic project trees for the tests of the editor shell.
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

#ifndef NL_MATERIAL_EDITOR_TEST_TREE_H
#define NL_MATERIAL_EDITOR_TEST_TREE_H

#include <QString>
#include <QStringList>
#include <QTemporaryDir>

/// A folder under the scratch folder of the build tree, removed with the object.
class CScratchDir
{
public:
	CScratchDir();

	bool isValid() const { return m_Dir.isValid(); }
	/// Absolute, forward slashes.
	QString path() const;
	QString filePath(const QString &relative) const;

	/// Makes folders (entries ending in '/') and small files, relative to the scratch folder.
	void make(const QStringList &entries) const;
	/// The number of directories named `.nel` under the scratch folder.
	int countNelDirectories() const;

private:
	QTemporaryDir m_Dir;
};

/// Where the tests leave pictures of the window for a person to look at; made on first use.
QString testOutputDir();

/// A project in a scratch folder: `.nel`, and a graphics folder with folders and model files.
///   graphics/characters/fyros/        fy_hof_armor.max, fy_hom_armor.MAX, fy_cape.fbx, notes.txt,
///                                     tree.obj, tree.obj.materials.gltf
///   graphics/characters/matis/        (empty)
///   graphics/landscape/               canopy.max
///   graphics/.svn/                    hidden
///   graphics/Zeta/                    zeta.max
void makeTestProject(const CScratchDir &scratch);

#endif // NL_MATERIAL_EDITOR_TEST_TREE_H
