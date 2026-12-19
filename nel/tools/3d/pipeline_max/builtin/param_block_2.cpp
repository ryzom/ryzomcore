/**
 * \file param_block_2.cpp
 * \brief CParamBlock2
 * \date 2012-08-22 08:57GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * CParamBlock2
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
#include "param_block_2.h"

#include "../stored_text.h"

// STL includes
#include <cstring>
#include <sstream>

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../config.h"
#include "../storage_bytes.h"
#include "control_keyframer.h"

using namespace std;
// using namespace NLMISC;

#define PMB_PB2_HEADER_CHUNK_ID 0x0009
#define PMB_PB2_PARAM_CHUNK_ID 0x000e
// version 3 / early version 4 ParamBlock2 parameter records use chunk id 0x000a with an 11-byte
// header (vs modern 0x000e's 15-byte header): { u16 id, u16 type, 6 opaque, u8 flagByte,
// payload }. Same flag 0x40/0xc0 = constant, tab layout (count + per-element flag+value),
// and type enum. Snowballs version 3 (Scene 0x2004) is entirely 0x000a; the Ryzom version 9+ corpus
// is 0x000e. Both must round-trip (raw authoritative) and decode for export.
#define PMB_PB2_PARAM_CHUNK_ID_MAX3 0x000a
#define PMB_PB2_PARAM_HDR_MODERN 15
#define PMB_PB2_PARAM_HDR_MAX3 11

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

bool CParamBlock2::SParam::typeIsRefKind(uint16 type)
{
	switch (type & 0x07ff)
	{
	case TYPE_MTL:
	case TYPE_TEXMAP:
	case TYPE_NODE:
	case TYPE_REFTARG:
		return true;
	}
	return false;
}

bool CParamBlock2::typeIsFloat(uint16 type)
{
	switch (type & 0x07ff)
	{
	case TYPE_FLOAT:
	case TYPE_ANGLE:
	case TYPE_PCNT_FRAC:
	case TYPE_WORLD:
	case TYPE_COLOR_CHANNEL:
		return true;
	}
	return false;
}

bool CParamBlock2::typeIsInt(uint16 type)
{
	switch (type & 0x07ff)
	{
	case TYPE_INT:
	case TYPE_TIMEVALUE:
	case TYPE_RADIOBTN_INDEX:
		return true;
	}
	return false;
}

bool CParamBlock2::typeIsColor(uint16 type)
{
	switch (type & 0x07ff)
	{
	case TYPE_RGBA:
	case TYPE_POINT3:
	case TYPE_HSV:
		return true;
	}
	return false;
}

bool CParamBlock2::typeOfScriptKeyword(const std::string &keyword, uint16 &type)
{
	std::string n = NLMISC::toLowerAscii(keyword);
	bool tab = false;
	if (n.size() > 3 && n.substr(n.size() - 3) == "tab")
	{
		tab = true;
		n = n.substr(0, n.size() - 3);
	}
	uint16 c;
	if (n == "boolean") c = TYPE_BOOL;
	else if (n == "integer") c = TYPE_INT;
	else if (n == "float") c = TYPE_FLOAT;
	else if (n == "color") c = TYPE_RGBA;
	else if (n == "percent") c = TYPE_PCNT_FRAC;
	else if (n == "texturemap") c = TYPE_TEXMAP;
	else if (n == "string") c = TYPE_STRING;
	else if (n == "filename") c = TYPE_FILENAME;
	else if (n == "worldunits") c = TYPE_WORLD;
	else if (n == "angle") c = TYPE_ANGLE;
	else if (n == "point3") c = TYPE_POINT3;
	else if (n == "material") c = TYPE_MTL;
	else if (n == "node") c = TYPE_NODE;
	else if (n == "bitmap") c = TYPE_BITMAP;
	else if (n == "maxobject") c = TYPE_REFTARG;
	else return false;
	type = (uint16)(c | (tab ? TYPE_TAB_FLAG : 0));
	return true;
}

CParamBlock2::CParamBlock2(CScene *scene)
    : CReferenceTarget(scene)
    , m_HasHeader(false)
    , m_ScriptVersion(0)
    , m_BlockId(0)
    , m_ParamCount(0)
    , m_OwnerStorageIndex(0)
{

}

CParamBlock2::~CParamBlock2()
{

}

const ucstring CParamBlock2::DisplayName = ucstring("ParamBlock2");
const char *CParamBlock2::InternalName = "ParamBlock2";
const char *CParamBlock2::InternalNameUnknown = "ParamBlock2Unknown";
const NLMISC::CClassId CParamBlock2::ClassId = NLMISC::CClassId(0x00000082, 0x00000000); /* Not official, please correct */
const TSClassId CParamBlock2::SuperClassId = 0x00000082;
const CParamBlock2ClassDesc ParamBlock2ClassDesc(&DllPluginDescBuiltin);

void CParamBlock2::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
		decodeModel();
}

void CParamBlock2::clean()
{
	CReferenceTarget::clean();
}

void CParamBlock2::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: the base re-emits every (possibly modified in place)
	// orphaned chunk verbatim, so roundtrip is byte-exact for every unmodified parameter.
	CReferenceTarget::build(version);
}

void CParamBlock2::disown()
{
	m_Params.clear();
	m_HasHeader = false;
	m_ScriptVersion = 0;
	m_BlockId = 0;
	m_ParamCount = 0;
	m_OwnerStorageIndex = 0;
	CReferenceTarget::disown();
}

void CParamBlock2::init()
{
	CReferenceTarget::init();
}

