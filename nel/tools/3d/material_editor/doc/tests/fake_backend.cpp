/**
 * \file fake_backend.cpp
 * \brief See fake_backend.h.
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

#include "fake_backend.h"

#include <nel/misc/common.h>

#include <algorithm>

#include "doc/document.h"
#include "doc/sidecar.h"

#include "../../../nel_material/material_build.h"
#include "../../../nel_material/material_logic.h"
#include "../../../nel_material/material_script_json.h"

using namespace NLMTL;
using namespace NLMTLDOC;

namespace MTLEDTEST {

CFakeBackend::CFakeBackend()
    : Loads(0)
    , Saves(0)
    , Rebuilds(0)
{
	m_Standard.initLighted();
	m_Standard.setDiffuse(NLMISC::CRGBA(200, 100, 50));
}

SBackendCapabilities CFakeBackend::capabilities() const
{
	SBackendCapabilities c;
	c.CanSave = true;
	c.CanRename = true;
	c.CanEditSubMaterials = true;
	c.CanAddMaterial = true;
	c.CanConvertStandard = true;
	return c;
}

static CMaterialNode nelNode(TNodeId id, const char *name, const CMaterialParams &params)
{
	CMaterialNode n;
	n.setId(id);
	n.setKind(NodeNel);
	n.setParams(params);
	n.setName(name);
	n.setBinding(BindingScript);
	n.setSourceIndex((sint)id - 1);
	return n;
}

bool CFakeBackend::load(const SLoadContext &context, SLoadResult &result)
{
	(void)context;
	++Loads;
	result = SLoadResult();

	CMaterialParams wood = newMaterialParams("Wood");
	wood.cDiffuse = CColorF(204.f / 255.f, 153.f / 255.f, 102.f / 255.f);
	wood.Slots[0].Kind = TexMapBitmap;
	wood.Slots[0].File = "wood.png";
	result.Nodes.push_back(nelNode(NodeWood, "Wood", wood));

	CMaterialParams stone = newMaterialParams("Stone");
	stone.bTwoSided = true;
	stone.Slots[0].Kind = TexMapMultiBitmap;
	stone.Slots[0].MultiFiles[0] = "stone_sp.png";
	stone.Slots[0].MultiFiles[1] = "stone_wi.png";
	result.Nodes.push_back(nelNode(NodeStone, "Stone", stone));

	CMaterialParams glass = newMaterialParams("Glass");
	applyAlphaPreset(glass, AlphaPresetBlend);
	glass.bAlphaBlend = true;
	glass.pOpacity = 0.5f;
	result.Nodes.push_back(nelNode(NodeGlass, "Glass", glass));

	CMaterialParams water = newMaterialParams("Water");
	applyShaderType(water, ShaderWater);
	result.Nodes.push_back(nelNode(NodeWater, "Water", water));

	CMaterialNode multi;
	multi.setId(NodeMulti);
	multi.setKind(NodeMultiSub);
	multi.setName("Multi");
	multi.setStoredSubCount(2);
	std::vector<SSubSlot> subSlots;
	subSlots.push_back(SSubSlot(0, NodeSubA));
	subSlots.push_back(SSubSlot(1, NodeSubB));
	multi.setSubSlots(subSlots);
	result.Nodes.push_back(multi);
	result.Nodes.push_back(nelNode(NodeSubA, "SubA", newMaterialParams("SubA")));
	CMaterialParams subB = newMaterialParams("SubB");
	subB.bColorVertex = true;
	result.Nodes.push_back(nelNode(NodeSubB, "SubB", subB));

	CMaterialNode standard;
	standard.setId(NodeStandard);
	standard.setKind(NLMTLDOC::NodeStandard);
	CMaterialParams imported;
	std::vector<std::string> undetermined;
	importFromBuiltMaterial(m_Standard, "Standard", imported, undetermined);
	imported.Kind = MaterialOther;
	standard.setParams(imported);
	standard.setName("Standard");
	result.Nodes.push_back(standard);

	const TNodeId top[] = { NodeWood, NodeStone, NodeGlass, NodeWater, NodeMulti, NodeStandard };
	for (size_t i = 0; i < sizeof(top) / sizeof(top[0]); ++i)
	{
		result.TopLevel.push_back(top[i]);
		SDocShape shape;
		shape.Name = QString("shape%1").arg(i);
		shape.ClassName = "mesh";
		if (top[i] == NodeMulti)
		{
			shape.Materials.push_back(NodeSubA);
			shape.Materials.push_back(NodeSubB);
			shape.UsedNodes.push_back(NodeMulti);
			shape.UsedNodes.push_back(NodeSubA);
			shape.UsedNodes.push_back(NodeSubB);
		}
		else
		{
			shape.Materials.push_back(top[i]);
			shape.UsedNodes.push_back(top[i]);
		}
		result.Shapes.push_back(shape);
	}
	result.Ok = true;
	return true;
}

bool CFakeBackend::fixedMaterial(TNodeId id, NL3D::CMaterial &material) const
{
	if (id != NodeStandard)
		return false;
	material = m_Standard;
	return true;
}

bool CFakeBackend::rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates, QString &error)
{
	(void)error;
	++Rebuilds;
	LastRebuildNodes = nodes;
	updates.clear();
	const std::vector<SDocShape> &shapes = document.shapes();
	for (size_t i = 0; i < shapes.size(); ++i)
	{
		bool used = false;
		for (size_t k = 0; k < nodes.size() && !used; ++k)
			used = std::find(shapes[i].UsedNodes.begin(), shapes[i].UsedNodes.end(), nodes[k]) != shapes[i].UsedNodes.end();
		if (used)
			updates.push_back(TShapeUpdate((int)i, shapes[i]));
	}
	return true;
}

bool CFakeBackend::text(const CDocument &document, std::string &text, QString &error)
{
	// Built in place: a copy of a CMaterial does not keep its stained glass flag
	const std::vector<TNodeId> ids = document.nodeIds();
	std::vector<SSidecarMaterial> materials;
	materials.reserve(ids.size());
	std::vector<std::string> structure;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = document.node(ids[i]);
		std::string line = NLMISC::toString("{\"node\":%u,\"kind\":\"%s\",\"label\":\"%s\",\"slots\":[", n->id(), nodeKindName(n->kind()),
		    toUtf8(n->name()).c_str());
		for (size_t k = 0; k < n->subSlots().size(); ++k)
			line += NLMISC::toString("%s[%d,%u]", k ? "," : "", n->subSlots()[k].Slot, n->subSlots()[k].Child);
		line += "]}";
		structure.push_back(line);
		if (n->kind() != NodeNel)
			continue;
		materials.push_back(SSidecarMaterial());
		SSidecarMaterial &m = materials.back();
		m.Name = NLMISC::toString("%u_", n->id()) + toUtf8(n->name());
		m.Params = n->params();
		CBuildOptions options;
		options.ExportLighting = false;
		SMaterialInfo info;
		CBuildReport report;
		if (!buildMaterial(m.Params, CBaseNameResolver(), options, m.Built, info, &report))
		{
			error = QString("material %1 does not build").arg(n->id());
			return false;
		}
	}
	std::string top = "{\"top\":[";
	for (size_t i = 0; i < document.topLevel().size(); ++i)
		top += NLMISC::toString("%s%u", i ? "," : "", document.topLevel()[i]);
	top += "]}";
	structure.push_back(top);
	std::string err;
	if (!writeSidecarText(materials, structure, text, err))
	{
		error = fromUtf8(err);
		return false;
	}
	return true;
}

bool CFakeBackend::save(const CDocument &document, QString &error)
{
	if (!FailNextSave.isEmpty())
	{
		error = FailNextSave;
		FailNextSave.clear();
		return false;
	}
	++Saves;
	return text(document, m_Saved, error);
}

} // namespace MTLEDTEST
