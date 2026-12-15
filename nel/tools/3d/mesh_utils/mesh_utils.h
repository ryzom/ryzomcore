// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2015  Winch Gate Property Limited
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

#ifndef NL_MESH_UTILS_H
#define NL_MESH_UTILS_H
#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <string>
#include <vector>

namespace NL3D {
class IShape;
class CMaterial;
}

namespace NLSCENEPROPS {
class INodePropSource;
}

class IMeshUtilsMaterialHook;

/// Which files an import may open besides the model file itself: a model names other files (a glTF its buffers, an
/// OBJ its material library, a format its parts), which the import of assimp opens through this rule when a caller
/// gives one. Without it (the exporters) the import opens what the format names.
class IMeshUtilsFileAccess
{
public:
	virtual ~IMeshUtilsFileAccess() { }
	/// Whether the import may open a file it asks for (the path as assimp gives it: the reference of the model joined
	/// to the folder of the model, or as the model names it); false with the reason.
	virtual bool allowFile(const std::string &path, std::string &reason) const = 0;
};

/// A caller that holds the NeL properties of the nodes of the model itself (the material editor, whose document has
/// them as they are edited, before a save writes them): the import asks it for each node, and what the rows of its
/// answer say replaces what the sidecar and the model file give the node (applyNodeProps of nel_sidecar.h: whether
/// the node gives a shape, and outside a file of a converter the instance name and the rows of the skeleton).
class IMeshUtilsNodePropsHook
{
public:
	virtual ~IMeshUtilsNodePropsHook() { }
	/// The rows a node stores. \a fileNode: the node of a glTF model paired with the import (its index in the
	/// "nodes" of the file), -1 when there is none. \a name: the name the rules of nodes know it by (the entries
	/// of a sidecar bind by it; the stem of the model file for a scene root without a name that holds meshes).
	/// NULL: the node is read from the places of the model, as without a hook.
	virtual const NLSCENEPROPS::INodePropSource *nodeProps(sint fileNode, const std::string &name) = 0;
};

struct CMeshUtilsSettings
{
	CMeshUtilsSettings();

	// Absolute Paths
	std::string SourceFilePath;
	std::string DestinationDirectoryPath;
	// With-coarse-mesh shape output (nel-extras glTF import route; empty = same as destination).
	std::string ShapeCoarseDirectoryPath;
	// Instance-group (.ig) output (nel-extras glTF import route; empty = same as destination).
	std::string IGDirectoryPath;
	// Animation (.anim) output (nel-extras glTF import route; empty = same as destination).
	std::string AnimDirectoryPath;
	// Default animations of the shapes (.anim, one per node flagged for automatic animation; nel-extras glTF import
	// route). Empty: they are not written, as the shape export writes them only where it is given their folder.
	std::string ShapeAnimDirectoryPath;
	// Ligo zone output root (zones/ + zoneligos/ re-emitted under it; empty = destination).
	std::string ZoneDirectoryPath;
	// Materials sidecar .gltf files (assimp route only): materials-only glTFs carrying nel_*
	// material extras, bound to scene materials by NAME. Later files override earlier ones
	// (shared library first, per-asset second). See material_sidecar.h.
	std::vector<std::string> MaterialSidecarPaths;
	std::string ToolDependLog;
	std::string ToolErrorLog;

	// Validation flag: when set, reader ignores every nel_* per-node extras and reconstructs
	// transforms from aiNode::mTransformation via Decompose(). Used to confirm the fallback
	// path (which is what artist-authored glTFs without our extras hit) still produces a
	// working skeleton, and to measure the accuracy floor of that path.
	// See wiki: nel_gltf_extras.md.
	bool IgnoreNelExtras;
	/// Build also the shape of a node with meshes that writes none because of a switch of its own (flagged not
	/// to export, a collision mesh, a portal or a cluster): CMeshUtilsShape::NotExported says which. For a view
	/// that shows the whole scene; exportSceneFiles refuses a scene built so.
	bool UnexportedShapes;

