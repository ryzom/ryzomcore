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
#include <QRegularExpression>

#include <nel/misc/atomic.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/time_nl.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>
#include <nel/3d/animation.h>
#include <nel/3d/landscape.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/tile_bank.h>

#include <algorithm>
#include <mutex>
#include <set>

#include "document.h"
#include "landscape.h"
#include "max_writer.h"
#include "param_diff.h"
#include "path_text.h"
#include "workspace.h"

#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/stored_text.h"
#include "../../pipeline_max/summary_thumbnail.h"
#include "../../pipeline_max/builtin/control_transform.h"
#include "../../pipeline_max/builtin/multi_mtl.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max_export_common/appdata_util.h"
#include "../../pipeline_max_export_common/biped_rig.h"
#include "../../pipeline_max_export_common/node_props.h"
#include "../../pipeline_max_export_common/export_ids.h"
#include "../../pipeline_max_export_common/tool_contracts.h"
#include "../../pipeline_max_export_common/xref_resolve.h"
#include "../../pipeline_max_export_shape/lm_scene_build.h"
#include "../../pipeline_max_export_shape/max_shape_build.h"
#include "../../pipeline_max_export_shape/material_scene.h"
#include "../../pipeline_max_export_shape/mesh_eval.h"
#include "../../pipeline_max_export_shape/scene_lib.h"
#include "../../pipeline_max_export_zone/zone_export.h"
// the sink of the patch evaluation alone (the evaluation itself is the zone library's)
#define PIPELINE_PATCH_EVAL_MESSAGES_ONLY
#include "../../pipeline_max_export_common/patch_eval.h"
#undef PIPELINE_PATCH_EVAL_MESSAGES_ONLY
#include "../../pipeline_max/class_directory_3.h"
#include "../../pipeline_max/config.h"
#include "../../pipeline_max/dll_directory.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_referrers.h"
#include "../../pipeline_max/builtin/derived_object.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/nel_mtl.h"
#include "../../pipeline_max/builtin/std_mat_2.h"
#include "../../nel_material/material_build.h"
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

/// A reason of the .max library in the words of the editor: the library does not name the program
QString libraryWords(const std::string &why)
{
	return QString::fromUtf8(why.c_str()).replace("the modelling program", "3ds Max");
}

/// What the editor says when its copies of a file do not agree on an edit that adds objects: the edit is not made, or
/// what was made is not written; and the way out, a reload of the file
QString inconsistentState(const QString &what)
{
	return QString("The editor's own state is inconsistent (%1): nothing was changed in the file. Reload the file to go on; the edits made since it "
	               "was last saved are lost.")
	    .arg(what);
}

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
		// (the files the XRef objects show are in that cache too: one that changed is read anew)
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

const NLMISC::CClassId s_MixClass(0x00000230, 0x00000000);

/// The words for the texmap of a class (its class id as the extraction writes it) that a material holds in a slot,
/// by the name of its class: "a Reflect/Refract texmap"
QString texmapWords(CSceneClass *mtl, const std::string &classId)
{
	PIPELINE::MAX::BUILTIN::CReferenceMaker *maker = dynamic_cast<PIPELINE::MAX::BUILTIN::CReferenceMaker *>(mtl);
	for (uint r = 0; maker && r < maker->nbReferences(); ++r)
	{
		PIPELINE::MAX::BUILTIN::CReferenceMaker *block = maker->getReference(r);
		for (uint k = 0; block && k < block->nbReferences(); ++k)
		{
			const CSceneClass *texmap = block->getReference(k);
			if (texmap && texmap->classDesc()->classId().toString() == classId)
				return QString("a %1 texmap").arg(fromUtf8(ucstring(texmap->classDesc()->displayName()).toUtf8()));
		}
	}
	return QString("a texmap of class %1").arg(fromUtf8(classId));
}

/// What a texture slot of a .max file that holds a cube map (a Reflect/Refract texmap) is: its bitmaps by the faces as the
/// texmap names them (up, down, left, right, front, back: the faces +Z, -Z, -X, +X, -Y, +Y of NL3D::CTextureCube), and
/// that the editor shows it and does not change it
QString cubeMapText(uint slot, const NLMTL::CTextureSlot &texture)
{
	static const struct
	{
		uint Face;
		const char *Name;
	} faces[] = { { 4, "Up" }, { 5, "Down" }, { 1, "Left" }, { 0, "Right" }, { 3, "Front" }, { 2, "Back" } };
	QStringList files;
	for (const auto &f : faces)
	{
		const QString name = QFileInfo(fromUtf8(texture.CubeFiles[f.Face]).replace('\\', '/')).fileName();
		files << QString("%1 %2").arg(QString::fromLatin1(f.Name), name.isEmpty() ? QString("(no bitmap)") : name);
	}
	return QString("Texture slot %1 holds the Reflect/Refract cube map '%2', of the bitmaps %3. The view draws the cube; the editor does not change it, as it "
	               "writes no cube map into a .max file.")
	    .arg(slot + 1)
	    .arg(fromUtf8(texture.Name), files.join(", "));
}

/// A mesh shape without a vertex (an open spline converts to one): nothing of it is drawn
bool hasNoVertex(NL3D::IShape *shape)
{
	if (NL3D::CMesh *m = dynamic_cast<NL3D::CMesh *>(shape))
		return m->getVertexBuffer().getNumVertices() == 0;
	if (NL3D::CMeshMRM *m = dynamic_cast<NL3D::CMeshMRM *>(shape))
		return m->getVertexBuffer().getNumVertices() == 0;
	return false;
}

/// What a built shape is to the export (TShapeRole: the first that applies, in its order)
TShapeRole shapeRoleOf(INode &node, bool exported)
{
	if (exported)
		return ShapeExported;
	PIPELINE::MAX::BUILTIN::CNodeImpl *n = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(&node);
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::CollisionExterior))
		return ShapeCollisionExterior;
	if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::Collision))
		return ShapeCollision;
	return acceleratorRole(NODEPROPS::nodePropInt(n, NLSCENEPROPS::AccelType));
}

/// The geometry the shape process does not write that the view shows no shape of either: a LOD of another node (the
/// multi-LOD shape of that node shows it) and a part of a skeleton (a bone is no surface of the scene)
bool leftOutOfTheView(INode &node, const MAXSHAPE::SSceneNodes &nodes)
{
	const std::string name = SCENELIB::nodeName(node);
	if (nodes.LodSlaveNames.count(NLMISC::toLowerAscii(name)))
		return true;
	return SCENELIB::startsWithBip(name) || SCENELIB::startsWithBip(SCENELIB::nodeName(*SCENELIB::rootOf(&node)));
}

uint shapeMaterialCount(NL3D::IShape *shape)
{
	if (NL3D::CMeshBase *m = dynamic_cast<NL3D::CMeshBase *>(shape))
		return m->getNbMaterial();
	if (dynamic_cast<NL3D::CSegRemanenceShape *>(shape))
		return 1;
	return 0;
}

const char *s_StandardReadOnly = "This material is not a NeL Material: the view shows it as it exports, and it cannot be edited here.";

/// Why a value of the catalogue is not edited on a Standard material
QString notOfAStandard(const NLMTL::CParamKey &key)
{
	// the second texture slot of the catalogue is where the Specular map of a Standard material is shown, of which
	// the export reads only that there is one, switched on
	if (key.isTexField() && key.Param == NLMTL::textureParam(1))
		return QString("The export reads of the Specular map of a Standard material only that there is one, switched on: the map itself is "
		               "changed in 3ds Max. (%1)")
		    .arg(fromUtf8(standardMapLabel(key)));
	return QString("%1 is a setting of a NeL Material, which a Standard material does not have. To use it, make the material a NeL Material in 3ds Max.")
	    .arg(fromUtf8(paramLabel(key)));
}

const char *s_NestedMulti = "Inside another Multi/Sub-Object, this Multi/Sub-Object exports as one plain material: its sub-materials are not "
                            "exported there.";

/// Makes the nodes of the material scene objects, once per object; a material's id is its storage index + 1
/// (the same in every load of the file, whatever the order the materials are met in).
struct CNodeMaker
{
	SLoadResult &Result;
	std::map<CSceneClass *, TNodeId> &NodeOf;
	std::map<TNodeId, CSceneClass *> &MaterialOf;
	std::map<TNodeId, NL3D::CMaterial> &Fixed;
	std::map<TNodeId, NLMTL::SMaterialInfo> &FixedInfo;
	const std::map<const CSceneClass *, uint32> &IndexOf;
	/// The writer of the file as loaded, NULL when the file cannot be saved: which Standard materials take edits
	const CMaxMaterialWriter *Writer;

	CNodeMaker(SLoadResult &result, std::map<CSceneClass *, TNodeId> &nodeOf, std::map<TNodeId, CSceneClass *> &materialOf,
	    std::map<TNodeId, NL3D::CMaterial> &fixed, std::map<TNodeId, NLMTL::SMaterialInfo> &fixedInfo, const std::map<const CSceneClass *, uint32> &indexOf,
	    const CMaxMaterialWriter *writer)
	    : Result(result)
	    , NodeOf(nodeOf)
	    , MaterialOf(materialOf)
	    , Fixed(fixed)
	    , FixedInfo(fixedInfo)
	    , IndexOf(indexOf)
	    , Writer(writer)
	{
	}

	/// A Multi/Sub-Object met inside another one: the exporter builds it as one material there
	void markNested(CMaterialNode &node, CSceneClass *mtl)
	{
		if (Fixed.count(node.id()))
			return;
		NL3D::CMaterial material;
		MATBUILD::SMaterialInfo info;
		try
		{
			MATBUILD::buildSceneMaterial(material, info, mtl, false);
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &)
		{
			// (a material of it is not read at the time of the file, which that material says: the view shows the default
			// material in its place, as for that material)
			material.initLighted();
			material.setLighting(true, NLMISC::CRGBA::Black, NLMISC::CRGBA::White, NLMISC::CRGBA::White, NLMISC::CRGBA::Black);
		}
		Fixed[node.id()] = material;
		node.addProblem(SProblem(SeverityInfo, ProblemLoad, s_NestedMulti));
	}

	/// A material as the exporter builds it through its Standard path. A Standard material the file can take edits
	/// of (editable) is edited in place: the values the export reads of it are the ones the file stores (the built
	/// material folds some of them: the specular level into the specular color, the self-illumination into the
	/// emissive color). Any other is shown read-only, with the reason.
	void makeStandard(CMaterialNode &node, CSceneClass *mtl, const QString &reason, bool editable)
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
		std::map<const CSceneClass *, uint32>::const_iterator index = IndexOf.find(mtl);
		std::string why;
		const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(mtl);
		if (editable && standard && Writer && index != IndexOf.end() && Writer->standardWritable(index->second, why))
		{
			// its parameters are the values the file stores and the maps the export reads of it, as the file stores
			// them: the Diffuse map in texture slot 1, the Specular map in texture slot 2, the Opacity map in a
			// place of its own. The rest of a NeL Material's parameters is none of its own and stays at the defaults
			// (what the built material would give for them follows the values, the alpha test the opacity and the
			// Opacity map: it is said where it is shown, from the material as built then)
			NLMTL::CMaterialParams own = NLMTL::newMaterialParams(toUtf8(node.name()));
			own.Kind = NLMTL::MaterialOther;
			for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
			{
				own.Slots[s].Enabled = false;
				own.Slots[s].TexGen = false;
				own.Slots[s].resetTexMap();
			}
			// (a value a controller drives is none the file stores as a value: it shows what the export uses for it)
			CMaxMaterialWriter::standardExportDefaults(own);
			CMaxMaterialWriter::readStandardValues(standard, own);
			std::vector<std::string> messages;
			CMaxMaterialWriter::readStandardMaps(standard, own, &messages);
			node.setParams(own);
			node.setName(node.name());
			node.setReadOnlyReason(QString());
			for (size_t i = 0; i < messages.size(); ++i)
				node.addProblem(SProblem(SeverityWarning, ProblemLoad, QString("Diffuse map: %1").arg(fromUtf8(messages[i]))));
			return;
		}
		node.setParams(params);
		node.setName(node.name());
		// (the material as built has its map without the placement and the crop, which its build gives the meshes: the
		// sample takes them from there)
		FixedInfo[node.id()] = info;
		// why this Standard material takes no edit, in the library's words, after the artist's
		node.setReadOnlyReason(editable && standard && !why.empty() ? QString("%1 (%2)").arg(reason, fromUtf8(why)) : reason);
	}

	/// Whether the material takes its values at the time the scene is read at (the time the file was saved at, or frame 0:
	/// readAtFrame0Where), as the export builds it. In a scene read at tick 0 it does. One whose controller has no value
	/// the tools read at that time
	/// (PIPELINE::MAX::BUILTIN::EValueAtTime) is not read: no value of it is shown, it takes no edit, the view shows the
	/// default material in its place, and the shapes made with it are left out with the same error (the shape export
	/// fails on them)
	bool readableAtFileTime(CMaterialNode &node, CSceneClass *mtl)
	{
		sint32 ticks = 0;
		std::string why;
		if (mtl->readTime(ticks, why) && ticks == 0)
			return true;
		try
		{
			NL3D::CMaterial material;
			MATBUILD::SMaterialInfo info;
			MATBUILD::buildSceneMaterial(material, info, mtl, false);
			return true;
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			node.setKind(NodeUnsupported);
			NLMTL::CMaterialParams none;
			none.Kind = NLMTL::MaterialOther;
			node.setParams(none);
			node.setName(node.name());
			NL3D::CMaterial material;
			material.initLighted();
			material.setLighting(true, NLMISC::CRGBA::Black, NLMISC::CRGBA::White, NLMISC::CRGBA::White, NLMISC::CRGBA::Black);
			Fixed[node.id()] = material;
			node.setReadOnlyReason(QString("The material is not read at the time the file was saved at: %1.").arg(QString::fromUtf8(e.what())));
			node.addProblem(SProblem(SeverityError, ProblemLoad,
			    QString("The material is not read at the time the file was saved at, and the view shows the default material in its place: %1.")
			        .arg(QString::fromUtf8(e.what())))
			        .labelled("Its values are not read: the default material is shown"));
			return false;
		}
	}

	TNodeId add(CSceneClass *mtl, bool inMulti)
	{
		std::map<CSceneClass *, TNodeId>::const_iterator found = NodeOf.find(mtl);
		if (found != NodeOf.end())
		{
			if (inMulti && MATSCENE::isMultiMaterial(mtl))
				if (CMaterialNode *known = nodeById(found->second))
					markNested(*known, mtl);
			return found->second;
		}
		std::map<const CSceneClass *, uint32>::const_iterator index = IndexOf.find(mtl);
		nlassert(index != IndexOf.end());
		const TNodeId id = (TNodeId)index->second + 1;
		NodeOf[mtl] = id;
		MaterialOf[id] = mtl;
		const size_t at = Result.Nodes.size();
		Result.Nodes.push_back(CMaterialNode());

		CMaterialNode node;
		node.setId(id);
		node.setName(fromUtf8(MATBUILD::materialName(mtl)));
		if (MATSCENE::isMultiMaterial(mtl))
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
				    "The Multi/Sub-Object has no sub-material to export: it exports as one plain material.",
				    "Put materials into its slots in 3ds Max."));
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
				    QString("%1 of the %2 sub-material slots are empty or hold no material; the export leaves them out.")
				        .arg(node.storedSubCount() - (uint)subs.size())
				        .arg(node.storedSubCount())));
			if (inMulti)
				markNested(node, mtl);
		}
		else if (!readableAtFileTime(node, mtl))
		{
			// (no value of it is read: readableAtFileTime)
		}
		else if (MATBUILD::isNelMaterialObject(mtl))
		{
			const uint32 version = MATBUILD::nelMaterialScriptVersion(mtl);
			if (version > 0 && version < NLMTL::ScriptVersion14)
			{
				makeStandard(node, mtl,
				    QString("A NeL Material of script version %1 exports as the Standard material it holds: open the file in 3ds Max "
				            "with the current NeL Material script and save it to edit the material here.")
				        .arg(version),
				    false);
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
					{
						// a flag that follows the shader type is set from it whatever drives it in the file: its note
						// (kept, the flag is not a stored constant) is no remark about the material. But the shape build
						// decides a water shape from bWater itself, which it does not read when a controller drives it.
						if (NLMTL::paramInfo(params.Notes[i].Param).Flags & NLMTL::FlagDerived)
						{
							if (params.Notes[i].Param == NLMTL::P_bWater && params.iShaderType == NLMTL::ShaderWater)
								node.addProblem(SProblem(SeverityWarning, ProblemLoad,
								    "The shader type is Water, but its water switch (bWater) is driven by a controller, which the export does not read: a node "
								    "with this material exports as an ordinary mesh, not as water, and the view shows it so.")
								        .labelled("Exports as an ordinary mesh, not as water"));
							continue;
						}
						// (in a few words by the caption of its control; a value without one has only the name of its parameter)
						const QString label = fromUtf8(paramLabel(NLMTL::CParamKey(params.Notes[i].Param)));
						const QString field = NLMTL::paramInfo(params.Notes[i].Param).Label.empty() ? QString("A value without a field") : label;
						QString words;
						if (params.Notes[i].Kind == NLMTL::NoteControllerRead)
							words = QString("%1 is animated in the file").arg(field);
						else if (params.Notes[i].Kind == NLMTL::NoteControllerNotRead)
							words = QString("%1 has a controller that is not read").arg(field);
						else if (params.Notes[i].Kind == NLMTL::NoteNotStored)
							words = QString("%1 is not stored in the file").arg(field);
						node.addProblem(SProblem(SeverityInfo, ProblemLoad, QString("%1: %2").arg(label, fromUtf8(params.Notes[i].Text))).labelled(words));
					}
					// a texture slot that holds a texmap the editor does not read: the view shows no texture for it
					for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
						if (params.Slots[s].Kind == NLMTL::TexMapUnsupported)
						{
							if (params.Slots[s].ClassName == s_MixClass.toString())
								node.addProblem(SProblem(SeverityWarning, ProblemLoad,
								    QString("Texture slot %1 holds a Mix texmap, from which no texture is built: the view shows none for this slot, and the "
								            "game neither.")
								        .arg(s + 1),
								    "Put a Bitmap or a NeL Multi Bitmap in the slot in 3ds Max.")
								        .labelled(QString("Texture %1: a Mix texmap gives no texture").arg(s + 1)));
							else
								node.addProblem(SProblem(SeverityWarning, ProblemLoad,
								    QString("Texture slot %1 holds %2, which the editor does not read: the view shows no texture for this slot.")
								        .arg(s + 1)
								        .arg(texmapWords(mtl, params.Slots[s].ClassName)))
								        .labelled(QString("Texture %1: its texmap is not read").arg(s + 1)));
						}
					// a texture slot that holds a cube map: its bitmaps, and that it is shown and not changed
					for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
						if (params.Slots[s].Kind == NLMTL::TexMapCube)
							node.addProblem(SProblem(SeverityInfo, ProblemLoad, cubeMapText(s, params.Slots[s]), "Change it in 3ds Max.")
							        .labelled(QString("Texture %1: a cube map, changed in 3ds Max only").arg(s + 1)));
					// values NeL stops on: the shapes show the default material for it until one is chosen
					NLMTL::CBuildOptions check;
					check.ExportLighting = false;
					std::vector<std::string> errors;
					NLMTL::checkBuildValues(params, check, errors);
					for (size_t i = 0; i < errors.size(); ++i)
						node.addProblem(SProblem(SeverityError, ProblemBuild, fromUtf8(errors[i]),
						    "The view shows the default material in its place until the value is corrected."));
				}
				else
				{
					node.setKind(NodeUnsupported);
					// no value of it is shown: none is read
					NLMTL::CMaterialParams none;
					none.Kind = NLMTL::MaterialOther;
					node.setParams(none);
					node.setName(node.name());
					NL3D::CMaterial material;
					MATBUILD::SMaterialInfo info;
					MATBUILD::buildSceneMaterial(material, info, mtl, false);
					Fixed[id] = material;
					std::string mismatch;
					if (MATBUILD::nelMaterialBlocksMismatch(mtl, mismatch))
					{
						// the blocks would be decoded into other values than the modelling program reads from them (the value marks
						// of such values would be about values the file does not hold)
						node.setReadOnlyReason("The material is not read (its stored data does not match the NeL Material definition stored in the "
						                       "file), so it cannot be edited here.");
						node.addProblem(SProblem(SeverityError, ProblemLoad,
						    QString("The stored data of this NeL Material does not match the NeL Material definition stored in the file (%1): its "
						            "values are not read, and the view shows the default material in its place.")
						        .arg(fromUtf8(mismatch)),
						    "Open the file in 3ds Max and save it, which rewrites the material.")
						        .labelled("Its values are not read: the default material is shown"));
					}
					else
					{
						node.setReadOnlyReason(QString("%1: it exports as the default material. Open the file in 3ds Max "
						                               "with the current NeL Material script and save it to upgrade the material.")
						        .arg(messages.empty() ? QString("The NeL Material cannot be read") : fromUtf8(messages.back())));
					}
				}
			}
		}
		else
		{
			makeStandard(node, mtl, s_StandardReadOnly, true);
		}
		Result.Nodes[at] = node;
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

// The definition of the constant of the header: it is also used through a reference (as the value pushed onto
// m_SceneNodeIndex), which needs one
const uint32 CMaxBackend::NoStorageIndex;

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
/// The superclass of materials.
const PIPELINE::MAX::TSClassId s_MaterialSuperClass = 0xc00;
/// The class of an XRef whose referenced file is missing (the resolver warned about it).
const uint32 s_UnresolvedXRef = 0x92aab38c;

} // namespace

void CMaxBackend::CTransformGapMessages::valueAtTime(const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
{
	if (!m_Said.insert(std::string(e.what())).second)
		return;
	Problems.push_back(SProblem(SeverityError, ProblemLoad, QString::fromUtf8(e.what()) + QString(". The view leaves out what it is part of, and the export fails on it.")));
	if (!e.Node.empty())
	{
		Problems.back().Node = QString::fromUtf8(e.Node.c_str());
		PIPELINE::MAX::BUILTIN::EValueAtTime own = e;
		own.Node.clear();
		STimeError timeError;
		timeError.Problem = Problems.size() - 1;
		timeError.Node = e.Node;
		timeError.Error = own.text();
		TimeErrors.push_back(timeError);
	}
}

void CMaxBackend::CTransformGapMessages::transformGap(const MAXSCENE::STransformGap &gap)
{
	const std::string what = MAXSCENE::transformGapWhat(gap);
	if (!m_Said.insert(gap.Node + "\t" + what).second)
		return;
	QString remedy;
	switch (gap.Kind)
	{
	case MAXSCENE::STransformGap::LookAtTarget:
		remedy = "In 3ds Max, give its Look At controller a target node, or give the node a Position/Rotation/Scale controller.";
		break;
	case MAXSCENE::STransformGap::LookAtSettings:
	case MAXSCENE::STransformGap::LookAtFlippedY:
	case MAXSCENE::STransformGap::LookAtAxisRoll:
	case MAXSCENE::STransformGap::LookAtAxisVertical:
		remedy = "In 3ds Max, set the axis of its Look At controller to Z, not flipped (the -Z axis toward the target), as every Look At of the "
		         "graphics folders is set.";
		break;
	case MAXSCENE::STransformGap::LookAtUpNode:
		remedy = "In 3ds Max, set its Look At controller not to take its target as the up node, or give it a target that is neither turned nor "
		         "scaled.";
		break;
	case MAXSCENE::STransformGap::LookAtCycle:
		remedy = "In 3ds Max, link the target so that its place does not follow the node.";
		break;
	case MAXSCENE::STransformGap::LookAtDirection:
		remedy = "In 3ds Max, move the target away from the node.";
		break;
	case MAXSCENE::STransformGap::LookAtRoll:
		remedy = "In 3ds Max, give the roll of its Look At controller a Bezier Float or Linear Float controller.";
		break;
	case MAXSCENE::STransformGap::Transform:
	case MAXSCENE::STransformGap::Position:
	case MAXSCENE::STransformGap::Rotation:
	case MAXSCENE::STransformGap::Scale:
	case MAXSCENE::STransformGap::Component:
	case MAXSCENE::STransformGap::EulerOrder:
		remedy = "In 3ds Max, give it a Position/Rotation/Scale controller of key controllers, Position XYZ, Euler XYZ or Scale XYZ.";
		break;
	default:
		// (the texts of the gaps of a walk hold their remedy; getNodeTM gives none of them)
		break;
	}
	SProblem problem(SeverityWarning, ProblemLoad,
	    QString("The node '%1' is placed without part of its transform: %2. The view places it so, as the exports that place nodes by this "
	            "matrix (instance groups, PACS primitives, lights) do.")
	        .arg(fromUtf8(gap.Node), fromUtf8(what)),
	    remedy);
	problem.Node = fromUtf8(gap.Node);
	Problems.push_back(problem);
}

void CMaxBackend::readSceneData()
{
	readFileLights();
	readPacsPrimitives();
	readSceneHelpers();
	if (!m_Scene.Scene)
		return;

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

/// When the instance group export places the instances of a file (and the particle systems they are): at tick 0, as the export
/// plugin places them whatever the time it exports at; in a file saved at tick 0 that is the time of the file
static MAXSCENE::TKeyValue instancesTime(const PMAXLOAD::SLoadedMax &scene)
{
	sint32 ticks = 0;
	std::string why;
	return scene.Scene && scene.Scene->readTime(ticks, why) && ticks == 0 ? MAXSCENE::KeyValueAtFileTime : MAXSCENE::KeyValueAtTick0;
}

/// The time the scene is read at, as the notes say it: "frame 0", "frame 50" (the time the file stores, or frame 0 where
/// the document reads it there: readAtFrame0)
static QString timeOfScene(const PMAXLOAD::SLoadedMax &scene)
{
	sint32 ticks = 0;
	std::string why;
	if (scene.Scene && scene.Scene->readTime(ticks, why))
		return QString::fromStdString(scene.Scene->timeText(ticks));
	return QString("the time of the file");
}

/// Whether a file is read at frame 0 instead of the time it was saved at (SLoadContext::ReadAtFrame0): one whose time is
/// not frame 0, or not known. A file saved at frame 0 is read there either way
static bool readsAtFrame0(const SLoadContext &context, const PIPELINE::MAX::CScene *scene)
{
	sint32 ticks = 0;
	std::string why;
	return context.ReadAtFrame0 && scene && !(scene->fileTime(ticks, why) && ticks == 0);
}

/// The scene read at frame 0 where readsAtFrame0 says so (PIPELINE::MAX::CScene::setGivenFrame, which takes frame 0 at
/// any frame rate)
static void readAtFrame0Where(const SLoadContext &context, PIPELINE::MAX::CScene *scene)
{
	std::string why;
	if (readsAtFrame0(context, scene))
		scene->setGivenFrame(0, why);
}

void CMaxBackend::readFileLights()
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
	tmCache.Sink = &m_TransformGaps;
	// the nodes of the scene by their objects (readSceneNodes)
	std::map<const INode *, TSceneNodeId> idOf;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
		idOf[m_SceneNodeObjects[i]] = (TSceneNodeId)i + 1;
	for (PIPELINE::MAX::CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		try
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
			{
				light.Light = NL3D::CLightmapLight();
				bool sun = false;
				light.RealtimeDecoded = LMSCENE::convertRealtimeLight(light.RealtimeLight, *node, object, tmCache, sun);
			}
			// for the view, which draws every light node: the node, where it is (as the decode places a light it reads) and
			// where the node it looks at is
			const std::map<const INode *, TSceneNodeId>::const_iterator id = idOf.find(node);
			light.Node = id != idOf.end() ? id->second : NoSceneNode;
			const MAXMATH::Matrix3M nodeTM = SCENELIB::getNodeTM(node, tmCache);
			light.Position = NLMISC::CVector(nodeTM.m[3][0], nodeTM.m[3][1], nodeTM.m[3][2]);
			if (PIPELINE::MAX::BUILTIN::CControlLookAt *lookAt = dynamic_cast<PIPELINE::MAX::BUILTIN::CControlLookAt *>(node->getReference(0)))
			{
				if (INode *target = dynamic_cast<INode *>(lookAt->targetNode()))
				{
					const MAXMATH::Matrix3M targetTM = SCENELIB::getNodeTM(target, tmCache);
					light.HasTarget = true;
					light.Target = NLMISC::CVector(targetTM.m[3][0], targetTM.m[3][1], targetTM.m[3][2]);
				}
			}
			m_FileLights.push_back(light);
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			m_TransformGaps.valueAtTime(e);
		}
	}
	m_FileLightsRead = true;
}

void CMaxBackend::readPacsPrimitives()
{
	// the nodes the PACS primitive export takes, each as that export reads and places it; a primitive it cannot read (the
	// function the export itself asks says why) is not drawn
	m_PacsPrimitives.clear();
	if (!m_Scene.Scene)
		return;
	SCENELIB::SNodeTMCache tmCache;
	tmCache.Sink = &m_TransformGaps;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		if (!node || !MAXSCENE::isPacsPrimitiveNode(*node))
			continue;
		SPacsPrimitive primitive;
		primitive.Node = (TSceneNodeId)i + 1;
		MAXSCENE::SPacsPrimitive read;
		std::string why;
		bool placed = false;
		try
		{
			placed = MAXSCENE::pacsPrimitive(*node, tmCache, read, why);
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			m_TransformGaps.valueAtTime(e);
			continue;
		}
		if (placed)
		{
			primitive.Placement = read.Placement;
			m_PacsPrimitives.push_back(primitive);
		}
		else
		{
			nlwarning("The PACS primitive '%s' is not drawn in the view: %s (the PACS primitive export stops on the same)", SCENELIB::nodeName(*node).c_str(), why.c_str());
		}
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
	// The objects of another load of the same file, by storage index: a material that is converted in the scene is its
	// NeL Material there
	m_NodeOf.clear();
	m_MaterialOf.clear();
	for (std::map<TNodeId, uint32>::const_iterator it = m_LoadedStorageOf.begin(); it != m_LoadedStorageOf.end(); ++it)
	{
		uint32 index = it->second;
		indexIn(m_SceneConversions, it->first, index);
		CSceneClass *sc = index < container->storageObjectCount() ? container->getByStorageIndex(index) : nullptr;
		if (!sc)
			continue;
		m_NodeOf[sc] = it->first;
		m_MaterialOf[it->first] = sc;
	}
	for (size_t i = 0; i < m_ShapeNodes.size() && i < m_ShapeNodeIndex.size(); ++i)
		m_ShapeNodes[i] = m_ShapeNodeIndex[i] < container->storageObjectCount() ? dynamic_cast<INode *>(container->getByStorageIndex(m_ShapeNodeIndex[i])) : nullptr;
	for (size_t i = 0; i < m_SceneNodeObjects.size() && i < m_SceneNodeIndex.size(); ++i)
		m_SceneNodeObjects[i] = m_SceneNodeIndex[i] < container->storageObjectCount() ? dynamic_cast<INode *>(container->getByStorageIndex(m_SceneNodeIndex[i])) : nullptr;
}

