/**
 * \file bitmap_tex.cpp
 * \brief CBitmapTex
 * \date 2012-08-22 08:56GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CBitmapTex
 */

/*
 * Copyright (C) 2012  by authors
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
#include "bitmap_tex.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

// Project includes
#include "param_block.h"
#include "param_block_2.h"
#include "../stored_text.h"
#include "std_uv_gen.h"

using namespace std;

#define PMB_BMTEX_APPLY_PARAM 6
#define PMB_BMTEX_BITMAP_PARAM 13
#define PMB_BMTEX_FILENAME_PARAM 16
#define PMB_PBBITMAP_INFO_CHUNK_ID 0x1201
#define PMB_PBBITMAP_PATH_CHUNK_ID 0x1230
#define PMB_PBBITMAP_ASSET_CHUNK_ID 0x1260
#define PMB_SCLASS_UVGEN 0x00000c20
#define PMB_SCLASS_TEXTURE_OUTPUT 0x00000c40

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

namespace {

// Strict UTF-8 to UTF-16 (no NUL): decoding and encoding again must give the same bytes.
// Whether the legacy file name (8-bit) holds a path (UTF-8): the same text, without regard to case,
// where the path is taken in the form the 8-bit text can hold it.
bool legacyHoldsPath(const std::string &legacyBytes, const std::string &pathUtf8)
{
	return NLMISC::nlstricmp(storedTextToUtf8(legacyBytes), storedTextToUtf8(utf8ToStoredText(pathUtf8))) == 0;
}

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
	while (!us.empty() && us[us.size() - 1] == 0)
		us.resize(us.size() - 1);
	return us.toUtf8();
}

} /* anonymous namespace */

CBitmapTex::CBitmapTex(CScene *scene) : CTexmap(scene)
{

}

CBitmapTex::~CBitmapTex()
{

}

const ucstring CBitmapTex::DisplayName = ucstring("Bitmap");
const char *CBitmapTex::InternalName = "BitmapTex";
const NLMISC::CClassId CBitmapTex::ClassId = NLMISC::CClassId(0x00000240, 0x00000000);
const TSClassId CBitmapTex::SuperClassId = 0x00000c10;
const CBitmapTexClassDesc BitmapTexClassDesc(&DllPluginDescBuiltin);

void CBitmapTex::parse(uint16 version, uint filter)
{
	CTexmap::parse(version);
}

void CBitmapTex::clean()
{
	CTexmap::clean();
}

void CBitmapTex::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim (and as edited in place)
	CTexmap::build(version);
}

void CBitmapTex::disown()
{
	CTexmap::disown();
}

void CBitmapTex::init()
{
	CTexmap::init();
}

bool CBitmapTex::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CTexmap::inherits(classId);
}

const ISceneClassDesc *CBitmapTex::classDesc() const
{
	return &BitmapTexClassDesc;
}

CParamBlock2 *CBitmapTex::paramsBlock() const
{
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(this, blocks);
	return blocks.empty() ? nullptr : blocks[0];
}

CStdUVGen *CBitmapTex::placement() const
{
	for (uint i = 0; i < nbReferences(); ++i)
	{
		CReferenceMaker *r = getReference(i);
		if (r && r->classDesc()->superClassId() == PMB_SCLASS_UVGEN) return dynamic_cast<CStdUVGen *>(r);
	}
	return nullptr;
}

CReferenceMaker *CBitmapTex::output() const
{
	for (uint i = 0; i < nbReferences(); ++i)
	{
		CReferenceMaker *r = getReference(i);
		if (r && r->classDesc()->superClassId() == PMB_SCLASS_TEXTURE_OUTPUT) return r;
	}
	return nullptr;
}

void CBitmapTex::editedObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &out) const
{
	CSceneClass *self = const_cast<CBitmapTex *>(this);
	if (CParamBlock2 *pb2 = paramsBlock()) out.push_back(std::make_pair((CSceneClass *)pb2, self));
	CStdUVGen *uv = placement();
	if (!uv) return;
	out.push_back(std::make_pair((CSceneClass *)uv, self));
	CParamBlock *pblock = uv->paramBlock();
	if (!pblock) return;
	out.push_back(std::make_pair((CSceneClass *)pblock, (CSceneClass *)uv));
	for (uint r = 0; r < pblock->nbReferences(); ++r)
		if (CReferenceMaker *ctrl = pblock->getReference(r)) out.push_back(std::make_pair((CSceneClass *)ctrl, (CSceneClass *)pblock));
}

