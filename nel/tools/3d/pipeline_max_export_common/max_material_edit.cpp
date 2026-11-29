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

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace PMAXMTL {

const NLMISC::CClassId CLASSID_NEL_MATERIAL(0x64c75fec, 0x222b9eb9);
const NLMISC::CClassId CLASSID_NEL_MULTI_BITMAP(0x5a8003f9, 0x043e0955);
const NLMISC::CClassId CLASSID_BITMAP_TEX(0x00000240, 0x00000000);
const NLMISC::CClassId CLASSID_UVGEN(0x00000100, 0x00000000);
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
	if (bitmapTex->version() >= 0x2012)
	{
		why = "files of this version keep texture paths in an asset stream that is not decoded";
		return BitmapPathAsset;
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

bool CUVGenPlacement::setMapChannel(sint32 channel, std::string &err)
{
	CStorageRaw *raw = m_Object ? findOrphanRaw(m_Object, 0x900b) : nullptr;
	uint32 v;
	if (!readU32(raw, v))
	{
		err = "the placement stores no map channel chunk (0x900b)";
		return false;
	}
	if (channel < 0 || channel > 99)
	{
		err = "map channels are 0 to 99";
		return false;
	}
	writeU32(raw, (uint32)channel);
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

} /* namespace PMAXMTL */

/* end of file */