QString evalWarningText(const std::string &warning, const std::function<QString(const std::string &)> &className)
{
	static const char *const named[][2] = { { "bend", "Bend" }, { "twist", "Twist" }, { "taper", "Taper" }, { "stretch", "Stretch" },
		{ "morpher", "Morpher" }, { "mirror", "Mirror" }, { "ffdbinding", "FFD binding" }, { "copymap", "Copy Map" }, { "skin", "Skin" } };
	// (a value not read at the time of the file is no part the editor leaves out: the message of the shape says it, timeError)
	if (warning.compare(0, 5, "time:") == 0)
		return QString();
	const size_t colon = warning.find(':');
	const std::string kind = warning.substr(0, colon), what = colon == std::string::npos ? std::string() : warning.substr(colon + 1);
	QString text;
	if (kind == "modifier" && !what.empty() && what[0] == '(')
		text = QString("its %1 modifier").arg(className(what));
	else if (kind == "modifier" && what == "uvwmap-face")
		text = "the face mapping of its UVW Map modifier";
	else if (kind == "modifier" && what == "editpoly-hide")
		text = "the hidden faces of its Edit Poly modifier";
	else if (kind == "modifier")
	{
		text = QString("a setting of its %1 modifier").arg(fromUtf8(what));
		for (const auto &n : named)
			if (what == n[0])
				text = QString("a setting of its %1 modifier").arg(n[1]);
	}
	else if (kind == "selection" || kind == "softselection")
	{
		static const char *const modifiers[][2] = { { "editpoly", "Edit Poly" }, { "meshselect", "Mesh Select" }, { "unwrap", "Unwrap UVW" },
			{ "uvwmap", "UVW Map" }, { "Mirror", "Mirror" } };
		QString modifier = fromUtf8(what);
		for (const auto &n : modifiers)
			if (what == n[0])
				modifier = n[1];
		text = QString("the %1 of its %2 modifier").arg(kind == "selection" ? "selection" : "soft selection", modifier);
	}
	else if (kind == "morpher")
	{
		static const char *const parts[][2] = { { "autoload", "the targets of its Morpher (they load from files)" },
			{ "options", "the options of its Morpher" }, { "channel", "a channel of its Morpher" },
			{ "progressive", "the progressive morphs of its Morpher" }, { "points", "the point targets of its Morpher" },
			{ "percent", "the percentage limits of its Morpher" } };
		text = QString("a setting of its Morpher");
		for (const auto &n : parts)
			if (what == n[0])
				text = n[1];
	}
	else if (kind == "shape-class")
		text = QString("its %1 spline").arg(className(what));
	else if (kind == "object")
		text = QString("its %1 object").arg(className(what));
	else if (kind == "primitive")
		text = QString("a setting of its %1 object").arg(className(what));
	else if (kind == "xref-source")
		// (no part of an object the editor evaluates: the reason of the node says that the object is not found, skippedNodeWords)
		return QString();
	else if (kind == "polymap" && what.empty())
		text = "a map channel stored without a readable index";
	else if (kind == "polymap")
		text = QString("the %1 of its map channel %2 (not readable)").arg(what == "0" ? "vertex colors" : "texture coordinates", fromUtf8(what));
	else
		text = "a part of its object";
	return text;
}

namespace {

/// A part of a biped.
const NLMISC::CClassId s_BipedObjectClass(0x00009125, 0x00000000);

QString classNameOf(PIPELINE::MAX::CClassDirectory3 *cd, const CSceneClass *sc)
{
	if (!sc)
		return QString();
	uint16 index;
	if (cd && cd->findIndex(sc->classDesc()->superClassId(), sc->classDesc()->classId(), index) && cd->get(index))
		return fromUtf8(cd->get(index)->displayName().toUtf8());
	return fromUtf8(ucstring(sc->classDesc()->displayName()).toUtf8());
}

/// In words, what the mesh evaluation left out of a node's shape (MAXSHAPE::SBuiltShape::EvalWarnings), each once
QStringList evalWarningWords(const PMAXLOAD::SLoadedMax &scene, const std::vector<std::string> &warnings)
{
	// the name of a class by its id, from the objects of the file
	const auto className = [&scene](const std::string &id) -> QString {
		PIPELINE::MAX::CSceneClassContainer *container = scene.Scene ? scene.Scene->container() : nullptr;
		for (uint32 i = 0; container && i < container->storageObjectCount(); ++i)
		{
			const CSceneClass *sc = container->getByStorageIndex(i);
			if (sc && sc->classDesc()->classId().toString() == id)
				return classNameOf(scene.Cd, sc);
		}
		return QString("of class %1").arg(fromUtf8(id));
	};
	QStringList words;
	for (const std::string &w : warnings)
	{
		const QString text = evalWarningText(w, className);
		if (!text.isEmpty() && !words.contains(text))
			words << text;
	}
	return words;
}

/// A list in words: "a, b and c"
QString wordList(const QStringList &items)
{
	if (items.size() < 2)
		return items.join(QString());
	return QStringList(items.mid(0, items.size() - 1)).join(", ") + " and " + items.last();
}

/// What the exports say of a node whose object is a compound object (a Boolean), with the remedy, as the window says it: the
/// class by its name alone, the file of an XRef object from the graphics folder; empty for another node
QString compoundWords(INode &node, const QString &graphics)
{
	QString text = fromUtf8(MESHEVAL::compoundObjectText(node, false));
	std::vector<XREFRESOLVE::SSource> sources;
	std::string error;
	if (!text.isEmpty() && XREFRESOLVE::xrefSourcesOf(node, sources, error) && !sources.empty())
		text.replace(fromUtf8(sources.back().Path), "'" + pathInGraphics(fromUtf8(sources.back().Path), graphics) + "'");
	return text;
}

/// skippedNodeWords in a few words
QString skipLabel(const std::string &reason)
{
	if (reason == "ambiguous-lod-name")
		return "its LOD list names several nodes";
	if (reason == "mrm-numbers")
		return "its MRM numbers are out of range";
	if (reason == "remanence-trail")
		return "its remanence trail is too long";
	if (reason == "xref-source")
		return "its XRef object is not found";
	if (reason == "value-at-time")
		return "a value of it is not read";
	return skippedNodeWords(reason);
}

/// The error of a node that gives no shape for a value the file does not give at its time (error: the error of the value, which
/// names another node only)
QString noShapeAtTimeText(const QString &name, const QString &error)
{
	return QString("Node '%1' gives no shape: %2 (%3). The export fails on it.").arg(name, skippedNodeWords("value-at-time"), error);
}

/// The same, where the value is also the one the editor's reads place the node by (the gap of the place said with it,
/// CTransformGapMessages::valueAtTime): one error for both
QString noShapeNorPlaceAtTimeText(const QString &name, const QString &error)
{
	return QString("Node '%1' gives no shape, and the view does not place it: a value it is made of and placed by is not read at the time the "
	               "file was saved at (%2). The export fails on it.")
	    .arg(name, error);
}

/// The object a node shows, through the modifier wrappers, without resolving an XRef
CSceneClass *shownObject(INode &node)
{
	CSceneClass *object = SCENELIB::objectRefOf(node);
	std::set<CSceneClass *> seen;
	while (object && seen.insert(object).second)
	{
		PIPELINE::MAX::BUILTIN::CDerivedObject *d = dynamic_cast<PIPELINE::MAX::BUILTIN::CDerivedObject *>(object);
		if (!d)
			break;
		object = d->baseObject();
	}
	return object;
}

/// What the PACS primitive export does with the PACS primitives of a scene, asked of the functions that export itself
/// calls (MAXSCENE::pacsPrimitiveNodes, MAXSCENE::pacsPrimitive): the nodes it takes, those of them it cannot read, each
/// with what it could not read and why, and the first of those in its order: the one it stops on, after which it writes
/// no primitive of the file.
struct SPacsExport
{
	struct SUnread
	{
		MAXSCENE::SPacsPrimitive::TStop Stop = MAXSCENE::SPacsPrimitive::StopNone;
		std::string Why;
	};
	std::set<const INode *> Taken;
	std::map<const INode *, SUnread> Unread;
	INode *StopsOn = nullptr;
};

SPacsExport pacsExportOf(PIPELINE::MAX::CSceneClassContainer *container, MAXSCENE::ITransformGapSink *gaps)
{
	SPacsExport pacs;
	std::vector<INode *> nodes;
	MAXSCENE::pacsPrimitiveNodes(container, nodes);
	SCENELIB::SNodeTMCache tmCache;
	tmCache.Sink = gaps;
	for (INode *node : nodes)
	{
		pacs.Taken.insert(node);
		MAXSCENE::SPacsPrimitive primitive;
		std::string why;
		try
		{
			if (MAXSCENE::pacsPrimitive(*node, tmCache, primitive, why))
				continue;
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			// (the export fails on it, and writes nothing of the file: as a primitive it stops on; said without the node,
			// which the words of the node are about)
			PIPELINE::MAX::BUILTIN::EValueAtTime own = e;
			own.Node.clear();
			why = own.text();
		}
		SPacsExport::SUnread &unread = pacs.Unread[node];
		unread.Stop = primitive.Stop;
		unread.Why = why;
		if (!pacs.StopsOn)
			pacs.StopsOn = node;
	}
	return pacs;
}

/// Why the view draws nothing for a node that shows a PACS primitive, in words for the user: the PACS primitive export
/// takes a node whose own object is the primitive (not one under a modifier) and stops on a primitive it cannot read
/// (its parameters, its placement), and the view draws what that export writes of a node
/// (CMaxBackend::readPacsPrimitives). Empty when the primitive is drawn. words receives what the node is to the export:
/// of a primitive the export can read also that it is not written while the export stops on another of the file.
QString pacsProblemOf(INode &node, const SPacsExport &pacs, QString &words)
{
	if (!pacs.Taken.count(&node))
	{
		words = "a PACS primitive under a modifier, which the export does not write";
		return QString("The PACS primitive of this node is under a modifier. The PACS primitive export takes a node whose object is the primitive itself, "
		               "so it writes nothing for this node, and the view draws nothing for it. Remove the modifiers of the node in 3ds Max.");
	}
	const std::map<const INode *, SPacsExport::SUnread>::const_iterator unread = pacs.Unread.find(&node);
	if (unread != pacs.Unread.end())
	{
		// (the export stops on the first primitive of the file it cannot read: it writes none of them)
		const QString stops("It stops on such a primitive and writes no PACS primitive of this file, the others included, and the view draws nothing "
		                    "for this one.");
		const QString why = fromUtf8(unread->second.Why);
		switch (unread->second.Stop)
		{
		case MAXSCENE::SPacsPrimitive::StopParameters:
			words = "a PACS primitive whose parameters the export cannot read";
			return QString("The PACS primitive export cannot read the parameters of this primitive: %1. %2 In 3ds Max, give each parameter of the "
			               "primitive a plain value (remove what animates it), or make the primitive again.")
			    .arg(why, stops);
		case MAXSCENE::SPacsPrimitive::StopPlacement:
			words = "a PACS primitive the export cannot place";
			return QString("The PACS primitive export cannot place this primitive: %1. %2 Make the primitive again in 3ds Max.").arg(why, stops);
		default:
			words = "a PACS primitive the export cannot read";
			return QString("The PACS primitive export cannot read this primitive: %1. %2 Make the primitive again in 3ds Max.").arg(why, stops);
		}
	}
	words = pacs.StopsOn ? QString("a PACS primitive, which the export does not write while it stops on '%1'").arg(fromUtf8(SCENELIB::nodeName(*pacs.StopsOn)))
	                     : QString("a PACS primitive");
	return QString();
}

/// Whether MAXSCENE::getNodeTM evaluates the place of a node: every transform controller from the node up to the root of
/// the scene is a Position/Rotation/Scale or a Look At controller, and so is every one from the target of each Look At node on
/// the way up to the root (the node turns toward the place of its target). False with the name of the node whose controller is
/// another (a part of a biped, whose place is the skeleton walk's to read)
bool nodePlaceRead(INode &node, std::string &at)
{
	std::set<INode *> seen;
	std::vector<INode *> chains(1, &node);
	while (!chains.empty())
	{
		INode *n = chains.back();
		chains.pop_back();
		for (; n && seen.insert(n).second;)
		{
			PIPELINE::MAX::BUILTIN::CNodeImpl *impl = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(n);
			if (!impl)
				break;
			PIPELINE::MAX::BUILTIN::CReferenceMaker *tm = dynamic_cast<PIPELINE::MAX::BUILTIN::CReferenceMaker *>(impl->getReference(0));
			PIPELINE::MAX::BUILTIN::CControlLookAt *lookAt = dynamic_cast<PIPELINE::MAX::BUILTIN::CControlLookAt *>(tm);
			if (!dynamic_cast<PIPELINE::MAX::BUILTIN::CControlPRS *>(tm) && !lookAt)
			{
				at = SCENELIB::nodeName(*n);
				return false;
			}
			if (lookAt)
				chains.push_back(dynamic_cast<INode *>(lookAt->targetNode()));
			n = impl->parent();
		}
	}
	return true;
}

/// Why the view draws no marker for a node whose place the editor does not read, in words for the user
QString markerUnplaced(const std::string &at)
{
	return QString("The view draws nothing for this node: its place follows '%1', whose transform the editor does not read (a part of a biped, or a "
	               "controller that is no Position/Rotation/Scale). Its properties are edited as those of any node.")
	    .arg(fromUtf8(at));
}

TSceneNodeKind kindOf(const CSceneClass *object, bool xref)
{
	if (xref)
		return SceneNodeXRef;
	if (!object)
		return SceneNodeOther;
	const NLMISC::CClassId id = object->classDesc()->classId();
	switch (object->classDesc()->superClassId())
	{
	case SCENELIB::SCLASS_GEOMOBJECT:
		if (id == s_BipedObjectClass)
			return SceneNodeBone;
		if (id == SCENELIB::CLASSID_RPO)
			return SceneNodePatch;
		if (id.a() == CLASSID_PARTA_NEL_PS)
			return SceneNodeParticles;
		if (id.a() == CLASSID_PARTA_NEL_FLARE || id == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || id == PMAX_EXPORT_IDS::CLASSID_PACS_CYL)
			return SceneNodeNelObject;
		if (id == SCENELIB::CLASSID_TARGET)
			return SceneNodeTarget;
		return SceneNodeMesh;
	case SCENELIB::SCLASS_SHAPE: return SceneNodeShape;
	case SCENELIB::SCLASS_LIGHT: return SceneNodeLight;
	case SCENELIB::SCLASS_CAMERA: return SceneNodeCamera;
	case SCENELIB::SCLASS_HELPER: return SceneNodeHelper;
	default: return SceneNodeOther;
	}
}

const char *kindWords(TSceneNodeKind kind)
{
	switch (kind)
	{
	case SceneNodeMesh: return "a mesh";
	case SceneNodePatch: return "a patch";
	case SceneNodeShape: return "a shape";
	case SceneNodeLight: return "a light";
	case SceneNodeCamera: return "a camera";
	case SceneNodeHelper: return "a helper";
	case SceneNodeBone: return "a bone";
	case SceneNodeParticles: return "a particle system";
	case SceneNodeTarget: return "a target";
	case SceneNodeXRef: return "an XRef";
	case SceneNodeNelObject: return "a NeL object";
	default: return "a node of another kind";
	}
}

} // namespace

namespace {

/// A line of the zone export's messages ("ERROR: ...", "WARNING: ...") as a load message.
/// What the evaluation of the patches substitutes (patch_eval.h), said with the load for an artist, once per node and kind:
/// the zone tool writes it to its standard error, which nobody reads in the window
class CZoneEvalMessages : public IPatchEvalMessages
{
public:
	std::vector<SProblem> Problems;

	void transformNotRead(const std::string &node, const std::string &what) override
	{
		add("tm\t" + node + "\t" + what, node,
		    QString("The patch '%1' is placed without part of its transform: %2. The export, and the view, place it so. Give it a "
		            "Position/Rotation/Scale controller of key controllers, Position XYZ, Euler XYZ or Scale XYZ.")
		        .arg(fromUtf8(node), fromUtf8(what)));
	}

	void passedModifier(const std::string &node, const std::string &classId) override
	{
		add("modifier\t" + node + "\t" + classId, node, QString("A modifier %1 on the patch '%2' is not a NeL patch modifier: the export, and the view, leave it out, so the "
		                                                        "zone is the patch without it. Collapse it into the patch, or remove it, in 3ds Max.")
		                                                    .arg(fromUtf8(classId), fromUtf8(node)));
	}

private:
	void add(const std::string &key, const std::string &node, const QString &text)
	{
		if (m_Said.insert(key).second)
		{
			Problems.push_back(SProblem(SeverityWarning, ProblemLoad, text));
			Problems.back().Node = fromUtf8(node);
		}
	}

	std::set<std::string> m_Said;
};

/// The sink of the patch evaluation for the time of a reading of the zones: one reading at a time, as the sink is one for
/// the program and the loads run in threads of their own
class CZoneEvalScope
{
public:
	explicit CZoneEvalScope(IPatchEvalMessages *sink)
	    : m_Lock(mutex())
	    , m_Before(patchEvalMessages())
	{
		patchEvalMessages() = sink;
	}
	~CZoneEvalScope() { patchEvalMessages() = m_Before; }

private:
	static std::mutex &mutex()
	{
		static std::mutex s_Mutex;
		return s_Mutex;
	}
	std::lock_guard<std::mutex> m_Lock;
	IPatchEvalMessages *m_Before;
};

/// Whether a line of the zone export says that the name of a patch gives no zone number, with the name
bool patchWithoutZoneNumber(const QString &line, QString &patch)
{
	const QRegularExpressionMatch m = QRegularExpression("cannot derive zone id from node name '(.*)'").match(line);
	if (!m.hasMatch())
		return false;
	patch = m.captured(1);
	return true;
}

SProblem zoneExportMessage(const std::string &line)
{
	QString text = fromUtf8(line);
	QString unnumbered;
	TSeverity severity = SeverityInfo;
	if (text.startsWith("ERROR: "))
	{
		severity = SeverityWarning;
		text = text.mid(7);
	}
	else if (text.startsWith("WARNING: "))
	{
		text = text.mid(9);
	}
	// the export's own words, said for an artist where they are known
	QRegularExpressionMatch m;
	if ((m = QRegularExpression(R"(multiple NelPatchMesh \((\d+)\))").match(text)).hasMatch())
		text = QString("The scene has %1 patches that are not frozen; the export takes one. Freeze the neighbour bricks").arg(m.captured(1));
	else if (text.contains("tile bank required (symmetry/rotate)"))
		text = QString("A patch is mirrored or rotated, which needs the tile bank of its ecosystem; none was found");
	else if (text.contains("CPatchInfo::transform failed"))
		text = QString("A patch cannot be mirrored or rotated with the tile bank");
	else if (text.contains("zone template build failed"))
		text = QString("The outline of the patch does not fit the 160 m cells of a brick");
	else if (patchWithoutZoneNumber(text, unnumbered))
		text = QString("The name of the patch '%1' gives no zone number (a zone is named like 193_EE)").arg(unnumbered);
	else if (text.contains(TOOLCONTRACTS::ZoneNothing.Text))
		text = QString("No patch of the scene is exported as a zone");
	else if (text.contains(TOOLCONTRACTS::LigoZoneNothingText))
		text = QString("Every patch of the scene is frozen: no zone is exported");
	else if ((m = QRegularExpression("node '(.*)' is not at a transition scheme position").match(text)).hasMatch())
		text = QString("The patch '%1' is not on a cell of the transition scheme").arg(m.captured(1));
	else
		text = QString("The export of the zones says: %1").arg(text);
	return SProblem(severity, ProblemLoad, text + ".");
}

/// The height of the plane the cells of a brick are drawn at: the middle of the heights of its patches.
float patchesMiddleHeight(const std::vector<NL3D::CPatchInfo> &patches)
{
	float low = 0.f, high = 0.f;
	bool any = false;
	for (const NL3D::CPatchInfo &patch : patches)
	{
		for (uint v = 0; v < 4; ++v)
		{
			const float z = patch.Patch.Vertices[v].z;
			low = any ? std::min(low, z) : z;
			high = any ? std::max(high, z) : z;
			any = true;
		}
	}
	return 0.5f * (low + high);
}

} // namespace

/// The zone export of a scene of the file as the zone process of the file runs it: the ligo export for a file named
/// after a brick (MAXZONE::ligoProtocol), else the direct zone process, which takes the number of its zone from the name
/// of the patch it writes; with the patch nodes it meets and what it says
struct CMaxBackend::SZoneRun
{
	/// The name of the file without its extension, which the ligo export names its bricks after
	std::string Base;
	MAXZONE::TLigoProtocol Protocol = MAXZONE::LigoNone;
	/// The tile bank the symmetry and the rotation of a brick need; empty when it is not found
	QString Bank;
	std::vector<MAXZONE::SPatchNode> PatchNodes;
	std::vector<MAXZONE::SExportedZone> Exported;
	MAXZONE::TZoneMessages Messages;
	/// The exit code of the tool
	int Rc = 0;
};

void CMaxBackend::runZoneExport(PIPELINE::MAX::CScene &scene, SZoneRun &run) const
{
	run = SZoneRun();
	run.Base = NLMISC::CFile::getFilenameWithoutExtension(toUtf8(m_Context.Path));
	run.Protocol = MAXZONE::ligoProtocol(run.Base);
	MAXZONE::collectPatchNodes(scene, run.PatchNodes);
	if (run.PatchNodes.empty())
		return;
	run.Bank = findZoneBank(m_Context.Graphics, m_Context.Path).Path;
	try
	{
		if (run.Protocol != MAXZONE::LigoNone)
		{
			NLLIGO::CLigoConfig config;
			config.CellSize = 160.f;
			config.Snap = 1.f;
			run.Rc = MAXZONE::buildLigoZones(run.Base, scene, config, toUtf8(run.Bank), run.Exported, run.Messages);
		}
		else
		{
			MAXZONE::SExportedZone zone;
			run.Rc = MAXZONE::buildDirectZone(scene, toUtf8(run.Bank), -1, zone, run.Messages);
			if (run.Rc == 0)
				run.Exported.push_back(zone);
		}
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		// a value the file does not give at its time: the zone process fails with this line, and writes no zone
		run.Rc = 1;
		run.Exported.clear();
		run.Messages.push_back(std::string("ERROR: ") + e.what() + "; nothing more of the file is written");
	}
}

void CMaxBackend::describeZones(const SZoneRun &run, std::vector<SDocZone> &zones, std::vector<SDocLigoCell> &ligoCells,
    std::map<const INode *, SZoneExport> &exports, std::vector<SProblem> &messages) const
{
	const std::string &base = run.Base;
	const MAXZONE::TLigoProtocol protocol = run.Protocol;
	const std::vector<MAXZONE::SExportedZone> &exported = run.Exported;
	const int rc = run.Rc;
	// the cells of the transition scheme, and the bricks of the run that stand on them
	std::vector<MAXZONE::STransitionCell> scheme;
	std::vector<bool> brickWritten(9, false);
	float schemeHeight = 0.f;
	uint schemeBricks = 0;
	if (protocol == MAXZONE::LigoTransition)
		MAXZONE::ligoTransitionCells(scheme);
	// the patches the direct zone process left out for their names, as it says them
	std::set<QString> unnumbered;
	for (const std::string &line : run.Messages)
	{
		QString patch;
		if (patchWithoutZoneNumber(fromUtf8(line), patch))
			unnumbered.insert(patch);
	}
	for (const MAXZONE::SPatchNode &patch : run.PatchNodes)
	{
		const MAXZONE::SExportedZone *zone = nullptr;
		for (const MAXZONE::SExportedZone &z : exported)
			if (z.Node == patch.Node)
				zone = &z;
		SDocZone doc;
		doc.Name = fromUtf8(ucstring(patch.Node->userName()).toUtf8());
		SZoneExport what;
		if (zone && !zone->Transformed)
		{
			doc.Patches = zone->Patches;
			doc.ZoneId = zone->ZoneId;
			doc.Exported = true;
		}
		else
		{
			// the patches as authored, where the node is (the export of a brick it mirrors or rotates has its patches and their
			// tiles turned, and a brick of the transition scheme lies elsewhere)
			std::string error;
			if (!MAXZONE::buildAuthoredPatches(patch.Node, 0, doc.Patches, error))
			{
				messages.push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("The patch '%1' gives no zone to show: %2.").arg(doc.Name, fromUtf8(error))));
				messages.back().Node = doc.Name;
				doc.Patches.clear();
			}
		}
		if (zone)
		{
			what.Exports = true;
			if (protocol == MAXZONE::LigoNone)
			{
				doc.Name = fromUtf8(base);
				what.Text = QString("the zone the export writes (zone number %1, from the patch's name)").arg(zone->ZoneId);
				what.Label = QString("a zone (number %1)").arg(zone->ZoneId);
			}
			else
			{
				doc.Name = fromUtf8(zone->Name);
				what.Text = QString("the zone brick '%1' the export writes (zones/%1.zone, zoneligos/%1.ligozone)").arg(doc.Name);
				what.Label = QString("the zone brick '%1'").arg(doc.Name);
			}
			if (zone->Transformed)
			{
				what.Text += protocol == MAXZONE::LigoTransition ? QString(", which the export mirrors, rotates and moves onto the transition scheme; shown as authored")
				                                                 : QString(", which the export mirrors or rotates as its zone properties say; shown as authored");
				what.Label += ", turned by the export";
			}
		}
		else if (patch.Frozen && protocol != MAXZONE::LigoNone)
		{
			what.Text = QString("a frozen neighbour brick: the export does not write it; shown dimmed");
			what.Label = "a frozen neighbour brick, not exported";
		}
		else if (rc != 0 && protocol != MAXZONE::LigoNone)
		{
			// the symmetry and the rotation of a brick need the tile bank, which the build gives
			const bool turned = APPDATA::getScriptAppDataInt(patch.Node, NEL3D_APPDATA_ZONE_SYMMETRY, 0) != 0
			    || APPDATA::getScriptAppDataInt(patch.Node, NEL3D_APPDATA_ZONE_ROTATE, 0) != 0;
			if (turned && run.Bank.isEmpty())
				what.Text = QString("no zone shown as exported: mirroring or rotating it needs the tile bank, which was not found; shown dimmed");
			else if (protocol == MAXZONE::LigoTransition)
				what.Text = QString("no zone: the export makes no brick of it (see the load messages); shown dimmed");
			else
				what.Text = QString("no zone: the export fails on this brick (see the load messages); shown dimmed");
			what.Label = turned && run.Bank.isEmpty() ? QString("no zone: its tile bank is not found")
			    : protocol == MAXZONE::LigoTransition ? QString("no zone: the export makes no brick of it")
			                                          : QString("no zone: the export fails on this brick");
		}
		else if (protocol == MAXZONE::LigoNone && unnumbered.count(fromUtf8(ucstring(patch.Node->userName()).toUtf8())))
		{
			// (the direct zone process leaves it out, as it says, and goes on to the next patch)
			what.Text = QString("no zone: the name of the patch gives no zone number (a zone is named like 193_EE), so the export leaves it out; shown dimmed");
			what.Label = "no zone: its name gives no zone number";
		}
		else if (protocol == MAXZONE::LigoNone && !exported.empty())
		{
			what.Text = QString("no zone: the export writes the first patch of the scene only ('%1'); shown dimmed")
			                .arg(fromUtf8(ucstring(exported.front().Node->userName()).toUtf8()));
			what.Label = "no zone: only the first patch is exported";
		}
		else
		{
			what.Text = protocol == MAXZONE::LigoTransition ? QString("no zone: another patch takes its place on the transition scheme; shown dimmed")
			                                                : QString("no zone: the export takes no zone of it (see the load messages); shown dimmed");
			what.Label = protocol == MAXZONE::LigoTransition ? QString("no zone: another patch takes its place") : QString("no zone of it is exported");
		}
		// what NeL's landscape would stop the editor on is never given to the view
		QString broken;
		if (!doc.Patches.empty() && !checkZonePatches(doc.Patches, doc.ZoneId, broken))
		{
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("The patch '%1' cannot be shown: %2. Repair it in 3ds Max.").arg(fromUtf8(ucstring(patch.Node->userName()).toUtf8()), broken)));
			messages.back().Node = fromUtf8(ucstring(patch.Node->userName()).toUtf8());
			doc.Patches.clear();
		}
		if (doc.Patches.empty())
		{
			what.Text += QString(", not shown");
			what.Label += ", not shown";
		}
		what.Zone = zones.size();
		// the cells the view draws of a brick of the ligo export: the cells of its mask, the cell it stands on of the transition scheme
		// with its number. The mask is in the cells of the scene where the patch is shown, also for a brick its zone properties mirror
		// or rotate: the export takes the mask from the vertices of the patch where the node places them (or from the box of the zone
		// it builds, whose vertices the mirror and the rotation, which turn the patches and their tiles, do not move)
		if (zone && zone->Ligo && !doc.Patches.empty())
		{
			const float height = patchesMiddleHeight(doc.Patches);
			SDocLigoCell cell;
			cell.Zone = (sint32)zones.size();
			cell.Z = height;
			if (protocol == MAXZONE::LigoTransition)
			{
				if (zone->Brick >= 0 && zone->Brick < (int)scheme.size())
				{
					cell.X = scheme[zone->Brick].X;
					cell.Y = scheme[zone->Brick].Y;
					cell.Number = zone->Brick;
					ligoCells.push_back(cell);
					brickWritten[zone->Brick] = true;
					schemeHeight += height;
					++schemeBricks;
					what.LigoCells = true;
				}
			}
			else
			{
				for (uint y = 0; y < zone->MaskHeight; ++y)
				{
					for (uint x = 0; x < zone->MaskWidth; ++x)
					{
						if (!zone->Mask[x + y * zone->MaskWidth])
							continue;
						cell.X = (sint32)x;
						cell.Y = (sint32)y;
						ligoCells.push_back(cell);
						what.LigoCells = true;
					}
				}
			}
		}
		zones.push_back(doc);
		exports[patch.Node] = what;
	}
	// a cell of the transition scheme the export writes no brick of: no patch stands on it (or its brick does not build, which the
	// load messages say)
	if (protocol == MAXZONE::LigoTransition && !zones.empty())
	{
		for (size_t b = 0; b < scheme.size(); ++b)
		{
			if (brickWritten[b])
				continue;
			SDocLigoCell cell;
			cell.X = scheme[b].X;
			cell.Y = scheme[b].Y;
			cell.Number = (sint32)b;
			cell.Z = schemeBricks != 0 ? schemeHeight / (float)schemeBricks : 0.f;
			ligoCells.push_back(cell);
		}
	}
}