bool CParamBlock2::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *CParamBlock2::classDesc() const
{
	return &ParamBlock2ClassDesc;
}

// Shared body for modern 0x000e (hdr=15) and version 3 0x000a (hdr=11) parameter records.
// Layout after the type word: (hdr-5) opaque bytes, then flagByte at [hdr-1], payload at [hdr].
static void decodeParamRecord(CParamBlock2::SParam &p, CStorageRaw *raw, size_t hdr,
	sint &refSlot, std::vector<CParamBlock2::SParam> &out)
{
	typedef CParamBlock2::SParam SParam; // C++03 (VS2008 x87 reference build)
	if (!raw || raw->Value.size() < hdr) return;
	memcpy(&p.Id, nlVectorData(raw->Value), 2);
	memcpy(&p.Type, nlVectorData(raw->Value) + 2, 2);
	p.Chunk = raw;
	p.IsTab = (p.Type & CParamBlock2::TYPE_TAB_FLAG) != 0;
	const uint8 flagByte = raw->Value[hdr - 1];
	const bool refKind = SParam::typeIsRefKind(p.baseType());
	// 0x40 = constant (modern); version 3 also uses 0xc0 for the same (animatable-but-constant).
	const bool isConstant = (flagByte & 0x40) != 0;
	const uint8 *payload = nlVectorData(raw->Value) + hdr;
	const size_t payloadSize = raw->Value.size() - hdr;

	if (p.IsTab)
	{
		// Tab: after the record flag byte, u32 count then per-element (u8 flag + value).
		// version 3 tabs often have record flag 0x00 (not 0x40); count still follows at payload[0].
		const uint8 *base0 = nlVectorData(raw->Value);
		const uint8 *q = payload;
		const uint8 *end = base0 + raw->Value.size();
		// Modern puts the record flag at [hdr-1] and count at payload start. version 3 tabs put
		// count at payload start too (flag at [hdr-1] is 0x00). Same walk for both.
		if (q + 4 <= end)
		{
			uint32 count;
			memcpy(&count, q, 4);
			q += 4;
			p.TabCount = count;
			const uint16 base = p.baseType();
			if (base == CParamBlock2::TYPE_STRING || base == CParamBlock2::TYPE_FILENAME)
			{
				// Variable-size elements: u8 flag, sint32 size including the terminator (-1 = a
				// null string, no bytes follow), bytes.
				uint32 e = 0;
				for (; e < count && q + 5 <= end; ++e)
				{
					p.TabFlags.push_back(*q);
					++q;
					p.TabOff.push_back((uint32)(q - base0));
					sint32 size;
					memcpy(&size, q, 4);
					q += 4;
					if (size < 0)
					{
						p.TabS.push_back(std::string());
						p.TabSNull.push_back(1);
						continue;
					}
					if ((size_t)(end - q) < (size_t)size) break;
					std::string s((const char *)q, (size_t)size);
					while (!s.empty() && s[s.size() - 1] == '\0') s.resize(s.size() - 1);
					p.TabS.push_back(s);
					p.TabSNull.push_back(0);
					q += size;
				}
				p.TabComplete = e == count && q == end;
				if (!p.TabComplete)
				{
					// Keep the element lists aligned when the walk stopped inside an element.
					p.TabFlags.resize(p.TabS.size());
					p.TabOff.resize(p.TabS.size());
				}
			}
			else
			{
				const uint elemSize = (base == CParamBlock2::TYPE_RGBA
				                          || base == CParamBlock2::TYPE_POINT3
				                          || base == CParamBlock2::TYPE_HSV)
				    ? 12u
				    : 4u;
				uint32 e = 0;
				for (; e < count && q + 1 + elemSize <= end; ++e)
				{
					p.TabFlags.push_back(*q);
					++q; // element flag
					p.TabOff.push_back((uint32)(q - base0));
					if (elemSize == 4)
					{
						sint32 iv;
						float fv;
						memcpy(&iv, q, 4);
						memcpy(&fv, q, 4);
						p.TabI.push_back(iv);
						p.TabF.push_back(fv);
					}
					else
					{
						float fv[3];
						memcpy(fv, q, 12);
						p.TabF.push_back(fv[0]);
						p.TabF.push_back(fv[1]);
						p.TabF.push_back(fv[2]);
						p.TabI.push_back(0);
					}
					q += elemSize;
				}
				p.TabComplete = e == count && q == end;
			}
			p.HasConstant = true;
		}
		out.push_back(p);
		return;
	}

	if (refKind || !isConstant)
	{
		// reftarget-kind params and controller-backed value params own the PB2's
		// reference slots in record order
		p.RefBacked = true;
		p.RefSlot = refSlot++;
	}
	// version 3 stores TYPE_TEXMAP / TYPE_MTL etc. as inline storage indices under flag 0x40
	// (e.g. 0xffffffff = none) rather than as PB2 reference slots — treat that as a constant
	// int for the consumer (std_maps TEXMAP_TAB already uses TabI storage indices).
	if (isConstant && payloadSize > 0)
	{
		p.HasConstant = true;
		p.PayloadOff = (uint32)hdr;
		switch (p.baseType())
		{
		case CParamBlock2::TYPE_FLOAT:
		case CParamBlock2::TYPE_ANGLE:
		case CParamBlock2::TYPE_PCNT_FRAC:
		case CParamBlock2::TYPE_WORLD:
		case CParamBlock2::TYPE_COLOR_CHANNEL:
			if (payloadSize >= 4) memcpy(&p.F[0], payload, 4);
			else p.HasConstant = false;
			break;
		case CParamBlock2::TYPE_INT:
		case CParamBlock2::TYPE_BOOL:
		case CParamBlock2::TYPE_TIMEVALUE:
		case CParamBlock2::TYPE_RADIOBTN_INDEX:
		case CParamBlock2::TYPE_TEXMAP:
		case CParamBlock2::TYPE_MTL:
		case CParamBlock2::TYPE_NODE:
		case CParamBlock2::TYPE_REFTARG:
		case CParamBlock2::TYPE_BITMAP:
			if (payloadSize >= 4) { memcpy(&p.I, payload, 4); p.F[0] = (float)p.I; }
			else p.HasConstant = false;
			// Inline reftarget constants don't own a PB2 reference slot.
			if (refKind) { p.RefBacked = false; p.RefSlot = -1; --refSlot; }
			break;
		case CParamBlock2::TYPE_RGBA:
		case CParamBlock2::TYPE_POINT3:
		case CParamBlock2::TYPE_HSV:
			if (payloadSize >= 12) memcpy(p.F, payload, 12);
			else p.HasConstant = false;
			break;
		case CParamBlock2::TYPE_STRING:
		case CParamBlock2::TYPE_FILENAME:
			if (payloadSize >= 4)
			{
				uint32 len;
				memcpy(&len, payload, 4);
				p.StringNull = len == 0xffffffffu;
				if (len > payloadSize - 4) len = (uint32)(payloadSize - 4);
				std::string s((const char *)payload + 4, len);
				while (!s.empty() && s[s.size() - 1] == '\0') s.resize(s.size() - 1);
				p.S = s;
			}
			break;
		default:
			p.HasConstant = false;
			break;
		}
	}
	out.push_back(p);
}