	// A caller that decides the NeL materials of the scene itself (see IMeshUtilsMaterialHook); NULL for the
	// exporters. Not owned.
	IMeshUtilsMaterialHook *MaterialHook;
	// A caller that holds the NeL properties of the nodes itself (see IMeshUtilsNodePropsHook); NULL for the
	// exporters. Not owned.
	IMeshUtilsNodePropsHook *NodePropsHook;

	// The model's own NeL sidecar ('<model file name>.nel.gltf' beside it, nel_sidecar.h) is read (the
	// default): its materials after those of MaterialSidecarPaths, so that they win, the properties of
	// its nodes for the build. A caller that reads the sidecar itself and found it unusable turns it off.
	bool ModelSidecar;

	// The NeL data a glTF model carries in itself (model_extras.h: the built nel_* keys of its materials,
	// the node keys of its nodes) is read (the default; IgnoreNelExtras turns it off too). A caller that
	// reads it itself and found it unusable turns it off.
	bool ModelExtras;

	// The import applies the project configuration found from the source file (the default):
	// NLPIPELINE::CProjectConfig::init with DatabaseTextureSearchPaths, which is process-wide state (the
	// configuration, the alternative NLMISC::CPath search paths, the environment variables of the
	// configurations' Identifier), tells what it cannot use in the messages, and warns of the textures it
	// does not find in those paths. Off, the import changes no process-wide state, so that imports can run
	// in threads of their own: the caller has read its configuration itself (the material editor's
	// session) and gives its messages with ConfigurationMessages, and no texture is looked up.
	bool ProjectConfiguration;
	std::vector<std::string> ConfigurationMessages;

	// Per mesh of the assimp scene (CMeshUtilsNode::Meshes), the material index the build gives it instead of its
	// own; -1, or a mesh past the end, keeps its own. For a tool that changes the materials of a model before it
	// writes them into the file (the material editor); empty for the exporters. buildScene stops on an index that
	// names no material of the import, or on a mesh the scene has not.
	std::vector<sint> MeshMaterials;

	// The files the import of assimp may open besides the model file (IMeshUtilsFileAccess); NULL opens what the format
	// names (the exporters). A file refused is not read: the format goes on without it or fails, and the scene's
	// messages name it with the reason. The exact route of a glTF of the converter (exportScene, exportNelGltfScene) does
	// not take it: it reads the buffer files the glTF names as they are (a caller that checks such a file through a rule
	// gives it to checkNelGltfBytes). Not owned.
	const IMeshUtilsFileAccess *FileAccess;

	// Relative Directories
	/*std::string ShapeDirectory;
	std::string IGDirectory;
	std::string SkelDirectory;*/
};

/// Imports, builds and writes a model file: the shapes and the skeleton go to DestinationDirectoryPath, the depend and
/// error logs to ToolDependLog and ToolErrorLog. A nel-extras glTF (max2gltf output, or a .glb it was packed into:
/// checkNelGltfFile of gltf_nel_scene.h tells NelGltfMarked) takes the exact-tier route unless IgnoreNelExtras is set,
/// and is refused there when its container or buffers cannot be read. Returns EXIT_SUCCESS, or EXIT_FAILURE when a step
/// fails (importScene, buildScene, exportSceneFiles; their reason is printed as an ERROR line).
int exportScene(const CMeshUtilsSettings &settings);

// ---------------------------------------------------------------------------------------------
// The same in three steps, for a tool that keeps the scene: import (assimp reads the file), build (shapes and the
// skeleton in memory, nothing written), export (the files exportScene writes). These are the assimp route only.