void CMaxBackend::readZones(SLoadResult &result)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	m_ZoneExports.clear();
	// the export as the zone processes run it, and what the evaluation of the patches substitutes, said with the load
	CZoneEvalMessages evalMessages;
	{
		CZoneEvalScope evalScope(&evalMessages);
		SZoneRun run;
		runZoneExport(*m_Scene.Scene, run);
		if (run.PatchNodes.empty())
			return;
		for (const std::string &line : run.Messages)
			result.Messages.push_back(zoneExportMessage(line));
		describeZones(run, result.Zones, result.LigoCells, m_ZoneExports, result.Messages);
	}
	result.Messages.insert(result.Messages.end(), evalMessages.Problems.begin(), evalMessages.Problems.end());

	// the tile bank the view draws them with, made from its source
	const SZoneBankPlace bank = findZoneBank(m_Context.Graphics, m_Context.Path);
	QString problem = bank.Problem;
	if (!bank.Path.isEmpty())
	{
		std::shared_ptr<NL3D::CTileBank> loaded = std::make_shared<NL3D::CTileBank>();
		QStringList missing;
		if (!loadZoneBank(bank, *loaded, missing, problem))
		{
			loaded.reset();
		}
		else
		{
			result.ZoneBank = loaded;
			result.ZoneBankFile = bank.Path;
			if (!missing.isEmpty())
				result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("%1 tile textures of the '%2' tile bank are missing from landscape/_texture_tiles (first: '%3'); those tiles show the "
				            "missing-texture pattern.")
				        .arg(missing.size())
				        .arg(bank.Ecosystem, missing.front())));
			bool vegetation = false;
			for (sint t = 0; t < loaded->getTileSetCount() && !vegetation; ++t)
				vegetation = !loaded->getTileSet(t)->getTileVegetableDescFileName().empty();
			if (vegetation)
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The micro-vegetation of the tiles is not shown.")));
		}
	}
	if (!result.ZoneBank)
	{
		result.ZoneBankProblem = QString("The zones are shown in a check pattern, without their tiles: %1").arg(problem);
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, result.ZoneBankProblem));
	}

	// the shadow casters of the zone lighter: the instances of the groups placed on the zone whose node casts
	// shadows and is not flagged to cast none on the exterior (zone_lighter, ig exporter's DontCastShadow*)
	const uint32 castShadowFlag = 0x00000200; // the node's cast shadows render flag (NODE_RENDERFLAG_CASTSHADOW)
	for (size_t i = 0; i < result.Shapes.size() && i < m_ShapeNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(m_ShapeNodes[i]);
		// an instance of a group is a shape the export writes
		if (!n || !result.Shapes[i].Shape || result.Shapes[i].Role != ShapeExported || result.Shapes[i].Skinned
		    || APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_IGNAME, "").empty())
			continue;
		uint32 flags = 0;
		if (!n->renderFlags(flags))
			flags = castShadowFlag;
		if (!(flags & castShadowFlag) || APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_LIGHT_DONT_CAST_SHADOW_EXTERIOR, 0) != 0)
			continue;
		NLMISC::CMemStream stream;
		NL3D::CShapeStream shape(result.Shapes[i].Shape);
		stream.serial(shape);
		SDocZoneCaster caster;
		caster.Name = result.Shapes[i].Name;
		caster.Matrix = result.Shapes[i].WorldMatrix;
		caster.Shape = std::make_shared<const std::vector<uint8>>(stream.buffer(), stream.buffer() + stream.length());
		// the zone lighter cuts the shadow of an alpha-tested material with its first texture
		if (const NL3D::CMeshBase *mesh = dynamic_cast<const NL3D::CMeshBase *>((const NL3D::IShape *)result.Shapes[i].Shape))
		{
			for (uint m = 0; m < mesh->getNbMaterial(); ++m)
			{
				const NL3D::CMaterial &material = mesh->getMaterial(m);
				const NL3D::ITexture *texture = material.getAlphaTest() ? material.getTexture(0) : nullptr;
				if (const NL3D::CTextureFile *file = dynamic_cast<const NL3D::CTextureFile *>(texture))
					caster.AlphaTextures.push_back(file->getFileName());
				else if (const NL3D::CTextureMultiFile *multi = dynamic_cast<const NL3D::CTextureMultiFile *>(texture))
					for (uint f = 0; f < multi->getNumFileName(); ++f)
						if (!multi->getFileName(f).empty())
							caster.AlphaTextures.push_back(multi->getFileName(f));
			}
		}
		result.ZoneCasters.push_back(caster);
	}
}

namespace {

/// Whether a build reads the LOD list of a node (lodListReadForShape): the shape process builds a shape from the LOD
/// list of its own node alone, so the list of a node that gives no shape, a LOD itself or a node its own switches keep
/// out of the shapes, is read for no shape
bool lodListRead(INode &node, const MAXSHAPE::SSceneNodes &nodes)
{
	const NODEPROPS::CMaxNodeProps props(dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(&node));
	return lodListReadForShape(props, nodes.LodSlaveNames.count(NLMISC::toLowerAscii(SCENELIB::nodeName(node))) != 0);
}

/// Why no build reads the LOD list of a node, for a sentence, after the name of the node (lodListUnreadWords)
QString lodListUnread(INode &node, const MAXSHAPE::SSceneNodes &nodes)
{
	const NODEPROPS::CMaxNodeProps props(dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(&node));
	return lodListUnreadWords(props, nodes.LodSlaveNames.count(NLMISC::toLowerAscii(SCENELIB::nodeName(node))) != 0);
}

/// The LOD nodes of a scene by the names the LOD lists of its nodes give: of each the node that lists it with its place
/// in that list (from 1), and every node that lists it. The node of a LOD is the first that lists it and whose list a
/// build reads (lodListRead); where none does, the first that lists it
void lodRelations(const MAXSHAPE::SSceneNodes &nodes, std::map<const INode *, std::pair<const INode *, uint>> &lodOf,
    std::map<const INode *, std::vector<const INode *>> &lodListers)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	// the LODs that a node whose list is read lists
	std::set<const INode *> read;
	for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(nodes.AllNodes[i]);
		const bool listRead = lodListRead(*nodes.AllNodes[i], nodes);
		const uint count = (uint)APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
		for (uint l = 0; l < count && l < 10; ++l)
		{
			const std::string name = APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, "");
			std::map<std::string, INode *>::const_iterator slave = name.empty() ? nodes.NodesByName.end() : nodes.NodesByName.find(NLMISC::toLowerAscii(name));
			if (slave == nodes.NodesByName.end())
				continue;
			if (!lodOf.count(slave->second) || (listRead && !read.count(slave->second)))
				lodOf[slave->second] = std::make_pair(nodes.AllNodes[i], l + 1);
			if (listRead)
				read.insert(slave->second);
			// (more than one node may list it: its slot is in the shape of each)
			lodListers[slave->second].push_back(nodes.AllNodes[i]);
		}
	}
}

/// The geometry the load builds a shape of when it builds every geometry node: what the shape process writes, and
/// of the rest what the view shows (leftOutOfTheView)
bool builtForTheView(INode &node, const MAXSHAPE::SSceneNodes &nodes)
{
	return MAXSHAPE::shapeProcessExportsNode(node, nodes) || !leftOutOfTheView(node, nodes);
}

} // namespace

void CMaxBackend::recordBuilds(const MAXSHAPE::SSceneShapes &shapes)
{
	std::map<const INode *, size_t> placeOf;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
		placeOf[m_SceneNodeObjects[i]] = i;
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
	{
		std::map<const INode *, size_t>::const_iterator place = placeOf.find(shapes.Skipped[i].Node);
		if (place == placeOf.end())
			continue;
		SNodeBuild b;
		b.Skipped = true;
		b.SkipReason = shapes.Skipped[i].Reason;
		b.LeftOut = evalWarningWords(m_Scene, shapes.Skipped[i].EvalWarnings);
		if (b.SkipReason == "mesh-eval" && shapes.Skipped[i].Node)
			b.Compound = compoundWords(*shapes.Skipped[i].Node, m_Context.Graphics);
		m_NodeBuilds[place->second] = b;
	}
	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		std::map<const INode *, size_t>::const_iterator place = placeOf.find(shapes.Shapes[i].Node);
		if (place == placeOf.end())
			continue;
		SNodeBuild b;
		b.Built = true;
		b.ViewOnly = !shapes.Shapes[i].ExportedByShapeProcess;
		b.NoVertex = hasNoVertex(shapes.Shapes[i].Shape);
		b.LeftOut = evalWarningWords(m_Scene, shapes.Shapes[i].EvalWarnings);
		// the nodes of the slots of a multi-LOD shape: each is a level, with a numbered mark in the view; a level the shape holds as a
		// coarse mesh says so on the Export line of its node
		NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)shapes.Shapes[i].Shape);
		b.MultiLod = multi != nullptr;
		if (shapes.Shapes[i].LodSlots.size() >= 2)
		{
			for (size_t k = 0; k < shapes.Shapes[i].LodSlots.size(); ++k)
			{
				std::map<const INode *, size_t>::const_iterator slot = placeOf.find(shapes.Shapes[i].LodSlots[k]);
				if (slot == placeOf.end())
					continue;
				b.LodSlotNodes.push_back((uint32)slot->second);
				bool coarse = false;
				if (multi && k < multi->getNumSlotMesh())
					multi->getSlotMesh((uint)k, coarse);
				if (coarse)
					b.LodCoarseNodes.push_back((uint32)slot->second);
			}
		}
		// the LOD nodes whose slot is in a shape the export writes: they give that shape their own materials
		if (shapes.Shapes[i].ExportedByShapeProcess)
		{
			for (size_t k = 0; k < shapes.Shapes[i].Materials.size(); ++k)
			{
				std::map<const INode *, size_t>::const_iterator lod = placeOf.find(shapes.Shapes[i].Materials[k].LodNode);
				if (shapes.Shapes[i].Materials[k].LodNode && lod != placeOf.end())
					b.LodNodes.push_back((uint32)lod->second);
			}
		}
		m_NodeBuilds[place->second] = b;
	}
}

std::vector<SDocLodLevel> CMaxBackend::lodLevelsOf(const MAXSHAPE::SBuiltShape &built) const
{
	std::vector<SDocLodLevel> levels;
	NL3D::CMeshMultiLod *multi = dynamic_cast<NL3D::CMeshMultiLod *>((NL3D::IShape *)built.Shape);
	if (!multi)
		return levels;
	// (the nodes in the order of the scene nodes of the document, which the load reads after its shapes)
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(m_Scene.Scene->container(), nodes);
	std::map<const INode *, TSceneNodeId> idOf;
	for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
		idOf[nodes.AllNodes[i]] = (TSceneNodeId)i + 1;
	for (size_t s = 0; s < built.LodSlots.size() && s < multi->getNumSlotMesh(); ++s)
	{
		SDocLodLevel level;
		std::map<const INode *, TSceneNodeId>::const_iterator id = idOf.find(built.LodSlots[s]);
		level.Node = id != idOf.end() ? (quint32)id->second : 0u;
		// (the distance the slot reaches is the one of the node of the slot, as the build takes it)
		level.DistMax = APPDATA::getScriptAppDataFloat(built.LodSlots[s], NEL3D_APPDATA_LOD_DIST_MAX, 1000.f);
		bool coarse = false;
		multi->getSlotMesh((uint)s, coarse);
		level.Coarse = coarse;
		levels.push_back(level);
	}
	return levels;
}

bool CMaxBackend::buildsShape(INode &node, const MAXSHAPE::SSceneNodes &nodes) const
{
	return m_Context.Options.AllGeometryNodes ? builtForTheView(node, nodes) : MAXSHAPE::shapeProcessExportsNode(node, nodes);
}

void CMaxBackend::describeSceneNodes(std::vector<SSceneNode> &out)
{
	std::vector<NLSCENEPROPS::SNodeNameReference> all;
	nodeNameReferences(all);
	describeSceneNodes(out, all);
}

void CMaxBackend::describeSceneNodes(std::vector<SSceneNode> &out, const std::vector<NLSCENEPROPS::SNodeNameReference> &all)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	out.clear();
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(container, nodes);
	std::map<const INode *, TSceneNodeId> idOf;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
		idOf[m_SceneNodeObjects[i]] = (TSceneNodeId)i + 1;
	// the shapes of the document each node was built into, while the build gives it one of its own: the emptied shape of
	// a node that became the LOD of another is none of its shapes (the shape of that node draws it)
	std::map<const INode *, std::vector<int>> shapesOf;
	for (size_t s = 0; s < m_ShapeNodes.size(); ++s)
		if (m_ShapeNodes[s] && buildsShape(*m_ShapeNodes[s], nodes))
			shapesOf[m_ShapeNodes[s]].push_back((int)s);
	// the LOD nodes whose slot is in a shape the export writes: they give that shape their own materials
	std::set<const INode *> lodNodesInShapes;
	for (size_t i = 0; i < m_NodeBuilds.size(); ++i)
		for (size_t k = 0; k < m_NodeBuilds[i].LodNodes.size(); ++k)
			if (m_NodeBuilds[i].LodNodes[k] < m_SceneNodeObjects.size())
				lodNodesInShapes.insert(m_SceneNodeObjects[m_NodeBuilds[i].LodNodes[k]]);
	// the LOD slaves, by the names their parents give them
	std::map<const INode *, std::pair<const INode *, uint>> lodOf;
	std::map<const INode *, std::vector<const INode *>> lodListers;
	lodRelations(nodes, lodOf, lodListers);
	// what the PACS primitive export does with the primitives of the file
	const SPacsExport pacs = pacsExportOf(container, &m_TransformGaps);
	// the bone of the skeleton the skeleton export writes, of each node that is one (readSkeleton)
	std::vector<sint32> boneOf(m_SceneNodeObjects.size(), -1);
	for (size_t b = 0; b < m_SkeletonBones.size(); ++b)
		if (m_SkeletonBones[b].Node != NoSceneNode && m_SkeletonBones[b].Node <= boneOf.size())
			boneOf[m_SkeletonBones[b].Node - 1] = (sint32)b;
	// the markers of the references by name: a bone with its bone scale reference, a pivot of radial normals; the node
	// that holds a name that names no node or several has the problem mark of its category
	std::vector<uint32> refMarkers(m_SceneNodeObjects.size(), 0), refProblems(m_SceneNodeObjects.size(), 0);
	{
		std::vector<NLSCENEPROPS::SNodeNameReference> refs;
		boneScaleAndPivotReferences(all, refs);
		for (const NLSCENEPROPS::SNodeNameReference &ref : refs)
		{
			const uint32 kind = ref.Prop == NLSCENEPROPS::BoneScaleNameExt ? (uint32)SceneHelperBoneScale : (uint32)SceneHelperPivot;
			if (ref.Named.size() != 1)
			{
				refMarkers[ref.Node] |= kind;
				refProblems[ref.Node] |= kind;
			}
			else
			{
				// (a bone at the bone, a pivot at the pivot)
				refMarkers[kind == SceneHelperBoneScale ? ref.Node : ref.Named[0]] |= kind;
			}
		}
	}
	// a LOD list with a name that names no node or several: the problem mark of LOD Nodes, at the end of the row of the multi-LOD
	// shape of its node, else (its node gives none) at its node
	const std::vector<uint32> unresolvedLods = unresolvedLodNames(all);

	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		SSceneNode s;
		s.Id = (TSceneNodeId)i + 1;
		if (!node)
		{
			// (a storage index of the load that is no node of the scene read again: mapNodes)
			out.push_back(s);
			continue;
		}
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(node);
		const SNodeBuild &build = m_NodeBuilds[i];
		std::map<const INode *, TSceneNodeId>::const_iterator parent = idOf.find(node->parent());
		s.Parent = parent != idOf.end() ? parent->second : NoSceneNode;
		s.Name = fromUtf8(SCENELIB::nodeName(*node));
		CSceneClass *object = shownObject(*node);
		s.Kind = kindOf(object, n && n->showsXRefObject());
		// a light of the file, as readFileLights takes them: also a light of another file the node shows
		if (n)
		{
			const CSceneClass *base = SCENELIB::baseObjectOf(*n, nullptr, nullptr);
			s.FileLight = base && base->classDesc()->classId().a() != s_UnresolvedXRef && base->classDesc()->superClassId() == s_LightSuperClass;
		}
		s.ClassName = classNameOf(m_Scene.Cd, object);
		s.Hidden = n && n->isHidden();
		CSceneClass *mtl = SCENELIB::materialOf(*node);
		std::map<CSceneClass *, TNodeId>::const_iterator m = mtl ? m_NodeOf.find(mtl) : m_NodeOf.end();
		s.Material = m != m_NodeOf.end() ? m->second : NoNode;
		std::map<const INode *, std::vector<int>>::const_iterator own = shapesOf.find(node);
		if (own != shapesOf.end())
			s.Shapes = own->second;

		// what the export makes of it, and in a few words where that is a sentence
		CExportWords what;
		const bool exports = MAXSHAPE::shapeProcessExportsNode(*node, nodes);
		// a node the shape process does not write, built for the view alone (a load of every geometry node), is none of
		// the shape process: what it is to the export is said by its flags below
		const bool shape = build.Built && !build.ViewOnly;
		const bool triedByExport = build.Skipped && exports;
		// what the evaluation of its mesh left out, of a node the export writes or tries (what the build for the view
		// alone left out of a node the export writes no shape of is none of the words of what the export makes of it)
		const QStringList leftOut = shape || triedByExport ? build.LeftOut : QStringList();
		if (shape)
		{
			// the class of the shape follows the material (a water material gives a water shape): the shape says it
			s.Export |= ExportShape;
			what << QString("a shape");
			if (build.NoVertex)
			{
				// an open spline gives no surface, unless a modifier the editor does not evaluate (an Extrude) gives one
				if (!leftOut.isEmpty())
					what.add("without a vertex: the view draws nothing of it", "without a vertex");
				else
					what.add(s.Kind == SceneNodeShape ? QString("without a vertex: an open spline gives no surface, the view draws nothing of it")
					                                  : QString("without a vertex: the mesh has no surface, the view draws nothing of it"),
					    "without a vertex");
			}
		}
		std::map<const INode *, std::pair<const INode *, uint>>::const_iterator lod = lodOf.find(node);
		if (lod != lodOf.end())
		{
			s.Export |= ExportLod;
			s.LodOf = idOf[lod->second.first];
			s.Lod = lod->second.second;
			// a node that only a list no build reads names (the list of a LOD: a chain of LOD lists, a ring, a node that
			// lists itself; the list of a node that its own switches keep out of the shapes) is a LOD by that name, without
			// a shape of its own, and in no shape
			INode *lister = (INode *)lod->second.first;
			const QString listerName = fromUtf8(SCENELIB::nodeName(*lister));
			QString lodWords, lodLabel;
			if (lodListRead(*lister, nodes))
				lodWords = lodLabel = QString("LOD %1 of '%2'").arg(s.Lod).arg(listerName);
			else if (lister == node)
			{
				lodWords = QString("named by its own LOD list, which no build reads: in no shape");
				lodLabel = "in no shape: named by its own LOD list";
			}
			else
			{
				lodWords = QString("named by the LOD list of '%1', which no build reads ('%1' %2): in no shape").arg(listerName, lodListUnread(*lister, nodes));
				lodLabel = QString("in no shape: the LOD list of '%1' is not read").arg(listerName);
			}
			const int lead = lodWords.size();
			// its slot has the materials of the node itself when the shape was built with it; they are other ones
			// than the lister's unless the two nodes have one material
			if (lodNodesInShapes.count(node))
				lodWords += SCENELIB::materialOf(*node) != SCENELIB::materialOf(*(INode *)lod->second.first) ? QString(", with its own materials")
				                                                                                             : QString(", with the same material");
			// a level its shape holds as a coarse mesh (the game draws it from the coarse texture of the build)
			bool coarse = false;
			for (size_t b = 0; b < m_NodeBuilds.size() && !coarse; ++b)
				coarse = std::find(m_NodeBuilds[b].LodCoarseNodes.begin(), m_NodeBuilds[b].LodCoarseNodes.end(), (uint32)i) != m_NodeBuilds[b].LodCoarseNodes.end();
			if (coarse)
				lodWords += QString(", a coarse mesh level");
			const std::vector<const INode *> &listers = lodListers[node];
			if (listers.size() > 1)
				lodWords += QString(" (%1 nodes list it)").arg(listers.size());
			what.add(lodWords, lodLabel + lodWords.mid(lead));
			// the shapes of every node that lists it: an edit of its material rebuilds each
			for (size_t p = 0; p < listers.size(); ++p)
			{
				std::map<const INode *, std::vector<int>>::const_iterator parentShapes = shapesOf.find(listers[p]);
				if (parentShapes == shapesOf.end())
					continue;
				for (size_t k = 0; k < parentShapes->second.size(); ++k)
					if (std::find(s.Shapes.begin(), s.Shapes.end(), parentShapes->second[k]) == s.Shapes.end())
						s.Shapes.push_back(parentShapes->second[k]);
			}
		}
		if (triedByExport)
		{
			s.Export |= ExportNoShape;
			// (a Boolean: the object by its name, "its Boolean object is not evaluated"; what the file stores of it and the remedy behind it)
			if (!build.Compound.isEmpty() && !leftOut.isEmpty())
				what.add(QString("no shape: %1").arg(build.Compound), QString("no shape: %1 is not evaluated").arg(wordList(leftOut)));
			else
				what.add(QString("no shape: %1").arg(skippedNodeWords(build.SkipReason)), QString("no shape: %1").arg(skipLabel(build.SkipReason)));
		}
		// what the evaluation of its mesh left out: the shape shown is not the one the modelling program gives
		if (!leftOut.isEmpty() && build.Built)
			what.add(QString("built without %1, which the editor does not evaluate (the export leaves it out too; 3ds Max does not)").arg(wordList(leftOut)),
			    QString("built without %1").arg(wordList(leftOut)));
		else if (!leftOut.isEmpty() && build.Compound.isEmpty())
			what << QString("the editor does not evaluate %1").arg(wordList(leftOut));
		s.ShapeProcess = shape || triedByExport || lodNodesInShapes.count(node) != 0;
		if (s.Kind == SceneNodeLight)
		{
			if (APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT, 1) == 1)
			{
				s.Export |= ExportLightmapLight;
				what << QString("a lightmap light of group %1").arg(APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_LM_LIGHT_GROUP, 0));
			}
			if (APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_REALTIME_LIGHT, 1) == 1)
			{
				s.Export |= ExportRealtimeLight;
				what << "a realtime light";
			}
			if (APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT, 0) == 1)
			{
				s.Export |= ExportSun;
				what << "the sun";
			}
		}
		else if (s.Kind != SceneNodeHelper && s.Kind != SceneNodeCamera && s.Kind != SceneNodeOther)
		{
			if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::DontExport))
			{
				s.Export |= ExportFlaggedOff;
				what << "flagged not to export";
			}
			if (NODEPROPS::nodePropBool(n, NLSCENEPROPS::Collision) || NODEPROPS::nodePropBool(n, NLSCENEPROPS::CollisionExterior))
			{
				s.Export |= ExportCollision;
				what << "a collision mesh";
			}
			if (const sint32 accelerator = NODEPROPS::nodePropInt(n, NLSCENEPROPS::AccelType))
			{
				s.Export |= ExportAccelerator;
				if (accelerator == 1 || accelerator == 2)
					what << (accelerator == 1 ? QString("a portal") : QString("a cluster"));
				else
					what.add("neither a portal nor a cluster by its Accelerator, which the instance group export takes for nothing",
					    "neither a portal nor a cluster by its Accelerator");
			}
			if (SCENELIB::startsWithBip(SCENELIB::nodeName(*node)) || SCENELIB::startsWithBip(SCENELIB::nodeName(*SCENELIB::rootOf(node))))
			{
				s.Export |= ExportSkeleton;
				if (boneOf[i] >= 0)
					what << "a part of a skeleton";
				else if (!m_SkeletonRoot && !m_SkeletonTimeError.isEmpty())
					what.add("a part of a skeleton, which the skeleton export fails on: a value of it is not read at the time the file "
					         "was saved at (see the load messages)",
					    "a part of a skeleton the export fails on");
				else if (!m_SkeletonRoot && m_SkeletonSeveral.isEmpty())
					what.add("a part of a skeleton by its name, but the file has no node named Bip01: the skeleton export writes nothing of it",
					    "no bone: the file has no node named Bip01");
				else if (!m_SkeletonRoot)
					what.add("a part of a skeleton by its name, but several nodes of the file are named Bip01: the skeleton export writes nothing of it",
					    "no bone: several nodes are named Bip01");
				else
					what.add("a part of a skeleton by its name, but not under Bip01: no bone of the skeleton the export writes", "no bone: it is not under Bip01");
			}
			if (s.Kind == SceneNodePatch)
			{
				std::map<size_t, SZoneExport>::const_iterator zone = m_ZoneExportOfPlace.find(i);
				if (zone != m_ZoneExportOfPlace.end())
				{
					if (zone->second.Exports)
						s.Export |= ExportZone;
					if (zone->second.LigoCells)
						s.Helpers |= SceneHelperLigo;
					what.add(zone->second.Text, zone->second.Label);
				}
				else
				{
					what << QString("no zone: the export does not take this patch");
				}
			}
			if (s.Kind == SceneNodeParticles)
			{
				s.Export |= ExportParticles;
				if (m_ParticleFiles[i].empty())
				{
					what.add("a particle system that names no .ps file (the instance group export names its instance after the node)",
					    "a particle system that names no .ps file");
				}
				else
				{
					// what an instance group writes of it, the shape the game finds by its name, and the file the view shows, as the
					// state of the system decides
					QString words, label;
					particleExportWords(particleSystemNow(m_ParticleFiles[i]), fromUtf8(MAXSCENE::instanceShapeName(*node)), m_Context.Graphics, words, label);
					what.add(words, label);
				}
			}
			if (object && (object->classDesc()->classId() == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || object->classDesc()->classId() == PMAX_EXPORT_IDS::CLASSID_PACS_CYL))
			{
				s.Export |= ExportPacs;
				// (a primitive the PACS primitive export does not write is not drawn either: the node says why)
				QString words;
				s.HelperProblem = pacsProblemOf(*node, pacs, words);
				what << words;
			}
		}
		const std::string ig = APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_IGNAME, "");
		if (!ig.empty())
		{
			s.Export |= ExportInstanceGroup;
			s.InstanceGroup = fromUtf8(ig);
			what << QString("in the instance group '%1'").arg(s.InstanceGroup);
		}
		what.describe(s);
		s.PropKinds = nodePropKinds(s.Kind, s.Export);
		// the bone of the skeleton the export writes, the root ringed
		if (boneOf[i] >= 0)
			s.Helpers |= m_SkeletonBones[boneOf[i]].Father < 0 ? (uint32)SceneHelperBoneRoot : (uint32)SceneHelperBone;
		// a level of a multi-LOD shape of two levels or more has its numbered mark
		for (size_t b = 0; b < m_NodeBuilds.size() && !(s.Helpers & SceneHelperLodLevel); ++b)
			if (std::find(m_NodeBuilds[b].LodSlotNodes.begin(), m_NodeBuilds[b].LodSlotNodes.end(), (uint32)i) != m_NodeBuilds[b].LodSlotNodes.end())
				s.Helpers |= SceneHelperLodLevel;
		// a LOD list with a name that names no node or several: its problem mark stands in the row of the multi-LOD shape of the node,
		// which needs no place of the node
		const bool lodProblem = unresolvedLods[i] != 0;
		if (lodProblem && build.Built && build.MultiLod)
		{
			s.Helpers |= SceneHelperLodLevel;
			s.HelperProblems |= SceneHelperLodLevel;
		}
		// the marker the view draws on a camera, a dummy and a target, on an instance and a particle system (readSceneHelpers
		// places it: where the skeleton walk places a bone, else where MAXSCENE::getNodeTM does), and the problem mark of a LOD list
		// of a node without a multi-LOD shape; one it cannot place says why
		const bool lodProblemPlaced = lodProblem && !(build.Built && build.MultiLod);
		const uint32 placedMarkers = sceneHelperOfKind(s.Kind) | refMarkers[i] | m_InstanceMarks[i] | (lodProblemPlaced ? (uint32)SceneHelperLodLevel : 0u);
		if (placedMarkers)
		{
			std::string at;
			if (boneOf[i] >= 0 || m_TreePlaces.count(s.Id) || nodePlaceRead(*node, at))
			{
				s.Helpers |= placedMarkers;
				s.HelperProblems |= refProblems[i] | m_InstanceProblems[i] | (lodProblemPlaced ? (uint32)SceneHelperLodLevel : 0u);
			}
			else
			{
				s.HelperProblem = markerUnplaced(at);
			}
		}

		// what can take a material: the geometry and the shapes of this file
		switch (s.Kind)
		{
		case SceneNodePatch:
			s.MaterialUnavailable = QString("'%1' is a landscape patch: its look comes from the tiles and colors painted on it, so a material does nothing "
			                                "in the game.")
			                            .arg(s.Name);
			break;
		case SceneNodeMesh:
		case SceneNodeShape:
		case SceneNodeBone:
		case SceneNodeParticles:
		case SceneNodeNelObject:
			s.TakesMaterial = true;
			break;
		case SceneNodeXRef:
			s.MaterialUnavailable = QString("'%1' shows an object of another file (an XRef): the editor does not change what it shows. Change the material in "
			                                "the referenced file.")
			                            .arg(s.Name);
			break;
		default:
			s.MaterialUnavailable = QString("'%1' is %2 (%3): it has no surface to take a material.").arg(s.Name, kindWords(s.Kind), s.ClassName);
			break;
		}
		out.push_back(s);
	}
	// the children in the order of the file
	for (size_t i = 0; i < out.size(); ++i)
		if (out[i].Parent != NoSceneNode)
			out[out[i].Parent - 1].Children.push_back(out[i].Id);
}

