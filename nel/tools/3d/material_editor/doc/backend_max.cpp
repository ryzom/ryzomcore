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
#include "max_writer.h"
#include "param_diff.h"

#include "../../pipeline_max_export_common/max_document.h"
#include "../../pipeline_max_export_shape/max_shape_build.h"
#include "../../pipeline_max_export_shape/material_scene.h"
#include "../../pipeline_max_export_shape/scene_lib.h"
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/config.h"
#include "../../pipeline_max/dll_directory.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/builtin/mtl_base.h"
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
	delete m_Scene.Config;
	m_Scene = PMAXLOAD::SLoadedMax();
}

void CMaxBackend::mapNodes(PIPELINE::MAX::CSceneClassContainer *container)
{
	// The objects of another load of the same file, by storage index
	m_NodeOf.clear();
	m_MaterialOf.clear();
	for (std::map<TNodeId, uint32>::const_iterator it = m_StorageOf.begin(); it != m_StorageOf.end(); ++it)
	{
		CSceneClass *sc = it->second < container->storageObjectCount() ? container->getByStorageIndex(it->second) : nullptr;
		if (!sc)
			continue;
		m_NodeOf[sc] = it->first;
		m_MaterialOf[it->first] = sc;
	}
	for (size_t i = 0; i < m_ShapeNodes.size() && i < m_ShapeNodeIndex.size(); ++i)
		m_ShapeNodes[i] = m_ShapeNodeIndex[i] < container->storageObjectCount() ? dynamic_cast<INode *>(container->getByStorageIndex(m_ShapeNodeIndex[i])) : nullptr;
}

SBackendCapabilities CMaxBackend::capabilities() const
{
	SBackendCapabilities c;
	c.CanSave = true;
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
	m_LoadedWriter.reset();
	m_Loaded.reset();
	m_LoadedImage.clear();
	m_DiskImage.clear();
	m_SaveUnavailable.clear();
	m_StorageOf.clear();
	m_ShapeNodeIndex.clear();
	m_LoadedNodes.clear();
	m_Written.clear();
	m_SaveNotes.clear();
	m_Context = context;
	result = SLoadResult();
	result.Files << context.Path;

	if (!QFileInfo(context.Path).isFile())
	{
		result.Error = QString("'%1' does not exist.").arg(context.Path);
		return false;
	}
	prepareSharedState(NLMISC::CPath::standardizePath(toUtf8(context.Graphics), true));
	const std::string path = toUtf8(context.Path);
	std::string readError;
	if (!PMAXDOC::readFileBytes(path, m_LoadedImage, readError))
	{
		result.Error = QString("'%1' cannot be read: %2.").arg(context.Path, fromUtf8(readError));
		return false;
	}
	if (!PMAXLOAD::loadMaxFile(path, m_Scene))
	{
		result.Error = QString("'%1' cannot be read as a .max file: the .max library finds no scene in it (a file of another kind, or a "
		                       "damaged one).")
		                   .arg(context.Path);
		return false;
	}
	// The scene and the image a save starts from must be the same file
	{
		std::vector<uint8> again;
		if (!PMAXDOC::readFileBytes(path, again, readError) || again != m_LoadedImage)
		{
			freeScene();
			result.Error = QString("'%1' changed while it was read; open it again.").arg(context.Path);
			return false;
		}
	}
	m_DiskImage = m_LoadedImage;
	// The file as loaded, parsed again for the writer's capability queries
	{
		std::unique_ptr<PMAXDOC::CMaxDocument> loaded(new PMAXDOC::CMaxDocument());
		std::string err;
		if (!loaded->loadImage(path, m_LoadedImage, err, true))
		{
			m_SaveUnavailable = QString("Saving '%1' is not available: %2.").arg(context.Path, fromUtf8(err));
		}
		else
		{
			m_Loaded = std::move(loaded);
			m_LoadedWriter.reset(new CMaxMaterialWriter(*m_Loaded));
			if (!m_LoadedWriter->fileWritable(err))
				m_SaveUnavailable = QString("Saving '%1' is not available: %2.").arg(context.Path, fromUtf8(err));
		}
		if (!m_SaveUnavailable.isEmpty())
			result.ReadOnlyReason = m_SaveUnavailable;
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

	// Storage indices: a save and the reload after it find the same objects by them
	{
		PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
		std::map<const CSceneClass *, uint32> indexOf;
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
			indexOf[container->getByStorageIndex(i)] = i;
		for (std::map<TNodeId, CSceneClass *>::const_iterator it = m_MaterialOf.begin(); it != m_MaterialOf.end(); ++it)
		{
			std::map<const CSceneClass *, uint32>::const_iterator found = indexOf.find(it->second);
			if (found != indexOf.end())
				m_StorageOf[it->first] = found->second;
		}
		for (size_t i = 0; i < m_ShapeNodes.size(); ++i)
		{
			std::map<const CSceneClass *, uint32>::const_iterator found = indexOf.find(m_ShapeNodes[i]);
			m_ShapeNodeIndex.push_back(found != indexOf.end() ? found->second : 0xffffffff);
		}
	}
	for (size_t i = 0; i < result.Nodes.size(); ++i)
	{
		SLoadedNode n;
		n.Kind = result.Nodes[i].kind();
		n.Name = result.Nodes[i].name();
		n.SubSlots = result.Nodes[i].subSlots();
		m_LoadedNodes[result.Nodes[i].id()] = n;
	}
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

void CMaxBackend::collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, QStringList &notes) const
{
	writer.beginPass();
	// Structure: the nodes of the load, each of its kind and with its sub-materials
	const std::vector<TNodeId> ids = document.nodeIds();
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = document.node(ids[i]);
		std::map<TNodeId, SLoadedNode>::const_iterator loaded = m_LoadedNodes.find(ids[i]);
		if (loaded == m_LoadedNodes.end())
			problems << QString("'%1' is a new material: adding materials to a .max file is not available.").arg(n->name());
		else if (loaded->second.Kind != n->kind())
			problems << QString("'%1' was converted to another kind of material: that is not available for .max files.").arg(n->name());
		else if (loaded->second.SubSlots != n->subSlots())
			problems << QString("The sub-materials of '%1' were added, removed or moved: that is not available for .max files.").arg(n->name());
	}
	for (std::map<TNodeId, SLoadedNode>::const_iterator it = m_LoadedNodes.begin(); it != m_LoadedNodes.end(); ++it)
		if (!document.node(it->first))
			problems << QString("'%1' was removed: removing materials from a .max file is not available.").arg(it->second.Name);

	// Values
	std::vector<std::string> wp, wn;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = document.node(ids[i]);
		std::map<TNodeId, uint32>::const_iterator si = m_StorageOf.find(ids[i]);
		std::map<TNodeId, SLoadedNode>::const_iterator loaded = m_LoadedNodes.find(ids[i]);
		if (si == m_StorageOf.end() || loaded == m_LoadedNodes.end() || loaded->second.Kind != n->kind())
			continue;
		if (n->kind() == NodeNel)
		{
			NLMTL::CMaterialParams file;
			std::string err;
			if (!writer.fileParams(si->second, file, err))
			{
				wp.push_back("material '" + toUtf8(n->name()) + "': " + err);
				continue;
			}
			if (paramDifferences(file, n->params()).empty())
				continue;
			writer.writeMaterial(si->second, n->params(), apply, wp, wn);
		}
		else if (n->name() != loaded->second.Name)
		{
			if (n->kind() == NodeMultiSub)
				writer.writeName(si->second, toUtf8(n->name()), apply, wp);
			else
				wp.push_back("material '" + toUtf8(loaded->second.Name) + "': only NeL materials and Multi/Sub-Objects are renamed here");
		}
	}
	for (size_t i = 0; i < wp.size(); ++i)
		problems << fromUtf8(wp[i]);
	for (size_t i = 0; i < wn.size(); ++i)
		notes << fromUtf8(wn[i]);
}

