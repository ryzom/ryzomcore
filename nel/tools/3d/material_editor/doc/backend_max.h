/**
 * \file backend_max.h
 * \brief The backend of .max files: the scene through the .max library, the shapes through the shape
 * exporter's in-memory build (MAXSHAPE::buildSceneShapes, skinned meshes rigid, lightmaps with the
 * normal shader), the NeL materials through the exporter's extraction into their script-level
 * parameters. Rebuilds give the build the edited parameters (MATBUILD::IMaterialParamsSource).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Saving writes the document's materials into the .max file through CMaxMaterialWriter
 * (max_writer.h): the file's image as it was loaded is parsed again, every NeL material whose
 * parameters differ from it is written (materials by storage index), the file is saved through the
 * library's PIPELINE::MAX::CMaxDocument (temporary file, verify, backup <name>.max.bak, a read-only
 * file refused), and then every material of the saved file is read again with the exporter's
 * extraction and compared with the document; a difference puts the file back as it was and fails
 * the save. A save refuses a file that changed on disk since it was loaded or last saved, compared
 * again just before the file is replaced, unless the user chose to overwrite it: the edits are
 * applied to the file as it was loaded, never to another program's version of it, so overwriting
 * writes that over the changed file. The capability queries (IBackend's and the ones below) tell
 * before an edit what a save can write, per material and per parameter, with the reason; the
 * document takes no edit a save would refuse. Loads (in threads of their own), rebuilds and saves take
 * turns on the shape build's shared state (the database root, the cached referenced scenes); on the
 * thread of the window a rebuild or a save never waits for a load that holds it: the rebuild is queued
 * (tryRebuildShapes is busy) and the save refused with the reason.
 *
 * Convert to NeL Material is the one edit that adds objects to the file (PIPELINE::MAX::BUILTIN::CNelMaterial::makeOver:
 * a NeL Material with its nine parameter blocks over the Standard material, which every node, slot and list that
 * held it then holds). The backend holds the file three times: the scene the view builds from, the file as loaded
 * for the queries, and the parse of a save. An object added must have the same storage index in all three, so the
 * backend keeps the conversions in effect in the order they were made (an undo takes the last one off), and the
 * one library function makes them in that order: in the file as loaded when the edit is made, in the scene of the
 * view at its next rebuild, in the parse of a save before the values are written. Each parse is held against the
 * record of the first (CNelMaterial::sameOver): a parse that takes the edit otherwise refuses it, and says that
 * the editor's own state is inconsistent. The material of the document keeps its id; its object is the Standard
 * material until it is converted and the NeL Material while the conversion is in effect (storageIndex).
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

#ifndef NLMTLDOC_BACKEND_MAX_H
#define NLMTLDOC_BACKEND_MAX_H

#include <nel/misc/types_nl.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/material.h>
#include <nel/3d/point_light_named.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "backend.h"

#include "../../pipeline_max/builtin/control_keyframer.h"
#include "../../pipeline_max/builtin/nel_mtl.h"
#include "../../pipeline_max_export_common/max_load.h"
#include "../../pipeline_max_export_common/max_scene.h"
#include "../../pipeline_max_export_common/node_props.h"
#include "../../pipeline_max_export_shape/material_build.h"

namespace PIPELINE {
namespace MAX {
class CScene;
class CSceneClassContainer;
class CMaxDocument;
}
}

namespace MAXSHAPE {
struct SSceneShapes;
struct SBuiltShape;
struct SSceneNodes;
}

namespace NLMTLDOC {

class CMaxMaterialWriter;

/// In words, what a warning of the mesh evaluation says is left out (MAXSHAPE::SBuiltShape::EvalWarnings: "modifier:<class id>",
/// "modifier:bend", "shape-class:<class id>", "primitive:<class id>", "morpher:autoload", ...): "a setting of its Box object".
/// className gives the name of a class by its id. Empty for a warning that is about no part of the object.
QString evalWarningText(const std::string &warning, const std::function<QString(const std::string &)> &className);

class CMaxBackend : public IBackend, public MATBUILD::IMaterialParamsSource
{
public:
	/// A light node of the scene as the load read it, for the File set of the view's lighting: the
	/// lightmap decode of the shape exporter (LMSCENE::convertLightmapLight) and the export switches of
	/// the node.
	struct SFileLight
	{
		std::string Name;
		/// The node of the scene (CDocument::sceneNode).
		TSceneNodeId Node = NoSceneNode;
		/// Where the node is, in the space of the shapes: also for a light the decode did not read.
		NLMISC::CVector Position = NLMISC::CVector::Null;
		/// The light looks at a target node, which is there.
		bool HasTarget = false;
		NLMISC::CVector Target = NLMISC::CVector::Null;
		/// The decode read the light; Light holds nothing otherwise.
		bool Decoded = false;
		/// A light the lightmap decode did not read that the instance group export writes (an omni or a spot checked
		/// for realtime): as that export reads it (LMSCENE::convertRealtimeLight), for the handles the view draws on it.
		bool RealtimeDecoded = false;
		NL3D::CPointLightNamed RealtimeLight;
		/// Checked for realtime, for lightmaps, marked as the sun.
		bool Realtime = true;
		bool Lightmapped = true;
		bool Sun = false;
		NL3D::CLightmapLight Light;
	};

	/// A PACS primitive of the scene the PACS primitive export can read, as that export places it
	/// (MAXSCENE::pacsPrimitive, which the export calls), for the view, which draws it over the scene.
	struct SPacsPrimitive
	{
		TSceneNodeId Node = NoSceneNode;
		MAXSCENE::SPacsPlacement Placement;
	};

	/// No object of the scene (a node without material).
	static const uint32 NoStorageIndex = 0xffffffff;

	CMaxBackend();
	/// The PACS primitives of the scene as its load read them.
	const std::vector<SPacsPrimitive> &pacsPrimitives() const { return m_PacsPrimitives; }
	/// The markers of the scene as its load read them (the nodes with SSceneNode::Helpers, each at its place).
	const std::vector<SSceneHelper> &sceneHelpers() const { return m_SceneHelpers; }
	/// How many times the markers were read (readSceneHelpers): the load, and each rebuild with an edit that can change them.
	uint sceneHelperReads() const { return m_SceneHelperReads; }
	~CMaxBackend() override;

	TDocumentKind kind() const override { return DocumentMax; }
	SBackendCapabilities capabilities() const override;
	/// Every marker of the scene (readSceneHelpers, describeSceneNodes).
	uint32 markersRead() const override { return ~(uint32)0; }
	bool load(const SLoadContext &context, SLoadResult &result) override;
	bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const override;
	bool fixedMaterialInfo(TNodeId id, NLMTL::SMaterialInfo &info) const override;
	void meshCarries(bool &crop, bool &placement) const override
	{
		crop = true;
		placement = true;
	}
	uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const override;
	/// The shapes are built from the loaded scene with the document's assignments put into its nodes first
	/// (under the shared build): the build reads them as it reads a saved file.
	bool rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error) override;
	/// Busy while a load in another thread holds the shared build (it does not wait for it).
	TRebuildOutcome tryRebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates,
	    QString &error) override;
	/// What the writer can write for the node (CMaxMaterialWriter::nodeMaterialWritable): primitives are
	/// not a part of a .max node.
	bool canAssignMaterial(const CDocument &document, TSceneNodeId node, sint primitive, TNodeId material, QString *reason) const override;
	std::unique_ptr<IBackend> newInstance() const override { return std::unique_ptr<IBackend>(new CMaxBackend()); }
	/// Refused, with the reason, while a load in another thread holds the shared build (the save loads
	/// the saved file for the view with it): it does not wait for it.
	bool save(const CDocument &document, QString &error) override;
	bool save(const CDocument &document, bool overwriteChanged, QString &error) override;
	bool canOverwriteChanged() const override { return true; }
	/// The backup a save keeps: a <file>.bak that is a complete file is kept as it is, so the version on
	/// disk now has no copy; without one (or with one that is not complete) the version on disk now
	/// becomes the backup.
	QString overwriteConsequence() const override;
	bool overwriteWithoutCopy() const override;
	/// From the animation the load read (in its thread, under the shared build; a save reads it again):
	/// no lock, the scene is not read.
	NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const override;
	/// The scene the shape exporter's --lm-scene writes for the file (MAXSHAPE::collectLightmapScene),
	/// with the edited parameters of the document as they are now: collected under the shared shape
	/// build, in the thread of the caller.
	std::unique_ptr<ILightmapSceneSource> lightmapSceneSource(const CDocument &document, const std::shared_ptr<IBackend> &self,
	    QString &reason) const override;
	QString savedFile() const override { return m_Context.Path; }
	QStringList writtenFiles() const override { return m_Written; }
	SSaveNotes saveNotes() const override { return m_SaveNotes; }
	QString thumbnailNote() const override { return m_ThumbnailNote; }
	bool canEditMaterial(const CDocument &document, TNodeId id, QString *reason) const override;
	bool canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const override;
	bool canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const override;
	bool paramRange(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, float &minimum, float &maximum) const override;
	bool writesControllerValues() const override { return true; }
	bool canWriteParams(const CDocument &document, TNodeId id, const NLMTL::CMaterialParams &after, QString *reason) const override;
	void storedParams(const CDocument &document, TNodeId id, NLMTL::CMaterialParams &params, QStringList *replaced) const override;
	bool canRename(const CDocument &document, TNodeId id, const QString &name, QString *reason) const override;
	/// The NeL properties of a node are entries of the application data of the node, written as the NeL scripts
	/// write them (NODEPROPS::CMaxNodeProps): every row but the two a .max file has no entry for.
	bool canEditNodeProp(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    QString *reason) const override;
	/// The edit is made on the node of the file as loaded, read back and taken out again: what the document shows is
	/// what the writer of the file stores (a text in the code page of the file, the eight properties of the
	/// accelerator entry together).
	bool nodePropEdit(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    std::vector<std::pair<NLSCENEPROPS::TNodeProp, SNodePropState>> &after, uint *replaced, QString *reason) const override;
	/// The nodes of the file as loaded take the entries of the document's values: an entry whose properties are all
	/// as the file was loaded gets the bytes it was loaded with, so that undoing an edit leaves the file as it was.
	void nodePropsChanged(const CDocument &document, const std::vector<TNodePropRef> &changed) override;
	/// The texture animation of the materials a node shows (a NeL Material that exports its texture matrix, with keys on an
	/// offset, a tiling or the W angle of a map): on Export animated materials, that it does not play on the node while the
	/// switch is off, and that the shape process writes no animation of the node while Allow automatic animation is off (or
	/// the node is flagged not to export, or a collision mesh). Empty for another row, and when nothing is animated.
	QString nodePropConsequence(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const override;
	/// On Export animated materials of a level of a multi-LOD shape (a LOD node): the shape process animates the shape from the
	/// node with the LOD list alone, with the tracks of the materials it shows, by their names, so the texture animation of a
	/// material of the level that none of those names does not play, whatever the row says. Empty otherwise.
	QString nodePropNote(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const override;
	/// The reading of a .max file, and for a material with an exported texture matrix the levels of multi-LOD shapes that show it
	/// where its texture does not move (the material of none of the nodes with their LOD lists has its name).
	std::string placementAnimationNote(const CDocument &document, TNodeId material, const NLMTL::CMaterialParams &params, bool turn) const override;
	/// The properties and the names of the request are put into the scene the build reads, the shapes that depend on them
	/// are built again (a node may gain a shape or lose its own), the shapes of a renamed node take its name, and what the
	/// export makes of every node is read again.
	TRebuildOutcome tryRebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error) override;
	/// The name of a node is its name chunk, which the library writes as it is given (CNodeImpl::setUserName): refused for a
	/// file the editor does not save, a node that was not read, a name the library does not take. A node whose stored name
	/// is no text (a NUL in it, a half of a pair of UTF-16 code units) takes a name as any other: the document shows what
	/// the stored name reads as, the file keeps it as it is stored until the node is renamed, and the undo of that rename
	/// puts its code units back (m_NameUnits).
	bool canRenameNode(const CDocument &document, TSceneNodeId node, const QString *name, QString *reason) const override;
	/// The nodes of the file as loaded take the names of the document (a save writes the name of every node that the
	/// document names otherwise than the file as loaded), and the scene of the view takes them at the next rebuild.
	void nodeNamesChanged(const CDocument &document, const std::vector<TSceneNodeId> &nodes) override;
	/// The nodes whose object has a morph modifier with the node among its targets, as the shape and animation exports
	/// find the targets of a mesh.
	std::vector<TSceneNodeId> morphTargetUsers(const CDocument &document, TSceneNodeId node) const override;
	/// Convert to NeL Material in a .max file: whether the file takes it (a Standard material the editor edits in place,
	/// which a node or a slot of a Multi/Sub-Object holds and nothing holds that the edit does not change; a file that
	/// stores no other definition of the NeL Material script than the one the editor writes), the parameters the script
	/// gives a material it brings up from a Standard material (NLMTL::standardToNelParams), and what changes: what takes
	/// the NeL Material, a sample slot of the program's material editor that goes on showing the Standard material, the
	/// alpha, the Specular map, a value a controller drives.
	void planConvertStandard(const CDocument &document, TNodeId id, SConvertPlan &plan) const override;
	/// A conversion made or the last one taken back: the file as loaded takes it (the queries then answer for the NeL
	/// Material, or for the Standard material again), the scene of the view at its next rebuild.
	bool structureChanged(const CDocument &document, const SStructuralEdit &edit, bool done, QString *error) override;
	/// The first of the states the backend cannot go on from (m_StructureErrors): a redo or an undo the file as loaded did not
	/// take, objects of a conversion that could not be taken out of the file as loaded or of the scene of the view.
	QString structureError() const override;
	/// The zone exporter's library is run on the file as loaded, which has the names and the properties of the document:
	/// as it is, then with the node under the other name, which it is given back after the run.
	bool zoneExportWithName(const CDocument &document, TSceneNodeId node, const QString &name, SZoneExportByName &zones, QString *reason) const override;

	/// A hook for the tests alone, which the editor never sets: called by load() while it holds the shared build's
	/// lock, after the file was read (NULL: none). It lets a test hold a load at that point.
	static void setLoadHookForTests(void (*hook)());
	/// A hook for the tests alone, which the editor never sets: called before a conversion is made in a parse of the file
	/// (parse 0: the file as loaded, 1: the scene of the view, 2: the parse of a save), with the scene of that parse. It
	/// lets a test make one parse differ from the others.
	static void setConversionHookForTests(void (*hook)(PIPELINE::MAX::CScene *scene, int parse));

	// MATBUILD::IMaterialParamsSource: the current parameters of an edited NeL material during a rebuild
	const NLMTL::CMaterialParams *materialParams(PIPELINE::MAX::CSceneClass *mtl) const override;

	/// The material scene object of a node (NULL for an unknown id).
	PIPELINE::MAX::CSceneClass *sceneMaterial(TNodeId id) const;
	/// The loaded scene; valid as long as the backend (a save loads the saved file into it again). Only
	/// under the shared shape build: its XRefs resolve through the process-wide cache of referenced
	/// scenes, which a load, a rebuild or a lightmap collection in another thread fills and drops.
	PMAXLOAD::SLoadedMax &scene() { return m_Scene; }
	/// The light nodes of the scene in storage order (XRefs resolved), read by the load in its thread
	/// under the shared shape build: the thread of the window takes them as data. False with the reason
	/// when the load did not read them.
	bool fileLights(std::vector<SFileLight> &lights, std::string &error) const;
	/// The storage index of a node's material in the file (the same in every load of it); false for
	/// an id the load did not make. A material's id is its storage index + 1.
	bool storageIndex(TNodeId id, uint32 &index) const;
	/// The storage index of a node of the scene; false for an id the load did not make.
	bool sceneNodeStorageIndex(TSceneNodeId id, uint32 &index) const;
	/// How long the last load took to read the scene's nodes and the materials no node uses, in seconds
	/// (what the Scene panel costs a load).
	double sceneReadSeconds() const { return m_SceneReadSeconds; }
	/// The materials the document assigns, by the storage index of the node (the material's storage
	/// index, or NoStorageIndex for none), for every node of the scene.
	std::map<uint32, uint32> assignmentsByIndex(const CDocument &document) const;
	/// Puts assignments into the nodes of the loaded scene, which the shape build and the lightmap scene
	/// collection read (only under the shared shape build); the nodes whose material changed go to changed
	/// when it is given.
	void putAssignments(const std::map<uint32, uint32> &assignments, std::vector<PIPELINE::MAX::BUILTIN::INode *> *changed = nullptr);

	// -----------------------------------------------------------------------------------------
	// What a save can write (CMaxMaterialWriter on the file as loaded), with the reason when not

	/// A NeL material of the document as a whole.
	bool materialWritable(TNodeId id, QString *reason = nullptr) const;
	/// One parameter or texmap field of a NeL material (for TexFieldKind: clearing the slot).
	bool paramWritable(TNodeId id, const NLMTL::CParamKey &key, QString *reason = nullptr) const;
	/// A texmap kind in a texture slot (0..7).
	bool texMapKindWritable(TNodeId id, uint slot, NLMTL::TTexMapKind kind, QString *reason = nullptr) const;
	/// The keys of an animated texture matrix coordinate.
	bool trackWritable(TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason = nullptr) const;
	/// The name of a NeL material or a Multi/Sub-Object.
	bool nameWritable(TNodeId id, QString *reason = nullptr) const;
	/// Every change of the document (against the file as loaded) that a save cannot write, one line
	/// each naming the material and the value; empty when a save would write them all.
	QStringList unwritableChanges(const CDocument &document) const;

private:
	/// A node as the load made it, for telling structural changes.
	struct SLoadedNode
	{
		TNodeKind Kind;
		QString Name;
		std::vector<SSubSlot> SubSlots;
	};

	/// A NeL Material made over a Standard material of the file (CDocument::convertStandard) that is in effect.
	struct SConversion
	{
		TNodeId Material = NoNode;
		/// The edit as the file as loaded took it: the storage indexes of the two materials and of the objects added, the
		/// class index, what held the material. Every other parse of the file takes it the same way.
		PIPELINE::MAX::BUILTIN::CNelMaterial::SOver Record;
		/// The material the export's Standard path built of it for the view, which comes back when the edit is taken off,
		/// and whether that path alpha tested it.
		bool HadFixed = false;
		NL3D::CMaterial Fixed;
		bool AlphaTested = false;
		/// A save of this session wrote it.
		bool Saved = false;
	};
	/// What CNelMaterial::canMakeOver says of a material in the file as loaded.
	struct SOverCheck
	{
		bool Ok = false;
		std::string Why;
		PIPELINE::MAX::BUILTIN::CNelMaterial::SOver Plan;
	};

	void freeScene();
	void mapNodes(PIPELINE::MAX::CSceneClassContainer *container);
	/// The storage index a material has in a parse of the file that holds the given conversions: the one it was loaded
	/// with, or that of its NeL Material. False for an id the load did not make.
	bool indexIn(const std::vector<SConversion> &has, TNodeId id, uint32 &index) const;
	/// The materials of the nodes by storage index (assignmentsByIndex), in a parse that holds the given conversions: as
	/// the document assigns them, or (document NULL) as the file was loaded.
	std::map<uint32, uint32> assignmentsIn(const CDocument *document, const std::vector<SConversion> &has) const;
	const SConversion *conversionOf(TNodeId id) const;
	/// The Standard material at a storage index of the file as loaded; NULL when there is none.
	PIPELINE::MAX::BUILTIN::CStdMat2 *loadedStandard(uint32 index) const;
	const SOverCheck &overCheck(TNodeId id, uint32 index, int specular) const;
	/// Makes a conversion in a parse of the file as its record says, and holds what the parse did against the record:
	/// false with why, the parse as it was (asBefore false: what was made could not be taken out again).
	static bool makeConversion(PIPELINE::MAX::CScene *scene, PIPELINE::MAX::CClassDirectory3 *classDirectory, PIPELINE::MAX::CConfig *config,
	    const SConversion &conversion, int parse, QString &why, bool &asBefore);
	/// The file as loaded changed its objects: the writer of the queries is made again, what was checked is forgotten.
	void loadedStructureChanged();
	/// Whether the scene of the view holds other conversions than those in effect.
	bool sceneConversionsPending() const;
	/// Brings the scene of the view in step with the conversions in effect (under the shared build): those it has and
	/// that are no longer in effect are taken off, the others made in their order, with the nodes holding the materials
	/// the file was loaded with, as the parse the edit was first made in has them. False with the reason: the scene then
	/// holds what it could take.
	bool syncSceneConversions(const CDocument &document, QString &error);
	/// The structural changes and the values the writer cannot write; with apply the values are
	/// written into the writer's document. With overrideId, that material is taken with
	/// overrideParams instead of its parameters in the document.
	void collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, SSaveNotes &notes,
	    TNodeId overrideId = NoNode, const NLMTL::CMaterialParams *overrideParams = nullptr) const;
	bool saveLocked(const CDocument &document, bool overwriteChanged, QString &error);
	/// rebuildShapes, tryRebuildShapes and tryRebuild: wait for the shared build, or Busy when it is held.
	TRebuildOutcome rebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error, bool wait);
	/// The node of a scene node in the file as loaded (m_Loaded), which carries the entries a save writes; NULL for
	/// an id the load did not make, and when the file is not loaded for writing.
	PIPELINE::MAX::BUILTIN::CNodeImpl *writtenNode(TSceneNodeId id) const;
	/// What the last build of each node gave (m_NodeBuilds), from the result of a build of some nodes.
	void recordBuilds(const MAXSHAPE::SSceneShapes &shapes);
	/// The levels of a built multi-LOD shape: the scene node, the distance and whether it is a coarse mesh of each slot.
	std::vector<SDocLodLevel> lodLevelsOf(const MAXSHAPE::SBuiltShape &built) const;
	/// Whether the build gives a node a shape of its own, as the load chose the nodes it builds: every node the shape
	/// process writes, and with SDocumentOptions::AllGeometryNodes the rest of the geometry but the LODs of other nodes
	/// and the parts of a skeleton. A node that is not built has its shape emptied by a rebuild.
	bool buildsShape(PIPELINE::MAX::BUILTIN::INode &node, const MAXSHAPE::SSceneNodes &nodes) const;
	/// Every node of the scene as document data, from the scene as it is and from m_NodeBuilds (under the shared
	/// build): the load, and a rebuild after properties of nodes changed.
	void describeSceneNodes(std::vector<SSceneNode> &out);
	/// The same, with the references by name of the nodes as nodeNameReferences gives them now.
	void describeSceneNodes(std::vector<SSceneNode> &out, const std::vector<NLSCENEPROPS::SNodeNameReference> &refs);
	/// What the thread of the window takes as data from the scene, read under the shared build (the load,
	/// the reload of a save): the light nodes and the default animations of the shapes.
	void readSceneData();
	/// The light nodes of readSceneData alone (m_FileLights): also after an edit of the properties of a light.
	void readFileLights();
	/// The PACS primitives of readSceneData (m_PacsPrimitives): those the PACS primitive export can read.
	void readPacsPrimitives();
	/// The markers of readSceneData (m_SceneHelpers): the cameras, the dummies and the targets the editor can place, and
	/// the bones of the skeleton (m_SkeletonBones).
	void readSceneHelpers();
	/// The same, with the references by name of the nodes as nodeNameReferences gives them now.
	void readSceneHelpers(const std::vector<NLSCENEPROPS::SNodeNameReference> &refs);
	uint m_SceneHelperReads = 0;
	/// Whether a rebuild of these properties can change the markers: a LOD list, a radial pivot, the bone scale rows, and the rows
	/// that make a node an instance of an instance group with another shape (readInstances). A rename can too, and a node whose
	/// shape became a multi-LOD shape or no longer is, or that gives a shape now or no longer.
	static bool markersFollow(const std::vector<TNodePropRef> &props);
	/// What getNodeTM does not read of the transforms of the editor's own reads of the scene (the lights of the file, the PACS
	/// primitives, the places of the markers and of the particle systems), as warnings of the load, once per node and gap, with
	/// what to do: the sink of the
	/// caches of those reads (their gaps go nowhere else). Emptied at the start of a load, said with it.
	class CTransformGapMessages : public MAXSCENE::ITransformGapSink
	{
	public:
		void transformGap(const MAXSCENE::STransformGap &gap) override;
		/// A value of the scene the file does not give at the time it was saved at, which left out what a read was placing
		/// (PIPELINE::MAX::BUILTIN::EValueAtTime): an error, said once, with the node where the error names it
		void valueAtTime(const PIPELINE::MAX::BUILTIN::EValueAtTime &e);
		std::vector<SProblem> Problems;
		/// Of each error of valueAtTime that names a node: its place in Problems, the node, and the error without the node (the
		/// load says it once with the error of the shape of the node where that is the same, readSceneData's caller)
		struct STimeError
		{
			size_t Problem;
			std::string Node;
			std::string Error;
		};
		std::vector<STimeError> TimeErrors;

	private:
		std::set<std::string> m_Said;
	};
	CTransformGapMessages m_TransformGaps;
	/// The skeleton the skeleton export writes (m_SkeletonBones, m_SkeletonRoot), by the walk that export calls
	/// (PMAX_RIG::walkSkeleton), under the shared build: the load before the nodes are described, the reload of a save, and
	/// a rebuild with a rename (the root is the node named Bip01).
	void readSkeleton();
	/// What the load says of the nodes named as parts of a skeleton in a file without the one root the skeleton export starts
	/// from (no node named Bip01, or several), from the nodes as describeSceneNodes describes them.
	std::vector<SProblem> skeletonMessages(const std::vector<SSceneNode> &nodes) const;
	/// What it said last (the load, then a rebuild with a rename), which a rebuild that reads the skeleton again replaces.
	std::vector<SProblem> m_SkeletonMessages;
	/// The instances of instance groups and the particle systems of the scene (m_InstanceMarks, m_InstanceProblems,
	/// m_ParticleFiles), asked of the functions the instance group export calls (MAXSCENE::isInstanceGroupInstance,
	/// instanceShapeName, isParticleSystemObject, particleSystemFile), under the shared build: beside readSkeleton.
	void readInstances();
	/// The nodes of the scene as document data (load, under the shared build).
	void readSceneNodes(SLoadResult &result, const MAXSHAPE::SSceneShapes &shapes);
	/// The zones of the patch nodes, built by the zone exporter's library as the zone process builds them; what
	/// the export makes of each patch node for readSceneNodes.
	void readZones(SLoadResult &result);

	PMAXLOAD::SLoadedMax m_Scene;
	std::vector<SFileLight> m_FileLights;
	std::vector<SPacsPrimitive> m_PacsPrimitives;
	std::vector<SSceneHelper> m_SceneHelpers;
	/// A bone of the skeleton the skeleton export writes: its node, its father among the bones (-1: the root) and its place
	/// in the scene (PMAX_RIG::Bone::WorldTM).
	struct SSkeletonBone
	{
		TSceneNodeId Node = NoSceneNode;
		sint32 Father = -1;
		NLMISC::CVector Position = NLMISC::CVector::Null;
	};
	std::vector<SSkeletonBone> m_SkeletonBones;
	/// The scene has the node the skeleton export starts from: the one node named Bip01, at any depth.
	bool m_SkeletonRoot = false;
	/// Several nodes are named Bip01, so the skeleton export writes nothing of the file: how many, which, and the remedy
	/// (empty otherwise).
	QString m_SkeletonSeveral;
	/// The walk of the skeleton met a value the file does not give at the time it was saved at, on which the skeleton
	/// export fails: the error (PIPELINE::MAX::BUILTIN::EValueAtTime), empty otherwise. No skeleton is shown then.
	QString m_SkeletonTimeError;
	/// The places of the nodes of the trees outside that skeleton whose transforms getNodeTM does not evaluate (the parts of
	/// a biped that is not under Bip01: the reference rigs of the bone scale), by the same walk from the top node of each
	/// such tree (readSkeleton).
	std::map<TSceneNodeId, NLMISC::CVector> m_TreePlaces;
	/// Of each node (by its id - 1): its markers of an instance and of a particle system (SceneHelperInstance,
	/// SceneHelperParticles), of those the ones with the problem mark (a particle system that names no .ps file), and the
	/// .ps file of a particle system (readInstances).
	std::vector<uint32> m_InstanceMarks;
	std::vector<uint32> m_InstanceProblems;
	std::vector<std::string> m_ParticleFiles;
	/// The particle folders of the project, listed at the first particle system a load meets, and what was found of each file
	/// a particle system names, by the string the file stores (particleLookup): a particle system the view draws none of has
	/// the problem mark too.
	std::unique_ptr<CParticleFiles> m_ParticleFolders;
	std::map<std::string, SParticleFileLookup> m_ParticleLookups;
	const SParticleFileLookup &particleLookup(const std::string &authored);
	/// The particle systems as the document holds them now (particleSystemsChanged), by the string the file stores; and the
	/// system of a string as the document holds it, else as the load found its file: what particleSystemState decides of it
	/// gives the problem mark, the Export line and the messages of its nodes.
	std::map<std::string, SDocParticleSystem> m_ParticleSystemsNow;
	SDocParticleSystem particleSystemNow(const std::string &authored);
	/// The particle systems of the nodes (the load, after readInstances): their files, their shapes and where the instance
	/// group export places them.
	void readParticleSystems(SLoadResult &result);
	/// What the load says of the particle systems of the nodes (not found, not loaded, several files of a name), as they are
	/// now; and what it said last.
	std::vector<SProblem> particleMessages();
	std::vector<SProblem> m_ParticleMessages;

public:
	bool particleSystemsChanged(const CDocument &document, const std::vector<SDocParticleSystem> &systems, SRebuildResult &result) override;

private:
	/// Every reference by name the nodes hold, as the file stores them (NLSCENEPROPS::nodeNameReferences; node indices are
	/// ids - 1).
	void nodeNameReferences(std::vector<NLSCENEPROPS::SNodeNameReference> &refs) const;
	/// Of those, the references of the bone scale and of the radial normal pivots.
	void boneScaleAndPivotReferences(std::vector<NLSCENEPROPS::SNodeNameReference> &refs) const;
	static void boneScaleAndPivotReferences(const std::vector<NLSCENEPROPS::SNodeNameReference> &all, std::vector<NLSCENEPROPS::SNodeNameReference> &refs);
	/// Of each node (id - 1), how many names of its LOD list name no node of the scene or several, as the file stores them
	/// (the shape export leaves out a level whose name names no node, and builds no shape of a list with a name several
	/// nodes have).
	std::vector<uint32> unresolvedLodNames() const;
	std::vector<uint32> unresolvedLodNames(const std::vector<NLSCENEPROPS::SNodeNameReference> &all) const;
	std::string m_FileLightsError;
	bool m_FileLightsRead = false;
	/// Per shape of the document: whether its node exports a default animation (a flag of the node,
	/// which no edit changes), and that animation (MAXSHAPE::buildNodeAnimation) as the bytes of
	/// NL3D::CAnimation::serial, empty when it has no track.
	std::vector<bool> m_ShapeAnimated;
	std::vector<std::vector<uint8>> m_Animations;
	/// The file as loaded (every save writes it with the document's changes) and as it should be on
	/// disk now (as loaded or last saved).
	std::vector<uint8> m_LoadedImage;
	std::vector<uint8> m_DiskImage;
	/// The file as loaded, parsed for the capability queries.
	std::unique_ptr<PIPELINE::MAX::CMaxDocument> m_Loaded;
	std::unique_ptr<CMaxMaterialWriter> m_LoadedWriter;
	QString m_SaveUnavailable;
	std::map<TNodeId, uint32> m_StorageOf;
	/// The storage index each material was loaded with (m_StorageOf: the one it has with the conversions in effect).
	std::map<TNodeId, uint32> m_LoadedStorageOf;
	/// The conversions in effect, in the order they were made (the file as loaded, m_Loaded, holds them), and those the
	/// scene of the view holds.
	std::vector<SConversion> m_Conversions;
	std::vector<SConversion> m_SceneConversions;
	/// What could not be brought in step with the document (an edit redone or undone that the file as loaded did not
	/// take; the scene of the view that did not take what the file took): a save refuses while there is one, and no
	/// further conversion is made.
	QStringList m_StructureErrors;
	QString m_SceneStructureError;
	mutable std::map<std::pair<TNodeId, int>, SOverCheck> m_OverChecks;
	/// Whether the class directory and the Config of the file as loaded come back as stored when written from their parse
	/// (PIPELINE::MAX::CMaxDocument::directoriesWriteBack), asked once per load: the reason when they do not.
	mutable bool m_DirectoriesChecked = false;
	mutable QString m_DirectoriesError;
	std::vector<uint32> m_ShapeNodeIndex;
	std::map<TNodeId, SLoadedNode> m_LoadedNodes;
	QStringList m_Written;
	SSaveNotes m_SaveNotes;
	QString m_ThumbnailNote;
	SLoadContext m_Context;
	std::map<PIPELINE::MAX::CSceneClass *, TNodeId> m_NodeOf;
	std::map<TNodeId, PIPELINE::MAX::CSceneClass *> m_MaterialOf;
	std::map<TNodeId, NL3D::CMaterial> m_Fixed;
	/// The UV channels the build of a Standard material shown read-only gives its meshes (fixedMaterialInfo).
	std::map<TNodeId, NLMTL::SMaterialInfo> m_FixedInfo;
	/// Per shape of the document: the scene node it was built from.
	std::vector<PIPELINE::MAX::BUILTIN::INode *> m_ShapeNodes;
	/// Per node of the scene (id - 1): its object in the loaded scene, its storage index, and its material as
	/// the file was loaded (every save writes the file as loaded with the document's changes).
	std::vector<PIPELINE::MAX::BUILTIN::INode *> m_SceneNodeObjects;
	std::vector<uint32> m_SceneNodeIndex;
	std::vector<TNodeId> m_LoadedAssignment;
	/// What the zone export makes of a patch node (readZones): the words of its Export line in full and in short, whether it
	/// writes a zone of it, the node's zone in SLoadResult::Zones.
	struct SZoneExport
	{
		QString Text;
		QString Label;
		bool Exports = false;
		size_t Zone = 0;
		/// The view draws cells of the ligo grid for it (SDocLigoCell).
		bool LigoCells = false;
	};
	std::map<const PIPELINE::MAX::BUILTIN::INode *, SZoneExport> m_ZoneExports;
	/// The same by the place of the node among the nodes of the scene (id - 1), which a scene read again keeps.
	std::map<size_t, SZoneExport> m_ZoneExportOfPlace;
	/// A run of the zone export on a scene of the file (backend_max.cpp)
	struct SZoneRun;
	/// Runs the zone export on a scene of the file, as the zone process of the file runs it: the scene of the view (the
	/// load, a rebuild), or the file as loaded with the names and the properties of the document. What the evaluation of
	/// the patches substitutes goes to the sink of the caller.
	void runZoneExport(PIPELINE::MAX::CScene &scene, SZoneRun &run) const;
	/// What a run makes of each patch node of its scene: the zone the view shows of it, in the order of the patch nodes,
	/// and the words of what the export makes of it; messages receives what cannot be shown.
	void describeZones(const SZoneRun &run, std::vector<SDocZone> &zones, std::vector<SDocLigoCell> &ligoCells,
	    std::map<const PIPELINE::MAX::BUILTIN::INode *, SZoneExport> &exports, std::vector<SProblem> &messages) const;
	/// The zones of the scene of the view read again, after an edit that changes what the zone export makes of the patch
	/// nodes (the name of a patch): m_ZoneExportOfPlace, and the zones for the document.
	void rereadZones(SRebuildResult &result);
	/// What the last build of each node of the scene (id - 1) gave: the words of what the export makes of it.
	struct SNodeBuild
	{
		/// It gave a shape; ViewOnly: one the shape process does not write, built for the view alone.
		bool Built = false;
		bool ViewOnly = false;
		bool NoVertex = false;
		/// The shape it gave is a multi-LOD shape (of one level or more).
		bool MultiLod = false;
		/// It was tried and gave none.
		bool Skipped = false;
		std::string SkipReason;
		/// What the evaluation of its mesh left out, in words.
		QStringList LeftOut;
		/// Of a node that was tried and whose object is a compound object (a Boolean): what it is, and the remedy.
		QString Compound;
		/// The LOD nodes (id - 1) whose slots are in its shape, when the shape process writes it.
		std::vector<uint32> LodNodes;
		/// The nodes (id - 1) of every slot of its multi-LOD shape of two slots or more, the node itself first.
		std::vector<uint32> LodSlotNodes;
		/// Of those, the nodes whose slot the shape holds as a coarse mesh.
		std::vector<uint32> LodCoarseNodes;

		bool operator==(const SNodeBuild &o) const
		{
			return Built == o.Built && ViewOnly == o.ViewOnly && NoVertex == o.NoVertex && MultiLod == o.MultiLod && Skipped == o.Skipped
			    && SkipReason == o.SkipReason && LeftOut == o.LeftOut && Compound == o.Compound && LodNodes == o.LodNodes
			    && LodSlotNodes == o.LodSlotNodes && LodCoarseNodes == o.LodCoarseNodes;
		}
	};
	std::vector<SNodeBuild> m_NodeBuilds;
	/// What each node of the scene (id - 1) stored of the NeL property table when the file was loaded.
	std::vector<CNodePropValues> m_LoadedProps;
	/// The entries of the nodes the document's edits touched, as the file was loaded: by the node and the first
	/// property of the entry (the properties that share an entry are put back together). The nodes of m_Loaded
	/// hold the entries of the document's values; a save copies every entry listed here from them.
	typedef std::pair<TSceneNodeId, NLSCENEPROPS::TNodeProp> TEntryKey;
	std::map<TEntryKey, std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry>> m_LoadedEntries;
	/// The entries of m_Loaded that the scene of the view (m_Scene) has not yet: a rebuild copies them under the
	/// shared build.
	std::set<TEntryKey> m_ScenePropsPending;
	/// Entries that could not be brought in step with the document, and names: a save refuses while there is one.
	mutable QStringList m_PropErrors;
	/// The nodes whose name the scene of the view (m_Scene) has not yet: a rebuild gives it to them under the shared build
	std::set<TSceneNodeId> m_SceneNamesPending;
	/// The names nodes had and have since the last rebuild (lower case): the shapes whose LOD lists name one of them are built
	/// again, a LOD list finding another node by such a name (a save that reads the scene again keeps them)
	std::set<std::string> m_RenamedNames;
	/// The nodes whose name is no text in the file as loaded (CNodeImpl::userNameIsText): the name the document shows for
	/// it, which is what it reads as, and the code units the file stores. The file keeps them while the document shows that
	/// name, and gets them back when a rename of the node is undone.
	std::map<TSceneNodeId, std::pair<QString, ucstring>> m_NameUnits;
	/// Whether a node of a scene of this file has the name the document gives its node: its stored name read as text.
	static bool hasName(PIPELINE::MAX::BUILTIN::CNodeImpl &node, const QString &name);
	/// Gives a node of a scene of this file the name the document gives the node of an id: the text of it, or the code units
	/// of m_NameUnits where the document gives the name it shows for them. False with why as the library refuses.
	bool putName(PIPELINE::MAX::BUILTIN::CNodeImpl &node, TSceneNodeId id, const QString &name, std::string &why) const;
	double m_SceneReadSeconds = 0.0;
	/// During a rebuild: the document whose parameters the build reads.
	const CDocument *m_Building;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_MAX_H */

/* end of file */
