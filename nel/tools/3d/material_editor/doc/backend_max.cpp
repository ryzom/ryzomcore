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

#include <QDateTime>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/atomic.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>
#include <nel/3d/animation.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/seg_remanence_shape.h>

#include <algorithm>
#include <mutex>
#include <set>

#include "document.h"
#include "max_writer.h"
#include "param_diff.h"

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/builtin/multi_mtl.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max_export_common/appdata_util.h"
#include "../../pipeline_max_export_common/export_ids.h"
#include "../../pipeline_max_export_shape/lm_scene_build.h"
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
/// One user of the shared shape build at a time (loads run in threads of their own, a save reloads
/// the view and drops the caches).
std::mutex s_SharedBuild;
void (*s_LoadHook)() = nullptr;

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
			// the on/off switches and the material ids of the slots
			PIPELINE::MAX::BUILTIN::CMultiMtl *mm = dynamic_cast<PIPELINE::MAX::BUILTIN::CMultiMtl *>(mtl);
			std::vector<SSubSlot> subSlots;
			for (size_t i = 0; i < subs.size(); ++i)
			{
				SSubSlot slot(slotIndices[i], add(subs[i], true));
				bool on;
				sint32 materialId;
				if (mm && slotIndices[i] >= 0 && mm->slotEnabled((uint)slotIndices[i], on))
				{
					slot.HasEnable = true;
					slot.Enabled = on;
				}
				if (mm && slotIndices[i] >= 0 && mm->slotMaterialId((uint)slotIndices[i], materialId))
					slot.MaterialId = materialId;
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

namespace {

/// The superclass of lights.
const PIPELINE::MAX::TSClassId s_LightSuperClass = 0x30;
/// The class of an XRef whose referenced file is missing (the resolver warned about it).
const uint32 s_UnresolvedXRef = 0x92aab38c;

} // namespace

void CMaxBackend::readSceneData()
{
	// under the shared build: an XRef resolves through the process-wide cache of referenced scenes
	m_FileLights.clear();
	m_FileLightsError.clear();
	m_FileLightsRead = false;
	if (!m_Scene.Scene)
	{
		m_FileLightsError = "the .max scene of the model is not loaded";
		return;
	}
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	// the decode resolves the exclusion lists of the lightmapper by node handles
	std::map<uint32, std::string> nodeByHandle;
	for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
		uint32 handle = 0;
		if (node && LMSCENE::nodeHandle(node, handle))
			nodeByHandle[handle] = SCENELIB::nodeName(*node);
	}
	SCENELIB::SNodeTMCache tmCache;
	for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *node = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(it->second);
		if (!node)
			continue;
		// an XRef wrapper reports another superclass: resolve first, then look for lights
		CSceneClass *object = SCENELIB::baseObjectOf(*node, nullptr, nullptr);
		if (!object || object->classDesc()->classId().a() == s_UnresolvedXRef || object->classDesc()->superClassId() != s_LightSuperClass)
			continue;
		SFileLight light;
		light.Name = SCENELIB::nodeName(*node);
		light.Realtime = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_REALTIME_LIGHT, 1) == 1;
		light.Lightmapped = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT, 1) == 1;
		light.Sun = APPDATA::getScriptAppDataInt(node, NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT, 0) == 1;
		light.Decoded = LMSCENE::convertLightmapLight(light.Light, *node, tmCache, nodeByHandle);
		if (!light.Decoded)
			light.Light = NL3D::CLightmapLight();
		m_FileLights.push_back(light);
	}
	m_FileLightsRead = true;

	// the default animations of the shapes as the shape process writes them (transform, texture matrices
	// of its animated materials, morphs), from the scene as it was loaded or saved: keys edited since are
	// not in them
	m_Animations.assign(m_ShapeNodes.size(), std::vector<uint8>());
	for (size_t i = 0; i < m_ShapeNodes.size() && i < m_ShapeAnimated.size(); ++i)
	{
		if (!m_ShapeAnimated[i] || !m_ShapeNodes[i])
			continue;
		NL3D::CAnimation animation;
		if (MAXSHAPE::buildNodeAnimation(*m_ShapeNodes[i], animation) == 0)
			continue;
		NLMISC::CMemStream stream(false);
		animation.serial(stream);
		m_Animations[i].assign(stream.buffer(), stream.buffer() + stream.length());
	}
}

