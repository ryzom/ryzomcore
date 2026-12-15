// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2015  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2016  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
// Author: Jan BOON (Kaetemi) <jan.boon@kaetemi.be>

#include <nel/misc/types_nl.h>
#include "mesh_utils.h"

#include <nel/misc/config_file.h>
#include <nel/misc/debug.h>
#include <nel/pipeline/tool_logger.h>
#include <nel/pipeline/project_config.h>
#include <nel/misc/sstring.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/common.h>
#include <nel/misc/string_common.h>

#include <algorithm>
#include <cstring>
#include <set>

#include <nel/3d/shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/texture_file.h>

#include <assimp/DefaultIOSystem.h>
#include <assimp/light.h>
#include <assimp/metadata.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <assimp/Importer.hpp>

#define NL_NODE_INTERNAL_TYPE aiNode
#define NL_SCENE_INTERNAL_TYPE aiScene
#include "scene_context.h"

#include "assimp_material.h"
#include "assimp_shape.h"
#include "assimp_skel.h"
#include "gltf_nel_scene.h"
#include "material_sidecar.h"
#include "nel_sidecar.h"

#include "../nel_gltf/gltf_json_patch.h"
#include "../nel_gltf/json_value.h"
#include "../nel_gltf/shape_export_bytes.h"

namespace {

/// The files of assimp opened through a caller's rule (IMeshUtilsFileAccess): the model file itself, and what the rule
/// allows; a file refused is not opened (Exists says it is not there, Open gives none), and is noted once with the
/// reason. Only reading: an import writes no file. Owned by the importer it is given to.
class CMeshUtilsGatedIO : public Assimp::IOSystem
{
public:
	CMeshUtilsGatedIO(const IMeshUtilsFileAccess *access, const std::string &model)
	    : m_Access(access)
	    , m_Model(model)
	{
	}

	virtual bool Exists(const char *file) const
	{
		std::string reason;
		return allowed(file, "rb", reason) && m_Default.Exists(file);
	}

	virtual char getOsSeparator() const
	{
		return m_Default.getOsSeparator();
	}

	virtual Assimp::IOStream *Open(const char *file, const char *mode)
	{
		std::string reason;
		if (!allowed(file, mode, reason))
			return NULL;
		return m_Default.Open(file, mode);
	}

	virtual void Close(Assimp::IOStream *stream)
	{
		m_Default.Close(stream);
	}

	virtual bool ComparePaths(const char *one, const char *second) const
	{
		return m_Default.ComparePaths(one, second);
	}

	/// What was refused, one line each.
	const std::vector<std::string> &refused() const { return m_Refused; }

private:
	bool allowed(const char *file, const char *mode, std::string &reason) const
	{
		const std::string path = file ? file : "";
		if (mode && (strchr(mode, 'w') || strchr(mode, 'a') || strchr(mode, '+')))
			reason = "an import writes no file";
		else if (path == m_Model)
			return true;
		else if (m_Access->allowFile(path, reason))
			return true;
		const std::string line = NLMISC::toString("'%s' names the file '%s', which is not read: %s", NLMISC::CFile::getFilename(m_Model).c_str(), path.c_str(),
		    reason.c_str());
		if (std::find(m_Refused.begin(), m_Refused.end(), line) == m_Refused.end())
			m_Refused.push_back(line);
		return false;
	}

	const IMeshUtilsFileAccess *m_Access;
	std::string m_Model;
	mutable Assimp::DefaultIOSystem m_Default;
	mutable std::vector<std::string> m_Refused;
};

} // namespace

CMeshUtilsSettings::CMeshUtilsSettings()
    : IgnoreNelExtras(false)
    , UnexportedShapes(false)
    , MaterialHook(NULL)
    , NodePropsHook(NULL)
    , ModelSidecar(true)
    , ModelExtras(true)
    , ProjectConfiguration(true)
    , FileAccess(NULL)
{
	/*ShapeDirectory = "shape";
	IGDirectory = "ig";
	SkelDirectory = "skel";*/
}

TMeshUtilsMaterialSource meshUtilsMaterialSource(bool inModelSidecar, bool inModelFile, bool inLibrary)
{
	// From the most specific place to the least: the sidecar written beside this one model on purpose,
	// the model's own data in its file, a library shared by many models, then nothing
	if (inModelSidecar)
		return MeshUtilsSourceModelSidecar;
	if (inModelFile)
		return MeshUtilsSourceModelFile;
	if (inLibrary)
		return MeshUtilsSourceLibrary;
	return MeshUtilsSourceConversion;
}

/// The shape of a node with meshes, under name. A name that cannot name its file and meshes a NeL mesh cannot hold
/// are a node issue, told in the error log: the node gives no shape, and the export refuses the model.
static void buildNodeShape(CMeshUtilsContext &context, const aiNode *node, const std::string &name, CNodeContext &nodeContext)
{
	CMeshUtilsNodeIssue issue;
	issue.Name = name;
	issue.NumMeshes = node->mNumMeshes;
	std::string why;
	if (!usableFileName(name + ".shape", why))
	{
		issue.Kind = CMeshUtilsNodeIssue::UnusableName;
		issue.Message = NLMISC::toString("The node '%s' gives no shape: its name cannot name the shape file, as %s. Rename the node in the source file.",
		    printableName(name).c_str(), why.c_str());
	}
	else if (!assimpShape(context, nodeContext, why))
	{
		issue.Kind = CMeshUtilsNodeIssue::NotBuilt;
		issue.Message = NLMISC::toString("The node '%s' gives no shape: %s.", printableName(name).c_str(), why.c_str());
	}
	else
	{
		return;
	}
	context.NodeIssues.push_back(issue);
	tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", issue.Message.c_str());
}