void CMaxBackend::readSceneHelpers()
{
	std::vector<NLSCENEPROPS::SNodeNameReference> all;
	nodeNameReferences(all);
	readSceneHelpers(all);
}

void CMaxBackend::readSceneHelpers(const std::vector<NLSCENEPROPS::SNodeNameReference> &all)
{
	++m_SceneHelperReads;
	// the markers of the nodes that are one by what their object is, each at the place of its node (where the skeleton walk
	// places a bone, else where MAXSCENE::getNodeTM places it, the matrix the instance group, PACS primitive and zone
	// exports place their nodes by, else where the walk of its own tree does); a node none of these places has none
	// (describeSceneNodes says why on the node)
	m_SceneHelpers.clear();
	if (!m_Scene.Scene)
		return;
	SCENELIB::SNodeTMCache tmCache;
	tmCache.Sink = &m_TransformGaps;
	SCENELIB::SNodeTMCache instanceCache;
	instanceCache.Sink = &m_TransformGaps;
	instanceCache.KeyValue = instancesTime(m_Scene);
	std::vector<sint32> boneOf(m_SceneNodeObjects.size(), -1);
	for (size_t b = 0; b < m_SkeletonBones.size(); ++b)
		if (m_SkeletonBones[b].Node != NoSceneNode && m_SkeletonBones[b].Node <= boneOf.size())
			boneOf[m_SkeletonBones[b].Node - 1] = (sint32)b;
	// the place of each node: where the skeleton walk places a bone, else where getNodeTM does, else where the walk of its
	// own tree does (m_TreePlaces)
	std::vector<bool> placeOf(m_SceneNodeObjects.size(), false);
	std::vector<NLMISC::CVector> places(m_SceneNodeObjects.size(), NLMISC::CVector::Null);
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		if (!node)
			continue;
		std::string at;
		std::map<TSceneNodeId, NLMISC::CVector>::const_iterator tree = m_TreePlaces.find((TSceneNodeId)i + 1);
		if (boneOf[i] >= 0)
		{
			places[i] = m_SkeletonBones[boneOf[i]].Position;
			placeOf[i] = true;
		}
		else if (nodePlaceRead(*node, at))
		{
			try
			{
				const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(node, tmCache);
				places[i] = NLMISC::CVector(tm.m[3][0], tm.m[3][1], tm.m[3][2]);
				placeOf[i] = true;
			}
			catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
			{
				m_TransformGaps.valueAtTime(e);
			}
		}
		else if (tree != m_TreePlaces.end())
		{
			places[i] = tree->second;
			placeOf[i] = true;
		}
	}
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		PIPELINE::MAX::BUILTIN::CNodeImpl *n = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(node);
		if (!node)
			continue;
		const uint32 marker = sceneHelperOfKind(kindOf(shownObject(*node), n && n->showsXRefObject()));
		if (!marker || !placeOf[i])
			continue;
		SSceneHelper helper;
		helper.Node = (uint32)i + 1;
		helper.Kind = marker;
		helper.Position = places[i];
		m_SceneHelpers.push_back(helper);
	}
	// the instances of instance groups, each with the three axes of its node (half a metre of its scale; where getNodeTM
	// places it), and the particle systems, with the problem mark on one that names no .ps file (readInstances)
	for (size_t i = 0; i < m_SceneNodeObjects.size() && i < m_InstanceMarks.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		if (!node || !placeOf[i])
			continue;
		for (const uint32 kind : { (uint32)SceneHelperInstance, (uint32)SceneHelperParticles })
		{
			if (!(m_InstanceMarks[i] & kind))
				continue;
			SSceneHelper helper;
			helper.Node = (uint32)i + 1;
			helper.Kind = kind;
			helper.Position = places[i];
			helper.Problem = (m_InstanceProblems[i] & kind) != 0;
			std::string at;
			if (kind == SceneHelperInstance && boneOf[i] < 0 && nodePlaceRead(*node, at))
			{
				// where the instance group export places the instance (at tick 0: instancesTime)
				try
				{
					const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(node, instanceCache);
					helper.Position = NLMISC::CVector(tm.m[3][0], tm.m[3][1], tm.m[3][2]);
					for (int a = 0; a < 3; ++a)
						helper.Axes.push_back(helper.Position + NLMISC::CVector(tm.m[a][0], tm.m[a][1], tm.m[a][2]) * 0.5f);
				}
				catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
				{
					m_TransformGaps.valueAtTime(e);
					continue;
				}
			}
			m_SceneHelpers.push_back(helper);
		}
	}
	// the references by name: a bone with a line to the node it takes its scale from, a pivot with a line to each mesh that
	// names it (LinkNodes: the view draws it to the middle of the shape of the mesh); a name that names no node or several
	// is the problem mark at the node that holds it
	{
		std::vector<NLSCENEPROPS::SNodeNameReference> refs;
		boneScaleAndPivotReferences(all, refs);
		std::map<std::pair<size_t, uint32>, size_t> markerOf;
		for (const NLSCENEPROPS::SNodeNameReference &ref : refs)
		{
			const uint32 kind = ref.Prop == NLSCENEPROPS::BoneScaleNameExt ? (uint32)SceneHelperBoneScale : (uint32)SceneHelperPivot;
			const bool problem = ref.Named.size() != 1;
			const size_t at = (problem || kind == SceneHelperBoneScale) ? ref.Node : ref.Named[0];
			if (at >= placeOf.size() || !placeOf[at])
				continue;
			// one marker per node and kind, a problem apart
			const std::pair<size_t, uint32> key(at, problem ? kind | 0x80000000u : kind);
			std::map<std::pair<size_t, uint32>, size_t>::const_iterator known = markerOf.find(key);
			if (known == markerOf.end())
			{
				SSceneHelper helper;
				helper.Node = (uint32)at + 1;
				helper.Kind = kind;
				helper.Position = places[at];
				helper.Problem = problem;
				known = markerOf.insert(std::make_pair(key, m_SceneHelpers.size())).first;
				m_SceneHelpers.push_back(helper);
			}
			if (problem)
				continue;
			// (the node at the other end of the line, where it can be placed)
			const size_t to = kind == SceneHelperBoneScale ? ref.Named[0] : ref.Node;
			if (to >= placeOf.size() || !placeOf[to])
				continue;
			m_SceneHelpers[known->second].Links.push_back(places[to]);
			m_SceneHelpers[known->second].LinkNodes.push_back((uint32)to + 1);
		}
	}
	// a LOD list with names that name no node or several: a problem mark for each such name, which the view puts at the end of the
	// row of the multi-LOD shape of the node, and at the place of the node where it gives none (describeSceneNodes counts them so)
	{
		const std::vector<uint32> unresolved = unresolvedLodNames(all);
		for (size_t i = 0; i < unresolved.size() && i < m_NodeBuilds.size(); ++i)
		{
			const bool row = m_NodeBuilds[i].Built && m_NodeBuilds[i].MultiLod;
			if (!row && !placeOf[i])
				continue;
			for (uint32 k = 0; k < unresolved[i]; ++k)
			{
				SSceneHelper helper;
				helper.Node = (uint32)i + 1;
				helper.Kind = SceneHelperLodLevel;
				helper.Position = places[i];
				helper.Problem = true;
				m_SceneHelpers.push_back(helper);
			}
		}
	}
	// the bones of the skeleton the skeleton export writes, each where the walk places it, with a line to each of its
	// children
	for (size_t b = 0; b < m_SkeletonBones.size(); ++b)
	{
		const SSkeletonBone &bone = m_SkeletonBones[b];
		if (bone.Node == NoSceneNode)
			continue;
		SSceneHelper helper;
		helper.Node = bone.Node;
		helper.Kind = bone.Father < 0 ? (uint32)SceneHelperBoneRoot : (uint32)SceneHelperBone;
		helper.Position = bone.Position;
		for (size_t c = 0; c < m_SkeletonBones.size(); ++c)
			if (m_SkeletonBones[c].Father == (sint32)b)
				helper.Links.push_back(m_SkeletonBones[c].Position);
		m_SceneHelpers.push_back(helper);
	}
}

void CMaxBackend::readSkeleton()
{
	// the skeleton the skeleton export writes, by the walk that export calls; the walk keeps its rig state in globals,
	// keyed by objects of the scene: read under the shared build, and cleared after it
	m_SkeletonBones.clear();
	m_SkeletonRoot = false;
	m_SkeletonSeveral.clear();
	m_SkeletonTimeError.clear();
	if (!m_Scene.Scene || !m_Scene.Cd)
		return;
	std::map<const INode *, TSceneNodeId> idOf;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
		if (m_SceneNodeObjects[i])
			idOf[m_SceneNodeObjects[i]] = (TSceneNodeId)i + 1;
	std::vector<PMAX_RIG::Bone> bones;
	std::string several;
	try
	{
		m_SkeletonRoot = PMAX_RIG::walkSkeleton(*m_Scene.Scene, *m_Scene.Cd, bones, &several);
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		// (the skeleton export fails on the same: no skeleton is shown, skeletonMessages says why)
		m_SkeletonTimeError = QString::fromUtf8(e.what());
		m_SkeletonRoot = false;
		bones.clear();
	}
	m_SkeletonSeveral = QString::fromStdString(several);
	PMAX_RIG::clearRigState();
	for (const PMAX_RIG::Bone &bone : bones)
	{
		SSkeletonBone b;
		std::map<const INode *, TSceneNodeId>::const_iterator id = idOf.find(bone.Node);
		b.Node = id != idOf.end() ? id->second : NoSceneNode;
		b.Father = bone.FatherId;
		b.Position = bone.WorldTM.getPos();
		m_SkeletonBones.push_back(b);
	}
	// the trees outside it that hold a node getNodeTM does not place (a part of a biped that is not under Bip01): the same
	// walk from the top node of each, for the places of their nodes
	m_TreePlaces.clear();
	std::set<TSceneNodeId> walked;
	for (const SSkeletonBone &b : m_SkeletonBones)
		walked.insert(b.Node);
	std::set<INode *> tops;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		std::string at;
		if (node && !walked.count((TSceneNodeId)i + 1) && !nodePlaceRead(*node, at))
			tops.insert(SCENELIB::rootOf(node));
	}
	const bool biped = PMAX_RIG::looksLikeBipedFile(*m_Scene.Cd);
	for (INode *top : tops)
	{
		std::map<const INode *, TSceneNodeId>::const_iterator topId = idOf.find(top);
		if (!top || topId == idOf.end() || walked.count(topId->second))
			continue;
		std::vector<PMAX_RIG::Bone> tree;
		std::set<std::string> nameSet;
		PMAX_RIG::clearRigState();
		// (a top node of the scene: its parent is the scene, whose world is the identity)
		NLMISC::CMatrix identity;
		identity.identity();
		try
		{
			if (biped)
			{
				PMAX_RIG::walkNode(top, -1, identity, m_Scene.Scene->container(), tree, nameSet);
				PMAX_RIG::patchFootstepsGround(tree);
			}
			else
			{
				PMAX_RIG::walkNodeMax(top, -1, identity, m_Scene.Scene->container(), tree, nameSet);
			}
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			// (the tree has no places then)
			m_TransformGaps.valueAtTime(e);
			tree.clear();
		}
		for (const PMAX_RIG::Bone &bone : tree)
		{
			std::map<const INode *, TSceneNodeId>::const_iterator id = idOf.find(bone.Node);
			if (id != idOf.end())
				m_TreePlaces[id->second] = bone.WorldTM.getPos();
		}
	}
	PMAX_RIG::clearRigState();
}

std::vector<SProblem> CMaxBackend::skeletonMessages(const std::vector<SSceneNode> &nodes) const
{
	std::vector<SProblem> messages;
	if (m_SkeletonRoot)
		return messages;
	uint parts = 0;
	for (const SSceneNode &node : nodes)
		parts += (node.Export & ExportSkeleton) ? 1 : 0;
	if (!m_SkeletonTimeError.isEmpty())
		messages.push_back(SProblem(SeverityError, ProblemLoad,
		    QString("The skeleton is not read at the time the file was saved at, and the view shows none: %1. The skeleton export fails on this file.")
		        .arg(m_SkeletonTimeError)));
	else if (parts && m_SkeletonSeveral.isEmpty())
		messages.push_back(SProblem(SeverityWarning, ProblemLoad,
		    QString("%1 nodes are named as parts of a skeleton, but the file has no node named Bip01: the skeleton export writes nothing of this file.").arg(parts),
		    QString("In 3ds Max, name the root of the skeleton Bip01.")));
	else if (parts)
		messages.push_back(SProblem(SeverityWarning, ProblemLoad,
		    QString("%1 nodes are named as parts of a skeleton, but several nodes of the file are named Bip01: the skeleton export writes nothing of "
		            "this file.")
		        .arg(parts),
		    m_SkeletonSeveral));
	return messages;
}

void CMaxBackend::readInstances()
{
	// the nodes the instance group export writes as instances of a shape that is not their own (a Dummy, or a node whose
	// instance takes another shape: a particle system, a flare, a mesh with an Instance shape) and the particle systems,
	// asked of the functions that export calls; the object of a node through its XRef objects as that export reads it
	// (XREFRESOLVE, which the load configures: prepareSharedState)
	m_InstanceMarks.assign(m_SceneNodeObjects.size(), 0);
	m_InstanceProblems.assign(m_SceneNodeObjects.size(), 0);
	m_ParticleFiles.assign(m_SceneNodeObjects.size(), std::string());
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		PIPELINE::MAX::BUILTIN::CNodeImpl *n = dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(node);
		if (!n)
			continue;
		if (!APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_IGNAME, "").empty() && MAXSCENE::isInstanceGroupInstance(*node)
		    && (MAXSCENE::isDummy(*node) || MAXSCENE::instanceShapeName(*node) != ucstring(n->userName()).toUtf8()))
			m_InstanceMarks[i] |= SceneHelperInstance;
		CSceneClass *object = XREFRESOLVE::baseObjectOf(*node);
		if (MAXSCENE::isParticleSystemObject(object))
		{
			m_InstanceMarks[i] |= SceneHelperParticles;
			// (the instance group export names the instance of a particle system without a file after its node; the view draws
			// none of a system whose file is not in the particle folders or does not read either)
			if (!MAXSCENE::particleSystemFile(object, m_ParticleFiles[i]) || m_ParticleFiles[i].empty())
			{
				m_ParticleFiles[i].clear();
				m_InstanceProblems[i] |= SceneHelperParticles;
			}
			else if (!particleSystemState(particleSystemNow(m_ParticleFiles[i])).Drawn)
			{
				m_InstanceProblems[i] |= SceneHelperParticles;
			}
		}
	}
}

const SParticleFileLookup &CMaxBackend::particleLookup(const std::string &authored)
{
	// the same string, the same file: what the load found stays for the rebuilds of the model
	std::map<std::string, SParticleFileLookup>::const_iterator found = m_ParticleLookups.find(authored);
	if (found != m_ParticleLookups.end())
		return found->second;
	// (a load without a session has no workspace, so no particle folders)
	if (!m_ParticleFolders)
		m_ParticleFolders.reset(new CParticleFiles(m_Context.ParticleFolders ? *m_Context.ParticleFolders : particleFoldersOf(QString(), SWorkspace(), m_Context.Graphics)));
	return m_ParticleLookups[authored] = lookUpParticleFile(*m_ParticleFolders, authored);
}

SDocParticleSystem CMaxBackend::particleSystemNow(const std::string &authored)
{
	// as the document holds it since it told it (particleSystemsChanged), else as the load found its file
	std::map<std::string, SDocParticleSystem>::const_iterator known = m_ParticleSystemsNow.find(authored);
	if (known != m_ParticleSystemsNow.end())
		return known->second;
	SDocParticleSystem system;
	system.Authored = authored;
	system.Found = particleLookup(authored);
	return system;
}

void CMaxBackend::readParticleSystems(SLoadResult &result)
{
	// each particle system that names a file, where the instance group export places its instance (the matrix it decomposes
	// into the place, the rotation and the scale of the instance); a node the editor cannot place has no marker either and
	// says why (describeSceneNodes)
	SCENELIB::SNodeTMCache tmCache;
	tmCache.Sink = &m_TransformGaps;
	tmCache.KeyValue = instancesTime(m_Scene);
	for (size_t i = 0; i < m_SceneNodeObjects.size() && i < m_ParticleFiles.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		std::string at;
		if (!node || m_ParticleFiles[i].empty() || !(m_InstanceMarks[i] & SceneHelperParticles) || !nodePlaceRead(*node, at))
			continue;
		SDocParticleSystem system;
		system.SceneNode = (uint32)i + 1;
		system.Authored = m_ParticleFiles[i];
		system.Found = particleLookup(m_ParticleFiles[i]);
		NLMISC::CVector scale, pos;
		NLMISC::CQuat rot;
		try
		{
			MAXSCENE::decompMatrix(scale, rot, pos, MAXSCENE::getNodeTM(node, tmCache));
		}
		catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
		{
			m_TransformGaps.valueAtTime(e);
			continue;
		}
		system.Matrix.identity();
		system.Matrix.setPos(pos);
		system.Matrix.setRot(rot);
		system.Matrix.scale(scale);
		result.ParticleSystems.push_back(system);
	}
	// said with the load, as on their nodes
	m_ParticleMessages = particleMessages();
	result.Messages.insert(result.Messages.end(), m_ParticleMessages.begin(), m_ParticleMessages.end());
}

std::vector<SProblem> CMaxBackend::particleMessages()
{
	std::vector<SProblem> messages;
	for (size_t i = 0; i < m_SceneNodeObjects.size() && i < m_ParticleFiles.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[i];
		std::string at;
		if (!node || m_ParticleFiles[i].empty() || !(m_InstanceMarks[i] & SceneHelperParticles) || !nodePlaceRead(*node, at))
			continue;
		const SDocParticleSystem system = particleSystemNow(m_ParticleFiles[i]);
		const SParticleSystemState state = particleSystemState(system);
		const QString name = fromUtf8(SCENELIB::nodeName(*node));
		const QString file = fromUtf8(NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(system.Authored, false)));
		if (system.Found.File.isEmpty() && !system.Found.Uncopied.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system '%2' is %3.").arg(name, fromUtf8(system.Authored), state.Problem),
			    QString("Put %1 into one of the particle folders, or list its folder '%2' in PsSourceDirectories of a project's directories.py in the "
			            "build workspace.")
			        .arg(file, pathInGraphics(QFileInfo(system.Found.Uncopied.first()).absolutePath(), m_Context.Graphics))));
		else if (system.Found.File.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system '%2' is %3.").arg(name, fromUtf8(system.Authored), state.Problem),
			    QString("Put %1 into one of those folders, or give the node a .ps file of this project in 3ds Max.").arg(file)));
		else if (!state.Problem.isEmpty())
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system is '%2', %3.").arg(name, pathInGraphics(system.Found.File, m_Context.Graphics), state.Problem),
			    QFileInfo(system.Found.File).isFile() ? QString("Save it again from the particle editor (Object Viewer).")
			                                          : QString("Put the file back, or give the node another .ps file in 3ds Max.")));
		if (!system.Found.Others.isEmpty())
		{
			QStringList others;
			for (const QString &other : system.Found.Others)
				others << QString("'%1'").arg(pathInGraphics(other, m_Context.Graphics));
			messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': several files of the particle folders are named %2: '%3' and %4. %5 The view shows '%3', of the folder listed "
			            "first.")
			        .arg(name, file, pathInGraphics(system.Found.File, m_Context.Graphics), others.join(", "), particleCopiesText(*m_ParticleFolders, system.Found)),
			    QString("Keep one file named %1 in the particle folders.").arg(file)));
		}
	}
	return messages;
}

bool CMaxBackend::particleSystemsChanged(const CDocument &document, const std::vector<SDocParticleSystem> &systems, SRebuildResult &result)
{
	if (!m_Scene.Scene)
		return false;
	// the systems as the document holds them now: what the export makes of their nodes follows, as at a rebuild of the nodes
	// (the markers and the Export lines of every node, of which those that changed are given)
	m_ParticleSystemsNow.clear();
	for (const SDocParticleSystem &system : systems)
		m_ParticleSystemsNow[system.Authored] = system;
	readInstances();
	std::vector<NLSCENEPROPS::SNodeNameReference> refs;
	nodeNameReferences(refs);
	std::vector<SSceneNode> nodesNow;
	describeSceneNodes(nodesNow, refs);
	for (const SSceneNode &now : nodesNow)
	{
		const SSceneNode *had = document.sceneNode(now.Id);
		if (!had || (had->ExportText == now.ExportText && had->Helpers == now.Helpers && had->HelperProblems == now.HelperProblems))
			continue;
		result.SceneNodes.push_back(now);
		result.HelpersChanged = result.HelpersChanged || had->Helpers != now.Helpers || had->HelperProblems != now.HelperProblems;
	}
	// and what the load says of them
	const std::vector<SProblem> said = particleMessages();
	if (said != m_ParticleMessages)
	{
		result.MessagesChanged = true;
		result.MessagesReplaced = m_ParticleMessages;
		result.Messages = said;
		m_ParticleMessages = said;
	}
	return !result.SceneNodes.empty() || result.MessagesChanged;
}

void CMaxBackend::nodeNameReferences(std::vector<NLSCENEPROPS::SNodeNameReference> &refs) const
{
	std::vector<std::string> names;
	std::vector<NODEPROPS::CMaxNodeProps> sources;
	sources.reserve(m_SceneNodeObjects.size());
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		sources.push_back(NODEPROPS::CMaxNodeProps(dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(m_SceneNodeObjects[i])));
		names.push_back(m_SceneNodeObjects[i] ? SCENELIB::nodeName(*m_SceneNodeObjects[i]) : std::string());
	}
	std::vector<const NLSCENEPROPS::INodePropSource *> props;
	for (size_t i = 0; i < sources.size(); ++i)
		props.push_back(m_SceneNodeObjects[i] ? &sources[i] : nullptr);
	NLSCENEPROPS::nodeNameReferences(names, props, refs);
}

void CMaxBackend::boneScaleAndPivotReferences(std::vector<NLSCENEPROPS::SNodeNameReference> &refs) const
{
	std::vector<NLSCENEPROPS::SNodeNameReference> all;
	nodeNameReferences(all);
	boneScaleAndPivotReferences(all, refs);
}

void CMaxBackend::boneScaleAndPivotReferences(const std::vector<NLSCENEPROPS::SNodeNameReference> &all, std::vector<NLSCENEPROPS::SNodeNameReference> &refs)
{
	refs.clear();
	for (const NLSCENEPROPS::SNodeNameReference &ref : all)
		if (ref.Prop != NLSCENEPROPS::LodNames)
			refs.push_back(ref);
}

std::vector<uint32> CMaxBackend::unresolvedLodNames() const
{
	std::vector<NLSCENEPROPS::SNodeNameReference> all;
	nodeNameReferences(all);
	return unresolvedLodNames(all);
}

bool CMaxBackend::markersFollow(const std::vector<TNodePropRef> &props)
{
	for (const TNodePropRef &ref : props)
	{
		switch (ref.second)
		{
		case NLSCENEPROPS::LodNames:
		case NLSCENEPROPS::BoneScale:
		case NLSCENEPROPS::BoneScaleNameExt:
		case NLSCENEPROPS::AccelType:
		case NLSCENEPROPS::InstanceShape:
		case NLSCENEPROPS::InstanceGroup:
			return true;
		default:
			if (NLSCENEPROPS::nodePropIsRadialPivot(ref.second))
				return true;
			break;
		}
	}
	return false;
}

std::vector<uint32> CMaxBackend::unresolvedLodNames(const std::vector<NLSCENEPROPS::SNodeNameReference> &all) const
{
	std::vector<uint32> count(m_SceneNodeObjects.size(), 0);
	for (const NLSCENEPROPS::SNodeNameReference &ref : all)
		if (ref.Prop == NLSCENEPROPS::LodNames && ref.Named.size() != 1 && ref.Node < count.size())
			++count[ref.Node];
	return count;
}

void CMaxBackend::readSceneNodes(SLoadResult &result, const MAXSHAPE::SSceneShapes &shapes)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	m_SceneNodeObjects.clear();
	m_SceneNodeIndex.clear();
	m_LoadedAssignment.clear();
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(container, nodes);
	std::map<const CSceneClass *, uint32> indexOf;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		indexOf[container->getByStorageIndex(i)] = i;
	for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
	{
		m_SceneNodeObjects.push_back(nodes.AllNodes[i]);
		std::map<const CSceneClass *, uint32>::const_iterator index = indexOf.find(nodes.AllNodes[i]);
		m_SceneNodeIndex.push_back(index != indexOf.end() ? index->second : NoStorageIndex);
	}
	// The nodes whose stored name is no text (a NUL in it, a half of a pair of UTF-16 code units): the document shows such a
	// name as it reads and the file keeps it as it is stored, so that a save of other edits writes the bytes it had; a rename
	// gives the node a name that is text
	m_NameUnits.clear();
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		CNodeImpl *n = dynamic_cast<CNodeImpl *>(m_SceneNodeObjects[i]);
		std::string why;
		if (!n || n->userNameIsText(why))
			continue;
		const QString shown = fromUtf8(SCENELIB::nodeName(*n));
		m_NameUnits[(TSceneNodeId)i + 1] = std::make_pair(shown, ucstring(n->userName()));
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
		    QString("The name of a node is no text as the file stores it (%1). It is shown as '%2', and stays in the file as it is stored.")
		        .arg(fromUtf8(why), shown),
		    QString("Rename the node to give it a name that is text.")));
		result.Messages.back().Node = shown;
	}
	// what the shape build made of the nodes
	m_NodeBuilds.assign(m_SceneNodeObjects.size(), SNodeBuild());
	recordBuilds(shapes);
	// what the zone export makes of the patch nodes, by their place among the nodes (the objects are others once a
	// save read the scene again)
	m_ZoneExportOfPlace.clear();
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		std::map<const INode *, SZoneExport>::const_iterator zone = m_ZoneExports.find(m_SceneNodeObjects[i]);
		if (zone == m_ZoneExports.end())
			continue;
		m_ZoneExportOfPlace[i] = zone->second;
		result.Zones[zone->second.Zone].SceneNode = (TSceneNodeId)i + 1;
	}

	// A property that names a node by a name several nodes have: a mistake in the file, which the exports refuse to
	// follow
	{
		std::vector<CNodeImpl *> impls;
		for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
			impls.push_back(dynamic_cast<CNodeImpl *>(nodes.AllNodes[i]));
		std::vector<std::string> mistakes;
		NODEPROPS::ambiguousNodeReferences(impls, mistakes);
		for (const std::string &mistake : mistakes)
		{
			const QString text = fromUtf8(mistake);
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, text.startsWith("ASSET ERROR: ") ? text.mid(13) : text));
		}
	}

	readSkeleton();
	readInstances();
	describeSceneNodes(result.SceneNodes);
	readParticleSystems(result);
	// nodes named as parts of a skeleton in a file without the root the skeleton export starts from
	m_SkeletonMessages = skeletonMessages(result.SceneNodes);
	result.Messages.insert(result.Messages.end(), m_SkeletonMessages.begin(), m_SkeletonMessages.end());
	// a bone scale reference or a radial normal pivot that names no node, and a radial normal pivot that names several: said
	// with the load, as the Node page says it (a bone scale reference that names several nodes is said above, with the other
	// references by such a name; the export takes the nearest node for a pivot)
	{
		std::vector<NLSCENEPROPS::SNodeNameReference> refs;
		boneScaleAndPivotReferences(refs);
		for (const NLSCENEPROPS::SNodeNameReference &ref : refs)
		{
			if (ref.Node >= m_SceneNodeObjects.size() || !m_SceneNodeObjects[ref.Node])
				continue;
			const QString node = fromUtf8(SCENELIB::nodeName(*m_SceneNodeObjects[ref.Node]));
			const QString caption = QString::fromUtf8(NLSCENEPROPS::nodePropDesc(ref.Prop).Caption);
			if (ref.Named.empty())
				result.Messages.push_back(
				    SProblem(SeverityWarning, ProblemLoad, QString("Node '%1': %2 names '%3', and no node of the scene is named so.").arg(node, caption, fromUtf8(ref.Name))));
			else if (ref.Named.size() > 1 && NLSCENEPROPS::nodePropIsRadialPivot(ref.Prop))
				result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
				    QString("Node '%1': %2 names '%3', and %4 nodes of the scene are named so: the export takes the nearest of them to the node as the pivot.")
				        .arg(node, caption, fromUtf8(ref.Name), QString::number(ref.Named.size()))));
		}
	}
	// a particle system that names no .ps file: said with the load, as on its node (one whose file is not found or does not load is
	// said by readParticleSystems)
	for (size_t i = 0; i < m_InstanceProblems.size() && i < m_SceneNodeObjects.size(); ++i)
	{
		if ((m_InstanceProblems[i] & SceneHelperParticles) && m_ParticleFiles[i].empty() && m_SceneNodeObjects[i])
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("Node '%1': its particle system names no .ps file, so the instance group export names its instance after the node: give it "
			            "its .ps file in 3ds Max.")
			        .arg(fromUtf8(SCENELIB::nodeName(*m_SceneNodeObjects[i])))));
	}
	for (size_t i = 0; i < result.SceneNodes.size(); ++i)
	{
		m_LoadedAssignment.push_back(result.SceneNodes[i].Material);
		if (result.SceneNodes[i].Parent == NoSceneNode)
			result.SceneTopLevel.push_back(result.SceneNodes[i].Id);
		// a PACS primitive the view draws nothing for: said with the load, as on its node (a marker the editor cannot place
		// says it on its node alone: a character has tens of them)
		if (!result.SceneNodes[i].HelperProblem.isEmpty() && (result.SceneNodes[i].Export & ExportPacs))
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad, QString("Node '%1': %2").arg(result.SceneNodes[i].Name, result.SceneNodes[i].HelperProblem)));
	}

	// what each node stores of the NeL property table
	m_LoadedProps.clear();
	m_LoadedEntries.clear();
	m_ScenePropsPending.clear();
	m_PropErrors.clear();
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		CNodePropValues values;
		const NODEPROPS::CMaxNodeProps props(dynamic_cast<CNodeImpl *>(m_SceneNodeObjects[i]));
		for (uint p = 0; p < (uint)NLSCENEPROPS::NodePropCount; ++p)
		{
			NLSCENEPROPS::CPropValue value;
			if (props.stored((NLSCENEPROPS::TNodeProp)p, value))
				values.setState((NLSCENEPROPS::TNodeProp)p, SNodePropState(value));
		}
		m_LoadedProps.push_back(values);
	}
	result.NodeProps = m_LoadedProps;
}

