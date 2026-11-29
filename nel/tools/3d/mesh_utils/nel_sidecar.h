/**
 * \file nel_sidecar.h
 * \brief The NeL metadata sidecar of a model file the assimp route reads: '<model file name>.nel.gltf'
 * beside the model, a glTF that holds what the model file cannot carry for NeL. Its "materials" are
 * bound to the scene materials by name (as a materials sidecar given with --materials), its "nodes"
 * are dummy nodes bound to the scene nodes by exact name, each with per-node nel_* extras of the same
 * vocabulary the .max converter writes. Its asset.extras may hold properties of the scene; the assimp
 * route reads none yet.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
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

#ifndef NL_MESH_UTILS_NEL_SIDECAR_H
#define NL_MESH_UTILS_NEL_SIDECAR_H

#include <nel/misc/types_nl.h>

#include <map>
#include <string>
#include <vector>

namespace NLPIPELINE {
class CToolLogger;
}

namespace NLGLTF {
class CJsonValue;
}

#include "../nel_gltf/nel_sidecar_name.h"

// The name of the sidecar: NLGLTF::nelSidecarPathOf, NLGLTF::isNelSidecarFileName

/// The properties a sidecar gives one node (the defaults are those of a node without an entry).
struct CNodeProperties
{
	/// nel_shape: the meshes of the node build a shape (default true).
	bool Shape;
	/// nel_instance_name: the node is an instance placed by its name, not a shape of its own.
	std::string InstanceName;
	/// nel_skeleton_root: the skeleton is this node and every node under it (without one, the node
	/// named Bip01, any case).
	bool SkeletonRoot;
	/// nel_unheritScale, nel_lodDisableDistance of a bone, when the entry has them (over the in-file
	/// extras of the node).
	bool HasUnheritScale;
	bool UnheritScale;
	bool HasLodDisableDistance;
	float LodDisableDistance;

	CNodeProperties()
	    : Shape(true)
	    , SkeletonRoot(false)
	    , HasUnheritScale(false)
	    , UnheritScale(false)
	    , HasLodDisableDistance(false)
	    , LodDisableDistance(0.f)
	{
	}
};

/// By exact node name.
typedef std::map<std::string, CNodeProperties> TNodePropertiesMap;

/// Tells a problem of a sidecar: as an error or a warning of the tool log, and in messages when given
/// (for a caller that shows them).
void tellSidecarProblem(NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, bool error, const std::string &text,
    std::vector<std::string> *messages);

/// The properties of a node by its exact name; NULL when the sidecar has no entry for it.
const CNodeProperties *findNodeProperties(const TNodePropertiesMap &nodes, const std::string &name);

/// Reads a sidecar file as JSON; false, with the reason told, when it cannot be read or parsed.
bool readSidecarJson(const std::string &path, NLGLTF::CJsonValue &json, NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath,
    std::vector<std::string> *messages = NULL);

/// The "nodes" of a sidecar (none is fine). A node without a name, and nel_* keys the assimp route
/// does not read (the rest of the vocabulary the .max converter writes, those of asset.extras), are
/// warned and left; two entries of one name, a key of the wrong type and a second skeleton root are
/// errors (false): an ambiguous or malformed sidecar never builds silently.
bool readNodeSidecar(const NLGLTF::CJsonValue &json, const std::string &path, TNodePropertiesMap &nodes,
    NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath, std::vector<std::string> *messages = NULL);

#endif /* NL_MESH_UTILS_NEL_SIDECAR_H */

/* end of file */