/// The scene root node with meshes: a file with one node at the top of its scene (a glTF of one object),
/// which assimp makes the root. Its shape is named after the node, or after the model file when the node
/// has no name (a load message says so).
static void importRootShape(CMeshUtilsContext &context, const aiNode *node)
{
	// its own name, or the stem of the model file (importScene)
	const std::string name = context.SceneRootName;
	// what the model's NeL data makes of it first: a node that writes no shape file needs no name of its own
	const CNodeProperties properties = nodePropertiesOf(context, node, name);
	if (!properties.Shape && !context.Settings.UnexportedShapes)
	{
		nldebug("Shape '%s' not built: nel_shape is false", name.c_str());
		return;
	}
	if (!properties.InstanceName.empty())
	{
		nldebug("Shape '%s' not built: it is the instance '%s' (nel_instance_name)", name.c_str(), properties.InstanceName.c_str());
		return;
	}
	if (node->mName.length == 0)
	{
		const std::string message = NLMISC::toString("The root node of the scene holds meshes (%u) and has no name: its shape is named after the model file, '%s'. "
		                                             "Name the node in the source file to give the shape another name.",
		    node->mNumMeshes, name.c_str());
		tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", message.c_str());
		context.BuildMessages.push_back(message);
	}
	TNodeContextMap::const_iterator other = context.Nodes.find(name);
	if (other != context.Nodes.end() && other->second.InternalNode)
	{
		// another node gives the shape of this name (validateInternalNodeNames kept the nodes below the root)
		CMeshUtilsNodeIssue issue;
		issue.Kind = CMeshUtilsNodeIssue::DuplicateName;
		issue.Name = name;
		issue.NumMeshes = node->mNumMeshes;
		issue.Message = NLMISC::toString("The root node of the scene has the name '%s' of another node: its meshes (%u) are not built, the other node's shape has "
		                                 "the name. Give the nodes different names in the source file.",
		    name.c_str(), node->mNumMeshes);
		context.NodeIssues.push_back(issue);
		tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", issue.Message.c_str());
		return;
	}
	nldebug("Shape '%s' found containing '%u' meshes on the root node", name.c_str(), node->mNumMeshes);
	context.RootNode.InternalNode = node;
	context.RootName = name;
	context.RootNode.NotExported = properties.Shape ? 0 : (properties.NotExported ? properties.NotExported : (uint8)CNodeProperties::FlaggedOff);
	buildNodeShape(context, node, name, context.RootNode);
}

/// A node with meshes below the root. What the model's NeL data makes of it comes first: a node that writes no shape
/// file (nel_shape false, an instance of another shape) needs no name of its own, nor one no other node has. A node
/// that writes one and has no name, or the name of an earlier node, is a node issue and gives no shape.
static void importNodeShape(CMeshUtilsContext &context, const aiNode *node)
{
	const std::string name = node->mName.C_Str();
	const CNodeProperties properties = nodePropertiesOf(context, node, name);
	if (!properties.Shape && !context.Settings.UnexportedShapes)
	{
		nldebug("Shape '%s' not built: nel_shape is false", name.c_str());
		return;
	}
	if (!properties.InstanceName.empty())
	{
		nldebug("Shape '%s' not built: it is the instance '%s' (nel_instance_name)", name.c_str(), properties.InstanceName.c_str());
		return;
	}
	if (node->mName.length == 0)
	{
		// A shape is named after its node: a node without a name gives none (validateInternalNodeNames
		// leaves it out of context.Nodes)
		CMeshUtilsNodeIssue issue;
		issue.Kind = CMeshUtilsNodeIssue::Unnamed;
		issue.NumMeshes = node->mNumMeshes;
		issue.Message = NLMISC::toString("A node without a name has %u meshes: no shape is built for it, a shape is named after its node. Name the node in the source file.", node->mNumMeshes);
		context.NodeIssues.push_back(issue);
		tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", issue.Message.c_str());
		return;
	}
	CNodeContext &nodeContext = context.Nodes[name];
	if (nodeContext.InternalNode != node)
	{
		// An earlier node has this name, or one that differs only by letter case (validateInternalNodeNames
		// reported it and kept that one): only that node is built, this one's meshes would be written to the
		// same file
		const aiNode *first = nodeContext.InternalNode;
		CMeshUtilsNodeIssue issue;
		issue.Kind = CMeshUtilsNodeIssue::DuplicateName;
		issue.Name = name;
		issue.NumMeshes = node->mNumMeshes;
		if (first && strcmp(first->mName.C_Str(), node->mName.C_Str()) != 0)
			issue.Message = NLMISC::toString("The node '%s' has a name that differs only by letter case from the earlier node '%s': the two are ambiguous, "
			                                 "and their shapes would be one file where the case of file names is not kept apart, so its %u meshes are not built. "
			                                 "Give the nodes different names in the source file.",
			    node->mName.C_Str(), first->mName.C_Str(), node->mNumMeshes);
		else
			issue.Message = NLMISC::toString("Node name '%s' appears multiple times: the %u meshes of a later node of that name are not built. Give the nodes different names in the source file.", node->mName.C_Str(), node->mNumMeshes);
		context.NodeIssues.push_back(issue);
		tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", issue.Message.c_str());
		return;
	}
	nldebug("Shape '%s' found containing '%u' meshes", name.c_str(), node->mNumMeshes);
	nodeContext.NotExported = properties.Shape ? 0 : (properties.NotExported ? properties.NotExported : (uint8)CNodeProperties::FlaggedOff);
	buildNodeShape(context, node, name, nodeContext);
}

void importShapes(CMeshUtilsContext &context, const aiNode *node)
{
	if (node == context.InternalScene->mRootNode)
	{
		if (node->mNumMeshes)
			importRootShape(context, node);
	}
	else if (node->mNumMeshes)
	{
		importNodeShape(context, node);
	}

	for (unsigned int i = 0; i < node->mNumChildren; ++i)
		importShapes(context, node->mChildren[i]);
}

void validateInternalNodeNames(CMeshUtilsContext &context, const aiNode *node)
{
	if (!node->mParent || node == context.InternalScene->mRootNode)
	{
		// do nothing
	}
	else if (node->mName.length == 0)
	{
		tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(), 
			"Node has no name");
	}
	else
	{
		CNodeContext &nodeContext = context.Nodes[node->mName.C_Str()];

		if (nodeContext.InternalNode && nodeContext.InternalNode != node)
		{
			if (strcmp(nodeContext.InternalNode->mName.C_Str(), node->mName.C_Str()) != 0)
				tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "The node names '%s' and '%s' differ only by letter case",
				    nodeContext.InternalNode->mName.C_Str(), node->mName.C_Str());
			else
				tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "Node name '%s' appears multiple times", node->mName.C_Str());
		}
		else
		{
			nodeContext.InternalNode = node;
		}
	}

	for (unsigned int i = 0; i < node->mNumChildren; ++i)
		validateInternalNodeNames(context, node->mChildren[i]);
}