/// How a scene material became the NeL material of the built shapes.
enum TMeshUtilsMaterialBinding
{
	MeshUtilsMaterialSidecar, ///< bound by name from a materials sidecar (the model's own, or a library)
	MeshUtilsMaterialFallback, ///< no sidecar entry: converted from the assimp material
	MeshUtilsMaterialUnnamed, ///< the material has no name: it cannot be bound by name; converted, unless its own extras in the model file give it (Source)
	MeshUtilsMaterialDuplicate, ///< an earlier material has the same name, exactly as written: it cannot be bound on its own by name and shares that one's material, unless its own extras in the model file give it one (Source). Names that differ only by letter case are two materials (material_sidecar.h).
	MeshUtilsMaterialModelFile ///< bound from its own extras in the glTF model file (by its place in the file)
};

/// Where the NeL material of a scene material comes from: the one rule of precedence of the assimp route,
/// from the most specific place to the least.
enum TMeshUtilsMaterialSource
{
	/// An entry of its name in the model's own sidecar ('<model file name>.nel.gltf'): written beside the
	/// model on purpose, it wins over everything.
	MeshUtilsSourceModelSidecar,
	/// Its own extras in the glTF model file, bound by its place in the file.
	MeshUtilsSourceModelFile,
	/// An entry of its name in a materials library given with --materials (of several, the last given).
	MeshUtilsSourceLibrary,
	/// None of these: the scene material converted.
	MeshUtilsSourceConversion
};

/// The source of a material from what each place has for it (meshUtilsMaterialSource is the only place the
/// order is written; the binding of mesh_utils and the material editor follow it).
TMeshUtilsMaterialSource meshUtilsMaterialSource(bool inModelSidecar, bool inModelFile, bool inLibrary);

/// One material of the assimp scene, in scene order.
struct CMeshUtilsMaterial
{
	uint Index; ///< assimp material index
	bool HasName; ///< false: the material has no name property
	std::string Name; ///< as stored (empty without a name, or for a name stored empty)
	TMeshUtilsMaterialBinding Binding;
	TMeshUtilsMaterialSource Source; ///< where the material of its slots comes from
	bool InModelFile; ///< its own extras in the glTF model file carry built nel_* keys
	bool InModelSidecar; ///< the model's own sidecar has an entry of its name
	sint FileIndex; ///< its index in the "materials" array of the glTF model file, -1 when it has none there or the file is not read (CMeshUtilsScene::modelFileUnpaired)
	sint DuplicateOf; ///< MeshUtilsMaterialDuplicate: index of the first material with the name, else -1
	bool Used; ///< a slot of a built shape uses it

	CMeshUtilsMaterial()
	    : Index(0)
	    , HasName(false)
	    , Binding(MeshUtilsMaterialFallback)
	    , Source(MeshUtilsSourceConversion)
	    , InModelFile(false)
	    , InModelSidecar(false)
	    , FileIndex(-1)
	    , DuplicateOf(-1)
	    , Used(false)
	{
	}
};

/// A caller that decides the NeL material of the scene's materials itself (the material editor, which holds the
/// materials of a model and their sidecar). buildScene calls it once for every named material that is not a
/// duplicate, after the binding, with the material the build bound to it (from a sidecar, the model file or
/// the fallback conversion, as info.Source says); every slot that uses the name gets the material as the
/// hook leaves it. Materials without a name, and duplicates with NeL data of their own in the model file,
/// are not passed (they get that data, or are converted at each use).
class IMeshUtilsMaterialHook
{
public:
	virtual ~IMeshUtilsMaterialHook() { }
	virtual void bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material) = 0;
};

/// One material slot of a built shape (the CMeshBase material index).
struct CMeshUtilsShapeSlot
{
	uint MaterialIndex; ///< assimp material index
	std::string MaterialName;
	TMeshUtilsMaterialBinding Binding;

	CMeshUtilsShapeSlot()
	    : MaterialIndex(0)
	    , Binding(MeshUtilsMaterialFallback)
	{
	}
};

