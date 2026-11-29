/**
 * \file model_extras.h
 * \brief The NeL data a glTF model (.gltf or .glb) carries in itself, for the assimp route: the built
 * nel_* keys of its materials, the node keys of its nodes, the nel_* keys of asset.extras. The same
 * vocabulary as the model's sidecar (nel_sidecar.h) and as the files of the .max converter, read from
 * the glTF JSON directly (never through assimp's metadata), and bound by the place of the material or
 * the node in the file: no name is needed.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Binding to the assimp scene: assimp's glTF importer makes material i of the file the scene material
 * i (and appends a default material without a name), and makes the nodes of the scene the file names
 * (one root node: that node is the scene root; several: a root above them) in the file's order. The
 * pairing checks this, by the names and the child counts, and refuses to bind when they differ.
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

#ifndef NL_MESH_UTILS_MODEL_EXTRAS_H
#define NL_MESH_UTILS_MODEL_EXTRAS_H

#include <nel/misc/types_nl.h>
#include <nel/misc/smart_ptr.h>
#include <nel/3d/material.h>

#include <map>
#include <string>
#include <vector>

#include "nel_sidecar.h"

struct aiScene;

namespace NLPIPELINE {
class CToolLogger;
}

/// A file the assimp route reads its own NeL data from: .gltf and .glb (ASCII case-insensitive), never a
/// sidecar.
bool isGltfModelFile(const std::string &path);

/// One material of the file's "materials" array.
struct CModelFileMaterial
{
	bool HasName;
	std::string Name;
	/// Its extras have a nel_* key.
	bool HasNelKeys;
	/// The material its built keys reconstruct (nel_flags present), NULL without.
	NLMISC::CSmartPtr<NL3D::CMaterial> Built;

	CModelFileMaterial()
	    : HasName(false)
	    , HasNelKeys(false)
	{
	}
};

/// One node of the file's "nodes" array.
struct CModelFileNode
{
	bool HasName;
	std::string Name;
	/// The node keys of its extras.
	CNodeProperties Properties;
	std::vector<uint> Children;

	CModelFileNode()
	    : HasName(false)
	{
	}
};

/// The NeL data of a glTF model.
struct CModelExtras
{
	/// The model's JSON was read.
	bool Read;
	/// asset.extras.nel_source: the file was written by the .max converter (its own route reads it).
	bool NelSource;
	std::vector<CModelFileMaterial> Materials;
	std::vector<CModelFileNode> Nodes;
	/// The root nodes of the scene the importer reads (the "scene" one, else the first).
	std::vector<uint> SceneNodes;
	/// The nel_* keys of asset.extras.
	std::vector<std::string> SceneKeys;

	CModelExtras()
	    : Read(false)
	    , NelSource(false)
	{
	}
	/// A material or the asset has nel_* keys, or a node has node keys.
	bool hasNelData() const;
	/// Some material has built keys.
	bool hasMaterials() const;
	/// Some node has node keys.
	bool hasNodes() const;
};

/// Reads the NeL data of the model when it is a glTF (isGltfModelFile; another file gives Read false and
/// true). What it tells goes to the tool log and to messages when given. A material whose built keys do
/// not reconstruct, or whose nel_flags is not an integer, a node key of the wrong type, two skeleton
/// roots: false, with the place and the remedy (the import stops, as it does for a sidecar: a damaged file
/// never builds silently). An extras that is not an object is data of another tool and carries no NeL key.
/// A material whose extras have nel_* keys but no nel_flags (a nel_material_script object only), and
/// nel_* keys the assimp route does not read, are told as warnings (not for a file of the .max converter,
/// whose own route reads them).
bool readModelExtras(const std::string &path, CModelExtras &extras, NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath,
    std::vector<std::string> *messages = NULL);

/// The same from the bytes of the file (path names it in the messages).
bool readModelExtrasBytes(const std::string &bytes, const std::string &path, CModelExtras &extras, NLPIPELINE::CToolLogger &logger,
    const std::string &sourceFilePath, std::vector<std::string> *messages = NULL);

/// The index in the file of each node of the assimp scene (by node pointer). False, with the reason in
/// problem, when the scene's tree is not the file's (another root, child count or name).
bool pairModelFileNodes(const CModelExtras &extras, const aiScene *scene, std::map<const void *, uint> &nodeIndex, std::string &problem);

/// Whether scene material i is material i of the file: false, with the reason, when assimp's list does
/// not follow the file's (fewer materials, another name).
bool pairModelFileMaterials(const CModelExtras &extras, const aiScene *scene, std::string &problem);

#endif /* NL_MESH_UTILS_MODEL_EXTRAS_H */

/* end of file */