void flagAssimpBones(CMeshUtilsContext &context)
{
	// Find out which nodes are bones by checking the mesh meta info
	const aiScene *scene = context.InternalScene;
	for (unsigned int i = 0; i < scene->mNumMeshes; ++i)
	{
		// nldebug("FOUND MESH '%s'\n", scene->mMeshes[i]->mName.C_Str());
		const aiMesh *mesh = scene->mMeshes[i];
		for (unsigned int j = 0; j < mesh->mNumBones; ++j)
		{
			// the scene root is a node as the others: a bone too when a mesh is skinned to it
			if (scene->mRootNode->mName.length && mesh->mBones[j]->mName == scene->mRootNode->mName)
			{
				context.RootNode.IsBone = true;
				continue;
			}
			CNodeContext &nodeContext = context.Nodes[mesh->mBones[j]->mName.C_Str()];
			if (!nodeContext.InternalNode)
			{
				tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), 
					"Bone '%s' has no associated node", mesh->mBones[j]->mName.C_Str());
			}
			else
			{
				// Flag as bone
				nodeContext.IsBone = true;

				// Flag all parents as bones
				/*const aiNode *parent = nodeContext.InternalNode;
				while (parent = parent->mParent) if (parent->mName.length)
				{
					context.Nodes[parent->mName.C_Str()].IsBone = true;
				}*/
			}
		}
	}

	// Find out which nodes are bones by checking the animation info
	// TODO
}

void flagLocalParentBones(CMeshUtilsContext &context, CNodeContext &nodeContext)
{
	const aiNode *node = nodeContext.InternalNode;
}

void flagAllParentBones(CMeshUtilsContext &context, CNodeContext &nodeContext, bool autoStop = false)
{
	const aiNode *parent = nodeContext.InternalNode;
	while (parent = parent->mParent) if (parent->mName.length && parent != context.InternalScene->mRootNode)
	{
		CNodeContext &ctx = context.Nodes[parent->mName.C_Str()];
		if (autoStop && ctx.IsBone)
			break;
		ctx.IsBone = true;
	}
}

void flagExpandedBones(CMeshUtilsContext &context)
{
	// The skeleton reaches from the bones the meshes use up to a direct child of the scene root
	for (TNodeContextMap::iterator it(context.Nodes.begin()), end(context.Nodes.end()); it != end; ++it)
	{
		CNodeContext &nodeContext = it->second;
		if (nodeContext.IsBone)
			flagAllParentBones(context, nodeContext, true);
	}
}

bool writeShapeFile(CMeshUtilsContext &context, const std::string &what, const std::string &path, NL3D::IShape *shape, std::string &error)
{
	// through a temporary file beside it (NLGLTF::openOutputFile): a failure leaves the file as it was
	NLMISC::COFile f;
	std::string reason;
	bool written = false;
	if (NLGLTF::openOutputFile(f, path, &reason))
	{
		bool serialised = false;
		try
		{
			NL3D::CShapeStream shapeStream(shape);
			shapeStream.serial(f);
			serialised = true;
		}
		catch (const std::exception &e)
		{
			// the destructor of f gives the temporary file up
			reason = NLMISC::toString("it cannot be serialised (%s): '%s' is as it was", e.what(), path.c_str());
		}
		written = serialised && NLGLTF::closeOutputFile(f, path, &reason);
	}
	if (written)
		return true;
	error = NLMISC::toString("%s of '%s' is not written: %s", what.c_str(), context.Settings.SourceFilePath.c_str(), reason.c_str());
	tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", error.c_str());
	return false;
}

static bool exportShape(CMeshUtilsContext &context, const std::string &name, CNodeContext &nodeContext, std::vector<std::string> &errors);

/// Every built shape, the ones after a failure too; false with each failure in errors
bool exportShapes(CMeshUtilsContext &context, std::vector<std::string> &errors)
{
	bool ok = true;
	for (TNodeContextMap::iterator it(context.Nodes.begin()), end(context.Nodes.end()); it != end; ++it)
		ok = exportShape(context, it->first, it->second, errors) && ok;
	if (context.RootNode.Shape)
		ok = exportShape(context, context.RootName, context.RootNode, errors) && ok;
	return ok;
}

