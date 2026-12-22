/**
 * \file backend.h
 * \brief The interface between a document and the code that reads, builds and writes one kind of
 * model file: .max scenes (backend_max) and the files assimp reads with their materials sidecar
 * (backend_assimp).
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

#ifndef NLMTLDOC_BACKEND_H
#define NLMTLDOC_BACKEND_H

#include <nel/misc/types_nl.h>

#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "doc_types.h"
#include "material_node.h"
#include "node_props.h"
#include "param_diff.h"
#include "particle_system.h"
#include "scene_node.h"

#include "../../nel_material/material_catalogue.h"
#include "../../nel_material/material_params.h"

namespace NL3D {
class CAnimation;
class CLightmapScene;
class CMaterial;
class CTileBank;
}

namespace NLMISC {
class CAtomicInt;
}

namespace NLPIPELINE {
class CAssetPaths;
}

namespace NLMTL {
struct SMaterialInfo;
}

namespace NLMTLDOC {

class CDocument;
class CSessionProject;

/// What a save says besides its result, a line each, whether it wrote or failed
struct SSaveNotes
{
	/// What needs attention: what was not written and why, what the edit changed besides its value, a version that has no copy, a
	/// view that could not be loaded again.
	QStringList Warnings;
	/// What became of the files: the backup written, the file the data went into, a sidecar removed.
	QStringList Files;
	/// How the parts the export does not read were kept (the Standard material under a NeL Material, the material library).
	QStringList Information;

	QStringList all() const { return Warnings + Files + Information; }
	bool isEmpty() const { return Warnings.isEmpty() && Files.isEmpty() && Information.isEmpty(); }
	void clear() { *this = SSaveNotes(); }
};

/// What a backend is given to load a file.
struct SLoadContext
{
	/// The model file, absolute, '/' separators.
	QString Path;
	/// The project of the load: it stays while the context does, also when the session takes another
	/// project meanwhile (the load of a document closed while it ran). Null for a load without a session.
	std::shared_ptr<const CSessionProject> Project;
	/// The project's graphics folder (no trailing slash) and path rules (those of Project).
	QString Graphics;
	const NLPIPELINE::CAssetPaths *AssetPaths;
	/// The particle folders of the project (the PsSourceDirectories of its build workspace), read on the thread of the window
	/// before the load; null for a load without a session, which has no workspace.
	std::shared_ptr<const SParticleFolders> ParticleFolders;
	SDocumentOptions Options;
	/// The place a model that holds NeL data in neither place starts with (IBackend::metadataStorage):
	/// the model file itself, else its sidecar (the editor's setting, setPreferredMetadataStorage).
	bool PreferStorageInFile;
	/// A .max file saved at another frame than 0 is read at frame 0 instead (CDocument::setReadAtFrame0: the scene as a
	/// build that runs the export plugin from a script exports it, PIPELINE::MAX::CScene::setGivenFrame); a file saved at
	/// frame 0 is read there either way
	bool ReadAtFrame0;
	/// What the project configuration (graphics/nel.cfg, CSession::configurationMessages) cannot give,
	/// one line each: a load tells it with the model's messages instead of applying the configuration
	/// itself (which is process-wide state; loads run in threads of their own).
	QStringList ConfigMessages;

	SLoadContext()
	    : AssetPaths(nullptr)
	    , PreferStorageInFile(false)
	    , ReadAtFrame0(false)
	{
	}
};

/// What tryRebuildShapes did.
enum TRebuildOutcome
{
	RebuildDone,
	/// Nothing could be built (the error says why).
	RebuildFailed,
	/// The build waits for state another document's load holds in its thread: nothing was done, the
	/// document asks again when a load ends (CSession::sharedBuildReleased).
	RebuildBusy
};

/// What a backend loaded; the document takes it over.
struct SLoadResult
{
	bool Ok;
	/// Why the load failed.
	QString Error;
	/// Messages about the file (the nodes carry their own).
	std::vector<SProblem> Messages;
	/// Not empty: the document opens read-only for this reason.
	QString ReadOnlyReason;
	/// The reason is the model file being read-only on disk, and nothing else: once the file can be written,
	/// a reload opens it for editing (CDocument::writableAgain).
	bool ReadOnlyOnDisk;
	/// The sidecar of an assimp file.
	QString SidecarPath;
	/// The nodes, with ids from 1 (CMaterialNode::id); TopLevel in order.
	std::vector<CMaterialNode> Nodes;
	std::vector<TNodeId> TopLevel;
	std::vector<SDocShape> Shapes;
	/// The landscape zones of the patch nodes (a .max file), the tile bank they are drawn with (null when it is
	/// not found: ZoneBankProblem says what was looked for and where).
	std::vector<SDocZone> Zones;
	/// The cells of the ligo grid the view draws for the bricks of the ligo export, of the zones above (Zones).
	std::vector<SDocLigoCell> LigoCells;
	std::shared_ptr<NL3D::CTileBank> ZoneBank;
	/// The source file the bank is made from.
	QString ZoneBankFile;
	QString ZoneBankProblem;
	/// The meshes that cast shadows on them when they are lit (SDocZoneCaster).
	std::vector<SDocZoneCaster> ZoneCasters;
	/// The particle systems the nodes place (a .max file), in the order of the nodes: each with the file of the particle
	/// folders it names and its shape, or why the view draws none.
	std::vector<SDocParticleSystem> ParticleSystems;
	/// The files the document depends on (the model, the sidecar even when it does not exist yet): the
	/// document compares their stamps before it saves.
	QStringList Files;
	/// The nodes of the scene, with ids from 1 in the order of the file (SSceneNode); SceneTopLevel the
	/// nodes at the top of the scene, in order.
	std::vector<SSceneNode> SceneNodes;
	std::vector<TSceneNodeId> SceneTopLevel;
	/// What each node of SceneNodes stores of the NeL property table, in the same order (shorter, or empty: the nodes
	/// after its end store nothing).
	std::vector<CNodePropValues> NodeProps;
	/// The materials something else than a node or a Multi/Sub-Object holds, and what holds them (the
	/// material editor's sample slots of a .max file, its scene material library, another object), one
	/// line per holder.
	std::map<TNodeId, QStringList> Holders;
	/// What holds a material once no node uses it (a material of a glTF that lost its primitives: the model file);
	/// said where nothing else does.
	std::map<TNodeId, QString> HolderWhenUnused;
	/// TopLevel is the materials of the nodes in the order of the nodes (a .max file): an assignment
	/// changes it. False: TopLevel is every material of the model, in the order of the file (an import).
	bool TopLevelFromNodes;

	/// The time the file was saved at: the time of the time slider when it was saved (a .max file;
	/// PIPELINE::MAX::CScene::fileTime); "frame 50". Empty for a file that does not store one, and for a model of
	/// another kind. The scene is shown at that time, or at frame 0 (ShownAtFrame0)
	QString TimeText;
	/// The same in ticks (4800 a second), for a file that stores it
	bool TimeKnown;
	sint32 TimeTicks;
	/// The scene is read and shown at frame 0, not at the time it was saved at (SLoadContext::ReadAtFrame0, of a file
	/// saved at another frame)
	bool ShownAtFrame0;

	SLoadResult()
	    : Ok(false)
	    , ReadOnlyOnDisk(false)
	    , TopLevelFromNodes(false)
	    , TimeKnown(false)
	    , TimeTicks(0)
	    , ShownAtFrame0(false)
	{
	}
};

/// What a rebuild of shapes is for (IBackend::rebuildShapes).
struct SRebuildRequest
{
	/// Materials that changed: every shape whose build read one of them is built again.
	std::vector<TNodeId> Materials;
	/// Scene nodes whose material changed (an assignment): the shapes they build or are a part of are built
	/// again, with the materials the document assigns now.
	std::vector<TSceneNodeId> SceneNodes;
	/// NeL properties of scene nodes that changed: what the export makes of the nodes is read again, and the shapes
	/// that depend on a changed property are built again (a node may gain a shape or lose its own).
	std::vector<TNodePropRef> NodeProps;
	/// Scene nodes whose name changed (a rename, its undo or redo): the scene the build reads takes the names of the
	/// document, what the export makes of the nodes is read again, the shapes that depend on the names are built again
	/// and the shapes of the nodes take their names.
	std::vector<TSceneNodeId> Renamed;

	bool empty() const { return Materials.empty() && SceneNodes.empty() && NodeProps.empty() && Renamed.empty(); }
};

/// One rebuilt shape: its index in the document's shapes and its new content.
typedef std::pair<int, SDocShape> TShapeUpdate;

/// What a rebuild gave (IBackend::tryRebuild).
struct SRebuildResult
{
	/// Every shape that was built again (a shape that now gives none has a NULL Shape and its SkipReason).
	std::vector<TShapeUpdate> Updates;
	/// Shapes of nodes that had none in the document (a node a changed property gives a shape of its own): the
	/// document appends them to its shapes in this order.
	std::vector<SDocShape> NewShapes;
	/// The nodes of the scene whose place in the export changed with the properties of the request: the document
	/// takes of each what the export makes of it (Export, ExportText, LodOf, Lod, InstanceGroup, ShapeProcess,
	/// PropKinds, the markers the view draws on it) and its Shapes, which count the new shapes from the end of the
	/// document's shapes.
	std::vector<SSceneNode> SceneNodes;
	/// The lights of the file were read again (properties of a light changed): the document tells it
	/// (CDocument::fileLightsChanged).
	bool FileLightsChanged;
	/// The zones of the patch nodes were read again (the name of a patch changed, which the zone export reads): the
	/// document takes Zones in place of its own and tells it (CDocument::zonesChanged).
	bool ZonesRead;
	std::vector<SDocZone> Zones;
	std::vector<SDocLigoCell> LigoCells;
	/// The markers of the scene the backend gives were read again and are others (a name of a LOD list, of a bone scale
	/// reference or of a radial pivot finds another node, or none): the document tells it (CDocument::sceneHelpersChanged).
	bool HelpersChanged;
	/// What the load said of the scene is other now (a rename gives the skeleton its root, or takes it): the document takes
	/// MessagesReplaced, the messages the backend gave before, out of its messages, adds Messages and tells it
	/// (CDocument::messagesChanged).
	bool MessagesChanged;
	std::vector<SProblem> MessagesReplaced;
	std::vector<SProblem> Messages;

	SRebuildResult()
	    : FileLightsChanged(false)
	    , ZonesRead(false)
	    , HelpersChanged(false)
	    , MessagesChanged(false)
	{
	}
};

/**
 * The lightmap scene of a document as it is when the source is made, for the lightmap preview
 * (NL3D::CLightmapScene, the standalone lightmapper's input): made on the thread of the window
 * (IBackend::lightmapSceneSource), collected on a thread of its own. It keeps what the collection
 * reads alive (the backend, a copy of the edited parameters), so the document may go meanwhile; it is
 * destroyed on the thread of the window, after the collection.
 */