/// One built shape: a node of the assimp scene with meshes.
struct CMeshUtilsShape
{
	std::string Name; ///< the node name; exportSceneFiles writes <Name>.shape
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// The node's own transform (the shape's default transform holds the same). Only that one is exported: a
	/// viewer displays the shape with WorldMatrix, the transforms of the node and all its parents.
	NLMISC::CMatrix LocalMatrix;
	NLMISC::CMatrix WorldMatrix;
	std::vector<CMeshUtilsShapeSlot> Slots;
	sint Node; ///< the node it is built from, an index in CMeshUtilsScene::nodes() (-1 when that has none)
	/// Why the export writes no file of this shape (CNodeProperties::TNotExported; 0: it writes one). Not 0 only
	/// in a scene built with CMeshUtilsSettings::UnexportedShapes.
	uint8 NotExported;

	CMeshUtilsShape()
	    : Node(-1)
	    , NotExported(0)
	{
	}
};

/// A node with meshes that gives no shape. buildScene goes on without it (a viewer shows the rest), and
/// exportSceneFiles refuses to export the model while there is one: nothing is skipped silently.
struct CMeshUtilsNodeIssue
{
	enum TKind
	{
		Unnamed, ///< the node has no name, and a shape is named after its node
		DuplicateName, ///< an earlier node has the same name, or one that differs only by letter case (ambiguous, and the shape files would be one file where the case of file names is not kept apart): only that one is built
		UnusableName, ///< its name cannot name its shape file (usableFileName in scene_context.h: a separator, a control character, a device name of Windows...)
		NotBuilt ///< its meshes are not ones a NeL mesh can hold (Message says why)
	};
	TKind Kind;
	std::string Name;
	uint NumMeshes;
	std::string Message;

	CMeshUtilsNodeIssue()
	    : Kind(Unnamed)
	    , NumMeshes(0)
	{
	}
};

/// A light of the assimp scene as assimp gives it (aiLight): its parameters in the space of the node that carries
/// it, and that node's transform in the scene (the shapes are placed the same way, CMeshUtilsShape::WorldMatrix).
struct CMeshUtilsLight
{
	enum TType
	{
		TypeUndefined, ///< assimp gives it no type (AssimpType holds what it gives)
		TypeDirectional,
		TypePoint,
		TypeSpot,
		TypeAmbient,
		TypeArea
	};
	std::string Name; ///< empty when the light has none
	TType Type;
	sint AssimpType; ///< aiLightSourceType
	/// The node of the light's name; false when no node carries it (NodeWorld is the identity then).
	bool HasNode;
	NLMISC::CMatrix NodeWorld;
	NLMISC::CVector Position;
	NLMISC::CVector Direction;
	/// 1 / (constant + linear d + quadratic d^2)
	float AttenuationConstant, AttenuationLinear, AttenuationQuadratic;
	/// Colours as assimp gives them, which may exceed 1 (a glTF light's colour times its intensity): r, g, b.
	float Diffuse[3], Specular[3], Ambient[3];
	/// Spot cones, radians, as assimp gives them.
	float AngleInnerCone, AngleOuterCone;
	/// An area light's size.
	float SizeX, SizeY;
	/// The glTF range of the light, which assimp keeps in the metadata of its node (PBR_LightRange).
	bool HasRange;
	float Range;

	CMeshUtilsLight();
};