bool CMaxBackend::fileLights(std::vector<SFileLight> &lights, std::string &error) const
{
	lights = m_FileLights;
	if (!m_FileLightsRead)
		error = m_FileLightsError.empty() ? std::string("the lights of the scene were not read") : m_FileLightsError;
	return m_FileLightsRead;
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
	                            "the scene, which the editor does not write: change them in the modelling program.";
	c.CanAddMaterial = false;
	c.AddMaterialUnavailable = "The editor edits the materials a .max file has and creates none: add the material in the modelling program and "
	                           "assign it to its objects there.";
	c.CanConvertStandard = false;
	c.ConvertStandardUnavailable = "To edit this material here, make it a NeL Material in 3ds Max: the editor does not convert a Standard material "
	                               "of a .max file yet, as it writes no new material into the file.";
	c.CanChooseStorage = false;
	c.ChooseStorageUnavailable = "A .max file holds its NeL materials itself.";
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
	m_FileLights.clear();
	m_FileLightsRead = false;
	m_FileLightsError = "the model did not load";
	m_ShapeAnimated.clear();
	m_Animations.clear();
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
	if (!PIPELINE::MAX::readFileBytes(path, m_LoadedImage, readError))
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
		if (!PIPELINE::MAX::readFileBytes(path, again, readError) || again != m_LoadedImage)
		{
			freeScene();
			result.Error = QString("'%1' changed while it was read; open it again.").arg(context.Path);
			return false;
		}
	}
	m_DiskImage = m_LoadedImage;
	if (s_LoadHook)
		s_LoadHook();
	// The file as loaded, parsed again for the writer's capability queries
	{
		std::unique_ptr<PIPELINE::MAX::CMaxDocument> loaded(new PIPELINE::MAX::CMaxDocument());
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
		// A file that is read-only is not to be changed (not checked out): a save would refuse it
		if (m_SaveUnavailable.isEmpty() && !QFileInfo(context.Path).isWritable())
		{
			m_SaveUnavailable = QString("'%1' is read-only on disk (not checked out?): it is opened read-only. Make it writable (check it out): the "
			                            "Material panel then offers Reload, which opens it for editing.")
			                        .arg(context.Path);
			result.ReadOnlyOnDisk = true;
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
		m_ShapeAnimated.push_back(s.HasDefaultAnimation);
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
	// what the window takes from the scene, read here under the shared build
	readSceneData();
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
	return rebuild(document, nodes, updates, error, true) == RebuildDone;
}

TRebuildOutcome CMaxBackend::tryRebuildShapes(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates,
    QString &error)
{
	return rebuild(document, nodes, updates, error, false);
}

TRebuildOutcome CMaxBackend::rebuild(const CDocument &document, const std::vector<TNodeId> &nodes, std::vector<TShapeUpdate> &updates, QString &error,
    bool wait)
{
	updates.clear();
	if (!m_Scene.Scene)
	{
		error = "The scene is not loaded.";
		return RebuildFailed;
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
		return RebuildDone;

	std::unique_lock<std::mutex> lock(s_SharedBuild, std::defer_lock);
	if (wait)
	{
		lock.lock();
	}
	else if (!lock.try_lock())
	{
		error = "Another model loads in the background and holds the shared shape build: the shapes are built again when it has loaded.";
		return RebuildBusy;
	}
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
	return RebuildDone;
}

void CMaxBackend::collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, QStringList &notes,
    TNodeId overrideId, const NLMTL::CMaterialParams *overrideParams) const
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
			const NLMTL::CMaterialParams &params = ids[i] == overrideId && overrideParams ? *overrideParams : n->params();
			NLMTL::CMaterialParams file;
			std::string err;
			if (!writer.fileParams(si->second, file, err))
			{
				wp.push_back("material '" + toUtf8(n->name()) + "': " + err);
				continue;
			}
			if (paramDifferences(file, params).empty())
				continue;
			writer.writeMaterial(si->second, params, apply, wp, wn);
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

namespace {

/// Put the modification time of a file back (after its bytes were put back): the document
/// compares the stamps of its files with the ones of the load or the last save.
void restoreModificationTime(const QString &path, const QDateTime &time)
{
	QFile f(path);
	if (time.isValid() && f.open(QIODevice::ReadWrite))
	{
		f.setFileTime(time, QFileDevice::FileModificationTime);
		f.close();
	}
}

} // namespace

bool CMaxBackend::save(const CDocument &document, QString &error)
{
	return save(document, false, error);
}

bool CMaxBackend::save(const CDocument &document, bool overwriteChanged, QString &error)
{
	// The view reload and the caches of referenced scenes are the shape build's shared state, which
	// a load in a thread of its own may be filling: one at a time, and the window does not wait
	std::unique_lock<std::mutex> lock(s_SharedBuild, std::try_to_lock);
	if (!lock.owns_lock())
	{
		m_Written.clear();
		m_SaveNotes.clear();
		error = QString("'%1' was not saved: a model loads in the background, or the lightmap preview reads a scene, and holds the shared shape build, "
		                "which the save reloads the view with. Save again when it is done (the status bar says when).")
		            .arg(m_Context.Path);
		return false;
	}
	return saveLocked(document, overwriteChanged, error);
}

bool CMaxBackend::saveLocked(const CDocument &document, bool overwriteChanged, QString &error)
{
	m_Written.clear();
	m_SaveNotes.clear();
	if (!m_SaveUnavailable.isEmpty() || !m_Loaded)
	{
		error = m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable;
		return false;
	}
	const std::string path = toUtf8(m_Context.Path);
	const QDateTime diskTime = QFileInfo(m_Context.Path).lastModified();

	// The file on disk must be the one this backend loaded or last wrote, unless the user chose to
	// overwrite it: the edits are applied to the file as it was loaded, not to the one on disk
	std::vector<uint8> disk;
	std::string err;
	if (!PIPELINE::MAX::readFileBytes(path, disk, err))
	{
		error = QString("'%1' cannot be read: %2.").arg(m_Context.Path, fromUtf8(err));
		return false;
	}
	if (!overwriteChanged && disk != m_DiskImage)
	{
		error = QString("'%1' changed on disk since it was loaded or saved: another program wrote it. Reload it to see that version (the edits of "
		                "the document are lost then), or overwrite it: the edits are then applied to the file as it was loaded and replace the "
		                "other program's version.")
		            .arg(m_Context.Path);
		return false;
	}

	// A load of its own: the file as it was loaded, with every change of the document
	PIPELINE::MAX::CMaxDocument fresh;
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
	PIPELINE::MAX::CMaxDocument::SSaveOptions options;
	options.KeepBackup = true;
	// The disk must still hold the bytes read above, checked again just before the replace (the
	// library's own comparison would be with the image it parsed): an overwrite replaces the version
	// the user chose to write over, not one another program saved since
	options.ExpectedBytes = &disk;
	if (!fresh.save(err, options))
	{
		// The library leaves the file as it was unless it replaced it and then found other bytes in
		// place: what is there then is not this save's file, and nothing is written over it (a
		// refusal because another program wrote the file must leave that program's version)
		error = QString("Saving '%1' failed: %2.").arg(m_Context.Path, fromUtf8(err));
		if (fresh.lastSaveReport().Replaced)
			error += QString(" Another program may have written the file just after it was replaced: it was left as it is.");
		return false;
	}

	// The saved file read again by the exporter's extraction: every material as the document has it
	QStringList differences;
	PIPELINE::MAX::CMaxDocument saved;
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
		// Put back only over this save's own file: another program's write since is left as it is
		std::vector<uint8> now;
		std::string restoreError;
		const bool ours = PIPELINE::MAX::readFileBytes(path, now, restoreError) && now == fresh.fileBytes();
		const bool restored = ours && PIPELINE::MAX::replaceFileBytes(path, disk, restoreError, &fresh.fileBytes());
		if (restored) restoreModificationTime(m_Context.Path, diskTime);
		QString outcome;
		if (restored)
			outcome = QString("The file was put back as it was before the save.");
		else if (ours)
			outcome = QString("The file could not be put back (%1): see the backup '%2.bak'.").arg(fromUtf8(restoreError), m_Context.Path);
		else
			outcome = QString("The file on disk is no longer the one this save wrote (another program wrote it?): it was left as it is.");
		error = QString("Saving '%1' failed: the saved file does not read back as the document:\n- %2\n%3")
		            .arg(m_Context.Path, differences.join("\n- "), outcome);
		return false;
	}

	// The saved file is now the one on disk; the view reads it from now on
	m_DiskImage = saved.fileBytes();
	m_Written << m_Context.Path;
	m_SaveNotes = notes;
	const PIPELINE::MAX::CMaxDocument::SSaveReport &report = fresh.lastSaveReport();
	if (report.Backup == PIPELINE::MAX::CMaxDocument::SSaveReport::BackupReplaced)
		m_SaveNotes << QString("The backup '%1' was not a complete file: it holds the file as it was before this save now.").arg(fromUtf8(report.BackupPath));
	PMAXLOAD::SLoadedMax view;
	if (PMAXLOAD::loadMaxFile(path, view))
	{
		freeScene();
		m_Scene = view;
		MAXSHAPE::dropChangedSceneCaches();
		mapNodes(m_Scene.Scene->container());
		// the save holds the shared build
		readSceneData();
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

bool CMaxBackend::canEditMaterial(const CDocument &document, TNodeId id, QString *reason) const
{
	(void)document;
	return materialWritable(id, reason);
}

bool CMaxBackend::canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const
{
	(void)document;
	return paramWritable(id, key, reason);
}

bool CMaxBackend::canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const
{
	(void)document;
	return trackWritable(id, slot, coord, reason);
}

bool CMaxBackend::canWriteParams(const CDocument &document, TNodeId id, const NLMTL::CMaterialParams &after, QString *reason) const
{
	if (!m_SaveUnavailable.isEmpty() || !m_LoadedWriter)
	{
		if (reason)
			*reason = m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable;
		return false;
	}
	// Refused only for what the edit brings in: problems the document has without it are its own
	QStringList problems, notes, before;
	collectChanges(document, *m_LoadedWriter, false, problems, notes, id, &after);
	if (problems.isEmpty())
		return true;
	collectChanges(document, *m_LoadedWriter, false, before, notes);
	QStringList added;
	for (int i = 0; i < problems.size(); ++i)
		if (!before.contains(problems[i]))
			added << problems[i];
	if (added.isEmpty())
		return true;
	if (reason)
		*reason = added.join("\n");
	return false;
}

bool CMaxBackend::canRename(const CDocument &document, TNodeId id, const QString &name, QString *reason) const
{
	(void)document;
	uint32 index;
	if (!nameWritable(id, reason) || !storageIndex(id, index))
		return false;
	const std::string utf8 = toUtf8(name);
	const ucstring us = NLMISC::CUtfStringView(utf8).toUtf16();
	if (utf8.find('\0') != std::string::npos || NLMISC::CUtfStringView(us).toUtf8() != utf8)
	{
		if (reason)
			*reason = QString("The name '%1' is not valid UTF-8 text without NUL characters.").arg(name);
		return false;
	}
	return true;
}

void CMaxBackend::setLoadHookForTests(void (*hook)())
{
	s_LoadHook = hook;
}

NL3D::CAnimation *CMaxBackend::buildAnimation(const CDocument &document, int shape) const
{
	(void)document;
	// the tracks the load read (readSceneData): the window never waits for the shared build here
	if (shape < 0 || shape >= (int)m_Animations.size() || m_Animations[shape].empty())
		return nullptr;
	const std::vector<uint8> &bytes = m_Animations[shape];
	NL3D::CAnimation *animation = new NL3D::CAnimation();
	try
	{
		// the classes of the tracks
		NL3D::registerSerial3d();
		NLMISC::CMemStream stream(true);
		stream.fill(&bytes[0], (uint32)bytes.size());
		animation->serial(stream);
	}
	catch (const NLMISC::Exception &e)
	{
		// a stream error, a class of track not registered
		nlwarning("Material editor: the default animation of shape %d of '%s', read by the load, does not read back (%s): it does not play.", shape,
		    toUtf8(m_Context.Path).c_str(), e.what());
		delete animation;
		return nullptr;
	}
	return animation;
}

namespace {

/// The parameters of the edited materials, by the storage index of their objects, for a collection in
/// another thread: the objects are looked up again there, under the shared build (a save may have
/// loaded the scene again since).
class CEditedParams : public MATBUILD::IMaterialParamsSource
{
public:
	std::map<uint32, NLMTL::CMaterialParams> ByIndex;
	std::map<CSceneClass *, const NLMTL::CMaterialParams *> ByObject;

	void resolve(PIPELINE::MAX::CSceneClassContainer *container)
	{
		ByObject.clear();
		for (std::map<uint32, NLMTL::CMaterialParams>::const_iterator it = ByIndex.begin(); it != ByIndex.end(); ++it)
		{
			CSceneClass *object = it->first < container->storageObjectCount() ? container->getByStorageIndex(it->first) : nullptr;
			if (object)
				ByObject[object] = &it->second;
		}
	}
	const NLMTL::CMaterialParams *materialParams(CSceneClass *mtl) const override
	{
		std::map<CSceneClass *, const NLMTL::CMaterialParams *>::const_iterator it = ByObject.find(mtl);
		return it != ByObject.end() ? it->second : nullptr;
	}
};

class CMaxLightmapSource : public ILightmapSceneSource, public MAXSHAPE::ILightmapSceneProgress
{
public:
	std::shared_ptr<IBackend> Backend;
	CEditedParams Params;
	std::string ProjectName;
	std::string Path;
	/// Where the textures of the scene's materials are looked for: the project's texture folders, then
	/// the folder of the file.
	std::vector<std::string> TextureFolders;
	std::map<std::string, std::string> TextureFiles;
	std::vector<std::string> Missing;
	const std::function<void(float)> *Progress = nullptr;

	bool collect(NL3D::CLightmapScene &scene, std::string &error, const NLMISC::CAtomicInt *cancel, const std::function<void(float)> &progress) override
	{
		CMaxBackend *backend = static_cast<CMaxBackend *>(Backend.get());
		std::lock_guard<std::mutex> lock(s_SharedBuild);
		if (cancel && cancel->load())
			return false;
		if (!backend->scene().Scene)
		{
			error = "the scene of '" + Path + "' is not loaded";
			return false;
		}
		// as a rebuild of the shapes: what changed on disk among the referenced files is read again
		MAXSHAPE::dropChangedSceneCaches();
		Params.resolve(backend->scene().Scene->container());
		Progress = progress ? &progress : nullptr;
		MAXSHAPE::SLightmapSceneOptions options;
		options.ExportLighting = true;
		options.MaterialParams = &Params;
		options.Cancel = cancel;
		options.Progress = this;
		const bool any = MAXSHAPE::collectLightmapScene(backend->scene(), ProjectName, options, scene);
		Progress = nullptr;
		if (any)
		{
			resolveLightmapSceneTextures(scene, TextureFiles, TextureFolders, Missing);
			return true;
		}
		if (cancel && cancel->load())
			return false;
		error = "no node of '" + Path + "' is a lightmap receiver: none that the shape process exports has a material with the LightMap shader, "
		                                "or those are skinned (a skinned mesh is never lightmapped)";
		return false;
	}
	void steps(uint done, uint total) override
	{
		if (Progress && total)
			(*Progress)((float)done / (float)total);
	}
	bool holdsSharedBuild() const override { return true; }
	std::vector<std::string> notes() const override
	{
		std::vector<std::string> notes;
		if (!Missing.empty())
		{
			std::string names;
			for (size_t i = 0; i < Missing.size(); ++i)
				names += (i ? ", " : "") + Missing[i];
			notes.push_back(NLMISC::toString("%u texture(s) of the scene's materials not found (the lightmapper takes its dummy texture for the "
			                                 "transparency of a shadow casting material): ",
			                    (uint)Missing.size())
			    + names);
		}
		return notes;
	}
	std::string limits() const override
	{
		return "The scene of the shape exporter's --lm-scene, the receivers built from the materials as edited; multi-LOD receivers are not "
		       "lightmapped yet by the lightmapper, and a light's cast-shadow switch is read through a provisional decode.";
	}
};

} // namespace

std::unique_ptr<ILightmapSceneSource> CMaxBackend::lightmapSceneSource(const CDocument &document, const std::shared_ptr<IBackend> &self,
    QString &reason) const
{
	if (!m_Scene.Scene || self.get() != this)
	{
		reason = "The scene of the model is not loaded.";
		return std::unique_ptr<ILightmapSceneSource>();
	}
	// a model without a LightMap material has no receiver: said without a collection
	bool lightmapped = false;
	const std::vector<TNodeId> ids = document.nodeIds();
	for (size_t i = 0; i < ids.size() && !lightmapped; ++i)
	{
		const CMaterialNode *node = document.node(ids[i]);
		lightmapped = node && node->kind() == NodeNel && node->params().iShaderType == NLMTL::ShaderLightMap;
	}
	if (!lightmapped)
	{
		reason = "No material of the model has the LightMap shader: it has nothing to lightmap.";
		return std::unique_ptr<ILightmapSceneSource>();
	}
	std::unique_ptr<CMaxLightmapSource> source(new CMaxLightmapSource());
	source->Backend = self;
	source->Path = toUtf8(m_Context.Path);
	// the texture names of the lightmaps start with the file's stem, as the exporter names them
	source->ProjectName = NLMISC::CFile::getFilenameWithoutExtension(source->Path);
	if (m_Context.AssetPaths)
		source->TextureFolders = m_Context.AssetPaths->textureFolders();
	source->TextureFolders.push_back(NLMISC::CFile::getPath(source->Path));
	documentTextureFiles(document, source->TextureFiles);
	// the edited materials, as the next build of the shapes reads them
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *node = document.node(ids[i]);
		std::map<TNodeId, uint32>::const_iterator index = m_StorageOf.find(ids[i]);
		if (!node || node->kind() != NodeNel || index == m_StorageOf.end())
			continue;
		const NLMTL::CMaterialParams *loaded = document.loadedParams(ids[i]);
		if (loaded && *loaded == node->params())
			continue;
		source->Params.ByIndex[index->second] = node->params();
	}
	return std::unique_ptr<ILightmapSceneSource>(source.release());
}

CSceneClass *CMaxBackend::sceneMaterial(TNodeId id) const
{
	std::map<TNodeId, CSceneClass *>::const_iterator it = m_MaterialOf.find(id);
	return it != m_MaterialOf.end() ? it->second : nullptr;
}

} /* namespace NLMTLDOC */

/* end of file */
