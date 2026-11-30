/**
 * \file fake_backend.h
 * \brief A backend of the document model that holds its file in memory: a fixed set of materials
 * (NeL materials, a Multi/Sub-Object with two sub-materials, a Standard material), every capability,
 * one shape per top-level material, and a save that writes the whole model as text (the sidecar
 * writer for the parameters, a line per node for the structure).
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

#ifndef MTLED_FAKE_BACKEND_H
#define MTLED_FAKE_BACKEND_H

#include <nel/misc/types_nl.h>
#include <nel/3d/material.h>

#include <string>
#include <vector>

#include "doc/backend.h"

namespace MTLEDTEST {

class CFakeBackend : public NLMTLDOC::IBackend
{
public:
	/// Node ids of the fixed model.
	enum
	{
		NodeWood = 1,
		NodeStone,
		NodeGlass,
		NodeWater,
		NodeMulti,
		NodeSubA,
		NodeSubB,
		NodeStandard,
		NodeCount = NodeStandard
	};

	CFakeBackend();

	NLMTLDOC::TDocumentKind kind() const override { return NLMTLDOC::DocumentAssimp; }
	NLMTLDOC::SBackendCapabilities capabilities() const override;
	bool load(const NLMTLDOC::SLoadContext &context, NLMTLDOC::SLoadResult &result) override;
	bool fixedMaterial(NLMTLDOC::TNodeId id, NL3D::CMaterial &material) const override;
	bool rebuildShapes(const NLMTLDOC::CDocument &document, const NLMTLDOC::SRebuildRequest &request, std::vector<NLMTLDOC::TShapeUpdate> &updates,
	    QString &error) override;
	/// Busy while BuildBusy is set, as a backend whose shared build a load in another thread holds.
	NLMTLDOC::TRebuildOutcome tryRebuildShapes(const NLMTLDOC::CDocument &document, const NLMTLDOC::SRebuildRequest &request,
	    std::vector<NLMTLDOC::TShapeUpdate> &updates, QString &error) override
	{
		if (BuildBusy)
		{
			error = "the fake shared build is held";
			return NLMTLDOC::RebuildBusy;
		}
		return NLMTLDOC::IBackend::tryRebuildShapes(document, request, updates, error);
	}
	/// Any material on the nodes that take one, but the Standard material on the first shape's node (a
	/// refusal to test).
	bool canAssignMaterial(const NLMTLDOC::CDocument &document, NLMTLDOC::TSceneNodeId node, sint primitive, NLMTLDOC::TNodeId material,
	    QString *reason) const override;
	bool save(const NLMTLDOC::CDocument &document, QString &error) override;

	/// The scene: one node per shape (ids 1 to 6, the materials of the top level in order; node 5 holds the
	/// Multi/Sub-Object), the Helper (7, no material, the parent of node 1), and two nodes that show the
	/// same two-primitive mesh (8 and 9, Wood and Stone on the primitives).
	enum TSceneNodes
	{
		SceneHelper = 7,
		SceneShareA = 8,
		SceneShareB = 9
	};

	/// The text the last save wrote.
	const std::string &saved() const { return m_Saved; }
	/// The text of the document now, as save writes it (false with the reason when it does not write).
	static bool text(const NLMTLDOC::CDocument &document, std::string &text, QString &error);

	uint Loads;
	uint Saves;
	uint Rebuilds;
	std::vector<NLMTLDOC::TNodeId> LastRebuildNodes;
	std::vector<NLMTLDOC::TSceneNodeId> LastRebuildSceneNodes;
	/// The next save fails with this message.
	QString FailNextSave;
	/// tryRebuildShapes is busy.
	bool BuildBusy = false;

private:
	std::string m_Saved;
	NL3D::CMaterial m_Standard;
};

} // namespace MTLEDTEST

#endif // MTLED_FAKE_BACKEND_H