static bool exportShape(CMeshUtilsContext &context, const std::string &name, CNodeContext &nodeContext, std::vector<std::string> &errors)
{
	if (!nodeContext.Shape)
		return true;
	std::string shapePath = NLMISC::CPath::standardizePath(context.Settings.DestinationDirectoryPath, true) + name + ".shape";
	std::string error;
	if (!writeShapeFile(context, NLMISC::toString("The shape '%s'", name.c_str()), shapePath, nodeContext.Shape, error))
	{
		errors.push_back(error);
		return false;
	}
	context.ToolLogger.writeDepend(NLPIPELINE::BUILD, shapePath.c_str(), "*");
	if (NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(nodeContext.Shape.getPtr()))
	{
		for (uint mi = 0; mi < mesh->getNbMaterial(); ++mi)
		{
			NL3D::CMaterial &mat = mesh->getMaterial(mi);
			for (uint ti = 0; ti < NL3D::IDRV_MAT_MAXTEXTURES; ++ti)
			{
				if (NL3D::ITexture *itex = mat.getTexture(ti))
				{
					if (NL3D::CTextureFile *tex = dynamic_cast<NL3D::CTextureFile *>(itex))
					{
						std::string fileName = tex->getFileName();
						std::string knownPath = NLMISC::CPath::lookup(fileName, false, false, false);
						if (!knownPath.empty())
						{
							context.ToolLogger.writeDepend(NLPIPELINE::RUNTIME, shapePath.c_str(), knownPath.c_str());
						}
						else
						{
							// TODO: Warn when the materials are bound, so that it is shown before export
							tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(),
							    "Texture '%s' referenced in material but not found in the database search paths", fileName.c_str());
						}
					}
				}
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// The scene a caller keeps: the importer owns the assimp scene, the context refers to the copy of
// the settings

struct CMeshUtilsScene::CImpl
{
	CMeshUtilsSettings Settings;
	CMeshUtilsContext Context;
	Assimp::Importer Importer;
	bool Imported;
	bool Built;
	std::string Error;
	std::vector<std::string> Messages;
	std::vector<CMeshUtilsShape> Shapes;
	std::vector<CMeshUtilsLight> Lights;
	std::vector<CMeshUtilsNode> Nodes;
	std::map<const aiNode *, uint> NodeIndex; ///< the assimp node of each of Nodes

	CImpl()
	    : Context(Settings)
	    , Imported(false)
	    , Built(false)
	{
	}
};

CMeshUtilsScene::CMeshUtilsScene()
    : m_Impl(new CImpl())
{
}

CMeshUtilsScene::~CMeshUtilsScene()
{
	delete m_Impl;
}

bool CMeshUtilsScene::imported() const
{
	return m_Impl->Imported;
}

bool CMeshUtilsScene::built() const
{
	return m_Impl->Built;
}

const CMeshUtilsSettings &CMeshUtilsScene::settings() const
{
	return m_Impl->Settings;
}

const std::string &CMeshUtilsScene::error() const
{
	return m_Impl->Error;
}

const std::vector<std::string> &CMeshUtilsScene::messages() const
{
	return m_Impl->Messages;
}

const std::string &CMeshUtilsScene::modelFileUnpaired() const
{
	return m_Impl->Context.ModelFileUnpaired;
}

const std::vector<CMeshUtilsLight> &CMeshUtilsScene::lights() const
{
	return m_Impl->Lights;
}

const std::vector<CMeshUtilsNode> &CMeshUtilsScene::nodes() const
{
	return m_Impl->Nodes;
}

uint CMeshUtilsScene::numImportedMaterials() const
{
	const aiScene *scene = m_Impl->Context.InternalScene;
	return scene ? scene->mNumMaterials : 0;
}

const std::vector<sint> &CMeshUtilsScene::fileMaterialIndices() const
{
	return m_Impl->Context.ModelFileMaterialIndex;
}

void CMeshUtilsScene::setMeshMaterials(const std::vector<sint> &meshMaterials)
{
	m_Impl->Settings.MeshMaterials = meshMaterials;
}

static NLMISC::CMatrix convMatrix(const aiMatrix4x4 &m);

/// The nodes of the scene as data, in pre-order (CMeshUtilsNode); parent is the index of the parent in nodes, -1
static bool collectNodes(const CMeshUtilsContext &context, const aiNode *node, sint parent, std::vector<CMeshUtilsNode> &nodes,
    std::map<const aiNode *, uint> &index, std::string &error)
{
	const aiScene *scene = context.InternalScene;
	const bool root = node == scene->mRootNode;
	sint self = parent;
	if (!root || node->mNumMeshes)
	{
		CMeshUtilsNode n;
		n.Name = node->mName.C_Str();
		if (root && n.Name.empty())
			n.Name = NLMISC::CFile::getFilenameWithoutExtension(context.Settings.SourceFilePath);
		n.Parent = parent;
		for (uint m = 0; m < node->mNumMeshes; ++m)
		{
			if (node->mMeshes[m] >= scene->mNumMeshes)
			{
				error = NLMISC::toString("The node '%s' of the import of '%s' names mesh %u, and the scene has %u meshes", n.Name.c_str(),
				    context.Settings.SourceFilePath.c_str(), node->mMeshes[m], scene->mNumMeshes);
				return false;
			}
			n.Meshes.push_back(node->mMeshes[m]);
			n.MeshMaterials.push_back(scene->mMeshes[node->mMeshes[m]]->mMaterialIndex);
		}
		for (uint l = 0; l < scene->mNumLights && node->mName.length; ++l)
			n.Light = n.Light || scene->mLights[l]->mName == node->mName;
		for (uint c = 0; c < scene->mNumCameras && node->mName.length; ++c)
			n.Camera = n.Camera || scene->mCameras[c]->mName == node->mName;
		TNodeContextMap::const_iterator nc = context.Nodes.find(node->mName.C_Str());
		n.Bone = root ? context.RootNode.IsBone : nc != context.Nodes.end() && nc->second.InternalNode == node && nc->second.IsBone;
		{
			const CNodeProperties properties = nodePropertiesOf(context, node, n.Name);
			if (node->mNumMeshes)
				n.NotExported = properties.Shape ? 0 : (properties.NotExported ? properties.NotExported : (uint8)CNodeProperties::FlaggedOff);
			n.ObjectKind = properties.ObjectKind;
			n.ObjectClassName = properties.ObjectClassName;
			n.XRef = properties.XRef;
			n.Hidden = properties.Hidden;
			n.ParticleFile = properties.ParticleFile;
			n.SceneName = properties.SceneName;
		}
		{
			aiMatrix4x4 world = node->mTransformation;
			for (const aiNode *up = node->mParent; up; up = up->mParent)
				world = up->mTransformation * world;
			n.WorldMatrix = convMatrix(world);
		}
		std::map<const void *, uint>::const_iterator fileNode = context.ModelFileNodeIndex.find(node);
		if (fileNode != context.ModelFileNodeIndex.end())
		{
			n.FileNode = (sint)fileNode->second;
			if (fileNode->second < context.ModelExtras.Nodes.size())
				n.FileMesh = context.ModelExtras.Nodes[fileNode->second].Mesh;
		}
		self = (sint)nodes.size();
		if (parent >= 0)
			nodes[parent].Children.push_back((uint)self);
		index[node] = (uint)self;
		nodes.push_back(n);
	}
	for (uint i = 0; i < node->mNumChildren; ++i)
		if (!collectNodes(context, node->mChildren[i], self, nodes, index, error))
			return false;
	return true;
}

const std::vector<CMeshUtilsMaterial> &CMeshUtilsScene::materials() const
{
	return m_Impl->Context.MaterialInfo;
}

const std::vector<CMeshUtilsShape> &CMeshUtilsScene::shapes() const
{
	return m_Impl->Shapes;
}

const std::vector<CMeshUtilsNodeIssue> &CMeshUtilsScene::nodeIssues() const
{
	return m_Impl->Context.NodeIssues;
}

const NLMISC::CSmartPtr<NL3D::IShape> &CMeshUtilsScene::skeleton() const
{
	return m_Impl->Context.Skeleton;
}

const std::string &CMeshUtilsScene::skeletonFileName() const
{
	return m_Impl->Context.SkeletonFileName;
}

static NLMISC::CMatrix convMatrix(const aiMatrix4x4 &m)
{
	// aiMatrix4x4 is row major with the translation in the fourth column; CMatrix takes column major
	float cm[16] = {
		m.a1, m.b1, m.c1, m.d1,
		m.a2, m.b2, m.c2, m.d2,
		m.a3, m.b3, m.c3, m.d3,
		m.a4, m.b4, m.c4, m.d4
	};
	NLMISC::CMatrix res;
	res.set(cm);
	return res;
}

CMeshUtilsLight::CMeshUtilsLight()
    : Type(TypeUndefined)
    , AssimpType(0)
    , HasNode(false)
    , Position(NLMISC::CVector::Null)
    , Direction(0.f, 0.f, -1.f)
    , AttenuationConstant(1.f)
    , AttenuationLinear(0.f)
    , AttenuationQuadratic(0.f)
    , AngleInnerCone(0.f)
    , AngleOuterCone(0.f)
    , SizeX(0.f)
    , SizeY(0.f)
    , HasRange(false)
    , Range(0.f)
{
	for (uint i = 0; i < 3; ++i)
		Diffuse[i] = Specular[i] = Ambient[i] = 0.f;
}

/// The lights of an assimp scene, placed by the transforms of their nodes (the node's own times those of
/// its parents up to the root, as the shapes are)
static void collectLights(const aiScene *scene, std::vector<CMeshUtilsLight> &lights)
{
	lights.clear();
	for (uint i = 0; scene && i < scene->mNumLights; ++i)
	{
		const aiLight *source = scene->mLights[i];
		CMeshUtilsLight light;
		light.Name = source->mName.C_Str();
		light.AssimpType = (sint)source->mType;
		switch (source->mType)
		{
		case aiLightSource_DIRECTIONAL: light.Type = CMeshUtilsLight::TypeDirectional; break;
		case aiLightSource_POINT: light.Type = CMeshUtilsLight::TypePoint; break;
		case aiLightSource_SPOT: light.Type = CMeshUtilsLight::TypeSpot; break;
		case aiLightSource_AMBIENT: light.Type = CMeshUtilsLight::TypeAmbient; break;
		case aiLightSource_AREA: light.Type = CMeshUtilsLight::TypeArea; break;
		default: light.Type = CMeshUtilsLight::TypeUndefined; break;
		}
		const aiNode *node = source->mName.length && scene->mRootNode ? scene->mRootNode->FindNode(source->mName) : NULL;
		light.NodeWorld.identity();
		if (node)
		{
			light.HasNode = true;
			aiMatrix4x4 world = node->mTransformation;
			for (const aiNode *parent = node->mParent; parent; parent = parent->mParent)
				world = parent->mTransformation * world;
			light.NodeWorld = convMatrix(world);
			// glTF punctual lights: their range
			if (node->mMetaData)
			{
				float single = 0.f;
				double twice = 0.0;
				if (node->mMetaData->Get("PBR_LightRange", single))
				{
					light.HasRange = true;
					light.Range = single;
				}
				else if (node->mMetaData->Get("PBR_LightRange", twice))
				{
					light.HasRange = true;
					light.Range = (float)twice;
				}
			}
		}
		light.Position = NLMISC::CVector(source->mPosition.x, source->mPosition.y, source->mPosition.z);
		light.Direction = NLMISC::CVector(source->mDirection.x, source->mDirection.y, source->mDirection.z);
		light.AttenuationConstant = source->mAttenuationConstant;
		light.AttenuationLinear = source->mAttenuationLinear;
		light.AttenuationQuadratic = source->mAttenuationQuadratic;
		const aiColor3D *colours[3] = { &source->mColorDiffuse, &source->mColorSpecular, &source->mColorAmbient };
		float *targets[3] = { light.Diffuse, light.Specular, light.Ambient };
		for (uint c = 0; c < 3; ++c)
		{
			targets[c][0] = colours[c]->r;
			targets[c][1] = colours[c]->g;
			targets[c][2] = colours[c]->b;
		}
		light.AngleInnerCone = source->mAngleInnerCone;
		light.AngleOuterCone = source->mAngleOuterCone;
		light.SizeX = source->mSize.x;
		light.SizeY = source->mSize.y;
		lights.push_back(light);
	}
}

/// A glTF assimp may read: one that nests no deeper than MeshUtilsMaxGltfNesting (its reader of extras takes a
/// time that doubles with each level). Other formats are not looked at. False with the reason in error.
static bool gltfAssimpCanRead(const std::string &path, std::string &error)
{
	if (!isGltfModelFile(path))
		return true;
	std::string bytes;
	{
		NLMISC::CIFile f;
		if (!f.open(path))
		{
			error = NLMISC::toString("'%s' cannot be opened for reading", path.c_str());
			return false;
		}
		bytes.resize(f.getFileSize());
		if (!bytes.empty())
			f.serialBuffer((uint8 *)&bytes[0], (uint)bytes.size());
	}
	std::string json, why;
	if (!NLGLTF::gltfJsonText(bytes, json, why))
	{
		error = NLMISC::toString("the JSON text of the glTF '%s' cannot be found, so its nesting cannot be counted: %s", path.c_str(), why.c_str());
		return false;
	}
	size_t at = 0;
	const uint depth = NLGLTF::jsonNestingDepth(json, &at);
	if (depth > (uint)MeshUtilsMaxGltfNesting)
	{
		error = NLMISC::toString("the glTF '%s' nests %u arrays and objects deep (at %s), more than the %u the import takes: the importer's reader of glTF "
		                         "extras takes a time that doubles with each level, so it is not read; flatten the extras of the file",
		    path.c_str(), depth, NLGLTF::jsonPlaceOf(json.data(), json.data() + at).c_str(), (uint)MeshUtilsMaxGltfNesting);
		return false;
	}
	return true;
}

bool readSceneLights(const std::string &path, std::vector<CMeshUtilsLight> &lights, std::string &error)
{
	std::vector<std::string> refused;
	return readSceneLights(path, NULL, lights, refused, error);
}

bool readSceneLights(const std::string &path, const IMeshUtilsFileAccess *access, std::vector<CMeshUtilsLight> &lights, std::vector<std::string> &refused,
    std::string &error)
{
	lights.clear();
	refused.clear();
	if (!gltfAssimpCanRead(path, error))
		return false;
	Assimp::Importer importer;
	CMeshUtilsGatedIO *gate = access ? new CMeshUtilsGatedIO(access, path) : NULL;
	if (gate)
		importer.SetIOHandler(gate); // the importer owns it
	// the lights need no processing of the meshes
	const aiScene *scene = importer.ReadFile(path, 0);
	if (gate)
		refused = gate->refused();
	if (!scene)
	{
		const char *reason = importer.GetErrorString();
		error = reason && reason[0] ? reason : "it gives no reason";
		return false;
	}
	collectLights(scene, lights);
	return true;
}

/// Applies the database configuration found from the source file (CMeshUtilsSettings::ProjectConfiguration).
/// What it cannot use, and a configuration its reader refuses, is told; the import goes on without it.
static void applyProjectConfiguration(CMeshUtilsContext &context, std::vector<std::string> &messages)
{
	try
	{
		if (!NLPIPELINE::CProjectConfig::init(context.Settings.SourceFilePath,
		        NLPIPELINE::CProjectConfig::DatabaseTextureSearchPaths,
		        true))
		{
			tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "Unable to find database.cfg in input path or any of its parents.");
			// return EXIT_FAILURE; We can continue but the output will not be guaranteed...
		}
		std::vector<std::string> problems;
		NLPIPELINE::CProjectConfig::getProblems(problems);
		for (uint i = 0; i < problems.size(); ++i)
		{
			tlwarning(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", problems[i].c_str());
			messages.push_back(problems[i]);
		}
	}
	catch (const NLMISC::EConfigFile &e)
	{
		NLPIPELINE::CProjectConfig::release();
		std::string message = NLMISC::toString("The project configuration cannot be read (%s): the textures are looked up without "
		                                       "its texture folders; repair the file",
		    e.what());
		tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "%s", message.c_str());
		messages.push_back(message);
	}
}

bool importScene(CMeshUtilsScene &meshUtilsScene, const CMeshUtilsSettings &settings)
{
	CMeshUtilsScene::CImpl &impl = *meshUtilsScene.impl();
	if (impl.Imported)
	{
		impl.Error = "The scene is imported already; import into a new CMeshUtilsScene";
		return false;
	}
	impl.Settings = settings;
	CMeshUtilsContext &context = impl.Context;

	if (!settings.DestinationDirectoryPath.empty())
		NLMISC::CFile::createDirectoryTree(settings.DestinationDirectoryPath);

	if (!settings.ToolDependLog.empty())
		context.ToolLogger.initDepend(settings.ToolDependLog);
	if (!settings.ToolErrorLog.empty())
		context.ToolLogger.initError(settings.ToolErrorLog);
	context.ToolLogger.writeDepend(NLPIPELINE::BUILD, "*", NLMISC::CPath::standardizePath(context.Settings.SourceFilePath, false).c_str()); // Base input file

	// The project configuration: applied here (process-wide), or read by the caller, who tells what it
	// cannot use
	if (settings.ProjectConfiguration)
		applyProjectConfiguration(context, impl.Messages);
	else
		impl.Messages.insert(impl.Messages.end(), settings.ConfigurationMessages.begin(), settings.ConfigurationMessages.end());

	// a glTF nested deep would hold the importer for hours
	if (!gltfAssimpCanRead(settings.SourceFilePath, impl.Error))
	{
		tlerror(context.ToolLogger, settings.SourceFilePath.c_str(), "%s", impl.Error.c_str());
		return false;
	}

	Assimp::Importer &importer = impl.Importer;
	// the other files the model names, through the caller's rule (the importer owns the gate)
	CMeshUtilsGatedIO *gate = settings.FileAccess ? new CMeshUtilsGatedIO(settings.FileAccess, settings.SourceFilePath) : NULL;
	if (gate)
		importer.SetIOHandler(gate);
	const aiScene *scene = importer.ReadFile(settings.SourceFilePath, 0
		| aiProcess_Triangulate
		| aiProcess_ValidateDataStructure
		| aiProcess_GenNormals // Or GenSmoothNormals? TODO: Validate smoothness between material boundaries!
		); // aiProcess_SplitLargeMeshes | aiProcess_LimitBoneWeights
	if (gate)
		impl.Messages.insert(impl.Messages.end(), gate->refused().begin(), gate->refused().end());
	if (!scene)
	{
		const char *errs = importer.GetErrorString();
		if (errs) tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "Assimp failed to load the scene: '%s'", errs);
		else tlerror(context.ToolLogger, context.Settings.SourceFilePath.c_str(), "Unable to load scene");
		impl.Error = NLMISC::toString("Assimp cannot read '%s': %s", settings.SourceFilePath.c_str(), errs ? errs : "no reason given");
		// a file of the model the rule refused may be why
		if (gate && !gate->refused().empty())
			impl.Error += ". " + gate->refused().front();
		return false;
	}
	// aiProcess_Triangulate
	// aiProcess_ValidateDataStructure: TODO: Catch Assimp error output stream
	// aiProcess_RemoveRedundantMaterials: Not used because a materials sidecar binds NeL materials by name
	// aiProcess_ImproveCacheLocality: TODO: Verify this does not modify vertex indices
	//scene->mRootNode->mMetaData

	context.InternalScene = scene;
	// the scene root is a node as the others for the rules of nodes, under its name, or the file's stem
	// when it has none and holds meshes (importRootShape names its shape so)
	context.SceneRootNode = scene->mRootNode;
	context.SceneRootName = scene->mRootNode->mName.C_Str();
	if (context.SceneRootName.empty() && scene->mRootNode->mNumMeshes)
		context.SceneRootName = NLMISC::CFile::getFilenameWithoutExtension(settings.SourceFilePath);
	collectLights(scene, impl.Lights);

	validateInternalNodeNames(context, context.InternalScene->mRootNode);

	// Materials libraries (name-bound exact NeL materials for artist-provided model files)
	if (!settings.MaterialSidecarPaths.empty()
	    && !loadMaterialSidecars(settings.MaterialSidecarPaths, context.LibraryMaterials,
	        context.ToolLogger, settings.SourceFilePath))
	{
		impl.Error = NLMISC::toString("A materials sidecar of '%s' cannot be loaded (the log says which and why)", settings.SourceFilePath.c_str());
		return false;
	}

	// The model's own NeL sidecar: its materials, which win over those of the libraries and of the model
	// file (meshUtilsMaterialSource), its node properties. The pipeline learns that the model depends on
	// it from the depend log.
	if (settings.ModelSidecar)
	{
		const std::string own = NLGLTF::nelSidecarPathOf(settings.SourceFilePath);
		if (NLMISC::CFile::fileExists(own))
		{
			context.ToolLogger.writeDepend(NLPIPELINE::BUILD, "*", NLMISC::CPath::standardizePath(own, false).c_str()); // Sidecar input file
			// What the node part tells is a message of the import (a caller with a material hook reports
			// the materials itself); a failure says its reason
			NLGLTF::CJsonValue json;
			std::vector<std::string> told, materialTold;
			bool usable = readSidecarJson(own, json, context.ToolLogger, settings.SourceFilePath, &told);
			if (usable && !addSidecarMaterials(json, own, context.SidecarMaterials, context.ToolLogger, settings.SourceFilePath, false, &materialTold))
			{
				usable = false;
				if (!materialTold.empty())
					told.push_back(materialTold.back());
			}
			if (usable)
				usable = readNodeSidecar(json, own, context.NodeProperties, context.ToolLogger, settings.SourceFilePath, &told);
			impl.Messages.insert(impl.Messages.end(), told.begin(), told.end());
			if (!usable)
			{
				impl.Error = NLMISC::toString("The NeL sidecar of '%s' cannot be used: %s", settings.SourceFilePath.c_str(),
				    told.empty() ? "no reason given" : told.back().c_str());
				return false;
			}
			// over-coverage is fine (a sidecar may serve versions of a model), and said
			std::set<std::string> sceneNodes;
			for (TNodeContextMap::const_iterator it = context.Nodes.begin(); it != context.Nodes.end(); ++it)
				if (it->second.InternalNode)
					sceneNodes.insert(it->second.InternalNode->mName.C_Str());
			if (!context.SceneRootName.empty())
				sceneNodes.insert(context.SceneRootName);
			for (TNodePropertiesMap::const_iterator it = context.NodeProperties.begin(); it != context.NodeProperties.end(); ++it)
			{
				if (sceneNodes.find(it->first) != sceneNodes.end())
					continue;
				// a node of the model whose name differs only by letter case: said, as names bind exactly as written
				std::string variant;
				TNodeContextMap::const_iterator other = context.Nodes.find(it->first);
				if (other != context.Nodes.end() && other->second.InternalNode)
					variant = other->second.InternalNode->mName.C_Str();
				else if (NLMISC::toLowerAscii(context.SceneRootName) == NLMISC::toLowerAscii(it->first))
					variant = context.SceneRootName;
				if (!variant.empty())
					tellSidecarProblem(context.ToolLogger, settings.SourceFilePath, false,
					    NLMISC::toString("The sidecar '%s' has the node '%s', which the model has not; the model has '%s': names bind exactly as written, so it is "
					                     "not used; write the name with the same letter case in both",
					        own.c_str(), it->first.c_str(), variant.c_str()),
					    &impl.Messages);
				else
					tellSidecarProblem(context.ToolLogger, settings.SourceFilePath, false,
					    NLMISC::toString("The sidecar '%s' has the node '%s', which the model has not: it is not used", own.c_str(), it->first.c_str()),
					    &impl.Messages);
			}
		}
	}

	// The NeL data of a glTF model itself: its materials and nodes, bound by their place in the file.
	// --no-nel-extras reads none of it (the validation route of artist files without our data)
	if (settings.ModelExtras && !settings.IgnoreNelExtras && isGltfModelFile(settings.SourceFilePath))
	{
		if (!readModelExtras(settings.SourceFilePath, context.ModelExtras, context.ToolLogger, settings.SourceFilePath, &impl.Messages))
		{
			impl.Error = NLMISC::toString("The NeL data in '%s' cannot be used: %s", settings.SourceFilePath.c_str(),
			    impl.Messages.empty() ? "no reason given" : impl.Messages.back().c_str());
			return false;
		}
		// the nodes pair along the tree, the materials through the primitives of the paired nodes; a file
		// without NeL data keeps the reason for a caller that would write some
		std::string problem;
		if (!pairModelFileNodes(context.ModelExtras, scene, context.ModelFileNodeIndex, problem)
		    || !mapModelFileMaterials(context.ModelExtras, scene, context.ModelFileNodeIndex, context.ModelFileMaterialIndex, problem))
		{
			context.ModelFileNodeIndex.clear();
			context.ModelFileMaterialIndex.clear();
			if (context.ModelExtras.hasMaterials() || context.ModelExtras.hasNodes())
			{
				impl.Error = NLMISC::toString("The NeL data in '%s' cannot be bound to the scene assimp reads: %s", settings.SourceFilePath.c_str(), problem.c_str());
				tlerror(context.ToolLogger, settings.SourceFilePath.c_str(), "%s", impl.Error.c_str());
				return false;
			}
			context.ModelFileUnpaired = problem;
		}
	}

	// One skeleton root, whatever gives it, the scene root included
	{
		std::vector<const aiNode *> candidates(1, scene->mRootNode);
		for (TNodeContextMap::const_iterator it = context.Nodes.begin(); it != context.Nodes.end(); ++it)
			if (it->second.InternalNode)
				candidates.push_back(it->second.InternalNode);
		std::string first, firstWhere;
		bool found = false;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const aiNode *node = candidates[i];
			if (!nodePropertiesOf(context, node, node->mName.C_Str()).SkeletonRoot)
				continue;
			const std::string name = nodeRuleName(context, node, node->mName.C_Str());
			const CNodeProperties *sidecar = name.empty() ? NULL : findNodeProperties(context.NodeProperties, name);
			const std::string where = sidecar && sidecar->HasSkeletonRoot ? "the sidecar" : "the model file";
			const std::string shown = name.empty() ? std::string("the root node of the scene, without a name,") : "'" + name + "'";
			if (!found)
			{
				found = true;
				first = shown;
				firstWhere = where;
				continue;
			}
			impl.Error = NLMISC::toString("%s (by %s) and %s (by %s) are both the skeleton root of '%s': keep Skeleton root (skeleton.root in nel_props, "
			                              "or the older nel_skeleton_root) on one of them",
			    first.c_str(), firstWhere.c_str(), shown.c_str(), where.c_str(), settings.SourceFilePath.c_str());
			tlerror(context.ToolLogger, settings.SourceFilePath.c_str(), "%s", impl.Error.c_str());
			return false;
		}
	}

	// -- SKEL FLAG --
	flagAssimpBones(context);
	flagExpandedBones(context);
	// -- SKEL FLAG --

	// the tree, for a caller that shows it
	impl.Nodes.clear();
	impl.NodeIndex.clear();
	if (!collectNodes(context, scene->mRootNode, -1, impl.Nodes, impl.NodeIndex, impl.Error))
	{
		tlerror(context.ToolLogger, settings.SourceFilePath.c_str(), "%s", impl.Error.c_str());
		return false;
	}

	impl.Imported = true;
	return true;
}