bool CMaxBackend::sceneNodeStorageIndex(TSceneNodeId id, uint32 &index) const
{
	if (id == NoSceneNode || id > m_SceneNodeIndex.size() || m_SceneNodeIndex[id - 1] == NoStorageIndex)
		return false;
	index = m_SceneNodeIndex[id - 1];
	return true;
}

std::map<uint32, uint32> CMaxBackend::assignmentsByIndex(const CDocument &document) const
{
	return assignmentsIn(&document, m_Conversions);
}

bool CMaxBackend::indexIn(const std::vector<SConversion> &has, TNodeId id, uint32 &index) const
{
	std::map<TNodeId, uint32>::const_iterator it = m_LoadedStorageOf.find(id);
	if (it == m_LoadedStorageOf.end())
		return false;
	index = it->second;
	for (size_t c = 0; c < has.size(); ++c)
		if (has[c].Material == id)
			index = has[c].Record.MaterialIndex;
	return true;
}

std::map<uint32, uint32> CMaxBackend::assignmentsIn(const CDocument *document, const std::vector<SConversion> &has) const
{
	std::map<uint32, uint32> result;
	for (size_t i = 0; i < m_SceneNodeIndex.size(); ++i)
	{
		const SSceneNode *s = document ? document->sceneNode((TSceneNodeId)i + 1) : nullptr;
		if ((document && !s) || (!document && i >= m_LoadedAssignment.size()) || m_SceneNodeIndex[i] == NoStorageIndex)
			continue;
		const TNodeId id = s ? s->Material : m_LoadedAssignment[i];
		uint32 material = NoStorageIndex;
		if (id != NoNode && !indexIn(has, id, material))
		{
			nlwarning("Material editor: node %u of '%s' has material %u, which is not an object of the file as loaded: the shape build keeps the "
			          "material the file gives it",
			    (uint32)i + 1, toUtf8(m_Context.Path).c_str(), (uint32)id);
			continue;
		}
		result[m_SceneNodeIndex[i]] = material;
	}
	return result;
}

void CMaxBackend::putAssignments(const std::map<uint32, uint32> &assignments, std::vector<INode *> *changed)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	if (!m_Scene.Scene)
		return;
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	for (std::map<uint32, uint32>::const_iterator it = assignments.begin(); it != assignments.end(); ++it)
	{
		CNodeImpl *node = it->first < container->storageObjectCount() ? dynamic_cast<CNodeImpl *>(container->getByStorageIndex(it->first)) : nullptr;
		if (!node)
		{
			nlwarning("Material editor: storage index %u of '%s' is not a node: its material is not given to the shape build", it->first,
			    toUtf8(m_Context.Path).c_str());
			continue;
		}
		PIPELINE::MAX::BUILTIN::CReferenceMaker *want = nullptr;
		if (it->second != NoStorageIndex)
		{
			want = it->second < container->storageObjectCount() ? dynamic_cast<PIPELINE::MAX::BUILTIN::CReferenceMaker *>(container->getByStorageIndex(it->second)) : nullptr;
			if (!want)
			{
				nlwarning("Material editor: storage index %u of '%s' is not an object a node can reference: node '%s' keeps its material in the shape build",
				    it->second, toUtf8(m_Context.Path).c_str(), SCENELIB::nodeName(*node).c_str());
				continue;
			}
		}
		if (node->material() == want)
			continue;
		std::string why;
		if (!node->setMaterial(want, why))
		{
			nlwarning("Material editor: the material of node '%s' of '%s' is not given to the shape build: %s", SCENELIB::nodeName(*node).c_str(),
			    toUtf8(m_Context.Path).c_str(), why.c_str());
			continue;
		}
		if (changed)
			changed->push_back(node);
	}
}

SBackendCapabilities CMaxBackend::capabilities() const
{
	SBackendCapabilities c;
	c.CanSave = true;
	c.CanRename = true;
	c.CanEditSubMaterials = false;
	c.SubMaterialsUnavailable = "The slots of a Multi/Sub-Object in a .max file (their number, order and on/off switches) change with new objects in "
	                            "the scene, which the editor does not write: change them in 3ds Max.";
	c.CanAddMaterial = false;
	c.AddMaterialUnavailable = "The editor edits the materials a .max file has and creates none: add the material in 3ds Max and "
	                           "assign it to its objects there.";
	// (whether a material of the file takes it: planConvertStandard)
	c.CanConvertStandard = true;
	c.CanEditStandard = true;
	c.CanChooseStorage = false;
	c.ChooseStorageUnavailable = "A .max file holds its NeL materials itself.";
	c.CanEditNodeProps = true;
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
	m_FixedInfo.clear();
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
	m_SceneNodeObjects.clear();
	m_SceneNodeIndex.clear();
	m_LoadedAssignment.clear();
	m_NodeBuilds.clear();
	m_ZoneExportOfPlace.clear();
	m_LoadedProps.clear();
	m_LoadedEntries.clear();
	m_ScenePropsPending.clear();
	m_PropErrors.clear();
	m_SceneNamesPending.clear();
	m_RenamedNames.clear();
	m_LoadedStorageOf.clear();
	m_Conversions.clear();
	m_SceneConversions.clear();
	m_StructureErrors.clear();
	m_SceneStructureError.clear();
	m_OverChecks.clear();
	m_DirectoriesChecked = false;
	m_DirectoriesError.clear();
	m_ParticleFolders.reset();
	m_ParticleLookups.clear();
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
	// with the definitions of its scripted plugins, which the NeL Materials are checked against
	if (!PMAXLOAD::loadMaxFile(path, m_Scene, true))
	{
		result.Error = QString("'%1' cannot be read as a .max file: no scene was found in it (a file of another kind, or a "
		                       "damaged one).")
		                   .arg(context.Path);
		return false;
	}
	readAtFrame0Where(context, m_Scene.Scene);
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
	// a file of a version the library does not know is read all the same, and the scene says so
	if (!PMAXLOAD::unsupportedVersionWarning(m_Scene).empty())
	{
		result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
		    QString("This file was last saved by a version of 3ds Max the editor does not support (Scene version 0x%1). It is read the way a file of "
		            "3ds Max 9 or 3ds Max 2010 is read: what its version stores in another way is shown wrongly or not at all, and nothing here was "
		            "checked on a file of that version. Compare the scene with what 3ds Max shows before relying on it.")
		        .arg(m_Scene.Scene->version(), 4, 16, QChar('0'))));
		nlwarning("Material editor: '%s': %s", path.c_str(), PMAXLOAD::unsupportedVersionWarning(m_Scene).c_str());
	}
	// The time the file was saved at, which the scene is read at (PIPELINE::MAX::CScene::fileTime): the view, the samples
	// and the exports take every animated value there, as the export plugin does in the session the file was saved in;
	// or frame 0, where the document reads it there (readAtFrame0Where)
	{
		sint32 ticks = 0;
		std::string why;
		result.TimeKnown = m_Scene.Scene->fileTime(ticks, why);
		result.ShownAtFrame0 = readsAtFrame0(context, m_Scene.Scene);
		if (result.TimeKnown)
		{
			result.TimeTicks = ticks;
			result.TimeText = QString::fromStdString(m_Scene.Scene->timeText(ticks));
			if (ticks != 0 && result.ShownAtFrame0)
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The file was saved with the time slider at %1, and is shown at frame 0 (View > Show Frame 0): the view, the samples and "
				            "every export show and write the scene at frame 0, as a build that runs the export plugin from a script exports it, and "
				            "the export tools run with --frame 0. The keys of its animated numbers are not edited here: the file stores their "
				            "values at %1, which an edit of the keys would leave as they were.")
				        .arg(result.TimeText)));
			else if (ticks != 0)
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("The file was saved with the time slider at %1: the view, the samples and every export show and write the scene at that "
				            "time, as it was on screen when the file was saved. A build that runs the export plugin from a script opens the "
				            "file at frame 0 and exports the scene there: save the file with the time slider at frame 0 for its exports to be these. "
				            "View > Show Frame 0 shows the scene at frame 0 instead, as the export tools read it with --frame 0.")
				        .arg(result.TimeText)));
		}
		else if (result.ShownAtFrame0)
		{
			result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
			    QString("The file does not store the time it was saved at (%1), and is shown at frame 0 (View > Show Frame 0): the view, the samples "
			            "and every export show and write the scene at frame 0, and the export tools run with --frame 0.")
			        .arg(QString::fromStdString(why))));
		}
		else
		{
			result.Messages.push_back(SProblem(SeverityWarning, ProblemLoad,
			    QString("The file does not store the time it was saved at (%1): a value an animation controller with keys drives is not read, and "
			            "what is made of one is not shown. View > Show Frame 0 reads every controller at frame 0, as the export tools do with "
			            "--frame 0.")
			        .arg(QString::fromStdString(why))));
		}
	}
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
			// (an edit of an On/Off controller sets its state at the time the scene is shown at)
			readAtFrame0Where(context, m_Loaded->scene());
			m_LoadedWriter.reset(new CMaxMaterialWriter(*m_Loaded));
			if (!m_LoadedWriter->fileWritable(err))
				m_SaveUnavailable = QString("Saving '%1' is not available: %2.").arg(context.Path, fromUtf8(err));
		}
		// A file that is read-only is not to be changed (not checked out): a save would refuse it
		if (m_SaveUnavailable.isEmpty() && !QFileInfo(context.Path).isWritable())
		{
			m_SaveUnavailable = QString("'%1' is read-only on disk (not checked out?): it is opened read-only. Make it writable (check it out): a "
			                            "notice above the view then offers Reload, which opens it for editing.")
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
	// a material NeL would stop on is built as the default material, and marked (the exporters leave the check off)
	options.CheckMaterialValues = true;
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	MAXSHAPE::SSceneNodes nodes;
	MAXSHAPE::collectSceneNodes(container, nodes);
	if (options.AllGeometryNodes)
	{
		// every node but those the view shows no shape of (the build takes the geometry among them)
		for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
			if (MAXSHAPE::shapeProcessExportsNode(*nodes.AllNodes[i], nodes) || !leftOutOfTheView(*nodes.AllNodes[i], nodes))
				options.OnlyNodes.push_back(nodes.AllNodes[i]);
		// no node at all: an empty list would be every node
		if (options.OnlyNodes.empty())
			options.AllGeometryNodes = false;
		// a node the export writes no shape of is shown as its mesh: the levels of an MRM and its morph targets, which
		// are most of the time such a node takes to build, are of no use to the view
		options.UnexportedWithoutMrm = true;
	}
	MAXSHAPE::SSceneShapes shapes;
	MAXSHAPE::buildSceneShapes(m_Scene, options, shapes);

	// Every object by its storage index: a material's id is its index + 1, a save and the reload after it
	// find the same objects by them
	std::map<const CSceneClass *, uint32> indexOf;
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		indexOf[container->getByStorageIndex(i)] = i;

	// The materials of every node, in node order; those of the nodes the shape process considers (it builds
	// them or says why not, and the LOD nodes whose slots it builds into the shape of another node) are the top
	// level. A NeL Material is read when its blocks match the definition the file stores.
	MATBUILD::CMaterialConfigScope configScope(m_Scene.Config);
	CNodeMaker maker(result, m_NodeOf, m_MaterialOf, m_Fixed, m_FixedInfo, indexOf, m_SaveUnavailable.isEmpty() ? m_LoadedWriter.get() : nullptr);
	result.TopLevelFromNodes = true;
	// the nodes the shape process does not write, which the build for the view tried too and gave no shape of
	std::vector<bool> skippedUnexported(shapes.Skipped.size(), false);
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
		skippedUnexported[i] = options.AllGeometryNodes && shapes.Skipped[i].Node && !MAXSHAPE::shapeProcessExportsNode(*shapes.Skipped[i].Node, nodes);
	{
		std::set<INode *> considered;
		for (size_t i = 0; i < shapes.Shapes.size(); ++i)
		{
			if (!shapes.Shapes[i].ExportedByShapeProcess)
				continue;
			considered.insert(shapes.Shapes[i].Node);
			// the LOD nodes of a multi-LOD shape give it their own materials, for the faces of their slots
			for (size_t k = 0; k < shapes.Shapes[i].Materials.size(); ++k)
				if (shapes.Shapes[i].Materials[k].LodNode)
					considered.insert(shapes.Shapes[i].Materials[k].LodNode);
		}
		for (size_t i = 0; i < shapes.Skipped.size(); ++i)
			if (!skippedUnexported[i])
				considered.insert(shapes.Skipped[i].Node);
		for (size_t i = 0; i < nodes.AllNodes.size(); ++i)
		{
			CSceneClass *mtl = SCENELIB::materialOf(*nodes.AllNodes[i]);
			if (!mtl)
				continue;
			const TNodeId id = maker.add(mtl, false);
			if (considered.count(nodes.AllNodes[i]) && std::find(result.TopLevel.begin(), result.TopLevel.end(), id) == result.TopLevel.end())
				result.TopLevel.push_back(id);
		}
	}

	for (size_t i = 0; i < shapes.Shapes.size(); ++i)
	{
		const MAXSHAPE::SBuiltShape &s = shapes.Shapes[i];
		SDocShape d;
		d.Name = fromUtf8(s.NodeName);
		d.Role = shapeRoleOf(*s.Node, s.ExportedByShapeProcess);
		d.Shape = s.Shape;
		d.WorldMatrix = s.WorldMatrix;
		d.Skinned = s.Skinned;
		d.ClassName = MAXSHAPE::shapeClassName(s.Class);
		d.VertexColors = hasVertexColors(s.Shape);
		// the shape process writes the default animation of the nodes it writes
		d.HasAnimation = s.HasDefaultAnimation && s.ExportedByShapeProcess;
		d.Materials.assign(shapeMaterialCount(s.Shape), NoNode);
		d.LodLevels = lodLevelsOf(s);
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
		m_ShapeAnimated.push_back(d.HasAnimation);
		result.Shapes.push_back(d);
	}
	// the nodes whose object is a compound object (a Boolean), said with what it is and the remedy; the exports fail on them
	std::vector<bool> compoundSaid(shapes.Skipped.size(), false);
	for (size_t i = 0; i < shapes.Skipped.size(); ++i)
	{
		const QString name = fromUtf8(shapes.Skipped[i].NodeName);
		std::string xrefError;
		const QString compound = shapes.Skipped[i].Reason == "mesh-eval" && shapes.Skipped[i].Node ? compoundWords(*shapes.Skipped[i].Node, context.Graphics) : QString();
		if (shapes.Skipped[i].Reason == "xref-source" && shapes.Skipped[i].Node && XREFRESOLVE::unresolvedXRefOf(*shapes.Skipped[i].Node, xrefError))
		{
			// the exports fail on such a node, whatever its object would be: what the record names and the rule that looks for it
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, QString("Node '%1' gives no shape: %2: %3. The export fails on it.").arg(name, skippedNodeWords(shapes.Skipped[i].Reason), fromUtf8(xrefError))));
		}
		else if (shapes.Skipped[i].Reason == "value-at-time")
		{
			// the export fails on it too: the error names the node, the controller and the time
			QString error;
			for (const std::string &w : shapes.Skipped[i].EvalWarnings)
				if (w.compare(0, 5, "time:") == 0)
					error = fromUtf8(w.substr(5));
			result.Messages.push_back(SProblem(SeverityError, ProblemLoad, noShapeAtTimeText(name, error)));
		}
		else if (!compound.isEmpty())
		{
			compoundSaid[i] = true;
			if (!skippedUnexported[i])
				result.Messages.push_back(SProblem(SeverityError, ProblemLoad, QString("Node '%1' gives no shape: %2. The export fails on it.").arg(name, compound)));
			else
				result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
				    QString("Node '%1', which the export writes no shape of, is not drawn when View > Show shows its kind: %2.%3")
				        .arg(name, compound,
				            APPDATA::getScriptAppDataInt(shapes.Skipped[i].Node, NEL3D_APPDATA_COLLISION, 0) == 1 ? " The collision export fails on it." : "")));
		}
		else if (!skippedUnexported[i])
		{
			result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad, QString("Node '%1' gives no shape: %2.").arg(name, skippedNodeWords(shapes.Skipped[i].Reason))));
		}
		else
		{
			// a class that never gives a shape (a PACS primitive, a particle system, a patch, a target) is no message: the
			// Scene panel says what the node is
			if (shapes.Skipped[i].Reason == "no-shape-builder")
				continue;
			result.Messages.push_back(SProblem(SeverityInfo, ProblemLoad,
			    QString("Node '%1', which the export writes no shape of, is not drawn when View > Show shows its kind: %2.")
			        .arg(name, skippedNodeWords(shapes.Skipped[i].Reason))));
		}
		result.Messages.back().Node = name;
	}
	// the modifiers and objects the evaluation of a mesh left out, which the exporter tells on its standard error only
	for (size_t i = 0; i < shapes.Shapes.size() + shapes.Skipped.size(); ++i)
	{
		const bool shown = i < shapes.Shapes.size();
		const QStringList left = evalWarningWords(m_Scene, shown ? shapes.Shapes[i].EvalWarnings : shapes.Skipped[i - shapes.Shapes.size()].EvalWarnings);
		if (left.isEmpty() || (!shown && compoundSaid[i - shapes.Shapes.size()]))
			continue;
		const QString name = fromUtf8(shown ? shapes.Shapes[i].NodeName : shapes.Skipped[i - shapes.Shapes.size()].NodeName);
		const bool unexported = shown ? !shapes.Shapes[i].ExportedByShapeProcess : (bool)skippedUnexported[i - shapes.Shapes.size()];
		QString text;
		if (unexported)
			text = shown ? QString("Node '%1', which the export writes no shape of: when View > Show shows its kind, the view draws the node without %2, which "
			                       "the editor does not evaluate; 3ds Max shows it with it.")
			                   .arg(name, wordList(left))
			             : QString("Node '%1', which the export writes no shape of, is not drawn when View > Show shows its kind: the editor does not "
			                       "evaluate %2.")
			                   .arg(name, wordList(left));
		else
			text = shown ? QString("Node '%1': the view shows its shape without %2, which the editor does not evaluate; 3ds Max shows it with it, and so "
			                       "does an export from 3ds Max, but the export leaves it out as the view does.")
			                   .arg(name, wordList(left))
			             : QString("Node '%1' gives no shape: the editor does not evaluate %2.").arg(name, wordList(left));
		result.Messages.push_back(SProblem(unexported ? SeverityInfo : SeverityWarning, ProblemLoad, text));
		result.Messages.back().Node = name;
	}

	// The materials no node uses: what holds every material (the material editor's sample slots, the scene
	// material library, other objects), and the materials held only by those, in storage order. The
	// Standard material inside a NeL material is a part of it, not a material of the file.
	const NLMISC::TTime sceneReadStart = NLMISC::CTime::getLocalTime();
	{
		PIPELINE::MAX::CReferrerIndex uses(container);
		std::set<const CSceneClass *> delegates;
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
			if (PIPELINE::MAX::BUILTIN::CNelMaterial *nel = dynamic_cast<PIPELINE::MAX::BUILTIN::CNelMaterial *>(container->getByStorageIndex(i)))
				if (nel->delegate())
					delegates.insert(nel->delegate());
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CSceneClass *sc = container->getByStorageIndex(i);
			if (!sc || sc->classDesc()->superClassId() != s_MaterialSuperClass || delegates.count(sc) || m_NodeOf.count(sc))
				continue;
			if (uses.referrers(sc).empty())
				continue;
			maker.add(sc, false);
		}
		for (std::map<TNodeId, CSceneClass *>::const_iterator it = m_MaterialOf.begin(); it != m_MaterialOf.end(); ++it)
		{
			const std::vector<PIPELINE::MAX::SReferrer> &refs = uses.referrers(it->second);
			QStringList holders;
			for (size_t r = 0; r < refs.size(); ++r)
			{
				const CSceneClass *owner = refs[r].Owner;
				QString holder;
				if (dynamic_cast<const PIPELINE::MAX::BUILTIN::CNodeImpl *>(owner) || dynamic_cast<const PIPELINE::MAX::BUILTIN::CMultiMtl *>(owner))
					continue;
				if (PIPELINE::MAX::CReferrerIndex::isMaterialEditorSlots(owner))
					holder = "the sample slots of the 3ds Max Material Editor";
				else if (PIPELINE::MAX::CReferrerIndex::isMaterialLibrary(owner))
					holder = "the scene material library";
				else
				{
					// a parameter block of a Multi/Sub-Object lists its slots again: the slots are the uses
					const std::vector<PIPELINE::MAX::SReferrer> &up = uses.referrers(owner);
					if (!up.empty() && dynamic_cast<const PIPELINE::MAX::BUILTIN::CMultiMtl *>(up[0].Owner))
						continue;
					holder = QString("an object of the class %1").arg(fromUtf8(uses.describe(refs[r])));
				}
				if (!holders.contains(holder))
					holders << holder;
			}
			if (!holders.isEmpty())
				result.Holders[it->first] = holders;
		}
	}
	const NLMISC::TTime heldEnd = NLMISC::CTime::getLocalTime();

	{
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
		m_LoadedStorageOf = m_StorageOf;
	}
	for (size_t i = 0; i < result.Nodes.size(); ++i)
	{
		SLoadedNode n;
		n.Kind = result.Nodes[i].kind();
		n.Name = result.Nodes[i].name();
		n.SubSlots = result.Nodes[i].subSlots();
		m_LoadedNodes[result.Nodes[i].id()] = n;
	}
	// the nodes of the scene, and what the window takes from the scene, read here under the shared build
	const NLMISC::TTime nodesStart = NLMISC::CTime::getLocalTime();
	m_TransformGaps = CTransformGapMessages();
	readZones(result);
	readSceneNodes(result, shapes);
	m_SceneReadSeconds = (double)(heldEnd - sceneReadStart + NLMISC::CTime::getLocalTime() - nodesStart) / 1000.0;
	readSceneData();
	// what the reads of the editor did not read of the transforms of the nodes they place; a node not placed for the value its
	// shape is not built for either has one error, which says both
	std::vector<bool> saidWithShape(m_TransformGaps.Problems.size(), false);
	for (const CTransformGapMessages::STimeError &timeError : m_TransformGaps.TimeErrors)
	{
		const QString name = fromUtf8(timeError.Node), error = fromUtf8(timeError.Error);
		const QString shapeText = noShapeAtTimeText(name, error);
		for (SProblem &message : result.Messages)
			if (message.Node == name && message.Text == shapeText)
			{
				message.Text = noShapeNorPlaceAtTimeText(name, error);
				saidWithShape[timeError.Problem] = true;
			}
	}
	for (size_t i = 0; i < m_TransformGaps.Problems.size(); ++i)
		if (!saidWithShape[i])
			result.Messages.push_back(m_TransformGaps.Problems[i]);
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

bool CMaxBackend::fixedMaterialInfo(TNodeId id, NLMTL::SMaterialInfo &info) const
{
	std::map<TNodeId, NLMTL::SMaterialInfo>::const_iterator it = m_FixedInfo.find(id);
	if (it == m_FixedInfo.end())
		return false;
	info = it->second;
	return true;
}

uint32 CMaxBackend::refineRebuild(const CDocument &document, const SMaterialChange &change, uint32 generic) const
{
	if (generic & RebuildShape)
		return generic;
	// A Standard material is built by the exporter's own path from the scene, which takes its values in the rebuild
	const CMaterialNode *changed = document.node(change.Node);
	if (changed && changed->kind() == NodeStandard && !change.Keys.empty())
		return generic | RebuildShape;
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

bool CMaxBackend::rebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates, QString &error)
{
	SRebuildResult result;
	const bool done = rebuild(document, request, result, error, true) == RebuildDone;
	updates.swap(result.Updates);
	return done;
}

TRebuildOutcome CMaxBackend::tryRebuildShapes(const CDocument &document, const SRebuildRequest &request, std::vector<TShapeUpdate> &updates,
    QString &error)
{
	SRebuildResult result;
	const TRebuildOutcome outcome = rebuild(document, request, result, error, false);
	updates.swap(result.Updates);
	return outcome;
}

TRebuildOutcome CMaxBackend::tryRebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error)
{
	return rebuild(document, request, result, error, false);
}

namespace {

/// Why a shape of the document has no content any more: its node is built into the shape of another node now (a
/// LOD of it), or is a part of a skeleton (SDocShape::SkipReason)
const char *const s_NoShapeOfItsOwn = "no-shape-of-its-own";

/// The properties that share the entry of a property in a .max file, the property itself first when it has an
/// entry of its own (the eight properties of the accelerator entry are bits of one number)
std::vector<NLSCENEPROPS::TNodeProp> entryGroup(NLSCENEPROPS::TNodeProp prop)
{
	std::vector<NLSCENEPROPS::TNodeProp> group;
	const NLSCENEPROPS::SNodePropDesc &d = NLSCENEPROPS::nodePropDesc(prop);
	if (d.MaxSubId && d.MaxMask)
		NLSCENEPROPS::nodePropsOfMaxEntry(d.MaxSubId, group);
	if (group.empty())
		group.push_back(prop);
	return group;
}

} // namespace

