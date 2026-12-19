/**
 * \file max_shape_build.h
 * \brief The shape exporter's per-node build, shared: the exporter writes what it returns, and a
 * tool that keeps a .max scene open gets the same NL3D shapes in memory, with the material
 * mapping back to the scene's material objects. Also the reset entry points for the process-wide
 * state the build uses (database root, cached referenced scenes, interface cache, rig caches),
 * for a process that opens many files or several projects.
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

#ifndef PIPELINE_MAX_EXPORT_SHAPE_MAX_SHAPE_BUILD_H
#define PIPELINE_MAX_EXPORT_SHAPE_MAX_SHAPE_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/shape.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/point_light_named.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "scene_lib.h"

namespace NL3D {
class CAnimation;
}

namespace NLMISC {
class CAtomicInt;
}

namespace LMSCENE {
struct SCollector;
}

namespace MATBUILD {
struct SMaxMeshBaseBuild;
class IMaterialParamsSource;
}

namespace MAXSHAPE {

using namespace SCENELIB;

/// The NL3D class of a built shape.
enum TShapeClass
{
	ShapeMesh, ///< NL3D::CMesh
	ShapeMeshMRM, ///< NL3D::CMeshMRM
	ShapeMeshMRMSkinned, ///< NL3D::CMeshMRMSkinned
	ShapeMultiLod, ///< NL3D::CMeshMultiLod (LOD 0 is the node itself, the others its LOD slaves)
	ShapeWater, ///< NL3D::CWaterShape
	ShapeFlare, ///< NL3D::CFlareShape
	ShapeRemanence, ///< NL3D::CSegRemanenceShape
	ShapeOther ///< a class this list does not know (not produced today)
};

/// Short name of a shape class ("mesh", "mrm", "mrm_skinned", "multi_lod", "water", "flare",
/// "remanence", "other").
const char *shapeClassName(TShapeClass c);

/// The class of a shape.
TShapeClass classOfShape(NL3D::IShape *shape);

/// Nodes that produced no shape, counted per reason (the exporter's SKIPCLASS lines).
struct SBuildStats
{
	uint Skipped;
	std::map<std::string, uint> SkipReasons;
	/// The reason of the last skip, for a caller that builds one node at a time.
	std::string LastSkipReason;
	/// What the mesh evaluation of the nodes built so far left out (MESHEVAL::evalNodeMesh's warnings: a
	/// modifier it does not evaluate, a spline class it does not convert), for a caller that builds one node at a
	/// time.
	std::vector<std::string> EvalWarnings;

	SBuildStats()
	    : Skipped(0)
	{
	}
	void skip(const std::string &reason);
};

/// How a node is built.
struct SBuildOptions
{
	/// Keep the lightmap shader of lightmapped materials (true is the exporter's default, its
	/// --no-lighting clears it; false builds them with the normal shader, as a viewport without
	/// lightmaps wants).
	bool ExportLighting;
	/// Build the meshes that carry a Physique or Skin modifier without their skin: rigid, in the
	/// node's local space, at the pose the mesh was skinned in, so a viewport shows them without a
	/// skeleton. The exporter keeps the skin.
	bool SkinnedRigid;
	/// Print the MAPEXT and LIGHTMAP lines the exporter's corpus harness reads from stdout.
	bool PrintHarnessTags;
	/// Build a single mesh that is flagged for MRM as a plain mesh, without its morph targets and without the
	/// weld to its interface mesh: the levels of an MRM, its targets and the sweep of the interface weld are
	/// most of the time such a node takes, and a viewport that shows a node no exporter writes a shape of has
	/// no use for them. The exporter builds them.
	bool NoMrm;

	SBuildOptions()
	    : ExportLighting(true)
	    , SkinnedRigid(false)
	    , PrintHarnessTags(false)
	    , NoMrm(false)
	{
	}
};

/// One built material of a node, in build order (the material index of the mesh build).
struct SBuiltMaterial
{
	/// The material scene object it was built from. NULL for the "Default" material the build adds
	/// to a node without a material.
	CSceneClass *SceneMaterial;
	/// The Multi/Sub-Object that holds SceneMaterial as a sub-material, NULL when SceneMaterial is
	/// the node material itself.
	CSceneClass *MultiMaterial;
	/// The slot of SceneMaterial in MultiMaterial (from 0), -1 without MultiMaterial.
	sint SubMaterialSlot;
	/// Index of this material in the shape's material list after the material optimisation
	/// (CMeshBase::getMaterial for the mesh classes, 0 for the remanence material). -1 when the
	/// optimisation dropped it (no face uses it) or when the shape class has no material list
	/// (water: the water shape is built from the material's parameters).
	sint ShapeMaterial;
	/// The name the build gave it (the material name, "Default" for the added default material).
	std::string Name;
	/// The material as built, before the optimisation.
	NL3D::CMaterial Material;
	/// The LOD node the material is of, in a multi-LOD shape: each LOD node gives the shape its own materials, after
	/// those of the node with the LOD list (and of the LOD nodes before it). NULL for a material of the node itself.
	INode *LodNode;

	SBuiltMaterial()
	    : SceneMaterial(nullptr)
	    , MultiMaterial(nullptr)
	    , SubMaterialSlot(-1)
	    , ShapeMaterial(-1)
	    , LodNode(nullptr)
	{
	}
};

/// What buildNodeShape tells beside the shape.
struct SNodeShapeInfo
{
	TShapeClass Class;
	/// The shape carries skin weights: its vertices are in world space (display it with an
	/// identity matrix) and a skeleton poses it.
	bool Skinned;
	std::vector<SBuiltMaterial> Materials;
	/// The node each slot of a multi-LOD shape is built from, in the order of the slots (CMeshMultiLod::getSlotMesh): the node
	/// with the LOD list, then each node of its list that gave a mesh. A name of the list that names no node, and a node that
	/// gives no mesh, are no slot. Empty for a shape that is no multi-LOD shape.
	std::vector<INode *> LodSlots;

	SNodeShapeInfo()
	    : Class(ShapeOther)
	    , Skinned(false)
	{
	}
};

/// The nodes of a scene as the shape process sees them.
struct SSceneNodes
{
	/// Every scene node (CNodeImpl), in container order.
	std::vector<INode *> AllNodes;
	/// Lowercased node name to node; of two nodes with the same lowercased name the later one.
	std::map<std::string, INode *> NodesByName;
	/// How many nodes have a lowercased name: a LOD list that names a name several have gives no shape (which of
	/// them the modelling program takes is not in the file).
	std::map<std::string, uint> NodesOfName;
	/// Lowercased names that LOD parents name as their LOD slaves.
	std::set<std::string> LodSlaveNames;
};

/// Collects the nodes of a scene container.
void collectSceneNodes(CSceneClassContainer *ssc, SSceneNodes &out);

/// Does the shape process write a shape for this node? A geometry or shape object, selected by
/// shapeProcessSelectsNode, and not a LOD slave of another node.
bool shapeProcessExportsNode(INode &node, const SSceneNodes &nodes);

/// The numbers of an MRM the builder does not take (NLGLTF::mrmParametersProblem: it ends the program on them), asked of
/// the node and of each of its LOD nodes that gives an MRM, in that order: the problem of the first that has one, said
/// "its LOD '<name>': <problem>" for a LOD node; empty when none has one. The node's own MRM counts for a node with LOD
/// nodes unless it is the slot of a coarse mesh, for one without unless noMrm (the shape export's option).
std::string mrmProblemOf(INode &node, const SSceneNodes &nodes, bool noMrm);

/// A shape file that several nodes of the scene write: their names have the same file name (in lower case) and the shapes
/// go to the same folder (with a coarse mesh or without).
struct SShapeFileWriters
{
	std::string File; ///< the file name, "<node name in lower case>.shape"
	bool Coarse; ///< in the folder of the shapes with a coarse mesh
	std::vector<std::string> Nodes; ///< the names of the nodes, in the order of the scene
	SShapeFileWriters()
	    : Coarse(false)
	{
	}
};

/// The shape files that several nodes the shape process exports write, in the order of the scene: an asset authoring
/// fault (one output comes from one input), which the export reports
void shapeFilesOfSeveralNodes(const SSceneNodes &nodes, std::vector<SShapeFileWriters> &out);

/// The exporter's per-node build: the special shapes (remanence, flare, water), the multi-LOD
/// mesh, or the single mesh (CMesh, CMeshMRM, CMeshMRMSkinned), with skinning, the interface weld,
/// animated materials, auto animation and the dist max. Returns NULL when the node gives no
/// shape; the reason is counted in stats. lmc and lmOnly are the exporter's lightmap scene
/// collection (NULL and false otherwise). info (may be NULL) receives the class and the material
/// mapping. The caller owns the returned shape.
NL3D::IShape *buildNodeShape(INode &node, SNodeTMCache &tmCache, const SSceneNodes &nodes,
    const SBuildOptions &options, SBuildStats &stats, CSceneClassContainer *ssc,
    LMSCENE::SCollector *lmc, bool lmOnly, SNodeShapeInfo *info);

/// Evaluates a node's mesh and fills the mesh build against the given base build (base materials
/// and transform stay with the caller). Counts "mesh-eval" in stats and returns false when the
/// mesh does not evaluate. skinned: vertices in world space. newBasis: the basis of a level of a multi-LOD shape
/// (MESHBUILD::buildMeshInterface).
bool evalAndBuildMesh(INode &node, SNodeTMCache &tmCache, const NL3D::CMeshBase::CMeshBaseBuild &buildBaseMesh,
    const MATBUILD::SMaxMeshBaseBuild &maxBaseBuild, NL3D::CMesh::CMeshBuild &buildMesh,
    SBuildStats &stats, bool skinned, const MAXSCENE::SPluginMatrix *newBasis = nullptr);

// ---------------------------------------------------------------------------------------------
// Scene build for a tool that keeps the scene open

/// One node's shape.
struct SBuiltShape
{
	std::string NodeName;
	INode *Node;
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	TShapeClass Class;
	/// The node's world matrix at the time of the file. A shape that is not Skinned has its vertices in the
	/// node's local space: display it with this matrix. (The shape's own default transform is the
	/// node's transform relative to its parent.)
	NLMISC::CMatrix WorldMatrix;
	/// See SNodeShapeInfo::Skinned.
	bool Skinned;
	/// The exporter writes this node's shape (false only with AllGeometryNodes).
	bool ExportedByShapeProcess;
	/// The exporter writes a default animation for this node (SHAPEANIM::isAnimToBeExported);
	/// buildNodeAnimation builds it.
	bool HasDefaultAnimation;
	/// The built materials in build order.
	std::vector<SBuiltMaterial> Materials;
	/// The node of each slot of a multi-LOD shape, as SNodeShapeInfo::LodSlots.
	std::vector<INode *> LodSlots;
	/// What the mesh evaluation left out of the shape (SBuildStats::EvalWarnings).
	std::vector<std::string> EvalWarnings;

	SBuiltShape()
	    : Node(nullptr)
	    , Class(ShapeOther)
	    , Skinned(false)
	    , ExportedByShapeProcess(false)
	    , HasDefaultAnimation(false)
	{
	}
};

/// A node that was considered and gave no shape.
struct SSkippedNode
{
	std::string NodeName;
	INode *Node;
	/// The reason ("mesh-eval", "skinned-physique", "water", "no-shape-builder", "xref-source" for a node whose XRef
	/// object's source is not found, whatever its object would be: XREFRESOLVE::unresolvedXRefOf says why, ...).
	std::string Reason;
	/// What the mesh evaluation could not evaluate (SBuildStats::EvalWarnings).
	std::vector<std::string> EvalWarnings;

	SSkippedNode()
	    : Node(nullptr)
	{
	}
};

struct SSceneBuildOptions : public SBuildOptions
{
	/// Also build the geometry nodes the shape process does not export (DONOTEXPORT and collision
	/// flagged nodes, accelerators, skeleton parts, LOD slaves as shapes of their own). Zones,
	/// particle systems, PACS primitives and look-at targets have no shape builder and are listed
	/// as skipped. False builds exactly the nodes the exporter writes.
	bool AllGeometryNodes;
	/// With AllGeometryNodes: the nodes the shape process does not export are built with NoMrm.
	bool UnexportedWithoutMrm;
	/// Build only these nodes (empty: every node). For a rebuild after an edit.
	std::vector<INode *> OnlyNodes;
	/// Parameters the caller holds for NeL materials it edited: the build uses them instead of the
	/// material objects' own (MATBUILD::IMaterialParamsSource; the water shape builder still reads
	/// the objects). NULL builds every material from the scene.
	const MATBUILD::IMaterialParamsSource *MaterialParams;
	/// Check the values of the NeL materials before they are built (MATBUILD::setMaterialValueCheck): a material
	/// NeL would stop on is built as the default material. False (the exporters) builds them as they always were.
	bool CheckMaterialValues;

	SSceneBuildOptions()
	    : AllGeometryNodes(false)
	    , UnexportedWithoutMrm(false)
	    , MaterialParams(nullptr)
	    , CheckMaterialValues(false)
	{
	}
};

struct SSceneShapes
{
	std::vector<SBuiltShape> Shapes;
	std::vector<SSkippedNode> Skipped;
};

/// Builds the shapes of a loaded scene in memory, in node order. Writes no file. The shapes do
/// not point into the scene; Node and the material pointers do, and stay valid as long as the
/// caller keeps the scene. Referenced files (XRef sources, interface files) are loaded through
/// the cache of PMAXLOAD under the database root (setDatabaseRoot). With scene.Config (loaded with
/// loadConfig), a NeL Material whose blocks do not match the definition it stores is built as the
/// default material (MATBUILD::setMaterialConfig).
void buildSceneShapes(PMAXLOAD::SLoadedMax &scene, const SSceneBuildOptions &options, SSceneShapes &out);

/// The node's default animation as the exporter writes it (transform, material texture matrix
/// and morph tracks). Returns the number of tracks.
uint buildNodeAnimation(INode &node, NL3D::CAnimation &animation);

// ---------------------------------------------------------------------------------------------
// The lightmap scene (the standalone lightmapper's input, NL3D::CLightmapScene)

/// Does the node's LOD set name a coarse mesh? (its shape goes to the with-coarse-mesh directory)
bool nodeHasCoarseLod(INode &node, const SSceneNodes &nodes);

/// Starts a lightmap scene collection: the LOD relations of the scene, before the nodes are built
/// by buildNodeShape with the collector.
void beginLightmapScene(const SSceneNodes &nodes, LMSCENE::SCollector &collector);

/// The progress of collectLightmapScene, called on the thread of the call.
class ILightmapSceneProgress
{
public:
	virtual ~ILightmapSceneProgress() { }
	/// done of total steps (a node built or tried as a receiver, a node tried as an occluder).
	virtual void steps(uint done, uint total) = 0;
};

/** Finishes a lightmap scene collection whose receivers buildNodeShape collected: the lights
 *	(every light node checked for lightmap export, hidden ones included, in node-tree pre-order:
 *	the order decides the light order of the layers and the layer order), the occluders (the
 *	root-level shadow-casting geometry nodes, not zones, particle systems, PACS primitives or
 *	accelerators, evaluated as plain meshes) and the project name. exportLighting as for the
 *	receivers. With cancel (may be NULL) non-zero before a node, the occluders stop there (the
 *	caller drops the scene); progress (may be NULL) counts the nodes from stepBase on, of stepTotal.
 */