/// The caller's view of a built shape (nothing for a node without one).
static void addBuiltShape(CMeshUtilsScene::CImpl &impl, const std::string &name, CNodeContext &nodeContext)
{
	if (!nodeContext.Shape)
		return;
	CMeshUtilsContext &context = impl.Context;
	impl.Shapes.push_back(CMeshUtilsShape());
	CMeshUtilsShape &shape = impl.Shapes.back();
	shape.Name = name;
	shape.Shape = nodeContext.Shape;
	shape.NotExported = nodeContext.NotExported;
	std::map<const aiNode *, uint>::const_iterator node = impl.NodeIndex.find(nodeContext.InternalNode);
	if (node != impl.NodeIndex.end())
		shape.Node = (sint)node->second;
	shape.LocalMatrix = convMatrix(nodeContext.InternalNode->mTransformation);
	aiMatrix4x4 world = nodeContext.InternalNode->mTransformation;
	for (const aiNode *parent = nodeContext.InternalNode->mParent; parent; parent = parent->mParent)
		world = parent->mTransformation * world;
	shape.WorldMatrix = convMatrix(world);
	for (uint si = 0; si < nodeContext.SlotMaterials.size(); ++si)
	{
		CMeshUtilsShapeSlot slot;
		slot.MaterialIndex = nodeContext.SlotMaterials[si];
		if (slot.MaterialIndex < context.MaterialInfo.size())
		{
			CMeshUtilsMaterial &info = context.MaterialInfo[slot.MaterialIndex];
			slot.MaterialName = info.Name;
			slot.Binding = info.Binding;
			info.Used = true;
		}
		shape.Slots.push_back(slot);
	}
}