// Decode the header + parameter records from the orphaned chunks WITHOUT moving them (the raw
// chunks remain the serialization authority). Reference-slot counting mirrors the record order
// exactly so refValue resolves the same reference the original param block would.
void CParamBlock2::decodeModel()
{
	m_Params.clear();
	m_HasHeader = false;
	m_ScriptVersion = 0;
	m_BlockId = 0;
	m_ParamCount = 0;
	m_OwnerStorageIndex = 0;

	sint refSlot = 0;
	const TStorageObjectContainer &orphans = orphanedChunks();
	for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw) continue;
		if (it->first == PMB_PB2_HEADER_CHUNK_ID && raw->Value.size() >= 16)
		{
			// Header layout is the same across eras; only the magic word (0x2328 modern /
			// 0x0c1c version 3) differs — we don't gate on it.
			memcpy(&m_ScriptVersion, nlVectorData(raw->Value), 4);
			memcpy(&m_BlockId, nlVectorData(raw->Value) + 4, 2);
			memcpy(&m_ParamCount, nlVectorData(raw->Value) + 10, 2);
			memcpy(&m_OwnerStorageIndex, nlVectorData(raw->Value) + 12, 4);
			m_HasHeader = true;
		}
		else if (it->first == PMB_PB2_PARAM_CHUNK_ID && raw->Value.size() >= PMB_PB2_PARAM_HDR_MODERN)
		{
			SParam p;
			decodeParamRecord(p, raw, PMB_PB2_PARAM_HDR_MODERN, refSlot, m_Params);
		}
		else if (it->first == PMB_PB2_PARAM_CHUNK_ID_MAX3 && raw->Value.size() >= PMB_PB2_PARAM_HDR_MAX3)
		{
			SParam p;
			decodeParamRecord(p, raw, PMB_PB2_PARAM_HDR_MAX3, refSlot, m_Params);
		}
	}
}

