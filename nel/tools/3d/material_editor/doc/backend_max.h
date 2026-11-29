/**
 * \file backend_max.h
 * \brief The backend of .max files: the scene through the .max library, the shapes through the shape
 * exporter's in-memory build (MAXSHAPE::buildSceneShapes, skinned meshes rigid, lightmaps with the
 * normal shader), the NeL materials through the exporter's extraction into their script-level
 * parameters. Rebuilds give the build the edited parameters (MATBUILD::IMaterialParamsSource).
 * Saving is not available yet: another stage adds the writer; changesSinceLoad of the document and
 * sceneMaterial() here give it what it needs.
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

#ifndef NLMTLDOC_BACKEND_MAX_H
#define NLMTLDOC_BACKEND_MAX_H

#include <nel/misc/types_nl.h>
#include <nel/3d/material.h>

#include <map>
#include <vector>

#include "backend.h"

#include "../../pipeline_max_export_common/max_load.h"
#include "../../pipeline_max_export_shape/material_build.h"

namespace NLMTLDOC {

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

	// MATBUILD::IMaterialParamsSource: the current parameters of an edited NeL material during a rebuild
	const NLMTL::CMaterialParams *materialParams(PIPELINE::MAX::CSceneClass *mtl) const override;

	/// The material scene object of a node (NULL for an unknown id).
	PIPELINE::MAX::CSceneClass *sceneMaterial(TNodeId id) const;
	/// The loaded scene; valid as long as the backend.
	PMAXLOAD::SLoadedMax &scene() { return m_Scene; }

private:
	void freeScene();

	PMAXLOAD::SLoadedMax m_Scene;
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