bool buildScene(CMeshUtilsScene &meshUtilsScene)
{
	CMeshUtilsScene::CImpl &impl = *meshUtilsScene.impl();
	if (!impl.Imported || impl.Built)
	{
		impl.Error = impl.Built ? "The scene is built already" : "The scene is not imported";
		return false;
	}
	CMeshUtilsContext &context = impl.Context;

	// The materials a caller gives the meshes name meshes and materials of this import
	const std::vector<sint> &overrides = impl.Settings.MeshMaterials;
	for (uint m = 0; m < overrides.size(); ++m)
	{
		if (overrides[m] < 0)
			continue;
		if (m >= context.InternalScene->mNumMeshes || (uint)overrides[m] >= context.InternalScene->mNumMaterials)
		{
			impl.Error = NLMISC::toString("Mesh %u of the import of '%s' is to take material %d, and the import has %u meshes and %u materials", m,
			    impl.Settings.SourceFilePath.c_str(), overrides[m], context.InternalScene->mNumMeshes, context.InternalScene->mNumMaterials);
			return false;
		}
	}

	// First import materials
	context.BuildMessages.clear();
	assimpMaterials(context);

	// Import shapes
	importShapes(context, context.InternalScene->mRootNode);
	impl.Messages.insert(impl.Messages.end(), context.BuildMessages.begin(), context.BuildMessages.end());

	// Build skeletons
	buildSkels(context);

	// The caller's view of the built shapes, in the order exportShapes writes them
	impl.Shapes.clear();
	for (TNodeContextMap::iterator it(context.Nodes.begin()), end(context.Nodes.end()); it != end; ++it)
		addBuiltShape(impl, it->first, it->second);
	addBuiltShape(impl, context.RootName, context.RootNode);

	impl.Built = true;
	return true;
}

