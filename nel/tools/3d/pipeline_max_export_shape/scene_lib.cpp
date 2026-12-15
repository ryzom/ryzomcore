/**
 * \file scene_lib.cpp
 * \brief See scene_lib.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>
#include "scene_lib.h"

#include <cstdio>
#include <cstring>
#include <set>

#include <nel/misc/common.h>
#include <nel/misc/algo.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../pipeline_max/storage_ole.h"

#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/storage_value.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene_class_registry.h"

#include "../pipeline_max/builtin/builtin.h"
#include "../pipeline_max/update1/update1.h"
#include "../pipeline_max/epoly/epoly.h"
#include "../pipeline_max/biped/biped.h"
#include "../pipeline_max/nelpatch/nelpatch.h"

#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/node_props.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/control_on_off.h"

#include "../pipeline_max_export_common/db_path.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;

namespace SCENELIB {

const NLMISC::CClassId CLASSID_RPO(0x368c679f, 0x711c22ee);
const NLMISC::CClassId CLASSID_TARGET(0x00001020, 0x00000000);
const NLMISC::CClassId CLASSID_EDITABLE_MESH(0xe44f10b3, 0x00000000);
const NLMISC::CClassId CLASSID_EDITABLE_POLY(0x1bf8338d, 0x192f6098);
const NLMISC::CClassId CLASSID_NEL_MTL(0x64c75fec, 0x222b9eb9);
const NLMISC::CClassId CLASSID_MULTI_MTL(0x00000200, 0x00000000);
const NLMISC::CClassId CLASSID_STDMAT(0x00000002, 0x00000000);
const NLMISC::CClassId CLASSID_BMTEX(0x00000240, 0x00000000);
const NLMISC::CClassId CLASSID_NEL_BMTEX(0x5a8003f9, 0x043e0955);
// Physique = (0x00000100, 0x00000000); Skin = (0x0095c723, 0x00015666), decimal (9815843, 87654).
// Corpus-verified against Physique class entries in armor/character .max files (idx=41
// name="Physique" superclass 0x810) and the Skin class entry of fy_hof_underwear.max.
const NLMISC::CClassId CLASSID_PHYSIQUE(0x00000100, 0x00000000);
const NLMISC::CClassId CLASSID_SKIN(0x0095c723, 0x00015666);

// ---------------------------------------------------------------------------------------------

void setDatabaseRoot(const std::string &root)
{
	DBPATH::setDefaultRoot(root);
}

const std::string &databaseRoot()
{
	return DBPATH::defaultRoot();
}

// sceneRegistry / loadMaxFile / loadMaxFileCached moved to
// pipeline_max_export_common/max_load.cpp (re-exported by scene_lib.h).

bool resolveDbPath(const std::string &authoredPath, std::string &out)
{
	return DBPATH::resolve(authoredPath, out);
}

// AppData readers live in pipeline_max_export_common/appdata_util (re-exported by scene_lib.h).

// ---------------------------------------------------------------------------------------------
// Node classification helpers

bool isGeometryOrShape(CSceneClass *base)
{
	if (!base) return false;
	TSClassId scid = base->classDesc()->superClassId();
	return scid == SCLASS_GEOMOBJECT || scid == SCLASS_SHAPE;
}

INode *rootOf(INode *node)
{
	INode *cur = node;
	int guard = 64;
	while (cur && guard-- > 0)
	{
		if (!dynamic_cast<CNodeImpl *>(cur)) break;
		INode *p = cur->parent();
		if (!p || !dynamic_cast<CNodeImpl *>(p)) break;
		cur = p;
	}
	return cur;
}

bool startsWithBip(const std::string &s)
{
	return s.size() >= 3 && s.compare(0, 3, "Bip") == 0;
}

const char *nodeObjectKind(CSceneClass *base)
{
	if (!base)
		return "other";
	const NLMISC::CClassId cid = base->classDesc()->classId();
	switch (base->classDesc()->superClassId())
	{
	case SCLASS_GEOMOBJECT:
		// (the object of a part of a biped)
		if (cid == NLMISC::CClassId(0x00009125, 0x00000000))
			return "bone";
		if (cid == CLASSID_RPO)
			return "patch";
		if (cid.a() == CLASSID_PARTA_NEL_PS)
			return "particles";
		if (cid.a() == CLASSID_PARTA_NEL_FLARE)
			return "flare";
		if (cid == PMAX_EXPORT_IDS::CLASSID_PACS_BOX)
			return "pacs_box";
		if (cid == PMAX_EXPORT_IDS::CLASSID_PACS_CYL)
			return "pacs_cylinder";
		if (cid == CLASSID_TARGET)
			return "target";
		return "mesh";
	case SCLASS_SHAPE:
		return "shape";
	case SCLASS_LIGHT:
		return "light";
	case SCLASS_CAMERA:
		return "camera";
	case SCLASS_HELPER:
		return "helper";
	default:
		return "other";
	}
}

bool shapeProcessSelectsNode(INode &node, const NLMISC::CClassId &cid)
{
	return shapeProcessConsidersNode(node, cid) && !shapeProcessSwitchedOff(node);
}

bool shapeProcessSwitchedOff(INode &node)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	return NLSCENEPROPS::nodeShapeSwitch(NODEPROPS::CMaxNodeProps(n)) != NLSCENEPROPS::NodeGivesShape;
}

bool shapeProcessConsidersNode(INode &node, const NLMISC::CClassId &cid)
{
	// Skeleton parts
	if (startsWithBip(nodeName(node)) || startsWithBip(nodeName(*rootOf(&node))))
		return false;

	if (cid == CLASSID_RPO)
		return false;
	if (cid.a() == CLASSID_PARTA_NEL_PS)
		return false;
	if (cid == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || cid == PMAX_EXPORT_IDS::CLASSID_PACS_CYL)
		return false;
	// Target objects ((0x1020,0), light/camera look-at anchors) never yield reference
	// shapes (0 of 3518 references) — the reference exporter produces nothing for them.
	if (cid == CLASSID_TARGET)
		return false;

	return true;
}

// ---------------------------------------------------------------------------------------------
// Chunk access

IStorageObject *findChunk(CSceneClass *sc, uint16 id)
{
	if (!sc) return nullptr;
	IStorageObject *so = sc->findStorageObject(id);
	if (so) return so;
	const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		if (it->first == id) return it->second;
	return nullptr;
}

CStorageRaw *findRawChunk(CSceneClass *sc, uint16 id)
{
	return dynamic_cast<CStorageRaw *>(findChunk(sc, id));
}

// ---------------------------------------------------------------------------------------------
// Old ParamBlock

void readPBlockParams(CSceneClass *pblock, std::map<sint32, SPBlockParam> &out)
{
	// Delegates to the library's typed BUILTIN::CParamBlock (every superclass-0x8 object parses
	// through it — one decode path); thin copy onto the legacy per-index map shape.
	CParamBlock *pb = dynamic_cast<CParamBlock *>(pblock);
	if (!pb) return;
	const std::vector<CParamBlock::SParam> &params = pb->params();
	for (std::vector<CParamBlock::SParam>::const_iterator it = params.begin(); it != params.end(); ++it)
	{
		if (it->Index < 0 || !it->HasConstant) continue;
		SPBlockParam p;
		p.IsPoint3 = it->Kind == CParamBlock::KindPoint3;
		p.IsInt = it->Kind == CParamBlock::KindInt;
		p.I = p.IsPoint3 ? 0 : it->I;
		p.V[0] = it->F[0];
		if (p.IsPoint3) { p.V[1] = it->F[1]; p.V[2] = it->F[2]; }
		out[it->Index] = p;
	}
}

// ---------------------------------------------------------------------------------------------
// ParamBlock2

bool readPB2Block(CSceneClass *pb2, SPB2Block &out)
{
	if (!pb2) return false;
	out.Object = pb2;
	out.ScriptVersion = 0;
	out.BlockId = 0;
	out.ParamCount = 0;
	out.Params.clear();

	// ParamBlock2 objects are typed in pipeline_max proper (BUILTIN::CParamBlock2, registered
	// for superclass 0x82): the header + parameter record decode, the reference-slot counting
	// and the tab-element handling all live there now. Copy its typed model into the exporter's
	// SPB2Block (the read-side struct material_build consumes).
	CParamBlock2 *tp = dynamic_cast<CParamBlock2 *>(pb2);
	if (!tp) return false;
	out.ScriptVersion = tp->scriptVersion();
	out.BlockId = tp->blockId();
	out.ParamCount = tp->declaredParamCount();
	const std::vector<CParamBlock2::SParam> &tps = tp->params();
	for (std::vector<CParamBlock2::SParam>::const_iterator it = tps.begin(); it != tps.end(); ++it)
	{
		SPB2Param p;
		p.Id = it->Id;
		p.Type = it->Type;
		p.HasConstant = it->HasConstant;
		p.RefBacked = it->RefBacked;
		p.RefSlot = it->RefSlot;
		p.F[0] = it->F[0]; p.F[1] = it->F[1]; p.F[2] = it->F[2]; p.F[3] = it->F[3];
		p.I = it->I;
		p.S = it->S;
		p.IsTab = it->IsTab;
		p.TabI = it->TabI;
		p.TabF = it->TabF;
		out.Params[p.Id] = p;
	}
	return out.ParamCount != 0 || !out.Params.empty();
}

void readObjectPB2Blocks(CSceneClass *obj, std::vector<SPB2Block> &out)
{
	// The blocks a reader by position finds, as the library gives them
	out.clear();
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(dynamic_cast<CReferenceMaker *>(obj), blocks);
	for (size_t i = 0; i < blocks.size(); ++i)
	{
		SPB2Block block;
		readPB2Block(blocks[i], block);
		out.push_back(block);
	}
}

const SPB2Param *findPB2Param(const std::vector<SPB2Block> &blocks, uint blockIndex, uint16 paramId)
{
	if (blockIndex >= blocks.size()) return nullptr;
	std::map<uint16, SPB2Param>::const_iterator it = blocks[blockIndex].Params.find(paramId);
	if (it == blocks[blockIndex].Params.end()) return nullptr;
	return &it->second;
}

CSceneClass *pb2RefValue(const SPB2Block &block, const SPB2Param &param)
{
	if (!param.RefBacked || param.RefSlot < 0) return nullptr;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(block.Object);
	if (!rm) return nullptr;
	return dynamic_cast<CSceneClass *>(rm->getReference(param.RefSlot));
}

bool resolveNelBoolAt0(const std::vector<SPB2Block> &blocks, uint block, uint16 id, bool def)
{
	const SPB2Param *p = findPB2Param(blocks, block, id);
	if (!p) return def;
	if (p->HasConstant) return p->I != 0;
	// Controller-backed: an On/Off controller keyed onto the flag (bExportTextureMatrix is animated
	// this way on some materials); its state at tick 0.
	if (p->RefBacked)
	{
		bool state;
		COnOffController *onOff = dynamic_cast<COnOffController *>(pb2RefValue(blocks[block], *p));
		if (onOff && onOff->stateAt(0, state)) return state;
		if (onOff)
			fprintf(stderr, "WARNING: an On/Off controller that is not read (%s) drives parameter %u of block %u: the exporter uses %s\n",
			    onOff->layoutError().c_str(), (uint)id, block, def ? "on" : "off");
	}
	return def;
}

// ---------------------------------------------------------------------------------------------
// Object chain

CSceneClass *objectRefOf(INode &node)
{
	return dynamic_cast<CSceneClass *>(node.getReference(1));
}

// XRef resolution: 0x0170 record = source file (0x0100, UTF-16) + source node name (0x0110).
static bool xrefChildString(CStorageContainer *cont, uint16 id, std::string &out)
{
	for (CStorageContainer::TStorageObjectConstIt it = cont->chunks().begin(); it != cont->chunks().end(); ++it)
	{
		if (it->first != id) continue;
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw) return false;
		ucstring us;
		us.resize(raw->Value.size() / 2);
		if (!us.empty()) memcpy(&us[0], nlVectorData(raw->Value), us.size() * 2);
		out = us.toUtf8();
		return true;
	}
	return false;
}

static bool isXRefObject(CSceneClass *obj)
{
	return obj && obj->classDesc()->classId().a() == 0x92aab38c;
}

// The 0x0170 record of an XRef object: false with why when it has none or an incomplete one
static bool xrefRecord(CSceneClass *xrefObj, std::string &file, std::string &objName, const char *&why)
{
	CStorageContainer *rec = nullptr;
	const CStorageContainer::TStorageObjectContainer &orphans = xrefObj->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != 0x0170) continue;
		rec = dynamic_cast<CStorageContainer *>(it->second);
		break;
	}
	if (!rec)
	{
		why = "no 0x0170 record on XRefObject";
		return false;
	}
	if (!xrefChildString(rec, 0x0100, file) || !xrefChildString(rec, 0x0110, objName))
	{
		why = "incomplete 0x0170 record";
		return false;
	}
	return true;
}

static CSceneClass *resolveXRefObject(CSceneClass *xrefObj, int depth)
{
	if (depth > 8)
	{
		fprintf(stderr, "WARNING: xref: recursion depth exceeded\n");
		return nullptr;
	}
	std::string file, objName;
	const char *why = nullptr;
	if (!xrefRecord(xrefObj, file, objName, why))
	{
		fprintf(stderr, "WARNING: xref: %s\n", why);
		return nullptr;
	}
	std::string resolved;
	if (!resolveDbPath(file, resolved))
	{
		fprintf(stderr, "WARNING: xref: cannot resolve '%s' under db root '%s'\n", file.c_str(), DBPATH::defaultRoot().c_str());
		return nullptr;
	}
	SLoadedMax *lm = loadMaxFileCached(resolved);
	if (!lm) return nullptr;
	CSceneClassContainer *ssc = lm->Scene->container();
	std::string wantLower = NLMISC::toLowerAscii(objName);
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node) continue;
		if (NLMISC::toLowerAscii(ucstring(node->userName()).toUtf8()) != wantLower) continue;
		return baseObjectOf(dynamic_cast<CSceneClass *>(node->getReference(1)), nullptr, nullptr);
	}
	fprintf(stderr, "WARNING: xref: node '%s' not found in %s\n", objName.c_str(), resolved.c_str());
	return nullptr;
}

CSceneClass *baseObjectOf(CSceneClass *obj, std::vector<CSceneClass *> *mods,
                          std::vector<CStorageContainer *> *modApps)
{
	// Deep OSM chains exist in the corpus (cococlaw LOD: 20+ nested OSM Derived wrappers
	// before the Editable Mesh). Guard must clear that depth; a seen-set breaks pure cycles.
	int guard = 256;
	std::set<CSceneClass *> seen;
	while (obj && guard-- > 0)
	{
		if (!seen.insert(obj).second)
			break; // cycle
		if (isXRefObject(obj))
		{
			CSceneClass *resolved = resolveXRefObject(obj, 0);
			if (!resolved) return obj; // unresolvable: keep the wrapper
			obj = resolved;
			continue;
		}
		CDerivedObject *d = dynamic_cast<CDerivedObject *>(obj);
		if (!d) break;
		for (uint i = 0; i < d->modifierCount(); ++i)
		{
			if (mods) mods->push_back(d->modifier(i));
			if (modApps) modApps->push_back(d->modApp(i));
		}
		// This walk only descends into GeomObject / Shape / nested-wrapper / XRef bases; a
		// Helper or Camera base (the corpus "MO" wrapper class) stops it and returns the
		// wrapper — the historical allow-list behavior, which mesh consumers rely on.
		CSceneClass *base = d->baseObject();
		if (!base) break;
		TSClassId scid = base->classDesc()->superClassId();
		if (scid != SCLASS_GEOMOBJECT && scid != SCLASS_SHAPE
		    && !dynamic_cast<CDerivedObject *>(base)
		    && base->classDesc()->classId().a() != 0x92aab38c)
			break;
		obj = base;
	}
	return obj;
}

CSceneClass *baseObjectOf(INode &node, std::vector<CSceneClass *> *mods,
                          std::vector<CStorageContainer *> *modApps)
{
	return baseObjectOf(objectRefOf(node), mods, modApps);
}

bool xrefSourceOf(INode &node, std::string &file, std::string &objectName)
{
	CSceneClass *obj = objectRefOf(node);
	std::set<CSceneClass *> seen;
	while (obj && seen.insert(obj).second)
	{
		if (isXRefObject(obj))
		{
			const char *why = nullptr;
			return xrefRecord(obj, file, objectName, why);
		}
		CDerivedObject *d = dynamic_cast<CDerivedObject *>(obj);
		if (!d)
			return false;
		obj = d->baseObject();
	}
	return false;
}

CSceneClass *materialOf(INode &node)
{
	// the node's material reference, as the library reads it (the scene root has no material)
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(&node);
	return n ? dynamic_cast<CSceneClass *>(n->material()) : nullptr;
}

std::string nodeName(INode &node)
{
	return ucstring(node.userName()).toUtf8();
}

} /* namespace SCENELIB */

/* end of file */