/// One node of the assimp scene, as data (CMeshUtilsScene::nodes): the tree in pre-order, the scene's root left out
/// unless it carries meshes itself (a file whose scene has one node).
struct CMeshUtilsNode
{
	std::string Name; ///< as stored (the model file's stem for a root with meshes and no name, as its shape is named)
	sint Parent; ///< index in nodes(), -1 at the top
	std::vector<uint> Children; ///< indices in nodes()
	std::vector<uint> Meshes; ///< assimp mesh indices (one per glTF primitive)
	std::vector<uint> MeshMaterials; ///< the assimp material index of each mesh, as imported
	bool Light; ///< a light of the scene has its name
	bool Camera; ///< a camera of the scene has its name
	bool Bone; ///< a bone of the skeleton
	sint FileNode; ///< a glTF paired with the import: the node of the file, else -1
	sint FileMesh; ///< the glTF mesh of that node, -1 without one; its primitives are Meshes in order
	/// A node with meshes that writes no shape because of a switch of its own: which (CNodeProperties::TNotExported;
	/// 0: none of them)
	uint8 NotExported;
	/// What the object of the node was in the file a converter made this one from, where the file says it
	/// (CNodeProperties::ObjectKind, ObjectClassName, XRef)
	std::string ObjectKind;
	std::string ObjectClassName;
	bool XRef;
	/// The file a converter made this one from hides the node, and the file of its particle system, where the file says it
	/// (CNodeProperties::Hidden, ParticleFile)
	bool Hidden;
	std::string ParticleFile;
	/// The name the node has in the scene a converter made the file from, where it is not Name
	/// (CNodeProperties::SceneName); empty else
	std::string SceneName;
	/// The transform of the node and those of all its parents, as a viewer displays what the node shows
	/// (CMeshUtilsShape::WorldMatrix of its shape)
	NLMISC::CMatrix WorldMatrix;

	CMeshUtilsNode()
	    : Parent(-1)
	    , NotExported(0)
	    , XRef(false)
	    , Hidden(false)
	    , Light(false)
	    , Camera(false)
	    , Bone(false)
	    , FileNode(-1)
	    , FileMesh(-1)
	{
	}
};

/** The deepest nesting of arrays and objects (NLGLTF::jsonNestingDepth) of a glTF that importScene and
 *	readSceneLights hand to assimp. assimp's reader of glTF extras takes a time that doubles with each level
 *	of nesting: about 10 ms at 20 levels, 1.4 s at 27, hours at 40 (measured on an import of one node
 *	whose extras nest), so a deeper file would hang the tool that reads it. A .gltf or .glb deeper than this
 *	is refused before assimp reads it, with the place; so is one whose JSON text cannot be found (a damaged
 *	.glb container, a byte order mark), as its depth cannot be counted. The deepest file of the sample of
 *	the .max converter (297 files) nests 7.
 */
enum
{
	MeshUtilsMaxGltfNesting = 20
};

/** The largest count of steps of an MRM the export of a glTF of the .max converter takes from the file for a node that
 *	builds one (nel_lod_mrm), as the build reads them: nel_mrm_nlods, or the property mrm.steps once it changed since the
 *	conversion. A bound on what a file may ask of the MRM builder, which keeps a copy of the mesh for each step. A file
 *	with more is refused with the value and this limit; below it the builder runs as for the .max file. The steps of a
 *	node that builds no MRM are not read. The largest count of the project's own files is 50, over the 17270 .max files of
 *	both graphics roots; the property table gives the row no range.
 */
enum
{
	MeshUtilsMaxMrmSteps = 1000
};

/// The lights of a model file, read with assimp without importing its meshes. False, with assimp's reason, when it
/// cannot read the file (or a glTF nests deeper than MeshUtilsMaxGltfNesting).
bool readSceneLights(const std::string &path, std::vector<CMeshUtilsLight> &lights, std::string &error);
/// The same, opening the other files the model names only as access allows (CMeshUtilsSettings::FileAccess); what it
/// refused is in refused, one line each.
bool readSceneLights(const std::string &path, const IMeshUtilsFileAccess *access, std::vector<CMeshUtilsLight> &lights, std::vector<std::string> &refused,
    std::string &error);

/// An imported model, owned by the caller: the assimp importer and its scene, a copy of the settings, and after
/// buildScene the shapes and the skeleton. Not copyable.
class CMeshUtilsScene
{
public:
	CMeshUtilsScene();
	~CMeshUtilsScene();