void finishLightmapScene(CSceneClassContainer *ssc, const SSceneNodes &nodes, SNodeTMCache &tmCache,
    bool exportLighting, const std::string &projectName, LMSCENE::SCollector &collector,
    const NLMISC::CAtomicInt *cancel = NULL, ILightmapSceneProgress *progress = NULL, uint stepBase = 0, uint stepTotal = 0);

struct SLightmapSceneOptions
{
	/// As the exporter's (its --no-lighting clears it): without it no material keeps the
	/// lightmap shader and the scene has no receiver
	bool ExportLighting;
	/// Parameters the caller holds for NeL materials it edited (see SSceneBuildOptions)
	const MATBUILD::IMaterialParamsSource *MaterialParams;
	/// Read before each node (may be NULL): non-zero stops the collection, which returns false with
	/// an empty scene (a caller in another thread that no longer wants the scene)
	const NLMISC::CAtomicInt *Cancel;
	/// The steps done (may be NULL)
	ILightmapSceneProgress *Progress;
	/// As SSceneBuildOptions::CheckMaterialValues
	bool CheckMaterialValues;

	SLightmapSceneOptions()
	    : ExportLighting(true)
	    , MaterialParams(nullptr)
	    , Cancel(nullptr)
	    , Progress(nullptr)
	    , CheckMaterialValues(false)
	{
	}
};

