/**
 * \file backend_assimp.h
 * \brief The backend of the model files assimp reads: the shapes through the mesh_utils import and
 * build steps, the materials by the assimp material names, their authoring record in the sidecar
 * '<model file name>.nel.gltf' beside the model, which saving writes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Binding of a named material, in the order of the shape process (meshUtilsMaterialSource): the
 * sidecar entry with its name (exactly as written, as the shape process's loader binds), else the
 * NeL data of the material in a glTF model file itself (by its place in the file), gives the
 * parameters from its nel_material_script object (BindingScript), or, without one, from its built keys
 * (BindingImported); a material with neither gets a new material's parameters seeded from assimp's
 * conversion of the model's material (BindingConverted). Every material of the built shapes is the one
 * its parameters build, so the view shows what the shape process builds once the document is saved.
 *
 * Where a save writes (storage): a glTF model (.gltf, .glb) keeps its NeL data in the file itself or in
 * the sidecar, every other format in the sidecar. The place is where the data is at the load (in the
 * file: the file; in a sidecar that holds materials: the sidecar; in both: the sidecar, which overrides
 * the file), or, with neither, the place the editor's setting prefers (SLoadContext::PreferStorageInFile).
 * The document can move the data from one place to the other (IBackend::metadataStorage and
 * setMetadataStorage, through CDocument::setMetadataStorage); the save after the
 * move writes it to the new place and takes it out of the old one. A write into the model file replaces
 * only the extras of the materials it writes (NLGLTF::CGltfExtrasPatch): every other byte stays.
 *
 * The import changes no process-wide state (CMeshUtilsSettings::ProjectConfiguration off: the session
 * read graphics/nel.cfg, and what it cannot give comes with SLoadContext::ConfigMessages), so that a load
 * runs in a thread of its own as a .max load does.
 *
 * A glTF written by the .max converter (asset.extras.nel_source) keeps its data in the file: the shape
 * process builds it through its exact route, which reads the file's own materials and no sidecar. Its
 * edited materials get the built keys the shape exporter builds (lightmaps keep the LightMap shader),
 * and the materials of a shape the lightmapper builds from the lightmap scene stored in the file are
 * read-only (the scene holds them as they were converted).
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

#ifndef NLMTLDOC_BACKEND_ASSIMP_H
#define NLMTLDOC_BACKEND_ASSIMP_H

#include <nel/misc/types_nl.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "backend.h"
#include "particle_system.h"
#include "sidecar.h"

#include "../../mesh_utils/gltf_nel_scene.h"
#include "../../mesh_utils/mesh_utils.h"
#include "../../nel_gltf/gltf_node_props.h"

namespace NLGLTF {
class CGltfExtrasPatch;
}

namespace NLMTLDOC {

class CAssimpBackend : public IBackend, public IMeshUtilsMaterialHook, public IMeshUtilsNodePropsHook, public INelGltfMaterialSource
{
public:
	CAssimpBackend();
	~CAssimpBackend() override;

	TDocumentKind kind() const override { return DocumentAssimp; }
	SBackendCapabilities capabilities() const override;
	QString lightsNotShown() const override;
	QString pacsPrimitivesNotShown() const override;
	/// A glTF of the converter: the levels of its multi-LOD shapes, as the export's own build makes them (SceneHelperLodLevel),
	/// and its particle systems (SceneHelperParticles, of the layouts that name their files). Another model: none.
	uint32 markersRead() const override
	{
		return m_NelSource ? (uint32)SceneHelperLodLevel | (m_ConverterLayout >= NLGLTF::NodeStateLayout ? (uint32)SceneHelperParticles : 0u) : 0u;
	}
	/// A glTF of the converter: the nodes that place the particle systems say them as the document holds them now, and so do
	/// the messages of the load, as the .max backend says them of the nodes of the .max file (particleSystemState).
	bool particleSystemsChanged(const CDocument &document, const std::vector<SDocParticleSystem> &systems, SRebuildResult &result) override;
	bool load(const SLoadContext &context, SLoadResult &result) override;
	uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const override;
	void meshCarries(bool &crop, bool &placement) const override;
	bool rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error) override;
	/// With changed properties of nodes: the import is built again with the properties the document has (the hook of
	/// the import, IMeshUtilsNodePropsHook), a node the properties keep out of the export or bring back changes the
	/// role of its shape, loses it or gets one, and the nodes say again what the export makes of them.
	TRebuildOutcome tryRebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error) override;
	bool save(const CDocument &document, QString &error) override;
	/// The model file or its sidecar, by where the next save puts the NeL data of the materials (metadataStorage).
	QString savedFile() const override;
	QStringList writtenFiles() const override;
	SSaveNotes saveNotes() const override { return m_SaveNotes; }
	std::unique_ptr<IBackend> newInstance() const override { return std::unique_ptr<IBackend>(new CAssimpBackend()); }
	NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const override;
	/// A glTF of the .max converter: the lightmap scene it carries (asset.extras.nel_lmscene, what the
	/// shape exporter's --lm-scene wrote for the .max file), as converted. Another model has none: nothing
	/// in it says which surfaces take lightmaps and with which lights.
	std::unique_ptr<ILightmapSceneSource> lightmapSceneSource(const CDocument &document, const std::shared_ptr<IBackend> &self,
	    QString &reason) const override;
	/// In the model file or in the sidecar: where the data is at the load (both: the sidecar, which
	/// overrides the file), else SLoadContext::PreferStorageInFile; not a glTF: the sidecar.
	SMetadataStorage metadataStorage() const override;
	bool setMetadataStorage(bool inFile, QString *reason) override;
	/// The save into the model file (saveWithModelFile, every check and verification of it) written to target instead:
	/// the NeL data the sidecar holds goes into the copy as a move into the file takes it, a material that cannot hold
	/// its data in the copy refuses the copy. The external buffers of the model are copied beside it, named after it
	/// ('<name>.bin', '<name>_<n>.bin' for several), their "uri" written again (every other byte of the JSON stays); the
	/// images keep the names the file gives (the textures are found through the project's texture folders). Refused: a
	/// target that is read-only, a sidecar beside the target (it would override the data inside), a buffer outside the
	/// folders the import reads.
	bool writeGltfCopy(const CDocument &document, const QString &target, QStringList &written, SSaveNotes &notes, QString &error) override;
	/// What the mesh build consumes is part of the meshes, which are built from the model file and not
	/// from the parameters (mesh_utils; a glTF of the .max converter carries the meshes the converter
	/// built): the map channel and the crop of a texture slot, its placement while the texture matrix is
	/// not exported (baked into the UVs), the vertex colour and vertex alpha flags and channel, the
	/// lightmap channel; for a glTF of the converter whether the texture matrix is exported too (it
	/// decided whether the placement was baked into the stored UVs). Refused with what to do instead.
	bool canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const override;
	/// A glTF of the .max converter carries the animation the game plays as a built blob, which an edit of
	/// a key list does not regenerate: refused there.
	bool canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const override;
	/// The keys of a placement: in a glTF of the .max converter, the value at frame 0 is in the texture matrix, or in the UVs
	/// the conversion baked (meshCarries), or nowhere for a layout whose UVs carry the crop alone, and the animation the game
	/// plays is the default animation the conversion built (the keys shown do not build it again); in another model, the value
	/// at frame 0 is in the texture matrix or nowhere (the UVs are the model's), and its export writes no animation of a material.
	std::string placementAnimationNote(const CDocument &document, TNodeId material, const NLMTL::CMaterialParams &params, bool turn) const override;
	/// The same rules for the result of any edit (presets, several values at once): no part of the mesh
	/// changes (a texmap given or taken takes its fields with it), the texture matrix is not turned off
	/// while a placement it would bake differs from the default, no track of a glTF of the converter
	/// changes.
	bool canWriteParams(const CDocument &document, TNodeId id, const NLMTL::CMaterialParams &after, QString *reason) const override;
	/// The material of a primitive of a glTF that is not one of the .max converter: written as the
	/// "material" index of the primitive in the file (every node that shows the mesh takes it). Refused
	/// with the reason for the other formats, a glTF of the converter, a file the editor cannot write or
	/// pair with the import, a material assimp did not import, and no material.
	bool canAssignMaterial(const CDocument &document, TSceneNodeId node, sint primitive, TNodeId material, QString *reason) const override;

	//! \name The NeL properties of the nodes
	//@{
	/// A glTF of the .max converter of a layout before the third (its export does not read the properties of its nodes),
	/// a sidecar whose node part the export cannot use.
	QString nodePropsUnavailable() const override { return m_NodePropsUnavailable; }
	/// The properties of a node are kept as the member nel_props of its NeL data, by the keys of the property table
	/// (NLGLTF::CGltfNodeProps), where the NeL data of the node is: in its entry of the sidecar, which binds it by
	/// its name, or in its own extras in a glTF model file. A node without NeL data gets it where the NeL data of
	/// the model is kept (metadataStorage). A glTF of the .max converter keeps it in the file. Refused, with the
	/// reason: a node that has NeL data in both places, a node a sidecar cannot bind (no name, or the name of
	/// several nodes, or a name that differs only by letter case from that of another node whose entry the save
	/// writes), a node the editor cannot match to the file or write into, a converter's file of a layout whose
	/// properties the export does not read, and in a converter's file the rows a .max file does not store.
	bool canEditNodePropsTogether(const CDocument &document, const std::vector<TSceneNodeId> &nodes, QString *reason) const override;
	bool canEditNodeProp(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    QString *reason) const override;
	/// The value as given: the JSON of the file holds every character, and each row is a member of its own.
	bool nodePropEdit(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
	    std::vector<std::pair<NLSCENEPROPS::TNodeProp, SNodePropState>> &after, uint *replaced, QString *reason) const override;
	/// A glTF of the .max converter: what the export does not build from the node once the row is changed (the
	/// shape of the node while its own switches let it give one, the multi-LOD shapes it is a level of, the outputs the
	/// file holds as they were written at the conversion but those it writes all the same). Another model: that
	/// its export, which builds shapes and a skeleton, does not read the row, or what it makes of it.
	QString nodePropNote(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const override;
	/// Refused: a model binds its nodes to their NeL data by their names, and a glTF saved from a .max file binds the outputs
	/// of the export it holds to them so too; the name is changed where the model is made.
	bool canRenameNode(const CDocument &document, TSceneNodeId node, const QString *name, QString *reason) const override;
	//@}

	// IMeshUtilsMaterialHook
	void bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material) override;
	// IMeshUtilsNodePropsHook: during a rebuild, the properties the document has for a node that takes edits
	const NLSCENEPROPS::INodePropSource *nodeProps(sint fileNode, const std::string &name) override;
	// INelGltfMaterialSource: during a rebuild of the shapes of a glTF of the converter, a material the document edited since the
	// load, as its parameters build it for the shapes (the others are the materials of the file, as the view shows them)
	bool nelGltfMaterial(uint fileMaterial, NL3D::CMaterial &material) override;

	/// The node id of an assimp material index.
	static TNodeId nodeIdOf(uint materialIndex) { return (TNodeId)(materialIndex + 1); }

	/// The lights of the scene the last load imported (the import the document shows), as assimp gave
	/// them; empty before a load and for a model without lights.
	const std::vector<CMeshUtilsLight> &importLights() const { return m_Lights; }

private:
	/// Where the NeL data of the model's materials is saved.
	enum TStorage
	{
		/// '<model file name>.nel.gltf' beside the model.
		StorageSidecar,
		/// The extras of the materials of the glTF model file itself.
		StorageModelFile
	};
	/// Whether the data may be saved in place s; false with the reason (not a glTF, a glTF of the .max
	/// converter, material data the other place cannot hold, a file the editor cannot write into).
	bool canStoreIn(TStorage s, QString *reason = nullptr) const;
	/// What to know about the place (both places hold data and the sidecar wins, the data is moving);
	/// empty when there is nothing to say.
	QString storageNote() const;
	/// What the next save does with the place of the data or the entries of the sidecar, each with its few words
	/// (SMetadataStorage::Notes): what the note says but for the assignments, which every save writes the same way.
	std::vector<SProblem> storageNotes() const;
	/// What the note says of the place of the NeL data alone (a move, both places), with a few words for it in \a label:
	/// storageNote adds the assignments.
	QString storagePlaceNote(QString *label = nullptr) const;
	/// SMetadataStorage::Targets: the two files of a glTF whose NeL data is in the sidecar.
	QString saveTargets() const;
	/// Why a key is part of the mesh for parameters like these (canEditParam), with what the UVs of the file carry of
	/// it (meshCarries: a glTF of the .max converter the crop, and the placement from the layout 4 on; another model
	/// neither); empty when it is not.
	QString meshSideReason(const NLMTL::CMaterialParams &params, const NLMTL::CParamKey &key) const;
	/// The end of a reason of meshSideReason and canEditTrack: where the data comes from, what to do.
	QString meshRemedy() const;

	/// What the load decided for one named material.
	struct SBound
	{
		NLMTL::CMaterialParams Params;
		TBinding Binding;
		std::vector<SProblem> Problems;
		bool Ok;
		/// The one of Problems that says that the built keys of the entry build another material than its record, -1
		/// when none (the load says it with the keys that differ where it compares the entry, sidecarDifferenceOf)
		sint BuiltDiffers;

		SBound()
		    : Binding(BindingConverted)
		    , Ok(false)
		    , BuiltDiffers(-1)
		{
		}
	};

	/// What the next save of the sidecar replaces of the entry of a material nobody edited: the save writes the entry of
	/// every material bound by a NeL Material record again from the record (sidecarMaterialOf), so a value the file
	/// holds that the record does not give is replaced (sidecarReplacedValues).
	struct SSidecarDifference
	{
		std::string Name;
		std::vector<SSidecarReplaced> Replaced;
		/// The entry has no built keys: the export passes it by until the save writes them
		bool WithoutBuiltKeys = false;
	};
	/// What a save of the sidecar alone does with a material of the model: false when it writes no entry for it; else m
	/// is what it writes (Verbatim: the entry as it was). builds is false, with the build error in why, for a material
	/// whose parameters do not build: its entry, when it has one, is written back as it was. The save and the comparison
	/// of the entries with what a save writes (sidecarDifferenceOf) both ask this function.
	bool sidecarMaterialOf(const std::string &name, TBinding binding, const NLMTL::CMaterialParams &params, bool edited, SSidecarMaterial &m,
	    bool &builds, std::string &why) const;
	/// What the next save of the sidecar replaces of the entry of a material that is not edited; false when the save does
	/// not write its entry again from the record, or replaces nothing. inFile is the entry as the file has it (the
	/// values are quoted with its digits). problem receives why the entry cannot be compared (the writer refuses the
	/// material: the save refuses it too).
	bool sidecarDifferenceOf(const std::string &name, TBinding binding, const NLMTL::CMaterialParams &params, const NLGLTF::CJsonValue *inFile,
	    SSidecarDifference &difference, QString &problem) const;
	/// The differences of every material of the document, after a save changed the sidecar (m_SidecarDifferences).
	void refreshSidecarDifferences(const CDocument &document);
	/// What the storage note says of m_SidecarDifferences; empty when the next save replaces nothing.
	QString sidecarDifferencesNote() const;

	bool importAndBuild(CMeshUtilsScene &scene, QString &error);
	/// Whether the shape process can use the node part of the sidecar (a clean one, read); the reason
	/// when not
	bool nodePartUsable(std::string &problem) const;
	bool buildForShapes(const NLMTL::CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const;
	/// The material the built keys written for the parameters hold: as the shape process builds them for
	/// the place (a glTF of the .max converter: as the shape exporter does, lightmaps with their shader).
	bool buildForStorage(const NLMTL::CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const;
	/// Reads the model's own NeL data from its bytes (m_ModelBytes): m_InFile, m_NelSource (with m_NelGltfProblem,
	/// m_NelGltfWarnings and m_NameMismatch), m_FileUnwritable, m_FileMaterialProblems, m_LightmapMaterials.
	void readModelFile();
	/// The material index of a top-level node (its id - 1).
	static uint indexOf(TNodeId id) { return (uint)(id - 1); }
	/// The model file's own NeL data of a material (NULL without an entry).
	const SSidecarEntry *inFileEntry(uint index) const;
	/// The save to the sidecar alone, when the data stays there.
	bool saveSidecarOnly(const CDocument &document, QString &error);
	/// The primitives whose material in the file (as loaded or last saved) differs from the document's:
	/// (file mesh, primitive) to the file's material index. False, with the reason, when one cannot be told.
	bool primitiveChanges(const CDocument &document, const NLGLTF::CGltfExtrasPatch &patch, std::map<std::pair<uint, uint>, sint> &changes,
	    QString &error) const;
	/// The nodes of the import as document data (load).
	void readSceneNodes(const CMeshUtilsScene &scene, SLoadResult &result) const;
	/// A built shape of the import as the document holds it: its materials by slot.
	void takeShape(const CMeshUtilsShape &shape, SDocShape &d) const;
	/// The role of a shape takeShape gave the role of a portal, by the rows of its node: the import says of a node that it
	/// is a portal or a cluster, the row accel.type which of the two (acceleratorRole). Without rows it stays as it is.
	static void acceleratorRoleOf(SDocShape &d, const CNodePropValues *rows);
	/// A save that writes into the model file, or moves the data between the places, with the materials of
	/// the primitives; primitivesOnly writes only those (the NeL data stays in the sidecar).
	bool saveWithModelFile(const CDocument &document, QString &error, bool primitivesOnly = false);
	/// The end of saveWithModelFile for writeGltfCopy: the copy and its buffers written, verified on disk.
	bool writeCopyFiles(const std::string &model, QString &error);
	/// During writeGltfCopy: its target, and the files it wrote.
	std::string m_CopyTarget;
	QStringList m_CopyWritten;

	SLoadContext m_Context;
	std::string m_Path;
	std::string m_SidecarPath;
	SFileStamp m_ModelStamp;
	/// The model is a glTF the .max converter wrote: its materials are in its own extras. Told by the check the export
	/// goes by (checkNelGltfBytes of mesh_utils), which also gives:
	bool m_NelSource;
	/// what the export cannot read of such a file (its container, its buffers), empty when it reads it;
	std::string m_NelGltfProblem;
	/// what it reads of it in a way the format does not quite give (SNelGltfCheck::Warnings);
	std::vector<std::string> m_NelGltfWarnings;
	/// a name of such a file that does not fit its bytes (a binary glTF named .gltf), empty when it fits.
	std::string m_NameMismatch;
	SSidecarContent m_Sidecar;
	/// The import reads the model's sidecar (its node properties) as the shape process does
	bool m_UseModelSidecar = true;
	/// The model is a .gltf or .glb: it may hold its NeL data itself.
	bool m_Gltf = false;
	/// Its bytes as loaded (or last saved), and its own NeL data read from them.
	std::string m_ModelBytes;
	SSidecarContent m_InFile;
	/// The import reads the model's own NeL data as the shape process does (off when it is damaged).
	bool m_UseModelExtras = true;
	/// Why the editor cannot write into the model file (its JSON, a .glb it cannot rewrite); empty when
	/// it can.
	std::string m_FileUnwritable;
	/// Per material of the file: why its extras cannot take NeL data (an extras of another type than an
	/// object, given twice); empty when they can.
	std::vector<std::string> m_FileMaterialProblems;
	/// Why the editor cannot write the materials of the primitives of the file (NLGLTF::CGltfExtrasPatch::
	/// meshesProblem), and per (mesh, primitive) of the file why it cannot write that one's; empty when it can.
	std::string m_MeshesProblem;
	std::map<std::pair<uint, uint>, std::string> m_PrimitiveProblems;
	/// Materials of a glTF of the .max converter that a shape of its lightmap scene uses (read-only).
	std::set<uint> m_LightmapMaterials;
	TStorage m_Storage = StorageSidecar;
	TStorage m_SavedStorage = StorageSidecar;
	/// The sidecar holds materials while the file holds its own data too.
	bool m_BothPlaces = false;
	QStringList m_Written;
	/// The entries of the sidecar that match no material of the model (written back as they were).
	std::vector<std::string> m_KeptEntries;
	/// What the next save of the sidecar replaces in the entries of materials nobody edited, as the load found it and as
	/// it is after each save that wrote the sidecar (the storage note says it before the save does it).
	std::vector<SSidecarDifference> m_SidecarDifferences;
	std::vector<CMeshUtilsMaterial> m_Materials;
	std::vector<CMeshUtilsLight> m_Lights;
	std::map<uint, SBound> m_Bound;
	/// During a rebuild: the document whose parameters the hook gives the build.
	const CDocument *m_Building;
	/// After a save that wrote materials of primitives into the model file: a glTF import holds only the
	/// materials its primitives use, in the order it meets them, so the import of the file on disk no longer
	/// numbers its materials as the load's did. m_DiskMaterials: the materials of the file its primitives
	/// use since that save (-1: the importer's default, for a primitive without one).
	bool m_PrimitivesSaved = false;
	std::set<sint> m_DiskMaterials;
	/// During a rebuild after such a save: per material of the import, the load's (an index of m_Materials);
	/// empty when they are the same.
	std::vector<sint> m_ImportToLoaded;
	/// The load's material index of a material of the import being built (m_ImportToLoaded); m_Materials.size()
	/// for one it does not know.
	uint loadedIndexOf(uint importIndex) const;
	/// During a rebuild, between the import and the build: maps the import's materials to the load's and gives
	/// every mesh of the document's primitives its material (CMeshUtilsScene::setMeshMaterials). False, with
	/// the reason, when the import does not hold a material the document shows.
	bool mapImport(const CDocument &document, CMeshUtilsScene &scene, QString &error);
	bool importModel(CMeshUtilsScene &scene, QString &error);
	bool buildModel(CMeshUtilsScene &scene, QString &error);
	/// The materials of the file no primitive uses (assimp leaves them out of the import): the file's index
	/// of each node of them, by id.
	std::map<TNodeId, uint> m_FileOnlyMaterials;
	/// What the last save kept as it was and why, the sidecar it removed (saveNotes).
	SSaveNotes m_SaveNotes;

	/// Where the NeL properties of one node of the scene are, as the load or the last save found them.
	struct SNodeStore
	{
		/// The node of the glTF file it is; -1 for another format and for an import that is not paired with the file.
		sint FileNode = -1;
		/// The name a sidecar binds it by (the name of the import; the stem of the file for a root without a name),
		/// and how many nodes of the scene have it.
		std::string Name;
		uint NameCount = 0;
		/// The model file holds NeL properties in the extras of the node; the sidecar has an entry of its name that does.
		bool InFile = false;
		bool InSidecar = false;
		/// Why the extras of its node in the file cannot be edited; empty when they can.
		std::string FileProblem;
		/// A glTF of the converter: the node has the data of a shape, and that shape is one the file holds whole.
		bool ShapeData = false;
		bool WholeShape = false;
		/// A glTF of the converter: the nodes whose multi-LOD shape the export builds with this node as a level
		/// (nelGltfLodMasters).
		std::vector<TSceneNodeId> LodMasters;
	};
	/// The stores of the nodes (by id - 1), and what each node stores in the files (m_SavedNodeProps).
	std::vector<SNodeStore> m_NodeStores;
	std::vector<CNodePropValues> m_SavedNodeProps;
	std::map<sint, TSceneNodeId> m_NodeOfFileNode;
	std::map<std::string, TSceneNodeId> m_NodeOfName;
	/// Why no node of the model takes property edits (a converter's file of a layout before the third, NeL data
	/// the import does not read); empty when they do.
	QString m_NodePropsUnavailable;
	/// A glTF of the converter: the layout of its NeL data, and per row the outputs it holds as they were written at the
	/// conversion that its export leaves out once the row changed (nelGltfKeptOutputsChangedBy, a mask of
	/// NLSCENEPROPS::TKeptOutput).
	int m_ConverterLayout = -1;
	std::vector<uint32> m_KeptOutputsChangedBy;
	/// A glTF of the converter: the outputs of the export of its .max file that it holds as they were written
	/// (nelGltfKeptOutputs, the same mask).
	uint32 m_KeptOutputs = 0;
	/// The rows each node stores, read from the JSON of the model file and of the sidecar (either NULL: none) as
	/// the import reads them; stores, when given, receives where each node has them. Needs the FileNode and the
	/// Name of m_NodeStores.
	void readNodeRows(const NLGLTF::CJsonValue *fileRoot, const NLGLTF::CJsonValue *sidecarRoot, std::vector<CNodePropValues> &rows,
	    std::vector<SNodeStore> *stores) const;
	/// After the import of a load: m_NodeStores and the rows of the nodes, and of each node the kinds of rows the
	/// export reads on it.
	void loadNodeProps(const CMeshUtilsScene &scene, SLoadResult &result);
	/// Where a save writes the properties of a node (inFile: the extras of its node in the model file, else its
	/// entry in the sidecar); false with the reason when it can write them nowhere: in the sidecar also when another
	/// node whose name differs only by letter case has an entry there, or gets one from the properties the document
	/// gives it (the export refuses two such entries).
	bool nodeWriteTarget(const CDocument &document, TSceneNodeId node, bool &inFile, QString *reason, bool atSave = false) const;
	/// Whether the sidecar has an entry of a node once the document is saved as it is: the entry it has, kept, or the one
	/// the properties of the node make; false for an entry the save drops (every property of the node taken out, and
	/// nothing else in the entry). Asked of the writer of the save itself (sidecarRootWithNodes).
	bool sidecarEntryAfterSave(const CDocument &document, TSceneNodeId node) const;
	/// The nodes whose properties in the document are not those of the files, each with where they go. False, with
	/// the reason, when one of them can be written nowhere. forCopy: every node goes into the file (writeGltfCopy).
	bool changedNodeProps(const CDocument &document, bool forCopy, std::vector<TSceneNodeId> &toFile, std::vector<TSceneNodeId> &toSidecar,
	    QString &error) const;
	/// The older keys of the vocabulary of nodes (SNodePropDesc::SidecarKey) a save takes out where the rows they are
	/// of are in nel_props now: per node, the keys.
	typedef std::vector<std::pair<TSceneNodeId, std::vector<std::string>>> TMovedKeys;
	/// Records the properties of nodes in a patch of the model file: the member nel_props written again, its members
	/// that are no value of a row kept as they are written (NLGLTF::keptNodePropsMembers), the older keys taken out
	/// (moved receives those whose rows the node stores).
	bool patchNodeProps(const CDocument &document, const std::vector<TSceneNodeId> &nodes, NLGLTF::CGltfExtrasPatch &patch, TMovedKeys &moved,
	    QString &error) const;
	/// The root of the sidecar (SSidecarContent::RootJson, or none) with the properties of nodes in their entries,
	/// as compact JSON: what writeSidecarText keeps of it is the nodes of the next sidecar. moved: as patchNodeProps.
	bool sidecarRootWithNodes(const CDocument &document, const std::vector<TSceneNodeId> &nodes, std::string &root, TMovedKeys &moved,
	    QString &error) const;
	/// The note of a save that took older keys out of a file (fileName) where their rows are in nel_props now.
	QString movedKeysNote(const CDocument &document, const QString &fileName, const TMovedKeys &moved) const;
	/// Whether the text a save writes into the sidecar (after) holds every number of the sidecar as it is on disk
	/// (before; empty: none) that the editor does not own, outside the entries of the materials: the sidecar is
	/// written at the precision of a float, which would change a number that holds more (0.1 becomes 0.100000001) or
	/// one beyond the range of a float (1e39 becomes 0.0). A value of a row is compared as the row reads it, and not
	/// at all on the nodes the save writes (written: their rows are the document's, which the read-back verifies).
	/// Of the entry of a material the save writes again from the material (regenerated: the names of those) the
	/// members the writer owns are not compared; every other entry of a material is written again as it was read,
	/// so all of its numbers are compared. False, with the number, its place and what it would become in problem.
	bool sidecarValuesKept(const std::string &before, const std::string &after, const std::vector<TSceneNodeId> &written,
	    const std::set<std::string> &regenerated, QString &problem) const;
	/// Whether the properties the files would give every node are those of the document (fileBytes: the model
	/// file, sidecarText: the sidecar, empty: none, and not read for a model whose sidecar the document does not
	/// use); mismatch names the first that is not, and two roots of the skeleton the files would give. notYet: the
	/// nodes a later step of the save writes, which are as the files had them.
	bool nodePropsReadBack(const CDocument &document, const std::string &fileBytes, const std::string &sidecarText, const std::set<TSceneNodeId> &notYet,
	    QString &mismatch) const;
	/// The names of the node entries of the sidecar, by their letters in lower case (the reader of the export
	/// refuses two entries whose names differ only by letter case).
	std::map<std::string, std::string> m_SidecarNodeNames;
	/// Reads m_NodeStores (where each node has its properties) and m_SavedNodeProps from the files as loaded or
	/// last saved (m_ModelBytes, m_Sidecar).
	void refreshNodeStores();
	/// The files of a save (save: then the files hold the properties of the nodes).
	bool saveFiles(const CDocument &document, QString &error);
	/// After a save: the files hold what the document has.
	void nodePropsSaved(const CDocument &document);
	/// A node of the import as the document describes it (readSceneNodes), with the shapes of the document it
	/// builds (docShape: per shape of the import, its index in the document's shapes, -1: none). A glTF of the converter
	/// (converter given): the shapes are those of the export's own build (docShape: per shape of converter), the node one
	/// it builds a shape of, or a level of the multi-LOD shape of another node, as the export builds them.
	void describeNode(const CMeshUtilsScene &scene, size_t index, const std::vector<int> &docShape, const std::vector<std::string> &converted,
	    SSceneNode &s, const std::vector<SNelGltfShape> *converter = nullptr) const;

	//! \name The shapes of a glTF of the converter: built by the export's own build (buildNelGltfShapes), not by the import
	//@{
	/// The shapes the export builds of the file as loaded or last saved; with a document, of the file as a save would write
	/// the properties of its nodes, and with the materials it edited (m_Building set to it, nelGltfMaterial). lines: what the
	/// export says of the nodes. False with the reason when the export refuses the file, or does not read it.
	bool buildConverterShapes(const CDocument *document, std::vector<SNelGltfShape> &shapes, std::vector<std::string> &lines, QString &error);
	/// A shape of that build as the document holds it: named after its node, placed where the import places the node, its
	/// materials those of the document the materials of the file are, its levels the nodes of the scene (m_ConverterNodes;
	/// rows: the properties of its node, which tell a portal from a cluster).
	void takeConverterShape(const SNelGltfShape &shape, const CNodePropValues *rows, SDocShape &d) const;
	/// The material of the document of a material of the file (its index in "materials"); NoNode for one it does not have.
	TNodeId documentMaterialOfFile(uint fileMaterial) const;
	/// Per node of the file (its index in "nodes"), the node of the import it is (as the load read it): its index in the
	/// nodes of the import (-1: none), the name it has in the scene, and where the import places it.
	struct SConverterNode
	{
		sint Scene = -1;
		QString Name;
		NLMISC::CMatrix World;
	};
	std::vector<SConverterNode> m_ConverterNodes;
	/// Per shape of the document of a glTF of the converter: the node of the file it is built from.
	std::vector<sint> m_ConverterShapeNodes;
	/// The default animations of the shapes a glTF of the converter holds as the shape process wrote them (nel_shape_anims), by the
	/// names of their nodes: the bytes of each NL3D::CAnimation (readModelFile).
	std::map<std::string, std::vector<uint8>> m_ShapeAnims;
	/// The entries of nel_shape_anims the view does not play, which do not read or fail a check of the view: the name of the node
	/// and why (readModelFile; said with the load).
	std::vector<std::pair<std::string, std::string>> m_ShapeAnimProblems;
	//@}
	/// A glTF of the converter, after describeNode: what the export makes of a node whose object the file does not
	/// carry on the node (a light, a PACS primitive, a particle system, a member of an instance group), said from the
	/// rows the node stores as the .max backend says it of the same node, with the outputs the file holds as they
	/// were written that the export writes it from and leaves out once a row that went into them is changed (the table
	/// of the notes of the rows: m_KeptOutputsChangedBy, m_KeptOutputs). objectKind: what the converter says the
	/// object of the node was (CMeshUtilsNode::ObjectKind); particleFile: the file a particle system names
	/// (CMeshUtilsNode::ParticleFile), whose system the view runs where it finds the file, as for the .max file, with the
	/// marker of Particle Systems (the problem mark where the view draws none: particleSystemState of the system as the
	/// document holds it now). Another node, and a node that says something already, is left as it is.
	void describeKeptData(SSceneNode &s, const std::string &objectKind, const std::string &particleFile, const CNodePropValues *rows) const;
	/// The particle folders of the project (those of the load's context, as the .max backend takes them) and what was found of
	/// each file a particle system names (lookUpParticleFile), listed at the first particle system a load meets.
	mutable std::unique_ptr<CParticleFiles> m_ParticleFolders;
	mutable std::map<std::string, SParticleFileLookup> m_ParticleLookups;
	const SParticleFileLookup &particleLookup(const std::string &authored) const;
	/// The particle systems as the document holds them now (particleSystemsChanged), by the string the file stores; and the
	/// system of a string as the document holds it, else as the load found its file.
	std::map<std::string, SDocParticleSystem> m_ParticleSystemsNow;
	SDocParticleSystem particleSystemNow(const std::string &authored) const;
	/// A node of a glTF of the converter that places the particle system of a file: the node as describeNode said it, before
	/// describeKeptData says its system, what the converter says its object was and the file; by the id of the node. The load
	/// and each rebuild of the nodes keep them (keepParticleNode), particleSystemsChanged says them again.
	struct SParticleNode
	{
		SSceneNode Described;
		std::string ObjectKind;
		std::string File;
	};
	std::map<TSceneNodeId, SParticleNode> m_ParticleNodes;
	/// Keeps the node s as an SParticleNode when describeKeptData said it places the particle system of a file (described: the
	/// node as describeNode said it), else forgets the node of its id.
	void keepParticleNode(const SSceneNode &described, const SSceneNode &s, const std::string &objectKind, const std::string &particleFile);
	/// What the load says of the particle systems of the nodes (not found, not loaded, several files of a name), as they are
	/// now, as the load of the .max file says it of its nodes; and what it said last.
	std::vector<SProblem> particleMessages() const;
	std::vector<SProblem> m_ParticleMessages;
	/// What the extras of the nodes of a converter's file say of the shape process, per node of the file.
	void convertedWords(std::vector<std::string> &converted, std::vector<SProblem> *messages) const;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_ASSIMP_H */

/* end of file */