bool CParamBlock2::buildContent(const SScriptBlockDef &block, uint16 sceneVersion, bool wideHeaders, uint32 ownerClassIndex, uint32 ownerStorageIndex, uint32 state,
    const std::vector<sint32> &references, std::vector<uint8> &content, std::string &why)
{
	const bool wide = wideHeaders;
	content.clear();
	// the two marks of the header are those of the version that saved the file
	uint16 mark, magic;
	if (sceneVersion == Version9)
	{
		mark = 0x1500;
		magic = 0x2328;
	}
	else if (sceneVersion == Version2010)
	{
		mark = 0x2100;
		magic = 0x2ee0;
	}
	else
	{
		why = NLMISC::toString("a parameter block is built for files of the Scene versions 0x%04x and 0x%04x, this file is 0x%04x", (uint32)Version9, (uint32)Version2010,
		    (uint32)sceneVersion);
		return false;
	}
	if (block.BlockId < 0 || block.BlockId > 0xffff || block.Params.size() > 0xffff)
	{
		why = "the definition of the block '" + block.Name + "' has no block id a header holds";
		return false;
	}
	// the records, and how many of the parameters are references
	std::vector<uint8> records;
	uint refs = 0;
	for (size_t i = 0; i < block.Params.size(); ++i)
	{
		const SScriptParamDef &p = block.Params[i];
		const std::string label = "parameter '" + p.Name + "' of the block '" + block.Name + "'";
		uint16 type;
		if (!typeOfScriptKeyword(p.Type, type) || (type & TYPE_TAB_FLAG))
		{
			why = label + " is of the type '" + p.Type + "', of which no record is built";
			return false;
		}
		for (size_t k = 0; k < p.Keywords.size(); ++k)
		{
			if (NLMISC::nlstricmp(p.Keywords[k], "type") == 0 || NLMISC::nlstricmp(p.Keywords[k], "default") == 0 || NLMISC::nlstricmp(p.Keywords[k], "ui") == 0) continue;
			why = label + " has the keyword '" + p.Keywords[k] + "', which the records that are built were not checked with";
			return false;
		}
		std::vector<uint8> record;
		bytesPut16(record, (uint16)i);
		bytesPut16(record, type);
		if (type == TYPE_TEXMAP)
		{
			if (p.HasDefault)
			{
				why = label + " is a texture with a default, which no record is built for";
				return false;
			}
			bytesPut16(record, 0);
			bytesPut16(record, 0);
			bytesPut16(record, 0x0081);
			bytesPut32(record, 0);
			record.push_back(0x40);
			++refs;
		}
		else
		{
			const bool isBool = type == TYPE_BOOL, isInt = type == TYPE_INT, isFloat = type == TYPE_FLOAT || type == TYPE_PCNT_FRAC, isColor = type == TYPE_RGBA;
			if (!isBool && !isInt && !isFloat && !isColor)
			{
				why = label + " is of the type '" + p.Type + "', of which no record is built";
				return false;
			}
			bytesPut16(record, 0);
			bytesPut16(record, 1);
			bytesPut16(record, (uint16)(p.HasDefault ? 0x0082 : 0x0080));
			bytesPut32(record, 0);
			record.push_back(0xc0);
			const SScriptValue::TKind kind = p.Default.Kind;
			if (!p.HasDefault)
			{
				bytesPut32(record, 0);
				if (isColor)
				{
					bytesPut32(record, 0);
					bytesPut32(record, 0);
				}
			}
			else if ((isBool || isInt) && (kind == SScriptValue::Bool || kind == SScriptValue::Int))
			{
				bytesPut32(record, (uint32)p.Default.I);
			}
			else if (isFloat && kind == SScriptValue::Float)
			{
				bytesPutFloat(record, p.Default.F[0]);
			}
			else if (isFloat && kind == SScriptValue::Int)
			{
				// the script wrote the default of a float as an integer
				bytesPutFloat(record, (float)p.Default.I);
			}
			else if (isColor && kind == SScriptValue::Color)
			{
				// a script writes a color from 0 to 255, a record stores it from 0 to 1
				for (uint c = 0; c < 3; ++c)
					bytesPutFloat(record, p.Default.F[c] / 255.0f);
			}
			else
			{
				why = label + " has a default of a kind its type '" + p.Type + "' does not take";
				return false;
			}
		}
		bytesPutLeaf(records, PMB_PB2_PARAM_CHUNK_ID, record, wide);
	}
	if (!references.empty() && references.size() != refs)
	{
		why = NLMISC::toString("the block '%s' has %u parameters that are references, and %u references are given", block.Name.c_str(), refs, (uint32)references.size());
		return false;
	}
	// the references, in the pairs form: the number of reference slots, then a pair per slot that is filled
	if (refs)
	{
		std::vector<uint8> pairs;
		std::vector<bool> filled(refs, false);
		bytesPut32(pairs, refs);
		for (size_t r = 0; r < references.size(); ++r)
		{
			if (references[r] < 0) continue;
			filled[r] = true;
			bytesPut32(pairs, (uint32)r);
			bytesPut32(pairs, (uint32)references[r]);
		}
		bytesPutLeaf(content, 0x2035, pairs, wide);
		if (sceneVersion == Version9)
		{
			bytesPutReferenceState(content, filled, wide);
		}
		else
		{
			// the later version stores one byte in the place of the reference state
			std::vector<uint8> one(1, (uint8)0x2e);
			bytesPutLeaf(content, 0x204b, one, wide);
		}
	}
	bytesPutLeaf(content, 0x0007, std::vector<uint8>(), wide);
	{
		std::vector<uint8> header;
		bytesPut32(header, ownerClassIndex);
		bytesPut16(header, (uint16)block.BlockId);
		bytesPut16(header, mark);
		bytesPut16(header, magic);
		bytesPut16(header, (uint16)block.Params.size());
		bytesPut32(header, ownerStorageIndex);
		bytesPutLeaf(content, PMB_PB2_HEADER_CHUNK_ID, header, wide);
	}
	content.insert(content.end(), records.begin(), records.end());
	{
		std::vector<uint8> tail;
		bytesPut32(tail, 1);
		bytesPut32(tail, state);
		bytesPut16(tail, 0);
		bytesPutLeaf(content, 0x000c, tail, wide);
	}
	return true;
}

const CParamBlock2::SParam *CParamBlock2::findParam(uint16 id) const
{
	for (std::vector<SParam>::const_iterator it = m_Params.begin(); it != m_Params.end(); ++it)
		if (it->Id == id) return &(*it);
	return nullptr;
}

CParamBlock2::SParam *CParamBlock2::findParamMutable(uint16 id)
{
	for (std::vector<SParam>::iterator it = m_Params.begin(); it != m_Params.end(); ++it)
		if (it->Id == id) return &(*it);
	return nullptr;
}

bool CParamBlock2::getFloat(uint16 id, float &out) const
{
	const SParam *p = findParam(id);
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->F[0];
	return true;
}

bool CParamBlock2::getInt(uint16 id, sint32 &out) const
{
	const SParam *p = findParam(id);
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->I;
	return true;
}

bool CParamBlock2::getBool(uint16 id, bool &out) const
{
	const SParam *p = findParam(id);
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->I != 0;
	return true;
}