// ---------------------------------------------------------------------------------------------
// Crop

bool CBitmapTex::cropValue(TCrop c, float &out) const
{
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2 ? pb2->findParam((uint16)c) : nullptr;
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->F[0];
	return true;
}

bool CBitmapTex::cropApply(bool &out) const
{
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2 ? pb2->findParam(PMB_BMTEX_APPLY_PARAM) : nullptr;
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->I != 0;
	return true;
}

bool CBitmapTex::canSetCropValue(TCrop c, std::string &why) const
{
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2 ? pb2->findParam((uint16)c) : nullptr;
	if (p && !p->IsTab && p->HasConstant && CParamBlock2::typeIsFloat(p->Type)) return pb2->canWrite((uint16)c, why);
	why = "the crop value is not stored as a constant float";
	return false;
}

bool CBitmapTex::setCropValue(TCrop c, float value, std::string &err)
{
	if (!canSetCropValue(c, err)) return false;
	return paramsBlock()->setFloat((uint16)c, value);
}

bool CBitmapTex::canSetCropApply(std::string &why) const
{
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2 ? pb2->findParam(PMB_BMTEX_APPLY_PARAM) : nullptr;
	if (p && !p->IsTab && p->HasConstant && (CParamBlock2::typeIsBool(p->Type) || CParamBlock2::typeIsInt(p->Type))) return pb2->canWrite(PMB_BMTEX_APPLY_PARAM, why);
	why = "the crop's apply flag is not stored as a constant";
	return false;
}

bool CBitmapTex::setCropApply(bool apply, std::string &err)
{
	if (!canSetCropApply(err)) return false;
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2->findParam(PMB_BMTEX_APPLY_PARAM);
	return CParamBlock2::typeIsBool(p->Type) ? pb2->setBool(PMB_BMTEX_APPLY_PARAM, apply) : pb2->setInt(PMB_BMTEX_APPLY_PARAM, apply ? 1 : 0);
}

// ---------------------------------------------------------------------------------------------
// Path

CStorageContainer *CBitmapTex::bitmapContainer() const
{
	CParamBlock2 *pb2 = paramsBlock();
	return pb2 ? pb2->bitmapContainer(PMB_BMTEX_BITMAP_PARAM) : nullptr;
}

CStorageRaw *CBitmapTex::pathChunk() const
{
	CStorageContainer *c = bitmapContainer();
	if (!c || c->findStorageObject(PMB_PBBITMAP_ASSET_CHUNK_ID)) return nullptr;
	CStorageRaw *raw = dynamic_cast<CStorageRaw *>(c->findStorageObject(PMB_PBBITMAP_PATH_CHUNK_ID));
	return raw && (raw->Value.size() % 2) == 0 ? raw : nullptr;
}

CBitmapTex::TPathLayout CBitmapTex::pathLayout(std::string &why) const
{
	why.clear();
	CParamBlock2 *pb2 = paramsBlock();
	if (!pb2 || !pb2->hasHeader() || pb2->blockId() != 0)
	{
		why = "the bitmap texmap has no parameter block of block id 0";
		return PathUnknown;
	}
	const CParamBlock2::SParam *p = pb2->findParam(PMB_BMTEX_BITMAP_PARAM);
	if (!p || p->baseType() != CParamBlock2::TYPE_BITMAP)
	{
		why = "the bitmap parameter is not stored";
		return PathNone;
	}
	CStorageContainer *c = bitmapContainer();
	if (!c)
	{
		why = "no bitmap is stored (no PBBitmap container)";
		return PathNone;
	}
	if (c->findStorageObject(PMB_PBBITMAP_ASSET_CHUNK_ID))
	{
		why = "the bitmap is stored as an asset reference; its path is in an asset stream that is not decoded";
		return PathAsset;
	}
	IStorageObject *path = c->findStorageObject(PMB_PBBITMAP_PATH_CHUNK_ID);
	if (!path)
	{
		why = "the bitmap stores no path";
		return PathNone;
	}
	if (c->chunks().empty() || c->chunks().front().first != PMB_PBBITMAP_INFO_CHUNK_ID || !pathChunk())
	{
		why = "the PBBitmap container does not have the known layout";
		return PathUnknown;
	}
	// The text encoding of the path is known for the checked versions only
	if (!layoutVersionKnown(why)) return PathUnknown;
	return PathInline;
}