class ILightmapSceneSource
{
public:
	virtual ~ILightmapSceneSource() { }
	/// Collects the scene, the receivers with the document's parameters; progress (may be empty) gets
	/// the done part, 0 to 1. False with the reason; false with an empty reason when cancel turned
	/// non-zero. Called once, from the thread of the collection.
	virtual bool collect(NL3D::CLightmapScene &scene, std::string &error, const NLMISC::CAtomicInt *cancel, const std::function<void(float)> &progress) = 0;
	/// The collection holds the shared shape build (backend_max): what waited for it runs again after
	/// it (CSession::sharedBuildReleased).
	virtual bool holdsSharedBuild() const { return false; }
	/// What the scene leaves out or assumes, for the panel; empty when nothing.
	virtual std::string limits() const { return std::string(); }
	/// After the collection, on the thread of the window: what it found wrong with the scene (textures of
	/// its materials that are not found), one line each.
	virtual std::vector<std::string> notes() const { return std::vector<std::string>(); }
};

/**
 * The textures of a lightmap scene's materials name the files the build names (bare file names, which
 * the standalone lightmapper finds through its texture search paths). The lightmapper loads the
 * transparency textures of the shadow casting materials through NLMISC::CPath, whose search paths the
 * editor leaves as they are: each name that is not a file is given the file the document's materials
 * lead to for it (known: the lower case bare name of each texture string of the document, and of the
 * file it resolves to, to that file), else the file of that name (or of its stem with png, tga, dds or
 * jpg) in the folders, the first that has it. missing receives the names found nowhere (the
 * lightmapper uses its dummy texture for them, as the tool does).
 */
