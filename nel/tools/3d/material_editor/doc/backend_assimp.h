/**
 * \file backend_assimp.h
 * \brief The backend of the model files assimp reads: the shapes through the mesh_utils import and
 * build steps, the materials by the assimp material names, their authoring record in the sidecar
 * '<model file name>.nel.gltf' beside the model, which saving writes.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Binding of a named material: the sidecar entry with its name (ASCII case-insensitive, as the shape
 * process's loader binds) gives the parameters from its nel_material_script object (BindingScript),
 * or, without one, from its built keys (BindingImported); a
 * material without an entry gets a new material's parameters seeded from assimp's conversion of the
 * model's material (BindingConverted). Every material of the built shapes is the one its
 * parameters build, so the view shows what the shape process builds once the sidecar is saved. A
 * glTF written by the .max converter (asset.extras.nel_source) opens read-only: its materials belong
 * to the .max file.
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
#include <string>
#include <vector>

#include "backend.h"
#include "sidecar.h"

#include "../../mesh_utils/mesh_utils.h"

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
	bool rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
	    QString &error) override;
	bool save(const CDocument &document, QString &error) override;
	QStringList writtenFiles() const override;
	NL3D::CAnimation *buildAnimation(const CDocument &document, int shape) const override;

	// IMeshUtilsMaterialHook
	void bindMaterial(const CMeshUtilsMaterial &info, NL3D::CMaterial &material) override;

	/// The node id of an assimp material index.
	static TNodeId nodeIdOf(uint materialIndex) { return (TNodeId)(materialIndex + 1); }

	/// What the last save kept as it was and why, one line per material (CDocument::lastSaveMessages).
	const QStringList &saveMessages() const { return m_SaveMessages; }

private:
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

	SLoadContext m_Context;
	std::string m_Path;
	std::string m_SidecarPath;
	SFileStamp m_ModelStamp;
	/// The model is a glTF the .max converter wrote: read-only, its materials come from its own extras.
	bool m_NelSource;
	SSidecarContent m_Sidecar;
	/// The import reads the model's sidecar (its node properties) as the shape process does
	bool m_UseModelSidecar = true;
	/// The entries of the sidecar that match no material of the model (written back as they were).
	std::vector<std::string> m_KeptEntries;
	std::vector<CMeshUtilsMaterial> m_Materials;
	std::map<uint, SBound> m_Bound;
	/// During a rebuild: the document whose parameters the hook gives the build.
	const CDocument *m_Building;
	QStringList m_SaveMessages;
};

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_BACKEND_ASSIMP_H */

/* end of file */
