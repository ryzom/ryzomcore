/**
 * \file max_material_edit.cpp
 * \brief See max_material_edit.h.
 * \author Jan Boon (Kaetemi)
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
#include "max_material_edit.h"

#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/control_keyframer.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace PMAXMTL {

const NLMISC::CClassId CLASSID_NEL_MATERIAL(0x64c75fec, 0x222b9eb9);
const NLMISC::CClassId CLASSID_NEL_MULTI_BITMAP(0x5a8003f9, 0x043e0955);
const NLMISC::CClassId CLASSID_BITMAP_TEX(0x00000240, 0x00000000);
const NLMISC::CClassId CLASSID_UVGEN(0x00000100, 0x00000000);
const NLMISC::CClassId CLASSID_STDMAT2(0x00000002, 0x00000000);
const NLMISC::CClassId CLASSID_BLINN(0x00000038, 0x00000000);
const NLMISC::CClassId CLASSID_MULTI_MTL(0x00000200, 0x00000000);
const uint32 CLASSID_A_ON_OFF = 0x984b8d27;

namespace {

// The bitmap texmap's PBBitmap parameter and its children
const uint16 s_BmtexBitmapParam = 13;
const uint16 s_BmtexFileNameParam = 16;
const uint16 s_BitmapInfoChunk = 0x1201;
const uint16 s_BitmapPathChunk = 0x1230;
const uint16 s_BitmapAssetChunk = 0x1260;

CStorageRaw *findOrphanRaw(const CSceneClass *sc, uint16 id)
{
	if (!sc) return nullptr;
	const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		if (it->first == id) return dynamic_cast<CStorageRaw *>(it->second);
	return nullptr;
}

bool readU32(const CStorageRaw *raw, uint32 &v)
{
	if (!raw || raw->Value.size() != 4) return false;
	memcpy(&v, &raw->Value[0], 4);
	return true;
}

void writeU32(CStorageRaw *raw, uint32 v)
{
	raw->Value.resize(4);
	raw->Value[0] = (uint8)(v & 0xff);
	raw->Value[1] = (uint8)((v >> 8) & 0xff);
	raw->Value[2] = (uint8)((v >> 16) & 0xff);
	raw->Value[3] = (uint8)((v >> 24) & 0xff);
}

// Strict UTF-8 to UTF-16 (no NUL): decoding and encoding again must give the same bytes.
bool utf8ToUtf16(const std::string &utf8, ucstring &out, std::string &err)
{
	out = NLMISC::CUtfStringView(utf8).toUtf16();
	if (NLMISC::CUtfStringView(out).toUtf8() != utf8)
	{
		err = "the text is not valid UTF-8";
		return false;
	}
	for (ucstring::size_type i = 0; i < out.size(); ++i)
	{
		if (out[i] == 0)
		{
			err = "the text contains a NUL character";
			return false;
		}
	}
	return true;
}

std::string utf16BytesToUtf8(const std::vector<uint8> &raw)
{
	ucstring us;
	us.resize(raw.size() / 2);
	for (ucstring::size_type i = 0; i < us.size(); ++i)
		us[i] = (ucchar)(raw[i * 2] | (raw[i * 2 + 1] << 8));
	return us.toUtf8();
}

CParamBlock2 *bitmapParams(CSceneClass *bitmapTex)
{
	if (!bitmapTex || bitmapTex->classDesc()->classId() != CLASSID_BITMAP_TEX) return nullptr;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(bitmapTex);
	if (!rm) return nullptr;
	CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(rm->getReference(1));
	if (!pb2 || !pb2->hasHeader() || pb2->blockId() != 0) return nullptr;
	return pb2;
}

CStorageRaw *bitmapPathChunk(CSceneClass *bitmapTex)
{
	std::string why;
	if (bitmapPathLayout(bitmapTex, why) != BitmapPathInline) return nullptr;
	CStorageContainer *c = bitmapParams(bitmapTex)->bitmapContainer(s_BmtexBitmapParam);
	return dynamic_cast<CStorageRaw *>(c->findStorageObject(s_BitmapPathChunk));
}

} /* anonymous namespace */

bool isNelMaterial(const CSceneClass *sc)
{
	return sc && sc->classDesc()->superClassId() == SCLASS_MATERIAL && sc->classDesc()->classId() == CLASSID_NEL_MATERIAL;
}

CSceneClass *nelMaterialDelegate(CReferenceMaker *nelMaterial)
{
	if (!nelMaterial || !isNelMaterial(dynamic_cast<CSceneClass *>(nelMaterial)) || nelMaterial->nbReferences() == 0) return nullptr;
	return dynamic_cast<CSceneClass *>(nelMaterial->getReference(0));
}

bool scriptVersion(const CSceneClass *sc, uint32 &version, uint32 &blockCount)
{
	CStorageRaw *raw = findOrphanRaw(sc, 0x0010);
	if (!raw || raw->Value.size() < 8) return false;
	memcpy(&version, &raw->Value[0], 4);
	memcpy(&blockCount, &raw->Value[4], 4);
	return true;
}

// ---------------------------------------------------------------------------------------------

bool nelMaterialDefinition(const CConfig &config, SScriptClassDef &out, std::string &err)
{
	if (config.findScriptClass(SCLASS_MATERIAL, CLASSID_NEL_MATERIAL, out, err)) return true;
	if (err.empty()) err = "the file stores no definition of the NeL Material script in its Config stream";
	return false;
}

bool nelMultiBitmapDefinition(const CConfig &config, SScriptClassDef &out, std::string &err)
{
	if (config.findScriptClass(SCLASS_TEXMAP, CLASSID_NEL_MULTI_BITMAP, out, err)) return true;
	if (err.empty()) err = "the file stores no definition of the NeL Multi Bitmap script in its Config stream";
	return false;
}

