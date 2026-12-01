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

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "backend.h"

#include "../../pipeline_max_export_common/max_load.h"
#include "../../pipeline_max_export_shape/material_build.h"

namespace PIPELINE {
namespace MAX {
class CSceneClassContainer;
class CMaxDocument;
}
}

namespace MAXSHAPE {
struct SSceneShapes;
}

namespace NLMTLDOC {

class CMaxMaterialWriter;

class CMaxBackend : public IBackend, public MATBUILD::IMaterialParamsSource
{
public:
	/// A light node of the scene as the load read it, for the File set of the view's lighting: the
	/// lightmap decode of the shape exporter (LMSCENE::convertLightmapLight) and the export switches of
	/// the node.
	struct SFileLight
	{
		std::string Name;
		/// The decode read the light; Light holds nothing otherwise.
		bool Decoded = false;
		/// Checked for realtime, for lightmaps, marked as the sun.
		bool Realtime = true;
		bool Lightmapped = true;
		bool Sun = false;
		NL3D::CLightmapLight Light;
	};

	/// No object of the scene (a node without material).
	static const uint32 NoStorageIndex = 0xffffffff;

	CMaxBackend();
	~CMaxBackend() override;

	TDocumentKind kind() const override { return DocumentMax; }
	SBackendCapabilities capabilities() const override;
	bool load(const SLoadContext &context, SLoadResult &result) override;
	bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const override;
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
	QStringList writtenFiles() const override { return m_Written; }
	QStringList saveNotes() const override { return m_SaveNotes; }
	bool canEditMaterial(const CDocument &document, TNodeId id, QString *reason) const override;
	bool canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const override;
	bool canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const override;
	bool paramRange(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, float &minimum, float &maximum) const override;
	bool writesControllerValues() const override { return true; }
	bool canWriteParams(const CDocument &document, TNodeId id, const NLMTL::CMaterialParams &after, QString *reason) const override;
	void storedParams(const CDocument &document, TNodeId id, NLMTL::CMaterialParams &params, QStringList *replaced) const override;
	bool canRename(const CDocument &document, TNodeId id, const QString &name, QString *reason) const override;

	/// A hook for the tests alone, which the editor never sets: called by load() while it holds the shared build's
	/// lock, after the file was read (NULL: none). It lets a test hold a load at that point.
	static void setLoadHookForTests(void (*hook)());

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

	void freeScene();
	void mapNodes(PIPELINE::MAX::CSceneClassContainer *container);
	/// The structural changes and the values the writer cannot write; with apply the values are
	/// written into the writer's document. With overrideId, that material is taken with
	/// overrideParams instead of its parameters in the document.
	void collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, QStringList &notes,
	    TNodeId overrideId = NoNode, const NLMTL::CMaterialParams *overrideParams = nullptr) const;
	bool saveLocked(const CDocument &document, bool overwriteChanged, QString &error);
	/// rebuildShapes and tryRebuildShapes: wait for the shared build, or Busy when it is held.
	TRebuildOutcome rebuild(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error, bool wait);
	/// What the thread of the window takes as data from the scene, read under the shared build (the load,
	/// the reload of a save): the light nodes and the default animations of the shapes.
	void readSceneData();
	/// The nodes of the scene as document data (load, under the shared build).
	void readSceneNodes(SLoadResult &result, const MAXSHAPE::SSceneShapes &shapes);
	/// The zones of the patch nodes, built by the zone exporter's library as the zone process builds them; what
	/// the export makes of each patch node for readSceneNodes.
	void readZones(SLoadResult &result);

	PMAXLOAD::SLoadedMax m_Scene;
	std::vector<SFileLight> m_FileLights;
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
	std::vector<uint32> m_ShapeNodeIndex;
	std::map<TNodeId, SLoadedNode> m_LoadedNodes;
	QStringList m_Written;
	QStringList m_SaveNotes;
	SLoadContext m_Context;
	std::map<PIPELINE::MAX::CSceneClass *, TNodeId> m_NodeOf;
	std::map<TNodeId, PIPELINE::MAX::CSceneClass *> m_MaterialOf;
	std::map<TNodeId, NL3D::CMaterial> m_Fixed;
	/// Per shape of the document: the scene node it was built from.
	std::vector<PIPELINE::MAX::BUILTIN::INode *> m_ShapeNodes;
	/// Per node of the scene (id - 1): its object in the loaded scene, its storage index, and its material as
	/// the file was loaded (every save writes the file as loaded with the document's changes).
	std::vector<PIPELINE::MAX::BUILTIN::INode *> m_SceneNodeObjects;
	std::vector<uint32> m_SceneNodeIndex;
	std::vector<TNodeId> m_LoadedAssignment;
	/// What the zone export makes of a patch node (readZones): the words of the Scene panel, whether it writes a
	/// zone of it, the node's zone in SLoadResult::Zones.
	struct SZoneExport
	{
		QString Text;
		bool Exports = false;
		size_t Zone = 0;
	};
	std::map<const PIPELINE::MAX::BUILTIN::INode *, SZoneExport> m_ZoneExports;
	double m_SceneReadSeconds = 0.0;
	/// During a rebuild: the document whose parameters the build reads.
	const CDocument *m_Building;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_MAX_H */

/* end of file */
