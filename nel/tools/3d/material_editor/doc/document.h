/**
 * \file document.h
 * \brief One open model file of the NeL Material Editor: its material tree, its shapes built in
 * memory, its undo stack, building the current material of a node for the view, and saving.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Every change of a document is a command on its undo stack (commands.h); the edit functions below
 * make and push those commands, and the model has no other mutators. A command holds node ids and
 * values, never pointers into the objects of a backend. The document tells what changed through its
 * signals: materialChanged for one material (with what it needs rebuilt), structureChanged for the
 * tree, shapesRebuilt after shapes were built again, dirtyChanged with the stack's clean state.
 *
 * Material ids (TNodeId) are stable for the life of the document; a parameter is addressed by its
 * catalogue key (NLMTL::CParamKey: a script parameter, or a field of the texmap of a tTexture_N
 * parameter).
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

#ifndef NLMTLDOC_DOCUMENT_H
#define NLMTLDOC_DOCUMENT_H

#include <nel/misc/types_nl.h>

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <set>
#include <vector>

#include "backend.h"

#include <nel/pipeline/asset_paths.h>

#include "doc_types.h"
#include "material_node.h"
#include "scene_node.h"

#include "../../nel_material/material_logic.h"

class QUndoStack;
class QTimer;

namespace NL3D {
class CAnimation;
class CMaterial;
class CTileBank;
}

namespace NLMTLDOC {

class CSession;
class IBackend;
class CDocumentCommand;
struct SLoadResult;

/// What save() did.
enum TSaveResult
{
	/// Written and verified.
	SaveOk,
	/// The document is not dirty: nothing was written.
	SaveNothingToDo,
	/// The model file or the sidecar changed on disk since the load: nothing was written. The caller
	/// asks the user, then calls revert() or save(SaveOverwrite).
	SaveConflict,
	/// The backend cannot save this document (capabilities().SaveUnavailable), or the document is
	/// read-only (readOnlyReason()).
	SaveUnavailable,
	/// Writing or the verification after writing failed; the error says what. The file on disk is the
	/// one from before.
	SaveFailed
};

enum TSaveMode
{
	/// Refuse (SaveConflict) when a file changed on disk since the load.
	SaveIfUnchangedOnDisk,
	/// Write over the files even when they changed on disk.
	SaveOverwrite
};

class CDocument : public QObject
{
	Q_OBJECT

public:
	~CDocument() override;

	CSession *session() const { return m_Session; }
	/// The model file, absolute, '/' separators.
	const QString &path() const { return m_Path; }
	TDocumentKind kind() const { return m_Kind; }
	/// Assimp files: the sidecar '<model file name>.nel.gltf' beside the model (it may not exist
	/// yet). Empty for .max files.
	const QString &sidecarPath() const { return m_SidecarPath; }

	TLoadState loadState() const { return m_LoadState; }
	bool isLoaded() const { return m_LoadState == LoadLoaded; }
	/// The messages of the probe and the load of the document (the materials have their own).
	const std::vector<SProblem> &messages() const { return m_Messages; }
	/// The last error message, or the last message when there is no error (for a status bar).
	QString lastMessage() const;
	/// The probe runs or the file loads in the background.
	bool isLoading() const { return m_LoadState == LoadProbing || m_LoadState == LoadLoading; }
	/// Waits until the thread of a load in the background has ended (nothing when none runs); the load is
	/// taken from the event loop as always. For a window that goes: nothing reads or builds while its
	/// view and driver are destroyed.
	void waitForLoadThread();
	/// The file is read and built in a thread of its own now.
	bool loadThreadRunning() const;
	/// The session closed the document while its load ran (CSession::close): it tells nothing more and
	/// goes when the load ends.
	bool isClosed() const { return m_Closed; }
	/// What the load does now (loadStage()), empty when the document is not loading.
	QString loadStageText() const;

	/// A read-only document can be viewed and its nodes built, but not edited or saved. A document whose backend no longer
	/// takes edits (structureError) is read-only with that reason until it is loaded again.
	bool readOnly() const { return !m_ReadOnlyReason.isEmpty() || !m_StructureError.isEmpty(); }
	const QString &readOnlyReason() const { return m_StructureError.isEmpty() ? m_ReadOnlyReason : m_StructureError; }
	/// Why the backend takes no further edit and no save of the document (IBackend::structureError, with the remedy: a
	/// reload); empty when it does.
	const QString &structureError() const { return m_StructureError; }
	/// The time the file was saved at, which the scene is shown at unless it is shown at frame 0 (SLoadResult::TimeText:
	/// "frame 50"); empty when it stores none or is no .max file
	const QString &timeText() const { return m_TimeText; }
	bool timeKnown() const { return m_TimeKnown; }
	sint32 timeTicks() const { return m_TimeTicks; }
	/// The scene is read and shown at frame 0, not at the time the file was saved at (SLoadResult::ShownAtFrame0), as a
	/// build that runs the export plugin from a script exports it; the scene exports run the tools with --frame 0
	bool shownAtFrame0() const { return m_ShownAtFrame0; }
	/// Whether the document reads its file at frame 0 at its next load (setReadAtFrame0): a choice of this document only,
	/// not kept in the file nor in the settings, so that every open shows the file at the time it was saved at first
	bool readAtFrame0() const { return m_ReadAtFrame0; }
	/// Whether the scene can be shown at frame 0 instead: a .max file, loaded, whose time is not frame 0 (another frame, or
	/// none stored); why says why not otherwise
	bool canReadAtFrame0(QString *why = nullptr) const;
	/// Shows the scene at frame 0, or at the time it was saved at again: the file is read again (startRevert), as a reload
	/// reads it, at that frame. Refused with the reason for a document with changes that are not saved (the reload would
	/// drop them), one that is loading, and one canReadAtFrame0 refuses; nothing changes then
	bool setReadAtFrame0(bool on, QString *error = nullptr);
	const SBackendCapabilities &capabilities() const { return m_Capabilities; }
	/// Why the view draws no light, or no PACS primitive, of a file of this kind whatever it holds of them
	/// (IBackend::lightsNotShown, pacsPrimitivesNotShown); empty when it draws them.
	QString lightsNotShown() const;
	QString pacsPrimitivesNotShown() const;
	/// The markers of the scene the load of a file of this kind reads (IBackend::markersRead); 0 before a load.
	uint32 markersRead() const;

	// -----------------------------------------------------------------------------------------
	// The material tree

	/// The materials the nodes of the file use directly, in the order of first use (a Multi/Sub-Object
	/// is one of them; its sub-materials are reached through subSlots()). For an assimp file every
	/// material of the model, in file order.
	const std::vector<TNodeId> &topLevel() const { return m_TopLevel; }
	/// Every node, ascending ids.
	std::vector<TNodeId> nodeIds() const;
	/// NULL for an id that is not (or no longer) in the document.
	const CMaterialNode *node(TNodeId id) const;
	/// The Multi/Sub-Object nodes that hold id as a sub-material.
	std::vector<TNodeId> parents(TNodeId id) const;
	/// Whether the node accepts parameter edits: a NeL material, editable binding, document loaded
	/// and not read-only. reason receives why not.
	bool canEdit(TNodeId id, QString *reason = nullptr) const;
	/// Whether one parameter accepts edits: canEdit, and the parameter exists in the material's script
	/// version, is a stored constant in the file (not controller-backed) and is not derived from the
	/// shader type. NLMTL::enableState tells in addition which controls the script enables for the
	/// current values; the document does not refuse an edit for that.
	bool canEditParam(TNodeId id, const NLMTL::CParamKey &key, QString *reason = nullptr) const;
	/// The range a number of a material is taken in: the catalogue's, or the backend's for the material
	/// (IBackend::paramRange); false for a parameter without a range.
	bool paramRange(TNodeId id, const NLMTL::CParamKey &key, float &minimum, float &maximum) const;
	/// Whether the key list of the animation track of a texture slot coordinate accepts edits: canEdit,
	/// a linear track, and what the backend says (IBackend::canEditTrack).
	bool canEditTrack(TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason = nullptr) const;

	/// Every material of the file, for the Materials panel: the top-level materials, each Multi/Sub-Object
	/// followed by its sub-materials (depth first, each material once), then the materials no node uses
	/// (held by something else, see materialUses), in the order of their ids. Every entry is the material
	/// node itself: a sub-material listed here is the object of its slot.
	std::vector<TNodeId> materialList() const;
	/// Where a material is used now: on nodes (the assignments as the document has them), as a
	/// sub-material of Multi/Sub-Objects, held by something else. Empty for a material nothing uses.
	std::vector<SMaterialUse> materialUses(TNodeId id) const;
	/// materialUses in words, for a list ("on 3 nodes; sub-material 2 of 'Body'"; "not on a node: in the
	/// material editor's sample slots").
	QString materialUseText(TNodeId id) const;

	// -----------------------------------------------------------------------------------------
	// The scene

	/// The nodes at the top of the scene, in the order of the file.
	const std::vector<TSceneNodeId> &sceneTopLevel() const { return m_SceneTopLevel; }
	/// Every node, ascending ids (the order of the file).
	std::vector<TSceneNodeId> sceneNodeIds() const;
	/// NULL for an id that is not in the document. Material and Primitives are the assignments as they are
	/// now.
	const SSceneNode *sceneNode(TSceneNodeId id) const;
	/// The node as the load (or the last save) had it.
	const SSceneNode *loadedSceneNode(TSceneNodeId id) const;
	/// The nodes whose shapes include a shape of shapes() (its own node, and the LODs of a multi-LOD shape).
	std::vector<TSceneNodeId> nodesOfShape(int shape) const;
	/// The node that owns a shape (the node it was built for), NoSceneNode when none.
	TSceneNodeId nodeOfShape(int shape) const;
	/// The scene trees of two documents compared field by field (SSceneNode::sameContent).
	bool sceneEquals(const CDocument &other, QString *difference = nullptr) const;

	// -----------------------------------------------------------------------------------------
	// The selection of nodes and the current material (state of the document, not undone, not saved)

	/// The selected nodes, in the order they were selected.
	const std::vector<TSceneNodeId> &selectedNodes() const { return m_Selection; }
	bool isSelected(TSceneNodeId id) const;
	/// Selects these nodes (unknown ids are left out; empty selects none). The current material follows:
	/// material when given (a pick on a face of a Multi/Sub-Object node gives the sub-material of the face),
	/// else the material of the first selected node that has one (its first primitive's for an import),
	/// else it stays. selectionChanged and currentMaterialChanged tell what changed.
	void selectNodes(const std::vector<TSceneNodeId> &nodes, TNodeId material = NoNode);
	/// The material the panels show; NoNode for none.
	TNodeId currentMaterial() const { return m_CurrentMaterial; }
	/// Sets the current material (NoNode: none); the selection of nodes stays.
	void setCurrentMaterial(TNodeId id);

	// -----------------------------------------------------------------------------------------
	// Assigning materials to nodes (undoable commands)

	/// Whether a node (a primitive of it, its index in SSceneNode::Primitives from 0; -1: the node's material or
	/// all its primitives) can take a material (NoNode: none): the document takes edits, the node takes
	/// materials, the material is one of the document, and the backend can write it
	/// (IBackend::canAssignMaterial). reason says why not. The reasons and the descriptions of the commands
	/// count the primitives of a node from 1, as the window shows them.
	bool canAssignMaterial(TSceneNodeId node, sint primitive, TNodeId material, QString *reason = nullptr) const;
	/// Assigns a material (NoNode: none) to nodes as one command (a primitive of each when primitive is not
	/// -1). A node read through assimp that shares a mesh with others changes them too (the material is a
	/// part of the mesh); the description of the command names them. Nothing when every node has the
	/// material already; false, with the reason of the first refusal, when one of them is refused (nothing is
	/// assigned then).
	bool assignMaterial(const std::vector<TSceneNodeId> &nodes, TNodeId material, sint primitive = -1, QString *error = nullptr);
	/// Every node and primitive whose material differs from the load (or the last save), with the material
	/// it has now.
	std::vector<SMaterialAssignment> assignmentsSinceLoad() const;

	// -----------------------------------------------------------------------------------------
	// The NeL properties of the nodes (the rows of NLSCENEPROPS; undoable commands)

	/// What a node stores of the rows of the table (NULL for an id that is not in the document). A row it does not
	/// store exports with its default: CNodePropValues::value gives the value the export reads either way.
	const CNodePropValues *nodeProps(TSceneNodeId id) const;
	/// The same as the load (or the last save) had it.
	const CNodePropValues *loadedNodeProps(TSceneNodeId id) const;
	/// The properties of a node differ from the load or the last save.
	bool nodePropsEdited(TSceneNodeId id) const;
	/// Whether a property of a node takes edits: the document does, its backend stores node properties
	/// (capabilities().CanEditNodeProps) and can write this one on this node (IBackend::canEditNodeProp). The export
	/// need not read the row on the node (nodePropApplies): a value such a node stores can be taken out.
	bool canEditNodeProp(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop, QString *reason = nullptr) const;
	/// Whether the editor edits the NeL properties of the nodes of this model at all: its kind of file stores them
	/// (capabilities().CanEditNodeProps), and nothing of the whole file refuses them (IBackend::nodePropsUnavailable: a
	/// glTF saved from a .max file by an earlier version of the tools, a sidecar whose node part cannot be used).
	/// reason says why not; the edits give that reason before any other of a node or a row.
	bool storesNodeProps(QString *reason = nullptr) const;
	/// Whether an edit of setNodeProp (value) or resetNodeProp (value NULL) would be taken, without making it: the checks of
	/// the edit itself, in their order (the document and its kind of file first, then the value, the nodes, what the file
	/// can store), so that the answer is the edit's. False with the reason of the refusal. changes receives how many
	/// properties of nodes it would change (0: none); unchanged then says why when a node stores the property and keeps it
	/// as it is (a file that keeps it in one entry with others, which takes nothing out alone). keepsStored receives
	/// whether a node it changes stores the property after it (a value taken out that the file sets to its default).
	bool checkNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    QString *reason = nullptr, int *changes = nullptr, QString *unchanged = nullptr, bool *keepsStored = nullptr) const;
	/// Stores a value on every node of the list the export reads the row on (the others are not touched), as one
	/// command named after the row, the value and the nodes. A node that exports with the value already is left as
	/// it is (a default is not stored for its own sake). The value kept is the one the file will hold (a text a .max
	/// file cannot store as typed is shown as stored). Edits with the same non-zero interaction id merge. False,
	/// with the reason, when the value is none of the row, when the export reads the row on none of the nodes, or
	/// when one of them refuses (nothing is stored then).
	bool setNodeProp(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue &value, int interaction = 0,
	    QString *error = nullptr);
	/// Takes the property out of the nodes, whatever their kind, as one command: the default of the row applies
	/// again. A kind of file that keeps the property in one entry with others sets it to its default instead.
	bool resetNodeProp(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, QString *error = nullptr);
	/// Several rows at once, as one command named after their number and the nodes: the values are stored in the
	/// order given, each as setNodeProp stores it, so that rows a file keeps in one entry are stored together. Every row
	/// is checked before one is stored, and a refusal of one of them keeps nothing; nodePropsChanged is told once.
	bool setNodeProps(const std::vector<TSceneNodeId> &nodes, const std::vector<std::pair<NLSCENEPROPS::TNodeProp, NLSCENEPROPS::CPropValue>> &values,
	    QString *error = nullptr);
	/// The same for rows taken out (resetNodeProp).
	bool resetNodeProps(const std::vector<TSceneNodeId> &nodes, const std::vector<NLSCENEPROPS::TNodeProp> &props, QString *error = nullptr);
	/// Gives up the edits of a gesture (setNodeProp with this non-zero interaction id) while its command is the last
	/// of the stack: every property goes back to the state it had before the gesture, and the command leaves the
	/// stack (no step, the clean state back).
	void cancelNodePropEdits(int interaction);
	/// What is wrong with properties of a node as they are now: a name that several nodes of the scene have, or
	/// none (a LOD list, the pivot of a radial normal group, the node a bone takes its scale from); a LOD list that
	/// names its own node, or that closes a ring of LOD lists naming each other (none of those nodes gives a shape). An
	/// edit that would make such a LOD list is refused with the reason.
	std::vector<SNodePropProblem> nodePropProblems(TSceneNodeId id) const;
	/// What an export of this file does not make of a change of the property (IBackend::nodePropNote); empty when it
	/// honours the change.
	QString nodePropNote(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop) const;
	/// What the export makes of the property's current value on the node, where it follows a change of it
	/// (IBackend::nodePropConsequence); empty when there is nothing to say.
	QString nodePropConsequence(TSceneNodeId id, NLSCENEPROPS::TNodeProp prop) const;
	/// What the export of this file makes of the placement of texture slot \a slot of the material (placementNote, with the
	/// sentences of the backend about its keys: IBackend::placementAnimationNote); empty when there is nothing to say.
	std::string placementNote(TNodeId id, uint slot) const;

	// -----------------------------------------------------------------------------------------
	// The names of the nodes of the scene (undoable commands)

	/// Whether a node takes a new name at all: the document takes edits, and its backend writes the names of nodes and
	/// this one's (IBackend::canRenameNode; a model file binds its nodes by their names). False with the reason. A given
	/// name may still be refused (checkSceneNodeRename).
	bool canRenameSceneNode(TSceneNodeId id, QString *reason = nullptr) const;
	/// Whether renameSceneNode would take the name, without renaming: the checks of the rename itself, in their order. False
	/// with the reason of the refusal. references receives how many references by name would take the new name (0 for the
	/// name the node has), consequences what the rename would change for the export besides (renameSceneNode), general how
	/// many of them, the last ones, are said of every node of the kind and computed from nothing of this file (that another
	/// file may show the node as an XRef object): a caller that asks the user asks for the others, and not for these alone.
	bool checkSceneNodeRename(TSceneNodeId id, const QString &name, QString *reason = nullptr, int *references = nullptr,
	    QStringList *consequences = nullptr, int *general = nullptr) const;
	/// Gives a node of the scene another name, as one undo step named after it and the references that follow it ("Rename
	/// 'RenLod1' to 'tree_lod1' (and in 1 LOD list)"). A reference by name that named the node and no other one
	/// (NLSCENEPROPS::nodeNameReferences: a name of a LOD list, the pivot of a radial normal group, a bone scale reference)
	/// names it after the step, and the bone scale reference of the node itself names the node it named: the rows of those
	/// nodes take the new name in the same step. Refused with the reason, and nothing changes: an empty name; a name another
	/// node of the scene has, the case of the letters aside (the files of the two would be one); a name that cannot name a
	/// file, for a node the export names a file after (its shape, its vegetable, its character LOD, its default animation);
	/// a reference that cannot follow (a bone scale reference that no extension makes name the node after the step, a row the
	/// file cannot hold the new text in, a text the file stores otherwise that would name another node); a LOD list that would
	/// name its own node or close a ring of LOD lists; a name that would make the node a second root of the skeleton (the
	/// skeleton and animation exports start from the node named Bip01 at any depth of the scene, whatever the case of the
	/// letters, and refuse several). Nothing happens for the name the node has already. consequences receives what the rename
	/// changes for the export beyond the name of the node, a sentence each that names the node, the property and what the
	/// export then does; a caller that asks the user asks with them before the rename (checkSceneNodeRename gives the same
	/// list), one that does not gives them with its answer:
	/// - a reference by name that did not follow because it named no node or several, and names another set of nodes after
	///   the rename (a LOD list entry that named no node names this one, which then gives no shape of its own; a name two
	///   nodes shared is one node's alone); a reference that followed into a text the file stores otherwise and names no node;
	/// - an Instance shape that names the shape of the old name;
	/// - the root of the skeleton (the node named Bip01, to the skeleton and animation exports) renamed away or made, or one
	///   of several nodes of that name renamed away (the exports refuse several), a part of a skeleton whose bones other
	///   files name, a name that makes the node a part of a skeleton or no longer one;
	/// - the meshes the node is a morph target of (the blend shape and its animation track are named after the target);
	/// - the files the export names after the node, under their old and new names (names that differ by the case of their
	///   letters alone are said as what they are: the same file where file names take no case, another where they do); the
	///   name of the instance, the cluster or the dynamic portal of an instance group that the export takes from the node,
	///   and the shape of its instance when it has no Instance shape and this file writes no shape of that name;
	/// - the entries of the skeleton weight template of a node flagged for it, and the start of the names of the animation
	///   tracks of a node the animation export takes with Prefix tracks with node name on and no Instance name;
	/// - the zone the zone export writes of a patch: the direct zone process takes the number of the zone from the name of
	///   its patch and leaves out a patch whose name gives none, and each zone process leaves out a patch named as a marker
	///   of the ligo export (IBackend::zoneExportWithName runs the export as it is and as it would be);
	/// - last, that other files may show the node as an XRef object, which finds it by its name (the editor does not see
	///   them): one general sentence, for a node of a kind an export takes through an XRef object.
	bool renameSceneNode(TSceneNodeId id, const QString &name, QString *error = nullptr, QStringList *consequences = nullptr);
	/// The name of a node differs from the load or the last save.
	bool sceneNodeNameEdited(TSceneNodeId id) const;
	/// What is to know of the names of the nodes on a node, as they are now: an Instance shape that names the shape of the
	/// name a node had when the file was loaded or last saved. Said of the node whose Instance shape it is, whether the name
	/// was its own or that of another node, and of the node that was renamed, for its own Instance shape and for those of
	/// the other nodes; while the name differs from the file. Empty when nothing.
	QStringList sceneNodeNameNotes(TSceneNodeId id) const;

	// -----------------------------------------------------------------------------------------
	// Shapes

	/// The shapes of the file, built in memory (the .max shape build or the assimp import and build,
	/// skinned meshes rigid, lightmapped materials with the normal shader).
	const std::vector<SDocShape> &shapes() const { return m_Shapes; }
	/// The landscape zones of the patch nodes (a .max file), as the zone export builds them: read at the load, and again
	/// after the rename of a patch, whose name the zone export reads (zonesChanged).
	const std::vector<SDocZone> &zones() const { return m_Zones; }
	/// The cells of the ligo grid of the bricks of those zones that the view draws (a brick of the ligo export of an unturned
	/// patch: the cells of its mask; a file of the transition scheme: the cell of each brick, and those no brick stands on),
	/// read with the zones.
	const std::vector<SDocLigoCell> &ligoCells() const { return m_LigoCells; }
	/// The tile bank of the zones, made from its source (doc/landscape.h); null with the reason when not found.
	const NL3D::CTileBank *zoneBank() const { return m_ZoneBank.get(); }
	const QString &zoneBankProblem() const { return m_ZoneBankProblem; }
	const QString &zoneBankFile() const { return m_ZoneBankFile; }
	/// The meshes that cast shadows on the zones when the zone lighter lights them, as the load built them.
	const std::vector<SDocZoneCaster> &zoneCasters() const { return m_ZoneCasters; }
	/// The particle systems the nodes place (a .max file): the file of the particle folders each names, its shape as the load
	/// read it, or why the view draws none.
	const std::vector<SDocParticleSystem> &particleSystems() const { return m_ParticleSystems; }
	/// Files of the particle systems changed on disk: each system read from one of them reads it again, and has a new revision
	/// when it reads. A file that is gone is looked up again in the particle folders listed again: another file of its name there
	/// is read, as the load would have found it. A file that is gone (with no other) or does not read leaves the system as it was
	/// read last, with why in its Stale. What the export makes of the nodes and what the load said of them follow the systems as
	/// they are now (particleSystemState; sceneNodesChanged, sceneHelpersChanged, messagesChanged). Every file whose system the
	/// view does not draw as the file is now has a note, once for each file, which says why and what the view shows meanwhile: a
	/// file that does not load (changed, or appeared where none was found), a file gone (also when another file of its name is read
	/// in its place, which the note names, with why when it does not load). True when a system was read again.
	bool rereadParticleSystems(const QStringList &files, std::vector<SParticleFileNote> &notes);
	/// The particle folders of the project of the session (the PsSourceDirectories of its build workspace, as the session reads
	/// it); none without a session. The thread of the window.
	SParticleFolders particleFolders() const;
	/// The problems of the textures of every material, found again by the path rules (files changed on disk: a texture may be
	/// found now, or no longer). The materials whose problems changed.
	std::vector<TNodeId> refreshTextureProblems();
	/// The file of each of their alpha-test textures, found as the view finds textures (the project's texture
	/// folders); missing lists those not found ("'texture' of 'mesh'").
	std::map<std::string, std::string> zoneCasterTextureFiles(QStringList &missing) const;
	/// Where a material is used: every material index of a shape built from it (an assimp material
	/// that duplicates its name gives its slots too). A material the optimisation dropped, or that a
	/// water shape is built from, has no place.
	std::vector<SMaterialPlace> places(TNodeId id) const;
	/// The shapes whose build read the node (SDocShape::UsedNodes).
	std::vector<int> shapesUsing(TNodeId id) const;
	/// A shape rebuild is scheduled (it runs from the event loop).
	bool rebuildPending() const { return !m_PendingRebuild.empty() || !m_PendingSceneRebuild.empty() || !m_PendingPropRebuild.empty() || !m_PendingRenames.empty(); }
	/// The scheduled rebuild waits for the shared build another document's load holds in its thread
	/// (IBackend::tryRebuildShapes): the shapes stay as they are, and it runs when a load ends
	/// (CSession::sharedBuildReleased). The edit, its undo step and the panels are there already.
	bool rebuildQueued() const { return m_WaitingForBuild; }
	/// Runs a scheduled shape rebuild now. False when it failed (rebuildFailed was emitted too), or when it
	/// is queued (rebuildQueued; the error says why) without waiting on the thread of the window.
	bool flushRebuild(QString *error = nullptr);
	/// The default animation of a shape (SDocShape::HasAnimation): what the shape process writes for
	/// its node, the texture matrix tracks of its animated materials among them. NULL when there is
	/// none; the caller owns it.
	NL3D::CAnimation *buildDefaultAnimation(int shape) const;

	// -----------------------------------------------------------------------------------------
	// Materials for the view

	/// The current material of a node: a NeL material built from its current parameters
	/// (NLMTL::buildMaterial with the exporter's options, lightmaps built with the normal shader); a
	/// Standard material as the exporter builds it; the default material for an unsupported one. With
	/// TexturesForPreview the textures name the files to load and unresolved textures are recorded as
	/// problems of the node. False, with the reason, for a Multi/Sub-Object, an unknown id, or
	/// parameters NeL would stop on (the problems of the node list them).
	bool buildMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error = nullptr);
	/// The material of a node for a sample of it on an object of its own, a sphere with the plain texture
	/// coordinates of a map channel: buildMaterial, and on each stage that takes its coordinates from a mesh a
	/// texture matrix that gives the sample what the meshes of the document carry in theirs
	/// (IBackend::meshCarries, NLMTL::meshSideMatrix: the crop of the map, and its placement where the material
	/// does not export its texture matrix), under the texture matrix the material exports; for a Standard material
	/// shown read-only, whose parameters have neither, from what its build gives the meshes
	/// (IBackend::fixedMaterialInfo). So a tiled, turned or cropped map shows on the sample as it shows on the
	/// objects. Not a material to draw a mesh of the scene with: its meshes have these in their coordinates already.
	bool buildSampleMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error = nullptr);
	/// The same material as the exporter builds it for the lightmapper (export lighting on): a LightMap
	/// material keeps its shader, unlit, without its lightmaps (the lightmap preview gives them). The
	/// problems of the node stay those of buildMaterial.
	bool buildLightmapMaterial(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error = nullptr);
	/// The lightmap scene of the document as it is now, for the lightmap preview (IBackend::lightmapSceneSource);
	/// NULL with the reason when the document gives none or is not loaded.
	std::unique_ptr<ILightmapSceneSource> lightmapSceneSource(QString &reason) const;
	/// The file of an authored texture string by the rules the document builds its materials with:
	/// the project's path rules, and for an assimp model its own folder.
	NLPIPELINE::CAssetPathResult resolveTexture(const std::string &authored) const;

	/// The material a water shape (SDocShape::ClassName "water") is built from; NoNode for another
	/// shape.
	TNodeId waterMaterial(int shape) const;
	/// A water shape made again from the current parameters of its material (water_preview.h): the
	/// shape the view shows, while shapes() keeps what the shape process builds from the file. The
	/// files are named as names says. False, with the reason, for another shape, or when the
	/// parameters give no water shape.
	bool buildWaterShape(int shape, TTextureNames names, NLMISC::CSmartPtr<NL3D::IShape> &out, QString *error = nullptr) const;

	// -----------------------------------------------------------------------------------------
	// Undo and the dirty state

	/// The document's stack; the session adds it to its undo group.
	QUndoStack *undoStack() const { return m_UndoStack; }
	/// Not at the clean index of the stack (saving sets it, undoing past it makes the document dirty
	/// again, a revert clears the stack).
	bool isDirty() const;

	/// A new interaction id for a gesture (a spinner drag, a colour dialog session): the edits pushed
	/// with it merge into one command until another id is used. 0 never merges.
	int newInteraction() { return ++m_LastInteraction; }

	// -----------------------------------------------------------------------------------------
	// Edits. Each makes one command and pushes it (nothing when the value does not change); false,
	// with the reason, when the edit is refused (see canEditParam; a value of the wrong type or outside
	// its item list; a value NeL would stop on, see NLMTL::checkBuildValues).

	/// One parameter or texmap field. Setting iShaderType applies the shader type (setShaderType),
	/// setting iShader applies its "Setup Texture Slots" preset (applyStagePreset), setting a texmap's
	/// kind is setTexMapKind. Edits with the same non-zero interaction id merge into one command; an
	/// edit that brings the values of the merged command back to where they started removes it.
	bool setParam(TNodeId id, const NLMTL::CParamKey &key, const NLMTL::CParamValue &value, int interaction = 0, QString *error = nullptr);
	/// Several assignments as one command (applied in order; text is the undo text, empty for the
	/// default). Merges like setParam.
	bool setParams(TNodeId id, const std::vector<NLMTL::CParamChange> &changes, int interaction = 0, const QString &text = QString(), QString *error = nullptr);
	/// iShaderType and every flag derived from it, one command.
	bool setShaderType(TNodeId id, sint32 shaderType, QString *error = nullptr);
	/// "Setup Blend", "Setup Additive", "Setup Alpha Additive", one command.
	bool applyAlphaPreset(TNodeId id, NLMTL::TAlphaPreset preset, QString *error = nullptr);
	/// The "Setup Texture Slots" preset: iShader and every parameter the preset sets, one command.
	bool applyStagePreset(TNodeId id, sint32 preset, QString *error = nullptr);
	/// The texmap of a texture slot (0..7): TexMapNone clears it (every texmap field back to its
	/// default, its animation tracks removed; the slot's enable and texgen flags stay); TexMapBitmap,
	/// TexMapMultiBitmap and TexMapCube keep the file strings and the placement (a multi bitmap made
	/// from a bitmap takes the bitmap's file as its first file). One command.
	bool setTexMapKind(TNodeId id, uint slot, NLMTL::TTexMapKind kind, QString *error = nullptr);
	/// A bitmap with its file in a slot (a slot without a bitmap becomes one, as setTexMapKind makes it): one command,
	/// every check made before it is pushed, so that a refusal leaves the history (the redo steps, the clean index) as
	/// it was.
	bool setTexMapFile(TNodeId id, uint slot, const std::string &file, QString *error = nullptr);
	/// Replaces the key list (the whole track) of one texture matrix coordinate of a slot. Merges like
	/// setParam.
	bool setTrack(TNodeId id, uint slot, NLMTL::TTexMatCoord coord, const NLMTL::CParamTrack &track, int interaction = 0, QString *error = nullptr);
	/// Renames a material (capabilities().CanRename).
	bool rename(TNodeId id, const QString &name, QString *error = nullptr);
	/// Whether rename() can take a name for the material at all (the backend can write its name); false with
	/// the reason. A given name may still be refused (an empty one, one the file cannot store).
	bool canRename(TNodeId id, QString *reason = nullptr) const;

	// Structural edits (capabilities: CanEditSubMaterials, CanAddMaterial, CanConvertStandard).

	/// Inserts a new NeL material (NLMTL::newMaterialParams) as sub-material at position (0..count;
	/// -1 appends) of a Multi/Sub-Object. Returns the new node's id, NoNode when refused.
	TNodeId addSubMaterial(TNodeId multi, int position, const QString &name, QString *error = nullptr);
	/// Removes the sub-material at position from a Multi/Sub-Object. A node no other place holds leaves
	/// the document (the command keeps it for undo).
	bool removeSubMaterial(TNodeId multi, int position, QString *error = nullptr);
	/// Moves the sub-material at from to position to.
	bool moveSubMaterial(TNodeId multi, int from, int to, QString *error = nullptr);
	/// A new top-level NeL material. Returns its id, NoNode when refused.
	TNodeId newMaterial(const QString &name, QString *error = nullptr);
	/// What convertStandard would do with a material, without doing it: whether the edit is taken (with the reason when
	/// not), the parameters the material has after it, and what it changes, a sentence each. The kind of file says most of
	/// it (IBackend::planConvertStandard).
	void planConvertStandard(TNodeId id, SConvertPlan &plan) const;
	/// A Standard material becomes a NeL Material, as planConvertStandard says: with the parameters of the plan, one undo
	/// step. consequences receives the sentences of the plan.
	bool convertStandard(TNodeId id, QString *error = nullptr, QStringList *consequences = nullptr);

	// -----------------------------------------------------------------------------------------
	// Saving

	/// Writes the document through its backend and verifies what was written by reading it back
	/// (TSaveResult). On success the stack's clean index is set and saved() is emitted.
	TSaveResult save(TSaveMode mode = SaveIfUnchangedOnDisk, QString *error = nullptr);
	/// Loads the document again from disk and clears its undo stack (the node ids start again), in the
	/// thread of the window: the probe child first (when the session probes), then the load in place.
	bool revert(QString *error = nullptr);
	/// The same as opening does it: the undo stack is cleared, the probe child runs, and the file is read
	/// and built in a thread of its own into a new backend while the content of the last load stays shown
	/// and takes no edit (isLoading, reloading; loadStage tells the stage). reverted() follows, or
	/// loadFailed() with the document in LoadFailed and its materials gone, as after a failed open. Without
	/// the session's background loads, or with a backend that cannot make a new one, it is revert().
	/// False, with the reason, when it cannot start (the document loads already).
	bool startRevert(QString *error = nullptr);
	/// A revert started by startRevert is running.
	bool reloading() const { return m_Reloading; }
	/// A file the document was loaded from (the model, the sidecar) changed on disk since, or appeared
	/// or went away; what names it.
	bool changedOnDisk(QString *what = nullptr) const;
	/// The document is read-only because its model file was read-only on disk when it was loaded, for no other
	/// reason (SLoadResult::ReadOnlyOnDisk), and the file can be written now (it was checked out, its attribute
	/// changed): a reload opens it for editing. what names it.
	bool writableAgain(QString *what = nullptr) const;
	/// The document is read-only because its model file was read-only on disk when it was loaded, for no other reason: of
	/// every material and node of it alike.
	bool openedReadOnly() const { return m_StructureError.isEmpty() && !m_ReadOnlyReason.isEmpty() && m_ReadOnlyOnDisk; }
	/// The file a save would write that is read-only on disk now: the model file of a document opened read-only for it, and
	/// the file of the next save (IBackend::savedFile) of one that takes edits, which cannot be saved until it can be
	/// written. Empty when it can be, and for a document read-only for another reason.
	QString readOnlyFile() const;
	/// Per node that differs from the load: what changed, by catalogue key (what a writer of the file
	/// needs). New nodes are listed with StructureChanged and every key that differs from a new
	/// material.
	std::vector<SNodeChanges> changesSinceLoad() const;
	/// The parameters of a node as they were loaded (NULL for a node that was not loaded).
	const NLMTL::CMaterialParams *loadedParams(TNodeId id) const;
	/// The parameters or the name of a node differ from the load or the last save (undoing every edit
	/// makes it unedited again); a node that was not loaded is edited.
	bool isEditedSinceLoad(TNodeId id) const;
	/// What the last save said besides its result, one line each, whether it wrote or failed: the backend's
	/// IBackend::saveNotes and the texts the form of the file changed, the lines that need attention first. Empty before a save
	/// and after a revert; saveNotesChanged tells a change.
	QStringList saveNotes() const { return m_SaveNotes.all(); }
	/// Of these the lines that need attention, and what became of the files (SSaveNotes).
	const QStringList &saveWarnings() const { return m_SaveNotes.Warnings; }
	const QStringList &saveFileNotes() const { return m_SaveNotes.Files; }
	/// Where a save of a .max file takes the picture of its thumbnail from (IBackend::thumbnailNote): set by the window
	/// for the document its view shows, none otherwise (a save then keeps the file's thumbnail).
	void setThumbnailSource(const TThumbnailSource &source) { m_ThumbnailSource = source; }
	const TThumbnailSource &thumbnailSource() const { return m_ThumbnailSource; }
	/// After a save: why the file's thumbnail was kept as it was (no view of the scene, a view without a driver...),
	/// empty when the save wrote it or the file has none to write (IBackend::thumbnailNote). Information about the save,
	/// not a problem of it.
	const QString &thumbnailNote() const { return m_ThumbnailNote; }

	/// Where the NeL data of the materials is saved: in the glTF model file itself or in its sidecar, as
	/// the backend says (IBackend::metadataStorage; Applies false for a backend without the capability
	/// CanChooseStorage, a .max file, and before the load), not choosable for a read-only document.
	SMetadataStorage metadataStorage() const;
	/// Moves the data to the other place on the next save (one undo step; nothing when it is there).
	/// False, with the reason, when the document cannot (the capability's reason, SMetadataStorage::Reason).
	bool setMetadataStorage(bool inFile, QString *error = nullptr);

	/// The material trees of two documents compared field by field (CMaterialNode::sameContent),
	/// the top-level order included; difference receives the first difference.
	bool contentEquals(const CDocument &other, QString *difference = nullptr) const;

	/// The backend (for the backends' own tests).
	IBackend *backend() const { return m_Backend.get(); }
	/// Whether save(SaveOverwrite) can write over a file that changed on disk (the user interface
	/// offers Overwrite only then).
	bool canOverwriteChanged() const;
	/// What save(SaveOverwrite) does to the version on disk now (IBackend::overwriteConsequence), for the
	/// Overwrite action to say before the user chooses it; empty when there is nothing to say.
	QString overwriteConsequence() const;
	/// The version on disk now would be replaced without a copy (IBackend::overwriteWithoutCopy).
	bool overwriteWithoutCopy() const;

signals:
	/// The load finished: the tree and the shapes are there.
	void loaded();
	/// The probe or the load failed.
	void loadFailed(const QString &message);
	/// What the load does now, for a status bar ("Reading the scene and building its shapes").
	void loadStage(const QString &what);
	/// A material changed (a command was done or undone).
	void materialChanged(const NLMTLDOC::SMaterialChange &change);
	/// Nodes were added or removed, a Multi/Sub-Object's slots or a node's kind changed, or the whole
	/// tree was replaced (revert).
	void structureChanged();
	/// The shapes at these indices were built again (shapes()[i].Shape is a new object, or NULL).
	void shapesRebuilt(const QList<int> &shapes);
	/// A scheduled shape rebuild failed; the shapes stay as they were.
	void rebuildFailed(const QString &message);
	void dirtyChanged(bool dirty);
	void saved();
	/// saveNotes() was set: after every save that reached the backend (before saved() for one that
	/// wrote), and when a revert cleared them.
	void saveNotesChanged(const QStringList &notes);
	/// revert() reloaded the document.
	void reverted();
	/// Where the NeL data is saved changed (setMetadataStorage, its undo and redo).
	void metadataStorageChanged();
	/// The selection of nodes changed (selectNodes).
	void selectionChanged();
	/// The current material changed (selectNodes, setCurrentMaterial; NoNode for none).
	void currentMaterialChanged(NLMTLDOC::TNodeId id);
	/// The materials of these nodes changed (an assignment, its undo or redo): their shapes are built again
	/// (shapesRebuilt follows), materialChanged tells each material whose uses changed.
	void assignmentChanged(const QList<quint32> &nodes);
	/// NeL properties of these nodes changed (a command was done or undone); props: the rows that changed on one of
	/// them (NLSCENEPROPS::TNodeProp). What the export makes of the nodes follows with the rebuild (sceneNodesChanged).
	void nodePropsChanged(const QList<quint32> &nodes, const QList<int> &props);
	/// What the export makes of these nodes was read again after their properties changed (SSceneNode::Export,
	/// ExportText, LodOf, InstanceGroup, Shapes); a node may have gained a shape (shapes() grew) or lost its own
	/// (shapesRebuilt tells the shapes).
	void sceneNodesChanged(const QList<quint32> &nodes);
	/// A node of the scene was renamed (a command done or undone), and the NeL properties of the nodes referrers that named
	/// it changed with it (props: the rows, NLSCENEPROPS::TNodeProp): one signal for the step, no nodePropsChanged. What the
	/// export makes of the nodes follows with the rebuild (sceneNodesChanged).
	void sceneNodeRenamed(quint32 node, const QList<quint32> &referrers, const QList<int> &props);
	/// The lights of the file were read again after properties of a light changed (the rebuild that follows the
	/// edit): what the backend gives of them (CMaxBackend::fileLights) is as the nodes are now.
	void fileLightsChanged();
	/// The zones of the patch nodes (zones) were read again after the rename of a patch, with the rebuild that follows it:
	/// the zone export takes the number of a zone from the name of its patch, and leaves a patch out for its name.
	void zonesChanged();
	/// The markers of the scene the backend gives (CMaxBackend::sceneHelpers) were read again with the rebuild that follows an edit
	/// of the properties or the names of the nodes, and are others: a name of a LOD list, of a bone scale reference or of a radial
	/// pivot finds another node now, or none.
	void sceneHelpersChanged();
	/// What the load said of the scene (messages) is other with the rebuild that follows a rename: a node named Bip01 again, or
	/// none, gives the skeleton its root or takes it (SRebuildResult::MessagesChanged).
	void messagesChanged();

private:
	friend class CSession;
	friend class CDocumentCommand;

	CDocument(CSession *session, const QString &path, TDocumentKind kind, std::unique_ptr<IBackend> backend);

	// Loading (CSession)
	/// Closed while its load runs (CSession::close).
	void markClosed();
	void setProbing();
	void setFailed(const QString &message, const std::vector<SProblem> &messages);
	SLoadContext loadContext() const;
	bool loadNow(QString *error);
	/// Reads and builds the file in a thread of its own: the window stays alive while a large scene
	/// loads. loaded() or loadFailed() follow from the event loop.
	void startBackgroundLoad();
	bool finishLoad(bool ok, SLoadResult &result, QString *error);
	/// The stamps of the files the backend is about to read (m_ReadStamps).
	void stampBeforeRead();
	struct SLoadJob;
	void finishBackgroundLoad(const std::shared_ptr<SLoadJob> &job);
	/// The end of a revert of startRevert: the new backend and its content, or the failure.
	void finishReload(bool ok, SLoadResult &result);
	void takeLoadResult(SLoadResult &result);
	/// Whether the systems of the particle systems read from the files (each file once; every system with a shape when files is
	/// null) load: their SystemError, made on this thread (instanciateParticleSystem). True when one changed.
	bool checkParticleSystems(const QSet<QString> *files);
	/// Tells the backend the particle systems as they are now and takes what it describes again of their nodes and says of them
	/// (IBackend::particleSystemsChanged); signals it unless the load takes it.
	void describeParticleSystems(bool signal);
	/// A load in another thread ended (CSession::sharedBuildReleased): a queued rebuild runs again.
	void retryQueuedRebuild();

	// Mutators (CDocumentCommand)
	CMaterialNode *mutableNode(TNodeId id);
	void applyEdit(TNodeId id, const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after);
	void insertNode(const CMaterialNode &node, bool topLevel, int topLevelPosition);
	CMaterialNode removeNode(TNodeId id);
	void replaceNode(const CMaterialNode &node);
	void setSubSlots(TNodeId multi, const std::vector<SSubSlot> &subSlots);
	TNodeId allocateId() { return ++m_LastId; }
	void notifyStructure();
	/// A structural edit redone or undone: the backend is told (IBackend::structureChanged). A refusal there is one the
	/// backend keeps (structureError); it is logged here. False when refused.
	bool backendStructureChanged(const SStructuralEdit &edit, bool done);
	/// Takes what the backend says of its copies of the file (IBackend::structureError): the document is read-only with
	/// it, and says so with structureChanged.
	void refreshStructureError();
	/// The place of the NeL data (CMetadataStorageCommand).
	void applyMetadataStorage(bool inFile);
	/// Sets the materials of nodes and primitives (CAssignMaterialCommand): the top level follows, the
	/// shapes are scheduled for a rebuild.
	void applyAssignments(const std::vector<SMaterialAssignment> &assignments);
	/// Gives properties of nodes the new state of each change (forward) or the old one (CSetNodePropsCommand): the
	/// backend follows, the problems of the names are found again, the rebuild is scheduled.
	void applyNodeProps(const std::vector<SNodePropChange> &changes, bool forward);
	/// Gives a node a name, and the properties of the nodes that follow it the new state of each change (forward) or the old
	/// one (CRenameSceneNodeCommand): the backend follows, the problems of the names are found again, the rebuild is
	/// scheduled, sceneNodeRenamed tells the step.
	void applySceneNodeName(TSceneNodeId id, const QString &name, const std::vector<SNodePropChange> &changes, bool forward);
	/// Why no node takes a new name now (the state of the document); empty when they do
	QString sceneNodeRenameUnavailable() const;
	/// One edit of setNodeProp or resetNodeProp (value NULL: taken out), as planNodePropEdit makes it
	/// (text: the name of the step when it is not that of this row alone)
	bool pushNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value, int interaction,
	    QString *error, const QString &text = QString());
	/// Why no property of a node takes edits now (the state of the document, its kind of file); empty when they do
	QString nodePropsUnavailable() const;
	/// The end of a call of several rows (setNodeProps, resetNodeProps): nodePropsChanged with what its steps changed, when
	/// tell (the call kept them)
	void endNodePropBatch(bool tell);
	/// The references by name of the properties of the nodes, and the LOD lists that lead back to their node, as they are
	/// now (m_NodePropProblems)
	void refreshNodePropProblems();
	/// The lines of m_ReplacedNodeTexts whose text the node still stores
	QStringList replacedNodeTextNotes() const;
	/// The materials of the nodes in the order of the nodes (SLoadResult::TopLevelFromNodes)
	std::vector<TNodeId> topLevelFromNodes() const;
	void scheduleSceneRebuild(TSceneNodeId id);
	/// No node selected and no current material (a load, a failed load), with the signals when something was.
	void clearSelection();
	/// The concrete assignments of an assignMaterial: per node, its material or each of its primitives
	/// (and those of the nodes that share a glTF mesh with it), with the material they would take.
	bool expandAssignment(TSceneNodeId node, sint primitive, TNodeId material, std::vector<SMaterialAssignment> &out, QString *error) const;

	bool pushParamsCommand(TNodeId id, const NLMTL::CMaterialParams &after, int interaction, const QString &text, bool macro, QString *error);
	/// The kind of texmap of a slot as setTexMapKind changes it; false with the reason (a texmap the exporter does not
	/// build).
	static bool applyTexMapKind(NLMTL::CTextureSlot &s, uint slot, NLMTL::TTexMapKind kind, QString *error);
	bool buildMaterialFor(TNodeId id, TTextureNames names, NL3D::CMaterial &material, QString *error, bool exportLighting);
	bool checkEditable(TNodeId id, QString *error) const;
	bool validateNewParams(TNodeId id, const NLMTL::CMaterialParams &after, QString *error) const;
	/// built: also of the maps the export reads that the parameters do not show (kept as they were otherwise)
	void refreshTextureProblems(CMaterialNode &node, bool built = false);
	/// The messages about the textures of the flares, found again (their place is the end of the messages)
	void refreshFlareTextureProblems();
	void scheduleRebuild(TNodeId id);
	void runScheduledRebuild();
	void setSaveNotes(const SSaveNotes &notes);
	/// The lines of m_Replaced whose text the material still has.
	QStringList replacedNotes() const;

	CSession *m_Session;
	QString m_Path;
	TDocumentKind m_Kind;
	QString m_SidecarPath;
	/// Shared with the lightmap scene sources that collect from it in a thread of their own.
	std::shared_ptr<IBackend> m_Backend;
	SBackendCapabilities m_Capabilities;
	TLoadState m_LoadState;
	std::vector<SProblem> m_Messages;
	SSaveNotes m_SaveNotes;
	TThumbnailSource m_ThumbnailSource;
	QString m_ThumbnailNote;
	/// The texts of this session in which the file's form replaced a character (IBackend::storedParams): the
	/// material, its parameters with the text as stored, and the line that says it. The next save tells the
	/// lines whose text is still there; a revert and a new file forget them.
	struct SReplacedText
	{
		TNodeId Id;
		/// Texture slot, file of the multi bitmap, and the text as stored
		std::vector<std::pair<uint, uint>> Where;
		std::vector<std::string> Stored;
		QStringList Lines;
	};
	std::vector<SReplacedText> m_Replaced;
	QString m_ReadOnlyReason;
	/// The time of the file as the last load gave it (timeText)
	QString m_TimeText;
	bool m_TimeKnown = false;
	sint32 m_TimeTicks = 0;
	/// The last load read the scene at frame 0 (shownAtFrame0), and the next one does (readAtFrame0)
	bool m_ShownAtFrame0 = false;
	bool m_ReadAtFrame0 = false;
	/// IBackend::structureError as last taken (refreshStructureError); cleared by a load.
	QString m_StructureError;
	/// m_ReadOnlyReason is the model file being read-only on disk alone (SLoadResult::ReadOnlyOnDisk).
	bool m_ReadOnlyOnDisk = false;

	std::map<TNodeId, CMaterialNode> m_Nodes;
	std::vector<TNodeId> m_TopLevel;
	std::map<TNodeId, CMaterialNode> m_LoadedNodes;
	std::vector<SDocShape> m_Shapes;
	std::vector<SDocZone> m_Zones;
	std::vector<SDocLigoCell> m_LigoCells;
	std::shared_ptr<NL3D::CTileBank> m_ZoneBank;
	QString m_ZoneBankProblem;
	QString m_ZoneBankFile;
	std::vector<SDocZoneCaster> m_ZoneCasters;
	std::vector<SDocParticleSystem> m_ParticleSystems;
	TNodeId m_LastId;
	/// The scene, as it is now and as the load or the last save had it
	std::map<TSceneNodeId, SSceneNode> m_SceneNodes;
	std::map<TSceneNodeId, SSceneNode> m_LoadedSceneNodes;
	std::vector<TSceneNodeId> m_SceneTopLevel;
	std::map<TNodeId, QStringList> m_Holders;
	std::map<TNodeId, QString> m_HolderWhenUnused;
	bool m_TopLevelFromNodes;
	std::vector<TSceneNodeId> m_Selection;
	TNodeId m_CurrentMaterial;
	std::set<TSceneNodeId> m_PendingSceneRebuild;
	/// What the nodes store of the NeL property table, as it is now and as the load or the last save had it (a
	/// node without an entry stores nothing)
	std::map<TSceneNodeId, CNodePropValues> m_NodeProps;
	std::map<TSceneNodeId, CNodePropValues> m_LoadedNodeProps;
	std::map<TSceneNodeId, std::vector<SNodePropProblem>> m_NodePropProblems;
	/// The properties changed since the last rebuild: the rebuild reads what the export makes of the nodes again
	std::set<TNodePropRef> m_PendingPropRebuild;
	/// The nodes renamed since the last rebuild
	std::set<TSceneNodeId> m_PendingRenames;
	/// The texts of node properties of this session in which the file's form replaced a character: the next save
	/// tells the lines whose text is still stored; a revert forgets them.
	struct SReplacedNodeText
	{
		TSceneNodeId Node;
		NLSCENEPROPS::TNodeProp Prop;
		SNodePropState Stored;
		QString Line;
	};
	std::vector<SReplacedNodeText> m_ReplacedNodeTexts;
	/// What one edit of a row makes of the nodes (planNodePropEdit)
	struct SNodePropPlan
	{
		std::vector<SNodePropChange> Changes;
		std::vector<SReplacedNodeText> ReplacedTexts;
		/// The nodes whose properties change
		std::set<TSceneNodeId> Changed;
		/// Why a value taken out changes nothing although a node stores it (the file keeps it in one entry with others, at
		/// its default); empty otherwise
		QString Unchanged;
	};
	/// An edit as setNodeProp or resetNodeProp (value NULL) makes it, without making it: every check of the edit in its
	/// order, then the states of the properties the backend says the nodes have after it. False with the reason.
	bool planNodePropEdit(const std::vector<TSceneNodeId> &nodes, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    SNodePropPlan &plan, QString *error) const;
	/// What a rename makes of the scene (planSceneNodeRename)
	struct SNodeRenamePlan
	{
		TSceneNodeId Node = NoSceneNode;
		QString From, To;
		/// The rows of the nodes that name the node, as the file will hold them after the step
		std::vector<SNodePropChange> Changes;
		std::vector<SReplacedNodeText> ReplacedTexts;
		/// How many references by name follow
		int References = 0;
		/// The name of the step
		QString Text;
		/// What the rename changes for the export beyond the name of the node (renameSceneNode)
		QStringList Consequences;
		/// How many of them, the last ones, are said of every node of the kind, computed from nothing of this file
		int General = 0;
	};
	/// A rename as renameSceneNode makes it, without making it: every check of the rename in its order, then the rows of the
	/// nodes that follow it as the backend says the file holds them. False with the reason.
	bool planSceneNodeRename(TSceneNodeId id, const QString &name, SNodeRenamePlan &plan, QString *error) const;
	/// While a call of several rows makes its steps: what they changed, told once at its end (endNodePropBatch)
	int m_NodePropBatch = 0;
	QList<quint32> m_BatchNodes;
	QList<int> m_BatchProps;

	std::map<QString, SFileStamp> m_Stamps;
	/// Taken before the backend reads the files, given to m_Stamps when the load ends.
	std::map<QString, SFileStamp> m_ReadStamps;

	QUndoStack *m_UndoStack;
	int m_LastInteraction;
	std::set<TNodeId> m_PendingRebuild;
	QTimer *m_RebuildTimer;
	/// The pending rebuild waits for the shared build (rebuildQueued).
	bool m_WaitingForBuild;
	/// The load in the background; the document waits for it before it goes.
	std::shared_ptr<SLoadJob> m_Job;
	/// A revert of startRevert runs, into m_ReloadBackend (the window keeps m_Backend until it is done).
	bool m_Reloading;
	std::unique_ptr<IBackend> m_ReloadBackend;
	/// Closed by the session while its load ran (markClosed).
	bool m_Closed;
};

/// Where a glTF model that holds NeL data in neither place keeps it, for the documents loaded after the
/// call (the editor's setting; SLoadContext::PreferStorageInFile): in the file itself, else in its sidecar
/// (the default: it never rewrites the artist's file).
void setPreferredMetadataStorage(bool inFile);
bool preferredMetadataStorage();

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_DOCUMENT_H */

/* end of file */
