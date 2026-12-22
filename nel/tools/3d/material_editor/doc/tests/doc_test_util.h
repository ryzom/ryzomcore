/**
 * \file doc_test_util.h
 * \brief Helpers of the tests of the document model: scratch project trees, file bytes, material
 * and shape bytes, waiting for signals, the corpus folder.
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

#ifndef MTLED_DOC_TEST_UTIL_H
#define MTLED_DOC_TEST_UTIL_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../../../nel_unit_test/ut_pipeline_scratch.h"

#include "doc/document.h"
#include "doc/session.h"

namespace NL3D {
class CMaterial;
class IShape;
class ITexture;
}

namespace PIPELINE {
namespace MAX {
class CStorageContainer;
}
}

namespace MTLEDTEST {

using NLUTPIPELINE::CScratchDir;

/// NEL_GRAPHICS_DIR with a final slash, empty when not set.
std::string graphicsDir();

/// A scratch project: '<scratch>/root/.nel' and '<scratch>/root/graphics', and unless withWorkspace is false a build workspace
/// whose project common/textures lists the folder 'textures' in MapSourceDirectories.
class CScratchProject
{
public:
	explicit CScratchProject(const std::string &name, bool withWorkspace = true);
	const CScratchDir &scratch() const { return m_Scratch; }
	std::string root() const { return m_Scratch.dir() + "root"; }
	std::string graphics() const { return m_Scratch.dir() + "root/graphics"; }
	/// Writes a file under the graphics folder; returns its path.
	std::string write(const std::string &rel, const std::string &content) const;
	/// Writes the directories.py of a project of the build workspace; returns its path.
	std::string writeWorkspaceProject(const std::string &project, const std::string &content) const;
	/// A session on the project (probing off unless asked).
	bool initSession(NLMTLDOC::CSession &session, bool probing = false) const;

private:
	CScratchDir m_Scratch;
};

std::string fileText(const std::string &path);
std::string shapeBytes(NL3D::IShape *shape);
/// A .ps file of a system of two locateds, the second's plane colliding with the first's particles; the first counts
/// extraCollisions more zones than collide with it, as a damaged file would hold (its system does not load then), and its
/// particles take texture. Returns path, empty when the file cannot be written.
QString writeParticleFile(const QString &path, uint extraCollisions, NL3D::ITexture *texture);

/// The OBJ of two boxes and its materials (Wood with a texture, Stone; Plane uses "wood", a duplicate
/// of Wood ignoring case when duplicate is set).
std::string objText(bool duplicate);
std::string mtlText(bool duplicate);
/// A glTF with one triangle per mesh, the nodes and materials given as JSON, and one mesh per entry of
/// meshMaterials (a material index, or -1 for none).
std::string gltfText(const std::string &nodes, const std::string &materials, const std::vector<int> &meshMaterials,
    const std::string &sceneNodes);

/// Runs the event loop until the condition holds or the time runs out.
template <class TCondition>
bool waitFor(TCondition condition, int msecs);
bool processEventsUntil(bool (*condition)(void *), void *data, int msecs);

/// Runs a program and waits; returns its exit code (-1 when it does not start or finish).
int runProgram(const QString &program, const QStringList &arguments, QString *output = nullptr, int msecs = 300000);

/// Whether the file at saved holds what a tool's save writes of the file original (its bytes): its streams in their
/// order, its other entries and class id, with the tool written as the last saver (PIPELINE::MAX::stampToolSave), and
/// no times in the directory (PIPELINE::MAX::TOOLSAVE). why says what differs.
bool savedByATool(const std::string &saved, const std::vector<uint8> &original, std::string *why = nullptr);

/// Two chunk trees with the same ids and bytes
bool sameTree(const PIPELINE::MAX::CStorageContainer &a, const PIPELINE::MAX::CStorageContainer &b);

/// The storage indices of the Scene objects that differ between the file before and the file after a save, false when
/// the files cannot be compared so: the file after is not what a tool's save writes of the file before but for its Scene
/// (PIPELINE::MAX::TOOLSAVE: a stream other than the Scene that differs, the other entries, the class id, the times of
/// the directory), or the object counts of the two Scenes differ. why says what.
bool changedObjects(const std::string &before, const std::string &after, std::set<uint32> &changed, std::string &why);

/// Every object of a file reachable from the given ones (storage indices) through references and reference tabs.
void reachable(const std::string &file, const std::set<uint32> &from, std::set<uint32> &out);

} // namespace MTLEDTEST

template <class TCondition>
bool MTLEDTEST::waitFor(TCondition condition, int msecs)
{
	struct SHolder
	{
		TCondition *Condition;
		static bool call(void *data) { return (*static_cast<SHolder *>(data)->Condition)(); }
	};
	SHolder holder;
	holder.Condition = &condition;
	return processEventsUntil(&SHolder::call, &holder, msecs);
}

#endif // MTLED_DOC_TEST_UTIL_H