bool exportSceneFiles(CMeshUtilsScene &meshUtilsScene)
{
	CMeshUtilsScene::CImpl &impl = *meshUtilsScene.impl();
	if (!impl.Built)
	{
		impl.Error = "The scene is not built";
		return false;
	}
	CMeshUtilsContext &context = impl.Context;

	// A scene built with the shapes of the nodes the export does not write is for a view
	if (impl.Settings.UnexportedShapes)
	{
		impl.Error = "The scene was built with the shapes of the nodes that are not exported (for a view): it is not exported";
		return false;
	}

	// A node that gives no shape fails the export, before anything is written: nothing is skipped silently
	if (!context.NodeIssues.empty())
	{
		std::string issues;
		for (size_t i = 0; i < context.NodeIssues.size(); ++i)
			issues += (i ? " " : "") + context.NodeIssues[i].Message;
		impl.Error = NLMISC::toString("'%s' is not exported, nothing of it is written: %u of its nodes with meshes give no shape. %s",
		    impl.Settings.SourceFilePath.c_str(), (uint)context.NodeIssues.size(), issues.c_str());
		tlerror(context.ToolLogger, impl.Settings.SourceFilePath.c_str(), "%s", impl.Error.c_str());
		return false;
	}

	// Every file, those after one that fails too; each failure is told
	std::vector<std::string> errors;
	exportShapes(context, errors);
	std::string skeletonError;
	if (!writeSkels(context, skeletonError))
		errors.push_back(skeletonError);
	if (!errors.empty())
	{
		impl.Error = errors[0];
		for (size_t i = 1; i < errors.size(); ++i)
			impl.Error += "; " + errors[i];
		return false;
	}
	return true;
}