bool CParamBlock2::getColor(uint16 id, float out[3]) const
{
	const SParam *p = findParam(id);
	if (!p || !p->HasConstant || p->IsTab) return false;
	out[0] = p->F[0];
	out[1] = p->F[1];
	out[2] = p->F[2];
	return true;
}

bool CParamBlock2::getString(uint16 id, std::string &out) const
{
	const SParam *p = findParam(id);
	if (!p || !p->HasConstant || p->IsTab) return false;
	out = p->S;
	return true;
}

bool CParamBlock2::getText(uint16 id, std::string &utf8) const
{
	std::string bytes;
	if (!getString(id, bytes)) return false;
	utf8 = storedTextToUtf8(bytes);
	return true;
}

bool CParamBlock2::tabText(uint16 id, uint index, std::string &utf8) const
{
	const SParam *p = findParam(id);
	if (!p || !p->IsTab || index >= p->TabS.size()) return false;
	utf8 = storedTextToUtf8(p->TabS[index]);
	return true;
}

CReferenceMaker *CParamBlock2::refValue(const SParam &param) const
{
	if (!param.RefBacked || param.RefSlot < 0) return nullptr;
	return getReference((uint)param.RefSlot);
}

bool CParamBlock2::getFloatAtFileTime(uint16 id, float &out) const
{
	const SParam *p = findParam(id);
	if (!p || p->IsTab) return false;
	if (p->HasConstant) { out = p->F[0]; return true; }
	// Controller-backed (animated) — resolve the reference slot to its keyframer at the time of the file.
	if (p->RefBacked)
		if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(refValue(*p)))
			return kf->floatValue(out);
	return false;
}

bool CParamBlock2::getColorAtFileTime(uint16 id, float out[3]) const
{
	const SParam *p = findParam(id);
	if (!p || p->IsTab) return false;
	if (p->HasConstant) { out[0] = p->F[0]; out[1] = p->F[1]; out[2] = p->F[2]; return true; }
	if (p->RefBacked)
		if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(refValue(*p)))
			return kf->posValue(out); // point3-kind controller (RGBA/Point3 driven by a pos controller)
	return false;
}

CReferenceMaker *CParamBlock2::refValue(uint16 id) const
{
	const SParam *p = findParam(id);
	if (!p) return nullptr;
	return refValue(*p);
}

CSceneClass *CParamBlock2::tabReference(uint16 id, uint index) const
{
	const SParam *p = findParam(id);
	if (!p || !p->IsTab || !SParam::typeIsRefKind(p->baseType()) || index >= p->TabI.size()) return nullptr;
	const sint32 storageIndex = p->TabI[index];
	if (storageIndex < 0 || !container() || (uint32)storageIndex >= container()->storageObjectCount()) return nullptr;
	return container()->getByStorageIndex((uint32)storageIndex);
}

void CParamBlock2::positionalBlocks(const CReferenceMaker *obj, std::vector<CParamBlock2 *> &out)
{
	out.clear();
	for (uint r = 0; obj && r < obj->nbReferences(); ++r)
	{
		CSceneClass *ref = obj->getReference(r);
		if (!ref || ref->classDesc()->superClassId() != SuperClassId) continue;
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(ref);
		if (pb2 && (pb2->declaredParamCount() != 0 || !pb2->params().empty())) out.push_back(pb2);
	}
}