	bool imported() const;
	bool built() const;
	const CMeshUtilsSettings &settings() const;
	/// Why importScene or buildScene failed.
	const std::string &error() const;
	/// What importScene and buildScene found that does not stop them, one line each with the remedy: what the
	/// project configuration (nel.cfg) cannot give, a configuration its reader refuses, what the sidecar or the
	/// NeL data of the model file holds that is not used, a material whose NeL data is in both.
	const std::vector<std::string> &messages() const;
	/// Why the scene of a glTF model without NeL data of its own cannot be paired with the file (its
	/// materials have no CMeshUtilsMaterial::FileIndex); empty when it is paired or the file is not read.
	/// A file with NeL data that cannot be paired stops the import.
	const std::string &modelFileUnpaired() const;
	/// After importScene: the lights of the scene, in the order assimp gives them.
	const std::vector<CMeshUtilsLight> &lights() const;
	/// After importScene: the nodes of the scene (CMeshUtilsNode).
	const std::vector<CMeshUtilsNode> &nodes() const;
	/// After importScene: the number of materials of the import, and per material its index in the "materials"
	/// array of a glTF model file paired with the import (-1 when it has none there, as the default material assimp
	/// adds); empty when the file is not paired (modelFileUnpaired) or not read. A glTF import holds only the
	/// materials its primitives use, in the order it meets them, so its material indices change with the file.
	uint numImportedMaterials() const;
	const std::vector<sint> &fileMaterialIndices() const;
	/// Between importScene and buildScene: the materials the build gives the meshes instead of their own
	/// (CMeshUtilsSettings::MeshMaterials), for a caller that maps its materials onto those of this import.
	void setMeshMaterials(const std::vector<sint> &meshMaterials);

	/// After buildScene.
	const std::vector<CMeshUtilsMaterial> &materials() const;
	const std::vector<CMeshUtilsShape> &shapes() const;
	const std::vector<CMeshUtilsNodeIssue> &nodeIssues() const;
	/// The skeleton (a CSkeletonShape), NULL when the scene has no skeleton root.
	const NLMISC::CSmartPtr<NL3D::IShape> &skeleton() const;
	/// <source stem>.skel
	const std::string &skeletonFileName() const;

	struct CImpl;
	CImpl *impl() { return m_Impl; }

private:
	CMeshUtilsScene(const CMeshUtilsScene &);
	CMeshUtilsScene &operator=(const CMeshUtilsScene &);
	CImpl *m_Impl;
};

/// Reads the model with assimp and prepares it: the texture search paths of the project (CProjectConfig), the
/// node names, the materials sidecars, the bones. Writes nothing unless the settings name a destination folder
/// (created) and logs (opened). False, with the reason in scene.error(), when assimp cannot read the file, a glTF
/// nests deeper than MeshUtilsMaxGltfNesting or a sidecar is invalid; what the project configuration cannot give is
/// in scene.messages() and does not stop it.
/// A scene imports once.
bool importScene(CMeshUtilsScene &scene, const CMeshUtilsSettings &settings);

/// Binds the materials and builds the shapes and the skeleton in memory. A node with meshes that gives no shape is
/// a node issue (nodeIssues), told in the error log, and does not stop the build.
bool buildScene(CMeshUtilsScene &scene);

/// Writes the built shapes and the skeleton to the destination folder (and their lines to the depend log), each
/// through a temporary file that takes its place once all of it is written. False, with the reason in
/// scene.error() and in the error log: while a node gives no shape (nodeIssues; nothing is written then), and
/// when a file cannot be written (each one with its path and why; the others are written, a file that fails is
/// left as it was and no temporary file stays).
bool exportSceneFiles(CMeshUtilsScene &scene);

/// The file extensions the assimp importer reads, lowercase without the dot, sorted.
void getImportExtensions(std::vector<std::string> &extensions);

#endif /* NL_MESH_UTILS_H */

/* end of file */
