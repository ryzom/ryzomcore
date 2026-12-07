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
#include "../nel_gltf/gltf_node_props.h"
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
	// The layout of the NeL data of a glTF of the .max converter without the mark of such a file: a tool that saved it
	// dropped nel_source of the asset, and its nodes would be read with the meaning another model gives their properties
	if (!extras.NelSource && assetExtras && assetExtras->isObject() && assetExtras->get("nel_layout"))
	{
		tellSidecarProblem(logger, sourceFilePath, true,
		    toString("The model '%s' has nel_layout in asset.extras, the layout of the NeL data of a glTF the .max converter makes, and no nel_source "
		             "there: a tool that saved it dropped the mark of such a glTF, so the export would read the NeL properties of its nodes as those of "
		             "another model. Convert the .max file to glTF again, or put nel_source back into asset.extras",
		        path.c_str()),
		    messages);
		return false;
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

	// The nodes. (In a converter's file what a node's properties decide follows the layout of its NeL data, as in
	// the build from that file: readNodeKeys.)
	const int converterLayout = extras.NelSource ? (int)assetExtras->getInt("nel_layout", 1) : -1;
	extras.ConverterLayout = converterLayout;
	// A file of the converter from before the placement of the maps went into its texture coordinates: said for
	// every such file, as nothing in it tells whether one of its maps is placed
	if (converterLayout >= 0 && !NLGLTF::unplacedTexCoordsNote(converterLayout).empty())
		tellSidecarProblem(logger, sourceFilePath, false, toString("The model '%s' ", path.c_str()) + NLGLTF::unplacedTexCoordsNote(converterLayout), messages);
	const CJsonValue *nodes = root.get("nodes");
	if (nodes && !nodes->isArray())
	{
		tellSidecarProblem(logger, sourceFilePath, true, toString("The model '%s' has a \"nodes\" member that is not an array: repair it", path.c_str()), messages);
		return false;
	}
	// A property of a node (the NeL properties a converter's file carries) that names a node by a name several
	// nodes have: a mistake in the file, told as the builds tell it
	if (nodes)
	{
		std::vector<std::string> mistakes;
		NLGLTF::ambiguousNodeReferences(*nodes, mistakes);
		for (size_t i = 0; i < mistakes.size(); ++i)
			tellSidecarProblem(logger, sourceFilePath, false, mistakes[i], messages);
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
		const CJsonValue *mesh = n->get("mesh");
		if (mesh && mesh->isInt() && mesh->asInt() >= 0)
			node.Mesh = (sint)mesh->asInt();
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
		// The marks the .max converter writes on every node of a glTF it makes, which a tool that keeps the extras of the
		// nodes keeps, in a file without nel_source: as above (an instance name keeps a node of another model from giving a
		// shape, where in a glTF of the converter it names the node in its instance group)
		const char *const marks[] = { NLGLTF::NodePropsConvertedMember, "nel_class" };
		for (size_t k = 0; !extras.NelSource && k < sizeof(marks) / sizeof(marks[0]); ++k)
		{
			if (!ex->get(marks[k]))
				continue;
			tellSidecarProblem(logger, sourceFilePath, true,
			    nodeWhere(path, i, node) + " has " + marks[k]
			        + ", which the .max converter writes on the nodes of a glTF it makes, and the file has no nel_source in asset.extras: a tool that "
			          "saved it dropped the mark of such a glTF, so the export would read the NeL properties of its nodes as those of another model. "
			          "Convert the .max file to glTF again, or put nel_source back into asset.extras",
			    messages);
			return false;
		}
		std::set<std::string> nodeNotRead;
		std::string key, expected;
		if (!readNodeKeys(*ex, node.Properties, nodeNotRead, key, expected, converterLayout))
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
				    toString("The model '%s' makes both node %u and node %u the skeleton root: keep Skeleton root (skeleton.root in nel_props, or the older "
				             "nel_skeleton_root) on one of them",
				        path.c_str(), (uint)root0, i),
				    messages);
				return false;
			}
			root0 = (sint)i;
		}
	}

	// The material of each primitive of each mesh
	const CJsonValue *meshes = root.get("meshes");
	for (size_t m = 0; meshes && meshes->isArray() && m < meshes->size(); ++m)
	{
		extras.MeshMaterials.push_back(std::vector<sint>());
		const CJsonValue *primitives = meshes->at(m)->isObject() ? meshes->at(m)->get("primitives") : NULL;
		for (size_t p = 0; primitives && primitives->isArray() && p < primitives->size(); ++p)
		{
			const CJsonValue *material = primitives->at(p)->isObject() ? primitives->at(p)->get("material") : NULL;
			extras.MeshMaterials.back().push_back(material && material->isInt() && material->asInt() >= 0 ? (sint)material->asInt() : -1);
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

bool mapModelFileMaterials(const CModelExtras &extras, const aiScene *scene, const std::map<const void *, uint> &nodeIndex,
    std::vector<sint> &sceneToFile, std::string &problem)
{
	sceneToFile.assign(scene ? scene->mNumMaterials : 0, -1);
	if (!scene)
	{
		problem = "there is no scene";
		return false;
	}
	for (std::map<const void *, uint>::const_iterator it = nodeIndex.begin(); it != nodeIndex.end(); ++it)
	{
		const aiNode *node = static_cast<const aiNode *>(it->first);
		const CModelFileNode &fileNode = extras.Nodes[it->second];
		const uint primitives = fileNode.Mesh >= 0 && (size_t)fileNode.Mesh < extras.MeshMaterials.size() ? (uint)extras.MeshMaterials[fileNode.Mesh].size() : 0;
		if (fileNode.Mesh >= 0 && (size_t)fileNode.Mesh >= extras.MeshMaterials.size())
		{
			problem = toString("node %u of the file names mesh %d, which it does not have", it->second, fileNode.Mesh);
			return false;
		}
		if (node->mNumMeshes != primitives)
		{
			problem = toString("node %u of the file has %u primitives, the node assimp made of it %u meshes", it->second, primitives, node->mNumMeshes);
			return false;
		}
		for (uint k = 0; k < node->mNumMeshes; ++k)
		{
			const uint meshIndex = node->mMeshes[k];
			if (meshIndex >= scene->mNumMeshes || scene->mMeshes[meshIndex]->mMaterialIndex >= scene->mNumMaterials)
			{
				problem = toString("the scene mesh %u of node %u is out of range", meshIndex, it->second);
				return false;
			}
			const uint material = scene->mMeshes[meshIndex]->mMaterialIndex;
			const sint file = extras.MeshMaterials[fileNode.Mesh][k];
			if (file >= (sint)extras.Materials.size())
			{
				problem = toString("primitive %u of mesh %d uses material %d, which the file does not have", k, fileNode.Mesh, file);
				return false;
			}
			if (file < 0)
				continue;
			if (sceneToFile[material] >= 0 && sceneToFile[material] != file)
			{
				problem = toString("scene material %u is both material %d and material %d of the file", material, sceneToFile[material], file);
				return false;
			}
			sceneToFile[material] = file;
		}
	}
	// one scene material for one material of the file, of the same name
	std::map<sint, uint> fileToScene;
	for (uint i = 0; i < (uint)sceneToFile.size(); ++i)
	{
		if (sceneToFile[i] < 0)
			continue;
		if (fileToScene.find(sceneToFile[i]) != fileToScene.end())
		{
			problem = toString("material %d of the file is both scene material %u and %u", sceneToFile[i], fileToScene[sceneToFile[i]], i);
			return false;
		}
		fileToScene[sceneToFile[i]] = i;
		const CModelFileMaterial &m = extras.Materials[sceneToFile[i]];
		aiString name;
		const bool named = scene->mMaterials[i]->Get(AI_MATKEY_NAME, name) == aiReturn_SUCCESS;
		if (m.HasName && !m.Name.empty() && (!named || m.Name != name.C_Str()))
		{
			problem = toString("material %d of the file is named '%s', the scene material assimp made of it '%s'", sceneToFile[i], m.Name.c_str(), name.C_Str());
			return false;
		}
	}
	return true;
}

/* end of file */