void resolveLightmapSceneTextures(NL3D::CLightmapScene &scene, const std::map<std::string, std::string> &known, const std::vector<std::string> &folders,
    std::vector<std::string> &missing);
/// The files of the texture strings of a document's materials as resolveLightmapSceneTextures knows them.
void documentTextureFiles(const CDocument &document, std::map<std::string, std::string> &known);

/// A zone the zone export writes of a patch node (IBackend::zoneExportWithName).
struct SZoneWritten
{
	TSceneNodeId Node;
	/// The ligo export: the brick, which it names after the file. Empty for the direct zone process.
	QString Brick;
	/// The direct zone process: the number it gives the zone, which it takes from the name of the patch, and the name
	/// NeL has for the cell of that number ("193_EE").
	sint32 ZoneId;
	QString Cell;

	SZoneWritten()
	    : Node(NoSceneNode)
	    , ZoneId(0)
	{
	}
};

/// What the zone export of a file writes with the names its nodes have, and what it would write with one node under
/// another name (IBackend::zoneExportWithName).
struct SZoneExportByName
{
	std::vector<SZoneWritten> Now, Then;
	/// What the export says with the other name that it does not say now, in the words a load says such lines.
	QStringList Says;
};

/// What Convert to NeL Material would do with a material (CDocument::planConvertStandard): the check of the edit and the
/// edit share it, so that the edit makes what the check said.
struct SConvertPlan
{
	/// The edit is taken; Reason says why not, with the way to a NeL Material where there is one.
	bool Taken = false;
	QString Reason;
	/// The parameters the material has as a NeL Material.
	NLMTL::CMaterialParams Params;
	/// What the edit changes beside the kind of the material, a sentence each.
	QStringList Consequences;
};