bool checkScriptedBlocks(CReferenceMaker *obj, const SScriptClassDef &def, std::string &why)
{
	for (size_t b = 0; b < def.Blocks.size(); ++b)
	{
		const SScriptBlockDef &bd = def.Blocks[b];
		CParamBlock2 *pb2 = obj && bd.RefIndex >= 0 && (uint)bd.RefIndex < obj->nbReferences() ? dynamic_cast<CParamBlock2 *>(obj->getReference((uint)bd.RefIndex)) : nullptr;
		if (!pb2 || !pb2->hasHeader())
		{
			why = "the stored definition has a block '" + bd.Name + "' at reference " + NLMISC::toString(bd.RefIndex) + ", which the object does not hold";
			return false;
		}
		if ((sint32)pb2->blockId() != bd.BlockId || pb2->declaredParamCount() != bd.Params.size())
		{
			why = "its block '" + bd.Name + "' does not match the stored definition (block id or parameter count)";
			return false;
		}
		for (size_t k = 0; k < pb2->params().size(); ++k)
		{
			const CParamBlock2::SParam &p = pb2->params()[k];
			uint16 type;
			if (p.Id >= bd.Params.size() || (CParamBlock2::typeOfScriptKeyword(bd.Params[p.Id].Type, type) && type != p.Type))
			{
				why = "its block '" + bd.Name + "' stores a parameter that does not match the stored definition";
				return false;
			}
		}
	}
	return true;
}

std::vector<CParamBlock2 *> positionalBlocks(CReferenceMaker *obj)
{
	std::vector<CParamBlock2 *> out;
	for (uint r = 0; obj && r < obj->nbReferences(); ++r)
	{
		CSceneClass *ref = dynamic_cast<CSceneClass *>(obj->getReference(r));
		if (!ref || ref->classDesc()->superClassId() != SCLASS_PBLOCK2) continue;
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(ref);
		if (pb2 && (pb2->declaredParamCount() != 0 || !pb2->params().empty())) out.push_back(pb2);
	}
	return out;
}

bool checkPositionalBlocks(CReferenceMaker *obj, const SScriptClassDef &def, uint count, std::string &why)
{
	const std::vector<CParamBlock2 *> positional = positionalBlocks(obj);
	for (uint b = 0; b < count; ++b)
	{
		CParamBlock2 *defined = obj && b < def.Blocks.size() && def.Blocks[b].RefIndex >= 0 && (uint)def.Blocks[b].RefIndex < obj->nbReferences()
		    ? dynamic_cast<CParamBlock2 *>(obj->getReference((uint)def.Blocks[b].RefIndex))
		    : nullptr;
		if (!defined || b >= positional.size() || positional[b] != defined)
		{
			why = "its block '" + (b < def.Blocks.size() ? def.Blocks[b].Name : NLMISC::toString(b)) + "' is not where a reader by position finds it";
			return false;
		}
	}
	return true;
}

bool checkDefinitionIds(const SScriptClassDef &def, const std::vector<SExpectedParam> &expected, std::string &why)
{
	for (size_t i = 0; i < expected.size(); ++i)
	{
		uint bi;
		uint16 id;
		if (!def.findParam(expected[i].Name, bi, id))
		{
			why = "the stored definition has no parameter '" + expected[i].Name + "'";
			return false;
		}
		if (bi != expected[i].Block || id != expected[i].Id)
		{
			why = "the stored definition puts '" + expected[i].Name + "' at block " + NLMISC::toString(bi) + " id " + NLMISC::toString(id) + ", where block "
			    + NLMISC::toString(expected[i].Block) + " id " + NLMISC::toString(expected[i].Id) + " is read";
			return false;
		}
	}
	return true;
}

