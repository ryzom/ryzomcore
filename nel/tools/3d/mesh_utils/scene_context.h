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

#ifndef NL_SCENE_CONTEXT_H
#define NL_SCENE_CONTEXT_H
#include <nel/misc/types_nl.h>

#include "mesh_utils.h"
#include "material_sidecar.h"
#include "model_extras.h"
#include "nel_sidecar.h"

#include <nel/misc/sstring.h>
#include <nel/pipeline/tool_logger.h>
#include <nel/misc/smart_ptr.h>
#include <nel/misc/matrix.h>

#include <nel/3d/shape.h>

#ifndef NL_NODE_INTERNAL_TYPE
#define NL_NODE_INTERNAL_TYPE void
#endif
#ifndef NL_SCENE_INTERNAL_TYPE
#define NL_SCENE_INTERNAL_TYPE void
#endif

namespace NL3D {
	class IShape;
	class CMaterial;
}

struct CNodeContext
{
	CNodeContext()
	    : InternalNode(NULL)
	    , IsBone(false)
	    , NotExported(0)
	{

	}

	const NL_NODE_INTERNAL_TYPE *InternalNode;
	bool IsBone;
	/// Why its shape is built for a view only (CNodeProperties::TNotExported; 0: an exported shape)
	uint8 NotExported;

	// NLMISC::CMatrix Transform; // TODO
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	// Per material slot of Shape: the assimp material index
	std::vector<uint> SlotMaterials;
};

typedef std::map<NLMISC::CSString, CNodeContext> TNodeContextMap;
struct CMeshUtilsContext
{
	CMeshUtilsContext(const CMeshUtilsSettings &settings)
	    : Settings(settings)
	    , InternalScene(NULL)
	    , SceneRootNode(NULL)
	{

	}

	const CMeshUtilsSettings &Settings;

	NLPIPELINE::CToolLogger ToolLogger;

	const NL_SCENE_INTERNAL_TYPE *InternalScene;

	// Materials library entries (name -> reconstructed CMaterial), from --materials files, later files
	// over earlier ones; see material_sidecar.h.
	TMaterialMap LibraryMaterials;
	// The materials of the model's own NeL sidecar (name -> reconstructed CMaterial).
	TMaterialMap SidecarMaterials;
	// The NeL data of a glTF model itself (model_extras.h; Read false for another file or when it is not
	// read), and the index in the file of each node of the assimp scene that has node keys there.
	CModelExtras ModelExtras;
	std::map<const void *, uint> ModelFileNodeIndex;
	// The index in the file of each scene material (-1: none), and why the scene is not paired with it
	std::vector<sint> ModelFileMaterialIndex;
	std::string ModelFileUnpaired;
	// The NeL material of each scene material name, as assimpMaterials bound it (from a sidecar, or
	// converted from the scene material)
	TMaterialMap Materials;
	// The NeL material of each scene material index as assimpMaterials bound it (the source order of
	// meshUtilsMaterialSource); NULL: converted at each use (a material without a name and without NeL
	// data of its own in the file)
	std::vector<NLMISC::CSmartPtr<NL3D::CMaterial> > IndexMaterials;
	// The node properties of the model's NeL sidecar (defaults without one)
	TNodePropertiesMap NodeProperties;

	TNodeContextMap Nodes; // Impl note: Should never end up containing the scene root node.
	// The scene root node (assimp's root: the one node at the top of a file's scene, or a node assimp
	// makes above several) and the name it goes by. The rules of nodes take it as any other node: the
	// entries of the sidecar, the skeleton root and its one-root check, the keys of a bone
	// (nodePropertiesOf, nodeRuleName). Its name is its own, or the model's file stem when it has none
	// and holds meshes (its shape is named so); empty when nothing names it, and then only its own
	// extras in the model file bind to it, by their place.
	const void *SceneRootNode;
	std::string SceneRootName;
	// The scene root node when it carries meshes (a file with one node at the top of its scene, which
	// assimp makes the root), built under RootName (SceneRootName)
	CNodeContext RootNode;
	std::string RootName;

	// Per assimp material: its name and how assimpMaterials bound it
	std::vector<CMeshUtilsMaterial> MaterialInfo;
	// What the build tells that does not stop it (CMeshUtilsScene::messages)
	std::vector<std::string> BuildMessages;
	// Nodes with meshes importShapes did not build
	std::vector<CMeshUtilsNodeIssue> NodeIssues;
	// The skeleton built by buildSkels (a CSkeletonShape) and its file name, written by writeSkels
	NLMISC::CSmartPtr<NL3D::IShape> Skeleton;
	std::string SkeletonFileName;
	// std::map<const aiMesh *, NLMISC::CSString> MeshNames; // Maps meshes to a node name ********************* todo ***************
};

/// Whether a file name the export writes (a shape's '<node name>.shape', the skeleton's '<stem>.skel') is one
/// file in the destination folder on every system the data goes to: valid UTF-8, no control character, none
/// of / \ : * ? " < > |, and not a device name of Windows (CON, PRN, AUX, NUL, and COM and LPT with a digit or
/// a superscript 1, 2 or 3, with any extension). False, with why, else.
bool usableFileName(const std::string &fileName, std::string &why);

/// A name as messages show it, on one line (NLGLTF::printableText): control characters, and every byte past ASCII when it is
/// not valid UTF-8, as \xNN; the characters that end a line in Unicode as \uNNNN.
std::string printableName(const std::string &name);

/// Writes a shape file (what: "The shape 'Box'", "The skeleton") through a temporary file beside path: false,
/// with what, the model, the path and why in error (and in the error log), when it cannot be written; the file
/// is then as it was and no temporary file stays.
bool writeShapeFile(CMeshUtilsContext &context, const std::string &what, const std::string &path, NL3D::IShape *shape, std::string &error);

/// The name a node of the assimp scene goes by for the rules of nodes: its own (name), or SceneRootName
/// for the scene root node.
std::string nodeRuleName(const CMeshUtilsContext &context, const void *node, const std::string &name);

/// The properties of a node of the assimp scene (its pointer and own name): those of its own extras in the
/// model file, with the keys of the model's sidecar entry of its name (nodeRuleName) over them
/// (mergeNodeProperties).
CNodeProperties nodePropertiesOf(const CMeshUtilsContext &context, const void *node, const std::string &name);

#endif /* NL_SCENE_CONTEXT_H */

/* end of file */