/** The lightmap scene of a loaded scene, in memory: what `pipeline_max_export_shape --lm-scene`
 *	writes for the file (the same receivers, occluders and lights in the same order; the same
 *	bytes once serialized). projectName is the file stem. Writes no file. Returns false when no
 *	node is a lightmap receiver (out then holds no receiver, nor lights or occluders), and when
 *	options.Cancel stopped it. The scene points into nothing: its materials and textures are its own.
 */
bool collectLightmapScene(PMAXLOAD::SLoadedMax &scene, const std::string &projectName,
    const SLightmapSceneOptions &options, NL3D::CLightmapScene &out);

/// A light node of a scene, decoded both ways
struct SSceneLight
{
	INode *Node;
	std::string Name;
	/// Checked for lightmap export: the lightmap decode (LMSCENE::convertLightmapLight)
	bool Lightmap;
	NL3D::CLightmapLight LightmapLight;
	/// Checked for realtime export and not directional: the realtime decode, the instance group
	/// point light (LMSCENE::convertRealtimeLight)
	bool Realtime;
	NL3D::CPointLightNamed RealtimeLight;
	/// A directional light exported as the instance group's sun
	bool Sun;

	SSceneLight()
	    : Node(nullptr)
	    , Lightmap(false)
	    , Realtime(false)
	    , Sun(false)
	{
	}
};

/// Every light node of a loaded scene, in node-tree pre-order (the order of the lightmap
/// scene's lights), with both decodes
void listSceneLights(PMAXLOAD::SLoadedMax &scene, std::vector<SSceneLight> &out);

// ---------------------------------------------------------------------------------------------
// Process-wide state

/// Sets the database root (the graphics folder) the authored paths of referenced files resolve
/// under, removes every path alias, and drops every cached referenced scene (they were resolved
/// under the previous root): see resetSceneCaches.
void setDatabaseRoot(const std::string &graphicsRoot);

/// Drops every cached referenced scene (XRef sources, interface files), the interface cache and
/// the biped rig caches. No shape or result of buildSceneShapes points into them; a pointer the
/// caller took from PMAXLOAD::loadMaxFileCached itself does not survive this.
void resetSceneCaches();

/// Drops the cached referenced scenes whose file changed on disk (size or modification time), or
/// one given file (after the caller wrote it). Clears the interface cache when anything was
/// dropped. Returns the number of scenes dropped.
uint dropChangedSceneCaches();
uint dropCachedScene(const std::string &path);

} /* namespace MAXSHAPE */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_MAX_SHAPE_BUILD_H */

/* end of file */