CParamBlock2 *CParamBlock2::positionalBlockById(const CReferenceMaker *obj, uint16 blockId)
{
	std::vector<CParamBlock2 *> blocks;
	positionalBlocks(obj, blocks);
	for (size_t i = 0; i < blocks.size(); ++i)
		if (blocks[i]->hasHeader() && blocks[i]->blockId() == blockId) return blocks[i];
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// In-place modify: rewrite the value bytes inside the owning 0x000e chunk. The record's opaque
// header bytes and everything else are untouched, so a modified block still roundtrips through
// build byte-exactly except for the changed value.

std::string CParamBlock2::paramLabel(const SParam &p) const
{
	return NLMISC::toString("parameter %u (type 0x%x) of block %u", (uint32)p.Id, (uint32)p.Type, (uint32)m_BlockId);
}

namespace {

// A stored string { u32 length with the terminator, characters without NUL, NUL } or { 0xffffffff }
// that ends exactly at end; why otherwise
bool stringCanonical(const std::vector<uint8> &v, size_t at, size_t end, std::string &why)
{
	if (at + 4 > end)
	{
		why = "the record ends inside the length of its string";
		return false;
	}
	uint32 len;
	memcpy(&len, &v[at], 4);
	const size_t rest = end - at - 4;
	if (len == 0xffffffffu)
	{
		if (rest == 0) return true;
		why = NLMISC::toString("the null string is followed by %u bytes", (uint32)rest);
		return false;
	}
	if ((size_t)len != rest)
	{
		why = NLMISC::toString("the length of the string says %u bytes and %u follow it", len, (uint32)rest);
		return false;
	}
	if (len == 0 || v[end - 1] != 0)
	{
		why = "the string has no terminating NUL";
		return false;
	}
	for (size_t i = at + 4; i + 1 < end; ++i)
	{
		if (v[i] == 0)
		{
			why = NLMISC::toString("the string has a NUL at character %u of %u", (uint32)(i - at - 4), len - 1);
			return false;
		}
	}
	return true;
}

} /* anonymous namespace */

bool CParamBlock2::recordCanonical(const SParam &p, std::string &why) const
{
	const std::vector<uint8> &v = p.Chunk->Value;
	const uint16 bt = p.baseType();
	std::string what;
	if (p.IsTab)
	{
		if (!p.TabComplete) what = "its elements were not all read up to the end of the record";
		else if (bt == TYPE_STRING || bt == TYPE_FILENAME)
		{
			for (size_t e = 0; e < p.TabOff.size() && what.empty(); ++e)
			{
				const size_t end = e + 1 < p.TabOff.size() ? (size_t)p.TabOff[e + 1] - 1 : v.size();
				std::string elem;
				if (!stringCanonical(v, p.TabOff[e], end, elem)) what = NLMISC::toString("element %u: ", (uint32)e) + elem;
			}
		}
	}
	else if (bt == TYPE_STRING || bt == TYPE_FILENAME)
	{
		stringCanonical(v, p.PayloadOff, v.size(), what);
	}
	else
	{
		const uint size = (bt == TYPE_RGBA || bt == TYPE_POINT3 || bt == TYPE_HSV) ? 12 : 4;
		if (p.PayloadOff + size != v.size())
			what = NLMISC::toString("the record holds %u bytes after its header where its value takes %u", (uint32)(v.size() - p.PayloadOff), size);
	}
	if (what.empty()) return true;
	why = paramLabel(p) + ": " + what + "; the edit would not write the record back in the form it was read";
	return false;
}

bool CParamBlock2::canWrite(uint16 id, std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	const SParam *p = findParam(id);
	if (!p || !p->Chunk)
	{
		why = NLMISC::toString("no stored parameter %u in block %u", (uint32)id, (uint32)m_BlockId);
		return false;
	}
	if (!p->HasConstant)
	{
		why = paramLabel(*p) + " has no stored value (a controller drives it)";
		return false;
	}
	return recordCanonical(*p, why);
}

bool CParamBlock2::setFloat(uint16 id, float v)
{
	std::string why;
	if (!canWrite(id, why)) return false;
	SParam *p = findParamMutable(id);
	if (!p || p->IsTab || !p->HasConstant || !p->Chunk) return false;
	switch (p->baseType())
	{
	case TYPE_FLOAT:
	case TYPE_ANGLE:
	case TYPE_PCNT_FRAC:
	case TYPE_WORLD:
	case TYPE_COLOR_CHANNEL:
		break;
	default:
		return false;
	}
	if (p->PayloadOff + 4 > p->Chunk->Value.size()) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->PayloadOff, &v, 4);
	p->F[0] = v;
	return true;
}

bool CParamBlock2::setInt(uint16 id, sint32 v)
{
	std::string why;
	if (!canWrite(id, why)) return false;
	SParam *p = findParamMutable(id);
	if (!p || p->IsTab || !p->HasConstant || !p->Chunk) return false;
	switch (p->baseType())
	{
	case TYPE_INT:
	case TYPE_TIMEVALUE:
	case TYPE_RADIOBTN_INDEX:
		break;
	default:
		return false;
	}
	if (p->PayloadOff + 4 > p->Chunk->Value.size()) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->PayloadOff, &v, 4);
	p->I = v;
	p->F[0] = (float)v;
	return true;
}

bool CParamBlock2::setBool(uint16 id, bool v)
{
	std::string why;
	if (!canWrite(id, why)) return false;
	SParam *p = findParamMutable(id);
	if (!p || p->IsTab || !p->HasConstant || !p->Chunk) return false;
	if (p->baseType() != TYPE_BOOL) return false;
	if (p->PayloadOff + 4 > p->Chunk->Value.size()) return false;
	sint32 iv = v ? 1 : 0;
	memcpy(nlVectorData(p->Chunk->Value) + p->PayloadOff, &iv, 4);
	p->I = iv;
	p->F[0] = (float)iv;
	return true;
}

bool CParamBlock2::setColor(uint16 id, const float c[3])
{
	std::string why;
	if (!canWrite(id, why)) return false;
	SParam *p = findParamMutable(id);
	if (!p || p->IsTab || !p->HasConstant || !p->Chunk) return false;
	switch (p->baseType())
	{
	case TYPE_RGBA:
	case TYPE_POINT3:
	case TYPE_HSV:
		break;
	default:
		return false;
	}
	if (p->PayloadOff + 12 > p->Chunk->Value.size()) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->PayloadOff, c, 12);
	p->F[0] = c[0]; p->F[1] = c[1]; p->F[2] = c[2];
	return true;
}

// Replace the payload of a STRING / FILENAME record: { u32 length including the terminator,
// bytes, 0 }, or { 0xffffffff } for a null string. Everything before the payload (the record
// header and flag byte) is kept.
bool CParamBlock2::writeStringPayload(SParam &p, const std::string &bytes, bool null)
{
	if (!p.Chunk || p.PayloadOff < PMB_PB2_PARAM_HDR_MAX3 || p.PayloadOff + 4 > p.Chunk->Value.size()) return false;
	std::vector<uint8> &v = p.Chunk->Value;
	v.resize(p.PayloadOff);
	uint32 len = null ? 0xffffffffu : (uint32)(bytes.size() + 1);
	v.push_back((uint8)(len & 0xff));
	v.push_back((uint8)((len >> 8) & 0xff));
	v.push_back((uint8)((len >> 16) & 0xff));
	v.push_back((uint8)((len >> 24) & 0xff));
	if (!null)
	{
		v.insert(v.end(), bytes.begin(), bytes.end());
		v.push_back(0);
	}
	p.S = null ? std::string() : bytes;
	p.StringNull = null;
	return true;
}