bool CMaxBackend::save(const CDocument &document, QString &error)
{
	m_Written.clear();
	m_SaveNotes.clear();
	if (!m_SaveUnavailable.isEmpty() || !m_Loaded)
	{
		error = m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable;
		return false;
	}
	const std::string path = toUtf8(m_Context.Path);

	// The file on disk must be the one this backend loaded or last wrote: the materials are found
	// by their storage index in it
	std::vector<uint8> disk;
	std::string err;
	if (!PMAXDOC::readFileBytes(path, disk, err) || disk != m_DiskImage)
	{
		error = QString("'%1' changed on disk since it was loaded or saved: the document's materials cannot be matched with the objects of "
		                "that file. Revert to load it again; the edits of the document are lost then.")
		            .arg(m_Context.Path);
		return false;
	}

	// A load of its own: the file as it was loaded, with every change of the document
	PMAXDOC::CMaxDocument fresh;
	if (!fresh.loadImage(path, m_LoadedImage, err, true))
	{
		error = QString("Saving '%1' failed: the file as loaded does not parse again: %2.").arg(m_Context.Path, fromUtf8(err));
		return false;
	}
	QStringList problems, notes;
	{
		CMaxMaterialWriter writer(fresh);
		collectChanges(document, writer, false, problems, notes);
		if (problems.isEmpty())
		{
			notes.clear();
			collectChanges(document, writer, true, problems, notes);
		}
	}
	if (!problems.isEmpty())
	{
		error = QString("Nothing was written: %1 change(s) of '%2' cannot be written into the file:\n- %3")
		            .arg(problems.size())
		            .arg(m_Context.Path, problems.join("\n- "));
		return false;
	}
	PMAXDOC::CMaxDocument::SSaveOptions options;
	options.KeepBackup = true;
	// Compared with the disk above (the document helper compares with the image it parsed)
	options.OverwriteChanged = true;
	if (!fresh.save(err, options))
	{
		// The helper leaves the file as it was, unless its last comparison failed after the replace
		std::vector<uint8> now;
		std::string restoreError;
		bool restored = true;
		if (!PMAXDOC::readFileBytes(path, now, restoreError) || now != disk)
			restored = PMAXDOC::replaceFileBytes(path, disk, restoreError);
		error = QString("Saving '%1' failed: %2.%3")
		            .arg(m_Context.Path, fromUtf8(err),
		                restored ? QString() : QString(" The file could not be put back (%1): the copy from before the first save is '%2.bak'.").arg(fromUtf8(restoreError), m_Context.Path));
		return false;
	}

	// The saved file read again by the exporter's extraction: every material as the document has it
	QStringList differences;
	PMAXDOC::CMaxDocument saved;
	if (!saved.load(path, err, false))
	{
		differences << QString("the saved file does not load: %1").arg(fromUtf8(err));
	}
	else
	{
		PIPELINE::MAX::CSceneClassContainer *container = saved.scene()->container();
		const std::vector<TNodeId> ids = document.nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = document.node(ids[i]);
			std::map<TNodeId, uint32>::const_iterator si = m_StorageOf.find(ids[i]);
			CSceneClass *sc = si != m_StorageOf.end() && si->second < container->storageObjectCount() ? container->getByStorageIndex(si->second) : nullptr;
			if (!sc)
			{
				differences << QString("'%1': no object at its storage index").arg(n->name());
				continue;
			}
			if (fromUtf8(MATBUILD::materialName(sc)) != n->name())
				differences << QString("'%1': the name reads back as '%2'").arg(n->name(), fromUtf8(MATBUILD::materialName(sc)));
			if (n->kind() != NodeNel)
				continue;
			NLMTL::CMaterialParams read;
			std::vector<std::string> messages;
			if (!MATBUILD::extractNelMaterial(sc, read, messages))
			{
				differences << QString("'%1': the material does not read back").arg(n->name());
				continue;
			}
			std::vector<std::string> d = paramDifferences(read, n->params());
			for (size_t k = 0; k < d.size(); ++k)
				differences << QString("'%1': %2").arg(n->name(), fromUtf8(d[k]));
		}
	}
	if (!differences.isEmpty())
	{
		std::string restoreError;
		const bool restored = PMAXDOC::replaceFileBytes(path, disk, restoreError);
		error = QString("Saving '%1' failed: the saved file does not read back as the document:\n- %2\n%3")
		            .arg(m_Context.Path, differences.join("\n- "),
		                restored ? QString("The file was put back as it was before the save.")
		                         : QString("The file could not be put back (%1): the copy from before the first save is '%2.bak'.")
		                               .arg(fromUtf8(restoreError), m_Context.Path));
		return false;
	}

	// The saved file is now the one on disk; the view reads it from now on
	m_DiskImage = saved.fileBytes();
	m_Written << m_Context.Path;
	m_SaveNotes = notes;
	PMAXLOAD::SLoadedMax view;
	if (PMAXLOAD::loadMaxFile(path, view))
	{
		freeScene();
		m_Scene = view;
		MAXSHAPE::dropChangedSceneCaches();
		mapNodes(m_Scene.Scene->container());
	}
	else
	{
		m_SaveNotes << QString("The saved file was written and verified, but the view could not load it again; revert to view it.");
	}
	return true;
}