bool findScriptParam(CReferenceMaker *obj, const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err)
{
	pb2 = nullptr;
	uint bi;
	if (!def.findParam(name, bi, id))
	{
		err = "the stored script definition has no parameter '" + name + "'";
		return false;
	}
	const SScriptBlockDef &block = def.Blocks[bi];
	if (!obj || block.RefIndex < 0)
	{
		err = "no object for parameter '" + name + "'";
		return false;
	}
	pb2 = dynamic_cast<CParamBlock2 *>(obj->getReference((uint)block.RefIndex));
	if (!pb2 || !pb2->hasHeader() || (sint32)pb2->blockId() != block.BlockId)
	{
		err = "block '" + block.Name + "' of parameter '" + name + "' is not at reference " + NLMISC::toString(block.RefIndex) + " of the object";
		pb2 = nullptr;
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------

namespace {

const CParamBlock2::SParam *textureRecord(CReferenceMaker *nelMaterial, const SScriptClassDef &def, uint slot, CParamBlock2 *&pb2, std::string &err)
{
	if (!isNelMaterial(dynamic_cast<CSceneClass *>(nelMaterial)))
	{
		err = "not a NeL material";
		return nullptr;
	}
	if (slot >= 8)
	{
		err = "texture slots are 0 to 7";
		return nullptr;
	}
	uint16 id;
	if (!findScriptParam(nelMaterial, def, "tTexture_" + NLMISC::toString(slot + 1), pb2, id, err)) return nullptr;
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p || p->IsTab || p->baseType() != CParamBlock2::TYPE_TEXMAP || !p->RefBacked || p->RefSlot < 0)
	{
		err = "tTexture_" + NLMISC::toString(slot + 1) + " is not stored as a texmap reference";
		return nullptr;
	}
	return p;
}

} /* anonymous namespace */

CReferenceMaker *nelTexture(CReferenceMaker *nelMaterial, const SScriptClassDef &def, uint slot, std::string &err)
{
	CParamBlock2 *pb2;
	const CParamBlock2::SParam *p = textureRecord(nelMaterial, def, slot, pb2, err);
	if (!p) return nullptr;
	return pb2->refValue(*p);
}

bool setNelTexture(CReferenceMaker *nelMaterial, const SScriptClassDef &def, uint slot, CReferenceMaker *texmap, std::string &err)
{
	CParamBlock2 *pb2;
	const CParamBlock2::SParam *p = textureRecord(nelMaterial, def, slot, pb2, err);
	if (!p) return false;
	if (!pb2->hasReferencesChunk())
	{
		err = "the textures block stores no reference chunk";
		return false;
	}
	if (texmap)
	{
		CSceneClass *tsc = dynamic_cast<CSceneClass *>(texmap);
		uint32 index;
		if (!tsc || tsc->classDesc()->superClassId() != SCLASS_TEXMAP)
		{
			err = "the object is not a texmap";
			return false;
		}
		if (tsc->container() != pb2->container() || !tsc->container()->findStorageIndex(tsc, index))
		{
			err = "the texmap is not an object of this scene";
			return false;
		}
	}
	pb2->setReference((uint)p->RefSlot, texmap);
	return true;
}

bool nelTextureReference(CReferenceMaker *nelMaterial, const SScriptClassDef &def, uint slot, CParamBlock2 *&block, sint &refSlot, std::string &err)
{
	block = nullptr;
	refSlot = -1;
	const CParamBlock2::SParam *p = textureRecord(nelMaterial, def, slot, block, err);
	if (!p) return false;
	if (!block->hasReferencesChunk())
	{
		err = "the textures block stores no reference chunk";
		return false;
	}
	refSlot = p->RefSlot;
	return true;
}

// ---------------------------------------------------------------------------------------------

STexmapParts texmapParts(CSceneClass *texmap)
{
	STexmapParts o;
	o.Texmap = texmap;
	if (!texmap) return o;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(texmap);
	const NLMISC::CClassId cid = texmap->classDesc()->classId();
	if (cid == CLASSID_NEL_MULTI_BITMAP)
	{
		o.Kind = TexmapMultiBitmap;
		for (uint i = 0; rm && i < rm->nbReferences() && !o.Bitmap; ++i)
		{
			CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
			if (r && r->classDesc()->classId() == CLASSID_BITMAP_TEX) o.Bitmap = r;
		}
		std::vector<CParamBlock2 *> blocks = positionalBlocks(rm);
		for (size_t i = 0; i < blocks.size() && !o.MultiParams; ++i)
		{
			const CParamBlock2::SParam *p0 = blocks[i]->findParam(0);
			if (p0 && p0->baseType() == CParamBlock2::TYPE_STRING) o.MultiParams = blocks[i];
		}
	}
	else if (cid == CLASSID_BITMAP_TEX)
	{
		o.Kind = TexmapBitmap;
		o.Bitmap = texmap;
	}
	else
	{
		return o;
	}
	CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(o.Bitmap);
	std::vector<CParamBlock2 *> blocks = positionalBlocks(brm);
	if (!blocks.empty()) o.BitmapParams = blocks[0];
	for (uint i = 0; brm && i < brm->nbReferences() && !o.Placement; ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(brm->getReference(i));
		if (r && r->classDesc()->superClassId() == SCLASS_UVGEN) o.Placement = r;
	}
	return o;
}

void texmapEditedObjects(const STexmapParts &parts, std::vector<std::pair<CSceneClass *, CSceneClass *>> &out)
{
	if (parts.Bitmap && parts.Bitmap != parts.Texmap) out.push_back(std::make_pair(parts.Bitmap, parts.Texmap));
	if (parts.MultiParams) out.push_back(std::make_pair((CSceneClass *)parts.MultiParams, parts.Texmap));
	if (parts.BitmapParams) out.push_back(std::make_pair((CSceneClass *)parts.BitmapParams, parts.Bitmap));
	if (!parts.Placement) return;
	out.push_back(std::make_pair(parts.Placement, parts.Bitmap));
	CReferenceMaker *prm = dynamic_cast<CReferenceMaker *>(parts.Placement);
	CSceneClass *pblock = prm ? dynamic_cast<CSceneClass *>(prm->getReference(0)) : nullptr;
	if (!pblock) return;
	out.push_back(std::make_pair(pblock, parts.Placement));
	CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(pblock);
	for (uint r = 0; brm && r < brm->nbReferences(); ++r)
		if (CSceneClass *ctrl = dynamic_cast<CSceneClass *>(brm->getReference(r))) out.push_back(std::make_pair(ctrl, pblock));
}

// ---------------------------------------------------------------------------------------------

TBitmapPathLayout bitmapPathLayout(CSceneClass *bitmapTex, std::string &why)
{
	why.clear();
	CParamBlock2 *pb2 = bitmapParams(bitmapTex);
	if (!pb2)
	{
		why = "not a bitmap texmap with its parameter block";
		return BitmapPathUnknown;
	}
	const CParamBlock2::SParam *p = pb2->findParam(s_BmtexBitmapParam);
	if (!p || p->baseType() != CParamBlock2::TYPE_BITMAP)
	{
		why = "the bitmap parameter is not stored";
		return BitmapPathNone;
	}
	CStorageContainer *c = pb2->bitmapContainer(s_BmtexBitmapParam);
	if (!c)
	{
		why = "no bitmap is stored (no PBBitmap container)";
		return BitmapPathNone;
	}
	if (c->findStorageObject(s_BitmapAssetChunk))
	{
		why = "the bitmap is stored as an asset reference; its path is in an asset stream that is not decoded";
		return BitmapPathAsset;
	}
	IStorageObject *info = c->findStorageObject(s_BitmapInfoChunk);
	IStorageObject *path = c->findStorageObject(s_BitmapPathChunk);
	if (!path)
	{
		why = "the bitmap stores no path";
		return BitmapPathNone;
	}
	if (!info || c->chunks().empty() || c->chunks().front().first != s_BitmapInfoChunk || !dynamic_cast<CStorageRaw *>(path)
	    || (dynamic_cast<CStorageRaw *>(path)->Value.size() % 2) != 0)
	{
		why = "the PBBitmap container does not have the known layout";
		return BitmapPathUnknown;
	}
	return BitmapPathInline;
}

bool getBitmapPath(CSceneClass *bitmapTex, std::string &utf8Path, std::string &err)
{
	CStorageRaw *raw = bitmapPathChunk(bitmapTex);
	if (!raw)
	{
		bitmapPathLayout(bitmapTex, err);
		return false;
	}
	utf8Path = utf16BytesToUtf8(raw->Value);
	return true;
}

const std::vector<uint8> *bitmapPathBytes(CSceneClass *bitmapTex)
{
	CStorageRaw *raw = bitmapPathChunk(bitmapTex);
	return raw ? &raw->Value : nullptr;
}

bool setBitmapPath(CSceneClass *bitmapTex, const std::string &utf8Path, std::string &err)
{
	CStorageRaw *raw = bitmapPathChunk(bitmapTex);
	if (!raw)
	{
		bitmapPathLayout(bitmapTex, err);
		return false;
	}
	ucstring us;
	if (!utf8ToUtf16(utf8Path, us, err)) return false;
	const std::string oldPath = utf16BytesToUtf8(raw->Value);
	// The legacy file name parameter follows when it held the same path.
	CParamBlock2 *pb2 = bitmapParams(bitmapTex);
	const CParamBlock2::SParam *p16 = pb2->findParam(s_BmtexFileNameParam);
	bool updateLegacy = p16 && !p16->IsTab && p16->HasConstant && !p16->StringNull && !p16->S.empty()
	    && (p16->baseType() == CParamBlock2::TYPE_FILENAME || p16->baseType() == CParamBlock2::TYPE_STRING)
	    && NLMISC::nlstricmp(p16->S, oldPath) == 0;
	if (updateLegacy)
	{
		for (std::string::size_type i = 0; i < utf8Path.size(); ++i)
		{
			if ((uint8)utf8Path[i] >= 0x80)
			{
				err = "the path has characters outside 7-bit ASCII, which the legacy file name parameter (8-bit text of an unrecorded code page) cannot hold";
				return false;
			}
		}
		if (!pb2->setString(s_BmtexFileNameParam, utf8Path, err)) return false;
	}
	raw->Value.resize(us.size() * 2);
	for (ucstring::size_type i = 0; i < us.size(); ++i)
	{
		raw->Value[i * 2] = (uint8)(us[i] & 0xff);
		raw->Value[i * 2 + 1] = (uint8)((us[i] >> 8) & 0xff);
	}
	return true;
}

bool getBitmapLegacyFileName(CSceneClass *bitmapTex, std::string &bytes)
{
	CParamBlock2 *pb2 = bitmapParams(bitmapTex);
	return pb2 && pb2->getString(s_BmtexFileNameParam, bytes);
}

bool bitmapPathReadWhereWritten(CSceneClass *bitmapTex, std::string &why)
{
	CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(bitmapTex);
	CStorageContainer *read = nullptr;
	for (uint i = 0; brm && i < brm->nbReferences() && !read; ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(brm->getReference(i));
		if (!r || r->classDesc()->superClassId() != SCLASS_PBLOCK2) continue;
		for (CStorageContainer::TStorageObjectConstIt it = r->orphanedChunks().begin(); it != r->orphanedChunks().end() && !read; ++it)
			if (it->first == 0x0003) read = dynamic_cast<CStorageContainer *>(it->second);
	}
	CParamBlock2 *pb2 = bitmapParams(bitmapTex);
	CStorageContainer *written = pb2 ? pb2->bitmapContainer(s_BmtexBitmapParam) : nullptr;
	bool child1 = false;
	if (read)
	{
		CStorageContainer::TStorageObjectConstIt it = read->chunks().begin();
		if (it != read->chunks().end()) ++it;
		child1 = it != read->chunks().end() && it->first == s_BitmapPathChunk;
	}
	if (read && read == written && child1) return true;
	why = "the exporter reads this bitmap's path from another chunk than the one the path is stored in";
	return false;
}

bool checkBitmapPath(CSceneClass *bitmapTex, const std::string &utf8Path, std::string &why)
{
	CStorageRaw *raw = bitmapPathChunk(bitmapTex);
	if (!raw)
	{
		bitmapPathLayout(bitmapTex, why);
		return false;
	}
	ucstring us;
	if (!utf8ToUtf16(utf8Path, us, why)) return false;
	for (std::string::size_type i = 0; i < utf8Path.size(); ++i)
	{
		if ((uint8)utf8Path[i] < 0x80) continue;
		// The legacy file name parameter follows a path it held, and holds 8-bit text only
		const std::string oldPath = utf16BytesToUtf8(raw->Value);
		const CParamBlock2::SParam *p16 = bitmapParams(bitmapTex)->findParam(s_BmtexFileNameParam);
		if (p16 && !p16->IsTab && p16->HasConstant && !p16->StringNull && !p16->S.empty() && NLMISC::nlstricmp(p16->S, oldPath) == 0)
		{
			why = "the path has characters outside 7-bit ASCII, which the legacy file name parameter (8-bit text of an unrecorded code page) that follows the path cannot hold";
			return false;
		}
		break;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------

CBitmapCrop::CBitmapCrop(CParamBlock2 *bitmapParams)
    : m_Block(bitmapParams)
{
}

bool CBitmapCrop::canSetValue(TValue v, std::string &why) const
{
	const CParamBlock2::SParam *p = m_Block ? m_Block->findParam((uint16)v) : nullptr;
	if (p && !p->IsTab && p->HasConstant && CParamBlock2::typeIsFloat(p->Type)) return true;
	why = "the crop value is not stored as a constant float";
	return false;
}

bool CBitmapCrop::setValue(TValue v, float value, std::string &err)
{
	if (!canSetValue(v, err)) return false;
	return m_Block->setFloat((uint16)v, value);
}

bool CBitmapCrop::canSetApply(std::string &why) const
{
	const CParamBlock2::SParam *p = m_Block ? m_Block->findParam(6) : nullptr;
	if (p && !p->IsTab && p->HasConstant && (CParamBlock2::typeIsBool(p->Type) || CParamBlock2::typeIsInt(p->Type))) return true;
	why = "the crop's apply flag is not stored as a constant";
	return false;
}

bool CBitmapCrop::setApply(bool apply, std::string &err)
{
	if (!canSetApply(err)) return false;
	const CParamBlock2::SParam *p = m_Block->findParam(6);
	return CParamBlock2::typeIsBool(p->Type) ? m_Block->setBool(6, apply) : m_Block->setInt(6, apply ? 1 : 0);
}

// ---------------------------------------------------------------------------------------------

namespace {

bool multiBitmapRecord(const STexmapParts &parts, const SScriptClassDef &def, uint k, CParamBlock2 *&pb2, uint16 &id, std::string &why)
{
	if (parts.Kind != TexmapMultiBitmap || !parts.MultiParams || k >= 8)
	{
		why = "the texmap holds no NeL Multi Bitmap file names";
		return false;
	}
	const std::string name = "bitmap" + NLMISC::toString(k + 1) + "FileName";
	if (!findScriptParam(dynamic_cast<CReferenceMaker *>(parts.Texmap), def, name, pb2, id, why)) return false;
	if (pb2 != parts.MultiParams || id != (uint16)k)
	{
		why = "the stored NeL Multi Bitmap definition puts '" + name + "' where the exporter does not read it";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p || p->IsTab || !p->HasConstant || p->PayloadOff == 0)
	{
		why = "the file name is not stored as a constant string (adding one is a structural edit)";
		return false;
	}
	return true;
}

} // namespace

bool canSetMultiBitmapFile(const STexmapParts &parts, const SScriptClassDef &def, uint k, const std::string &utf8, std::string &why)
{
	CParamBlock2 *pb2;
	uint16 id;
	if (!multiBitmapRecord(parts, def, k, pb2, id, why)) return false;
	for (std::string::size_type i = 0; i < utf8.size(); ++i)
	{
		if (utf8[i] == '\0' || (uint8)utf8[i] >= 0x80)
		{
			why = "'" + utf8 + "' has characters outside 7-bit ASCII; NeL Multi Bitmap file names are 8-bit text of the code page of the machine that saved the file, which the file does not record: use ASCII characters only";
			return false;
		}
	}
	return true;
}

bool setMultiBitmapFile(const STexmapParts &parts, const SScriptClassDef &def, uint k, const std::string &utf8, std::string &err)
{
	if (!canSetMultiBitmapFile(parts, def, k, utf8, err)) return false;
	CParamBlock2 *pb2;
	uint16 id;
	multiBitmapRecord(parts, def, k, pb2, id, err);
	return pb2->setString(id, utf8, err);
}

// ---------------------------------------------------------------------------------------------

CUVGenPlacement::CUVGenPlacement(CSceneClass *uvgen)
    : m_Object(nullptr)
    , m_Block(nullptr)
{
	if (!uvgen || uvgen->classDesc()->superClassId() != SCLASS_UVGEN || uvgen->classDesc()->classId() != CLASSID_UVGEN) return;
	m_Object = uvgen;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(uvgen);
	if (rm) m_Block = dynamic_cast<CParamBlock *>(rm->getReference(0));
}

CSceneClass *CUVGenPlacement::ofTexmap(CSceneClass *texmap)
{
	if (!texmap) return nullptr;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(texmap);
	if (!rm) return nullptr;
	if (texmap->classDesc()->classId() == CLASSID_NEL_MULTI_BITMAP)
		return ofTexmap(dynamic_cast<CSceneClass *>(rm->getReference(0)));
	if (texmap->classDesc()->classId() != CLASSID_BITMAP_TEX) return nullptr;
	CSceneClass *uv = dynamic_cast<CSceneClass *>(rm->getReference(0));
	if (!uv || uv->classDesc()->superClassId() != SCLASS_UVGEN) return nullptr;
	return uv;
}

bool CUVGenPlacement::valid() const
{
	uint32 v;
	return m_Object && m_Block && readU32(findOrphanRaw(m_Object, 0x9002), v) && readU32(findOrphanRaw(m_Object, 0x900b), v);
}

bool CUVGenPlacement::flags(uint32 &out) const
{
	return m_Object && readU32(findOrphanRaw(m_Object, 0x9002), out);
}

bool CUVGenPlacement::wrapU() const
{
	uint32 f;
	return flags(f) && (f & 0x1) != 0;
}

bool CUVGenPlacement::wrapV() const
{
	uint32 f;
	return flags(f) && (f & 0x2) != 0;
}

bool CUVGenPlacement::setWrap(bool u, bool v, std::string &err)
{
	CStorageRaw *raw = m_Object ? findOrphanRaw(m_Object, 0x9002) : nullptr;
	uint32 f;
	if (!readU32(raw, f))
	{
		err = "the placement stores no flags chunk (0x9002)";
		return false;
	}
	f = (f & ~(uint32)0x3) | (u ? 0x1 : 0) | (v ? 0x2 : 0);
	writeU32(raw, f);
	return true;
}

bool CUVGenPlacement::mapChannel(sint32 &out) const
{
	uint32 v;
	if (!m_Object || !readU32(findOrphanRaw(m_Object, 0x900b), v)) return false;
	out = (sint32)v;
	return true;
}

bool CUVGenPlacement::canSetMapChannel(sint32 channel, std::string &why) const
{
	uint32 v;
	if (!m_Object || !readU32(findOrphanRaw(m_Object, 0x900b), v))
	{
		why = "the placement stores no map channel chunk (0x900b)";
		return false;
	}
	if (channel < 0 || channel > 99)
	{
		why = "map channels are 0 to 99";
		return false;
	}
	return true;
}

bool CUVGenPlacement::setMapChannel(sint32 channel, std::string &err)
{
	if (!canSetMapChannel(channel, err)) return false;
	writeU32(findOrphanRaw(m_Object, 0x900b), (uint32)channel);
	return true;
}

bool CUVGenPlacement::isAnimated(TCoord c) const
{
	const CParamBlock::SParam *p = m_Block ? m_Block->findParam((sint32)c) : nullptr;
	return p && p->Animated;
}

CReferenceMaker *CUVGenPlacement::controller(TCoord c) const
{
	return m_Block ? m_Block->controllerForParam((sint32)c) : nullptr;
}

bool CUVGenPlacement::value(TCoord c, float &out) const
{
	return m_Block && m_Block->getFloat((sint32)c, out);
}

bool CUVGenPlacement::canSetValue(TCoord c, std::string &why) const
{
	float v;
	if (!m_Block)
	{
		why = "the placement has no parameter block";
		return false;
	}
	if (isAnimated(c))
	{
		why = "the value is animated: edit the keys of its controller";
		return false;
	}
	if (!value(c, v))
	{
		why = "the placement does not store the value (adding it is a structural edit)";
		return false;
	}
	return true;
}

CUVGenPlacement::TCoord CUVGenPlacement::animatableCoord(uint i)
{
	static const TCoord coords[5] = { UOffset, VOffset, UTiling, VTiling, WAngle };
	return coords[i < 5 ? i : 0];
}

bool CUVGenPlacement::canSetKeys(TCoord c, const std::vector<sint32> &times, bool hasRange, sint32 rangeBegin, sint32 rangeEnd, std::string &why) const
{
	CReferenceMaker *ctrl = controller(c);
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(ctrl);
	if (!ctrl)
	{
		why = "the coordinate is a constant: making it animated is a structural edit";
		return false;
	}
	if (!lin || lin->keyCount() == 0)
	{
		why = "a " + ucstring(dynamic_cast<CSceneClass *>(ctrl)->classDesc()->displayName()).toUtf8() + " controller drives it; only the keys of Linear Float controllers are written";
		return false;
	}
	if (times.empty())
	{
		why = "a track without keys makes the coordinate constant, which is a structural edit";
		return false;
	}
	for (size_t k = 1; k < times.size(); ++k)
	{
		if (times[k] <= times[k - 1])
		{
			why = "the key times are not strictly increasing";
			return false;
		}
	}
	sint32 rs, re;
	const bool stored = lin->range(rs, re);
	if (hasRange != stored || (stored && (rangeBegin != times.front() || rangeEnd != times.back())))
	{
		why = "the controller's range is written as the span of its keys, from " + NLMISC::toString(times.front()) + " to " + NLMISC::toString(times.back());
		return false;
	}
	return true;
}

bool CUVGenPlacement::setKeys(TCoord c, const std::vector<sint32> &times, const std::vector<float> &values, std::string &err)
{
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller(c));
	if (!lin)
	{
		err = "the coordinate is not driven by a Linear Float controller";
		return false;
	}
	return lin->setKeys(times, values, err);
}

bool CUVGenPlacement::setValue(TCoord c, float v, std::string &err)
{
	if (!m_Block)
	{
		err = "the placement has no parameter block";
		return false;
	}
	const CParamBlock::SParam *p = m_Block->findParam((sint32)c);
	if (!p)
	{
		err = "the placement does not store value " + NLMISC::toString((sint32)c);
		return false;
	}
	if (p->Animated)
	{
		err = "the value is animated: edit the keys of its controller";
		return false;
	}
	if (!m_Block->setFloat((sint32)c, v))
	{
		err = "the value is not stored as a float";
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------------------------

namespace {

// The orphan positions of an On/Off controller's chunks: [count, (time, flags) * n, state].
struct SOnOffLayout
{
	uint CountPos;
	uint Keys;
	std::vector<CStorageRaw *> Times;
	std::vector<CStorageRaw *> Flags;
	CStorageRaw *Count;
	CStorageRaw *State;
};

bool onOffLayout(CSceneClass *ctrl, SOnOffLayout &out)
{
	if (!ctrl || ctrl->classDesc()->classId().a() != CLASSID_A_ON_OFF) return false;
	const CStorageContainer::TStorageObjectContainer &orphans = ctrl->orphanedChunks();
	out.Count = nullptr;
	out.State = nullptr;
	out.Times.clear();
	out.Flags.clear();
	uint pos = 0;
	CStorageContainer::TStorageObjectConstIt it = orphans.begin();
	for (; it != orphans.end() && it->first != 0x0130; ++it) ++pos;
	if (it == orphans.end()) return false;
	out.CountPos = pos;
	out.Count = dynamic_cast<CStorageRaw *>(it->second);
	uint32 n;
	if (!readU32(out.Count, n)) return false;
	++it;
	for (uint32 k = 0; k < n; ++k)
	{
		if (it == orphans.end() || it->first != 0x0100) return false;
		CStorageRaw *t = dynamic_cast<CStorageRaw *>(it->second);
		++it;
		if (it == orphans.end() || it->first != 0x0110) return false;
		CStorageRaw *f = dynamic_cast<CStorageRaw *>(it->second);
		++it;
		uint32 v;
		if (!readU32(t, v) || !readU32(f, v)) return false;
		out.Times.push_back(t);
		out.Flags.push_back(f);
	}
	if (it == orphans.end() || it->first != 0x0140) return false;
	out.State = dynamic_cast<CStorageRaw *>(it->second);
	uint32 v;
	if (!readU32(out.State, v)) return false;
	out.Keys = n;
	return true;
}

} /* anonymous namespace */

COnOffController::COnOffController(CSceneClass *ctrl)
    : m_Object(ctrl)
{
}

bool COnOffController::valid() const
{
	SOnOffLayout l;
	return onOffLayout(m_Object, l);
}

bool COnOffController::initialState() const
{
	SOnOffLayout l;
	uint32 v = 0;
	if (onOffLayout(m_Object, l)) readU32(l.State, v);
	return v != 0;
}

std::vector<sint32> COnOffController::toggleTimes() const
{
	std::vector<sint32> res;
	SOnOffLayout l;
	if (!onOffLayout(m_Object, l)) return res;
	for (uint k = 0; k < l.Keys; ++k)
	{
		uint32 v;
		readU32(l.Times[k], v);
		res.push_back((sint32)v);
	}
	return res;
}

bool COnOffController::stateAt(sint32 tick) const
{
	bool s = initialState();
	std::vector<sint32> t = toggleTimes();
	for (size_t i = 0; i < t.size(); ++i)
		if (t[i] <= tick) s = !s;
	return s;
}

bool COnOffController::setInitialState(bool state, std::string &err)
{
	SOnOffLayout l;
	if (!onOffLayout(m_Object, l))
	{
		err = "not an On/Off controller with the known chunk layout";
		return false;
	}
	writeU32(l.State, state ? 1 : 0);
	return true;
}

bool COnOffController::setStateAt0(bool state, std::string &err)
{
	if (!valid())
	{
		err = "not an On/Off controller with the known chunk layout";
		return false;
	}
	if (stateAt(0) == state) return true;
	return setInitialState(!initialState(), err);
}

bool COnOffController::setToggleTimes(const std::vector<sint32> &times, std::string &err)
{
	SOnOffLayout l;
	if (!onOffLayout(m_Object, l))
	{
		err = "not an On/Off controller with the known chunk layout";
		return false;
	}
	for (size_t i = 1; i < times.size(); ++i)
	{
		if (times[i] <= times[i - 1])
		{
			err = "toggle times must be strictly increasing";
			return false;
		}
	}
	if (times.size() == l.Keys)
	{
		for (size_t k = 0; k < times.size(); ++k)
			writeU32(l.Times[k], (uint32)times[k]);
		return true;
	}
	CStorageContainer::TStorageObjectContainer chunks;
	for (size_t k = 0; k < times.size(); ++k)
	{
		CStorageRaw *t = new CStorageRaw();
		writeU32(t, (uint32)times[k]);
		CStorageRaw *f = new CStorageRaw();
		uint32 flags = 0;
		if (k < l.Keys) readU32(l.Flags[k], flags);
		writeU32(f, flags);
		chunks.push_back(CStorageContainer::TStorageObjectWithId(0x0100, t));
		chunks.push_back(CStorageContainer::TStorageObjectWithId(0x0110, f));
	}
	if (!m_Object->spliceOrphans(l.CountPos + 1, l.Keys * 2, chunks))
	{
		for (CStorageContainer::TStorageObjectIterator it = chunks.begin(); it != chunks.end(); ++it)
			delete it->second;
		err = "the controller's chunks could not be replaced (not parsed)";
		return false;
	}
	writeU32(l.Count, (uint32)times.size());
	return true;
}

// ---------------------------------------------------------------------------------------------

namespace {

// The key holding the value at tick 0 of a keyed float controller: before the first key the first,
// after the last the last, else the key at tick 0. False when tick 0 lies between two keys.
bool keyAt0(const std::vector<sint32> &times, uint &key)
{
	const uint n = (uint)times.size();
	if (times[0] >= 0) key = 0;
	else if (times[n - 1] <= 0) key = n - 1;
	else
	{
		for (uint k = 0; k < n; ++k)
		{
			if (times[k] == 0)
			{
				key = k;
				return true;
			}
		}
		return false;
	}
	return true;
}

void floatKeys(CSceneClass *controller, std::vector<sint32> &times, std::vector<float> &values)
{
	times.clear();
	values.clear();
	if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller))
	{
		for (uint k = 0; k < lin->keyCount(); ++k)
		{
			times.push_back(lin->keys()[k].Time);
			values.push_back(lin->keys()[k].Val);
		}
	}
	else if (CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(controller))
	{
		for (uint k = 0; k < bez->keyCount(); ++k)
		{
			times.push_back(bez->keys()[k].Time);
			values.push_back(bez->keys()[k].Val);
		}
	}
}

} // namespace

bool canSetFloatControllerAt0(CSceneClass *controller, std::string &why)
{
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller);
	CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(controller);
	if (!lin && !bez)
	{
		why = "not a Linear or Bezier Float controller";
		return false;
	}
	CControlKeyFramerBase *kf = lin ? (CControlKeyFramerBase *)lin : (CControlKeyFramerBase *)bez;
	const std::string name = ucstring(controller->classDesc()->displayName()).toUtf8();
	if (kf->keyCount() == 0)
	{
		uint size = 0;
		kf->defaultValue(size);
		if (size == 4) return true;
		why = "its " + name + " controller has neither keys nor a value of its own";
		return false;
	}
	std::vector<sint32> times;
	std::vector<float> values;
	floatKeys(controller, times, values);
	uint key;
	if (!keyAt0(times, key))
	{
		why = "tick 0 lies between two keys of its " + name + " controller, where its value is interpolated";
		return false;
	}
	sint32 rs, re;
	if (lin && lin->range(rs, re) && (rs != times.front() || re != times.back()))
	{
		why = "the range of its Linear Float controller (" + NLMISC::toString(rs) + " to " + NLMISC::toString(re) + ") is not the span of its keys, which writing a key would set";
		return false;
	}
	return true;
}

bool setFloatControllerAt0(CSceneClass *controller, float value, std::string &err)
{
	if (!canSetFloatControllerAt0(controller, err)) return false;
	CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(controller);
	if (kf->keyCount() == 0) return kf->setDefaultFloat(value);
	std::vector<sint32> times;
	std::vector<float> values;
	floatKeys(controller, times, values);
	uint key = 0;
	keyAt0(times, key);
	if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller))
	{
		values[key] = value;
		return lin->setKeys(times, values, err);
	}
	return dynamic_cast<CControlFloatBezier *>(controller)->setKeyValue(key, value, err);
}

