/**
 * \file backend_max.cpp
 * \brief See backend_max.h.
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

#include "backend_max.h"

#include <QFileInfo>

#include <nel/misc/path.h>
#include <nel/3d/animation.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/seg_remanence_shape.h>

#include <algorithm>
#include <mutex>
#include <set>

#include "document.h"
#include "param_diff.h"

#include "../../pipeline_max_export_shape/max_shape_build.h"
#include "../../pipeline_max_export_shape/material_scene.h"
#include "../../pipeline_max_export_shape/scene_lib.h"
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/dll_directory.h"
#include "../../pipeline_max/scene.h"
#include "../../nel_material/material_script_json.h"

using PIPELINE::MAX::CSceneClass;
using PIPELINE::MAX::BUILTIN::INode;

namespace NLMTLDOC {

namespace {

// The database root of the shared shape build is process-wide: it is set when a file of another
// graphics folder loads, else only what changed on disk is dropped from its caches.
std::string s_DatabaseRoot;
bool s_DatabaseRootSet = false;
/// One user of the shared shape build at a time (loads run in threads of their own).
std::mutex s_SharedBuild;

void prepareSharedState(const std::string &graphics)
{
	if (!s_DatabaseRootSet || s_DatabaseRoot != graphics)
	{
		MAXSHAPE::setDatabaseRoot(graphics);
		s_DatabaseRoot = graphics;
		s_DatabaseRootSet = true;
	}
	else
	{
		MAXSHAPE::dropChangedSceneCaches();
	}
}

bool vertexBufferHasColors(const NL3D::CVertexBuffer &vb)
{
	return (vb.getVertexFormat() & NL3D::CVertexBuffer::PrimaryColorFlag) != 0;
}

bool geomHasColors(const NL3D::IMeshGeom *geom)
{
	if (const NL3D::CMeshGeom *g = dynamic_cast<const NL3D::CMeshGeom *>(geom))
		return vertexBufferHasColors(g->getVertexBuffer());
	if (const NL3D::CMeshMRMGeom *g = dynamic_cast<const NL3D::CMeshMRMGeom *>(geom))
		return vertexBufferHasColors(g->getVertexBuffer());
	return false;
}

bool hasVertexColors(NL3D::IShape *shape)
{
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		return vertexBufferHasColors(m->getVertexBuffer());
	if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return vertexBufferHasColors(m->getVertexBuffer());
	if (NL3D::CMeshMultiLod *m = dynamic_cast<NL3D::CMeshMultiLod *>(shape))
	{
		for (uint i = 0; i < m->getNumSlotMesh(); ++i)
			if (geomHasColors(&m->getMeshGeom(i)))
				return true;
	}
	return false;
}

uint shapeMaterialCount(NL3D::IShape *shape)
{
	if (NL3D::CMeshBase *m = dynamic_cast<NL3D::CMeshBase *>(shape))
		return m->getNbMaterial();
	if (dynamic_cast<NL3D::CSegRemanenceShape *>(shape))
		return 1;
	return 0;
}

const char *s_StandardReadOnly = "A material of another class than the NeL Material, shown as the exporter builds it: it cannot be edited here.";

/// Makes the nodes of the material scene objects, once per object, in the order they are met.
struct CNodeMaker
{
	SLoadResult &Result;
	std::map<CSceneClass *, TNodeId> &NodeOf;
	std::map<TNodeId, CSceneClass *> &MaterialOf;
	std::map<TNodeId, NL3D::CMaterial> &Fixed;
	TNodeId NextId;

	CNodeMaker(SLoadResult &result, std::map<CSceneClass *, TNodeId> &nodeOf, std::map<TNodeId, CSceneClass *> &materialOf,
	    std::map<TNodeId, NL3D::CMaterial> &fixed)
	    : Result(result)
	    , NodeOf(nodeOf)
	    , MaterialOf(materialOf)
	    , Fixed(fixed)
	    , NextId(1)
	{
	}

	/// A material as the exporter builds it through its Standard path, shown read-only.
	void makeStandard(CMaterialNode &node, CSceneClass *mtl, const QString &reason)
	{
		node.setKind(NodeStandard);
		NL3D::CMaterial material;
		MATBUILD::SMaterialInfo info;
		MATBUILD::buildSceneMaterial(material, info, mtl, false);
		Fixed[node.id()] = material;
		NLMTL::CMaterialParams params;
		std::vector<std::string> undetermined;
		NLMTL::importFromBuiltMaterial(material, toUtf8(node.name()), params, undetermined);
		params.Kind = NLMTL::MaterialOther;
		node.setParams(params);
		node.setName(node.name());
		node.setReadOnlyReason(reason);
	}

	TNodeId add(CSceneClass *mtl, bool inMulti)
	{
		std::map<CSceneClass *, TNodeId>::const_iterator found = NodeOf.find(mtl);
		if (found != NodeOf.end())
			return found->second;
		const TNodeId id = NextId++;
		NodeOf[mtl] = id;
		MaterialOf[id] = mtl;
		const size_t index = Result.Nodes.size();
		Result.Nodes.push_back(CMaterialNode());

		CMaterialNode node;
		node.setId(id);
		node.setName(fromUtf8(MATBUILD::materialName(mtl)));
		if (MATSCENE::isMultiMaterial(mtl) && inMulti)
		{
			// The build reads a Multi/Sub-Object inside another one as one material
			makeStandard(node, mtl, "A Multi/Sub-Object inside a Multi/Sub-Object: the exporter builds it as one material of another class, shown read-only.");
		}
		else if (MATSCENE::isMultiMaterial(mtl))
		{
			node.setKind(NodeMultiSub);
			std::vector<CSceneClass *> subs;
			std::vector<sint> slotIndices;
			node.setStoredSubCount(MATSCENE::compactSubMaterials(mtl, subs, &slotIndices));
			if (subs.empty())
			{
				NL3D::CMaterial material;
				MATBUILD::SMaterialInfo info;
				MATBUILD::buildSceneMaterial(material, info, mtl, false);
				Fixed[id] = material;
				node.addProblem(SProblem(SeverityWarning, ProblemLoad,
				    "The Multi/Sub-Object has no sub-material the exporter can use: it builds it as one material of another class.",
				    "Put materials into its slots in the modelling program."));
			}
			// the on/off switches and the material ids of the slots: a tab of booleans (1) and one of
			// integers (3) of the Multi/Sub-Object's own parameter block, by stored slot
			std::vector<SCENELIB::SPB2Block> blocks;
			SCENELIB::readObjectPB2Blocks(mtl, blocks);
			const SCENELIB::SPB2Param *enables = SCENELIB::findPB2Param(blocks, 0, 1);
			const SCENELIB::SPB2Param *ids = SCENELIB::findPB2Param(blocks, 0, 3);
			if (enables && (!enables->IsTab || (enables->Type & 0x7ff) != SCENELIB::PB2_BOOL))
				enables = nullptr;
			if (ids && (!ids->IsTab || (ids->Type & 0x7ff) != SCENELIB::PB2_INT))
				ids = nullptr;
			std::vector<SSubSlot> subSlots;
			for (size_t i = 0; i < subs.size(); ++i)
			{
				SSubSlot slot(slotIndices[i], add(subs[i], true));
				if (enables && slotIndices[i] >= 0 && slotIndices[i] < (sint)enables->TabI.size())
				{
					slot.HasEnable = true;
					slot.Enabled = enables->TabI[slotIndices[i]] != 0;
				}
				if (ids && slotIndices[i] >= 0 && slotIndices[i] < (sint)ids->TabI.size())
					slot.MaterialId = ids->TabI[slotIndices[i]];
				subSlots.push_back(slot);
			}
			node.setSubSlots(subSlots);
			if (subs.size() < node.storedSubCount())
				node.addProblem(SProblem(SeverityInfo, ProblemLoad,
				    QString("%1 of the %2 sub-material slots are empty or hold no material; the exporter leaves them out.")
				        .arg(node.storedSubCount() - (uint)subs.size())
				        .arg(node.storedSubCount())));
		}
		else if (MATBUILD::isNelMaterialObject(mtl))
		{
			const uint32 version = MATBUILD::nelMaterialScriptVersion(mtl);
			if (version > 0 && version < NLMTL::ScriptVersion14)
			{
				makeStandard(node, mtl,
				    QString("A NeL Material of script version %1 is built as the Standard material it holds: open the file in the modelling "
				            "program with the current NeL Material script and save it to edit the material here.")
				        .arg(version));
			}
			else
			{
				NLMTL::CMaterialParams params;
				std::vector<std::string> messages;
				if (MATBUILD::extractNelMaterial(mtl, params, messages))
				{
					node.setKind(NodeNel);
					node.setParams(params);
					node.setName(node.name());
					for (size_t i = 0; i < messages.size(); ++i)
						node.addProblem(SProblem(SeverityWarning, ProblemLoad, fromUtf8(messages[i])));
					for (size_t i = 0; i < params.Notes.size(); ++i)
						node.addProblem(SProblem(SeverityInfo, ProblemLoad,
						    QString("%1: %2").arg(fromUtf8(NLMTL::paramInfo(params.Notes[i].Param).Name), fromUtf8(params.Notes[i].Text))));
				}
				else
				{
					node.setKind(NodeUnsupported);
					NL3D::CMaterial material;
					MATBUILD::SMaterialInfo info;
					MATBUILD::buildSceneMaterial(material, info, mtl, false);
					Fixed[id] = material;
					node.setReadOnlyReason(QString("%1: the exporter builds it as its default material. Open the file in the modelling program "
					                               "with the current NeL Material script and save it to upgrade the material.")
					        .arg(messages.empty() ? QString("The NeL Material cannot be read") : fromUtf8(messages.back())));
				}
			}
		}
		else
		{
			makeStandard(node, mtl, s_StandardReadOnly);
		}
		Result.Nodes[index] = node;
		return id;
	}

	CMaterialNode *nodeById(TNodeId id)
	{
		for (size_t i = 0; i < Result.Nodes.size(); ++i)
			if (Result.Nodes[i].id() == id)
				return &Result.Nodes[i];
		return nullptr;
	}
};

} // namespace

CMaxBackend::CMaxBackend()
    : m_Building(nullptr)
{
}

CMaxBackend::~CMaxBackend()
{
	freeScene();
}

void CMaxBackend::freeScene()
{
	delete m_Scene.Scene;
	delete m_Scene.Cd;
	delete m_Scene.Dll;
	m_Scene = PMAXLOAD::SLoadedMax();
}

SBackendCapabilities CMaxBackend::capabilities() const
{
	SBackendCapabilities c;
	c.CanSave = false;
	c.SaveUnavailable = "Saving .max files is not available yet: a later stage of the editor writes the materials into the file.";
	c.CanRename = true;
	c.CanEditSubMaterials = false;
	c.SubMaterialsUnavailable = "The slots of a Multi/Sub-Object in a .max file (their number, order and on/off switches) change with new objects in "
	                            "the scene, which the editor does not write yet: change them in the modelling program.";
	c.CanAddMaterial = false;
	c.AddMaterialUnavailable = "New materials in a .max file are not available yet.";
	c.CanConvertStandard = false;
	c.ConvertStandardUnavailable = "Converting a material of a .max file to a NeL Material is not available yet.";
	return c;
}

bool CMaxBackend::load(const SLoadContext &context, SLoadResult &result)
{
	// the shared shape build keeps process-wide state (the database root, the cached referenced
	// scenes): one load or rebuild at a time, a load may run in a thread of its own
	std::lock_guard<std::mutex> lock(s_SharedBuild);
	freeScene();
	m_NodeOf.clear();
	m_MaterialOf.clear();
	m_Fixed.clear();
	m_ShapeNodes.clear();
	m_Context = context;
	result = SLoadResult();
	result.Files << context.Path;

	if (!QFileInfo(context.Path).isFile())
	{
		result.Error = QString("'%1' does not exist.").arg(context.Path);
		return false;
	}
	prepareSharedState(NLMISC::CPath::standardizePath(toUtf8(context.Graphics), true));
	if (!PMAXLOAD::loadMaxFile(toUtf8(context.Path), m_Scene))
	{
		result.Error = QString("'%1' cannot be read as a .max file: the .max library finds no scene in it (a file of another kind, or a "
		                       "damaged one).")
		                   .arg(context.Path);
		return false;
	}

	MAXSHAPE::SSceneBuildOptions options;
	options.AllGeometryNodes = context.Options.AllGeometryNodes;
	options.SkinnedRigid = true;
	options.ExportLighting = false;
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(m_Scene, options, shapes);

	// The materials of the nodes that were built or tried, in node order
	CNodeMaker maker(result, m_NodeOf, m_MaterialOf, m_Fixed);
	{
		std::set<INode *> considered;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
			considered.insert(shapes.Shapes[i].Node);
		for (size_t i = 0; i < shapes.Skipped.size(); ++i)
			considered.insert(shapes.Skipped[i].Node);
		MAXSHAPE::SSceneNodes nodes;
		MAXSHAPE::collectSceneNodes(m_Scene.Scene->container(), nodes);
		for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
		{
			if (!considered.count(nodes.AllNodes[i]))
				continue;
			CSceneClass *mtl = SCENELIB::materialOf(*nodes.AllNodes[i]);
			if (!mtl)
				continue;
			const TNodeId id = maker.add(mtl, false);
			if (std::find(result.TopLevel.begin(), result.TopLevel.end(), id) == result.TopLevel.end())
				result.TopLevel.push_back(id);
		}
	}

	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		SDocShape d;
		d.Name = fromUtf8(s.NodeName);
		d.Shape = s.Shape;
		d.WorldMatrix = s.WorldMatrix;
		d.Skinned = s.Skinned;
		d.ClassName = MAXSHAPE::shapeClassName(s.Class);
		d.VertexColors = hasVertexColors(s.Shape);
		d.HasAnimation = s.HasDefaultAnimation;
		d.Materials.assign(shapeMaterialCount(s.Shape), NoNode);
		for (size_t k = 0; k < s.Materials.size(); ++k)
		{
			const MAXSHAPE::SBuiltMaterial &m = s.Materials[k];
			TNodeId id = m.SceneMaterial ? maker.add(m.SceneMaterial, m.MultiMaterial != nullptr) : NoNode;
			if (m.MultiMaterial)
				d.UsedNodes.push_back(maker.add(m.MultiMaterial, false));
			if (id != NoNode)
				d.UsedNodes.push_back(id);
			if (m.ShapeMaterial >= 0 && m.ShapeMaterial < (sint)d.Materials.size())
				d.Materials[m.ShapeMaterial] = id;
		}
		std::sort(d.UsedNodes.begin(), d.UsedNodes.end());
		d.UsedNodes.erase(std::unique(d.UsedNodes.begin(), d.UsedNodes.end()), d.UsedNodes.end());
		m_ShapeNodes.push_back(s.Node);
		result.Shapes.push_back(d);
	}
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
		result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
		    QString("Node '%1' gives no shape (%2).").arg(fromUtf8(shapes.Skipped[i].NodeName), fromUtf8(shapes.Skipped[i].Reason))));
	result.Ok = true;
	return true;
}

bool CMaxBackend::fixedMaterial(TNodeId id, NL3D::CMaterial &material) const
{
	std::map<TNodeId, NL3D::CMaterial>::const_iterator it = m_Fixed.find(id);
	if (it == m_Fixed.end())
		return false;
	material = it->second;
	return true;
}

uint32 CMaxBackend::refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
{
	if (generic & RebuildShape)
		return generic;
	bool baked = false;
	for (size_t i = 0; i < change.Keys.size() && !baked; ++i)
		baked = bakedIntoVertexColors(change.Keys[i]);
	if (!baked)
		return generic;
	// The mesh build modulates the vertex colours by the material's diffuse and opacity
	std::vector<int> shapes = document.shapesUsing(change.Node);
	for (size_t i = 0; i < shapes.size(); ++i)
		if (document.shapes()[shapes[i]].VertexColors)
			return generic | RebuildShape;
	return generic;
}

const NLMTL::CMaterialParams *CMaxBackend::materialParams(CSceneClass *mtl) const
{
	if (!m_Building)
		return nullptr;
	std::map<CSceneClass *, TNodeId>::const_iterator it = m_NodeOf.find(mtl);
	if (it == m_NodeOf.end())
		return nullptr;
	const CMaterialNode *node = m_Building->node(it->second);
	if (!node || node->kind() != NodeNel)
		return nullptr;
	// An unchanged material is read from the file, as at the load
	const NLMTL::CMaterialParams *loaded = m_Building->loadedParams(it->second);
	if (loaded && *loaded == node->params())
		return nullptr;
	return &node->params();
}

bool CMaxBackend::rebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
    QString &error)
{
	updates.clear();
	if (!m_Scene.Scene)
	{
		error = "The scene is not loaded.";
		return false;
	}
	std::set<TNodeId> wanted(nodes.begin(), nodes.end());
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		std::vector<TNodeId> parents = document.parents(nodes[i]);
		wanted.insert(parents.begin(), parents.end());
	}
	std::vector<int> indices;
	MAXSHAPE::SSceneBuildOptions options;
	options.AllGeometryNodes = m_Context.Options.AllGeometryNodes;
	options.SkinnedRigid = true;
	options.ExportLighting = false;
	options.MaterialParams = this;
	const std::vector<SDocShape> &current = document.shapes();
	for (size_t i = 0; i < current.size() && i < m_ShapeNodes.size(); ++i)
	{
		for (size_t k = 0; k < current[i].UsedNodes.size(); ++k)
		{
			if (wanted.count(current[i].UsedNodes[k]))
			{
				indices.push_back((int)i);
				options.OnlyNodes.push_back(m_ShapeNodes[i]);
				break;
			}
		}
	}
	if (indices.empty())
		return true;

	std::lock_guard<std::mutex> lock(s_SharedBuild);
	MAXSHAPE::dropChangedSceneCaches();
	MAXSHAPE::SSceneShapes shapes;
	m_Building = &document;
	MAXSHAPE::buildSceneShapes(m_Scene, options, shapes);
	m_Building = nullptr;

	for (size_t i = 0; i < indices.size(); ++i)
	{
		const int index = indices[i];
		INode *node = m_ShapeNodes[index];
		SDocShape d = current[index];
		d.Shape = nullptr;
		d.SkipReason.clear();
		bool built = false;
		for (size_t s = 0; s < shapes.Shapes.size() && !built; ++s)
		{
			const MAXSHAPE::SBuiltShape &b = shapes.Shapes[s];
			if (b.Node != node)
				continue;
			built = true;
			d.Shape = b.Shape;
			d.WorldMatrix = b.WorldMatrix;
			d.Skinned = b.Skinned;
			d.ClassName = MAXSHAPE::shapeClassName(b.Class);
			d.VertexColors = hasVertexColors(b.Shape);
			d.HasAnimation = b.HasDefaultAnimation;
			d.Materials.assign(shapeMaterialCount(b.Shape), NoNode);
			d.UsedNodes.clear();
			for (size_t k = 0; k < b.Materials.size(); ++k)
			{
				const MAXSHAPE::SBuiltMaterial &m = b.Materials[k];
				std::map<CSceneClass *, TNodeId>::const_iterator it = m.SceneMaterial ? m_NodeOf.find(m.SceneMaterial) : m_NodeOf.end();
				TNodeId id = it != m_NodeOf.end() ? it->second : NoNode;
				if (m.MultiMaterial)
				{
					std::map<CSceneClass *, TNodeId>::const_iterator mit = m_NodeOf.find(m.MultiMaterial);
					if (mit != m_NodeOf.end())
						d.UsedNodes.push_back(mit->second);
				}
				if (id != NoNode)
					d.UsedNodes.push_back(id);
				if (m.ShapeMaterial >= 0 && m.ShapeMaterial < (sint)d.Materials.size())
					d.Materials[m.ShapeMaterial] = id;
			}
			std::sort(d.UsedNodes.begin(), d.UsedNodes.end());
			d.UsedNodes.erase(std::unique(d.UsedNodes.begin(), d.UsedNodes.end()), d.UsedNodes.end());
		}
		if (!built)
		{
			d.SkipReason = "no-shape";
			for (size_t s = 0; s < shapes.Skipped.size(); ++s)
				if (shapes.Skipped[s].Node == node)
					d.SkipReason = fromUtf8(shapes.Skipped[s].Reason);
		}
		updates.push_back(TShapeUpdate(index, d));
	}
	return true;
}

bool CMaxBackend::save(const CDocument &document, QString &error)
{
	(void)document;
	error = capabilities().SaveUnavailable;
	return false;
}

NL3D::CAnimation *CMaxBackend::buildAnimation(const CDocument &document, int shape) const
{
	(void)document;
	// the tracks of the node as the shape process writes them (transform, texture matrices of its
	// animated materials, morphs), read from the scene: edits of animation keys are not in it yet
	if (shape < 0 || shape >= (int)m_ShapeNodes.size() || !m_ShapeNodes[shape])
		return nullptr;
	std::lock_guard<std::mutex> lock(s_SharedBuild);
	NL3D::CAnimation *animation = new NL3D::CAnimation();
	if (MAXSHAPE::buildNodeAnimation(*m_ShapeNodes[shape], *animation) == 0)
	{
		delete animation;
		return nullptr;
	}
	return animation;
}

CSceneClass *CMaxBackend::sceneMaterial(TNodeId id) const
{
	std::map<TNodeId, CSceneClass *>::const_iterator it = m_MaterialOf.find(id);
	return it != m_MaterialOf.end() ? it->second : nullptr;
}

} /* namespace NLMTLDOC */

/* end of file */