/// A picture of the scene of a document for the thumbnail of its file: width x height pixels, rows from the top, three
/// bytes a pixel (red, green, blue); false with the reason when there is none (CDocument::setThumbnailSource).
typedef std::function<bool(uint width, uint height, std::vector<uint8> &rgb, QString &why)> TThumbnailSource;

class IBackend
{
public:
	virtual ~IBackend() { }

	virtual TDocumentKind kind() const = 0;
	virtual SBackendCapabilities capabilities() const = 0;

	//! \name What the view cannot show of a file of this kind, whatever the file holds of it
	//@{
	/// Why the view draws no light of the loaded file and the lighting reads none, in sentences for the user: in a
	/// file the .max converter made, the node of a light is there (with its name, its place and its stored
	/// properties) without the light itself, which the file keeps in the outputs it carries (its instance groups, its
	/// lightmap scene). Empty: the file holds its lights where the lighting reads them (a .max file, a model file
	/// with lights of its own).
	virtual QString lightsNotShown() const { return QString(); }
	/// Why the view draws no PACS primitive of the loaded file: a PACS primitive is an object of a .max file; in a
	/// file of the .max converter the node of a primitive is there without its shape and its size, which the file
	/// keeps in a block of the export, and another model file holds none. Empty: a .max file.
	virtual QString pacsPrimitivesNotShown() const { return QString(); }
	/// The markers of the scene the load reads of a file of this kind (a mask of TSceneHelperKind bits): the view filter says
	/// of the category of another marker that the view shows none for this kind of file. The default: none.
	virtual uint32 markersRead() const { return 0; }
	//@}

	/// Reads and builds the file. A revert calls it again; it then drops everything an earlier load
	/// held (the node ids start at 1 again).
	virtual bool load(const SLoadContext &context, SLoadResult &result) = 0;

	/// What the texture coordinates of the meshes of the document carry of the parameters of a material, for the
	/// sample of a material on an object of its own (CDocument::buildSampleMaterial): the crop of its maps, and
	/// their placement where the material does not export its texture matrix. A .max file builds its meshes from
	/// the parameters: both. A glTF of the .max converter holds the meshes the converter built from them: the crop,
	/// and the placement from the layout of its NeL data that has it. Another model has the coordinates of its
	/// file: neither, the default.
	virtual void meshCarries(bool &crop, bool &placement) const
	{
		crop = false;
		placement = false;
	}

	/// The material of a node that is not built from its parameters (a Standard material as the
	/// exporter builds it, the default material of an unsupported one): false when it is built from its
	/// parameters (a NeL material) or has none.
	virtual bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const
	{
		(void)id;
		(void)material;
		return false;
	}
	/// What the mesh build takes of such a material where its parameters do not hold it (a Standard material shown
	/// read-only, whose parameters are those of the material as built: no placement, no crop): the UV channel of each
	/// stage, with the placement and the crop of its map. False where the parameters hold it, or there is none.
	virtual bool fixedMaterialInfo(TNodeId id, NLMTL::SMaterialInfo &info) const
	{
		(void)id;
		(void)info;
		return false;
	}

	/// Refines the generic rebuild flags of a change (genericRebuild) for this backend's build.
	virtual uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
	{
		(void)document;
		(void)change;
		return generic;
	}