int exportScene(const CMeshUtilsSettings &settings)
{
	// nel-extras glTF (max2gltf output, or a .glb it was packed into): exact-tier import through the glTF JSON
	// directly, no assimp — see gltf_nel_scene.h. A file with the mark takes it whatever else is wrong with it (the
	// reason is told here); one whose JSON cannot be read goes on to the assimp route, which refuses it in its words.
	// --no-nel-extras forces the generic assimp route. The exact route reads the files the glTF names as they are:
	// settings.FileAccess is a rule of the assimp import only.
	if (!settings.IgnoreNelExtras)
	{
		SNelGltfCheck check;
		checkNelGltfFile(settings.SourceFilePath, check);
		if (check.Mark == NelGltfMarked)
		{
			if (!check.NameMismatch.empty())
				fprintf(stderr, "WARNING: %s: %s\n", settings.SourceFilePath.c_str(), check.NameMismatch.c_str());
			if (!check.Problem.empty())
			{
				// (the route says its warnings when it reads the file; refused here, it does not)
				for (size_t i = 0; i < check.Warnings.size(); ++i)
					fprintf(stderr, "WARNING: %s: %s\n", settings.SourceFilePath.c_str(), check.Warnings[i].c_str());
				fprintf(stderr, "ERROR: %s: %s\n", settings.SourceFilePath.c_str(), check.Problem.c_str());
				return EXIT_FAILURE;
			}
			if (!settings.MaterialSidecarPaths.empty())
				nlwarning("Materials sidecar ignored: '%s' carries nel_* extras (exact-tier import; materials ride in-file)",
				    settings.SourceFilePath.c_str());
			if (settings.ModelSidecar && NLMISC::CFile::fileExists(NLGLTF::nelSidecarPathOf(settings.SourceFilePath)))
				nlwarning("NeL sidecar '%s' ignored: '%s' carries nel_* extras (exact-tier import; materials and nodes ride in-file)",
				    NLGLTF::nelSidecarPathOf(settings.SourceFilePath).c_str(), settings.SourceFilePath.c_str());
			return exportNelGltfScene(settings);
		}
		if (check.Mark == NelGltfUnknown)
			fprintf(stderr, "WARNING: %s: whether it is a glTF of the .max converter cannot be told (%s): it is read as a model of another tool\n",
			    settings.SourceFilePath.c_str(), check.Problem.c_str());
	}

	CMeshUtilsScene scene;
	if (!importScene(scene, settings) || !buildScene(scene) || !exportSceneFiles(scene))
	{
		// the reason of the step that failed, whichever it is
		fprintf(stderr, "ERROR: %s\n", scene.error().c_str());
		return EXIT_FAILURE;
	}
	return EXIT_SUCCESS;
}

void getImportExtensions(std::vector<std::string> &extensions)
{
	extensions.clear();
	Assimp::Importer importer;
	aiString list;
	importer.GetExtensionList(list); // "*.3ds;*.obj;..."
	std::vector<std::string> parts;
	NLMISC::explode(std::string(list.C_Str()), std::string(";"), parts, true);
	for (uint i = 0; i < parts.size(); ++i)
	{
		std::string ext = NLMISC::toLowerAscii(parts[i]);
		std::string::size_type dot = ext.find_last_of('.');
		if (dot != std::string::npos)
			ext = ext.substr(dot + 1);
		if (!ext.empty())
			extensions.push_back(ext);
	}
	std::sort(extensions.begin(), extensions.end());
	extensions.erase(std::unique(extensions.begin(), extensions.end()), extensions.end());
}

/* end of file */
