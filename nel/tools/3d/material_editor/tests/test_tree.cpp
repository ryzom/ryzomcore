/**
 * \file test_tree.cpp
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

#include "test_tree.h"
#include "project.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

namespace {

QString scratchTemplate()
{
	QDir().mkpath(MTLED_TEST_SCRATCH);
	return QString(MTLED_TEST_SCRATCH) + "/tree-XXXXXX";
}

} // namespace

CScratchDir::CScratchDir()
    : m_Dir(scratchTemplate())
{
}

QString CScratchDir::path() const
{
	return CProject::normalisePath(m_Dir.path());
}

QString CScratchDir::filePath(const QString &relative) const
{
	return path() + "/" + relative;
}

void CScratchDir::make(const QStringList &entries) const
{
	for (const QString &entry : entries)
	{
		const QString full = filePath(entry);
		if (entry.endsWith('/'))
		{
			QDir().mkpath(full);
			continue;
		}
		QDir().mkpath(QFileInfo(full).absolutePath());
		QFile file(full);
		if (file.open(QIODevice::WriteOnly))
			file.write("test");
	}
}

int CScratchDir::countNelDirectories() const
{
	int count = 0;
	QDirIterator it(path(), QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		it.next();
		if (it.fileName() == ".nel")
			++count;
	}
	return count;
}

QString testOutputDir()
{
	QDir().mkpath(MTLED_TEST_OUTPUT);
	return QString(MTLED_TEST_OUTPUT);
}

void makeTestProject(const CScratchDir &scratch)
{
	scratch.make(QStringList() << "project/.nel/"
	                           << "project/graphics/characters/fyros/fy_hof_armor.max"
	                           << "project/graphics/characters/fyros/fy_hom_armor.MAX"
	                           << "project/graphics/characters/fyros/fy_cape.fbx"
	                           << "project/graphics/characters/fyros/notes.txt"
	                           << "project/graphics/characters/fyros/tree.obj"
	                           << "project/graphics/characters/fyros/tree.obj.materials.gltf"
	                           << "project/graphics/characters/matis/"
	                           << "project/graphics/landscape/canopy.max"
	                           << "project/graphics/.svn/entries"
	                           << "project/graphics/Zeta/zeta.max");
}
