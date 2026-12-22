/**
 * \file doc_types.h
 * \brief The small value types of the document model of the NeL Material Editor: node ids, problems,
 * the description of a material change and what it needs rebuilt, the built shapes of a document and
 * where a material is used in them, the capabilities of a backend.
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

#ifndef NLMTLDOC_DOC_TYPES_H
#define NLMTLDOC_DOC_TYPES_H

#include <nel/misc/types_nl.h>
#include <nel/misc/matrix.h>
#include <nel/misc/smart_ptr.h>

#include <nel/3d/shape.h>
#include <nel/3d/zone.h>

#include <QMetaType>
#include <QString>

#include <memory>
#include <vector>

#include "../../nel_material/material_catalogue.h"
#include "../../nel_material/material_params.h"

namespace NLMTLDOC {

/// A material node of a document. Ids start at 1, are stable for the life of the document (undo and
/// redo included) and are never reused within it; a revert or reload gives new ids from 1 again.
typedef uint32 TNodeId;
const TNodeId NoNode = 0;

/// The two kinds of model file.
enum TDocumentKind
{
	/// A .max scene: its materials are edited inside the file.
	DocumentMax,
	/// Any model file assimp reads: its materials are saved in the sidecar '<model file name>.nel.gltf'
	/// beside it, or, for a glTF, in the extras of its own materials (CDocument::metadataStorage).
	DocumentAssimp
};

enum TLoadState
{
	/// Not loaded yet.
	LoadNone,
	/// The child process (--probe) is loading the file.
	LoadProbing,
	/// The editor reads and builds the file in a thread of its own (after the probe).
	LoadLoading,
	/// Loaded: the material tree and the shapes are there.
	LoadLoaded,
	/// The probe or the load failed; messages() says why. The document has no materials.
	LoadFailed
};

/// What an edit needs before the view shows it (a mask).
enum TRebuildFlag
{
	RebuildNone = 0,
	/// Build the material again (CDocument::buildMaterial) and give it to every place that uses it
	/// (CDocument::places); the shapes stay as they are.
	RebuildMaterial = 0x1,
	/// The shapes that use the material must be built again (vertex format, UV routing or crop baked
	/// into the UVs, vertex colours modulated by the material, shape class). The document does that by
	/// itself from the event loop (CDocument::shapesRebuilt), or at once with flushRebuild().
	RebuildShape = 0x2,
	/// The default animation of the nodes changes (animation tracks); no material and no shape is built
	/// again for it.
	RebuildAnimation = 0x4
};

enum TSeverity
{
	SeverityInfo,
	SeverityWarning,
	SeverityError
};

/// Where a problem comes from; the document replaces the problems of one source at a time.
enum TProblemSource
{
	/// Reading the file or the sidecar.
	ProblemLoad,
	/// A texture string that does not resolve to a file (refreshed after every change of the node).
	ProblemTexture,
	/// Building the material or its shapes from the current parameters.
	ProblemBuild
};

/// A message about a document or a node: what, where and what to do about it.
struct SProblem
{
	TSeverity Severity;
	TProblemSource Source;
	QString Text;
	/// What to do about it; may be empty for information.
	QString Remedy;
	/// The parameter or texmap field it is about, when HasKey.
	bool HasKey;
	NLMTL::CParamKey Key;
	/// The texture file a ProblemTexture is about, as authored (the same file may be named by several
	/// fields).
	QString File;
	/// What the path rules said in full (the rule, the graphics folder, the folders looked in), for a
	/// tooltip and the log; Text says it in plain words.
	QString Detail;
	/// The node of the scene a message of the model is about, by its name in the file, when it is about one (a node
	/// that gives no shape, a patch): the Messages tab of the window selects it.
	QString Node;
	/// The text in a few words, for a line of a panel that has the whole of it behind it; empty where the line is the text.
	/// Another wording of Text: two problems are the same without it.
	QString Label;

	SProblem()
	    : Severity(SeverityInfo)
	    , Source(ProblemLoad)
	    , HasKey(false)
	{
	}
	SProblem(TSeverity severity, TProblemSource source, const QString &text, const QString &remedy = QString())
	    : Severity(severity)
	    , Source(source)
	    , Text(text)
	    , Remedy(remedy)
	    , HasKey(false)
	{
	}
	/// The problem with its Label.
	SProblem labelled(const QString &label) const
	{
		SProblem problem(*this);
		problem.Label = label;
		return problem;
	}
	bool operator==(const SProblem &o) const
	{
		return Severity == o.Severity && Source == o.Source && Text == o.Text && Remedy == o.Remedy && HasKey == o.HasKey
		    && (!HasKey || Key == o.Key) && File == o.File && Detail == o.Detail && Node == o.Node;
	}
};

/// One animation track of a material: a texture matrix coordinate of a texture slot (0..7).
struct STrackRef
{
	uint Slot;
	NLMTL::TTexMatCoord Coord;

	STrackRef()
	    : Slot(0)
	    , Coord(NLMTL::TexMatUOffset)
	{
	}
	STrackRef(uint slot, NLMTL::TTexMatCoord coord)
	    : Slot(slot)
	    , Coord(coord)
	{
	}
	bool operator==(const STrackRef &o) const { return Slot == o.Slot && Coord == o.Coord; }
	bool operator<(const STrackRef &o) const { return Slot != o.Slot ? Slot < o.Slot : Coord < o.Coord; }
};

/// What one step of the model changed in one material node (CDocument::materialChanged). Emitted for
/// every redo and undo of a command; Keys and Tracks list what differs between before and after.
struct SMaterialChange
{
	TNodeId Node;
	/// Script parameters and texmap fields (CParamKey with a field) whose value changed, in catalogue
	/// order.
	std::vector<NLMTL::CParamKey> Keys;
	/// Animation tracks whose key list changed.
	std::vector<STrackRef> Tracks;
	bool NameChanged;
	/// TRebuildFlag mask.
	uint32 Rebuild;

	SMaterialChange()
	    : Node(NoNode)
	    , NameChanged(false)
	    , Rebuild(RebuildNone)
	{
	}
	bool empty() const { return Keys.empty() && Tracks.empty() && !NameChanged; }
};

/// What differs in a node between the load and now (CDocument::changesSinceLoad): what a writer of
/// the file has to change, by catalogue key.
struct SNodeChanges
{
	TNodeId Node;
	bool NameChanged;
	std::vector<NLMTL::CParamKey> Keys;
	std::vector<STrackRef> Tracks;
	/// The kind or the sub-material slots changed, or the node is new.
	bool StructureChanged;

	SNodeChanges()
	    : Node(NoNode)
	    , NameChanged(false)
	    , StructureChanged(false)
	{
	}
};

/// One place a material is used: material index Material of the shape shapes()[Shape] (the material
/// list of a CMeshBase, 0 for the material of a remanence shape). An instance of that shape takes the
/// material in CMeshBaseInstance::Materials[Material].
struct SMaterialPlace
{
	int Shape;
	uint Material;

	SMaterialPlace()
	    : Shape(-1)
	    , Material(0)
	{
	}
	SMaterialPlace(int shape, uint material)
	    : Shape(shape)
	    , Material(material)
	{
	}
	bool operator==(const SMaterialPlace &o) const { return Shape == o.Shape && Material == o.Material; }
	bool operator<(const SMaterialPlace &o) const { return Shape != o.Shape ? Shape < o.Shape : Material < o.Material; }
};

/// What a built shape of a document is to the export, which decides when the view shows it (the view filter: each
/// role is a category of it). A node that is several of these takes the first that applies, in this order.
enum TShapeRole
{
	/// The shape process writes it: what the game draws.
	ShapeExported = 0,
	/// The geometry of a collision mesh (the collision process reads it; the game never draws it).
	ShapeCollision,
	/// The geometry of a collision mesh of the exterior.
	ShapeCollisionExterior,
	/// The geometry of a portal (the Accelerator of its node is Portal).
	ShapePortal,
	/// The geometry of a cluster.
	ShapeCluster,
	/// Any other geometry the shape process does not write: a node flagged not to export, a node of a class the
	/// shape process leaves to another one.
	ShapeNotExported,
	ShapeRoleCount
};

/// Short names for messages and the control endpoint ("exported", "collision", "collision_exterior", "portal", "cluster",
/// "not_exported").
const char *shapeRoleName(TShapeRole role);
/// The role of a node that is no collision mesh by the Accelerator of its node (the row accel.type: 1 a portal, 2 a
/// cluster, as the instance group export tells them). Another value that is not 0 is neither to that export, which
/// then takes the node for nothing: its geometry is of no category but the other shapes.
inline TShapeRole acceleratorRole(sint32 accelType)
{
	return accelType == 1 ? ShapePortal : (accelType == 2 ? ShapeCluster : ShapeNotExported);
}

/// One level of a multi-LOD shape: the node its slot is built from (the node with the LOD list for the first, then each node of its
/// list that gave a mesh), the distance its slot reaches and whether it is a coarse mesh (the game draws such a level from the coarse
/// texture of the build, which the editor does not make).
struct SDocLodLevel
{
	/// The scene node (SSceneNode::Id), 0 for a node of the build the document has none of.
	quint32 Node;
	float DistMax;
	bool Coarse;

	SDocLodLevel()
	    : Node(0)
	    , DistMax(0.f)
	    , Coarse(false)
	{
	}
};

/// One built shape of a document: a node of the scene with its shape in memory. The index of a shape
/// in CDocument::shapes() is stable for the life of the document; a rebuild replaces Shape.
struct SDocShape
{
	/// The node name (also the file stem the exporters write it under).
	QString Name;
	/// What the shape is to the export. Only a load with SDocumentOptions::AllGeometryNodes gives shapes that
	/// are not ShapeExported.
	TShapeRole Role;
	/// The shape, NULL when the last rebuild gave none (SkipReason says why). A rebuild makes a new
	/// object; the old one is not changed.
	NLMISC::CSmartPtr<NL3D::IShape> Shape;
	/// The matrix to display the shape with (identity for a Skinned shape, whose vertices are in world
	/// space).
	NLMISC::CMatrix WorldMatrix;
	bool Skinned;
	/// "mesh", "mrm", "mrm_skinned", "multi_lod", "water", "flare", "remanence", "other".
	QString ClassName;
	/// The vertex buffer carries colours: the .max mesh build bakes the material's diffuse (or colour)
	/// and opacity into them, so changing those rebuilds the shape.
	bool VertexColors;
	/// Per material index of the shape (SMaterialPlace::Material): the node it was built from, NoNode
	/// for the "Default" material of a node without one.
	std::vector<TNodeId> Materials;
	/// Every node the build of this shape read, also those that give no material index (a material the
	/// optimisation dropped, the material of a water shape, which is built from its parameters).
	std::vector<TNodeId> UsedNodes;
	/// The levels of a multi-LOD shape, in the order of its slots (SDocLodLevel); empty for a shape that is none.
	std::vector<SDocLodLevel> LodLevels;
	/// Increases with every rebuild of this shape.
	uint32 Revision;
	/// Why the last rebuild gave no shape ("mesh-eval", "water", ...).
	QString SkipReason;
	/// The node has a default animation (CDocument::buildDefaultAnimation): the texture matrix tracks
	/// of its animated materials among others.
	bool HasAnimation;

	SDocShape()
	    : Role(ShapeExported)
	    , Skinned(false)
	    , VertexColors(false)
	    , Revision(0)
	    , HasAnimation(false)
	{
	}
};

/// A landscape zone of the document: what the zone export makes of a patch node (doc/backend_max.cpp, the
/// zone exporter's library pipeline_max_export_zone_lib), shown in the view as landscape.
struct SDocZone
{
	/// The patch node (SSceneNode::Id).
	quint32 SceneNode;
	/// The name of the zone: the brick of the ligo export (its file name), else the node's.
	QString Name;
	/// The patches CZone::build takes, in the space of the scene, bound within the zone of id ZoneId.
	std::vector<NL3D::CPatchInfo> Patches;
	/// The zone id the export gives it (0 for a ligo brick).
	sint32 ZoneId;
	/// The zone export writes exactly these patches; false for a frozen neighbour brick, a node the export
	/// mirrors, rotates or places elsewhere (the patches as authored, where the node is), or a node it does not
	/// export.
	bool Exported;

	SDocZone()
	    : SceneNode(0)
	    , ZoneId(0)
	    , Exported(false)
	{
	}
};

/// The side of a cell of the ligo grid, in metres: the cell size the zone export of the editor is configured with, as the
/// ligo bricks of the game are.
const float LigoCellSize = 160.f;

/// One cell of the ligo grid the view draws for a brick of the ligo export (SLoadResult::LigoCells): the square of
/// LigoCellSize metres whose lower corner is (X, Y) cells from the origin of the scene, at the height Z.
struct SDocLigoCell
{
	/// The zone of the brick it belongs to, an index of the document's zones (CDocument::zones); -1 for a cell of the transition
	/// scheme that no brick the export writes stands on.
	sint32 Zone;
	sint32 X;
	sint32 Y;
	float Z;
	/// The number of the brick, 0 to 8, of a cell of the transition scheme of a zonetransition file; -1 for a cell of the mask
	/// of a brick.
	sint32 Number;

	SDocLigoCell()
	    : Zone(-1)
	    , X(0)
	    , Y(0)
	    , Z(0.f)
	    , Number(-1)
	{
	}
};

/// A mesh that casts shadows on the landscape zones when the zone lighter lights them: a shape of a node of an
/// instance group of the file, its node's cast shadow flag on and its "don't cast shadow on the exterior" off (as
/// zone_lighter takes the instances of the groups placed on a zone). The shape is kept serialised, so that a
/// calculation in a thread of its own reads a copy no other thread touches.
struct SDocZoneCaster
{
	QString Name;
	NLMISC::CMatrix Matrix;
	std::shared_ptr<const std::vector<uint8>> Shape;
	/// The textures its alpha-tested materials cut their shadows with, as the shape names them (the file name).
	std::vector<std::string> AlphaTextures;
};

/// Which texture file names a built material carries (CDocument::buildMaterial).
enum TTextureNames
{
	/// The file to load, absolute, found through the project's path rules (NLPIPELINE::CAssetPaths);
	/// an unresolved texture gets an empty name (NeL shows its placeholder) and a problem on the node.
	TexturesForPreview,
	/// The bare file names the exporters write (the material in the shapes, the sidecar's built keys).
	TexturesAsExported
};

/// An edit of the document that changes the objects of its file, as the backend of the file is told of it
/// (IBackend::structureChanged): the document makes its own change, the backend makes the file's.
struct SStructuralEdit
{
	enum TKind
	{
		/// A Standard material becomes a NeL Material (CDocument::convertStandard): Material keeps its id
		ConvertStandard
	};
	TKind Kind;
	TNodeId Material;
	/// The edit is made again by a redo (the first time, the document told the backend before it made the command)
	bool Again;
	SStructuralEdit()
	    : Kind(ConvertStandard)
	    , Material(NoNode)
	    , Again(false)
	{
	}
};

/// What the backend of a document can do; the user interface offers an action only when its flag is
/// set and shows the reason otherwise.
struct SBackendCapabilities
{
	bool CanSave;
	QString SaveUnavailable;
	/// Rename a material (the assimp route binds materials by name, so it cannot).
	bool CanRename;
	QString RenameUnavailable;
	/// Add, remove and reorder the sub-materials of a Multi/Sub-Object.
	bool CanEditSubMaterials;
	QString SubMaterialsUnavailable;
	/// Create a new top-level NeL material.
	bool CanAddMaterial;
	QString AddMaterialUnavailable;
	/// Turn a Standard material into a NeL material.
	bool CanConvertStandard;
	QString ConvertStandardUnavailable;
	/// Edit a Standard material in place: the values the export reads of it (IBackend::canEditMaterial and
	/// canEditParam say which material and which values). Without it a Standard material is shown read-only.
	bool CanEditStandard;
	/// Choose where the NeL data of the materials is kept (IBackend::metadataStorage: a glTF model in
	/// itself or in its sidecar; the query says per model whether it can move and why not).
	bool CanChooseStorage;
	QString ChooseStorageUnavailable;
	/// Edit the NeL properties of the nodes of the scene (IBackend::canEditNodeProp says which, per node).
	bool CanEditNodeProps;
	QString NodePropsUnavailable;

	SBackendCapabilities()
	    : CanSave(false)
	    , CanRename(false)
	    , CanEditSubMaterials(false)
	    , CanAddMaterial(false)
	    , CanConvertStandard(false)
	    , CanEditStandard(false)
	    , CanChooseStorage(false)
	    , CanEditNodeProps(false)
	{
	}
};

/// Where a model keeps the NeL data of its materials (IBackend::metadataStorage, CDocument::metadataStorage):
/// in the glTF model file itself or in its sidecar.
struct SMetadataStorage
{
	/// The model has a choice to show (a backend with SBackendCapabilities::CanChooseStorage: an assimp
	/// model; a .max file holds its materials itself).
	bool Applies;
	/// The next save writes into the model file (else into the sidecar).
	bool InFile;
	/// The user may switch the place; Reason says why not.
	bool CanChoose;
	QString Reason;
	/// What to know about the place: both places hold data and the sidecar wins, the data moves on the
	/// next save, a material assignment is written into the model file whatever the place, the values of
	/// sidecar entries nobody edited that the next save replaces. Empty when there is nothing to say.
	QString Note;
	/// What of the note is about the next save or the place of the data, each with its Label; the assignments, which go
	/// into the model file at every save, are not among them.
	std::vector<SProblem> Notes;
	/// The files a save writes and what goes into each, and that it replaces values of the sidecar (the Save
	/// action's tooltip); empty when it is one file and replaces nothing.
	QString Targets;

	SMetadataStorage()
	    : Applies(false)
	    , InFile(false)
	    , CanChoose(false)
	{
	}
};

/// How the documents of a session build their shapes.
struct SDocumentOptions
{
	/// .max: build also the geometry the shape exporter writes no shape of (collision meshes, portals and
	/// clusters, nodes flagged not to export...), but for the parts of a skeleton (a bone is no surface of the
	/// scene, and a character's skeleton is hundreds of them) and the LODs of other nodes (the multi-LOD shape
	/// of the node shows them). Each shape says what it is (SDocShape::Role); the materials of the top level,
	/// the messages of the load and what the export makes of a node are those of the exported nodes either
	/// way. The window loads so (CEditorApp), so that the filter of its view (View > Show) shows and hides them
	/// without loading the file again.
	bool AllGeometryNodes;

	SDocumentOptions()
	    : AllGeometryNodes(false)
	{
	}
	bool operator==(const SDocumentOptions &o) const { return AllGeometryNodes == o.AllGeometryNodes; }
	bool operator!=(const SDocumentOptions &o) const { return !(*this == o); }
};

/// The size and modification time of a file as they were when it was read (or that it was absent), and
/// whether it could be written then. The comparison is of the content: a file made writable or read-only
/// is the same file (CDocument::writableAgain tells the first).
struct SFileStamp
{
	bool Exists;
	qint64 Size;
	qint64 Modified; ///< milliseconds since the epoch
	bool Writable;

	SFileStamp()
	    : Exists(false)
	    , Size(0)
	    , Modified(0)
	    , Writable(false)
	{
	}
	static SFileStamp of(const QString &path);
	bool operator==(const SFileStamp &o) const { return Exists == o.Exists && (!Exists || (Size == o.Size && Modified == o.Modified)); }
	bool operator!=(const SFileStamp &o) const { return !(*this == o); }
};

/// UTF-8 text of NeL (std::string) to Qt and back.
inline QString fromUtf8(const std::string &s) { return QString::fromUtf8(s.c_str(), (int)s.size()); }
inline std::string toUtf8(const QString &s)
{
	QByteArray b = s.toUtf8();
	return std::string(b.constData(), (size_t)b.size());
}

/// A parameter as the window names it ("Undo Diffuse color", the reason a control is disabled): the label of its
/// control with what heads its row, "color" for a color, the rollout of a combiner stage, the texture slot of a
/// field of a texture slot; the name of the NeL Material script for a parameter that has no control.
std::string paramLabel(const NLMTL::CParamKey &key);
/// The same for a key of the maps of a Standard material that is edited in place, whose parameters hold its Diffuse
/// map in texture slot 1 and its Specular map in texture slot 2: "Diffuse map" or "Specular map" for the enable or
/// the texmap of such a slot, "U Tiling of the Diffuse map" for a field of it, "Opacity map" for the switch of the
/// Opacity map; empty for any other key.
std::string standardMapLabel(const NLMTL::CParamKey &key);

} /* namespace NLMTLDOC */

Q_DECLARE_METATYPE(NLMTLDOC::SMaterialChange)

#endif /* NLMTLDOC_DOC_TYPES_H */

/* end of file */