// ---------------------------------------------------------------------------------------------

namespace {

const uint16 s_StdShaderBlock = 0;
const uint16 s_StdExtendedBlock = 1;
const uint16 s_StdMapsBlock = 3;
const uint16 s_StdMapsEnables = 0;
const uint16 s_StdMapsMaps = 1;
const uint s_StdDiffuseMap = 1;
const uint16 s_TexmapsMaskChunk = 0x5003;

} // namespace

CStdMatDelegate::CStdMatDelegate(CSceneClass *stdmat)
    : m_Material(nullptr)
    , m_Shader(nullptr)
    , m_ShaderBlock(nullptr)
    , m_ExtendedBlock(nullptr)
    , m_MapsBlock(nullptr)
    , m_BlinnBlock(nullptr)
{
	if (!stdmat || stdmat->classDesc()->classId() != CLASSID_STDMAT2) return;
	m_Material = stdmat;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(stdmat);
	for (uint r = 0; rm && r < rm->nbReferences(); ++r)
	{
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(rm->getReference(r));
		if (!pb2 || !pb2->hasHeader()) continue;
		if (pb2->blockId() == s_StdShaderBlock && !m_ShaderBlock) m_ShaderBlock = pb2;
		if (pb2->blockId() == s_StdExtendedBlock && !m_ExtendedBlock) m_ExtendedBlock = pb2;
		if (pb2->blockId() == s_StdMapsBlock && !m_MapsBlock) m_MapsBlock = pb2;
	}
	m_Shader = rm && rm->nbReferences() > 2 ? dynamic_cast<CSceneClass *>(rm->getReference(2)) : nullptr;
	CReferenceMaker *srm = dynamic_cast<CReferenceMaker *>(m_Shader);
	if (m_Shader && m_Shader->classDesc()->classId() == CLASSID_BLINN)
	{
		for (uint r = 0; srm && r < srm->nbReferences() && !m_BlinnBlock; ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(srm->getReference(r));
			if (pb2 && pb2->hasHeader() && pb2->blockId() == 0) m_BlinnBlock = pb2;
		}
	}
}

