/**
 * \file model_extras.cpp
 * \brief See model_extras.h.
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

#include <nel/misc/types_nl.h>
#include "model_extras.h"

#include <cstdio>
#include <set>

#include <assimp/material.h>
#include <assimp/scene.h>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/tool_logger.h>

#include "../nel_gltf/gltf_json_patch.h"
#include "../nel_gltf/gltf_material.h"
#include "../nel_gltf/json_value.h"
#include "../nel_gltf/nel_sidecar_name.h"

using NLGLTF::CJsonValue;
using NLMISC::toString;

namespace {

/// The node keys the skeleton reader takes from assimp's metadata of the node (the bit-exact transform of
/// the skeleton exporter's glTF): read, so never listed as not read.
bool isTransformKey(const std::string &key)
{
	static const char *s_Keys[] = { "nel_tx", "nel_ty", "nel_tz", "nel_rx", "nel_ry", "nel_rz", "nel_rw", "nel_sx", "nel_sy", "nel_sz" };
	for (uint i = 0; i < sizeof(s_Keys) / sizeof(s_Keys[0]); ++i)
		if (key == s_Keys[i])
			return true;
	return false;
}

std::string listOf(const std::set<std::string> &keys)
{
	std::string out;
	for (std::set<std::string>::const_iterator it = keys.begin(); it != keys.end(); ++it)
		out += (out.empty() ? "" : ", ") + *it;
	return out;
}

std::string materialWhere(const std::string &path, uint index, const CModelFileMaterial &m)
{
	if (m.HasName && !m.Name.empty())
		return toString("The model '%s', material %u '%s'", path.c_str(), index, m.Name.c_str());
	return toString("The model '%s', material %u", path.c_str(), index);
}

std::string nodeWhere(const std::string &path, uint index, const CModelFileNode &n)
{
	if (n.HasName && !n.Name.empty())
		return toString("The model '%s', node %u '%s'", path.c_str(), index, n.Name.c_str());
	return toString("The model '%s', node %u", path.c_str(), index);
}

bool pairNode(const CModelExtras &extras, const aiNode *node, uint index, std::map<const void *, uint> &nodeIndex, std::string &problem, uint depth)
{
	if (depth > 1024)
	{
		problem = "the node tree of the file is deeper than 1024 levels";
		return false;
	}
	if (index >= extras.Nodes.size())
	{
		problem = toString("the file names node %u, which it does not have", index);
		return false;
	}
	const CModelFileNode &n = extras.Nodes[index];
	if (n.HasName && !n.Name.empty() && n.Name != node->mName.C_Str())
	{
		problem = toString("node %u of the file is named '%s', the node assimp made of it '%s'", index, n.Name.c_str(), node->mName.C_Str());
		return false;
	}
	if (n.Children.size() != (size_t)node->mNumChildren)
	{
		problem = toString("node %u of the file has %u children, the node assimp made of it %u", index, (uint)n.Children.size(), node->mNumChildren);
		return false;
	}
	nodeIndex[node] = index;
	for (uint i = 0; i < node->mNumChildren; ++i)
		if (!pairNode(extras, node->mChildren[i], n.Children[i], nodeIndex, problem, depth + 1))
			return false;
	return true;
}

} // namespace

bool isGltfModelFile(const std::string &path)
{
	if (NLGLTF::isNelSidecarFileName(path))
		return false;
	const std::string ext = NLMISC::toLowerAscii(NLMISC::CFile::getExtension(path));
	return ext == "gltf" || ext == "glb";
}

bool CModelExtras::hasNelData() const
{
	return hasMaterials() || hasNodes() || !SceneKeys.empty();
}

bool CModelExtras::hasMaterials() const
{
	for (size_t i = 0; i < Materials.size(); ++i)
		if (Materials[i].Built)
			return true;
	return false;
}

bool CModelExtras::hasNodes() const
{
	for (size_t i = 0; i < Nodes.size(); ++i)
		if (Nodes[i].Properties.any())
			return true;
	return false;
}

bool readModelExtras(const std::string &path, CModelExtras &extras, NLPIPELINE::CToolLogger &logger, const std::string &sourceFilePath,
    std::vector<std::string> *messages)
{
	extras = CModelExtras();
	if (!isGltfModelFile(path))
		return true;
	std::string bytes;
	FILE *f = NLMISC::nlfopen(path, "rb");
	if (!f)
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s' cannot be read for its NeL data: check that it can be read", path.c_str()), messages);
		return false;
	}
	char buffer[65536];
	size_t n;
	while ((n = fread(buffer, 1, sizeof(buffer), f)) > 0)
		bytes.append(buffer, n);
	const bool failed = ferror(f) != 0;
	fclose(f);
	if (failed)
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("Reading the model '%s' for its NeL data failed: check the disk", path.c_str()), messages);
		return false;
	}
	return readModelExtrasBytes(bytes, path, extras, logger, sourceFilePath, messages);
}

bool readModelExtrasBytes(const std::string &bytes, const std::string &path, CModelExtras &extras, NLPIPELINE::CToolLogger &logger,
    const std::string &sourceFilePath, std::vector<std::string> *messages)
{
	extras = CModelExtras();
	std::string json, err;
	if (!NLGLTF::gltfJsonText(bytes, json, err))
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s' cannot be read for its NeL data: %s", path.c_str(), err.c_str()), messages);
		return false;
	}
	CJsonValue root;
	if (!root.parse(json, &err) || !root.isObject())
	{
		tellSidecarProblem(logger, sourceFilePath, true,
		    toString("The model '%s' is not a glTF JSON object (%s): repair it", path.c_str(), err.empty() ? "not an object" : err.c_str()), messages);
		return false;
	}
	extras.Read = true;

	// The scene: asset.extras
	const CJsonValue *asset = root.get("asset");
	const CJsonValue *assetExtras = asset && asset->isObject() ? asset->get("extras") : NULL;
	for (size_t m = 0; assetExtras && assetExtras->isObject() && m < assetExtras->members().size(); ++m)
	{
		const std::string &key = assetExtras->members()[m].first;
		if (key.compare(0, 4, "nel_") != 0)
			continue;
		extras.SceneKeys.push_back(key);
		if (key == "nel_source")
			extras.NelSource = true;
	}

	// The materials
	const CJsonValue *materials = root.get("materials");
	if (materials && !materials->isArray())
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s' has a \"materials\" member that is not an array: repair it", path.c_str()), messages);
		return false;
	}
	extras.Materials.resize(materials ? materials->size() : 0);
	for (uint i = 0; materials && i < (uint)materials->size(); ++i)
	{
		const CJsonValue *m = materials->at(i);
		CModelFileMaterial &material = extras.Materials[i];
		if (!m->isObject())
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s', material %u, is not an object: repair it", path.c_str(), i), messages);
			return false;
		}
		const CJsonValue *name = m->get("name");
		if (name && name->isString())
		{
			material.HasName = true;
			material.Name = name->asString();
		}
		// extras of another type than an object are data of another tool, and carry no NeL key
		const CJsonValue *ex = m->get("extras");
		if (!ex || !ex->isObject())
			continue;
		for (size_t k = 0; k < ex->members().size() && !material.HasNelKeys; ++k)
			material.HasNelKeys = ex->members()[k].first.compare(0, 4, "nel_") == 0;
		const CJsonValue *flags = ex->get("nel_flags");
		if (!flags)
		{
			if (material.HasNelKeys && !extras.NelSource)
				tellSidecarProblem(logger, sourceFilePath, false,
				    materialWhere(path, i, material) + " has nel_* extras without built keys (nel_flags): the shape process converts the material "
				                                       "from the model; save it from the NeL Material Editor to write them",
				    messages);
			continue;
		}
		if (!flags->isInt())
		{
			tellSidecarProblem(logger, sourceFilePath, true,
			    materialWhere(path, i, material) + ": nel_flags is not an integer, so the material cannot be verified: write the flags of the material as an integer",
			    messages);
			return false;
		}
		NLMISC::CSmartPtr<NL3D::CMaterial> built = new NL3D::CMaterial();
		if (!NLGLTF::materialFromExtras(*ex, *built, &err))
		{
			tellSidecarProblem(logger, sourceFilePath, true,
			    materialWhere(path, i, material) + ": the built nel_* keys do not reconstruct (" + err
			        + "): repair them, or remove the nel_* keys of the material to have it converted from the model",
			    messages);
			return false;
		}
		material.Built = built;
	}

	// The nodes
	const CJsonValue *nodes = root.get("nodes");
	if (nodes && !nodes->isArray())
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s' has a \"nodes\" member that is not an array: repair it", path.c_str()), messages);
		return false;
	}
	extras.Nodes.resize(nodes ? nodes->size() : 0);
	std::set<std::string> notRead;
	sint root0 = -1;
	for (uint i = 0; nodes && i < (uint)nodes->size(); ++i)
	{
		const CJsonValue *n = nodes->at(i);
		CModelFileNode &node = extras.Nodes[i];
		if (!n->isObject())
		{
			tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s', node %u, is not an object: repair it", path.c_str(), i), messages);
			return false;
		}
		const CJsonValue *name = n->get("name");
		if (name && name->isString())
		{
			node.HasName = true;
			node.Name = name->asString();
		}
		const CJsonValue *children = n->get("children");
		for (size_t c = 0; children && children->isArray() && c < children->size(); ++c)
		{
			const CJsonValue *child = children->at(c);
			if (!child->isInt() || child->asInt() < 0 || child->asInt() >= (sint64)nodes->size())
			{
				tellSidecarProblem(logger, sourceFilePath, true, nodeWhere(path, i, node) + ": a child is not the index of a node: repair it", messages);
				return false;
			}
			node.Children.push_back((uint)child->asInt());
		}
		const CJsonValue *ex = n->get("extras");
		if (!ex || !ex->isObject())
			continue;
		std::set<std::string> nodeNotRead;
		std::string key, expected;
		if (!readNodeKeys(*ex, node.Properties, nodeNotRead, key, expected))
		{
			tellSidecarProblem(logger, sourceFilePath, true, nodeWhere(path, i, node) + ": " + key + " is not " + expected + ": repair it", messages);
			return false;
		}
		for (std::set<std::string>::const_iterator it = nodeNotRead.begin(); it != nodeNotRead.end(); ++it)
			if (!isTransformKey(*it))
				notRead.insert(*it);
		if (node.Properties.HasSkeletonRoot && node.Properties.SkeletonRoot)
		{
			if (root0 >= 0)
			{
				tellSidecarProblem(logger, sourceFilePath, true,
				    toString("The model '%s' makes both node %u and node %u the skeleton root: keep nel_skeleton_root on one of them", path.c_str(), (uint)root0, i),
				    messages);
				return false;
			}
			root0 = (sint)i;
		}
	}

	// The scene the importer reads: "scene", else the first
	const CJsonValue *scenes = root.get("scenes");
	sint scene = (sint)root.getInt("scene", 0);
	const CJsonValue *chosen = scenes && scenes->isArray() && scene >= 0 ? scenes->at((size_t)scene) : NULL;
	const CJsonValue *sceneNodes = chosen && chosen->isObject() ? chosen->get("nodes") : NULL;
	for (size_t i = 0; sceneNodes && sceneNodes->isArray() && i < sceneNodes->size(); ++i)
	{
		const CJsonValue *node = sceneNodes->at(i);
		if (node->isInt() && node->asInt() >= 0 && node->asInt() < (sint64)extras.Nodes.size())
			extras.SceneNodes.push_back((uint)node->asInt());
	}

	// What the assimp route does not read; a file of the .max converter is read by its own route, the
	// assimp import of it is the material editor's view
	if (!extras.NelSource)
	{
		if (!notRead.empty())
			tellSidecarProblem(logger, sourceFilePath, false, toString("The model '%s' has node keys the assimp route does not read: %s", path.c_str(), listOf(notRead).c_str()),
			    messages);
		if (!extras.SceneKeys.empty())
		{
			std::set<std::string> keys(extras.SceneKeys.begin(), extras.SceneKeys.end());
			tellSidecarProblem(logger, sourceFilePath, false, toString("The model '%s' has scene keys the assimp route does not read: %s", path.c_str(), listOf(keys).c_str()),
			    messages);
		}
	}
	return true;
}

bool pairModelFileNodes(const CModelExtras &extras, const aiScene *scene, std::map<const void *, uint> &nodeIndex, std::string &problem)
{
	nodeIndex.clear();
	const aiNode *root = scene ? scene->mRootNode : NULL;
	if (!root)
	{
		problem = "the scene has no root node";
		return false;
	}
	// one root node of the file is the scene's root; several are the children of a root made above them
	if (extras.SceneNodes.size() == 1)
		return pairNode(extras, root, extras.SceneNodes[0], nodeIndex, problem, 0);
	if ((size_t)root->mNumChildren != extras.SceneNodes.size())
	{
		problem = toString("the scene of the file has %u root nodes, the root assimp made %u children", (uint)extras.SceneNodes.size(), root->mNumChildren);
		return false;
	}
	for (uint i = 0; i < root->mNumChildren; ++i)
		if (!pairNode(extras, root->mChildren[i], extras.SceneNodes[i], nodeIndex, problem, 1))
			return false;
	return true;
}

bool pairModelFileMaterials(const CModelExtras &extras, const aiScene *scene, std::string &problem)
{
	if (!scene || (size_t)scene->mNumMaterials < extras.Materials.size())
	{
		problem = toString("the file has %u materials, the scene assimp made of it %u", (uint)extras.Materials.size(), scene ? scene->mNumMaterials : 0);
		return false;
	}
	for (uint i = 0; i < (uint)extras.Materials.size(); ++i)
	{
		const CModelFileMaterial &m = extras.Materials[i];
		if (!m.HasName || m.Name.empty())
			continue;
		aiString name;
		if (scene->mMaterials[i]->Get(AI_MATKEY_NAME, name) != aiReturn_SUCCESS || m.Name != name.C_Str())
		{
			problem = toString("material %u of the file is named '%s', scene material %u '%s'", i, m.Name.c_str(), i, name.C_Str());
			return false;
		}
	}
	return true;
}

/* end of file */