bool CMaxBackend::storageIndex(TNodeId id, uint32 &index) const
{
	std::map<TNodeId, uint32>::const_iterator it = m_StorageOf.find(id);
	if (it == m_StorageOf.end())
		return false;
	index = it->second;
	return true;
}

namespace {

bool answer(bool ok, const std::string &why, QString *reason)
{
	if (!ok && reason)
		*reason = fromUtf8(why);
	return ok;
}

} // namespace

bool CMaxBackend::materialWritable(TNodeId id, QString *reason) const
{
	uint32 index;
	std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
	if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
		return answer(false, why, reason);
	return answer(m_LoadedWriter->materialWritable(index, why), why, reason);
}

bool CMaxBackend::paramWritable(TNodeId id, const NLMTL::CParamKey &key, QString *reason) const
{
	uint32 index;
	std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
	if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
		return answer(false, why, reason);
	return answer(m_LoadedWriter->paramWritable(index, key, why), why, reason);
}

bool CMaxBackend::texMapKindWritable(TNodeId id, uint slot, NLMTL::TTexMapKind kind, QString *reason) const
{
	uint32 index;
	std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
	if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
		return answer(false, why, reason);
	return answer(m_LoadedWriter->texMapKindWritable(index, slot, kind, why), why, reason);
}

bool CMaxBackend::trackWritable(TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const
{
	uint32 index;
	std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
	if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
		return answer(false, why, reason);
	return answer(m_LoadedWriter->trackWritable(index, slot, coord, why), why, reason);
}

bool CMaxBackend::nameWritable(TNodeId id, QString *reason) const
{
	uint32 index;
	std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
	if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
		return answer(false, why, reason);
	return answer(m_LoadedWriter->nameWritable(index, why), why, reason);
}

QStringList CMaxBackend::unwritableChanges(const CDocument &document) const
{
	QStringList problems, notes;
	if (!m_SaveUnavailable.isEmpty() || !m_LoadedWriter)
	{
		problems << (m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable);
		return problems;
	}
	collectChanges(document, *m_LoadedWriter, false, problems, notes);
	return problems;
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
