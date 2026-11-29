/**
 * \file material_build.cpp
 * \brief See material_build.h.
 *
 * NeL Material scene object (scripted plugin extending Standard): reference 0 = the delegate
 * Standard material, references 1..9 = the script's ParamBlock2s in declaration order
 * (nlbp, main, textures, slot1..slot4, slot5, slot6). The script version is the first dword
 * of the material's 0x0010 chunk (0x0010 = { u32 version, u32 pblockCount }); the whole
 * shape corpus is version 14. Parameter ids are positional per block: the nel_material
 * catalogue gives them per script version (v15 inserted five water parameters in the middle of
 * the main block, so every main id from bColorVertex on is 5 higher than in v14).
 *
 * NeL Multi Bitmap texture (scripted plugin extending BitmapTexture): reference 0 = delegate
 * BitmapTex, reference 1 = its ParamBlock2 (bitmap1FileName..bitmap8FileName, ids 0..7).
 *
 * BitmapTex: references = { 0 = StdUVGen ("Placement"), 1 = ParamBlock2 (bmtex_params:
 * 0..3 = clipu/clipv/clipw/cliph, 4 = jitter, 5 = useJitter, 6 = apply, 7 = cropPlace,
 * 8 = filtering, 9 = monoOutput, 10 = rgbOutput, 11 = alphaSource, 12 = preMultAlpha,
 * 13 = bitmap (PBBitmap: 0x0003 container = BitmapInfo blob + UTF-16 file path + device
 * name), 14/15 = coords/output REFTARG aliases, 16 = legacy filename), 2 = TextureOutput,
 * 3 = ParamBlock2 (time) }.
 *
 * StdUVGen ("Placement"): legacy chunks 0x9002 = flags dword (bit 0 = U wrap, bit 1 = V wrap),
 * 0x900b = map channel; offset/tiling/angle on its reference 0, an old-style ParamBlock.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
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
#include "material_build.h"

#include <cstdio>
#include <cstring>
#include <cmath>

#include <nel/misc/path.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/multi_mtl.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max_export_common/old_param_block.h"

#include "../nel_material/material_catalogue.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMISC;
using namespace NL3D;
using namespace MAXMATH;
using namespace SCENELIB;

namespace MATBUILD {

// ---------------------------------------------------------------------------------------------

// bmtex_params (BitmapTex ParamBlock2 block 0)
#define BMT_CLIPU 0
#define BMT_CLIPV 1
#define BMT_CLIPW 2
#define BMT_CLIPH 3
#define BMT_APPLY 6
#define BMT_BITMAP 13

// The script version whose parameter ids the exporters always used for every NeL material.
static const uint32 LegacyTableVersion = 14;

// ---------------------------------------------------------------------------------------------

std::string materialName(CSceneClass *mtl)
{
	// Materials/texmaps are typed in pipeline_max proper (BUILTIN::CMtlBase, registered for
	// superclasses 0xc00/0xc10): the 0x4000 base + 0x4001 name decode lives there now.
	if (CMtlBase *mb = dynamic_cast<CMtlBase *>(mtl))
		return mb->name();
	// Fallback for any non-CMtlBase carrier (defensive; should not occur for materials).
	CStorageRaw *raw = findRawChunk(mtl, 0x4001);
	if (!raw)
	{
		CStorageContainer *base = dynamic_cast<CStorageContainer *>(findChunk(mtl, 0x4000));
		if (base)
			raw = dynamic_cast<CStorageRaw *>(base->findStorageObject(0x4001));
	}
	if (!raw) return std::string();
	ucstring us;
	us.resize(raw->Value.size() / 2);
	if (!us.empty()) memcpy(&us[0], nlVectorData(raw->Value), us.size() * 2);
	return us.toUtf8();
}

// The scripted-plugin version chunk 0x0010 = { u32 scriptVersion, u32 pblockCount }
static bool scriptedPluginVersion(CSceneClass *sc, uint32 &version, uint32 &blockCount)
{
	CStorageRaw *raw = findRawChunk(sc, 0x0010);
	if (!raw || raw->Value.size() < 8) return false;
	memcpy(&version, nlVectorData(raw->Value), 4);
	memcpy(&blockCount, nlVectorData(raw->Value) + 4, 4);
	return true;
}

static bool isNelMaterial(CSceneClass *mtl)
{
	return mtl && mtl->classDesc()->classId() == CLASSID_NEL_MTL;
}

bool isNelMaterialObject(CSceneClass *mtl)
{
	return isNelMaterial(mtl);
}

uint32 nelMaterialScriptVersion(CSceneClass *mtl)
{
	uint32 version = 0, blockCount = 0;
	if (!mtl || !scriptedPluginVersion(mtl, version, blockCount)) return 0;
	return version;
}

uint16 nelParamIdFor(CSceneClass *mtl, NLMTL::TParamId id)
{
	uint32 version = nelMaterialScriptVersion(mtl);
	if (!NLMTL::hasParamTable(version))
		version = LegacyTableVersion;
	sint pid = NLMTL::scriptParamId(id, version);
	return pid < 0 ? (uint16)0xffff : (uint16)pid;
}

bool isMultiMaterial(CSceneClass *mtl)
{
	return mtl && mtl->classDesc()->classId() == CLASSID_MULTI_MTL;
}

uint compactSubMaterials(CSceneClass *multi, std::vector<CSceneClass *> &subs, std::vector<sint> *slots)
{
	subs.clear();
	if (slots)
		slots->clear();
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(multi);
	if (!rm)
		return 0;
	uint count = 0;
	CStorageRaw *raw = findRawChunk(multi, 0x4002);
	if (raw && raw->Value.size() >= 4)
	{
		uint32 n;
		memcpy(&n, nlVectorData(raw->Value), 4);
		count = n;
	}
	for (uint i = 1; i < rm->nbReferences() && subs.size() < count; ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		TSClassId scid = r ? r->classDesc()->superClassId() : 0;
		if (r && scid == 0xc00)
		{
			subs.push_back(r);
			if (slots)
				slots->push_back((sint)i - 1);
		}
	}
	return count;
}

// The sub-materials of a Multi/Sub-Object for the build, with the warning about missing ones
static void getSubMaterials(CSceneClass *mtl, std::vector<CSceneClass *> &subs)
{
	if (!dynamic_cast<CReferenceMaker *>(mtl))
	{
		subs.clear();
		return;
	}
	uint count = compactSubMaterials(mtl, subs, nullptr);
	if (subs.size() != count)
		fprintf(stderr, "WARNING: multi material '%s' with %u/%u sub materials\n",
		        materialName(mtl).c_str(), (uint)subs.size(), count);
}

static void printMessages(const std::string &mtlName, const std::vector<std::string> &messages)
{
	for (uint i = 0; i < messages.size(); ++i)
		fprintf(stderr, "WARNING: material '%s': %s\n", mtlName.c_str(), messages[i].c_str());
}

// ---------------------------------------------------------------------------------------------
// Texmaps

// StdUVGen state: map channel and wrap flags from its legacy chunks, offset/tiling/angle from its
// reference 0 = an old-style ParamBlock (superclass 0x8), keyed by declared index (verified
// against the stduvgen offset/tile/angle datasets):
//   0 U Offset, 1 V Offset, 2 U Tiling, 3 V Tiling, 4 U Angle, 5 V Angle, 6 W Angle.
// For animated params the pblock's 0x0002 value chunk is replaced by an empty 0x0200 marker
// and the controller sits on the pblock's reference slot: such a coordinate keeps its default
// (0 for offset/angle, 1 for tiling) and its keys go to the slot's track; the animation track
// drives the runtime matrix. This matches the reference plugin's texmap->GetUVTransform at t=0
// for the static case.
static void readUVGen(CSceneClass *uvgen, NLMTL::CTextureSlot &slot)
{
	if (!uvgen) return;
	CStorageRaw *raw = findRawChunk(uvgen, 0x900b);
	if (raw && raw->Value.size() >= 4)
	{
		uint32 chan;
		memcpy(&chan, nlVectorData(raw->Value), 4);
		slot.MapChannel = (sint32)chan;
	}
	raw = findRawChunk(uvgen, 0x9002);
	if (raw && raw->Value.size() >= 4)
	{
		uint32 flags;
		memcpy(&flags, nlVectorData(raw->Value), 4);
		slot.WrapU = (flags & 0x1) != 0;
		slot.WrapV = (flags & 0x2) != 0;
	}

	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(uvgen);
	if (rm && rm->nbReferences() > 0)
	{
		CSceneClass *pblock = dynamic_cast<CSceneClass *>(rm->getReference(0));
		if (pblock && pblock->classDesc()->superClassId() == SCLASS_PBLOCK)
		{
			std::map<sint32, OLDPBLOCK::SParam> params;
			OLDPBLOCK::readOldParamBlock(pblock, params);
			// Only override the default if the pblock actually carried a stored value for that
			// index (paramFloat returns 0 for missing, which would zero out tiling defaults).
			std::map<sint32, OLDPBLOCK::SParam>::const_iterator it;
			if ((it = params.find(0)) != params.end()) slot.UOffset = it->second.V[0];
			if ((it = params.find(1)) != params.end()) slot.VOffset = it->second.V[0];
			if ((it = params.find(2)) != params.end()) slot.UTiling = it->second.V[0];
			if ((it = params.find(3)) != params.end()) slot.VTiling = it->second.V[0];
			if ((it = params.find(4)) != params.end()) slot.UAngle = it->second.V[0];
			if ((it = params.find(5)) != params.end()) slot.VAngle = it->second.V[0];
			if ((it = params.find(6)) != params.end()) slot.WAngle = it->second.V[0];
			// W Offset (index 8?) is not read: no corpus asset exercises it.
		}
	}

	// The animated coordinates: keys of their controllers.
	if (rm && rm->nbReferences() > 0)
	{
		CParamBlock *pblock = dynamic_cast<CParamBlock *>(rm->getReference(0));
		static const sint32 coordIndex[NLMTL::NumTexMatCoords] = { 0, 1, 2, 3, 6 };
		for (uint c = 0; pblock && c < NLMTL::NumTexMatCoords; ++c)
		{
			CReferenceMaker *ctrl = pblock->controllerForParam(coordIndex[c]);
			if (!ctrl) continue;
			NLMTL::CParamTrack &t = slot.Tracks[c];
			if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(ctrl))
			{
				t.Interpolation = NLMTL::CParamTrack::Linear;
				for (uint k = 0; k < lin->keyCount(); ++k)
					t.Keys.push_back(NLMTL::CTrackKey(lin->keys()[k].Time, lin->keys()[k].Val));
			}
			else if (CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(ctrl))
			{
				t.Interpolation = NLMTL::CParamTrack::Bezier;
				for (uint k = 0; k < bez->keyCount(); ++k)
					t.Keys.push_back(NLMTL::CTrackKey(bez->keys()[k].Time, bez->keys()[k].Val));
			}
			else
			{
				t.Interpolation = NLMTL::CParamTrack::Other;
				t.ControllerClass = ctrl->classDesc()->classId().toString() + " '" + ucstring(ctrl->classDesc()->displayName()).toUtf8() + "'";
			}
			if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
				t.HasRange = kf->range(t.RangeBegin, t.RangeEnd);
		}
	}
}

// The BitmapTex's file path: PB2 block 0 param 13 (PBBitmap), whose value rides in the record's
// trailing 0x0003 container = { BitmapInfo blob, UTF-16 file path, UTF-16 device name }.
static bool bmtexFileName(CSceneClass *bmtex, std::string &out)
{
	// The 0x0003 container is a sibling chunk of the PB2's 0x000e records.
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(bmtex);
	if (!rm) return false;
	for (uint i = 0; i < rm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		if (!r || r->classDesc()->superClassId() != SCLASS_PBLOCK2) continue;
		const CStorageContainer::TStorageObjectContainer &orphans = r->orphanedChunks();
		for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		{
			if (it->first != 0x0003) continue;
			CStorageContainer *c = dynamic_cast<CStorageContainer *>(it->second);
			if (!c) continue;
			// children: [0] BitmapInfo blob, [1] UTF-16 path, [2] UTF-16 device
			uint idx = 0;
			for (CStorageContainer::TStorageObjectConstIt jt = c->chunks().begin(); jt != c->chunks().end(); ++jt, ++idx)
			{
				if (idx != 1) continue;
				CStorageRaw *raw = dynamic_cast<CStorageRaw *>(jt->second);
				if (!raw) return false;
				ucstring us;
				us.resize(raw->Value.size() / 2);
				if (!us.empty()) memcpy(&us[0], nlVectorData(raw->Value), us.size() * 2);
				out = us.toUtf8();
				while (!out.empty() && out[out.size() - 1] == '\0') out.resize(out.size() - 1);
				return !out.empty();
			}
		}
	}
	return false;
}

// The texmap of a texture slot (the reading half of buildATexture).
static void extractTexMap(CSceneClass *texmap, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages)
{
	slot.resetTexMap();
	if (!texmap) return;
	NLMISC::CClassId cid = texmap->classDesc()->classId();
	slot.Name = materialName(texmap);
	if (cid != CLASSID_NEL_BMTEX && cid != CLASSID_BMTEX)
	{
		// Not built (Reflect/Refract and Composite cube maps are not decoded yet)
		slot.Kind = NLMTL::TexMapUnsupported;
		slot.ClassName = cid.toString();
		return;
	}

	// Crop values come from the (delegate) BitmapTex's pblock.
	CSceneClass *bmtex = texmap;
	if (cid == CLASSID_NEL_BMTEX)
	{
		// reference 0 = delegate BitmapTex
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(texmap);
		for (uint i = 0; rm && i < rm->nbReferences(); ++i)
		{
			CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
			if (r && r->classDesc()->classId() == CLASSID_BMTEX)
			{
				bmtex = r;
				break;
			}
		}
	}

	std::vector<SPB2Block> blocks;
	readObjectPB2Blocks(bmtex, blocks);
	{
		const SPB2Param *p = findPB2Param(blocks, 0, BMT_APPLY);
		if (p && p->HasConstant) slot.CropApply = p->I != 0;
		else messages.push_back("bmtex without apply param");
	}
	{
		const SPB2Param *p;
		if ((p = findPB2Param(blocks, 0, BMT_CLIPU)) && p->HasConstant) slot.CropU = p->F[0];
		if ((p = findPB2Param(blocks, 0, BMT_CLIPV)) && p->HasConstant) slot.CropV = p->F[0];
		if ((p = findPB2Param(blocks, 0, BMT_CLIPW)) && p->HasConstant) slot.CropW = p->F[0];
		if ((p = findPB2Param(blocks, 0, BMT_CLIPH)) && p->HasConstant) slot.CropH = p->F[0];
	}

	if (cid == CLASSID_NEL_BMTEX)
	{
		slot.Kind = NLMTL::TexMapMultiBitmap;
		// Texture set: bitmap1FileName..bitmap8FileName from the scripted plugin's own pblock.
		std::vector<SPB2Block> ownBlocks;
		readObjectPB2Blocks(texmap, ownBlocks);
		// its own pblock is the one with string params; the delegate's blocks may precede
		for (uint b = 0; b < ownBlocks.size(); ++b)
		{
			const SPB2Param *p0 = findPB2Param(ownBlocks, b, 0);
			if (!p0 || (p0->Type & 0x07ff) != PB2_STRING) continue;
			for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
			{
				const SPB2Param *p = findPB2Param(ownBlocks, b, (uint16)k);
				if (p && p->HasConstant) slot.MultiFiles[k] = p->S;
			}
			break;
		}
		// The delegate's own file is the viewport preview only.
		if (bmtex != texmap)
			bmtexFileName(bmtex, slot.File);
	}
	else
	{
		slot.Kind = NLMTL::TexMapBitmap;
		if (!bmtexFileName(bmtex, slot.File))
			slot.File.clear();
	}

	// UV channel + matrix from the UVGen (the bitmap's reference with superclass 0xc20)
	CSceneClass *uvgenObj = nullptr;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(bmtex);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		if (r && r->classDesc()->superClassId() == 0xc20)
		{
			uvgenObj = r;
			break;
		}
	}
	readUVGen(uvgenObj, slot);
}

void extractTexMapObject(CSceneClass *texmap, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages)
{
	extractTexMap(texmap, slot, messages);
}

// ---------------------------------------------------------------------------------------------
// NeL material extraction

bool nelControllerValueAt0(NLMTL::TParamId id, CSceneClass *controller, NLMTL::CParamValue &value)
{
	if (!controller || (uint)id >= (uint)NLMTL::ParamCount) return false;
	const NLMTL::CParamInfo &r = NLMTL::paramInfo(id);
	if (r.Flags & NLMTL::FlagDerived) return false;
	switch (r.Type)
	{
	case NLMTL::ParamBool:
		if (controller->classDesc()->classId().a() != 0x984b8d27) return false; // On/Off
		value = NLMTL::CParamValue::fromBool(onOffControllerAt0(dynamic_cast<CReferenceMaker *>(controller)));
		return true;
	case NLMTL::ParamInt:
	case NLMTL::ParamFloat:
	case NLMTL::ParamPercent: {
		if (!dynamic_cast<CControlFloatLinear *>(controller) && !dynamic_cast<CControlFloatBezier *>(controller)) return false;
		float f;
		if (!dynamic_cast<CControlKeyFramerBase *>(controller)->floatValueAt0(f)) return false;
		value = r.Type == NLMTL::ParamInt ? NLMTL::CParamValue::fromInt((sint32)floor(f + 0.5f)) : NLMTL::CParamValue::fromFloat(f);
		return true;
	}
	default:
		return false;
	}
}

static void readScalarParam(const std::vector<SPB2Block> &blocks, uint32 version, NLMTL::TParamId id, NLMTL::CMaterialParams &params)
{
	const NLMTL::CParamInfo &r = NLMTL::paramInfo(id);
	sint pid = NLMTL::scriptParamId(id, version);
	if (pid < 0) return; // not in this script version: the catalogue default stays
	const SPB2Param *p = findPB2Param(blocks, (uint)r.Block, (uint16)pid);
	if (p && !p->HasConstant && p->RefBacked)
	{
		// Driven by a controller: its value at tick 0, as the reference exporter reads every
		// parameter, where the controller is one that is evaluated here.
		CSceneClass *controller = pb2RefValue(blocks[r.Block], *p);
		NLMTL::CParamValue v;
		if (nelControllerValueAt0(id, controller, v))
		{
			NLMTL::setParam(params, id, v);
			params.addNote(id, "controller-backed (" + ucstring(controller->classDesc()->displayName()).toUtf8() + " controller): its value at tick 0 is used");
			return;
		}
	}
	if (!p || !p->HasConstant)
	{
		// Anything else takes the fallback the material builder always used.
		NLMTL::setParam(params, id, r.ExportFallback);
		params.addNote(id, std::string(p ? "controller-backed (animated): its value at tick 0 is not read, the exporter uses " : "not stored in the file: the exporter uses ") + r.ExportFallback.toString());
		return;
	}
	switch (r.Type)
	{
	case NLMTL::ParamBool: NLMTL::setParam(params, id, NLMTL::CParamValue::fromBool(p->I != 0)); break;
	case NLMTL::ParamInt: NLMTL::setParam(params, id, NLMTL::CParamValue::fromInt(p->I)); break;
	case NLMTL::ParamFloat:
	case NLMTL::ParamPercent: NLMTL::setParam(params, id, NLMTL::CParamValue::fromFloat(p->F[0])); break;
	case NLMTL::ParamColor: NLMTL::setParam(params, id, NLMTL::CParamValue::fromColor(NLMTL::CColorF(p->F[0], p->F[1], p->F[2]))); break;
	case NLMTL::ParamTexMap: break;
	}
}

bool extractNelMaterialBlocks(const std::vector<SPB2Block> &blocks, uint32 version, NLMTL::CMaterialParams &params,
    std::vector<std::string> &messages)
{
	if (!NLMTL::hasParamTable(version))
	{
		char buf[160];
		snprintf(buf, sizeof(buf), "NeL Material script version %u has no parameter table (versions 14 and 15 do)", version);
		messages.push_back(buf);
		return false;
	}
	params = NLMTL::CMaterialParams();
	params.Kind = NLMTL::MaterialNel;
	params.Version = version;

	// bExportTextureMatrix is keyed with an On/Off controller on some materials (combes_plateaux
	// waterfalls): its state at tick 0 is read like that of every other controller-backed parameter.
	// Otherwise enableUserTexMat is skipped and the material carries no user texture matrix for the
	// anim to drive (the "waterfall not moving" class).
	const std::vector<NLMTL::CParamInfo> &rows = NLMTL::paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		if (rows[i].Type != NLMTL::ParamTexMap)
			readScalarParam(blocks, version, rows[i].Id, params);

	// Texmaps of the eight slots
	for (uint i = 0; i < NLMTL::NumTextureSlots; ++i)
	{
		sint pid = NLMTL::scriptParamId(NLMTL::textureParam(i), version);
		const SPB2Param *p = pid < 0 ? nullptr : findPB2Param(blocks, NLMTL::BlockTextures, (uint16)pid);
		CSceneClass *texmap = p ? pb2RefValue(blocks[NLMTL::BlockTextures], *p) : nullptr;
		extractTexMap(texmap, params.Slots[i], messages);
	}
	return true;
}

bool extractNelMaterial(CSceneClass *mtl, NLMTL::CMaterialParams &params, std::vector<std::string> &messages)
{
	if (!isNelMaterial(mtl))
	{
		messages.push_back("not a NeL Material");
		return false;
	}
	std::vector<SPB2Block> blocks;
	readObjectPB2Blocks(mtl, blocks);
	if (!extractNelMaterialBlocks(blocks, nelMaterialScriptVersion(mtl), params, messages))
		return false;
	params.Name = materialName(mtl);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Non-NeL material fallback: only the Standard-material path of the reference exporter's else
// branch matters in the corpus (one instance). No texture (the diffuse texmap of a StdMat2
// rides its Texmaps container — decoded when the corpus needs it), colors from the delegate
// blocks by name.
static CRGBA convertColorF(const float c[3])
{
	float fR = c[0] * 255.f + 0.5f;
	float fG = c[1] * 255.f + 0.5f;
	float fB = c[2] * 255.f + 0.5f;
	clamp(fR, 0.f, 255.f);
	clamp(fG, 0.f, 255.f);
	clamp(fB, 0.f, 255.f);
	return CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
}

static void dumpMaterialStructure(CSceneClass *mtl)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(mtl);
	fprintf(stderr, "MTLDUMP '%s' class %s, %u refs\n", materialName(mtl).c_str(),
	        mtl->classDesc()->classId().toString().c_str(), rm ? rm->nbReferences() : 0);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		if (!r) { fprintf(stderr, "  ref %u: null\n", i); continue; }
		fprintf(stderr, "  ref %u: class %s sclass 0x%x '%s'\n", i,
		        r->classDesc()->classId().toString().c_str(),
		        (uint)r->classDesc()->superClassId(),
		        ucstring(r->classDesc()->displayName()).toUtf8().c_str());
		if (r->classDesc()->superClassId() == SCLASS_PBLOCK2)
		{
			std::vector<SPB2Block> blocks;
			// hack: wrap the single pblock via its owner walk — read it directly
			SPB2Block blk;
			if (readPB2Block(r, blk))
			{
				fprintf(stderr, "    pb2 blockId %u, %u params\n", blk.BlockId, (uint)blk.Params.size());
				for (uint k = 0; k < blk.Params.size(); ++k)
				{
					const SPB2Param &pp = blk.Params[k];
					fprintf(stderr, "      id %u type 0x%x %s F(%g %g %g %g) I=%d S='%s'",
					        pp.Id, pp.Type, pp.HasConstant ? "const" : "ctrl/ref",
					        pp.F[0], pp.F[1], pp.F[2], pp.F[3], pp.I, pp.S.c_str());
					if (pp.IsTab)
					{
						fprintf(stderr, " tab[");
						for (uint e = 0; e < pp.TabI.size(); ++e)
							fprintf(stderr, "%s%d", e ? " " : "", pp.TabI[e]);
						fprintf(stderr, "]");
					}
					fprintf(stderr, "\n");
				}
			}
		}
		// raw chunks of this ref
		{
			const CStorageContainer::TStorageObjectContainer &orphans = r->orphanedChunks();
			for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
			{
				CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
				fprintf(stderr, "    chunk 0x%04x sz %d:", it->first, raw ? (int)raw->Value.size() : -1);
				if (raw)
					for (uint b = 0; b < raw->Value.size() && b < 32; ++b)
						fprintf(stderr, " %02x", raw->Value[b]);
				fprintf(stderr, "\n");
			}
		}
		if (r->classDesc()->superClassId() != SCLASS_PBLOCK2)
		{
			// second level (shader/texmaps): show its refs + pblocks
			CReferenceMaker *rm2 = dynamic_cast<CReferenceMaker *>(r);
			for (uint j = 0; rm2 && j < rm2->nbReferences(); ++j)
			{
				CSceneClass *r2 = dynamic_cast<CSceneClass *>(rm2->getReference(j));
				if (!r2) { fprintf(stderr, "    ref %u.%u: null\n", i, j); continue; }
				fprintf(stderr, "    ref %u.%u: class %s sclass 0x%x '%s'\n", i, j,
				        r2->classDesc()->classId().toString().c_str(),
				        (uint)r2->classDesc()->superClassId(),
				        ucstring(r2->classDesc()->displayName()).toUtf8().c_str());
				if (r2->classDesc()->superClassId() == SCLASS_PBLOCK2)
				{
					SPB2Block blk;
					if (readPB2Block(r2, blk))
					{
						fprintf(stderr, "      pb2 blockId %u, %u params\n", blk.BlockId, (uint)blk.Params.size());
						for (uint k = 0; k < blk.Params.size(); ++k)
						{
							const SPB2Param &pp = blk.Params[k];
							fprintf(stderr, "        id %u type 0x%x %s F(%g %g %g %g) I=%d S='%s'\n",
							        pp.Id, pp.Type, pp.HasConstant ? "const" : "ctrl/ref",
							        pp.F[0], pp.F[1], pp.F[2], pp.F[3], pp.I, pp.S.c_str());
						}
					}
				}
			}
		}
	}
}

// Standard material (StdMat/StdMat2, (0x2,0)) — the reference's "not a nel material" branch.
// Storage: refs = { 0 = null, 1 = Texmaps (sclass 0x1080), 2 = shader (sclass 0x10b0, Blinn
// (0x38,0) in the corpus), then the material's own PB2s by blockId: 0 = std2_shader
// (shader_type, wire, twoSided, face_map, faceted), 1 = std2_extended (opacityType, opacity,
// ...), 2 = std2_sampling, 3 = std_maps (0 = mapEnables BOOL_TAB[24], 1 = maps TEXMAP_TAB[24]
// with per-element PB2 ref slots, 2 = amounts, 3 = texlock), 4 = std2_dynamics, then the
// sampler }. The shader's own PB2 (Blinn block 0): 0 = ambient, 1 = diffuse, 2 = specular,
// 3-5 locks, 6 = useSelfIllumColor, 7 = selfIllumAmount, 8 = selfIllumColor,
// 9 = specularLevel, 10 = glossiness, 11 = soften. The reference resolves these by param NAME
// through live ParamDefs; the (blockId, paramId) pairs are serialization-stable, which is what
// we key on headless (values cross-checked against the corpus references).
#define STD2_BLOCK_SHADER 0
#define STD2_BLOCK_EXTENDED 1
#define STD2_BLOCK_MAPS 3
#define STD2_SHADER_TWOSIDED 2
#define STD2_EXT_OPACITYTYPE 0
#define STD2_EXT_OPACITY 1
#define STD2_MAPS_ENABLES 0
#define STD2_MAPS_MAPS 1
#define SHDR_AMBIENT 0
#define SHDR_DIFFUSE 1
#define SHDR_SPECULAR 2
#define SHDR_USE_SELF_ILLUM_COLOR 6
#define SHDR_SELF_ILLUM_AMNT 7
#define SHDR_SELF_ILLUM_COLOR 8
#define SHDR_SPEC_LVL 9
#define SHDR_GLOSSINESS 10
// Max map slot indices
#define MAPSLOT_DI 1
#define MAPSLOT_SP 2
#define MAPSLOT_OP 6

static const SPB2Block *blockById(const std::vector<SPB2Block> &blocks, uint16 blockId)
{
	for (uint i = 0; i < blocks.size(); ++i)
		if (blocks[i].BlockId == blockId) return &blocks[i];
	return nullptr;
}

static void buildAStdMaterial(CMaterial &material, SMaterialInfo &materialInfo, CSceneClass *mtl, bool exportLighting)
{
	std::string mtlName = materialName(mtl);
	if (getenv("PMB_DUMP_MTL"))
		dumpMaterialStructure(mtl);

	bool isStdMat = mtl->classDesc()->classId() == CLASSID_STDMAT
		|| mtl->classDesc()->classId() == NLMISC::CClassId(0x00000001, 0x00000000);
	if (!isStdMat)
		fprintf(stderr, "WARNING: material '%s': unhandled material class %s (std fallback)\n",
		        mtlName.c_str(), mtl->classDesc()->classId().toString().c_str());

	// Own PB2 blocks + shader's PB2 block
	std::vector<SPB2Block> blocks;
	readObjectPB2Blocks(mtl, blocks);
	std::vector<SPB2Block> shaderBlocks;
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(mtl);
		for (uint i = 0; rm && i < rm->nbReferences(); ++i)
		{
			CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
			if (r && r->classDesc()->superClassId() == 0x10b0)
			{
				readObjectPB2Blocks(r, shaderBlocks);
				break;
			}
		}
	}
	const SPB2Block *mapsBlk = blockById(blocks, STD2_BLOCK_MAPS);
	const SPB2Block *extBlk = blockById(blocks, STD2_BLOCK_EXTENDED);
	const SPB2Block *shBlk = blockById(blocks, STD2_BLOCK_SHADER);
	const SPB2Block *shaderBlk = shaderBlocks.empty() ? nullptr : &shaderBlocks[0];

	material.initLighted();

	// Enabled texmaps in the diffuse/opacity/specular slots
	CSceneClass *pDifTexmap = nullptr, *pOpaTexmap = nullptr, *pSpeTexmap = nullptr;
	if (mapsBlk)
	{
		const SPB2Param *en = nullptr, *maps = nullptr;
		{
			std::map<uint16, SPB2Param>::const_iterator it = mapsBlk->Params.find(STD2_MAPS_ENABLES);
			if (it != mapsBlk->Params.end()) en = &it->second;
			it = mapsBlk->Params.find(STD2_MAPS_MAPS);
			if (it != mapsBlk->Params.end()) maps = &it->second;
		}
		if (en && maps)
		{
			// TEXMAP_TAB inline element values are scene-container storage indices (-1 = none)
			for (uint slot = 0; slot < en->TabI.size() && slot < maps->TabI.size(); ++slot)
			{
				if (!en->TabI[slot]) continue;
				sint32 idx = maps->TabI[slot];
				if (idx < 0) continue;
				CSceneClass *tex = dynamic_cast<CSceneClass *>(mtl->container()->getByStorageIndex((sint32)idx));
				if (!tex) continue;
				if (getenv("PMB_DUMP_MTL"))
					fprintf(stderr, "  map slot %u -> storage #%d class %s\n", slot, idx,
					        tex->classDesc()->classId().toString().c_str());
				if (slot == MAPSLOT_DI) pDifTexmap = tex;
				else if (slot == MAPSLOT_OP) pOpaTexmap = tex;
				else if (slot == MAPSLOT_SP) pSpeTexmap = tex;
			}
		}
	}

	// NeL-scripted flags don't exist on standard materials: reference defaults apply
	// (bLightMap 0, bAlphaTest stays 1, force-z flags 0, bUnlighted/alpha/color vertex 0).
	const int bAlphaTest = 1;

	if (pSpeTexmap)
		material.setShader(CMaterial::Specular);
	else
		material.setShader(CMaterial::Normal);

	material.setStainedGlassWindow(false);
	material.setAlphaTest(false);
	material.setBlend(false);

	if (pDifTexmap)
	{
		NLMISC::CClassId tcid = pDifTexmap->classDesc()->classId();
		if (tcid == CLASSID_BMTEX || tcid == CLASSID_NEL_BMTEX)
		{
			NLMTL::CTextureSlot slot;
			std::vector<std::string> messages;
			extractTexMap(pDifTexmap, slot, messages);
			NLMTL::CBuildReport report;
			SMaterialDesc texChannel;
			ITexture *pTexture = NLMTL::buildSlotTexture(slot, texChannel, false, NLMTL::CBaseNameResolver(), &report);
			printMessages(mtlName, messages);
			printMessages(mtlName, report.Warnings);
			materialInfo.RemapChannel.resize(1);
			if (texChannel.IndexInMaxMaterial < 0)
			{
				materialInfo.RemapChannel[0].IndexInMaxMaterial = NLMTL::UVGenMissing;
				materialInfo.RemapChannel[0].UVMatrix = NLMTL::CUVMatrix::identity();
			}
			else
				materialInfo.RemapChannel[0] = texChannel;
			material.setTexture(0, pTexture);

			if (pOpaTexmap)
			{
				if (bAlphaTest)
				{
					material.setAlphaTest(true);
					material.setZWrite(true);
				}
				else
				{
					material.setBlend(true);
					material.setZWrite(false);
				}
			}

			if (texChannel.IndexInMaxMaterial >= 0)
				materialInfo.UVRouting[0] = 0;
		}
		else
		{
			fprintf(stderr, "WARNING: material '%s': diffuse texmap class %s not supported\n",
			        mtlName.c_str(), tcid.toString().c_str());
		}
	}

	if (pSpeTexmap)
		fprintf(stderr, "WARNING: material '%s': specular texture cube not implemented\n", mtlName.c_str());

	// Blend mode from opacityType
	{
		int opacityType = 0;
		if (extBlk)
		{
			std::map<uint16, SPB2Param>::const_iterator it = extBlk->Params.find(STD2_EXT_OPACITYTYPE);
			if (it != extBlk->Params.end() && it->second.HasConstant) opacityType = it->second.I;
		}
		if (opacityType == 0)
			material.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);
		else
			material.setBlendFunc(CMaterial::srcalpha, CMaterial::one);
	}

	material.setZFunc(CMaterial::lessequal);
	material.setZBias(0.f);

	if (isStdMat && shaderBlk)
	{
		// Colors, self illumination and opacity from the shader's pblock
		float dif[3] = { 0.5f, 0.5f, 0.5f };
		std::map<uint16, SPB2Param>::const_iterator it;
		if ((it = shaderBlk->Params.find(SHDR_DIFFUSE)) != shaderBlk->Params.end() && it->second.HasConstant)
			memcpy(dif, it->second.F, 12);
		CRGBA nelDiffuse = convertColorF(dif);
		float fOp = 0.0f;
		if (extBlk && (it = extBlk->Params.find(STD2_EXT_OPACITY)) != extBlk->Params.end() && it->second.HasConstant)
			fOp = it->second.F[0];
		float fA = fOp * 255.f + 0.5f;
		clamp(fA, 0.f, 255.f);
		nelDiffuse.A = (uint8)fA;
		material.setColor(nelDiffuse);

		if (fOp < 0.99f)
		{
			if (bAlphaTest)
			{
				material.setAlphaTest(true);
				material.setZWrite(true);
			}
			else
			{
				material.setBlend(true);
				material.setZWrite(false);
			}
		}

		CRGBA nelEmissive;
		int bSelfIllumColorOn = 0;
		if ((it = shaderBlk->Params.find(SHDR_USE_SELF_ILLUM_COLOR)) != shaderBlk->Params.end() && it->second.HasConstant)
			bSelfIllumColorOn = it->second.I;
		if (bSelfIllumColorOn)
		{
			float c[3] = { 0, 0, 0 };
			if ((it = shaderBlk->Params.find(SHDR_SELF_ILLUM_COLOR)) != shaderBlk->Params.end() && it->second.HasConstant)
				memcpy(c, it->second.F, 12);
			nelEmissive = convertColorF(c);
		}
		else
		{
			float amount = 0.0f;
			if ((it = shaderBlk->Params.find(SHDR_SELF_ILLUM_AMNT)) != shaderBlk->Params.end() && it->second.HasConstant)
				amount = it->second.F[0];
			float c[3] = { dif[0] * amount, dif[1] * amount, dif[2] * amount };
			nelEmissive = convertColorF(c);
		}

		float amb[3] = { 0, 0, 0 };
		if ((it = shaderBlk->Params.find(SHDR_AMBIENT)) != shaderBlk->Params.end() && it->second.HasConstant)
			memcpy(amb, it->second.F, 12);
		CRGBA nelAmbient = convertColorF(amb);

		float spe[3] = { 0, 0, 0 };
		if ((it = shaderBlk->Params.find(SHDR_SPECULAR)) != shaderBlk->Params.end() && it->second.HasConstant)
			memcpy(spe, it->second.F, 12);
		CRGBA nelSpecular = convertColorF(spe);

		float shininess = 0.0f;
		if ((it = shaderBlk->Params.find(SHDR_SPEC_LVL)) != shaderBlk->Params.end() && it->second.HasConstant)
			shininess = it->second.F[0];
		CRGBAF fColor = nelSpecular;
		fColor *= shininess;
		nelSpecular = fColor;

		shininess = 0.0f;
		if ((it = shaderBlk->Params.find(SHDR_GLOSSINESS)) != shaderBlk->Params.end() && it->second.HasConstant)
			shininess = it->second.F[0];
		shininess = (float)pow(2.0, shininess * 10.0) * 4.f;

		material.setLighting(true, nelEmissive, nelAmbient, nelDiffuse, nelSpecular, shininess);

		int bDoubleSided = 0;
		if (shBlk && (it = shBlk->Params.find(STD2_SHADER_TWOSIDED)) != shBlk->Params.end() && it->second.HasConstant)
			bDoubleSided = it->second.I;
		material.setDoubleSided(bDoubleSided != 0);
	}

	(void)exportLighting;
	materialInfo.MaterialName = mtlName;
}

// The material of a node without one (CExportNel's default), also what a material that cannot be
// read is exported as.
static void buildDefaultMaterial(CMaterial &material, SMaterialInfo &materialInfo, const std::string &name)
{
	material.initLighted();
	material.setLighting(true, CRGBA::Black, CRGBA::White, CRGBA::White, CRGBA::Black);
	materialInfo.MaterialName = name;
}

static const IMaterialParamsSource *s_ParamsSource = nullptr;

void setMaterialParamsSource(const IMaterialParamsSource *source)
{
	s_ParamsSource = source;
}

const IMaterialParamsSource *materialParamsSource()
{
	return s_ParamsSource;
}

// The parameters the caller holds for a NeL material object, NULL when it holds none.
static const NLMTL::CMaterialParams *sourceParams(CSceneClass *mtl)
{
	return s_ParamsSource && isNelMaterial(mtl) ? s_ParamsSource->materialParams(mtl) : nullptr;
}

void buildSceneMaterial(CMaterial &material, SMaterialInfo &materialInfo, CSceneClass *mtl, bool exportLighting)
{
	if (!isNelMaterial(mtl))
	{
		buildAStdMaterial(material, materialInfo, mtl, exportLighting);
		return;
	}

	if (const NLMTL::CMaterialParams *held = sourceParams(mtl))
	{
		// Built as the parameters read from the object would be
		NLMTL::CBuildOptions options;
		options.ExportLighting = exportLighting;
		options.CheckValues = false;
		NLMTL::CBuildReport report;
		NLMTL::buildMaterial(*held, NLMTL::CBaseNameResolver(), options, material, materialInfo, &report);
		printMessages(held->Name, report.Warnings);
		return;
	}

	uint32 version = nelMaterialScriptVersion(mtl);
	// Max 3-era NeL Material (script version 2, snowballs / early NeL): a thin wrapper over a
	// Standard material (ref 0) plus one NeL-flag ParamBlock2 (ref 1). Colors and textures live on
	// the Standard delegate — same structure the live Max exporter resolves via
	// getValueByNameUsingParamBlock2 sub-anim recursion. Script version 14+ (the Ryzom corpus)
	// carries the multi-block nlbp/main/textures/slots table instead.
	if (version > 0 && version < 14)
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(mtl);
		CSceneClass *delegate = nullptr;
		if (rm && rm->nbReferences() > 0)
			delegate = dynamic_cast<CSceneClass *>(rm->getReference(0));
		if (delegate && (delegate->classDesc()->classId() == CLASSID_STDMAT || delegate->classDesc()->classId() == NLMISC::CClassId(0x00000001, 0x00000000) || delegate->classDesc()->classId() == NLMISC::CClassId(0x00000002, 0x00000000)))
		{
			buildAStdMaterial(material, materialInfo, delegate, exportLighting);
			// Prefer the NeL material's own name when present.
			std::string n = materialName(mtl);
			if (!n.empty()) materialInfo.MaterialName = n;
			return;
		}
	}

	std::string mtlName = materialName(mtl);
	NLMTL::CMaterialParams params;
	std::vector<std::string> messages;
	if (!extractNelMaterial(mtl, params, messages))
	{
		// The parameter ids of a NeL Material depend on its script version; reading a version
		// without a table with another version's ids gives wrong values (v15 materials were read
		// with the v14 ids before the tables were split).
		fprintf(stderr, "ERROR: material '%s': %s; the material is exported as the default material. Open the file in "
		                "the modelling program with the current NeL Material script and save it to upgrade the material\n",
		    mtlName.c_str(), messages.empty() ? "cannot read the NeL Material" : messages.back().c_str());
		buildDefaultMaterial(material, materialInfo, mtlName);
		return;
	}
	printMessages(mtlName, messages);

	NLMTL::CBuildOptions options;
	options.ExportLighting = exportLighting;
	// The material reaches NL3D as it always did, its asserts included.
	options.CheckValues = false;
	NLMTL::CBuildReport report;
	NLMTL::buildMaterial(params, NLMTL::CBaseNameResolver(), options, material, materialInfo, &report);
	printMessages(mtlName, report.Warnings);
}

// ---------------------------------------------------------------------------------------------

static int nelIntParam(CSceneClass *mtl, NLMTL::TParamId id, int def)
{
	std::vector<SPB2Block> blocks;
	readObjectPB2Blocks(mtl, blocks);
	const SPB2Param *p = findPB2Param(blocks, (uint)NLMTL::paramInfo(id).Block, nelParamIdFor(mtl, id));
	if (!p || !p->HasConstant) return def;
	return p->I;
}

bool hasWaterMaterial(INode &node)
{
	CSceneClass *mtl = materialOf(node);
	if (!mtl) return false;
	if (isMultiMaterial(mtl)) return false; // sub-materials not supported for water
	if (!isNelMaterial(mtl)) return false;
	return nelIntParam(mtl, NLMTL::P_bWater, 0) != 0;
}

static bool needVP(CSceneClass *mtl, NL3D::CMaterial::TShader &shader)
{
	if (!mtl) return false;
	if (isMultiMaterial(mtl))
	{
		std::vector<CSceneClass *> subs;
		getSubMaterials(mtl, subs);
		for (uint i = 0; i < subs.size(); ++i)
			if (needVP(subs[i], shader)) return true;
		return false;
	}
	if (!isNelMaterial(mtl)) return false;
	const NLMTL::CMaterialParams *held = sourceParams(mtl);
	switch (held ? held->iShaderType : nelIntParam(mtl, NLMTL::P_iShaderType, 0))
	{
	case NLMTL::ShaderPerPixelLighting:
		shader = CMaterial::PerPixelLighting;
		return true;
	case NLMTL::ShaderPerPixelLightingNoSpec:
		shader = CMaterial::PerPixelLightingNoSpec;
		return true;
	}
	return false;
}

bool hasMaterialWithShaderForVP(INode &node, NL3D::CMaterial::TShader &shader)
{
	return needVP(materialOf(node), shader);
}

void buildMaterials(std::vector<NL3D::CMaterial> &materials, SMaxMeshBaseBuild &maxBaseBuild, INode &node,
                    bool exportLighting)
{
	maxBaseBuild.FirstMaterial = (uint)materials.size();
	uint nMaterialCount = 0;

	CSceneClass *pNodeMat = materialOf(node);
	if (pNodeMat)
	{
		std::vector<CSceneClass *> subs;
		if (isMultiMaterial(pNodeMat))
			getSubMaterials(pNodeMat, subs);
		if (!subs.empty())
		{
			nMaterialCount = (uint)subs.size();
			materials.resize(materials.size() + nMaterialCount);
			maxBaseBuild.MaterialInfo.resize(nMaterialCount);
			for (uint nSub = 0; nSub < nMaterialCount; nSub++)
			{
				buildSceneMaterial(materials[maxBaseBuild.FirstMaterial + nSub], maxBaseBuild.MaterialInfo[nSub], subs[nSub], exportLighting);
				maxBaseBuild.NeedVertexColor |= maxBaseBuild.MaterialInfo[nSub].AlphaVertex | maxBaseBuild.MaterialInfo[nSub].ColorVertex;
			}
		}
		else
		{
			nMaterialCount = 1;
			materials.resize(materials.size() + 1);
			maxBaseBuild.MaterialInfo.resize(1);
			buildSceneMaterial(materials[maxBaseBuild.FirstMaterial], maxBaseBuild.MaterialInfo[0], pNodeMat, exportLighting);
			maxBaseBuild.NeedVertexColor |= maxBaseBuild.MaterialInfo[0].AlphaVertex | maxBaseBuild.MaterialInfo[0].ColorVertex;
		}
	}

	// Normalize UVRouting
	for (uint i = 0; i < maxBaseBuild.MaterialInfo.size(); i++)
	{
		for (uint j = 0; j < MAX_MAX_TEXTURE; j++)
		{
			uint8 routing = maxBaseBuild.MaterialInfo[i].UVRouting[j];
			if (maxBaseBuild.UVRouting[j] == 0xff)
			{
				maxBaseBuild.UVRouting[j] = routing;
			}
			else
			{
				if (routing != 0xff && routing != maxBaseBuild.UVRouting[j])
				{
					// Active the channel because someone needs it
					maxBaseBuild.UVRouting[j] = (uint8)j;
				}
			}
		}
	}

	// If no material exported
	if (nMaterialCount == 0)
	{
		materials.resize(materials.size() + 1);
		nMaterialCount = 1;
		maxBaseBuild.MaterialInfo.resize(1);
		buildDefaultMaterial(materials[maxBaseBuild.FirstMaterial], maxBaseBuild.MaterialInfo[0], "Default");
	}

	maxBaseBuild.NumMaterials = nMaterialCount;
}

} /* namespace MATBUILD */

/* end of file */
