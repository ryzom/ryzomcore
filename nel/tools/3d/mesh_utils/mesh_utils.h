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

class IMeshUtilsMaterialHook;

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

	// A caller that decides the NeL materials of the scene itself (see IMeshUtilsMaterialHook); NULL for the
	// exporters. Not owned.
	IMeshUtilsMaterialHook *MaterialHook;

	// The model's own NeL sidecar ('<model file name>.nel.gltf' beside it, nel_sidecar.h) is read (the
	// default): its materials after those of MaterialSidecarPaths, so that they win, the properties of
	// its nodes for the build. A caller that reads the sidecar itself and found it unusable turns it off.
	bool ModelSidecar;

	// Relative Directories
	/*std::string ShapeDirectory;
	std::string IGDirectory;
	std::string SkelDirectory;*/
};

/// Imports, builds and writes a model file: the shapes and the skeleton go to DestinationDirectoryPath, the depend and
/// error logs to ToolDependLog and ToolErrorLog. A nel-extras glTF (max2gltf output) takes the exact-tier route
/// unless IgnoreNelExtras is set. Returns EXIT_SUCCESS or EXIT_FAILURE.
int exportScene(const CMeshUtilsSettings &settings);

// ---------------------------------------------------------------------------------------------
// The same in three steps, for a tool that keeps the scene: import (assimp reads the file), build (shapes and the
// skeleton in memory, nothing written), export (the files exportScene writes). These are the assimp route only.

/// How a scene material became the NeL material of the built shapes.
enum TMeshUtilsMaterialBinding
{
	MeshUtilsMaterialSidecar, ///< bound by name from a materials sidecar
	MeshUtilsMaterialFallback, ///< no sidecar entry: converted from the assimp material
	MeshUtilsMaterialUnnamed, ///< the material has no name: converted, it cannot be bound
	MeshUtilsMaterialDuplicate ///< an earlier material has the same name (ASCII case-insensitive): it shares that one's material and cannot be bound on its own
};

/// One material of the assimp scene, in scene order.
struct CMeshUtilsMaterial
{
	uint Index; ///< assimp material index
	bool HasName; ///< false: the material has no name property
	std::string Name; ///< as stored (empty without a name, or for a name stored empty)
	TMeshUtilsMaterialBinding Binding;
	sint DuplicateOf; ///< MeshUtilsMaterialDuplicate: index of the first material with the name, else -1
	bool Used; ///< a slot of a built shape uses it

	CMeshUtilsMaterial()
	    : Index(0)
	    , HasName(false)
	    , Binding(MeshUtilsMaterialFallback)
	    , DuplicateOf(-1)
	    , Used(false)
	{
	}
};

/// A caller that decides the NeL material of the scene's materials itself (the material editor, which holds the
/// materials of a model and their sidecar). buildScene calls it once for every named material that is not a
/// duplicate, after the binding, with the material the build bound to it (from a sidecar or the fallback
/// conversion, as info.Binding says); every slot that uses the name gets the material as the hook leaves
/// it. Materials without a name are converted at each use and not passed.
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
};

/// A node with meshes that gives no shape.
struct CMeshUtilsNodeIssue
{
	enum TKind
	{
		Unnamed, ///< the node has no name, and a shape is named after its node
		DuplicateName ///< an earlier node has the same name (ASCII case-insensitive): only that one is built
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
	/// What importScene found that does not stop the import, one line each with the remedy: what the project
	/// configuration (nel.cfg) cannot give, a configuration its reader refuses.
	const std::vector<std::string> &messages() const;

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
/// (created) and logs (opened). False, with the reason in scene.error(), when assimp cannot read the file or a
/// sidecar is invalid; what the project configuration cannot give is in scene.messages() and does not stop it.
/// A scene imports once.
bool importScene(CMeshUtilsScene &scene, const CMeshUtilsSettings &settings);

/// Binds the materials and builds the shapes and the skeleton in memory.
bool buildScene(CMeshUtilsScene &scene);

/// Writes the built shapes and the skeleton to the destination folder (and their lines to the depend log).
bool exportSceneFiles(CMeshUtilsScene &scene);

/// The file extensions the assimp importer reads, lowercase without the dot, sorted.
void getImportExtensions(std::vector<std::string> &extensions);

#endif /* NL_MESH_UTILS_H */

/* end of file */