TRebuildOutcome CMaxBackend::rebuild(const CDocument &document, const SRebuildRequest &request, SRebuildResult &result, QString &error, bool wait)
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	std::vector<TShapeUpdate> &updates = result.Updates;
	result = SRebuildResult();
	if (!m_Scene.Scene)
	{
		error = "The scene is not loaded.";
		return RebuildFailed;
	}
	const std::vector<TNodeId> &nodes = request.Materials;
	const bool props = !request.NodeProps.empty();
	// nodes renamed: the scene the build reads takes their names, what the export makes of the nodes is read again
	const bool renamed = !request.Renamed.empty() || !m_SceneNamesPending.empty() || !m_RenamedNames.empty();
	std::set<TNodeId> wanted(nodes.begin(), nodes.end());
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		std::vector<TNodeId> parents = document.parents(nodes[i]);
		wanted.insert(parents.begin(), parents.end());
	}
	// the nodes whose shape is built again for their material: those of an assignment, and those whose last build gave no shape and
	// that read a material of the request, themselves or through a LOD (a water that gets the map it lacked gives one)
	std::set<TSceneNodeId> materialNodes(request.SceneNodes.begin(), request.SceneNodes.end());
	if (!wanted.empty())
	{
		for (TSceneNodeId id : document.sceneNodeIds())
		{
			const SSceneNode *s = document.sceneNode(id);
			if (!s || !wanted.count(s->Material))
				continue;
			for (TSceneNodeId builder : { id, s->LodOf })
				if (builder != NoSceneNode && builder <= m_NodeBuilds.size() && m_NodeBuilds[builder - 1].Skipped)
					materialNodes.insert(builder);
		}
	}
	const bool described = props || renamed || !materialNodes.empty();
	std::set<int> indexSet;
	MAXSHAPE::SSceneBuildOptions options;
	options.AllGeometryNodes = m_Context.Options.AllGeometryNodes;
	// as the load built them
	options.UnexportedWithoutMrm = options.AllGeometryNodes;
	options.SkinnedRigid = true;
	options.ExportLighting = false;
	options.CheckMaterialValues = true;
	options.MaterialParams = this;
	const std::vector<SDocShape> &current = document.shapes();
	for (size_t i = 0; i < current.size() && i < m_ShapeNodes.size(); ++i)
	{
		bool use = false;
		for (size_t k = 0; k < current[i].UsedNodes.size() && !use; ++k)
			use = wanted.count(current[i].UsedNodes[k]) != 0;
		if (use)
			indexSet.insert((int)i);
	}
	// the Standard materials of the request: the scene takes their values, whether a shape shows them or not
	std::vector<TNodeId> standards;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		const CMaterialNode *n = document.node(nodes[i]);
		if (n && n->kind() == NodeStandard && n->readOnlyReason().isEmpty() && m_MaterialOf.count(nodes[i]))
			standards.push_back(nodes[i]);
	}
	// the conversions the scene of the view has not taken yet, or has and that were taken back
	const bool structure = sceneConversionsPending();
	if (indexSet.empty() && standards.empty() && !described && !structure)
		return RebuildDone;

	std::unique_lock<std::mutex> lock(s_SharedBuild, std::defer_lock);
	if (wait)
	{
		lock.lock();
	}
	else if (!lock.try_lock())
	{
		error = "Another file is loading in the background, or the lightmap preview is reading the scene: the view updates when that is done.";
		return RebuildBusy;
	}
	MAXSHAPE::dropChangedSceneCaches();
	// the scene the build reads has the objects of the file as edited: a material that was made a NeL Material is one
	// there, built by the export's own path from the parameters of the document
	if (structure && !syncSceneConversions(document, error))
		return RebuildFailed;
	// the scene the build reads has the values of the Standard materials as edited, as a saved file would, and the
	// material the view shows of each is the one the exporter's path builds from them
	for (size_t i = 0; i < standards.size(); ++i)
	{
		CSceneClass *mtl = m_MaterialOf[standards[i]];
		PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<PIPELINE::MAX::BUILTIN::CStdMat2 *>(mtl);
		std::string why;
		if (!standard || !CMaxMaterialWriter::setStandardValues(standard, document.node(standards[i])->params(), why)
		    || !(m_LoadedWriter ? m_LoadedWriter->setStandardMaps(standard, document.node(standards[i])->params(), why)
		                        : (why = "the file takes no edits", false)))
		{
			error = QString("The Standard material '%1' cannot take its values in the view: %2.")
			            .arg(document.node(standards[i])->name(), standard ? fromUtf8(why) : QString("it is no Standard material"));
			return RebuildFailed;
		}
		NL3D::CMaterial material;
		MATBUILD::SMaterialInfo info;
		MATBUILD::buildSceneMaterial(material, info, mtl, false);
		m_Fixed[standards[i]] = material;
	}
	if (indexSet.empty() && !described)
		return RebuildDone;
	// the scene the build reads has the materials the document assigns, as a saved file would
	putAssignments(assignmentsIn(&document, m_SceneConversions));

	// ... and the NeL properties of its nodes as the document has them: the entries the edits touched, from the nodes
	// a save writes them from
	std::vector<size_t> fresh;
	std::vector<int> gone;
	if (props)
	{
		for (std::set<TEntryKey>::const_iterator it = m_ScenePropsPending.begin(); it != m_ScenePropsPending.end(); ++it)
		{
			CNodeImpl *from = writtenNode(it->first);
			CNodeImpl *to = it->first - 1 < m_SceneNodeObjects.size() ? dynamic_cast<CNodeImpl *>(m_SceneNodeObjects[it->first - 1]) : nullptr;
			std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry> entries;
			std::string why;
			if (!from || !to)
				why = "the node is not in the scene";
			else
			{
				NODEPROPS::CMaxNodeProps(from).storedEntries(it->second, entries);
				NODEPROPS::CMaxNodeProps(to).restoreEntries(entries, why);
			}
			if (!why.empty())
			{
				error = QString("The view cannot take '%1' of node %2: %3.").arg(nodePropLabel(it->second)).arg(it->first).arg(fromUtf8(why));
				return RebuildFailed;
			}
		}
		m_ScenePropsPending.clear();
	}
	// ... and the names of its nodes as the document has them (the name of a patch is one the zone export reads)
	std::set<const INode *> renamedNodes;
	std::set<TSceneNodeId> renamedIds(m_SceneNamesPending.begin(), m_SceneNamesPending.end());
	renamedIds.insert(request.Renamed.begin(), request.Renamed.end());
	bool patchRenamed = false;
	for (std::set<TSceneNodeId>::const_iterator it = m_SceneNamesPending.begin(); it != m_SceneNamesPending.end(); ++it)
	{
		CNodeImpl *to = *it - 1 < m_SceneNodeObjects.size() ? dynamic_cast<CNodeImpl *>(m_SceneNodeObjects[*it - 1]) : nullptr;
		const SSceneNode *s = document.sceneNode(*it);
		patchRenamed = patchRenamed || (s && s->Kind == SceneNodePatch);
		std::string why;
		if (!to || !s)
			why = "the node is not in the scene";
		else if (!hasName(*to, s->Name))
			putName(*to, *it, s->Name, why);
		if (!why.empty())
		{
			error = QString("The view cannot take the name of node %1: %2.").arg(QString::number(*it), fromUtf8(why));
			return RebuildFailed;
		}
	}
	m_SceneNamesPending.clear();
	for (size_t i = 0; i < request.Renamed.size(); ++i)
	{
		if (request.Renamed[i] == NoSceneNode || request.Renamed[i] - 1 >= m_SceneNodeObjects.size())
			continue;
		renamedNodes.insert(m_SceneNodeObjects[request.Renamed[i] - 1]);
		const SSceneNode *s = document.sceneNode(request.Renamed[i]);
		patchRenamed = patchRenamed || (s && s->Kind == SceneNodePatch);
	}
	// the nodes as the build reads them now
	MAXSHAPE::SSceneNodes sceneNodes;
	MAXSHAPE::collectSceneNodes(m_Scene.Scene->container(), sceneNodes);
	// what each node gave before this rebuild: what the export makes of a node follows it, and the markers follow a node that
	// gives a multi-LOD shape now or no longer
	const std::vector<SNodeBuild> buildsBefore = m_NodeBuilds;
	if (described)
	{
		// the nodes whose shape the changed properties and materials are read for: the node itself, and the nodes that list
		// it as a LOD (its slot is in their shape)
		std::map<const INode *, std::pair<const INode *, uint>> lodOf;
		std::map<const INode *, std::vector<const INode *>> lodListers;
		lodRelations(sceneNodes, lodOf, lodListers);
		std::set<const INode *> affected;
		for (size_t i = 0; i < request.NodeProps.size(); ++i)
		{
			const TSceneNodeId id = request.NodeProps[i].first;
			if (!NLSCENEPROPS::nodePropReadByShapeProcess(request.NodeProps[i].second) || id == NoSceneNode || id > m_SceneNodeObjects.size())
				continue;
			const INode *node = m_SceneNodeObjects[id - 1];
			affected.insert(node);
			const std::vector<const INode *> &listers = lodListers[node];
			affected.insert(listers.begin(), listers.end());
		}
		for (TSceneNodeId id : materialNodes)
		{
			if (id == NoSceneNode || id > m_SceneNodeObjects.size())
				continue;
			const INode *node = m_SceneNodeObjects[id - 1];
			affected.insert(node);
			const std::vector<const INode *> &listers = lodListers[node];
			affected.insert(listers.begin(), listers.end());
		}
		// the nodes whose LOD list names a name a node had or has since the last rebuild: the list may find another node by it
		// (a name several nodes had is one node's alone now, a name no node had names the renamed one); and the nodes whose
		// radial normals name such a name as their pivot: the pivot of a group is the node of that name, the nearest of them when
		// several have it, so the normals of the group are built from another node (the shapes that hold the mesh of such a node
		// as a LOD are built again with it)
		if (!m_RenamedNames.empty())
		{
			for (size_t i = 0; i < sceneNodes.AllNodes.size(); ++i)
			{
				CNodeImpl *n = dynamic_cast<CNodeImpl *>(sceneNodes.AllNodes[i]);
				const uint count = (uint)APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_LOD_NAME_COUNT, 0);
				for (uint l = 0; l < count && l < 10; ++l)
					if (m_RenamedNames.count(NLMISC::toLowerAscii(APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_LOD_NAME + l, ""))))
						affected.insert(sceneNodes.AllNodes[i]);
				for (int row = NLSCENEPROPS::RadialNormal28; row <= NLSCENEPROPS::RadialNormal31; ++row)
				{
					const std::string pivot = NODEPROPS::nodePropString(n, (NLSCENEPROPS::TNodeProp)row);
					if (pivot.empty() || !m_RenamedNames.count(NLMISC::toLowerAscii(pivot)))
						continue;
					affected.insert(sceneNodes.AllNodes[i]);
					const std::vector<const INode *> &listers = lodListers[sceneNodes.AllNodes[i]];
					affected.insert(listers.begin(), listers.end());
				}
			}
			m_RenamedNames.clear();
		}
		// the meshes a renamed node is a morph target of: the mesh build names a blend shape after its target node, so their
		// shapes have the blend shape under the name the node has now
		for (std::set<TSceneNodeId>::const_iterator it = renamedIds.begin(); it != renamedIds.end(); ++it)
		{
			const std::vector<TSceneNodeId> users = morphTargetUsers(document, *it);
			for (size_t u = 0; u < users.size(); ++u)
				if (users[u] != NoSceneNode && users[u] - 1 < m_SceneNodeObjects.size())
					affected.insert(m_SceneNodeObjects[users[u] - 1]);
		}
		std::map<const INode *, int> shapeOf;
		for (size_t s = 0; s < m_ShapeNodes.size(); ++s)
			shapeOf[m_ShapeNodes[s]] = (int)s;
		for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
		{
			INode *node = m_SceneNodeObjects[i];
			if (!node)
				continue;
			std::map<const INode *, int>::const_iterator shape = shapeOf.find(node);
			if (!buildsShape(*node, sceneNodes))
			{
				// a node that became a LOD of another is drawn by the shape of that node: its own shape is emptied, once
				if (shape != shapeOf.end() && shape->second < (int)current.size()
				    && (current[shape->second].Shape || current[shape->second].SkipReason != s_NoShapeOfItsOwn))
					gone.push_back(shape->second);
				m_NodeBuilds[i] = SNodeBuild();
				continue;
			}
			// what its last build gave (nothing: it was not built, as the LOD of another node or as a node the load did not
			// build)
			const bool built = m_NodeBuilds[i].Built || m_NodeBuilds[i].Skipped;
			if (shape != shapeOf.end())
			{
				// built again for its properties or its material, and when its last build was none of its own, whatever the
				// shape holds
				if (affected.count(node) || !built)
					indexSet.insert(shape->second);
			}
			else if (affected.count(node) || !built)
			{
				// a node without a shape in the document: one that gave none before, or was never built
				fresh.push_back(i);
			}
		}
		// the lights of the file follow the properties of a light (its switches, its group) and its name: the Lighting panel
		// shows them
		bool lights = false;
		for (size_t i = 0; i < request.NodeProps.size() && !lights; ++i)
		{
			const SSceneNode *s = document.sceneNode(request.NodeProps[i].first);
			lights = s && s->Kind == SceneNodeLight;
		}
		for (size_t i = 0; i < request.Renamed.size() && !lights; ++i)
		{
			const SSceneNode *s = document.sceneNode(request.Renamed[i]);
			lights = s && s->Kind == SceneNodeLight;
		}
		if (lights)
		{
			readFileLights();
			result.FileLightsChanged = true;
		}
	}
	// a shape whose node gives no shape of its own now (the LOD of another node) is not built for its materials: the shape of
	// that node shows it
	for (std::set<int>::iterator it = indexSet.begin(); it != indexSet.end();)
	{
		INode *node = *it >= 0 && *it < (int)m_ShapeNodes.size() ? m_ShapeNodes[*it] : nullptr;
		if (!node || !buildsShape(*node, sceneNodes))
			it = indexSet.erase(it);
		else
			++it;
	}

	std::vector<int> indices(indexSet.begin(), indexSet.end());
	for (size_t i = 0; i < indices.size(); ++i)
		options.OnlyNodes.push_back(m_ShapeNodes[indices[i]]);
	for (size_t i = 0; i < fresh.size(); ++i)
		options.OnlyNodes.push_back(m_SceneNodeObjects[fresh[i]]);
	MAXSHAPE::SSceneShapes shapes;
	// (no node to build: an empty list would be every node)
	if (!options.OnlyNodes.empty())
	{
		m_Building = &document;
		MAXSHAPE::buildSceneShapes(m_Scene, options, shapes);
		m_Building = nullptr;
	}
	// what each node built now gave, whatever the build was for: what the export makes of a node is read from it
	recordBuilds(shapes);
	// an edit of a material can change it too: a water without one of its maps gives no shape
	const bool buildsChanged = m_NodeBuilds != buildsBefore;

	// a built shape as document data (d: the shape as the document has it, or one with the name of its node)
	const auto fill = [this](SDocShape &d, const MAXSHAPE::SBuiltShape &b) {
		d.Shape = b.Shape;
		d.Role = shapeRoleOf(*b.Node, b.ExportedByShapeProcess);
		d.WorldMatrix = b.WorldMatrix;
		d.Skinned = b.Skinned;
		d.ClassName = MAXSHAPE::shapeClassName(b.Class);
		d.VertexColors = hasVertexColors(b.Shape);
		d.HasAnimation = b.HasDefaultAnimation && b.ExportedByShapeProcess;
		d.Materials.assign(shapeMaterialCount(b.Shape), NoNode);
		d.LodLevels = lodLevelsOf(b);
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
	};
	// the default animation of a shape whose node was built again for its properties or an assignment: whether it has one is a
	// property of the node, and the texture matrix tracks of an animated material are in it
	const auto animate = [this](size_t index, bool animated) {
		if (index >= m_ShapeAnimated.size() || index >= m_Animations.size() || !m_ShapeNodes[index])
			return;
		m_ShapeAnimated[index] = animated;
		m_Animations[index].clear();
		NL3D::CAnimation animation;
		if (!animated || MAXSHAPE::buildNodeAnimation(*m_ShapeNodes[index], animation) == 0)
			return;
		NLMISC::CMemStream stream(false);
		animation.serial(stream);
		m_Animations[index].assign(stream.buffer(), stream.buffer() + stream.length());
	};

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
			fill(d, b);
		}
		if (!built)
		{
			d.SkipReason = "no-shape";
			for (size_t s = 0; s < shapes.Skipped.size(); ++s)
				if (shapes.Skipped[s].Node == node)
					d.SkipReason = fromUtf8(shapes.Skipped[s].Reason);
		}
		if (described)
			animate((size_t)index, built && d.HasAnimation);
		updates.push_back(TShapeUpdate(index, d));
	}
	for (size_t i = 0; i < gone.size(); ++i)
	{
		// no content: it reads no material and shows none, until its node gives a shape of its own again
		SDocShape d = current[gone[i]];
		d.Shape = nullptr;
		d.SkipReason = s_NoShapeOfItsOwn;
		d.HasAnimation = false;
		d.VertexColors = false;
		d.Materials.clear();
		d.UsedNodes.clear();
		d.LodLevels.clear();
		animate((size_t)gone[i], false);
		updates.push_back(TShapeUpdate(gone[i], d));
	}
	// the nodes that had no shape in the document and give one now: new shapes at its end, as the load makes them
	PIPELINE::MAX::CSceneClassContainer *container = m_Scene.Scene->container();
	for (size_t i = 0; i < fresh.size(); ++i)
	{
		INode *node = m_SceneNodeObjects[fresh[i]];
		for (size_t s = 0; s < shapes.Shapes.size(); ++s)
		{
			const MAXSHAPE::SBuiltShape &b = shapes.Shapes[s];
			if (b.Node != node)
				continue;
			SDocShape d;
			d.Name = fromUtf8(b.NodeName);
			fill(d, b);
			uint32 storage = NoStorageIndex;
			if (!container->findStorageIndex(node, storage))
				storage = NoStorageIndex;
			m_ShapeNodes.push_back(node);
			m_ShapeNodeIndex.push_back(storage);
			m_ShapeAnimated.push_back(false);
			m_Animations.push_back(std::vector<uint8>());
			animate(m_ShapeNodes.size() - 1, d.HasAnimation);
			result.NewShapes.push_back(d);
			break;
		}
	}
	// a shape is named after its node: the shapes of a renamed node take its name (those built now, those emptied, the others)
	if (!renamedNodes.empty())
	{
		std::set<int> named;
		for (size_t u = 0; u < updates.size(); ++u)
		{
			const int index = updates[u].first;
			if (index < 0 || index >= (int)m_ShapeNodes.size() || !renamedNodes.count(m_ShapeNodes[index]))
				continue;
			updates[u].second.Name = fromUtf8(SCENELIB::nodeName(*m_ShapeNodes[index]));
			named.insert(index);
		}
		for (size_t s = 0; s < current.size() && s < m_ShapeNodes.size(); ++s)
		{
			if (!m_ShapeNodes[s] || !renamedNodes.count(m_ShapeNodes[s]) || named.count((int)s))
				continue;
			const QString name = fromUtf8(SCENELIB::nodeName(*m_ShapeNodes[s]));
			if (current[s].Name == name)
				continue;
			SDocShape d = current[s];
			d.Name = name;
			updates.push_back(TShapeUpdate((int)s, d));
		}
	}
	// what the zone export makes of the patch nodes follows the name of a patch: the direct zone process takes the number
	// of its zone from it, and each zone process leaves a patch out for its name
	if (patchRenamed)
		rereadZones(result);
	// what the export makes of the nodes now
	if (described || buildsChanged)
	{
		std::vector<SSceneNode> nodesNow;
		// the skeleton follows a rename: its root is the node named Bip01, its bones the nodes under it
		if (renamed)
			readSkeleton();
		// (a rename can make the shape of an instance another than the node's own)
		readInstances();
		// the references by name of the nodes, once for the description and the markers
		std::vector<NLSCENEPROPS::SNodeNameReference> refs;
		nodeNameReferences(refs);
		describeSceneNodes(nodesNow, refs);
		// what the load said of the skeleton, as it is now
		if (renamed)
		{
			const std::vector<SProblem> said = skeletonMessages(nodesNow);
			if (said != m_SkeletonMessages)
			{
				result.MessagesChanged = true;
				result.MessagesReplaced = m_SkeletonMessages;
				result.Messages = said;
				m_SkeletonMessages = said;
			}
		}
		for (size_t i = 0; i < nodesNow.size(); ++i)
		{
			const SSceneNode &now = nodesNow[i];
			const SSceneNode *had = document.sceneNode(now.Id);
			if (!had)
				continue;
			const bool sameExport = had->Export == now.Export && had->ExportText == now.ExportText && had->LodOf == now.LodOf && had->Lod == now.Lod;
			const bool sameRest = had->InstanceGroup == now.InstanceGroup && had->ShapeProcess == now.ShapeProcess && had->PropKinds == now.PropKinds
			    && had->Helpers == now.Helpers && had->HelperProblems == now.HelperProblems;
			if (!sameExport || !sameRest || had->Shapes != now.Shapes)
				result.SceneNodes.push_back(now);
		}
		// the markers follow the names and the properties as the nodes do: a name of a LOD list, of a bone scale reference or of a
		// radial pivot that finds another node now, or none, the instances of an instance group, and the multi-LOD shape a LOD list
		// gives now; read again for an edit that can change them alone
		bool markers = renamed || markersFollow(request.NodeProps);
		for (size_t i = 0; i < m_NodeBuilds.size() && i < buildsBefore.size() && !markers; ++i)
			markers = m_NodeBuilds[i].Built != buildsBefore[i].Built || m_NodeBuilds[i].MultiLod != buildsBefore[i].MultiLod;
		if (markers)
		{
			const std::vector<SSceneHelper> had = m_SceneHelpers;
			readSceneHelpers(refs);
			result.HelpersChanged = had != m_SceneHelpers;
		}
	}
	return RebuildDone;
}

// ---------------------------------------------------------------------------------------------
// The NeL properties of the nodes

PIPELINE::MAX::BUILTIN::CNodeImpl *CMaxBackend::writtenNode(TSceneNodeId id) const
{
	if (!m_Loaded || id == NoSceneNode || id > m_SceneNodeIndex.size() || m_SceneNodeIndex[id - 1] == NoStorageIndex)
		return nullptr;
	PIPELINE::MAX::CSceneClassContainer *container = m_Loaded->scene()->container();
	const uint32 index = m_SceneNodeIndex[id - 1];
	return index < container->storageObjectCount() ? dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(index)) : nullptr;
}