bool CParamBlock2::setString(uint16 id, const std::string &utf8, std::string &err, uint *replaced)
{
	if (replaced) *replaced = 0;
	SParam *p = findParamMutable(id);
	if (!p)
	{
		err = "no parameter " + NLMISC::toString(id) + " in this block";
		return false;
	}
	if (p->IsTab || (p->baseType() != TYPE_STRING && p->baseType() != TYPE_FILENAME))
	{
		err = "parameter " + NLMISC::toString(id) + " is not a string";
		return false;
	}
	if (!p->HasConstant || !p->Chunk || p->PayloadOff == 0)
	{
		err = "parameter " + NLMISC::toString(id) + " has no stored string value (it is animated or empty)";
		return false;
	}
	if (!canWrite(id, err)) return false;
	if (utf8.find('\0') != std::string::npos)
	{
		err = "the string contains a NUL character";
		return false;
	}
	// the text in the form the file stores it: what the code page cannot hold is replaced
	const std::string bytes = utf8ToStoredText(utf8, replaced);
	const bool null = bytes.empty() && p->StringNull;
	if (!writeStringPayload(*p, bytes, null))
	{
		err = "parameter " + NLMISC::toString(id) + " has an unexpected record layout";
		return false;
	}
	return true;
}

bool CParamBlock2::setStringRaw(uint16 id, const std::string &bytes, bool null, std::string &err)
{
	SParam *p = findParamMutable(id);
	if (!p || p->IsTab || (p->baseType() != TYPE_STRING && p->baseType() != TYPE_FILENAME) || !p->HasConstant || !p->Chunk || p->PayloadOff == 0)
	{
		err = "parameter " + NLMISC::toString(id) + " is not a stored string";
		return false;
	}
	if (!canWrite(id, err)) return false;
	if (bytes.find('\0') != std::string::npos)
	{
		err = "the string contains a NUL character";
		return false;
	}
	if (null && !bytes.empty())
	{
		err = "a null string has no characters";
		return false;
	}
	if (!writeStringPayload(*p, bytes, null))
	{
		err = "parameter " + NLMISC::toString(id) + " has an unexpected record layout";
		return false;
	}
	return true;
}

CParamBlock2::SParam *CParamBlock2::findTabElement(uint16 id, uint index, uint elemSize)
{
	std::string why;
	if (!canWrite(id, why)) return nullptr;
	SParam *p = findParamMutable(id);
	if (!p || !p->IsTab || !p->Chunk || !p->TabComplete) return nullptr;
	if (index >= p->TabOff.size() || index >= p->TabFlags.size()) return nullptr;
	if ((p->TabFlags[index] & 0x40) == 0) return nullptr; // not an inline constant element
	if (p->TabOff[index] + elemSize > p->Chunk->Value.size()) return nullptr;
	return p;
}

bool CParamBlock2::setTabBool(uint16 id, uint index, bool v)
{
	const SParam *q = findParam(id);
	if (!q || q->baseType() != TYPE_BOOL) return false;
	SParam *p = findTabElement(id, index, 4);
	if (!p) return false;
	sint32 iv = v ? 1 : 0;
	memcpy(nlVectorData(p->Chunk->Value) + p->TabOff[index], &iv, 4);
	p->TabI[index] = iv;
	memcpy(&p->TabF[index], &iv, 4);
	return true;
}

bool CParamBlock2::setTabInt(uint16 id, uint index, sint32 v)
{
	const SParam *q = findParam(id);
	if (!q) return false;
	switch (q->baseType())
	{
	case TYPE_INT:
	case TYPE_TIMEVALUE:
	case TYPE_RADIOBTN_INDEX:
		break;
	default:
		return false;
	}
	SParam *p = findTabElement(id, index, 4);
	if (!p) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->TabOff[index], &v, 4);
	p->TabI[index] = v;
	memcpy(&p->TabF[index], &v, 4);
	return true;
}

bool CParamBlock2::setTabFloat(uint16 id, uint index, float v)
{
	const SParam *q = findParam(id);
	if (!q) return false;
	switch (q->baseType())
	{
	case TYPE_FLOAT:
	case TYPE_ANGLE:
	case TYPE_PCNT_FRAC:
	case TYPE_WORLD:
	case TYPE_COLOR_CHANNEL:
		break;
	default:
		return false;
	}
	SParam *p = findTabElement(id, index, 4);
	if (!p) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->TabOff[index], &v, 4);
	p->TabF[index] = v;
	memcpy(&p->TabI[index], &v, 4);
	return true;
}

bool CParamBlock2::setTabColor(uint16 id, uint index, const float c[3])
{
	const SParam *q = findParam(id);
	if (!q) return false;
	switch (q->baseType())
	{
	case TYPE_RGBA:
	case TYPE_POINT3:
	case TYPE_HSV:
		break;
	default:
		return false;
	}
	SParam *p = findTabElement(id, index, 12);
	if (!p || p->TabF.size() < (size_t)(index + 1) * 3) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->TabOff[index], c, 12);
	p->TabF[index * 3] = c[0];
	p->TabF[index * 3 + 1] = c[1];
	p->TabF[index * 3 + 2] = c[2];
	return true;
}

bool CParamBlock2::setTabRefIndex(uint16 id, uint index, sint32 storageIndex)
{
	const SParam *q = findParam(id);
	if (!q || !SParam::typeIsRefKind(q->baseType())) return false;
	// -1 or an object of this scene: anything else would point the element at nothing
	if (storageIndex != -1 && (storageIndex < 0 || !container() || (uint32)storageIndex >= container()->storageObjectCount())) return false;
	SParam *p = findTabElement(id, index, 4);
	if (!p) return false;
	memcpy(nlVectorData(p->Chunk->Value) + p->TabOff[index], &storageIndex, 4);
	p->TabI[index] = storageIndex;
	memcpy(&p->TabF[index], &storageIndex, 4);
	return true;
}