const char *CStdMatDelegate::valueName(TValue v)
{
	static const char *names[NumValues] = { "twoSided", "opacity", "ambient", "diffuse", "specular", "specularLevel", "glossiness", "selfIllumColor", "selfIllumAmount", "useSelfIllumColor" };
	return (uint)v < (uint)NumValues ? names[v] : "?";
}

CParamBlock2 *CStdMatDelegate::valueBlock(TValue v, uint16 &id) const
{
	// Blinn block 0 ids of ambient, diffuse, specular, specular level, glossiness, self
	// illumination colour, amount, use colour
	switch (v)
	{
	case TwoSided: id = 2; return m_ShaderBlock;
	case Opacity: id = 1; return m_ExtendedBlock;
	case Ambient: id = 0; return m_BlinnBlock;
	case Diffuse: id = 1; return m_BlinnBlock;
	case Specular: id = 2; return m_BlinnBlock;
	case SpecularLevel: id = 9; return m_BlinnBlock;
	case Glossiness: id = 10; return m_BlinnBlock;
	case SelfIllumColor: id = 8; return m_BlinnBlock;
	case SelfIllumAmount: id = 7; return m_BlinnBlock;
	case UseSelfIllumColor: id = 6; return m_BlinnBlock;
	default: id = 0; return nullptr;
	}
}

