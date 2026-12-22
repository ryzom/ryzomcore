/**
 * \file scene_node.h
 * \brief The nodes of the scene of an open model file as document data: the hierarchy of the file,
 * each node's kind, what the NeL export makes of it, its material (per primitive for a model read
 * through assimp) and the shapes it builds; and the uses of a material (on nodes, as a sub-material,
 * held by something else).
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

#ifndef NLMTLDOC_SCENE_NODE_H
#define NLMTLDOC_SCENE_NODE_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <string>
#include <vector>

#include <nel/misc/vector.h>

#include "doc_types.h"

namespace NLMTLDOC {

/// A node of the scene of a document. Ids start at 1 and follow the order of the file (the objects of a
/// .max scene, the tree of an assimp import in pre-order): a load of the same file gives the same ids. They
/// are stable for the life of a load (undo and redo included).
typedef uint32 TSceneNodeId;
const TSceneNodeId NoSceneNode = 0;

/// What a node is, in the words of the modelling program.
enum TSceneNodeKind
{
	/// Geometry: an editable mesh or poly, a primitive object (box, cylinder, plane), a mesh of an import.
	SceneNodeMesh,
	/// A NeL patch object (the surface of a landscape zone).
	SceneNodePatch,
	/// A shape: a spline, a line, a text.
	SceneNodeShape,
	SceneNodeLight,
	SceneNodeCamera,
	/// A helper: a dummy, a tape measure.
	SceneNodeHelper,
	/// A bone, or a part of a biped.
	SceneNodeBone,
	SceneNodeParticles,
	/// The target a light or a camera looks at.
	SceneNodeTarget,
	/// A node that shows an object of another file (an XRef).
	SceneNodeXRef,
	/// A NeL object of the scene: a flare, a PACS primitive.
	SceneNodeNelObject,
	/// A node of an import without mesh, light or camera (a transform).
	SceneNodePlain,
	SceneNodeOther
};

/// What the NeL export makes of a node (a mask; ExportNone when nothing exports it).
enum TSceneExportFlag
{
	ExportNone = 0,
	/// The shape process writes a shape for it.
	ExportShape = 0x1,
	/// A LOD of the multi-LOD shape of another node (SSceneNode::LodOf): its geometry, with the materials of
	/// that node.
	ExportLod = 0x2,
	/// A collision mesh (the collision process; not drawn).
	ExportCollision = 0x4,
	/// A PACS primitive (not drawn).
	ExportPacs = 0x8,
	/// A portal or cluster (an accelerator; not drawn).
	ExportAccelerator = 0x10,
	/// A light of the lightmaps.
	ExportLightmapLight = 0x20,
	/// A light of the realtime set (the instance group's point lights).
	ExportRealtimeLight = 0x40,
	/// The sun of the instance group.
	ExportSun = 0x80,
	/// A part of a skeleton (the skeleton process writes it, no shape).
	ExportSkeleton = 0x100,
	/// A landscape zone (the zone process).
	ExportZone = 0x200,
	/// A particle system.
	ExportParticles = 0x400,
	/// Flagged not to export.
	ExportFlaggedOff = 0x800,
	/// The shape process tries it and gives no shape (SSceneNode::ExportText says why).
	ExportNoShape = 0x1000,
	/// A part of an instance group (SSceneNode::InstanceGroup names it).
	ExportInstanceGroup = 0x2000
};

/// Short names for messages and the control endpoint ("mesh", "patch", "shape", "light", "camera",
/// "helper", "bone", "particles", "target", "xref", "nel_object", "plain", "other").
const char *sceneNodeKindName(TSceneNodeKind kind);

/// The markers the view draws on nodes that are no shapes, lights or PACS primitives: one bit per kind
/// (SSceneNode::Helpers is a mask of them). Each kind is shown by a category of the view filter of its own or shared
/// (the view ties them: helperShowCategory of viewport/helper_overlay.h, through the kind the binding gives it).
enum TSceneHelperKind
{
	/// A camera.
	SceneHelperCamera = 0x1,
	/// A dummy or another helper object.
	SceneHelperDummy = 0x2,
	/// The target a light or a camera looks at.
	SceneHelperTarget = 0x4,
	/// A bone of the skeleton the skeleton export writes (PMAX_RIG::walkSkeleton): its joint, with lines to its children.
	SceneHelperBone = 0x8,
	/// The root of that skeleton (the one node named Bip01 of the scene, at any depth), drawn as a bone with a ring.
	SceneHelperBoneRoot = 0x10,
	/// A bone that takes its scale from another node (NLSCENEPROPS::BoneScaleNameExt): a line to that node; on a bone
	/// whose name with the extension names no node or several, the problem mark.
	SceneHelperBoneScale = 0x20,
	/// A node a mesh names as the pivot of its radial normals (NLSCENEPROPS::RadialNormal28..31): a line to each mesh
	/// that names it; on a mesh whose pivot name names no node or several, the problem mark.
	SceneHelperPivot = 0x40,
	/// A node the instance group export writes as an instance of a shape that is not its own (of a node with an instance
	/// group name that MAXSCENE::isInstanceGroupInstance takes: a Dummy, or a node whose MAXSCENE::instanceShapeName is
	/// not its name): its icon and the three axes of the node.
	SceneHelperInstance = 0x80,
	/// A particle system (MAXSCENE::isParticleSystemObject): its icon; on one whose object names no .ps file
	/// (MAXSCENE::particleSystemFile), the problem mark.
	SceneHelperParticles = 0x100,
	/// A patch of a brick of the ligo export whose cells the view draws (SDocLigoCell): the cells of its mask, or its cell of the
	/// transition scheme.
	SceneHelperLigo = 0x200,
	/// A level of a multi-LOD shape of two levels or more (the node with the LOD list is the first, each LOD node that gave a slot
	/// the next): its numbered mark in the row of the shape.
	SceneHelperLodLevel = 0x400
};

/// The marker of a node that is one by what its object is (a camera, a helper, a target); 0 for another kind.
inline uint32 sceneHelperOfKind(TSceneNodeKind kind)
{
	return kind == SceneNodeCamera ? (uint32)SceneHelperCamera
	                               : (kind == SceneNodeHelper ? (uint32)SceneHelperDummy : (kind == SceneNodeTarget ? (uint32)SceneHelperTarget : 0u));
}

/// One marker of the scene as a backend read it: the node it is drawn on, which kind (one TSceneHelperKind bit), where
/// it is in the scene, the places it has lines to, and whether it stands for a reference that resolves to nothing.
struct SSceneHelper
{
	uint32 Node;
	uint32 Kind;
	NLMISC::CVector Position;
	std::vector<NLMISC::CVector> Links;
	/// The node at the far end of each line, where it is one (empty, or as many as Links): the view draws a line to the
	/// middle of the shape of a node that has one, else to the place in Links.
	std::vector<uint32> LinkNodes;
	/// An instance (SceneHelperInstance): the tips of the X, Y and Z axes of its node, half a metre of the node's scale
	/// from Position; empty for another marker, and for an instance whose place the walk of a skeleton gives.
	std::vector<NLMISC::CVector> Axes;
	bool Problem;

	SSceneHelper()
	    : Node(0)
	    , Kind(0)
	    , Position(NLMISC::CVector::Null)
	    , Problem(false)
	{
	}
	bool operator==(const SSceneHelper &o) const
	{
		return Node == o.Node && Kind == o.Kind && Position == o.Position && Links == o.Links && LinkNodes == o.LinkNodes && Axes == o.Axes && Problem == o.Problem;
	}
	bool operator!=(const SSceneHelper &o) const { return !(*this == o); }
};
/// The flags of an export mask by name ("shape", "lod", "collision", "pacs", "accelerator",
/// "lightmap_light", "realtime_light", "sun", "skeleton", "zone", "particles", "flagged_off", "no_shape",
/// "instance_group").
std::vector<const char *> sceneExportNames(uint32 mask);

/// Whether a name is the one the skeleton and animation exports find the root of a skeleton by: Bip01, compared as they
/// compare it, by the lower case of NLMISC::toLower on both sides (PMAX_RIG::findSkeletonRoot, which both exports start
/// from, at any depth of the scene, and which refuses several nodes of the name). The one answer of the editor: what a
/// rename says of the skeleton, and the plan of an export. \a name: UTF-8.
bool nodeNameIsSkeletonRoot(const std::string &name);

/// One primitive of a node read through assimp (a glTF primitive, an assimp mesh): the material is per
/// primitive there.
struct SScenePrimitive
{
	/// The assimp mesh of the import.
	sint SceneMesh;
	/// A glTF file: the mesh and the primitive of the file; -1 when the model is not a glTF or the import
	/// is not paired with its file. Nodes that show the same glTF mesh share its primitives.
	sint FileMesh;
	sint FilePrimitive;
	/// The material of the document (NoNode: the primitive has none, the default material).
	TNodeId Material;

	SScenePrimitive()
	    : SceneMesh(-1)
	    , FileMesh(-1)
	    , FilePrimitive(-1)
	    , Material(NoNode)
	{
	}
	bool operator==(const SScenePrimitive &o) const
	{
		return SceneMesh == o.SceneMesh && FileMesh == o.FileMesh && FilePrimitive == o.FilePrimitive && Material == o.Material;
	}
	bool operator!=(const SScenePrimitive &o) const { return !(*this == o); }
};

/// A node of the scene, as the load read it (the material changes through the document's commands).
struct SSceneNode
{
	TSceneNodeId Id;
	/// NoSceneNode for a node at the top of the scene.
	TSceneNodeId Parent;
	/// In the order of the file.
	std::vector<TSceneNodeId> Children;
	QString Name;
	TSceneNodeKind Kind;
	/// The class of its object as the file names it ("Editable Mesh", "Omni", "Biped Object"); for an import
	/// what assimp gives ("mesh", "light", "camera", "node").
	QString ClassName;
	/// The file hides it.
	bool Hidden;
	/// TSceneExportFlag mask.
	uint32 Export;
	/// What the export makes of it, in words ("a shape", "LOD 2 of 'tree'", "a lightmap light of group 2",
	/// "not exported: no shape builder for a helper"), as the load found it: the class of a shape follows its
	/// material (a water or remanence material), so after an assignment the saved file opened again can say
	/// otherwise.
	QString ExportText;
	/// The same in a few words, for a line of a panel that has ExportText behind it; empty where ExportText is that short.
	QString ExportLabel;
	/// ExportLod: the node whose multi-LOD shape it is a LOD of, and which LOD (from 1).
	TSceneNodeId LodOf;
	uint Lod;
	/// ExportInstanceGroup: the name of the instance group.
	QString InstanceGroup;
	/// A .max node: its material (NoNode: none). A node read through assimp: NoNode, Primitives has them.
	TNodeId Material;
	std::vector<SScenePrimitive> Primitives;
	/// The shapes of the document (CDocument::shapes) it builds: its own, or for a LOD the multi-LOD shape it
	/// is a part of. Empty when it builds none.
	std::vector<int> Shapes;
	/// Whether it can take a material at all (geometry and shapes of a .max file, the nodes with primitives of
	/// an import); MaterialUnavailable says why not.
	bool TakesMaterial;
	QString MaterialUnavailable;
	/// The shape process considers it: it builds a shape of it or says why not, or builds it as a LOD into the
	/// shape of another node (a .max node), or it has meshes (an import). The materials of these nodes are the top
	/// level of the document
	/// (CDocument::topLevel, the Materials panel); the other materials are in CDocument::materialList.
	bool ShapeProcess;
	/// Why a node with meshes gives no shape, as the import says it (a name that cannot name its file or that
	/// another node has, meshes a NeL mesh cannot hold); empty when it gives one. The export refuses the model
	/// while there is one.
	QString Problem;
	/// The kinds of node it is to the export (NLSCENEPROPS::TNodeKinds, a mask): which rows of the NeL property
	/// table the export reads on it (nodePropKinds of doc/node_props.h). It follows Kind and Export.
	uint32 PropKinds;
	/// A light of the lights of the file (the File set of the lighting lists it): a light node, and in a .max file also
	/// a node that shows a light of another file (Kind SceneNodeXRef). The view draws its helper on it.
	bool FileLight;
	/// A node the view draws a helper for by what it is (a PACS primitive of the export, a marker of Helpers) that the
	/// view draws nothing for: why, in words for the user (a primitive under a modifier, one whose parameters the
	/// export cannot read, one it cannot place; a marker whose place the editor does not read). Empty when the helper
	/// is drawn, and for every other node.
	QString HelperProblem;
	/// The markers the view draws on the node (a mask of TSceneHelperKind bits; 0: none): what a category of the view
	/// filter counts and the eye of the node hides. Not set for a marker the view cannot place (HelperProblem says why).
	uint32 Helpers;
	/// Of Helpers, the markers that stand for a reference by name the node holds that names no node or several (the
	/// problem mark): what the entry of their category counts as names that name no node.
	uint32 HelperProblems;

	SSceneNode()
	    : Id(NoSceneNode)
	    , Parent(NoSceneNode)
	    , Kind(SceneNodeOther)
	    , Hidden(false)
	    , Export(ExportNone)
	    , LodOf(NoSceneNode)
	    , Lod(0)
	    , Material(NoNode)
	    , TakesMaterial(false)
	    , ShapeProcess(false)
	    , PropKinds(0)
	    , FileLight(false)
	    , Helpers(0)
	    , HelperProblems(0)
	{
	}
	/// The materials of the node: Material, or those of its primitives (in order, without repeats).
	std::vector<TNodeId> materials() const;
	/// Everything but Shapes compared; difference receives the first field that differs.
	bool sameContent(const SSceneNode &o, QString *difference = nullptr) const;
};

/// Why the shape process gives a node no shape, in words: the reason the shape build and the export tools count it by
/// (MAXSHAPE::SSkippedNode::Reason, "mesh-eval").
QString skippedNodeWords(const std::string &reason);

/// What the export makes of a node, one thing after another, each in full and in a few words: ExportText and ExportLabel of the
/// node.
class CExportWords
{
public:
	/// label: the few words; empty where the text is short.
	void add(const QString &text, const QString &label = QString())
	{
		m_Texts << text;
		m_Labels << (label.isEmpty() ? text : label);
	}
	/// A text that is as short as its label
	CExportWords &operator<<(const QString &text)
	{
		add(text);
		return *this;
	}
	bool isEmpty() const { return m_Texts.isEmpty(); }
	/// Gives the node its words ("not exported" for none).
	void describe(SSceneNode &node) const
	{
		node.ExportText = m_Texts.isEmpty() ? QString("not exported") : m_Texts.join(", ");
		node.ExportLabel = m_Labels == m_Texts ? QString() : m_Labels.join(", ");
	}

private:
	QStringList m_Texts;
	QStringList m_Labels;
};

/// One use of a material (CDocument::materialUses).
struct SMaterialUse
{
	enum TKind
	{
		/// On a node (Node; Primitive -1 for the material of a .max node, else the primitive of an import).
		UseNode,
		/// A sub-material of a Multi/Sub-Object: Multi, Position (its place in the build order, from 0) and
		/// Slot (the slot the file stores it in).
		UseSubMaterial,
		/// Held by something that is not a node nor a Multi/Sub-Object (Holder says what: the material editor's
		/// sample slots, the scene material library, another object).
		UseHeld
	};
	TKind Kind;
	TSceneNodeId Node;
	sint Primitive;
	TNodeId Multi;
	sint Position;
	sint Slot;
	QString Holder;

	SMaterialUse()
	    : Kind(UseNode)
	    , Node(NoSceneNode)
	    , Primitive(-1)
	    , Multi(NoNode)
	    , Position(-1)
	    , Slot(-1)
	{
	}
};

/// One assignment of a material command: a node, a primitive of it (-1: the node's material or all its
/// primitives) and the material it takes (NoNode: none).
struct SMaterialAssignment
{
	TSceneNodeId Node;
	sint Primitive;
	TNodeId Material;

	SMaterialAssignment()
	    : Node(NoSceneNode)
	    , Primitive(-1)
	    , Material(NoNode)
	{
	}
	SMaterialAssignment(TSceneNodeId node, sint primitive, TNodeId material)
	    : Node(node)
	    , Primitive(primitive)
	    , Material(material)
	{
	}
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_SCENE_NODE_H */

/* end of file */
