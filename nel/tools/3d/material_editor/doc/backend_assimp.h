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
#include "sidecar.h"

#include "../../mesh_utils/mesh_utils.h"

namespace NLGLTF {
class CGltfExtrasPatch;
}

namespace NLMTLDOC {

class CAssimpBackend : public IBackend, public IMeshUtilsMaterialHook
{
public:
	CAssimpBackend();
	~CAssimpBackend() override;

	TDocumentKind kind() const override { return DocumentAssimp; }
	SBackendCapabilities capabilities() const override;
	bool load(const SLoadContext &context, SLoadResult &result) override;
	uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const override;
	bool rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error) override;
	bool save(const CDocument &document, QString &error) override;
	QStringList writtenFiles() const override;
	QStringList saveNotes() const override { return m_SaveNotes; }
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
	bool writeGltfCopy(const CDocument &document, const QString &target, QStringList &written, QStringList &notes, QString &error) override;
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

	// IMeshUtilsMaterialHook
	void bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material) override;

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
	/// What the note says of the place of the NeL data alone (a move, both places): storageNote adds the
	/// assignments.
	QString storagePlaceNote() const;
	/// SMetadataStorage::Targets: the two files of a glTF whose NeL data is in the sidecar.
	QString saveTargets() const;
	/// Why a key is part of the mesh for parameters like these (canEditParam); empty when it is not.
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

		SBound()
		    : Binding(BindingConverted)
		    , Ok(false)
		{
		}
	};

	bool importAndBuild(CMeshUtilsScene &scene, QString &error);
	/// Whether the shape process can use the node part of the sidecar (a clean one, read); the reason
	/// when not
	bool nodePartUsable(std::string &problem) const;
	bool buildForShapes(const NLMTL::CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const;
	/// The material the built keys written for the parameters hold: as the shape process builds them for
	/// the place (a glTF of the .max converter: as the shape exporter does, lightmaps with their shader).
	bool buildForStorage(const NLMTL::CMaterialParams &params, NL3D::CMaterial &material, std::vector<std::string> &errors) const;
	/// Reads the model's own NeL data from its bytes (m_ModelBytes): m_InFile, m_NelSource,
	/// m_FileUnwritable, m_FileMaterialProblems, m_LightmapMaterials.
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
	/// The model is a glTF the .max converter wrote: its materials are in its own extras.
	bool m_NelSource;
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
	QStringList m_SaveNotes;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_ASSIMP_H */

/* end of file */