bool CStdMatDelegate::canSetValue(TValue v, std::string &why) const
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlock(v, id);
	if (!m_Material)
	{
		why = "not a Standard material";
		return false;
	}
	if (!pb2)
	{
		why = (v != TwoSided && v != Opacity && (!m_Shader || m_Shader->classDesc()->classId() != CLASSID_BLINN))
		    ? "the shader is a " + (m_Shader ? ucstring(m_Shader->classDesc()->displayName()).toUtf8() : std::string("missing one")) + ", not Blinn"
		    : std::string("the block that holds it is missing");
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p)
	{
		why = "it is not stored";
		return false;
	}
	if (p->IsTab || !p->HasConstant)
	{
		CSceneClass *ctrl = dynamic_cast<CSceneClass *>(pb2->refValue(*p));
		why = "a " + (ctrl ? ucstring(ctrl->classDesc()->displayName()).toUtf8() : std::string("missing")) + " controller drives it";
		return false;
	}
	const bool fits = (v == TwoSided || v == UseSelfIllumColor)                  ? CParamBlock2::typeIsBool(p->Type)
	    : (v == Ambient || v == Diffuse || v == Specular || v == SelfIllumColor) ? CParamBlock2::typeIsColor(p->Type)
	                                                                             : CParamBlock2::typeIsFloat(p->Type);
	if (!fits)
	{
		why = "it is stored with another type";
		return false;
	}
	return true;
}