	/// Builds the shapes of the request again from the document's current parameters and material
	/// assignments; updates receives every shape that was built again (a shape that now gives none has a
	/// NULL Shape and its SkipReason). False, with the reason, when nothing could be built.
	virtual bool rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error) = 0;
	/// rebuildShapes without waiting on the thread of the window: RebuildBusy when the build would wait
	/// for state a load in another thread holds (backend_max: the shared shape build). The default never
	/// waits.
	virtual TRebuildOutcome tryRebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates,
	    QString &error)
	{
		return rebuildShapes(document, request, updates, error) ? RebuildDone : RebuildFailed;
	}
	/// tryRebuildShapes for a request that may hold changed node properties or names (SRebuildRequest::NodeProps,
	/// Renamed), which change more than the shapes the document has. The default builds the shapes of the request and
	/// leaves the nodes as they are: a backend that stores node properties or renames nodes overrides it.
	virtual TRebuildOutcome tryRebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error)
	{
		return tryRebuildShapes(document, request, result.Updates, error);
	}

	/// The particle systems of the document as they are now (read again, or their systems found not to load on the thread of
	/// the window): what the export makes of their nodes and what the load said of them, as particleSystemState decides
	/// (SRebuildResult::SceneNodes of the nodes that changed, HelpersChanged, MessagesChanged). False when nothing changed
	/// (the default: a backend without particle systems).
	virtual bool particleSystemsChanged(const CDocument &document, const std::vector<SDocParticleSystem> &systems, SRebuildResult &result)
	{
		(void)document;
		(void)systems;
		(void)result;
		return false;
	}

	/// Whether a node of the scene (a primitive of it, -1: the node's material or every primitive of it)
	/// can take a material of the document (NoNode: none), so that a save writes it; reason names what
	/// the file cannot hold. The document checked its own rules before (the node takes materials, the
	/// document takes edits). The default refuses.
	virtual bool canAssignMaterial(const CDocument &document, TSceneNodeId node, sint primitive, TNodeId material, QString *reason) const
	{
		(void)document;
		(void)node;
		(void)primitive;
		(void)material;
		if (reason)
			*reason = "This kind of model has no material assignment.";
		return false;
	}
	/// A backend of the same kind with nothing loaded, for a load beside this one: a revert loads the file
	/// into it in a thread of its own while the window keeps using this one, and the document takes it
	/// when the load is done. NULL when the backend cannot make one (the document then loads again in
	/// place, in the thread of the window).
	virtual std::unique_ptr<IBackend> newInstance() const { return std::unique_ptr<IBackend>(); }

	/// Writes the document's materials and verifies what was written by reading it back. The document
	/// checked the capabilities, the dirty state and the files on disk before. False, with the reason,
	/// when the write or the verification failed; the files on disk are then the ones from before.
	virtual bool save(const CDocument &document, QString &error) = 0;
	/// The same, with overwriteChanged when the user chose to write over files that changed on disk
	/// since the load (the document's SaveOverwrite). The default ignores it: a backend that compares
	/// the disk itself overrides this one.
	virtual bool save(const CDocument &document, bool overwriteChanged, QString &error)
	{
		(void)overwriteChanged;
		return save(document, error);
	}
	/// Whether a save can write over a file that changed on disk since the load (the user interface
	/// offers Overwrite only then).
	virtual bool canOverwriteChanged() const { return true; }
	/// What a save over a file that changed on disk does to the version on disk now, in a sentence for
	/// the user before they choose to overwrite it (whether a copy of it is kept, and where); empty when
	/// there is nothing to say.
	virtual QString overwriteConsequence() const { return QString(); }
	/// The version on disk now would be replaced without a copy (overwriteConsequence says so): what the user must see
	/// before choosing to overwrite, not only on hovering.
	virtual bool overwriteWithoutCopy() const { return false; }

	/// The file the next save writes the NeL data into: a save is refused while it is read-only on disk (the window says so
	/// before, CDocument::readOnlyFile). Empty (the default) for a backend that has none to name.
	virtual QString savedFile() const { return QString(); }
	/// After a successful save: the files that were written (the document records their new stamps).
	virtual QStringList writtenFiles() const { return QStringList(); }
	/// After a save, whether it wrote or failed: what the user should know about it besides its result, one line each, by its
	/// kind (SSaveNotes). Every backend tells it here only; the document reads it after each save
	/// (CDocument::saveNotes).
	virtual SSaveNotes saveNotes() const { return SSaveNotes(); }
	/// After a save of a file that has a thumbnail: why the backend kept it as it was in place of a picture of the scene
	/// (CDocument::thumbnailSource gave none, and why); empty when it wrote one, or for a file without a thumbnail. Information,
	/// not a problem of the save (CDocument::thumbnailNote).
	virtual QString thumbnailNote() const { return QString(); }

	//! \name What can be edited, and why not (the document asks before it takes an edit)
	//@{
	/// A material as a whole (the document's own rules were checked before).
	virtual bool canEditMaterial(const CDocument &document, TNodeId id, QString *reason) const
	{
		(void)document;
		(void)id;
		(void)reason;
		return true;
	}
	/// The range of a number of a material where it is another than the catalogue's (a Standard material
	/// has the ranges of the modelling program, not those of the NeL Material's controls); false keeps the
	/// catalogue's.
	virtual bool paramRange(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, float &minimum, float &maximum) const
	{
		(void)document;
		(void)id;
		(void)key;
		(void)minimum;
		(void)maximum;
		return false;
	}
	/// One parameter or texmap field of a material, whatever its value (for TexFieldKind: clearing
	/// the slot).
	virtual bool canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const
	{
		(void)document;
		(void)id;
		(void)key;
		(void)reason;
		return true;
	}
	/// The key list of the animation track of a texture slot coordinate (0..7, TTexMatCoord).
	virtual bool canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const
	{
		(void)document;
		(void)id;
		(void)slot;
		(void)coord;
		(void)reason;
		return true;
	}
	/// What the export of this file makes of the keys of the placement of a map (material: the material of the document the
	/// note is about, params: its parameters): the sentences of placementNote after "Animated in the file: <the keys>."
	/// (turn: keys on a turn about U or V), with what the export takes at the time of the file, whether the texture moves in the game and
	/// what to do for it to move. The default is the reading of a .max file (maxPlacementAnimationNote).
	virtual std::string placementAnimationNote(const CDocument &document, TNodeId material, const NLMTL::CMaterialParams &params, bool turn) const
	{
		(void)document;
		(void)material;
		return maxPlacementAnimationNote(params, turn);
	}
	/// Whether a save writes values a controller drives (their value at tick 0): when not, the
	/// document shows such a parameter read-only.
	virtual bool writesControllerValues() const { return false; }
	/// Whether a save would write the material with these parameters, with the document's other
	/// materials as they are; reason names what it would refuse.
	virtual bool canWriteParams(const CDocument &document, TNodeId id, const NLMTL::CMaterialParams &after, QString *reason) const
	{
		(void)document;
		(void)id;
		(void)after;
		(void)reason;
		return true;
	}
	/// The parameters as the file will hold them. A kind of file that stores a text in a form that cannot
	/// hold every character (a .max file keeps the file names of a NeL Multi Bitmap as 8-bit characters of
	/// the Windows-1252 code page, and what that cannot hold as '_') changes such a text to the text as
	/// stored, and adds one line per text in which a character was replaced. The document takes the result
	/// as the value of the edit, so that a field shows what the file holds, and tells the user.
	virtual void storedParams(const CDocument &document, TNodeId id, NLMTL::CMaterialParams &params, QStringList *replaced) const
	{
		(void)document;
		(void)id;
		(void)params;
		(void)replaced;
	}
	/// Whether a save would write the material under a new name.
	/// Whether a material may take a name: the backend's rule, as its materials are bound (by reference in a .max file,
	/// where any name the writer stores will do; by name where a sidecar binds them, whose backend refuses renames).
	virtual bool canRename(const CDocument &document, TNodeId id, const QString &name, QString *reason) const
	{
		(void)document;
		(void)id;
		(void)name;
		(void)reason;
		return true;
	}
	//@}

	//! \name The NeL properties of the nodes of the scene (SBackendCapabilities::CanEditNodeProps)
	//@{
	/// Why no node of this model takes property edits, where the kind of file stores them and this file is one whose
	/// properties its export does not read or whose place of them the editor cannot use; empty when the nodes say it
	/// each (canEditNodeProp). The document says it before any reason of a node or a row.
	virtual QString nodePropsUnavailable() const { return QString(); }
	/// Whether a save can store a property of a node (value: the value to store; NULL: the property taken out, so
	/// that the default of its row applies again); reason names what the file cannot hold. The document checked its
	/// own rules before (the row takes the value, the document takes edits).
	virtual bool canEditNodeProp(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    QString *reason) const
	{
		(void)document;
		(void)node;
		(void)prop;
		(void)value;
		if (reason)
			*reason = "This kind of model stores no NeL properties on its nodes.";
		return false;
	}
	/// Whether the nodes of one edit can store a property together, where each of them can alone (canEditNodeProp):
	/// false with the reason for nodes the place of their properties cannot tell apart (two nodes of a model whose names
	/// differ only by letter case, in a sidecar). The document asks it for the nodes an edit stores a value on.
	virtual bool canEditNodePropsTogether(const CDocument &document, const std::vector<TSceneNodeId> &nodes, QString *reason) const
	{
		(void)document;
		(void)nodes;
		(void)reason;
		return true;
	}
	/// What the node stores once an edit is made (value NULL: the property taken out), for every property the edit
	/// touches: the kind of file may store a text otherwise than it was typed (a .max file keeps it in the
	/// Windows-1252 code page, with '_' for what that cannot hold; replaced receives how many characters), keep
	/// several properties in one entry (so that storing one stores the others), or have no way to take one of them
	/// out alone. Nothing is changed by the call. False with the reason when the edit cannot be stored.
	virtual bool nodePropEdit(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    std::vector<std::pair<NLSCENEPROPS::TNodeProp, SNodePropState>> &after, uint *replaced, QString *reason) const
	{
		after.clear();
		if (replaced)
			*replaced = 0;
		return canEditNodeProp(document, node, prop, value, reason);
	}
	/// The document changed these properties of its nodes (a command done or undone): the backend brings what a
	/// save writes in step with CDocument::nodeProps.
	virtual void nodePropsChanged(const CDocument &document, const std::vector<TNodePropRef> &changed)
	{
		(void)document;
		(void)changed;
	}
	/// What an export of this file does not make of a change of the property on the node, in a sentence for the
	/// user (a glTF of the .max converter holds outputs built at the conversion, which a change of some rows does
	/// not reach); empty when the export honours the change as it does in a .max file.
	virtual QString nodePropNote(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const
	{
		(void)document;
		(void)node;
		(void)prop;
		return QString();
	}
	/// What the export makes of the property's current value on the node, in a sentence for the user, where the export follows
	/// a change of the row but its value has a consequence the row does not show (the texture animation of the material a node
	/// shows does not play while its Export animated materials is off); empty when there is nothing to say. A channel apart
	/// from nodePropNote, which says what the export does not follow of a change.
	virtual QString nodePropConsequence(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const
	{
		(void)document;
		(void)node;
		(void)prop;
		return QString();
	}
	//@}

	//! \name The names of the nodes of the scene
	//@{
	/// Whether a save can write a new name of a node (name NULL: whether the node takes a new name at all); reason says
	/// why not, in the words of an artist. The document checked its own rules before (the name is not empty, no other node
	/// has it, the files the export names after the node can have it). The default refuses.
	virtual bool canRenameNode(const CDocument &document, TSceneNodeId node, const QString *name, QString *reason) const
	{
		(void)document;
		(void)node;
		(void)name;
		if (reason)
			*reason = "This kind of model does not rename its nodes in the editor.";
		return false;
	}
	/// The document changed the names of these nodes (a rename done or undone): the backend brings what a save writes in
	/// step with SSceneNode::Name.
	virtual void nodeNamesChanged(const CDocument &document, const std::vector<TSceneNodeId> &nodes)
	{
		(void)document;
		(void)nodes;
	}
	/// The nodes whose export names a node by its name without a NeL property that holds the name: the meshes it is a
	/// morph target of (the export names the blend shape of their shape and its animation track after the target node).
	/// A rename says so (CDocument::renameSceneNode). None by default.
	virtual std::vector<TSceneNodeId> morphTargetUsers(const CDocument &document, TSceneNodeId node) const
	{
		(void)document;
		(void)node;
		return std::vector<TSceneNodeId>();
	}
	/// What the zone export of the file writes of its patch nodes with the names the document gives them, and what it
	/// would write with one node under another name. The direct zone process takes the number of the zone from the name
	/// of the patch it writes and leaves out a patch whose name gives none, and each zone process leaves out a patch
	/// named as a marker of the ligo export: a rename says the difference (CDocument::renameSceneNode). False with the
	/// reason when the export cannot be asked. The default has no zone export: nothing is written either way.
	virtual bool zoneExportWithName(const CDocument &document, TSceneNodeId node, const QString &name, SZoneExportByName &zones, QString *reason) const
	{
		(void)document;
		(void)node;
		(void)name;
		(void)reason;
		zones = SZoneExportByName();
		return true;
	}
	//@}

	//! \name Edits that change the objects of the file (SBackendCapabilities::CanConvertStandard)
	//@{
	/// What Convert to NeL Material would do with a Standard material in this kind of file. The document checked its own
	/// rules and filled the plan with what it does itself (the edit is taken, the material keeps the parameters it is shown
	/// with); the backend refuses the edit with the reason, or gives the parameters the material has as a NeL Material of its
	/// file and what the edit changes there. Nothing is changed by the call. The default leaves the plan as it is.
	virtual void planConvertStandard(const CDocument &document, TNodeId id, SConvertPlan &plan) const
	{
		(void)document;
		(void)id;
		(void)plan;
	}
	/// The document makes a structural edit (done) or takes back the last one it made: the backend brings what a save writes
	/// in step. It is called before the document changes, the material of the edit being as it is before the edit is made and
	/// as it is before it is taken back. False with the reason when the backend does not follow: a conversion is then not
	/// made (CDocument::convertStandard), and nothing was changed; a redo (SStructuralEdit::Again) or an undo it does not
	/// follow is one it keeps (structureError), and the document stays as it was. The default has nothing to follow.
	virtual bool structureChanged(const CDocument &document, const SStructuralEdit &edit, bool done, QString *error)
	{
		(void)document;
		(void)edit;
		(void)done;
		(void)error;
		return true;
	}
	/// Why the backend takes no further edit and no save of the document: its copies of the file no longer agree on the
	/// edits in effect (a redo or an undo it did not follow, objects of an edit that could not be taken out again), with
	/// the remedy, a reload of the file. Empty while they agree; a load clears it. The default has none.
	virtual QString structureError() const
	{
		return QString();
	}
	//@}

	//! \name Where the NeL data of the materials is kept (SBackendCapabilities::CanChooseStorage)
	//@{
	/// The place the next save writes the NeL data of the materials to, whether the user can move it to
	/// the other place and the reason when not, and what to know about it (SMetadataStorage). Applies is
	/// false for a backend without the capability; the document adds its own rules (loaded, read-only).
	virtual SMetadataStorage metadataStorage() const { return SMetadataStorage(); }
	/// Writes the data into the model file (inFile) or into the sidecar from the next save on. The
	/// document's command calls it after metadataStorage() allowed the move, and again to undo it (back
	/// to the place the data is in on disk, which is always allowed). False, with the reason, when the
	/// backend cannot.
	virtual bool setMetadataStorage(bool inFile, QString *reason)
	{
		(void)inFile;
		if (reason)
			*reason = "This model has no choice of where its NeL data is kept.";
		return false;
	}
	//@}

	/// Save As glTF of a model this backend writes as a glTF itself (a glTF or a .glb: a copy of it): the model at target
	/// (absolute, '/' separators, the format of the model's file) with the NeL data of its materials in their own extras,
	/// as a save into the model file writes it (the edited materials, the entries of the sidecar, the data the file holds),
	/// and the materials of the primitives as the document assigns them. The model file, its sidecar and the backend stay
	/// as they are. written receives the files written (target first), notes what to know about the copy. False, with the
	/// reason, when nothing was written. The default refuses.
	virtual bool writeGltfCopy(const CDocument &document, const QString &target, QStringList &written, SSaveNotes &notes, QString &error)
	{
		(void)document;
		(void)target;
		written.clear();
		notes.clear();
		error = "This kind of model is not written as a glTF by the editor.";
		return false;
	}

	/// The lightmap scene of the document for the lightmap preview (ILightmapSceneSource), with self the
	/// document's ownership of this backend, which the source keeps while it collects. NULL with the reason
	/// when the model gives none (a kind of file that carries no lightmap scene, nothing loaded).
	virtual std::unique_ptr<ILightmapSceneSource> lightmapSceneSource(const CDocument &document, const std::shared_ptr<IBackend> &self,
	    QString &reason) const
	{
		(void)document;
		(void)self;
		reason = "This kind of model carries no lightmap scene.";
		return std::unique_ptr<ILightmapSceneSource>();
	}

	/// The default animation of a shape (SDocShape::HasAnimation) as the game plays it: the tracks the
	/// shape process writes for its node. NULL when it has none; the caller owns it. Called on the thread
	/// of the window, while an animation plays: it waits for nothing (the .max backend gives what its
	/// load read).
	virtual NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const
	{
		(void)document;
		(void)shape;
		return nullptr;
	}
};

/// The backend for a model file by its extension: .max, or one the assimp importer reads. NULL, with
/// the reason, for any other file or when the editor was built without that backend.
std::unique_ptr<IBackend> createBackend(const QString &path, QString *error = nullptr);

/// The kind a file would open as; false for a file that is not a model file.
bool modelFileKind(const QString &path, TDocumentKind &kind);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_H */

/* end of file */
