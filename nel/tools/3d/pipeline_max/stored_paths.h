/**
 * \file stored_paths.h
 * \brief The paths of a scene the export opens a file by, as they are stored: read and written.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 *
 * Two kinds of stored paths are opened as they stand when a scene is exported:
 * - the file of a particle system object (CNelParticleSystem, its parameter ps_file_name), which the export plugin opens
 *   for the box of the effect when it links the instances of a group to the clusters, and for the shape of the effect;
 * - the interface file of a node (the script entry MeshInterfaceFileEntry), a scene the export plugin merges to weld the
 *   normals of the border of a part.
 * A path of the graphics folder, R:\graphics\..., opens where the graphics folder is that drive. A path of the historical
 * network share of the database, \\Amiga\3D\Database\..., opens where that share is reached, which is nowhere today, and one
 * without its first backslashes opens nowhere.
 *
 * The other paths of a scene are not in the list: the file of a bitmap is known by its name alone (the export writes the
 * name of a texture without its folder), and the source files of the XRef objects are opened by the modelling program
 * itself, as it loads the scene (CXRefObject::fileName).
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
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_STORED_PATHS_H
#define PIPELINE_STORED_PATHS_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <vector>

namespace PIPELINE {
namespace MAX {

class CScene;
class CSceneClass;

/// The sub-id of the script entry of a node that names its interface file
const uint32 MeshInterfaceFileEntry = 1423062700;

/// A stored path the export opens a file by
struct SStoredPath
{
	enum TKind
	{
		/// The file of a particle system object
		ParticleSystem,
		/// The interface file of a node
		MeshInterface
	};
	TKind Kind;
	/// The path as stored, as UTF-8 (stored_text.h)
	std::string Path;
	/// The object that stores it (the particle system object, or the node), and its storage index
	CSceneClass *Object;
	uint32 Index;
	/// The names of the nodes it is for: those that show the particle system object, or the node itself
	std::vector<std::string> Nodes;
	SStoredPath()
	    : Kind(ParticleSystem)
	    , Object(NULL)
	    , Index(0)
	{
	}
};

/// "particle system" or "mesh interface"
const char *storedPathKindName(SStoredPath::TKind kind);

/// Every such path of a parsed scene, in the order of the objects. An object without one, or with an empty one, is left out.
void storedPaths(CScene *scene, std::vector<SStoredPath> &paths);

/// Whether setStoredPath writes the path. False with why for an empty path, for one with characters the file cannot hold
/// (it stores the text as 8-bit characters, stored_text.h), and for an object that is not in a form the library writes.
bool canSetStoredPath(const SStoredPath &stored, const std::string &path, std::string &why);

/// Stores another path in place of one of storedPaths, and nothing else: the parameter of the particle system object, and
/// with it the script entry the object repeats its file in (CNelParticleSystem::InstanceShapeEntry) where it has one that
/// holds the same text; an object without that entry gets none, and one that holds another text is kept. The interface file
/// of a node is that one entry. False with why, and the scene as it was, when canSetStoredPath refuses.
bool setStoredPath(SStoredPath &stored, const std::string &path, std::string &why);

/// Whether a path is one of the historical network share of the database: \\Amiga\3D\Database\ in any letter case, with
/// either kind of slash, and also with one or no backslash before it, as some files have it. rest is then what follows the
/// share, with its letters and slashes as they are.
bool isDatabaseSharePath(const std::string &path, std::string &rest);

/// The path of a file of the graphics folder in the form the scenes store it in: R:\graphics\ and the path below that folder
std::string graphicsFolderPath(const std::string &rest);

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* PIPELINE_STORED_PATHS_H */

/* end of file */