bool CStdMatDelegate::setBool(TValue v, bool value, std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlock(v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setBool(id, value)) return true;
	err = "the constant does not take a boolean";
	return false;
}

bool CStdMatDelegate::setFloat(TValue v, float value, std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlock(v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setFloat(id, value)) return true;
	err = "the constant does not take a float";
	return false;
}

bool CStdMatDelegate::setColor(TValue v, const float rgb[3], std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlock(v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setColor(id, rgb)) return true;
	err = "the constant does not take a colour";
	return false;
}

CSceneClass *CStdMatDelegate::texmapsObject() const
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(m_Material);
	return rm && rm->nbReferences() > 1 ? dynamic_cast<CSceneClass *>(rm->getReference(1)) : nullptr;
}

void CStdMatDelegate::writtenObjects(std::vector<std::pair<CSceneClass *, CSceneClass *>> &out) const
{
	if (!m_Material) return;
	if (m_ShaderBlock) out.push_back(std::make_pair((CSceneClass *)m_ShaderBlock, m_Material));
	if (m_ExtendedBlock) out.push_back(std::make_pair((CSceneClass *)m_ExtendedBlock, m_Material));
	if (m_MapsBlock) out.push_back(std::make_pair((CSceneClass *)m_MapsBlock, m_Material));
	if (CSceneClass *texmaps = texmapsObject()) out.push_back(std::make_pair(texmaps, m_Material));
	if (m_Shader) out.push_back(std::make_pair(m_Shader, m_Material));
	if (m_BlinnBlock) out.push_back(std::make_pair((CSceneClass *)m_BlinnBlock, m_Shader));
}

