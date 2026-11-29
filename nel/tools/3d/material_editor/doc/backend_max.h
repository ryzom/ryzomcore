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
 * document helper (temporary file, verify, one-time <name>.max.bak), and then every material of
 * the saved file is read again with the exporter's extraction and compared with the document; a
 * difference puts the file back as it was and fails the save. A save refuses a file that changed on
 * disk since it was loaded or last saved. The capability queries below tell before an edit what
 * a save can write, per material and per parameter, with the reason.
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
#include <nel/3d/material.h>

#include <map>
#include <memory>
#include <vector>

#include "backend.h"

#include "../../pipeline_max_export_common/max_load.h"
#include "../../pipeline_max_export_shape/material_build.h"

namespace PMAXDOC {
class CMaxDocument;
}

namespace PIPELINE {
namespace MAX {
class CSceneClassContainer;
}
}

namespace NLMTLDOC {

class CMaxMaterialWriter;

class CMaxBackend : public IBackend, public MATBUILD::IMaterialParamsSource
{
public:
	CMaxBackend();
	~CMaxBackend() override;

	TDocumentKind kind() const override { return DocumentMax; }
	SBackendCapabilities capabilities() const override;
	bool load(const SLoadContext &context, SLoadResult &result) override;
	bool fixedMaterial(TNodeId id, NL3D::CMaterial &material) const override;
	uint32 refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const override;
	bool rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
	    QString &error) override;
	bool save(const CDocument &document, QString &error) override;
	NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const override;
	QStringList writtenFiles() const override { return m_Written; }

	// MATBUILD::IMaterialParamsSource: the current parameters of an edited NeL material during a rebuild
	const NLMTL::CMaterialParams *materialParams(PIPELINE::MAX::CSceneClass *mtl) const override;

	/// The material scene object of a node (NULL for an unknown id).
	PIPELINE::MAX::CSceneClass *sceneMaterial(TNodeId id) const;
	/// The loaded scene; valid as long as the backend (a save loads the saved file into it again).
	PMAXLOAD::SLoadedMax &scene() { return m_Scene; }
	/// The storage index of a node's material in the file (the same in every load of it); false for
	/// an id the load did not make.
	bool storageIndex(TNodeId id, uint32 &index) const;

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
	/// After a successful save: what was not kept in step on the Standard delegates (the exporter
	/// does not read those; the modelling program shows them).
	const QStringList &saveNotes() const { return m_SaveNotes; }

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
	/// written into the writer's document.
	void collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, QStringList &notes) const;

	PMAXLOAD::SLoadedMax m_Scene;
	/// The file as loaded (every save writes it with the document's changes) and as it should be on
	/// disk now (as loaded or last saved).
	std::vector<uint8> m_LoadedImage;
	std::vector<uint8> m_DiskImage;
	/// The file as loaded, parsed for the capability queries.
	std::unique_ptr<PMAXDOC::CMaxDocument> m_Loaded;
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
	/// During a rebuild: the document whose parameters the build reads.
	const CDocument *m_Building;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_MAX_H */

/* end of file */
