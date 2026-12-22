/**
 * \file stored_paths.h
 * \brief The file paths a scene stores: those the export opens a file by, and the textures; read and written.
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
 * The textures are listed apart (storedTextures): the export writes the name of a texture without its folder, and whoever
 * loads the shape looks the name up. The stored path is the one the modelling program finds the texture by, and the export
 * plugin where it computes lightmaps: it reads the texture of a transparent object between a light and a lightmap by it. The
 * source files of the XRef objects are in neither list: the program opens them as it loads the scene (CXRefObject::fileName).
 *
 * Census of the textures of the graphics folder (8634 files): of the paths of bitmaps, 160,450 are R:\graphics\ and the path of
 * a file that is there, in the letters it has on the disk, and 39 name in another way a texture one file has the base name of;
 * of the names in the NeL Multi Bitmaps 159,757 and 229. No path of a file that is there has another form.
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

class CConfig;
class CScene;
class CSceneClass;

/// The sub-id of the script entry of a node that names its interface file
const uint32 MeshInterfaceFileEntry = 1423062700;

/// A stored path: one the export opens a file by (storedPaths), or a texture (storedTextures)
struct SStoredPath
{
	enum TKind
	{
		/// The file of a particle system object
		ParticleSystem,
		/// The interface file of a node
		MeshInterface,
		/// The path of a bitmap (CBitmapTex), with its older name record where that holds the same path
		Bitmap,
		/// One of the file names of a NeL Multi Bitmap (CNelMultiBitmap)
		MultiBitmap,
		/// One of the textures of a flare (CNelFlare)
		Flare
	};
	TKind Kind;
	/// The place among the names of the object (NeL Multi Bitmap: 0 to 7, flare: 0 to 9), else 0
	uint Slot;
	/// The path as stored, as UTF-8 (stored_text.h)
	std::string Path;
	/// The object that stores it (the particle system object, the node, the texmap, the flare), and its storage index
	CSceneClass *Object;
	uint32 Index;
	/// The names of the nodes it is for: those that show the particle system object, or the node itself; none for a texture
	std::vector<std::string> Nodes;
	SStoredPath()
	    : Kind(ParticleSystem)
	    , Slot(0)
	    , Object(NULL)
	    , Index(0)
	{
	}
};

/// "particle system", "mesh interface", "bitmap", "multi bitmap" or "flare"
const char *storedPathKindName(SStoredPath::TKind kind);

/// Every path of a parsed scene the export opens a file by, in the order of the objects. An object without one, or with an
/// empty one, is left out.
void storedPaths(CScene *scene, std::vector<SStoredPath> &paths);

/// Every texture of a parsed scene the same way: the bitmaps whose path is stored inline (CBitmapTex::path), the file names of
/// the NeL Multi Bitmaps, the textures of the flares
void storedTextures(CScene *scene, std::vector<SStoredPath> &paths);

/// Whether setStoredPath writes the path. False with why for an empty path, for one with characters the file cannot hold
/// (it stores the text as 8-bit characters, stored_text.h), and for an object that is not in a form the library writes. config
/// is the Config stream of the file, which holds the definition a name of a NeL Multi Bitmap is written by: that kind is
/// refused without it, the others do not need it.
bool canSetStoredPath(const SStoredPath &stored, const std::string &path, std::string &why, const CConfig *config = NULL);

/// Stores another path in place of one of storedPaths or storedTextures, and nothing else: the parameter of the particle
/// system object, and with it the script entry the object repeats its file in (CNelParticleSystem::InstanceShapeEntry) where it
/// has one that holds the same text; an object without that entry gets none, and one that holds another text is kept. The
/// interface file of a node is that one entry. The path of a bitmap takes its older name record with it in the same way. False
/// with why, and the scene as it was, when canSetStoredPath refuses.
bool setStoredPath(SStoredPath &stored, const std::string &path, std::string &why, const CConfig *config = NULL);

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