bool CMaxBackend::canEditNodeProp(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
    QString *reason) const
{
	(void)document;
	QString why;
	PIPELINE::MAX::BUILTIN::CNodeImpl *n = writtenNode(node);
	const NLSCENEPROPS::SNodePropDesc &d = NLSCENEPROPS::nodePropDesc(prop);
	if (!m_SaveUnavailable.isEmpty())
		why = m_SaveUnavailable;
	else if (!n)
		why = "The node is not an object of the file as it was loaded.";
	else if (!d.MaxSubId)
		why = QString("A .max file does not store '%1': the export finds the skeleton of a .max file by the name of its root, Bip01, and takes the "
		              "scale rule of a bone from its transform.")
		          .arg(nodePropLabel(prop));
	else
	{
		std::string err;
		if (!NODEPROPS::CMaxNodeProps(n).canSet(prop, value ? *value : NLSCENEPROPS::nodePropDefault(prop), err))
			why = fromUtf8(err);
	}
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

bool CMaxBackend::nodePropEdit(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop, const NLSCENEPROPS::CPropValue *value,
    std::vector<std::pair<NLSCENEPROPS::TNodeProp, SNodePropState>> &after, uint *replaced, QString *reason) const
{
	after.clear();
	if (replaced)
		*replaced = 0;
	if (!canEditNodeProp(document, node, prop, value, reason))
		return false;
	// the edit as the writer makes it, on the node a save writes from; read back, then taken out again
	NODEPROPS::CMaxNodeProps props(writtenNode(node));
	std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry> before;
	props.storedEntries(prop, before);
	std::string why;
	uint count = 0;
	bool ok = value ? props.set(prop, *value, why, &count) : props.erase(prop, why);
	if (ok)
	{
		const std::vector<NLSCENEPROPS::TNodeProp> group = entryGroup(prop);
		for (size_t i = 0; i < group.size(); ++i)
		{
			NLSCENEPROPS::CPropValue stored;
			after.push_back(std::make_pair(group[i], props.stored(group[i], stored) ? SNodePropState(stored) : SNodePropState()));
		}
	}
	std::string back;
	if (!props.restoreEntries(before, back))
	{
		// the node no longer holds what the document has: the edit is refused, and a save says so
		ok = false;
		why = "the entry could not be put back after the edit was tried (" + back + ")";
		const QString line = QString("Node %1: %2.").arg(node).arg(fromUtf8(why));
		if (!m_PropErrors.contains(line))
			m_PropErrors << line;
	}
	if (ok)
	{
		if (replaced)
			*replaced = count;
		return true;
	}
	after.clear();
	if (reason)
		*reason = fromUtf8(why);
	return false;
}

namespace {

/// The names of the materials a node shows (its material, and the sub-materials of a Multi/Sub-Object at any depth) whose
/// texture the default animation of a node moves (SHAPEANIM::buildNodeAnim with Export animated materials): a NeL Material that
/// exports its texture matrix, with keys on an offset, a tiling or the W angle of the map of an enabled slot, as edited
void textureAnimatedMaterials(const CDocument &document, TNodeId id, QStringList &names, std::set<TNodeId> &seen)
{
	const CMaterialNode *material = id != NoNode && seen.insert(id).second ? document.node(id) : nullptr;
	if (!material)
		return;
	if (material->kind() == NodeMultiSub)
	{
		for (const SSubSlot &sub : material->subSlots())
			textureAnimatedMaterials(document, sub.Child, names, seen);
		return;
	}
	if (material->kind() != NodeNel || !material->params().bExportTextureMatrix)
		return;
	for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
	{
		const NLMTL::CTextureSlot &slot = material->params().Slots[s];
		for (uint c = 0; c < NLMTL::NumTexMatCoords && slot.Enabled; ++c)
		{
			// (keys of a Linear or Bezier Float controller, which the default animation takes)
			const NLMTL::CParamTrack &track = slot.Tracks[c];
			if (track.Keys.empty() || (track.Interpolation != NLMTL::CParamTrack::Linear && track.Interpolation != NLMTL::CParamTrack::Bezier))
				continue;
			names << QString("'%1'").arg(material->name());
			return;
		}
	}
}

/// Of those a LOD node shows, the ones whose texture stays still in the export: the default animation of a multi-LOD shape is the
/// one of the node with the LOD list (SHAPEANIM::buildNodeAnim, which the shape process writes for that node alone), with the tracks
/// of the materials that node shows, by their names; a material of the level whose name none of those has gets no track
QStringList stillLodMaterials(const CDocument &document, const SSceneNode &lod)
{
	QStringList still;
	const SSceneNode *lister = (lod.Export & ExportLod) ? document.sceneNode(lod.LodOf) : nullptr;
	if (!lister)
		return still;
	QStringList own, listed;
	std::set<TNodeId> seenOwn, seenListed;
	textureAnimatedMaterials(document, lod.Material, own, seenOwn);
	textureAnimatedMaterials(document, lister->Material, listed, seenListed);
	for (const QString &name : own)
		if (!listed.contains(name))
			still << name;
	return still;
}

} // namespace

QString CMaxBackend::nodePropNote(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const
{
	// a level of a multi-LOD shape: the shape process animates that shape from the node with the LOD list alone
	const SSceneNode *s = document.sceneNode(node);
	if (prop != NLSCENEPROPS::AnimatedMaterials || !s || !(s->Export & ExportLod))
		return QString();
	const QStringList still = stillLodMaterials(document, *s);
	if (still.isEmpty())
		return QString();
	const QString lister = document.sceneNode(s->LodOf)->Name;
	return QString("This node is a level of the multi-LOD shape of '%1': the shape process reads Export animated materials on '%1' alone, and the "
	               "default animation of that shape holds the tracks of the materials '%1' shows, by their names. The texture animation of %2 does not "
	               "play on this level, whatever this switch says: no material of '%1' has %3 name. For it to play, '%1' shows a material of that name "
	               "(in a Multi/Sub-Object).")
	    .arg(lister, wordList(still), still.size() == 1 ? QString("its") : QString("their"));
}

std::string CMaxBackend::placementAnimationNote(const CDocument &document, TNodeId material, const NLMTL::CMaterialParams &params, bool turn) const
{
	const std::string note = maxPlacementAnimationNoteAt(params, turn, timeOfScene(m_Scene).toUtf8().constData());
	// (a turn, and a material without a texture matrix, move nowhere: said already)
	const CMaterialNode *m = document.node(material);
	if (turn || params.Kind != NLMTL::MaterialNel || !params.bExportTextureMatrix || !m)
		return note;
	// the levels of a multi-LOD shape that show the material, where it does not move
	const QString name = QString("'%1'").arg(m->name());
	QStringList levels;
	for (TSceneNodeId id : document.sceneNodeIds())
	{
		const SSceneNode *s = document.sceneNode(id);
		if (s && stillLodMaterials(document, *s).contains(name))
			levels << QString("'%1' (a level of the multi-LOD shape of '%2')").arg(s->Name, document.sceneNode(s->LodOf)->Name);
	}
	if (levels.isEmpty())
		return note;
	const QString still = QString(" On %1 the texture does not move either: the default animation of a multi-LOD shape holds the tracks of the materials the "
	                              "node with the LOD list shows, by their names, and none of them has this name.")
	                          .arg(wordList(levels));
	return note + std::string(still.toUtf8().constData());
}

QString CMaxBackend::nodePropConsequence(const CDocument &document, TSceneNodeId node, NLSCENEPROPS::TNodeProp prop) const
{
	using namespace NLSCENEPROPS;
	const SSceneNode *s = document.sceneNode(node);
	const CNodePropValues *rows = document.nodeProps(node);
	// (a node that gives no shape of the shape process has no animated material to play)
	if (prop != AnimatedMaterials || !s || !rows || !(s->Export & ExportShape))
		return QString();
	QStringList names;
	std::set<TNodeId> seen;
	textureAnimatedMaterials(document, s->Material, names, seen);
	if (names.isEmpty())
		return QString();
	const QString animation = QString("The texture animation of %1").arg(wordList(names));
	if (!rows->value(AnimatedMaterials).asBool())
		return QString("%1 does not play on this node until Export animated materials is on: the shape process writes the tracks of the texture "
		               "matrix of a material into the animation of a node with this switch alone. Until then the texture stays at its value at %2.")
		    .arg(animation, timeOfScene(m_Scene));
	// the shape process writes the animation of a node with Allow automatic animation that is not flagged not to export nor a collision
	// mesh (SHAPEANIM::isAnimToBeExported)
	QString why;
	if (!rows->value(AutomaticAnimation).asBool())
		why = "Allow automatic animation is off";
	else if (rows->value(DontExport).asBool())
		why = "the node is flagged not to export";
	else if (rows->value(Collision).asBool() || rows->value(CollisionExterior).asBool())
		why = "the node is a collision mesh";
	if (why.isEmpty())
		return QString();
	return QString("%1 does not play on this node: %2, so the shape process writes no animation of it, and the texture stays at its value at %3.")
	    .arg(animation, why, timeOfScene(m_Scene));
}

void CMaxBackend::nodePropsChanged(const CDocument &document, const std::vector<TNodePropRef> &changed)
{
	static const CNodePropValues s_None;
	// each entry once, by the first of the properties it holds
	std::set<TEntryKey> entries;
	for (size_t i = 0; i < changed.size(); ++i)
		entries.insert(TEntryKey(changed[i].first, entryGroup(changed[i].second)[0]));
	for (std::set<TEntryKey>::const_iterator it = entries.begin(); it != entries.end(); ++it)
	{
		const TSceneNodeId id = it->first;
		PIPELINE::MAX::BUILTIN::CNodeImpl *n = writtenNode(id);
		const CNodePropValues *now = document.nodeProps(id);
		if (!n || !now)
		{
			m_PropErrors << QString("Node %1 is not an object of the file as it was loaded: its properties are not written.").arg(id);
			continue;
		}
		NODEPROPS::CMaxNodeProps props(n);
		// the entry as the file was loaded, kept the first time it is touched
		if (!m_LoadedEntries.count(*it))
			props.storedEntries(it->second, m_LoadedEntries[*it]);
		const CNodePropValues &loaded = id - 1 < m_LoadedProps.size() ? m_LoadedProps[id - 1] : s_None;
		const std::vector<NLSCENEPROPS::TNodeProp> group = entryGroup(it->second);
		bool asLoaded = true;
		for (size_t g = 0; g < group.size(); ++g)
			asLoaded = asLoaded && now->state(group[g]) == loaded.state(group[g]);
		std::string why;
		bool ok = true;
		if (asLoaded)
		{
			// every property of the entry is as the file had it: the bytes of the file
			ok = props.restoreEntries(m_LoadedEntries[*it], why);
		}
		else
		{
			for (size_t g = 0; ok && g < group.size(); ++g)
			{
				const SNodePropState target = now->state(group[g]);
				NLSCENEPROPS::CPropValue stored;
				const bool has = props.stored(group[g], stored);
				if (target.Stored)
				{
					if (!has || stored != target.Value)
						ok = props.set(group[g], target.Value, why);
				}
				else if (props.hasEntry(group[g]))
				{
					ok = props.erase(group[g], why);
				}
			}
		}
		if (!ok)
		{
			const SSceneNode *s = document.sceneNode(id);
			m_PropErrors << QString("'%1' of node '%2' could not be brought in step with the edits: %3.")
			                    .arg(nodePropLabel(it->second), s ? s->Name : QString::number(id), fromUtf8(why));
			nlwarning("Material editor: '%s': the entry of '%s' of node %u is not in step with the document: %s", toUtf8(m_Context.Path).c_str(),
			    NLSCENEPROPS::nodePropDesc(it->second).Key, (uint)id, why.c_str());
		}
		m_ScenePropsPending.insert(*it);
	}
}

bool CMaxBackend::canRenameNode(const CDocument &document, TSceneNodeId node, const QString *name, QString *reason) const
{
	QString why;
	PIPELINE::MAX::BUILTIN::CNodeImpl *n = writtenNode(node);
	const SSceneNode *s = document.sceneNode(node);
	std::string err;
	if (!m_SaveUnavailable.isEmpty())
		why = m_SaveUnavailable;
	else if (!n)
		why = "The node is not an object of the file as it was loaded.";
	else if (!(name ? n->canSetUserName(toUtf8(*name), err) : n->userNameWritable(err)))
		why = QString("The name of '%1' cannot be written into the file: %2.").arg(s ? s->Name : QString::number(node), fromUtf8(err));
	if (why.isEmpty())
		return true;
	if (reason)
		*reason = why;
	return false;
}

void CMaxBackend::nodeNamesChanged(const CDocument &document, const std::vector<TSceneNodeId> &nodes)
{
	for (TSceneNodeId id : nodes)
	{
		PIPELINE::MAX::BUILTIN::CNodeImpl *n = writtenNode(id);
		const SSceneNode *s = document.sceneNode(id);
		if (!n || !s)
		{
			m_PropErrors << QString("Node %1 is not an object of the file as it was loaded: its name is not written.").arg(id);
			continue;
		}
		const std::string had = SCENELIB::nodeName(*n);
		const std::string now = toUtf8(s->Name);
		std::string why;
		if (!hasName(*n, s->Name) && !putName(*n, id, s->Name, why))
		{
			m_PropErrors << QString("The name '%1' of node %2 could not be brought in step with the edits: %3.").arg(s->Name, QString::number(id), fromUtf8(why));
			nlwarning("Material editor: '%s': the name of node %u is not in step with the document: %s", toUtf8(m_Context.Path).c_str(), (uint)id, why.c_str());
			continue;
		}
		// the names a LOD list may find another node by now, for the shapes of the next rebuild
		m_RenamedNames.insert(NLMISC::toLowerAscii(had));
		m_RenamedNames.insert(NLMISC::toLowerAscii(now));
		m_SceneNamesPending.insert(id);
	}
}

bool CMaxBackend::hasName(PIPELINE::MAX::BUILTIN::CNodeImpl &node, const QString &name)
{
	return fromUtf8(SCENELIB::nodeName(node)) == name;
}

bool CMaxBackend::putName(PIPELINE::MAX::BUILTIN::CNodeImpl &node, TSceneNodeId id, const QString &name, std::string &why) const
{
	// the name the document shows for a stored name that is no text: the code units of the file, which no text gives
	std::map<TSceneNodeId, std::pair<QString, ucstring>>::const_iterator stored = m_NameUnits.find(id);
	if (stored != m_NameUnits.end() && stored->second.first == name)
		return node.setUserNameUnits(stored->second.second, why);
	return node.setUserName(toUtf8(name), why);
}

std::vector<TSceneNodeId> CMaxBackend::morphTargetUsers(const CDocument &document, TSceneNodeId node) const
{
	(void)document;
	using PIPELINE::MAX::BUILTIN::CReferenceMaker;
	// The morph modifier of each node, as the exports find it, and its targets (MAXSCENE::morpherOf, morphTarget: the mesh
	// build names a blend shape after its target node, the animation builds name its track so)
	std::vector<TSceneNodeId> users;
	const INode *target = node != NoSceneNode && node - 1 < m_SceneNodeObjects.size() ? m_SceneNodeObjects[node - 1] : nullptr;
	if (!target)
		return users;
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		INode *user = m_SceneNodeObjects[i];
		// (the Morpher of a node whose object shows one of another file names nodes of that file for its targets)
		CReferenceMaker *morpher = user ? MAXSCENE::morpherOf(*user) : nullptr;
		bool uses = false;
		for (uint t = 0; morpher && t < MAXSCENE::MorpherChannels && !uses; ++t)
			uses = MAXSCENE::morphTarget(*morpher, t) == target;
		if (uses)
			users.push_back((TSceneNodeId)i + 1);
	}
	return users;
}

void CMaxBackend::rereadZones(SRebuildResult &result)
{
	// (what the evaluation of the patches substitutes was said with the load)
	CZoneEvalMessages evalMessages;
	CZoneEvalScope evalScope(&evalMessages);
	SZoneRun run;
	runZoneExport(*m_Scene.Scene, run);
	std::map<const INode *, SZoneExport> exports;
	std::vector<SProblem> messages;
	result.Zones.clear();
	result.LigoCells.clear();
	describeZones(run, result.Zones, result.LigoCells, exports, messages);
	m_ZoneExportOfPlace.clear();
	for (size_t i = 0; i < m_SceneNodeObjects.size(); ++i)
	{
		std::map<const INode *, SZoneExport>::const_iterator zone = exports.find(m_SceneNodeObjects[i]);
		if (zone == exports.end())
			continue;
		m_ZoneExportOfPlace[i] = zone->second;
		result.Zones[zone->second.Zone].SceneNode = (TSceneNodeId)i + 1;
	}
	result.ZonesRead = true;
}

bool CMaxBackend::zoneExportWithName(const CDocument &document, TSceneNodeId node, const QString &name, SZoneExportByName &zones, QString *reason) const
{
	using PIPELINE::MAX::BUILTIN::CNodeImpl;
	zones = SZoneExportByName();
	const SSceneNode *s = document.sceneNode(node);
	CNodeImpl *n = writtenNode(node);
	// (a node that is no patch is nothing to the zone export under any name)
	if (!s || s->Kind != SceneNodePatch || !n || !m_Loaded)
		return true;
	// the export as it is with the names of the document, then with the node of the file as loaded under the other name,
	// which is given its own again
	CZoneEvalMessages evalMessages;
	CZoneEvalScope evalScope(&evalMessages);
	SZoneRun now, then;
	runZoneExport(*m_Loaded->scene(), now);
	const ucstring had = n->userName();
	std::string why;
	if (!n->setUserName(toUtf8(name), why))
	{
		if (reason)
			*reason = QString("The name of '%1' cannot be written into the file: %2.").arg(s->Name, fromUtf8(why));
		return false;
	}
	runZoneExport(*m_Loaded->scene(), then);
	if (!n->setUserNameUnits(had, why))
	{
		// the node no longer has the name the document gives it: the rename is refused, and a save says so
		const QString line = QString("The name of '%1' could not be put back in the file as loaded, after the zone export was asked what it makes of "
		                             "the name '%2': %3. The file is not saved in this state: revert it, or load it again.")
		                         .arg(s->Name, name, fromUtf8(why));
		if (!m_PropErrors.contains(line))
			m_PropErrors << line;
		if (reason)
			*reason = line;
		return false;
	}
	// the zones each run writes, by the nodes of the document
	std::map<const CNodeImpl *, TSceneNodeId> idOf;
	for (size_t i = 0; i < m_SceneNodeIndex.size(); ++i)
		if (const CNodeImpl *written = writtenNode((TSceneNodeId)i + 1))
			idOf[written] = (TSceneNodeId)i + 1;
	const auto writes = [&idOf](const SZoneRun &run, std::vector<SZoneWritten> &out) {
		for (const MAXZONE::SExportedZone &zone : run.Exported)
		{
			SZoneWritten w;
			std::map<const CNodeImpl *, TSceneNodeId>::const_iterator id = idOf.find(zone.Node);
			w.Node = id != idOf.end() ? id->second : NoSceneNode;
			if (zone.Ligo)
			{
				w.Brick = fromUtf8(zone.Name);
			}
			else
			{
				std::string cell;
				NL3D::CLandscape::buildZoneName(zone.ZoneId, cell);
				w.ZoneId = zone.ZoneId;
				w.Cell = fromUtf8(cell);
			}
			out.push_back(w);
		}
	};
	writes(now, zones.Now);
	writes(then, zones.Then);
	for (const std::string &line : then.Messages)
		if (std::find(now.Messages.begin(), now.Messages.end(), line) == now.Messages.end())
			zones.Says << zoneExportMessage(line).Text;
	return true;
}

void CMaxBackend::collectChanges(const CDocument &document, CMaxMaterialWriter &writer, bool apply, QStringList &problems, SSaveNotes &notes,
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
		{
			// a Standard material made a NeL Material is one the file as loaded holds the conversion of
			if (!(conversionOf(ids[i]) && loaded->second.Kind == NodeStandard && n->kind() == NodeNel))
				problems << QString("'%1' was converted to another kind of material: that is not available for .max files.").arg(n->name());
		}
		else if (conversionOf(ids[i]))
			problems << inconsistentState(QString("'%1' is a Standard material in the document and a NeL Material in the editor's copy of the file").arg(n->name()));
		else if (loaded->second.SubSlots != n->subSlots())
			problems << QString("The sub-materials of '%1' were added, removed or moved: that is not available for .max files.").arg(n->name());
	}
	for (std::map<TNodeId, SLoadedNode>::const_iterator it = m_LoadedNodes.begin(); it != m_LoadedNodes.end(); ++it)
		if (!document.node(it->first))
			problems << QString("'%1' was removed: removing materials from a .max file is not available.").arg(it->second.Name);

	// Values
	std::vector<std::string> wp;
	SWriteNotes wn;
	for (size_t i = 0; i < ids.size(); ++i)
	{
		const CMaterialNode *n = document.node(ids[i]);
		std::map<TNodeId, uint32>::const_iterator si = m_StorageOf.find(ids[i]);
		std::map<TNodeId, SLoadedNode>::const_iterator loaded = m_LoadedNodes.find(ids[i]);
		if (si == m_StorageOf.end() || loaded == m_LoadedNodes.end() || (loaded->second.Kind != n->kind() && !conversionOf(ids[i])))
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
		else if (n->kind() == NodeStandard && n->readOnlyReason().isEmpty())
		{
			// a Standard material edited in place: its name, and the values and maps the export reads of it
			const NLMTL::CMaterialParams &params = ids[i] == overrideId && overrideParams ? *overrideParams : n->params();
			if (n->name() != loaded->second.Name)
				writer.writeName(si->second, toUtf8(n->name()), apply, wp);
			NLMTL::CMaterialParams file = params;
			std::string err;
			if (!writer.standardValues(si->second, file, err))
			{
				wp.push_back("material '" + toUtf8(n->name()) + "': " + err);
				continue;
			}
			if (!CMaxMaterialWriter::standardDifferences(file, params).empty())
				writer.writeStandard(si->second, params, apply, wp, wn);
		}
		else if (n->name() != loaded->second.Name)
		{
			if (n->kind() == NodeMultiSub)
				writer.writeName(si->second, toUtf8(n->name()), apply, wp);
			else
				wp.push_back("material '" + toUtf8(loaded->second.Name) + "': only NeL Materials, Standard materials and Multi/Sub-Objects are renamed here");
		}
	}
	// The materials of the nodes, against the file as loaded
	std::set<uint32> assigned, takenOff, onNodes;
	for (size_t i = 0; i < m_SceneNodeIndex.size() && i < m_LoadedAssignment.size(); ++i)
	{
		const SSceneNode *s = document.sceneNode((TSceneNodeId)i + 1);
		uint32 now = NoStorageIndex;
		if (s && s->Material != NoNode && storageIndex(s->Material, now))
			onNodes.insert(now);
		if (!s || s->Material == m_LoadedAssignment[i])
			continue;
		uint32 material = NoStorageIndex;
		if (s->Material != NoNode && !storageIndex(s->Material, material))
		{
			wp.push_back("node '" + toUtf8(s->Name) + "': its material is not one the file was loaded with");
			continue;
		}
		if (writer.writeNodeMaterial(m_SceneNodeIndex[i], material, apply, wp) && material != NoStorageIndex)
			assigned.insert(material);
		uint32 before;
		if (m_LoadedAssignment[i] != NoNode && storageIndex(m_LoadedAssignment[i], before))
			takenOff.insert(before);
	}
	// The scene's material library is not edited: what the file holds after the save, in words
	for (std::set<uint32>::const_iterator it = assigned.begin(); it != assigned.end(); ++it)
		if (!writer.libraryHolds(*it))
			wn.Information.push_back("material '" + writer.materialName(*it) + "': the material is on the node; the scene's material library was not changed (it does not "
			                                                                   "list this material)");
	for (std::set<uint32>::const_iterator it = takenOff.begin(); it != takenOff.end(); ++it)
		if (!onNodes.count(*it) && writer.libraryHolds(*it))
			wn.Information.push_back("material '" + writer.materialName(*it) + "': it is on no node now; the scene's material library was not changed and still lists it, "
			                                                                   "so the file keeps it");
	for (size_t i = 0; i < wp.size(); ++i)
		problems << fromUtf8(wp[i]);
	for (const std::string &line : wn.Warnings)
		notes.Warnings << fromUtf8(line);
	for (const std::string &line : wn.Information)
		notes.Information << fromUtf8(line);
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

namespace {

/// When a backup was written, for the notes of a save and the Overwrite action
QString backupTime(const QString &path)
{
	return QString("written %1").arg(QFileInfo(path).lastModified().toString("yyyy-MM-dd hh:mm"));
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
		error = QString("'%1' was not saved: another file is loading in the background, or the lightmap preview is reading the scene. "
		                "Save again when it is done (the status bar says when).")
		            .arg(m_Context.Path);
		return false;
	}
	return saveLocked(document, overwriteChanged, error);
}

bool CMaxBackend::saveLocked(const CDocument &document, bool overwriteChanged, QString &error)
{
	m_Written.clear();
	m_SaveNotes.clear();
	m_ThumbnailNote.clear();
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
		error = QString("'%1' changed on disk since it was loaded or saved: another program wrote it. Reload it to see that version (your edits "
		                "are lost then), or overwrite it: your edits are then applied to the file as it was loaded and replace the "
		                "other program's version.")
		            .arg(m_Context.Path);
		return false;
	}
	// the user chose to write over a version another program wrote
	const bool replacedOther = overwriteChanged && disk != m_DiskImage;

	// A load of its own: the file as it was loaded, with every change of the document
	PIPELINE::MAX::CMaxDocument fresh;
	if (!fresh.loadImage(path, m_LoadedImage, err, true))
	{
		error = QString("Saving '%1' failed: the file as it was loaded cannot be read again: %2.").arg(m_Context.Path, fromUtf8(err));
		return false;
	}
	// The conversions in effect, in the order they were made and each as the file as loaded took it: the objects of a
	// converted material are then at the storage indexes the document's materials are written by. Their values follow
	// with those of every other NeL Material
	if (!m_StructureErrors.isEmpty() || !m_SceneStructureError.isEmpty())
	{
		error = QString("Nothing was written: %1").arg(m_StructureErrors.isEmpty() ? m_SceneStructureError : m_StructureErrors.join("\n"));
		return false;
	}
	for (size_t i = 0; i < m_Conversions.size(); ++i)
	{
		QString why;
		// (this parse is dropped with the save: whatever it is left with goes with it)
		bool asBefore = true;
		if (makeConversion(fresh.scene(), fresh.classDirectory(), fresh.config(), m_Conversions[i], 2, why, asBefore))
			continue;
		const CMaterialNode *n = document.node(m_Conversions[i].Material);
		error = QString("Nothing was written: %1")
		            .arg(inconsistentState(QString("the file as it was loaded does not take the conversion of '%1' as it took it when the conversion was made (%2)")
		                    .arg(n ? n->name() : QString::number(m_Conversions[i].Material), why)));
		return false;
	}
	QStringList problems;
	SSaveNotes notes;
	{
		readAtFrame0Where(m_Context, fresh.scene());
		CMaxMaterialWriter writer(fresh);
		collectChanges(document, writer, false, problems, notes);
		if (problems.isEmpty())
		{
			notes.clear();
			collectChanges(document, writer, true, problems, notes);
		}
	}
	// the name each node has in the file this save writes, by its code units: the read-back holds them against the file
	std::vector<ucstring> savedNames;
	// The NeL properties of the nodes: every entry the edits touched, as the nodes of the file as loaded hold it now
	// (an entry whose properties are all as loaded has the bytes of the file again)
	if (problems.isEmpty())
	{
		problems << m_PropErrors;
		PIPELINE::MAX::CSceneClassContainer *container = fresh.scene()->container();
		for (std::map<TEntryKey, std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry>>::const_iterator it = m_LoadedEntries.begin(); it != m_LoadedEntries.end(); ++it)
		{
			const TSceneNodeId id = it->first.first;
			PIPELINE::MAX::BUILTIN::CNodeImpl *from = writtenNode(id);
			const uint32 index = from ? m_SceneNodeIndex[id - 1] : NoStorageIndex;
			PIPELINE::MAX::BUILTIN::CNodeImpl *to = from && index < container->storageObjectCount()
			    ? dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(index))
			    : nullptr;
			std::string why;
			std::vector<NODEPROPS::CMaxNodeProps::SStoredEntry> entries;
			if (!from || !to)
				why = "the node is not an object of the file as it was loaded";
			else
			{
				NODEPROPS::CMaxNodeProps(from).storedEntries(it->first.second, entries);
				if (NODEPROPS::CMaxNodeProps(to).restoreEntries(entries, why))
					why.clear();
				else if (why.empty())
					why = "the entry was not written";
			}
			if (!why.empty())
			{
				const SSceneNode *s = document.sceneNode(id);
				problems << QString("node '%1': '%2' cannot be written: %3").arg(s ? s->Name : QString::number(id), nodePropLabel(it->first.second), fromUtf8(why));
			}
		}
		// The names of the nodes: that of every node the document names otherwise than the file as loaded does (a name put
		// back is the file's). No other name is written: a stored name that is no text, which the document shows as it
		// reads, stays as it is stored
		savedNames.assign(m_SceneNodeIndex.size(), ucstring());
		for (size_t i = 0; i < m_SceneNodeIndex.size(); ++i)
		{
			const SSceneNode *s = document.sceneNode((TSceneNodeId)i + 1);
			PIPELINE::MAX::BUILTIN::CNodeImpl *to = s && m_SceneNodeIndex[i] < container->storageObjectCount()
			    ? dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(m_SceneNodeIndex[i]))
			    : nullptr;
			if (!to)
				continue;
			std::string why;
			if (!hasName(*to, s->Name) && !putName(*to, (TSceneNodeId)i + 1, s->Name, why))
				problems << QString("node '%1': its name cannot be written: %2").arg(s->Name, fromUtf8(why));
			savedNames[i] = to->userName();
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
	// The thumbnail: a picture of the scene from the view, of the size the file's has (the program's default for a file
	// without one), in place of the one the modelling program left; without a picture it stays as it is, and the note
	// says why
	{
		const std::vector<uint8> *stored = fresh.stream("\05SummaryInformation");
		uint width = PIPELINE::MAX::DefaultThumbnailWidth, height = PIPELINE::MAX::DefaultThumbnailHeight;
		std::string sizeWhy;
		if (stored && !stored->empty() && !PIPELINE::MAX::summaryThumbnailSize(*stored, width, height, sizeWhy))
		{
			width = PIPELINE::MAX::DefaultThumbnailWidth;
			height = PIPELINE::MAX::DefaultThumbnailHeight;
		}
		std::vector<uint8> rgb;
		QString why;
		const TThumbnailSource &source = document.thumbnailSource();
		if (!source)
			m_ThumbnailNote = "the thumbnail of the file was kept as it was: there is no view of the scene to take a picture from";
		else if (!source(width, height, rgb, why))
			m_ThumbnailNote = QString("the thumbnail of the file was kept as it was: the view gave no picture (%1)").arg(why);
		else
		{
			std::vector<uint8> summary = stored ? *stored : std::vector<uint8>();
			std::string thumbError;
			if (PIPELINE::MAX::setSummaryThumbnail(summary, width, height, rgb, thumbError))
				options.ReplaceStreams.push_back(PIPELINE::MAX::CMaxDocument::TStream("\05SummaryInformation", summary));
			else
				m_ThumbnailNote = QString("the thumbnail of the file was kept as it was: %1").arg(fromUtf8(thumbError));
		}
	}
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
	// (with the definitions of the scripted classes when a conversion is held against the one the file stores)
	if (!saved.load(path, err, !m_Conversions.empty()))
	{
		differences << QString("the saved file does not load: %1").arg(fromUtf8(err));
	}
	else
	{
		PIPELINE::MAX::CSceneClassContainer *container = saved.scene()->container();
		// every conversion: at the storage index of the material there is a NeL Material of the script version the editor
		// writes, over its Standard material, with the blocks of the definition the saved file stores
		for (size_t i = 0; i < m_Conversions.size(); ++i)
		{
			using PIPELINE::MAX::BUILTIN::CNelMaterial;
			const CMaterialNode *n = document.node(m_Conversions[i].Material);
			const QString name = n ? n->name() : QString::number(m_Conversions[i].Material);
			CNelMaterial::SOver found;
			std::string why;
			PIPELINE::MAX::SScriptClassDef def;
			if (!CNelMaterial::findOver(saved.scene(), m_Conversions[i].Record, found, why))
				differences << QString("'%1': %2").arg(name, fromUtf8(why));
			else if (!found.Material->hasScriptVersion() || found.Material->scriptVersion() != CNelMaterial::Version14
			    || found.Material->blockCount() != CNelMaterial::Version14Blocks)
				differences << QString("'%1': the NeL Material does not read back as one of version %2 of the script with its %3 blocks")
				                   .arg(name)
				                   .arg(CNelMaterial::Version14)
				                   .arg(CNelMaterial::Version14Blocks);
			else if (!saved.config() || !CNelMaterial::definition(*saved.config(), def, why) || !found.Material->checkBlocks(def, why))
				differences << QString("'%1': the NeL Material does not match the definition of the script the saved file stores: %2")
				                   .arg(name, why.empty() ? QString("the definitions of the file were not read") : fromUtf8(why));
		}
		const std::vector<TNodeId> ids = document.nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
		{
			const CMaterialNode *n = document.node(ids[i]);
			std::map<TNodeId, uint32>::const_iterator si = m_StorageOf.find(ids[i]);
			CSceneClass *sc = si != m_StorageOf.end() && si->second < container->storageObjectCount() ? container->getByStorageIndex(si->second) : nullptr;
			if (!sc)
			{
				differences << QString("'%1': the material is missing from the saved file").arg(n->name());
				continue;
			}
			if (fromUtf8(MATBUILD::materialName(sc)) != n->name())
				differences << QString("'%1': the name reads back as '%2'").arg(n->name(), fromUtf8(MATBUILD::materialName(sc)));
			if (n->kind() == NodeStandard && n->readOnlyReason().isEmpty())
			{
				// a Standard material edited in place reads back with the values and the maps of the document
				const PIPELINE::MAX::BUILTIN::CStdMat2 *standard = dynamic_cast<const PIPELINE::MAX::BUILTIN::CStdMat2 *>(sc);
				NLMTL::CMaterialParams read = n->params();
				if (standard)
				{
					CMaxMaterialWriter::readStandardValues(standard, read);
					CMaxMaterialWriter::readStandardMaps(standard, read);
				}
				const std::vector<std::string> d = standard ? CMaxMaterialWriter::standardDifferences(read, n->params()) : std::vector<std::string>(1, "the material");
				for (size_t k = 0; k < d.size(); ++k)
					differences << QString("'%1': %2 does not read back as it was written").arg(n->name(), fromUtf8(d[k]));
				continue;
			}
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
			// ... and what the save wrote beside the parameters: the file and the crop of a slot go into the copies of its
			// Bitmap that the Standard material under the NeL Material shows, which the extraction does not read
			NLMTL::CMaterialParams loaded;
			std::string ignored;
			if (m_LoadedWriter && m_LoadedWriter->fileParams(si->second, loaded, ignored))
			{
				const CMaxMaterialWriter savedWriter(saved);
				d = savedWriter.copyDifferences(si->second, loaded, n->params());
				for (size_t k = 0; k < d.size(); ++k)
					differences << QString("'%1': %2").arg(n->name(), fromUtf8(d[k]));
			}
		}
		// every node has the material of the document, as the exporter reads it
		const std::map<uint32, uint32> assignments = assignmentsByIndex(document);
		for (std::map<uint32, uint32>::const_iterator it = assignments.begin(); it != assignments.end(); ++it)
		{
			INode *node = it->first < container->storageObjectCount() ? dynamic_cast<INode *>(container->getByStorageIndex(it->first)) : nullptr;
			if (!node)
			{
				differences << QString("a node is missing from the saved file (storage index %1)").arg(it->first);
				continue;
			}
			CSceneClass *read = SCENELIB::materialOf(*node);
			uint32 readIndex = NoStorageIndex;
			if (read && !container->findStorageIndex(read, readIndex))
				readIndex = NoStorageIndex - 1;
			if (readIndex != it->second)
				differences << QString("node '%1': its material reads back as %2, not %3")
				                   .arg(fromUtf8(SCENELIB::nodeName(*node)), read ? fromUtf8(MATBUILD::materialName(read)) : QString("none"),
				                       it->second == NoStorageIndex ? QString("none") : QString("storage index %1").arg(it->second));
		}
		// every node stores the NeL properties of the document, as the exporters read them: every row of every node
		for (size_t i = 0; i < m_SceneNodeIndex.size(); ++i)
		{
			const TSceneNodeId id = (TSceneNodeId)i + 1;
			const CNodePropValues *now = document.nodeProps(id);
			if (!now)
				continue;
			PIPELINE::MAX::BUILTIN::CNodeImpl *node = m_SceneNodeIndex[i] < container->storageObjectCount()
			    ? dynamic_cast<PIPELINE::MAX::BUILTIN::CNodeImpl *>(container->getByStorageIndex(m_SceneNodeIndex[i]))
			    : nullptr;
			if (!node)
			{
				differences << QString("node '%1' is missing from the saved file").arg(document.sceneNode(id)->Name);
				continue;
			}
			// its name, by its code units: those the save wrote for a node the document names otherwise than the file as
			// loaded, and those the file was loaded with for every other node
			if (i >= savedNames.size() || node->userName() != savedNames[i])
				differences << QString("node '%1': its name reads back as '%2'").arg(document.sceneNode(id)->Name, fromUtf8(SCENELIB::nodeName(*node)));
			const NODEPROPS::CMaxNodeProps props(node);
			for (uint p = 0; p < (uint)NLSCENEPROPS::NodePropCount; ++p)
			{
				const NLSCENEPROPS::TNodeProp prop = (NLSCENEPROPS::TNodeProp)p;
				NLSCENEPROPS::CPropValue value;
				const SNodePropState read = props.stored(prop, value) ? SNodePropState(value) : SNodePropState();
				const SNodePropState want = now->state(prop);
				if (read != want)
					differences << QString("node '%1': '%2' reads back as %3, not %4")
					                   .arg(document.sceneNode(id)->Name, nodePropLabel(prop),
					                       read.Stored ? nodePropValueText(prop, read.Value) : QString("not stored"),
					                       want.Stored ? nodePropValueText(prop, want.Value) : QString("not stored"));
			}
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
		error = QString("Saving '%1' failed: the saved file does not read back with the edits:\n- %2\n%3")
		            .arg(m_Context.Path, differences.join("\n- "), outcome);
		return false;
	}

	// The saved file is now the one on disk; the view reads it from now on
	m_DiskImage = saved.fileBytes();
	m_Written << m_Context.Path;
	m_SaveNotes = notes;
	// The conversions this save wrote for the first time: what an artist has to know of each. (That a file with a
	// conversion is one the modelling program opens, lists as written and saves again is said in the README, "Opened by
	// the modelling program", so the save does not say that it made one.)
	{
		for (size_t i = 0; i < m_Conversions.size(); ++i)
		{
			SConversion &c = m_Conversions[i];
			if (c.Saved)
				continue;
			c.Saved = true;
			const CMaterialNode *n = document.node(c.Material);
			const QString name = n ? n->name() : QString::number(c.Material);
			if (c.Record.SampleSlots)
				m_SaveNotes.Warnings << QString("'%1' is still shown as a Standard material in %2 of the 3ds Max Material Editor: edits made there do not reach the "
				                                "NeL Material's values. To edit the NeL Material in 3ds Max, get it from the scene into the slot there.")
				                            .arg(name, c.Record.SampleSlots == 1 ? QString("a sample slot") : QString("%1 sample slots").arg(c.Record.SampleSlots));
			if (c.AlphaTested && n && n->params().bAlphaBlend)
				m_SaveNotes.Warnings << QString("'%1' was alpha tested as a Standard material and is alpha blended as a NeL Material, as the NeL Material script "
				                                "converts it: check it in the view.")
				                            .arg(name);
			if (!c.Record.Unverified.empty())
				m_SaveNotes.Warnings << QString("'%1': %2").arg(name, libraryWords(c.Record.Unverified));
		}
	}
	const PIPELINE::MAX::CMaxDocument::SSaveReport &report = fresh.lastSaveReport();
	const QString bak = QFileInfo(fromUtf8(report.BackupPath)).fileName();
	if (report.Backup == PIPELINE::MAX::CMaxDocument::SSaveReport::BackupReplaced)
		m_SaveNotes.Files << QString("The backup '%1' was not a complete file: it holds the file as it was before this save now.").arg(fromUtf8(report.BackupPath));
	else if (report.Backup == PIPELINE::MAX::CMaxDocument::SSaveReport::BackupWritten)
		m_SaveNotes.Files << QString("The backup '%1' holds the file as it was before this save.").arg(bak);
	else if (report.Backup == PIPELINE::MAX::CMaxDocument::SSaveReport::BackupKept && replacedOther)
		m_SaveNotes.Warnings << QString("The backup '%1' (%2) was kept as it was: it holds an older version of the file. The version another program had written, "
		                                "which this save replaced, has no copy.")
		                            .arg(bak, backupTime(fromUtf8(report.BackupPath)));
	// The file other scenes reference is the one written now: its cached scene goes whatever its size and
	// time say (a save within the same second, of the same size, would keep the old one)
	MAXSHAPE::dropCachedScene(path);
	PMAXLOAD::SLoadedMax view;
	if (PMAXLOAD::loadMaxFile(path, view, true))
	{
		readAtFrame0Where(m_Context, view.Scene);
		freeScene();
		m_Scene = view;
		MAXSHAPE::dropChangedSceneCaches();
		// (the saved file holds every conversion in effect, at the storage indexes of their records)
		m_SceneConversions = m_Conversions;
		m_SceneStructureError.clear();
		mapNodes(m_Scene.Scene->container());
		// the save holds the shared build
		readSkeleton();
		readInstances();
		readSceneData();
		// the scene read again has the properties and the names of the nodes as they were written
		m_ScenePropsPending.clear();
		m_SceneNamesPending.clear();
	}
	else
	{
		m_SaveNotes.Warnings << QString("The saved file was written and verified, but the view could not load it again; revert to view it.");
	}
	return true;
}

QString CMaxBackend::overwriteConsequence() const
{
	const QString bak = m_Context.Path + ".bak";
	const QString name = QFileInfo(bak).fileName();
	if (!QFileInfo::exists(bak))
		return QString("The version on disk now is copied to the backup '%1' before it is replaced.").arg(name);
	if (!PIPELINE::MAX::CMaxDocument::isCompleteBackup(toUtf8(bak)))
		return QString("The backup '%1' is not a complete file: the version on disk now is copied there before it is replaced.").arg(name);
	return QString("The version on disk now is replaced without a copy: the backup '%1' (%2) holds an older version of the file and is kept as it "
	               "is. Copy the file first to keep the version on disk now.")
	    .arg(name, backupTime(bak));
}

bool CMaxBackend::overwriteWithoutCopy() const
{
	// the case of overwriteConsequence that keeps the backup as it is
	const QString bak = m_Context.Path + ".bak";
	return QFileInfo::exists(bak) && PIPELINE::MAX::CMaxDocument::isCompleteBackup(toUtf8(bak));
}

bool CMaxBackend::storageIndex(TNodeId id, uint32 &index) const
{
	std::map<TNodeId, uint32>::const_iterator it = m_StorageOf.find(id);
	if (it == m_StorageOf.end())
		return false;
	index = it->second;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Convert to NeL Material

namespace {

/// A hook of the tests (CMaxBackend::setConversionHookForTests)
void (*s_ConversionHook)(PIPELINE::MAX::CScene *scene, int parse) = nullptr;

/// Which map a conversion makes the second texture: the Specular map when the document has it switched on. The library
/// is told, so that every parse of the file makes the same material whatever it holds of that switch
PIPELINE::MAX::BUILTIN::CNelMaterial::TSpecularTexture specularTextureOf(const NLMTL::CMaterialParams &standard)
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	return standard.Slots[1].Kind != NLMTL::TexMapNone && standard.Slots[1].Enabled ? CNelMaterial::SpecularTexture : CNelMaterial::NoSpecularTexture;
}

/// The opacity type a Standard material stores (0 filter, 1 subtractive, 2 additive): filter where it stores none
sint32 opacityTypeOf(const PIPELINE::MAX::BUILTIN::CStdMat2 *standard)
{
	using PIPELINE::MAX::BUILTIN::CParamBlock2;
	using PIPELINE::MAX::BUILTIN::CStdMat2;
	uint16 id = 0;
	const CParamBlock2 *block = CStdMat2::valueBlockOf(standard, CStdMat2::OpacityType, id);
	const CParamBlock2::SParam *p = block ? block->findParam(id) : nullptr;
	return p && p->HasConstant && !p->IsTab ? p->I : 0;
}

/// Why a material is not made a NeL Material here, with the way to one
QString convertRefusal(const QString &name, const QString &why)
{
	return QString("'%1' is not made a NeL Material here: %2. Make it one in 3ds Max: in its Material Editor, change the type from Standard to NeL "
	               "Material and keep the old material as sub-material.")
	    .arg(name, why);
}

QString countOf(uint count, const char *one, const char *several)
{
	return count == 1 ? QString("1 %1").arg(QLatin1String(one)) : QString("%1 %2").arg(count).arg(QLatin1String(several));
}

} // namespace

void CMaxBackend::setConversionHookForTests(void (*hook)(PIPELINE::MAX::CScene *scene, int parse))
{
	s_ConversionHook = hook;
}

const CMaxBackend::SConversion *CMaxBackend::conversionOf(TNodeId id) const
{
	for (size_t i = 0; i < m_Conversions.size(); ++i)
		if (m_Conversions[i].Material == id)
			return &m_Conversions[i];
	return nullptr;
}

PIPELINE::MAX::BUILTIN::CStdMat2 *CMaxBackend::loadedStandard(uint32 index) const
{
	PIPELINE::MAX::CSceneClassContainer *container = m_Loaded && m_Loaded->scene() ? m_Loaded->scene()->container() : nullptr;
	return container && index < container->storageObjectCount() ? dynamic_cast<PIPELINE::MAX::BUILTIN::CStdMat2 *>(container->getByStorageIndex(index)) : nullptr;
}

const CMaxBackend::SOverCheck &CMaxBackend::overCheck(TNodeId id, uint32 index, int specular) const
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	// (what holds a material in the file as loaded changes with a conversion only: loadedStructureChanged)
	const std::pair<TNodeId, int> key(id, specular);
	std::map<std::pair<TNodeId, int>, SOverCheck>::const_iterator it = m_OverChecks.find(key);
	if (it != m_OverChecks.end())
		return it->second;
	SOverCheck check;
	PIPELINE::MAX::BUILTIN::CStdMat2 *standard = loadedStandard(index);
	if (!standard)
		check.Why = "it is no Standard material of the file as it was loaded";
	else
		check.Ok = CNelMaterial::canMakeOver(m_Loaded->scene(), m_Loaded->classDirectory(), m_Loaded->config(), standard, check.Plan, check.Why,
		    (CNelMaterial::TSpecularTexture)specular);
	return m_OverChecks[key] = check;
}