bool CStdMatDelegate::canSetDiffuseMap(bool setMap, std::string &why) const
{
	CReferenceMaker *texmaps = dynamic_cast<CReferenceMaker *>(texmapsObject());
	const CParamBlock2::SParam *maps = m_MapsBlock ? m_MapsBlock->findParam(s_StdMapsMaps) : nullptr;
	const CParamBlock2::SParam *enables = m_MapsBlock ? m_MapsBlock->findParam(s_StdMapsEnables) : nullptr;
	CStorageRaw *mask = findOrphanRaw(dynamic_cast<CSceneClass *>(texmaps), s_TexmapsMaskChunk);
	const uint e = s_StdDiffuseMap;
	const bool entry = texmaps && texmaps->nbReferences() > 2 * e + 1 && texmaps->getReference(2 * e);
	const bool layout = texmaps && maps && enables && mask && mask->Value.size() == 4 && (!setMap || entry) && maps->IsTab && enables->IsTab
	    && maps->TabComplete && enables->TabComplete && maps->baseType() == CParamBlock2::TYPE_TEXMAP && enables->baseType() == CParamBlock2::TYPE_BOOL
	    && maps->TabI.size() > e && enables->TabI.size() > e && maps->TabFlags.size() > e && enables->TabFlags.size() > e
	    && (maps->TabFlags[e] & 0x40) != 0 && (enables->TabFlags[e] & 0x40) != 0;
	if (layout) return true;
	why = "the Standard material holds no diffuse map entry of the known layout";
	return false;
}

bool CStdMatDelegate::setDiffuseMap(CSceneClass *texmap, sint32 storageIndex, std::string &err)
{
	if (!canSetDiffuseMap(texmap != nullptr, err)) return false;
	const uint e = s_StdDiffuseMap;
	if (!m_MapsBlock->setTabRefIndex(s_StdMapsMaps, e, texmap ? storageIndex : -1) || !m_MapsBlock->setTabBool(s_StdMapsEnables, e, texmap != nullptr))
	{
		err = "the map table did not take the diffuse map";
		return false;
	}
	CReferenceMaker *texmaps = dynamic_cast<CReferenceMaker *>(texmapsObject());
	if (texmap || texmaps->nbReferences() > 2 * e + 1) texmaps->setReference(2 * e + 1, dynamic_cast<CReferenceMaker *>(texmap));
	CStorageRaw *mask = findOrphanRaw(dynamic_cast<CSceneClass *>(texmaps), s_TexmapsMaskChunk);
	uint32 bits;
	readU32(mask, bits);
	writeU32(mask, texmap ? (bits | (1u << e)) : (bits & ~(1u << e)));
	return true;
}

} /* namespace PMAXMTL */

/* end of file */