CStorageContainer *CParamBlock2::bitmapContainer(uint16 id) const
{
	const SParam *p = findParam(id);
	if (!p || p->IsTab || p->baseType() != TYPE_BITMAP || !p->Chunk) return nullptr;
	const TStorageObjectContainer &orphans = orphanedChunks();
	for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->second != p->Chunk) continue;
		++it;
		if (it == orphans.end() || it->first != 0x0003) return nullptr;
		return dynamic_cast<CStorageContainer *>(it->second);
	}
	return nullptr;
}

bool CParamBlock2::selfTestReencode(std::string &err) const
{
	for (std::vector<SParam>::const_iterator it = m_Params.begin(); it != m_Params.end(); ++it)
	{
		const SParam &p = *it;
		if (!p.HasConstant || !p.Chunk) continue;
		const uint16 bt = p.baseType();
		if (p.IsTab)
		{
			// Every decoded element written back from its decoded value must give the stored bytes.
			if (!p.TabComplete) continue;
			const std::vector<uint8> &v = p.Chunk->Value;
			bool ok = true;
			if (bt == TYPE_STRING || bt == TYPE_FILENAME)
			{
				for (size_t e = 0; ok && e < p.TabS.size(); ++e)
				{
					std::vector<uint8> enc;
					sint32 size = p.TabSNull[e] ? -1 : (sint32)(p.TabS[e].size() + 1);
					for (uint k = 0; k < 4; ++k) enc.push_back((uint8)((uint32)size >> (8 * k)));
					if (!p.TabSNull[e])
					{
						enc.insert(enc.end(), p.TabS[e].begin(), p.TabS[e].end());
						enc.push_back(0);
					}
					ok = p.TabOff[e] + enc.size() <= v.size() && memcmp(&enc[0], &v[p.TabOff[e]], enc.size()) == 0;
				}
			}
			else
			{
				const uint elemSize = (bt == TYPE_RGBA || bt == TYPE_POINT3 || bt == TYPE_HSV) ? 12u : 4u;
				for (size_t e = 0; ok && e < p.TabOff.size(); ++e)
				{
					if (elemSize == 4) ok = memcmp(&p.TabI[e], &v[p.TabOff[e]], 4) == 0;
					else ok = memcmp(&p.TabF[e * 3], &v[p.TabOff[e]], 12) == 0;
				}
			}
			if (!ok)
			{
				std::stringstream ss;
				ss << "tab param 0x" << std::hex << p.Id << " type 0x" << p.Type << " element re-encode mismatch";
				err = ss.str();
				return false;
			}
			continue;
		}
		if (bt == TYPE_STRING || bt == TYPE_FILENAME)
		{
			if (p.PayloadOff == 0) continue;
			std::vector<uint8> enc(p.Chunk->Value.begin(), p.Chunk->Value.begin() + p.PayloadOff);
			uint32 len = p.StringNull ? 0xffffffffu : (uint32)(p.S.size() + 1);
			for (uint k = 0; k < 4; ++k) enc.push_back((uint8)(len >> (8 * k)));
			if (!p.StringNull)
			{
				enc.insert(enc.end(), p.S.begin(), p.S.end());
				enc.push_back(0);
			}
			if (enc != p.Chunk->Value)
			{
				std::stringstream ss;
				ss << "string param 0x" << std::hex << p.Id << " re-encode mismatch";
				err = ss.str();
				return false;
			}
			continue;
		}
		uint sz = 0;
		uint8 buf[12];
		switch (p.baseType())
		{
		case TYPE_FLOAT:
		case TYPE_ANGLE:
		case TYPE_PCNT_FRAC:
		case TYPE_WORLD:
		case TYPE_COLOR_CHANNEL:
			memcpy(buf, &p.F[0], 4); sz = 4; break;
		case TYPE_INT:
		case TYPE_BOOL:
		case TYPE_TIMEVALUE:
		case TYPE_RADIOBTN_INDEX:
			memcpy(buf, &p.I, 4); sz = 4; break;
		case TYPE_RGBA:
		case TYPE_POINT3:
		case TYPE_HSV:
			memcpy(buf, p.F, 12); sz = 12; break;
		default:
			continue; // string/other: not re-encoded here
		}
		if (p.PayloadOff + sz > p.Chunk->Value.size()
			|| memcmp(buf, nlVectorData(p.Chunk->Value) + p.PayloadOff, sz) != 0)
		{
			std::stringstream ss;
			ss << "param 0x" << std::hex << p.Id << " type 0x" << p.Type << " re-encode mismatch";
			err = ss.str();
			return false;
		}
	}
	return true;
}

void CParamBlock2::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	if (m_HasHeader)
		ostream << "\n" << pad << "ParamBlock2: block " << m_BlockId << ", version " << m_ScriptVersion
		        << ", " << m_Params.size() << "/" << m_ParamCount << " params";
}

IStorageObject *CParamBlock2::createChunkById(uint16 id, bool container)
{
	// Leaves default to CStorageRaw (0x0009 header, 0x000e records) and the bitmap-info sibling
	// containers (0x0003) to CStorageContainer already; the raw bytes stay authoritative.
	return CReferenceTarget::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