bool CBitmapTex::path(std::string &utf8, std::string &err) const
{
	CStorageRaw *raw = pathChunk();
	if (!raw)
	{
		pathLayout(err);
		if (err.empty()) err = "the bitmap stores no readable path";
		return false;
	}
	utf8 = utf16BytesToUtf8(raw->Value);
	return true;
}

const std::vector<uint8> *CBitmapTex::pathBytes() const
{
	CStorageRaw *raw = pathChunk();
	return raw ? &raw->Value : nullptr;
}

bool CBitmapTex::legacyFileName(std::string &bytes) const
{
	CParamBlock2 *pb2 = paramsBlock();
	return pb2 && pb2->getString(PMB_BMTEX_FILENAME_PARAM, bytes);
}

bool CBitmapTex::canSetPath(const std::string &utf8, std::string &why) const
{
	if (pathLayout(why) != PathInline) return false;
	// The stored path in the form the edit writes: UTF-16 code units without a NUL, which give the
	// same units back through UTF-8 (the reader drops trailing NULs, which the edit would not keep)
	const std::vector<uint8> &stored = pathChunk()->Value;
	ucstring units;
	units.resize(stored.size() / 2);
	for (ucstring::size_type i = 0; i < units.size(); ++i)
		units[i] = (ucchar)(stored[i * 2] | (stored[i * 2 + 1] << 8));
	for (ucstring::size_type i = 0; i < units.size(); ++i)
	{
		if (units[i] == 0)
		{
			why = NLMISC::toString("the stored path has a NUL at character %u of %u; the edit would not write it back in the form it was read", (uint32)i, (uint32)units.size());
			return false;
		}
	}
	if (NLMISC::CUtfStringView(NLMISC::CUtfStringView(units).toUtf8()).toUtf16() != units)
	{
		why = "the stored path is not valid UTF-16 (an unpaired surrogate); the edit would not write it back in the form it was read";
		return false;
	}
	ucstring us;
	if (!utf8ToUtf16(utf8, us, why)) return false;
	// The legacy file name parameter follows a path it held, and holds 8-bit text only
	std::string oldPath, err;
	path(oldPath, err);
	const CParamBlock2::SParam *p16 = paramsBlock()->findParam(PMB_BMTEX_FILENAME_PARAM);
	const bool follows = p16 && !p16->IsTab && p16->HasConstant && !p16->StringNull && !p16->S.empty() && legacyHoldsPath(p16->S, oldPath);
	if (follows && !paramsBlock()->canWrite(PMB_BMTEX_FILENAME_PARAM, why)) return false;
	return true;
}

bool CBitmapTex::setPath(const std::string &utf8, std::string &err, uint *replaced)
{
	if (replaced) *replaced = 0;
	if (!canSetPath(utf8, err)) return false;
	ucstring us;
	utf8ToUtf16(utf8, us, err);
	std::string oldPath;
	path(oldPath, err);
	// The legacy file name parameter follows when it held the same path
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p16 = pb2->findParam(PMB_BMTEX_FILENAME_PARAM);
	const bool updateLegacy = p16 && !p16->IsTab && p16->HasConstant && !p16->StringNull && !p16->S.empty()
	    && (p16->baseType() == CParamBlock2::TYPE_FILENAME || p16->baseType() == CParamBlock2::TYPE_STRING)
	    && legacyHoldsPath(p16->S, oldPath);
	if (updateLegacy && !pb2->setString(PMB_BMTEX_FILENAME_PARAM, utf8, err, replaced)) return false;
	CStorageRaw *raw = pathChunk();
	raw->Value.resize(us.size() * 2);
	for (ucstring::size_type i = 0; i < us.size(); ++i)
	{
		raw->Value[i * 2] = (uint8)(us[i] & 0xff);
		raw->Value[i * 2 + 1] = (uint8)((us[i] >> 8) & 0xff);
	}
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