void CMaxBackend::loadedStructureChanged()
{
	m_LoadedWriter.reset(new CMaxMaterialWriter(*m_Loaded));
	m_OverChecks.clear();
	// (a conversion the scene of the view did not take, taken back: the scene is in step again)
	if (!sceneConversionsPending())
		m_SceneStructureError.clear();
}

void CMaxBackend::planConvertStandard(const CDocument &document, TNodeId id, SConvertPlan &plan) const
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	const CMaterialNode *n = document.node(id);
	const QString name = n ? n->name() : QString::number(id);
	const auto refuse = [&plan](const QString &why) {
		plan.Taken = false;
		plan.Reason = why;
	};
	uint32 index = NoStorageIndex;
	std::string why;
	if (!m_SaveUnavailable.isEmpty() || !m_Loaded || !m_LoadedWriter)
		return refuse(m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable);
	if (!m_StructureErrors.isEmpty() || !m_SceneStructureError.isEmpty())
		return refuse(m_StructureErrors.isEmpty() ? m_SceneStructureError : m_StructureErrors.first());
	if (!n || n->kind() != NodeStandard || conversionOf(id) || !storageIndex(id, index))
		return refuse(convertRefusal(name, "it is no Standard material of the file as it was loaded"));
	// only a Standard material that is edited in place: one the editor cannot write is not one to put under a NeL Material
	if (!n->readOnlyReason().isEmpty())
	{
		QString reason = n->readOnlyReason();
		while (reason.endsWith('.'))
			reason.chop(1);
		return refuse(convertRefusal(name, QString("only a Standard material the editor edits in place is, and this one is not (%1)").arg(reason)));
	}
	if (!m_LoadedWriter->standardWritable(index, why))
		return refuse(convertRefusal(name, QString("only a Standard material the editor edits in place is, and this one is not (%1)").arg(libraryWords(why))));
	// the class directory and the Config of the file, which a save writes from their parse when the edit adds to them, come
	// back as stored (once per load)
	if (!m_DirectoriesChecked)
	{
		m_DirectoriesChecked = true;
		std::string err;
		if (!m_Loaded->directoriesWriteBack(err))
			m_DirectoriesError = libraryWords(err);
	}
	if (!m_DirectoriesError.isEmpty())
		return refuse(convertRefusal(name, m_DirectoriesError));
	// the conversion is made on the nodes the file as loaded holds the material on, which are the ones the window shows only
	// while no assignment of this session put it on a node or took it off one
	for (size_t i = 0; i < m_SceneNodeIndex.size() && i < m_LoadedAssignment.size(); ++i)
	{
		const SSceneNode *s = document.sceneNode((TSceneNodeId)i + 1);
		if (s && m_SceneNodeIndex[i] != NoStorageIndex && (s->Material == id) != (m_LoadedAssignment[i] == id))
			return refuse(QString("'%1' is not made a NeL Material here yet: it was put on nodes or taken off nodes since the file was loaded, and the "
			                      "conversion follows the nodes the file holds it on. Save the file, close it and open it again, then convert it.")
			        .arg(name));
	}
	const SOverCheck &check = overCheck(id, index, (int)specularTextureOf(n->params()));
	if (!check.Ok)
		return refuse(convertRefusal(name, libraryWords(check.Why)));
	const CNelMaterial::SOver &over = check.Plan;

	// the parameters, by the rules the script brings a material up with
	const NLMTL::CMaterialParams &before = n->params();
	plan.Taken = true;
	plan.Reason.clear();
	const sint32 opacityType = opacityTypeOf(loadedStandard(index));
	plan.Params = NLMTL::standardToNelParams(before, opacityType, CNelMaterial::Version14);

	// what changes
	plan.Consequences.clear();
	{
		QStringList holders;
		if (over.Nodes)
			holders << countOf(over.Nodes, "node", "nodes");
		if (over.Slots)
			holders << countOf(over.Slots, "slot of a Multi/Sub-Object", "slots of Multi/Sub-Objects");
		QString uses = QString("%1 %2 the NeL Material").arg(holders.join(" and "), over.Nodes + over.Slots == 1 ? QString("takes") : QString("take"));
		if (over.Library)
			uses += ", and the scene's material library lists it in place of the Standard material";
		plan.Consequences << uses + ". The Standard material stays in the file as the material under it.";
	}
	if (over.AddsDefinition)
		plan.Consequences << QString("The file has no NeL Material yet: it gets the definition of the NeL Material script, version %1.").arg(CNelMaterial::Version14);
	if (over.SampleSlots)
		plan.Consequences << QString("%1 of the 3ds Max Material Editor %2 this material and will go on showing the Standard material: edits made there will not "
		                             "reach the NeL Material's values. To edit the NeL Material in 3ds Max, get it from the scene into the slot there.")
		                         .arg(over.SampleSlots == 1 ? QString("A sample slot") : QString("%1 sample slots").arg(over.SampleSlots),
		                             over.SampleSlots == 1 ? QString("shows") : QString("show"));
	{
		std::map<TNodeId, NL3D::CMaterial>::const_iterator fixed = m_Fixed.find(id);
		const bool tested = fixed != m_Fixed.end() && fixed->second.getAlphaTest();
		if (plan.Params.bAlphaBlend && tested)
			plan.Consequences << QString("'%1' is alpha tested as a Standard material and will be alpha blended as a NeL Material, as the NeL Material script "
			                             "converts it: check it in the view.")
			                         .arg(name);
		else if (plan.Params.bAlphaBlend)
			plan.Consequences << QString("'%1' is not alpha tested as a Standard material and will be alpha blended as a NeL Material (its opacity is below 100, "
			                             "or it has an Opacity map), as the NeL Material script converts it: check it in the view.")
			                         .arg(name);
		// the blend functions the script gives a material by its opacity type, which only a blended material uses: of an opaque
		// material of another type than Filter the export writes other ones than of a Standard material
		else if (opacityType == 1 || opacityType == 2)
			plan.Consequences << QString("The exported shape of this material changes in its blend settings and looks the same: it is not blended, and as the "
			                             "NeL Material script converts it, it takes the blend functions of its %1 opacity type, which only a blended material "
			                             "uses.")
			                         .arg(opacityType == 2 ? QString("Additive") : QString("Subtractive"));
	}
	if (over.SpecularSlot)
		plan.Consequences << QString("The shader will be Specular with the Specular map as its second texture; of a Standard material the export uses that "
		                             "shader without the map.");
	{
		// the script's preset of a single texture names the diffuse color as the second argument of the first stage and
		// leaves the stages without a texture on replace; the export's path of a Standard material leaves every stage as
		// NeL makes it, which names the stage before and modulates
		std::map<TNodeId, NL3D::CMaterial>::const_iterator fixed = m_Fixed.find(id);
		const NLMTL::CTextureSlot &first = plan.Params.Slots[0];
		const bool textured = first.Enabled && (first.Kind == NLMTL::TexMapBitmap || first.Kind == NLMTL::TexMapMultiBitmap);
		if (textured && !over.SpecularSlot && fixed != m_Fixed.end() && const_cast<NL3D::CMaterial &>(fixed->second).getTexture(0))
			plan.Consequences << QString("The exported shape of this material changes in its texture stage settings and looks the same: as the NeL Material script "
			                             "sets them, the first stage takes the diffuse color by name where a Standard material's takes it as the stage before, "
			                             "and the stages without a texture are set to replace.");
	}
	for (size_t i = 0; i < over.NotConstant.size(); ++i)
	{
		NLMTL::TParamId param;
		const QString label = NLMTL::findParam(over.NotConstant[i], param) ? fromUtf8(paramLabel(NLMTL::CParamKey(param))) : fromUtf8(over.NotConstant[i]);
		plan.Consequences << QString("%1 is driven by a controller: the NeL Material takes the value the export uses for it today, and the animation stays "
		                             "on the Standard material, where the animation export reads it.")
		                         .arg(label);
	}
	if (m_Loaded->sceneVersion() != PIPELINE::MAX::Version9)
		plan.Consequences << QString("This file was saved by a later version than 3ds Max 9 (Scene version 0x%1): that a file of that version opens there with "
		                             "objects the editor added has not been checked in 3ds Max.")
		                         .arg(m_Loaded->sceneVersion(), 4, 16, QChar('0'));
}

bool CMaxBackend::makeConversion(PIPELINE::MAX::CScene *scene, PIPELINE::MAX::CClassDirectory3 *classDirectory, PIPELINE::MAX::CConfig *config,
    const SConversion &conversion, int parse, QString &why, bool &asBefore)
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	using PIPELINE::MAX::BUILTIN::CStdMat2;
	asBefore = true;
	if (s_ConversionHook)
		s_ConversionHook(scene, parse);
	PIPELINE::MAX::CSceneClassContainer *container = scene ? scene->container() : nullptr;
	const uint32 index = conversion.Record.StandardIndex;
	CStdMat2 *standard = container && index < container->storageObjectCount() ? dynamic_cast<CStdMat2 *>(container->getByStorageIndex(index)) : nullptr;
	if (!standard)
	{
		why = QString("there is no Standard material at storage index %1").arg(index);
		return false;
	}
	CNelMaterial::SOver made;
	std::string err, what;
	if (!CNelMaterial::makeOver(scene, classDirectory, config, standard, made, err, conversion.Record.SpecularSlot ? CNelMaterial::SpecularTexture : CNelMaterial::NoSpecularTexture,
	        &asBefore))
	{
		why = libraryWords(err);
		return false;
	}
	if (CNelMaterial::sameOver(conversion.Record, made, what))
		return true;
	why = QString("it differs in %1").arg(fromUtf8(what));
	if (!CNelMaterial::takeOff(scene, classDirectory, config, made, err))
	{
		why += QString(", and it could not be taken off again: %1").arg(libraryWords(err));
		asBefore = false;
	}
	return false;
}

QString CMaxBackend::structureError() const
{
	return m_StructureErrors.isEmpty() ? QString() : m_StructureErrors.first();
}

bool CMaxBackend::structureChanged(const CDocument &document, const SStructuralEdit &edit, bool done, QString *error)
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	const CMaterialNode *n = document.node(edit.Material);
	const QString name = n ? n->name() : QString::number(edit.Material);
	QString why;
	uint32 index = NoStorageIndex;
	if (edit.Kind != SStructuralEdit::ConvertStandard)
		why = "This kind of edit is not one a .max file takes.";
	else if (!m_SaveUnavailable.isEmpty() || !m_Loaded || !m_Loaded->scene())
		why = m_SaveUnavailable.isEmpty() ? QString("The file is not loaded.") : m_SaveUnavailable;
	else if (done && !m_StructureErrors.isEmpty())
		why = m_StructureErrors.first();
	else if (done)
	{
		SConversion c;
		c.Material = edit.Material;
		if (conversionOf(edit.Material) || !n || n->kind() != NodeStandard || !storageIndex(edit.Material, index))
			why = inconsistentState(QString("'%1' is not a Standard material in both the document and the editor's copy of the file").arg(name));
		else if (!loadedStandard(index))
			why = convertRefusal(name, "it is no Standard material of the file as it was loaded");
		else
		{
			if (s_ConversionHook)
				s_ConversionHook(m_Loaded->scene(), 0);
			std::string err;
			bool asBefore = true;
			if (!CNelMaterial::makeOver(m_Loaded->scene(), m_Loaded->classDirectory(), m_Loaded->config(), loadedStandard(index), c.Record, err,
			        specularTextureOf(n->params()), &asBefore))
			{
				why = convertRefusal(name, libraryWords(err));
				// what the library made could not be taken out again: the file as loaded in memory holds objects no edit lists
				if (!asBefore)
				{
					m_StructureErrors << inconsistentState(QString("the file as loaded in the editor's memory is no longer consistent: the conversion of '%1' failed (%2), "
					                                               "and what it made could not be taken out again")
					        .arg(name, libraryWords(err)));
					why = m_StructureErrors.last();
				}
			}
		}
		// a redo the file does not take: the document stays as it was before the redo, and the backend keeps the refusal
		if (!why.isEmpty() && edit.Again && m_StructureErrors.isEmpty())
			m_StructureErrors << QString("The conversion of '%1' to a NeL Material was not made again: %2 The document shows the material as it was "
			                             "before; nothing was written. Reload the file to go on; the edits made since it was last saved are lost.")
			                         .arg(name, why);
		if (why.isEmpty())
		{
			std::map<TNodeId, NL3D::CMaterial>::iterator fixed = m_Fixed.find(edit.Material);
			if (fixed != m_Fixed.end())
			{
				c.HadFixed = true;
				c.Fixed = fixed->second;
				c.AlphaTested = fixed->second.getAlphaTest();
				m_Fixed.erase(fixed);
			}
			m_Conversions.push_back(c);
			m_StorageOf[edit.Material] = c.Record.MaterialIndex;
			loadedStructureChanged();
		}
	}
	else if (m_Conversions.empty() || m_Conversions.back().Material != edit.Material)
	{
		why = inconsistentState(QString("the conversion of '%1' is not the last one made in the editor's copy of the file").arg(name));
		m_StructureErrors << why;
	}
	else
	{
		const SConversion c = m_Conversions.back();
		CNelMaterial::SOver found;
		std::string err;
		if (!CNelMaterial::findOver(m_Loaded->scene(), c.Record, found, err)
		    || !CNelMaterial::takeOff(m_Loaded->scene(), m_Loaded->classDirectory(), m_Loaded->config(), found, err))
		{
			why = inconsistentState(QString("the conversion of '%1' could not be taken off the editor's copy of the file (%2)").arg(name, libraryWords(err)));
			m_StructureErrors << why;
		}
		else
		{
			m_Conversions.pop_back();
			m_StorageOf[edit.Material] = c.Record.StandardIndex;
			if (c.HadFixed)
				m_Fixed[edit.Material] = c.Fixed;
			loadedStructureChanged();
		}
	}
	if (why.isEmpty())
		return true;
	nlwarning("Material editor: '%s': %s", toUtf8(m_Context.Path).c_str(), toUtf8(why).c_str());
	if (error)
		*error = why;
	return false;
}

bool CMaxBackend::sceneConversionsPending() const
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	if (m_SceneConversions.size() != m_Conversions.size())
		return true;
	std::string what;
	for (size_t i = 0; i < m_Conversions.size(); ++i)
		if (m_SceneConversions[i].Material != m_Conversions[i].Material || !CNelMaterial::sameOver(m_SceneConversions[i].Record, m_Conversions[i].Record, what))
			return true;
	return false;
}

bool CMaxBackend::syncSceneConversions(const CDocument &document, QString &error)
{
	using PIPELINE::MAX::BUILTIN::CNelMaterial;
	// the conversions the scene has that are those in effect, from the first
	size_t same = 0;
	std::string what;
	while (same < m_SceneConversions.size() && same < m_Conversions.size() && m_SceneConversions[same].Material == m_Conversions[same].Material
	    && CNelMaterial::sameOver(m_SceneConversions[same].Record, m_Conversions[same].Record, what))
		++same;
	// The nodes of the scene hold the materials the file was loaded with while a conversion is made or taken off: the
	// parse the edit was first made in never takes the assignments of the document, and what holds a material must be
	// the same in both (the rebuild puts the document's assignments back)
	putAssignments(assignmentsIn(nullptr, m_SceneConversions));
	QString why;
	while (why.isEmpty() && m_SceneConversions.size() > same)
	{
		const SConversion &c = m_SceneConversions.back();
		const CMaterialNode *n = document.node(c.Material);
		CNelMaterial::SOver found;
		std::string err;
		bool asBefore = true;
		if (!CNelMaterial::findOver(m_Scene.Scene, c.Record, found, err) || !CNelMaterial::takeOff(m_Scene.Scene, m_Scene.Cd, m_Scene.Config, found, err, &asBefore))
		{
			why = inconsistentState(QString("the view's copy of the file does not give up the conversion of '%1' (%2)")
			        .arg(n ? n->name() : QString::number(c.Material), libraryWords(err)));
			// (it holds what it holds: neither an undo nor a redo brings it in step again)
			if (!asBefore)
				m_StructureErrors << why;
		}
		else
			m_SceneConversions.pop_back();
	}
	for (size_t i = same; why.isEmpty() && i < m_Conversions.size(); ++i)
	{
		const SConversion &c = m_Conversions[i];
		const CMaterialNode *n = document.node(c.Material);
		QString differs;
		bool asBefore = true;
		if (!makeConversion(m_Scene.Scene, m_Scene.Cd, m_Scene.Config, c, 1, differs, asBefore))
		{
			why = inconsistentState(QString("the view's copy of the file does not take the conversion of '%1' as the file took it (%2)")
			        .arg(n ? n->name() : QString::number(c.Material), differs));
			// the scene of the view holds objects of a conversion it does not list: no undo takes them out
			if (!asBefore)
				m_StructureErrors << why;
		}
		else
			m_SceneConversions.push_back(c);
	}
	// the objects of the materials as the scene has them now
	mapNodes(m_Scene.Scene->container());
	m_SceneStructureError = why;
	if (why.isEmpty())
		return true;
	// the view stays as it was, with the materials the document assigns where the scene has them
	putAssignments(assignmentsIn(&document, m_SceneConversions));
	nlwarning("Material editor: '%s': %s", toUtf8(m_Context.Path).c_str(), toUtf8(why).c_str());
	error = m_StructureErrors.contains(why) ? why : why + " The view was left as it was: undoing the conversion also brings it back in step.";
	return false;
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
	QStringList problems;
	SSaveNotes notes;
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
	const CMaterialNode *n = document.node(id);
	if (n && n->kind() == NodeStandard)
	{
		uint32 index;
		std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
		if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
			return answer(false, why, reason);
		return answer(m_LoadedWriter->standardWritable(index, why), why, reason);
	}
	return materialWritable(id, reason);
}

bool CMaxBackend::canEditParam(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, QString *reason) const
{
	const CMaterialNode *n = document.node(id);
	if (n && n->kind() == NodeStandard)
	{
		// the values and the maps the export reads of a Standard material, and nothing else
		const bool value = key.isParam() && CMaxMaterialWriter::isStandardValue(key.Param);
		if (!value && !CMaxMaterialWriter::isStandardMapKey(key))
		{
			if (reason)
				*reason = notOfAStandard(key);
			return false;
		}
		uint32 index;
		std::string why = m_SaveUnavailable.isEmpty() ? std::string("the material is not one the file was loaded with") : toUtf8(m_SaveUnavailable);
		if (!m_LoadedWriter || !m_SaveUnavailable.isEmpty() || !storageIndex(id, index))
			return answer(false, why, reason);
		if (value)
			return answer(m_LoadedWriter->standardValueWritable(index, key.Param, why), why, reason);
		return answer(m_LoadedWriter->standardMapWritable(index, key, why), why, reason);
	}
	if (key.isStandardField())
	{
		if (reason)
			*reason = QString("%1 is a setting of a Standard material, which this material is not.").arg(fromUtf8(paramLabel(key)));
		return false;
	}
	return paramWritable(id, key, reason);
}

bool CMaxBackend::paramRange(const CDocument &document, TNodeId id, const NLMTL::CParamKey &key, float &minimum, float &maximum) const
{
	const CMaterialNode *n = document.node(id);
	return n && n->kind() == NodeStandard && key.isParam() && CMaxMaterialWriter::standardValueRange(key.Param, minimum, maximum);
}

bool CMaxBackend::canEditTrack(const CDocument &document, TNodeId id, uint slot, NLMTL::TTexMatCoord coord, QString *reason) const
{
	const CMaterialNode *n = document.node(id);
	if (n && n->kind() == NodeStandard)
	{
		// (the export's Standard path builds no texture matrix animation: the keys of a map of it are nothing it reads)
		if (reason)
			*reason = QString("The export does not animate the texture of a Standard material. To animate it, make the material a NeL Material in "
			                  "3ds Max.");
		return false;
	}
	return trackWritable(id, slot, coord, reason);
}

void CMaxBackend::storedParams(const CDocument &document, TNodeId id, NLMTL::CMaterialParams &params, QStringList *replaced) const
{
	(void)document;
	(void)id;
	// the file names of a NeL Multi Bitmap are 8-bit text in the file (the path of a Bitmap and the names of
	// materials are UTF-16, which holds every character)
	for (uint s = 0; s < NLMTL::NumTextureSlots; ++s)
	{
		NLMTL::CTextureSlot &slot = params.Slots[s];
		if (slot.Kind != NLMTL::TexMapMultiBitmap)
			continue;
		for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
		{
			uint count = 0;
			const std::string stored = PIPELINE::MAX::storedTextToUtf8(PIPELINE::MAX::utf8ToStoredText(slot.MultiFiles[k], &count));
			if (stored == slot.MultiFiles[k])
				continue;
			if (replaced && count)
				*replaced << QString("Texture %1, file %2: '%3' is stored as '%4' (the file keeps this text in the Windows-1252 code page; what it "
				                     "cannot hold is replaced by '_').")
				                 .arg(s + 1)
				                 .arg(k + 1)
				                 .arg(fromUtf8(slot.MultiFiles[k]), fromUtf8(stored));
			slot.MultiFiles[k] = stored;
		}
	}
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
	QStringList problems, before;
	SSaveNotes notes;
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

bool CMaxBackend::canAssignMaterial(const CDocument &document, TSceneNodeId node, sint primitive, TNodeId material, QString *reason) const
{
	(void)document;
	uint32 nodeIndex, materialIndex = NoStorageIndex;
	std::string why;
	if (primitive >= 0)
		why = "a node of a .max file has one material (a Multi/Sub-Object gives its faces theirs)";
	else if (!m_SaveUnavailable.isEmpty())
		why = toUtf8(m_SaveUnavailable);
	else if (!m_LoadedWriter)
		why = "the file is not loaded";
	else if (!sceneNodeStorageIndex(node, nodeIndex))
		why = "the node is not one the file was loaded with";
	else if (material != NoNode && !storageIndex(material, materialIndex))
		why = "the material is not one the file was loaded with";
	else if (m_LoadedWriter->nodeMaterialWritable(nodeIndex, materialIndex, why))
		return true;
	if (reason)
		*reason = fromUtf8(why);
	return false;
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
	/// The materials of the nodes, by storage index (CMaxBackend::assignmentsByIndex)
	std::map<uint32, uint32> Assignments;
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
		// as a rebuild of the shapes: what changed on disk among the referenced files is read again, the
		// nodes have the materials the document assigns
		MAXSHAPE::dropChangedSceneCaches();
		backend->putAssignments(Assignments);
		Params.resolve(backend->scene().Scene->container());
		Progress = progress ? &progress : nullptr;
		MAXSHAPE::SLightmapSceneOptions options;
		options.ExportLighting = true;
		options.MaterialParams = &Params;
		options.CheckMaterialValues = true;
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
		error = "no node of '" + Path + "' is a lightmap receiver: none that the shape export writes has a material with the LightMap shader, "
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
			notes.push_back(NLMISC::toString("%u texture(s) of the scene's materials not found, so the shadows of their materials ignore "
			                                 "their transparency: ",
			                    (uint)Missing.size())
			    + names);
		}
		return notes;
	}
	std::string limits() const override
	{
		return "The lightmaps are calculated as the export calculates them, with the materials as edited. Multi-LOD meshes keep their "
		       "stand-in without lightmaps here, and the shadow casting switch of a light may be read wrong.";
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
	// the scene is collected from as the view has it: with every conversion in effect
	if (sceneConversionsPending())
	{
		reason = "The view has not taken a conversion to a NeL Material yet: the lightmaps are calculated once it has.";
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
		reason = "No material of the model has the LightMap shader.";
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
	source->Assignments = assignmentsByIndex(document);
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
