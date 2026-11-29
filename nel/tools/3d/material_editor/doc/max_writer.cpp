/**
 * \file max_writer.cpp
 * \brief See max_writer.h.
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

#include "max_writer.h"

#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

#include "../../nel_material/material_logic.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_class.h"
#include "../../pipeline_max/storage_object.h"
#include "../../pipeline_max/builtin/reference_maker.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/param_block.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/control_keyframer.h"
#include "../../pipeline_max_export_common/max_document.h"
#include "../../pipeline_max_export_common/max_material_edit.h"
#include "../../pipeline_max_export_shape/material_build.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMTL;

namespace NLMTLDOC {

namespace {

const NLMISC::CClassId s_StdMat2ClassId(0x00000002, 0x00000000);
const NLMISC::CClassId s_BlinnClassId(0x00000038, 0x00000000);
const NLMISC::CClassId s_MultiMtlClassId(0x00000200, 0x00000000);
const NLMISC::CClassId s_MaterialEditorClassId(0x00000c80, 0x00000000);
const NLMISC::CClassId s_MtlBaseLibClassId(0x00003333, 0x00000000);
const uint32 s_SClassPBlock2 = 0x00000082;
const uint32 s_SClassReferenceTarget = 0x00000100;

// The Standard delegate: std_maps (block 3) parameters, Texmaps object chunk and references
const uint16 s_StdMapsBlock = 3;
const uint16 s_StdMapsEnables = 0;
const uint16 s_StdMapsMaps = 1;
const uint s_DiffuseMap = 1;
const uint16 s_TexmapsMaskChunk = 0x5003;

// bmtex_params ids the extraction reads for the crop
const uint16 s_BmtClip[4] = { 0, 1, 2, 3 };
const uint16 s_BmtApply = 6;

// Old ParamBlock index of the animatable texture matrix coordinates (TTexMatCoord order)
const sint32 s_CoordIndex[NumTexMatCoords] = { 0, 1, 2, 3, 6 };

const TParamId s_DerivedFlags[] = { P_bLightMap, P_bWater, P_bUserColor, P_bSpecular, P_bNormalShader, P_bPerPixelLightingShader };

bool derivedValue(const CDerivedFlags &f, TParamId id)
{
	switch (id)
	{
	case P_bLightMap: return f.bLightMap;
	case P_bWater: return f.bWater;
	case P_bUserColor: return f.bUserColor;
	case P_bSpecular: return f.bSpecular;
	case P_bNormalShader: return f.bNormalShader;
	case P_bPerPixelLightingShader: return f.bPerPixelLightingShader;
	default: return false;
	}
}

std::string displayName(const CSceneClass *sc)
{
	if (!sc) return "missing";
	return ucstring(sc->classDesc()->displayName()).toUtf8();
}

bool isView(const CSceneClass *sc)
{
	// The material editor's sample slots and the scene material library show materials and
	// texmaps; they are not another use of them.
	return sc && sc->classDesc()->superClassId() == s_SClassReferenceTarget
	    && (sc->classDesc()->classId() == s_MaterialEditorClassId || sc->classDesc()->classId() == s_MtlBaseLibClassId);
}

CStorageRaw *orphanRaw(CSceneClass *sc, uint16 id)
{
	if (!sc) return nullptr;
	const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		if (it->first == id) return dynamic_cast<CStorageRaw *>(it->second);
	return nullptr;
}

// MAXScript parameter type keywords (as the Config stream stores them) against the ParamBlock2
// record type codes; false for a keyword that is not checked.
bool scriptTypeCode(const std::string &name, uint16 &code)
{
	std::string n = NLMISC::toLowerAscii(name);
	bool tab = false;
	if (n.size() > 3 && n.substr(n.size() - 3) == "tab")
	{
		tab = true;
		n = n.substr(0, n.size() - 3);
	}
	uint16 c;
	if (n == "boolean") c = CParamBlock2::TYPE_BOOL;
	else if (n == "integer") c = CParamBlock2::TYPE_INT;
	else if (n == "float") c = CParamBlock2::TYPE_FLOAT;
	else if (n == "color") c = CParamBlock2::TYPE_RGBA;
	else if (n == "percent") c = CParamBlock2::TYPE_PCNT_FRAC;
	else if (n == "texturemap") c = CParamBlock2::TYPE_TEXMAP;
	else if (n == "string") c = CParamBlock2::TYPE_STRING;
	else if (n == "filename") c = CParamBlock2::TYPE_FILENAME;
	else if (n == "worldunits") c = CParamBlock2::TYPE_WORLD;
	else if (n == "angle") c = CParamBlock2::TYPE_ANGLE;
	else if (n == "point3") c = CParamBlock2::TYPE_POINT3;
	else if (n == "material") c = CParamBlock2::TYPE_MTL;
	else if (n == "node") c = CParamBlock2::TYPE_NODE;
	else if (n == "bitmap") c = CParamBlock2::TYPE_BITMAP;
	else if (n == "maxobject") c = CParamBlock2::TYPE_REFTARG;
	else return false;
	code = (uint16)(c | (tab ? CParamBlock2::TYPE_TAB_FLAG : 0));
	return true;
}

// Whether a record of a stored type takes a value of a catalogue type through the typed setters
bool storedTypeFits(TParamType type, uint16 stored)
{
	switch (type)
	{
	case ParamBool: return stored == CParamBlock2::TYPE_BOOL;
	case ParamInt: return stored == CParamBlock2::TYPE_INT || stored == CParamBlock2::TYPE_TIMEVALUE || stored == CParamBlock2::TYPE_RADIOBTN_INDEX;
	case ParamFloat:
	case ParamPercent:
		return stored == CParamBlock2::TYPE_FLOAT || stored == CParamBlock2::TYPE_ANGLE || stored == CParamBlock2::TYPE_PCNT_FRAC || stored == CParamBlock2::TYPE_WORLD
		    || stored == CParamBlock2::TYPE_COLOR_CHANNEL;
	case ParamColor: return stored == CParamBlock2::TYPE_RGBA || stored == CParamBlock2::TYPE_POINT3 || stored == CParamBlock2::TYPE_HSV;
	default: return false;
	}
}

bool setConstant(CParamBlock2 *pb2, uint16 id, TParamType type, const CParamValue &value)
{
	switch (type)
	{
	case ParamBool: return pb2->setBool(id, value.asBool());
	case ParamInt: return pb2->setInt(id, value.asInt());
	case ParamFloat:
	case ParamPercent: return pb2->setFloat(id, value.asFloat());
	case ParamColor: {
		const float c[3] = { value.asColor().R, value.asColor().G, value.asColor().B };
		return pb2->setColor(id, c);
	}
	default: return false;
	}
}

// A value that differs from v, of the same type (for the capability probes)
CParamValue otherValue(const CParamValue &v)
{
	switch (v.type())
	{
	case CParamValue::TypeBool: return CParamValue::fromBool(!v.asBool());
	case CParamValue::TypeInt: return CParamValue::fromInt(v.asInt() == 1 ? 2 : 1);
	case CParamValue::TypeFloat: return CParamValue::fromFloat(v.asFloat() == 0.25f ? 0.5f : 0.25f);
	case CParamValue::TypeColor: return CParamValue::fromColor(v.asColor() == CColorF(0.25f, 0.5f, 0.75f) ? CColorF(0.5f, 0.5f, 0.5f) : CColorF(0.25f, 0.5f, 0.75f));
	case CParamValue::TypeString: return CParamValue::fromString(v.asString().empty() ? std::string("R:\\graphics\\probe.tga") : v.asString() + "_");
	default: return v;
	}
}

/// Valid UTF-8 without NUL characters: what names and paths take
bool validText(const std::string &utf8)
{
	return utf8.find('\0') == std::string::npos && NLMISC::CUtfStringView(NLMISC::CUtfStringView(utf8).toUtf16()).toUtf8() == utf8;
}

bool isAscii(const std::string &s)
{
	for (std::string::size_type i = 0; i < s.size(); ++i)
		if ((uint8)s[i] >= 0x80) return false;
	return true;
}

std::string quoted(const std::string &s)
{
	return "'" + s + "'";
}

// Values compared as stored: equal, or the same bits (a NaN read from a file is the value it holds)
bool sameFloat(float a, float b)
{
	return a == b || memcmp(&a, &b, sizeof(float)) == 0;
}

bool sameValue(const CParamValue &a, const CParamValue &b)
{
	if (a == b) return true;
	if (a.type() != b.type()) return false;
	if (a.type() == CParamValue::TypeFloat) return sameFloat(a.asFloat(), b.asFloat());
	if (a.type() == CParamValue::TypeColor)
		return sameFloat(a.asColor().R, b.asColor().R) && sameFloat(a.asColor().G, b.asColor().G) && sameFloat(a.asColor().B, b.asColor().B);
	return false;
}

bool sameTrack(const CParamTrack &a, const CParamTrack &b)
{
	if (a.Interpolation != b.Interpolation || a.HasRange != b.HasRange || a.RangeBegin != b.RangeBegin || a.RangeEnd != b.RangeEnd
	    || a.ControllerClass != b.ControllerClass || a.Keys.size() != b.Keys.size())
		return false;
	for (size_t k = 0; k < a.Keys.size(); ++k)
		if (a.Keys[k].Time != b.Keys[k].Time || !sameFloat(a.Keys[k].Value, b.Keys[k].Value)) return false;
	return true;
}

// The texmap fields of two slots (every field but the enable and texgen flags) and their tracks
bool sameTexmap(const CTextureSlot &a, const CTextureSlot &b)
{
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (size_t f = 0; f < fields.size(); ++f)
		if (!sameValue(getTexField(a, fields[f].Id), getTexField(b, fields[f].Id))) return false;
	for (uint c = 0; c < NumTexMatCoords; ++c)
		if (!sameTrack(a.Tracks[c], b.Tracks[c])) return false;
	return true;
}

const char *kindName(TTexMapKind kind)
{
	switch (kind)
	{
	case TexMapNone: return "no texmap";
	case TexMapBitmap: return "a bitmap";
	case TexMapMultiBitmap: return "a NeL Multi Bitmap";
	case TexMapCube: return "a cube map";
	default: return "a texmap of a class the exporter does not build";
	}
}

} // namespace

// ---------------------------------------------------------------------------------------------

CMaxMaterialWriter::CMaxMaterialWriter(PMAXDOC::CMaxDocument &document)
    : m_Document(document)
    , m_Container(document.scene() ? document.scene()->container() : nullptr)
    , m_FileWritable(false)
    , m_HaveNelDef(false)
    , m_HaveMultiDef(false)
{
	m_FileWritable = document.isWritable(m_FileReason);
	if (!m_Container)
	{
		m_FileWritable = false;
		if (m_FileReason.empty()) m_FileReason = "no scene is loaded";
		return;
	}
	const uint32 n = m_Container->storageObjectCount();
	for (uint32 i = 0; i < n; ++i)
		if (CSceneClass *sc = m_Container->getByStorageIndex(i)) m_IndexOf[sc] = i;
	// Who uses what: every reference, and every element of the reference tabs (the Standard
	// material's map table holds storage indices)
	for (uint32 i = 0; i < n; ++i)
	{
		CSceneClass *sc = m_Container->getByStorageIndex(i);
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc);
		if (!rm) continue;
		for (uint r = 0; r < rm->nbReferences(); ++r)
		{
			if (CSceneClass *target = dynamic_cast<CSceneClass *>(rm->getReference(r)))
			{
				SReferrer ref = { sc, (sint32)r };
				m_Referrers[target].push_back(ref);
			}
		}
		if (CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc))
		{
			for (size_t k = 0; k < pb2->params().size(); ++k)
			{
				const CParamBlock2::SParam &p = pb2->params()[k];
				if (!CParamBlock2::SParam::typeIsRefKind(p.baseType())) continue;
				// The older form of a reference: a storage index stored as an inline constant
				if (!p.IsTab && p.HasConstant && !p.RefBacked && p.I >= 0 && (uint32)p.I < n)
				{
					if (CSceneClass *target = m_Container->getByStorageIndex((uint32)p.I))
					{
						SReferrer ref = { sc, (sint32)(-0x40000000 - (sint32)p.Id) };
						m_Referrers[target].push_back(ref);
					}
				}
				if (!p.IsTab) continue;
				for (size_t e = 0; e < p.TabI.size(); ++e)
				{
					if (p.TabI[e] < 0 || (uint32)p.TabI[e] >= n) continue;
					if (CSceneClass *target = m_Container->getByStorageIndex((uint32)p.TabI[e]))
					{
						SReferrer ref = { sc, -1 - (sint32)e };
						m_Referrers[target].push_back(ref);
					}
				}
			}
		}
	}
	if (!document.config())
	{
		m_NelDefError = document.configError().empty() ? std::string("the file has no Config stream, which holds the NeL Material definition") : document.configError();
		m_MultiDefError = m_NelDefError;
	}
	else
	{
		m_HaveNelDef = PMAXMTL::nelMaterialDefinition(*document.config(), m_NelDef, m_NelDefError);
		m_HaveMultiDef = document.config()->findScriptClass(PMAXMTL::SCLASS_TEXMAP, PMAXMTL::CLASSID_NEL_MULTI_BITMAP, m_MultiDef, m_MultiDefError);
		if (!m_HaveMultiDef && m_MultiDefError.empty())
			m_MultiDefError = "the file stores no definition of the NeL Multi Bitmap script in its Config stream";
	}
}

CMaxMaterialWriter::~CMaxMaterialWriter()
{
}

CSceneClass *CMaxMaterialWriter::object(uint32 index) const
{
	if (!m_Container || index >= m_Container->storageObjectCount()) return nullptr;
	return m_Container->getByStorageIndex(index);
}

uint32 CMaxMaterialWriter::indexOf(const CSceneClass *sc) const
{
	std::map<const CSceneClass *, uint32>::const_iterator it = m_IndexOf.find(sc);
	return it != m_IndexOf.end() ? it->second : 0xffffffff;
}

std::string CMaxMaterialWriter::materialLabel(uint32 index) const
{
	CMtlBase *mb = dynamic_cast<CMtlBase *>(object(index));
	return "material " + quoted(mb ? mb->name() : NLMISC::toString("#%u", index));
}

std::string CMaxMaterialWriter::describeReferrer(const SReferrer &r) const
{
	const CSceneClass *owner = r.Owner;
	// A parameter block speaks for the object that holds it
	if (owner && owner->classDesc()->superClassId() == s_SClassPBlock2)
	{
		std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = m_Referrers.find(owner);
		if (it != m_Referrers.end() && !it->second.empty()) owner = it->second[0].Owner;
	}
	std::string s = displayName(owner);
	if (const CMtlBase *mb = dynamic_cast<const CMtlBase *>(owner))
		if (mb->hasName()) s += " " + quoted(mb->name());
	return s;
}

// ---------------------------------------------------------------------------------------------
// The file and the material

bool CMaxMaterialWriter::fileWritable(std::string &reason) const
{
	if (m_FileWritable) return true;
	reason = m_FileReason;
	return false;
}

bool CMaxMaterialWriter::materialCheck(uint32 index, std::string &reason) const
{
	std::map<uint32, std::pair<bool, std::string>>::const_iterator it = m_CheckCache.find(index);
	if (it == m_CheckCache.end())
	{
		std::string why;
		const bool ok = materialCheckUncached(index, why);
		it = m_CheckCache.insert(std::make_pair(index, std::make_pair(ok, why))).first;
	}
	if (!it->second.first) reason = it->second.second;
	return it->second.first;
}

bool CMaxMaterialWriter::materialCheckUncached(uint32 index, std::string &reason) const
{
	if (!m_FileWritable)
	{
		reason = m_FileReason;
		return false;
	}
	CSceneClass *sc = object(index);
	if (!PMAXMTL::isNelMaterial(sc))
	{
		reason = "storage index " + NLMISC::toString(index) + " is not a NeL material";
		return false;
	}
	if (!m_HaveNelDef)
	{
		reason = m_NelDefError;
		return false;
	}
	uint32 version = 0, blockCount = 0;
	if (!PMAXMTL::scriptVersion(sc, version, blockCount))
	{
		reason = "the material stores no script version";
		return false;
	}
	if (!hasParamTable(version))
	{
		reason = "its NeL Material script version " + NLMISC::toString(version) + " has no parameter table";
		return false;
	}
	CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(sc);
	// The blocks the exporter reads: the material's ParamBlock2 references with content, in order
	std::vector<CParamBlock2 *> positional;
	for (uint r = 0; r < mtl->nbReferences(); ++r)
	{
		CSceneClass *ref = dynamic_cast<CSceneClass *>(mtl->getReference(r));
		if (!ref || ref->classDesc()->superClassId() != s_SClassPBlock2) continue;
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(ref);
		if (pb2 && (pb2->declaredParamCount() != 0 || !pb2->params().empty())) positional.push_back(pb2);
	}
	for (size_t b = 0; b < m_NelDef.Blocks.size(); ++b)
	{
		const SScriptBlockDef &bd = m_NelDef.Blocks[b];
		CParamBlock2 *pb2 = bd.RefIndex >= 0 && (uint)bd.RefIndex < mtl->nbReferences() ? dynamic_cast<CParamBlock2 *>(mtl->getReference((uint)bd.RefIndex)) : nullptr;
		if (!pb2 || !pb2->hasHeader())
		{
			reason = "the stored NeL Material definition has a block " + quoted(bd.Name) + " at reference " + NLMISC::toString(bd.RefIndex) + ", which the material does not hold";
			return false;
		}
		if ((sint32)pb2->blockId() != bd.BlockId || pb2->declaredParamCount() != bd.Params.size())
		{
			reason = "its block " + quoted(bd.Name) + " does not match the stored NeL Material definition (block id or parameter count)";
			return false;
		}
		for (size_t k = 0; k < pb2->params().size(); ++k)
		{
			const CParamBlock2::SParam &p = pb2->params()[k];
			uint16 code;
			if (p.Id >= bd.Params.size() || (scriptTypeCode(bd.Params[p.Id].Type, code) && code != p.Type))
			{
				reason = "its block " + quoted(bd.Name) + " stores a parameter that does not match the stored NeL Material definition";
				return false;
			}
		}
		if (b < (size_t)NumBlocks && (b >= positional.size() || positional[b] != pb2))
		{
			reason = "its block " + quoted(bd.Name) + " is not where the exporter reads it";
			return false;
		}
	}
	// The exporter reads by the parameter ids of the script version; the stored definition must
	// give the same ones
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		sint pid = scriptParamId(rows[i].Id, version);
		if (pid < 0) continue;
		uint bi;
		uint16 id;
		if (!m_NelDef.findParam(rows[i].Name, bi, id))
		{
			reason = "the stored NeL Material definition has no parameter " + quoted(rows[i].Name);
			return false;
		}
		if (bi != (uint)rows[i].Block || id != (uint16)pid)
		{
			reason = "the stored NeL Material definition puts " + quoted(rows[i].Name) + " at block " + NLMISC::toString(bi) + " id " + NLMISC::toString(id) + ", the exporter reads block " + NLMISC::toString((uint)rows[i].Block) + " id " + NLMISC::toString(pid);
			return false;
		}
	}
	return true;
}

bool CMaxMaterialWriter::materialWritable(uint32 index, std::string &reason) const
{
	return materialCheck(index, reason);
}

bool CMaxMaterialWriter::fileParams(uint32 index, CMaterialParams &params, std::string &err) const
{
	std::map<uint32, CMaterialParams>::const_iterator it = m_ParamsCache.find(index);
	if (it != m_ParamsCache.end())
	{
		params = it->second;
		return true;
	}
	CSceneClass *sc = object(index);
	std::vector<std::string> messages;
	if (!PMAXMTL::isNelMaterial(sc) || !MATBUILD::extractNelMaterial(sc, params, messages))
	{
		err = messages.empty() ? std::string("not a NeL material") : messages.back();
		return false;
	}
	m_ParamsCache[index] = params;
	return true;
}

void CMaxMaterialWriter::beginPass()
{
	m_EditedTexmaps.clear();
	m_PointedTexmaps.clear();
}

void CMaxMaterialWriter::forgetReads()
{
	m_ParamsCache.clear();
	m_TexContent.clear();
}

bool CMaxMaterialWriter::nameWritable(uint32 index, std::string &reason) const
{
	CSceneClass *sc = object(index);
	CMtlBase *mb = dynamic_cast<CMtlBase *>(sc);
	if (PMAXMTL::isNelMaterial(sc))
	{
		if (!materialCheck(index, reason)) return false;
	}
	else if (!mb || sc->classDesc()->classId() != s_MultiMtlClassId)
	{
		reason = "only NeL materials and Multi/Sub-Objects are renamed here";
		return false;
	}
	else if (!fileWritable(reason))
	{
		return false;
	}
	if (!mb || !mb->hasName())
	{
		reason = "the material stores no name chunk: adding one is a structural edit";
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::writeName(uint32 index, const std::string &name, bool apply, std::vector<std::string> &problems)
{
	std::string reason;
	if (!nameWritable(index, reason))
	{
		problems.push_back(materialLabel(index) + ": its name cannot be written: " + reason);
		return false;
	}
	CMtlBase *mb = dynamic_cast<CMtlBase *>(object(index));
	if (mb->name() == name) return true;
	const std::string label = materialLabel(index);
	if (apply && !mb->setName(name, reason))
	{
		problems.push_back(label + ": the name " + quoted(name) + " cannot be written: " + reason);
		return false;
	}
	if (apply) forgetReads();
	if (!apply)
	{
		// The checks of setName: valid UTF-8 without NUL
		if (!validText(name))
		{
			problems.push_back(label + ": the name " + quoted(name) + " is not valid UTF-8 text without NUL characters");
			return false;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Scalar parameters

CMaxMaterialWriter::SScalar CMaxMaterialWriter::scalar(uint32 index, TParamId id) const
{
	SScalar s;
	const CParamInfo &info = paramInfo(id);
	CSceneClass *sc = object(index);
	CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(sc);
	uint32 version = 0, blockCount = 0;
	PMAXMTL::scriptVersion(sc, version, blockCount);
	if (scriptParamId(id, version) < 0)
	{
		s.Reason = quoted(info.Name) + " came with version " + NLMISC::toString(info.Since) + " of the NeL Material script; this material is of version " + NLMISC::toString(version);
		return s;
	}
	std::string err;
	if (!PMAXMTL::findScriptParam(mtl, m_NelDef, info.Name, s.Block, s.Id, err))
	{
		s.Reason = err;
		return s;
	}
	const CParamBlock2::SParam *p = s.Block->findParam(s.Id);
	if (!p)
	{
		s.Reason = quoted(info.Name) + " is not stored in the file (the material has no record of it): adding one is a structural edit";
		return s;
	}
	if (p->IsTab)
	{
		s.Reason = quoted(info.Name) + " is stored as a list";
		return s;
	}
	if (p->HasConstant)
	{
		if (!storedTypeFits(info.Type, p->baseType()))
		{
			s.Reason = quoted(info.Name) + " is stored with type " + NLMISC::toString("0x%x", (uint32)p->Type) + ", which does not take a " + paramTypeName(info.Type);
			return s;
		}
		s.Kind = SScalar::Constant;
		return s;
	}
	s.Controller = p->RefBacked ? dynamic_cast<CSceneClass *>(s.Block->refValue(*p)) : nullptr;
	if (!s.Controller)
	{
		s.Reason = quoted(info.Name) + " is not stored as a constant and has no controller";
		return s;
	}
	// The controller must drive this parameter only (not another parameter of the same block either)
	std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = m_Referrers.find(s.Controller);
	if (it != m_Referrers.end())
	{
		for (size_t i = 0; i < it->second.size(); ++i)
		{
			const SReferrer &r = it->second[i];
			if ((r.Owner != s.Block || r.Slot != (sint32)p->RefSlot) && !isView(r.Owner))
			{
				s.Reason = quoted(info.Name) + " is driven by a " + displayName(s.Controller) + " controller that "
				    + (r.Owner == s.Block ? std::string("another parameter of the same block") : describeReferrer(r)) + " uses too";
				return s;
			}
		}
	}
	CParamValue v;
	if ((info.Flags & FlagDerived) == 0 && MATBUILD::nelControllerValueAt0(id, s.Controller, v))
	{
		if (info.Type == ParamBool)
		{
			if (!PMAXMTL::COnOffController(s.Controller).valid())
			{
				s.Reason = quoted(info.Name) + " is driven by an On/Off controller whose chunks do not have the known layout";
				return s;
			}
			s.Kind = SScalar::OnOff;
		}
		else
		{
			s.Kind = SScalar::FloatController;
		}
		return s;
	}
	if (info.Flags & FlagDerived)
	{
		// Written with the shader type: an On/Off controller there is set from it
		if (s.Controller->classDesc()->classId().a() == PMAXMTL::CLASSID_A_ON_OFF && PMAXMTL::COnOffController(s.Controller).valid())
		{
			s.Kind = SScalar::OnOff;
			return s;
		}
		s.Reason = quoted(info.Name) + " follows the shader type, but a " + displayName(s.Controller) + " controller drives it, which cannot be set from the shader type";
		return s;
	}
	s.Reason = quoted(info.Name) + " is driven by a " + displayName(s.Controller) + " controller, which the exporter does not read (it uses " + info.ExportFallback.toString() + "): an edit would not reach the export";
	return s;
}

bool CMaxMaterialWriter::writeScalar(uint32 index, TParamId id, const CParamValue &value, bool apply, std::string &problem)
{
	const CParamInfo &info = paramInfo(id);
	SScalar s = scalar(index, id);
	if (s.Kind == SScalar::None)
	{
		problem = s.Reason;
		return false;
	}
	if (s.Kind == SScalar::Constant)
	{
		if (apply && !setConstant(s.Block, s.Id, info.Type, value))
		{
			problem = quoted(info.Name) + ": the stored constant does not take " + value.toString();
			return false;
		}
		return true;
	}
	std::string err;
	if (s.Kind == SScalar::OnOff)
	{
		PMAXMTL::COnOffController oo(s.Controller);
		// The state at tick 0 becomes the value; the toggle times stay
		if (apply && oo.stateAt(0) != value.asBool() && !oo.setInitialState(!oo.initialState(), err))
		{
			problem = quoted(info.Name) + ": " + err;
			return false;
		}
		return true;
	}
	// A Linear or Bezier Float controller
	const float f = info.Type == ParamInt ? (float)value.asInt() : value.asFloat();
	CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(s.Controller);
	CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(s.Controller);
	CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(s.Controller);
	const uint n = kf->keyCount();
	if (n == 0)
	{
		uint size = 0;
		kf->defaultValue(size);
		if (size != 4)
		{
			problem = quoted(info.Name) + ": its " + displayName(s.Controller) + " controller has neither keys nor a value of its own";
			return false;
		}
		if (apply) kf->setDefaultFloat(f);
		return true;
	}
	std::vector<sint32> times(n);
	std::vector<float> values(n);
	for (uint k = 0; k < n; ++k)
	{
		times[k] = lin ? lin->keys()[k].Time : bez->keys()[k].Time;
		values[k] = lin ? lin->keys()[k].Val : bez->keys()[k].Val;
	}
	// The key that holds the value at tick 0 (before the first key the first one, after the last
	// the last one)
	uint key = 0;
	if (times[0] >= 0) key = 0;
	else if (times[n - 1] <= 0) key = n - 1;
	else
	{
		bool found = false;
		for (uint k = 0; k < n && !found; ++k)
		{
			if (times[k] == 0)
			{
				key = k;
				found = true;
			}
		}
		if (!found)
		{
			problem = quoted(info.Name) + ": tick 0 lies between two keys of its " + displayName(s.Controller) + " controller, where its value is interpolated; edit its keys in the modelling program";
			return false;
		}
	}
	// A Linear Float controller's keys are written as a whole, with the range set to their span
	sint32 rs, re;
	if (lin && lin->range(rs, re) && (rs != times[0] || re != times[n - 1]))
	{
		problem = quoted(info.Name) + ": the range of its Linear Float controller (" + NLMISC::toString(rs) + " to " + NLMISC::toString(re)
		    + ") is not the span of its keys, which writing a key would set";
		return false;
	}
	if (!apply) return true;
	values[key] = f;
	if (lin ? !lin->setKeys(times, values, err) : !bez->setKeyValue(key, f, err))
	{
		problem = quoted(info.Name) + ": " + err;
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::scalarWritable(uint32 index, TParamId id, std::string &reason) const
{
	SScalar s = scalar(index, id);
	if (s.Kind == SScalar::None)
	{
		reason = s.Reason;
		return false;
	}
	if (s.Kind == SScalar::FloatController)
	{
		// A keyed controller needs the value at tick 0 on a key; ask the write itself
		CMaterialParams params;
		std::string err;
		if (!fileParams(index, params, err))
		{
			reason = err;
			return false;
		}
		return const_cast<CMaxMaterialWriter *>(this)->writeScalar(index, id, otherValue(getParam(params, id)), false, reason);
	}
	return true;
}

bool CMaxMaterialWriter::writeDerivedFlags(uint32 index, const CMaterialParams &after, bool apply, std::vector<std::string> &problems)
{
	const std::string label = materialLabel(index);
	const CDerivedFlags flags = derivedFlags(after.iShaderType);
	bool ok = true;
	for (size_t i = 0; i < sizeof(s_DerivedFlags) / sizeof(s_DerivedFlags[0]); ++i)
	{
		const TParamId id = s_DerivedFlags[i];
		const bool target = derivedValue(flags, id);
		SScalar s = scalar(index, id);
		std::string err;
		if (s.Kind == SScalar::None)
		{
			problems.push_back(label + ": the shader type cannot be written: " + s.Reason);
			ok = false;
		}
		else if (s.Kind == SScalar::Constant)
		{
			if (getParam(after, id).asBool() != target)
			{
				problems.push_back(label + ": " + quoted(paramInfo(id).Name) + " is " + getParam(after, id).toString() + ", which does not follow the shader type " + NLMISC::toString(after.iShaderType));
				ok = false;
			}
			else if (apply && !s.Block->setBool(s.Id, target))
			{
				problems.push_back(label + ": " + quoted(paramInfo(id).Name) + " cannot be written as a constant");
				ok = false;
			}
		}
		else
		{
			// An On/Off controller: its state at tick 0 follows the shader type (the parameters keep
			// what the exporter reads for the flag)
			PMAXMTL::COnOffController oo(s.Controller);
			if (apply && oo.stateAt(0) != target && !oo.setInitialState(!oo.initialState(), err))
			{
				problems.push_back(label + ": " + quoted(paramInfo(id).Name) + ": " + err);
				ok = false;
			}
		}
	}
	return ok;
}

// ---------------------------------------------------------------------------------------------
// Texture slots

CSceneClass *CMaxMaterialWriter::slotTexmap(uint32 index, uint slot) const
{
	std::string err;
	return dynamic_cast<CSceneClass *>(PMAXMTL::nelTexture(dynamic_cast<CReferenceMaker *>(object(index)), m_NelDef, slot, err));
}

CMaxMaterialWriter::STexObjects CMaxMaterialWriter::texObjects(CSceneClass *texmap) const
{
	// The objects as the extraction finds them (material_build.cpp extractTexMap)
	STexObjects o;
	o.Texmap = texmap;
	if (!texmap) return o;
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(texmap);
	const NLMISC::CClassId cid = texmap->classDesc()->classId();
	if (cid == PMAXMTL::CLASSID_NEL_MULTI_BITMAP)
	{
		o.Kind = TexMapMultiBitmap;
		for (uint i = 0; rm && i < rm->nbReferences() && !o.Bitmap; ++i)
		{
			CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
			if (r && r->classDesc()->classId() == PMAXMTL::CLASSID_BITMAP_TEX) o.Bitmap = r;
		}
		// Its own block of file names: the first one whose parameter 0 is a string
		for (uint i = 0; rm && i < rm->nbReferences() && !o.MultiParams; ++i)
		{
			CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
			CParamBlock2 *pb2 = r && r->classDesc()->superClassId() == s_SClassPBlock2 ? dynamic_cast<CParamBlock2 *>(r) : nullptr;
			if (!pb2 || (pb2->declaredParamCount() == 0 && pb2->params().empty())) continue;
			const CParamBlock2::SParam *p0 = pb2->findParam(0);
			if (p0 && p0->baseType() == CParamBlock2::TYPE_STRING) o.MultiParams = pb2;
		}
	}
	else if (cid == PMAXMTL::CLASSID_BITMAP_TEX)
	{
		o.Kind = TexMapBitmap;
		o.Bitmap = texmap;
	}
	else
	{
		o.Kind = TexMapUnsupported;
		return o;
	}
	CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(o.Bitmap);
	for (uint i = 0; brm && i < brm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(brm->getReference(i));
		if (!r) continue;
		CParamBlock2 *pb2 = r->classDesc()->superClassId() == s_SClassPBlock2 ? dynamic_cast<CParamBlock2 *>(r) : nullptr;
		if (!o.BitmapParams && pb2 && (pb2->declaredParamCount() != 0 || !pb2->params().empty())) o.BitmapParams = pb2;
		if (!o.Placement && r->classDesc()->superClassId() == PMAXMTL::SCLASS_UVGEN) o.Placement = r;
	}
	return o;
}

bool CMaxMaterialWriter::slotExclusive(uint32 index, uint slot, std::string &reason) const
{
	CSceneClass *texmap = slotTexmap(index, slot);
	if (!texmap)
	{
		reason = "the slot holds no texmap";
		return false;
	}
	CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(object(index));
	CParamBlock2 *textures;
	uint16 id;
	std::string err;
	PMAXMTL::findScriptParam(mtl, m_NelDef, "tTexture_" + NLMISC::toString(slot + 1), textures, id, err);
	const CParamBlock2::SParam *p = textures ? textures->findParam(id) : nullptr;
	// The uses the slot itself makes: its reference, and the maps of the material's own Standard
	// delegate (the script mirrors the slots there; the delegate is the same material's view in the
	// modelling program): the Texmaps object's references and the std_maps map table
	std::vector<std::pair<const CSceneClass *, sint32>> own;
	if (p) own.push_back(std::make_pair((const CSceneClass *)textures, (sint32)p->RefSlot));
	CSceneClass *del = dynamic_cast<CSceneClass *>(mtl->getReference(0));
	if (del && del->classDesc()->classId() == s_StdMat2ClassId)
	{
		CReferenceMaker *drm = dynamic_cast<CReferenceMaker *>(del);
		own.push_back(std::make_pair((const CSceneClass *)dynamic_cast<CSceneClass *>(drm->getReference(1)), (sint32)-0x7fffffff));
		for (uint r = 0; r < drm->nbReferences(); ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(drm->getReference(r));
			if (pb2 && pb2->hasHeader() && pb2->blockId() == s_StdMapsBlock) own.push_back(std::make_pair((const CSceneClass *)pb2, (sint32)-0x7fffffff));
		}
	}
	STexObjects o = texObjects(texmap);
	// Every object an edit in place writes, with the only uses it may have
	std::vector<std::pair<const CSceneClass *, std::vector<std::pair<const CSceneClass *, sint32>>>> checks;
	checks.push_back(std::make_pair((const CSceneClass *)texmap, own));
	std::vector<std::pair<const CSceneClass *, sint32>> byTexmap, byBitmap;
	byTexmap.push_back(std::make_pair((const CSceneClass *)texmap, (sint32)-0x7fffffff));
	byBitmap.push_back(std::make_pair((const CSceneClass *)o.Bitmap, (sint32)-0x7fffffff));
	if (o.Bitmap && o.Bitmap != texmap) checks.push_back(std::make_pair((const CSceneClass *)o.Bitmap, byTexmap));
	if (o.MultiParams) checks.push_back(std::make_pair((const CSceneClass *)o.MultiParams, byTexmap));
	if (o.BitmapParams) checks.push_back(std::make_pair((const CSceneClass *)o.BitmapParams, byBitmap));
	if (o.Placement)
	{
		checks.push_back(std::make_pair((const CSceneClass *)o.Placement, byBitmap));
		CReferenceMaker *prm = dynamic_cast<CReferenceMaker *>(o.Placement);
		CSceneClass *pblock = prm ? dynamic_cast<CSceneClass *>(prm->getReference(0)) : nullptr;
		if (pblock)
		{
			std::vector<std::pair<const CSceneClass *, sint32>> byPlacement;
			byPlacement.push_back(std::make_pair((const CSceneClass *)o.Placement, (sint32)-0x7fffffff));
			checks.push_back(std::make_pair((const CSceneClass *)pblock, byPlacement));
			std::vector<std::pair<const CSceneClass *, sint32>> byBlock;
			byBlock.push_back(std::make_pair((const CSceneClass *)pblock, (sint32)-0x7fffffff));
			CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(pblock);
			for (uint r = 0; brm && r < brm->nbReferences(); ++r)
				if (CSceneClass *ctrl = dynamic_cast<CSceneClass *>(brm->getReference(r))) checks.push_back(std::make_pair((const CSceneClass *)ctrl, byBlock));
		}
	}
	for (size_t c = 0; c < checks.size(); ++c)
	{
		std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = m_Referrers.find(checks[c].first);
		if (it == m_Referrers.end()) continue;
		for (size_t i = 0; i < it->second.size(); ++i)
		{
			const SReferrer &r = it->second[i];
			if (isView(r.Owner)) continue;
			bool allowed = false;
			for (size_t a = 0; a < checks[c].second.size() && !allowed; ++a)
				allowed = checks[c].second[a].first == r.Owner && (checks[c].second[a].second == -0x7fffffff || checks[c].second[a].second == r.Slot);
			if (!allowed)
			{
				const CMtlBase *mb = dynamic_cast<const CMtlBase *>(texmap);
				reason = "the texmap " + quoted(mb ? mb->name() : std::string()) + " is also used by " + describeReferrer(r) + ": editing it here would change that too";
				return false;
			}
		}
	}
	return true;
}

bool CMaxMaterialWriter::writeSlotInPlace(uint32 index, uint slot, const CTextureSlot &before, const CTextureSlot &after, bool apply,
    std::vector<std::string> &problems, bool track)
{
	const std::string label = materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
	const size_t problemsBefore = problems.size();
	CSceneClass *texmap = slotTexmap(index, slot);
	STexObjects o = texObjects(texmap);
	std::string reason, err;
	if (!texmap)
	{
		problems.push_back(label + ": the slot holds no texmap: a new texmap is a structural edit");
		return false;
	}
	if (o.Kind != after.Kind)
	{
		problems.push_back(label + ": the slot holds " + kindName(o.Kind) + ": " + kindName(after.Kind) + " in its place is a structural edit");
		return false;
	}
	if (!slotExclusive(index, slot, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (m_PointedTexmaps.count(texmap))
	{
		problems.push_back(label + ": another slot was pointed at this texmap in the same save, with its values as they were");
		return false;
	}

	// Name
	if (before.Name != after.Name)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(texmap);
		if (!mb || !mb->hasName()) problems.push_back(label + ": the texmap stores no name chunk: adding one is a structural edit");
		else if (!validText(after.Name)) problems.push_back(label + ": the texmap name " + quoted(after.Name) + " is not valid UTF-8 text without NUL characters");
		else if (apply && !mb->setName(after.Name, err)) problems.push_back(label + ": the texmap name " + quoted(after.Name) + " cannot be written: " + err);
	}

	// Bitmap path
	if (before.File != after.File)
	{
		bool ok = o.Bitmap != nullptr;
		if (!ok) problems.push_back(label + ": the texmap has no bitmap");
		if (ok && PMAXMTL::bitmapPathLayout(o.Bitmap, reason) != PMAXMTL::BitmapPathInline)
		{
			problems.push_back(label + ": its bitmap path cannot be written: " + reason);
			ok = false;
		}
		if (ok)
		{
			// The exporter reads child 1 of the first 0x0003 container of the bitmap's first
			// ParamBlock2 that has one; the path setter writes the 0x1230 child of the PBBitmap
			CReferenceMaker *brm = dynamic_cast<CReferenceMaker *>(o.Bitmap);
			CStorageContainer *read = nullptr;
			for (uint i = 0; brm && i < brm->nbReferences() && !read; ++i)
			{
				CSceneClass *r = dynamic_cast<CSceneClass *>(brm->getReference(i));
				if (!r || r->classDesc()->superClassId() != s_SClassPBlock2) continue;
				for (CStorageContainer::TStorageObjectConstIt it = r->orphanedChunks().begin(); it != r->orphanedChunks().end() && !read; ++it)
					if (it->first == 0x0003) read = dynamic_cast<CStorageContainer *>(it->second);
			}
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(brm->getReference(1));
			CStorageContainer *written = pb2 ? pb2->bitmapContainer(13) : nullptr;
			bool child1 = false;
			if (read)
			{
				CStorageContainer::TStorageObjectConstIt it = read->chunks().begin();
				if (it != read->chunks().end()) ++it;
				child1 = it != read->chunks().end() && it->first == 0x1230;
			}
			if (!read || read != written || !child1)
			{
				problems.push_back(label + ": the exporter reads this bitmap's path from another chunk than the one the path is stored in");
				ok = false;
			}
		}
		if (ok && !validText(after.File))
		{
			problems.push_back(label + ": the path " + quoted(after.File) + " is not valid UTF-8 text without NUL characters");
			ok = false;
		}
		if (ok && !isAscii(after.File))
		{
			// The legacy file name parameter follows a path it held, and holds 8-bit text only
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(dynamic_cast<CReferenceMaker *>(o.Bitmap)->getReference(1));
			const CParamBlock2::SParam *p16 = pb2 ? pb2->findParam(16) : nullptr;
			std::string old;
			PMAXMTL::getBitmapPath(o.Bitmap, old, err);
			if (p16 && !p16->IsTab && p16->HasConstant && !p16->StringNull && !p16->S.empty() && NLMISC::nlstricmp(p16->S, old) == 0)
			{
				problems.push_back(label + ": the path " + quoted(after.File) + " has characters outside 7-bit ASCII, which the bitmap's legacy file name parameter (8-bit text of an unrecorded code page) that follows the path cannot hold");
				ok = false;
			}
		}
		if (ok && apply && !PMAXMTL::setBitmapPath(o.Bitmap, after.File, err)) problems.push_back(label + ": the path " + quoted(after.File) + " cannot be written: " + err);
	}

	// The eight file names of a NeL Multi Bitmap
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
	{
		if (before.MultiFiles[k] == after.MultiFiles[k]) continue;
		const std::string what = label + ", file " + NLMISC::toString(k + 1);
		if (o.Kind != TexMapMultiBitmap || !o.MultiParams)
		{
			problems.push_back(what + ": the texmap holds no NeL Multi Bitmap file names");
			continue;
		}
		if (!m_HaveMultiDef)
		{
			problems.push_back(what + ": " + m_MultiDefError);
			continue;
		}
		CParamBlock2 *pb2;
		uint16 id;
		const std::string name = "bitmap" + NLMISC::toString(k + 1) + "FileName";
		if (!PMAXMTL::findScriptParam(dynamic_cast<CReferenceMaker *>(texmap), m_MultiDef, name, pb2, id, err))
		{
			problems.push_back(what + ": " + err);
			continue;
		}
		if (pb2 != o.MultiParams || id != (uint16)k)
		{
			problems.push_back(what + ": the stored NeL Multi Bitmap definition puts " + quoted(name) + " where the exporter does not read it");
			continue;
		}
		const CParamBlock2::SParam *p = pb2->findParam(id);
		if (!p || p->IsTab || !p->HasConstant || p->PayloadOff == 0)
		{
			problems.push_back(what + ": the file name is not stored as a constant string (adding one is a structural edit)");
			continue;
		}
		if (!isAscii(after.MultiFiles[k]) || after.MultiFiles[k].find('\0') != std::string::npos)
		{
			problems.push_back(what + ": " + quoted(after.MultiFiles[k]) + " has characters outside 7-bit ASCII; NeL Multi Bitmap file names are 8-bit text of the code page of the machine that saved the file, which the file does not record: use ASCII characters only");
			continue;
		}
		if (apply && !pb2->setString(id, after.MultiFiles[k], err)) problems.push_back(what + ": " + err);
	}

	// Placement
	PMAXMTL::CUVGenPlacement placement(o.Placement);
	const float beforeValues[7] = { before.UOffset, before.VOffset, before.UTiling, before.VTiling, before.UAngle, before.VAngle, before.WAngle };
	const float afterValues[7] = { after.UOffset, after.VOffset, after.UTiling, after.VTiling, after.UAngle, after.VAngle, after.WAngle };
	static const char *coordNames[7] = { "U offset", "V offset", "U tiling", "V tiling", "U angle", "V angle", "W angle" };
	const bool placementChanged = before.WrapU != after.WrapU || before.WrapV != after.WrapV || before.MapChannel != after.MapChannel
	    || memcmp(beforeValues, afterValues, sizeof(beforeValues)) != 0;
	if (placementChanged && !placement.valid())
	{
		problems.push_back(label + ": the texmap has no placement with the known layout");
	}
	else if (placementChanged)
	{
		for (uint c = 0; c < 7; ++c)
		{
			if (sameFloat(beforeValues[c], afterValues[c])) continue;
			const PMAXMTL::CUVGenPlacement::TCoord coord = (PMAXMTL::CUVGenPlacement::TCoord)c;
			float v;
			if (placement.isAnimated(coord)) problems.push_back(label + ": the " + coordNames[c] + " is animated: edit its keys");
			else if (!placement.value(coord, v)) problems.push_back(label + ": the placement does not store its " + coordNames[c] + " (adding it is a structural edit)");
			else if (apply && !placement.setValue(coord, afterValues[c], err)) problems.push_back(label + ": " + coordNames[c] + ": " + err);
		}
		if ((before.WrapU != after.WrapU || before.WrapV != after.WrapV) && apply && !placement.setWrap(after.WrapU, after.WrapV, err))
			problems.push_back(label + ": " + err);
		if (before.MapChannel != after.MapChannel)
		{
			if (after.MapChannel < 0 || after.MapChannel > 99) problems.push_back(label + ": map channels are 0 to 99");
			else if (apply && !placement.setMapChannel(after.MapChannel, err)) problems.push_back(label + ": " + err);
		}
	}

	// Crop
	const bool cropValues[4] = { !sameFloat(before.CropU, after.CropU), !sameFloat(before.CropV, after.CropV), !sameFloat(before.CropW, after.CropW),
		!sameFloat(before.CropH, after.CropH) };
	const float cropAfter[4] = { after.CropU, after.CropV, after.CropW, after.CropH };
	static const char *cropNames[4] = { "crop U", "crop V", "crop width", "crop height" };
	for (uint c = 0; c < 4; ++c)
	{
		if (!cropValues[c]) continue;
		const CParamBlock2::SParam *p = o.BitmapParams ? o.BitmapParams->findParam(s_BmtClip[c]) : nullptr;
		if (!p || p->IsTab || !p->HasConstant || !storedTypeFits(ParamFloat, p->baseType())) problems.push_back(label + ": the " + cropNames[c] + " is not stored as a constant float");
		else if (apply && !o.BitmapParams->setFloat(s_BmtClip[c], cropAfter[c])) problems.push_back(label + ": the " + cropNames[c] + " cannot be written");
	}
	if (before.CropApply != after.CropApply)
	{
		const CParamBlock2::SParam *p = o.BitmapParams ? o.BitmapParams->findParam(s_BmtApply) : nullptr;
		if (!p || p->IsTab || !p->HasConstant || (p->baseType() != CParamBlock2::TYPE_BOOL && !storedTypeFits(ParamInt, p->baseType())))
			problems.push_back(label + ": the crop's apply flag is not stored as a constant");
		else if (apply && !(p->baseType() == CParamBlock2::TYPE_BOOL ? o.BitmapParams->setBool(s_BmtApply, after.CropApply) : o.BitmapParams->setInt(s_BmtApply, after.CropApply ? 1 : 0)))
			problems.push_back(label + ": the crop's apply flag cannot be written");
	}

	// Keys of the animated coordinates
	for (uint c = 0; c < NumTexMatCoords; ++c)
	{
		const CParamTrack &bt = before.Tracks[c];
		const CParamTrack &at = after.Tracks[c];
		if (sameTrack(bt, at)) continue;
		const std::string what = label + ", animation of the " + coordNames[s_CoordIndex[c]];
		CReferenceMaker *ctrl = placement.valid() ? placement.controller((PMAXMTL::CUVGenPlacement::TCoord)s_CoordIndex[c]) : nullptr;
		CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(ctrl);
		if (!ctrl)
		{
			problems.push_back(what + ": the coordinate is a constant: making it animated is a structural edit");
			continue;
		}
		if (!lin || lin->keyCount() == 0)
		{
			problems.push_back(what + ": a " + displayName(dynamic_cast<CSceneClass *>(ctrl)) + " controller drives it; only the keys of Linear Float controllers are written");
			continue;
		}
		if (at.Interpolation != CParamTrack::Linear || !at.ControllerClass.empty())
		{
			problems.push_back(what + ": the track is not a linear track");
			continue;
		}
		if (at.Keys.empty())
		{
			problems.push_back(what + ": a track without keys makes the coordinate constant, which is a structural edit");
			continue;
		}
		bool ordered = true;
		for (size_t k = 1; k < at.Keys.size(); ++k)
			ordered = ordered && at.Keys[k].Time > at.Keys[k - 1].Time;
		if (!ordered)
		{
			problems.push_back(what + ": the key times are not strictly increasing");
			continue;
		}
		sint32 rs, re;
		const bool hasRange = lin->range(rs, re);
		if (at.HasRange != hasRange || (hasRange && (at.RangeBegin != at.Keys.front().Time || at.RangeEnd != at.Keys.back().Time)))
		{
			problems.push_back(what + ": the controller's range is written as the span of its keys, from " + NLMISC::toString(at.Keys.front().Time) + " to " + NLMISC::toString(at.Keys.back().Time));
			continue;
		}
		if (apply)
		{
			std::vector<sint32> times;
			std::vector<float> values;
			for (size_t k = 0; k < at.Keys.size(); ++k)
			{
				times.push_back(at.Keys[k].Time);
				values.push_back(at.Keys[k].Value);
			}
			if (!lin->setKeys(times, values, err)) problems.push_back(what + ": " + err);
		}
	}

	// Fields that are read from the file only
	if (before.ClassName != after.ClassName) problems.push_back(label + ": the texmap class is read from the file only");
	for (uint k = 0; k < NumCubeFaces; ++k)
	{
		if (before.CubeFiles[k] != after.CubeFiles[k])
		{
			problems.push_back(label + ": cube maps are not written into .max files");
			break;
		}
	}

	if (track && problems.size() == problemsBefore)
	{
		// Recorded in a check as in a write, so that both see the same conflicts between slots
		m_EditedTexmaps.insert(texmap);
		if (apply) m_TexContent.erase(texmap);
	}
	return problems.size() == problemsBefore;
}

const CTextureSlot &CMaxMaterialWriter::texmapContent(CSceneClass *texmap) const
{
	std::map<const CSceneClass *, CTextureSlot>::iterator it = m_TexContent.find(texmap);
	if (it != m_TexContent.end()) return it->second;
	CTextureSlot &slot = m_TexContent[texmap];
	std::vector<std::string> messages;
	MATBUILD::extractTexMapObject(texmap, slot, messages);
	return slot;
}

CSceneClass *CMaxMaterialWriter::findTexmapWith(const CTextureSlot &content) const
{
	const uint32 n = m_Container->storageObjectCount();
	for (uint32 i = 0; i < n; ++i)
	{
		CSceneClass *sc = m_Container->getByStorageIndex(i);
		if (!sc || sc->classDesc()->superClassId() != PMAXMTL::SCLASS_TEXMAP) continue;
		const NLMISC::CClassId cid = sc->classDesc()->classId();
		if (cid != PMAXMTL::CLASSID_BITMAP_TEX && cid != PMAXMTL::CLASSID_NEL_MULTI_BITMAP) continue;
		if (m_EditedTexmaps.count(sc)) continue;
		// Not the bitmap inside a NeL Multi Bitmap (a slot would share it with that texmap)
		bool inner = false;
		std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = m_Referrers.find(sc);
		for (size_t r = 0; it != m_Referrers.end() && r < it->second.size() && !inner; ++r)
			inner = it->second[r].Owner->classDesc()->classId() == PMAXMTL::CLASSID_NEL_MULTI_BITMAP;
		if (inner) continue;
		if (sameTexmap(texmapContent(sc), content)) return sc;
	}
	return nullptr;
}

bool CMaxMaterialWriter::pointSlot(uint32 index, uint slot, CSceneClass *texmap, bool apply, std::vector<std::string> &problems,
    std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
	CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(object(index));
	std::string err;
	if (texmap && m_EditedTexmaps.count(texmap))
	{
		problems.push_back(label + ": the texmap it would take is edited by another slot in the same save");
		return false;
	}
	{
		// What setNelTexture requires
		CParamBlock2 *textures;
		uint16 id;
		const bool record = PMAXMTL::findScriptParam(mtl, m_NelDef, "tTexture_" + NLMISC::toString(slot + 1), textures, id, err);
		const CParamBlock2::SParam *p = record ? textures->findParam(id) : nullptr;
		if (!p || p->IsTab || p->baseType() != CParamBlock2::TYPE_TEXMAP || !p->RefBacked || p->RefSlot < 0 || !textures->hasReferencesChunk())
		{
			problems.push_back(label + ": the slot is not stored as a texmap reference of the known layout" + (err.empty() ? std::string() : ": " + err));
			return false;
		}
	}
	if (apply && !PMAXMTL::setNelTexture(mtl, m_NelDef, slot, dynamic_cast<CReferenceMaker *>(texmap), err))
	{
		problems.push_back(label + ": " + err);
		return false;
	}
	if (texmap) m_PointedTexmaps.insert(texmap);
	if (slot != 0) return true;

	// The Standard delegate's diffuse map follows texture slot 1, as the script sets it
	CSceneClass *del = dynamic_cast<CSceneClass *>(mtl->getReference(0));
	CReferenceMaker *drm = dynamic_cast<CReferenceMaker *>(del);
	if (!del || del->classDesc()->classId() != s_StdMat2ClassId)
	{
		notes.push_back(label + ": the material has no Standard delegate whose diffuse map could follow the slot");
		return true;
	}
	CReferenceMaker *texmaps = dynamic_cast<CReferenceMaker *>(drm->getReference(1));
	CParamBlock2 *maps = nullptr;
	for (uint r = 0; r < drm->nbReferences() && !maps; ++r)
	{
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(drm->getReference(r));
		if (pb2 && pb2->hasHeader() && pb2->blockId() == s_StdMapsBlock) maps = pb2;
	}
	const CParamBlock2::SParam *mapsParam = maps ? maps->findParam(s_StdMapsMaps) : nullptr;
	const CParamBlock2::SParam *enablesParam = maps ? maps->findParam(s_StdMapsEnables) : nullptr;
	CStorageRaw *mask = orphanRaw(dynamic_cast<CSceneClass *>(texmaps), s_TexmapsMaskChunk);
	const bool hasEntry = texmaps && texmaps->nbReferences() > 2 * s_DiffuseMap + 1 && texmaps->getReference(2 * s_DiffuseMap);
	// Every part of the entry as the tab setters take it, so that all of them change or none
	const bool layout = texmaps && mapsParam && enablesParam && mask && mask->Value.size() == 4 && (!texmap || hasEntry) && mapsParam->IsTab
	    && enablesParam->IsTab && mapsParam->TabComplete && enablesParam->TabComplete && mapsParam->baseType() == CParamBlock2::TYPE_TEXMAP
	    && enablesParam->baseType() == CParamBlock2::TYPE_BOOL && mapsParam->TabI.size() > s_DiffuseMap && enablesParam->TabI.size() > s_DiffuseMap
	    && mapsParam->TabFlags.size() > s_DiffuseMap && enablesParam->TabFlags.size() > s_DiffuseMap
	    && (mapsParam->TabFlags[s_DiffuseMap] & 0x40) != 0 && (enablesParam->TabFlags[s_DiffuseMap] & 0x40) != 0;
	if (!layout)
	{
		notes.push_back(label + ": the Standard delegate holds no diffuse map entry of the known layout; its diffuse map in the modelling program stays as it was");
		return true;
	}
	// The delegate and its maps belong to this material only
	const CSceneClass *owned[3] = { del, dynamic_cast<CSceneClass *>(texmaps), maps };
	const CSceneClass *owners[3] = { object(index), del, del };
	for (uint k = 0; k < 3; ++k)
	{
		std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = m_Referrers.find(owned[k]);
		for (size_t i = 0; it != m_Referrers.end() && i < it->second.size(); ++i)
		{
			if (it->second[i].Owner != owners[k] && !isView(it->second[i].Owner))
			{
				notes.push_back(label + ": the Standard delegate's maps are shared with " + describeReferrer(it->second[i]) + "; its diffuse map stays as it was");
				return true;
			}
		}
	}
	if (!apply) return true;
	if (!maps->setTabRefIndex(s_StdMapsMaps, s_DiffuseMap, texmap ? (sint32)indexOf(texmap) : -1) || !maps->setTabBool(s_StdMapsEnables, s_DiffuseMap, texmap != nullptr))
	{
		problems.push_back(label + ": the Standard delegate's map table did not take the diffuse map");
		return false;
	}
	if (texmap || texmaps->nbReferences() > 2 * s_DiffuseMap + 1) texmaps->setReference(2 * s_DiffuseMap + 1, dynamic_cast<CReferenceMaker *>(texmap));
	uint32 bits;
	memcpy(&bits, &mask->Value[0], 4);
	bits = texmap ? (bits | (1u << s_DiffuseMap)) : (bits & ~(1u << s_DiffuseMap));
	memcpy(&mask->Value[0], &bits, 4);
	return true;
}

bool CMaxMaterialWriter::writeSlot(uint32 index, uint slot, const CTextureSlot &before, const CTextureSlot &after, bool apply,
    std::vector<std::string> &problems, std::vector<std::string> &notes)
{
	if (sameTexmap(before, after)) return true;
	const std::string label = materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
	CSceneClass *texmap = slotTexmap(index, slot);
	if (after.Kind == TexMapNone)
	{
		CTextureSlot empty;
		empty.resetTexMap();
		if (!sameTexmap(empty, after))
		{
			problems.push_back(label + ": a slot without a texmap keeps no texmap values");
			return false;
		}
		return pointSlot(index, slot, nullptr, apply, problems, notes);
	}
	if (after.Kind != TexMapBitmap && after.Kind != TexMapMultiBitmap)
	{
		problems.push_back(label + ": " + kindName(after.Kind) + " cannot be written into a .max file");
		return false;
	}
	// The slot's own texmap, edited in place
	std::vector<std::string> inPlace;
	if (texmap && writeSlotInPlace(index, slot, before, after, false, inPlace, false))
		return writeSlotInPlace(index, slot, before, after, apply, problems, true);
	if (!texmap) inPlace.push_back(label + ": the slot holds no texmap: a new texmap is a structural edit");
	// Or a texmap the file holds with the new values
	if (CSceneClass *other = findTexmapWith(after))
		return pointSlot(index, slot, other, apply, problems, notes);
	for (size_t i = 0; i < inPlace.size(); ++i)
		problems.push_back(inPlace[i] + (i == 0 ? "; no texmap of the file has the new values to point the slot at" : ""));
	return false;
}

bool CMaxMaterialWriter::fieldWritable(uint32 index, uint slot, TTexField field, std::string &reason) const
{
	CMaterialParams params;
	if (!fileParams(index, params, reason)) return false;
	const CTextureSlot &before = params.Slots[slot];
	if (before.Kind != TexMapBitmap && before.Kind != TexMapMultiBitmap)
	{
		reason = std::string("the slot holds ") + kindName(before.Kind) + ": a texmap of another kind is a structural edit";
		return false;
	}
	CTextureSlot after = before;
	CParamValue v = getTexField(before, field);
	CParamValue other = otherValue(v);
	if (field == TexFieldMapChannel) other = CParamValue::fromInt(v.asInt() == 1 ? 2 : 1);
	// ASCII probes for the strings: what a value outside ASCII cannot take is a matter of the value
	if (v.type() == CParamValue::TypeString)
	{
		const std::string probe = field == TexFieldFile ? "R:\\graphics\\probe.tga" : (field == TexFieldName ? "probe" : "probe.tga");
		other = CParamValue::fromString(v.asString() == probe ? probe + "_" : probe);
	}
	std::string err;
	if (!setTexField(after, field, other, &err))
	{
		reason = err;
		return false;
	}
	std::vector<std::string> problems;
	if (const_cast<CMaxMaterialWriter *>(this)->writeSlotInPlace(index, slot, before, after, false, problems, false)) return true;
	reason = problems.empty() ? std::string("not writable") : problems[0];
	return false;
}

bool CMaxMaterialWriter::paramWritable(uint32 index, const CParamKey &key, std::string &reason) const
{
	if (!materialCheck(index, reason)) return false;
	if ((uint)key.Param >= (uint)ParamCount)
	{
		reason = "unknown parameter";
		return false;
	}
	const CParamInfo &info = paramInfo(key.Param);
	if (!key.isTexField())
	{
		if (info.Type == ParamTexMap)
		{
			reason = quoted(info.Name) + " is a texmap: its fields are written";
			return false;
		}
		if (info.Flags & FlagDerived)
		{
			reason = quoted(info.Name) + " follows the shader type";
			return false;
		}
		if (!scalarWritable(index, key.Param, reason)) return false;
		if (key.Param == P_iShaderType)
		{
			// Every derived flag goes with it
			for (size_t i = 0; i < sizeof(s_DerivedFlags) / sizeof(s_DerivedFlags[0]); ++i)
			{
				SScalar s = scalar(index, s_DerivedFlags[i]);
				if (s.Kind == SScalar::None)
				{
					reason = s.Reason;
					return false;
				}
			}
		}
		return true;
	}
	if (info.Type != ParamTexMap || (uint)key.Field >= (uint)NumTexFields)
	{
		reason = "not a texmap field";
		return false;
	}
	const uint slot = (uint)info.Slot;
	switch (key.Field)
	{
	case TexFieldKind:
		if (!slotTexmap(index, slot))
		{
			reason = "the slot holds no texmap: a new texmap is a structural edit";
			return false;
		}
		return true;
	case TexFieldClassName:
		reason = "the texmap class is read from the file only";
		return false;
	default:
		if (key.Field >= TexFieldCubeFile1 && key.Field < TexFieldCubeFile1 + (int)NumCubeFaces)
		{
			reason = "cube maps are not written into .max files";
			return false;
		}
		return fieldWritable(index, slot, key.Field, reason);
	}
}

bool CMaxMaterialWriter::texMapKindWritable(uint32 index, uint slot, TTexMapKind kind, std::string &reason) const
{
	if (!materialCheck(index, reason)) return false;
	if (slot >= NumTextureSlots)
	{
		reason = "texture slots are 1 to 8";
		return false;
	}
	CSceneClass *texmap = slotTexmap(index, slot);
	STexObjects o = texObjects(texmap);
	if (kind == TexMapNone)
	{
		if (!texmap) reason = "the slot holds no texmap";
		return texmap != nullptr;
	}
	if (texmap && o.Kind == kind) return true;
	reason = std::string("the slot holds ") + kindName(o.Kind) + ": " + kindName(kind) + " in its place is a structural edit (a texmap of the file with the same values can take the slot)";
	return false;
}

bool CMaxMaterialWriter::trackWritable(uint32 index, uint slot, TTexMatCoord coord, std::string &reason) const
{
	if (!materialCheck(index, reason)) return false;
	CMaterialParams params;
	if (!fileParams(index, params, reason)) return false;
	if (slot >= NumTextureSlots || (uint)coord >= (uint)NumTexMatCoords)
	{
		reason = "no such track";
		return false;
	}
	const CTextureSlot &before = params.Slots[slot];
	if (before.Tracks[coord].Keys.empty())
	{
		reason = "the coordinate is not animated: making it animated is a structural edit";
		return false;
	}
	CTextureSlot after = before;
	// A value that differs from the stored one whatever its size
	const float stored = after.Tracks[coord].Keys[0].Value;
	after.Tracks[coord].Keys[0].Value = stored + 1.f != stored ? stored + 1.f : (stored != 0.f ? 0.f : 1.f);
	std::vector<std::string> problems;
	if (const_cast<CMaxMaterialWriter *>(this)->writeSlotInPlace(index, slot, before, after, false, problems, false)) return true;
	reason = problems.empty() ? std::string("not writable") : problems[0];
	return false;
}

// ---------------------------------------------------------------------------------------------
// Standard delegate values

void CMaxMaterialWriter::writeDelegateValues(uint32 index, const CMaterialParams &before, const CMaterialParams &after, bool apply,
    std::vector<std::string> &notes)
{
	struct SMirror
	{
		TParamId Param;
		/// 0: std2_shader block of the delegate, 1: std2_extended block, 2: block 0 of its shader
		uint Where;
		uint16 Id;
		const char *Name;
	};
	static const SMirror mirrors[] = {
		{ P_bTwoSided, 0, 2, "twoSided" },
		{ P_pOpacity, 1, 1, "opacity" },
		{ P_cAmbient, 2, 0, "ambient" },
		{ P_cDiffuse, 2, 1, "diffuse" },
		{ P_cSpecular, 2, 2, "specular" },
		{ P_pSpecularLevel, 2, 9, "specularLevel" },
		{ P_pGlossiness, 2, 10, "glossiness" },
		{ P_cSelfIllumColor, 2, 8, "selfIllumColor" },
		{ P_pSelfIllumAmount, 2, 7, "selfIllumAmount" },
		{ P_bUseSelfIllumColor, 2, 6, "useSelfIllumColor" },
	};
	const std::string label = materialLabel(index);
	CReferenceMaker *mtl = dynamic_cast<CReferenceMaker *>(object(index));
	CSceneClass *del = dynamic_cast<CSceneClass *>(mtl->getReference(0));
	CReferenceMaker *drm = dynamic_cast<CReferenceMaker *>(del);
	CParamBlock2 *blocks[3] = { nullptr, nullptr, nullptr };
	CSceneClass *shader = nullptr;
	if (del && del->classDesc()->classId() == s_StdMat2ClassId)
	{
		for (uint r = 0; r < drm->nbReferences(); ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(drm->getReference(r));
			if (pb2 && pb2->hasHeader() && pb2->blockId() == 0 && !blocks[0]) blocks[0] = pb2;
			if (pb2 && pb2->hasHeader() && pb2->blockId() == 1 && !blocks[1]) blocks[1] = pb2;
		}
		shader = dynamic_cast<CSceneClass *>(drm->getReference(2));
		CReferenceMaker *srm = dynamic_cast<CReferenceMaker *>(shader);
		if (shader && shader->classDesc()->classId() == s_BlinnClassId)
		{
			for (uint r = 0; srm && r < srm->nbReferences() && !blocks[2]; ++r)
			{
				CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(srm->getReference(r));
				if (pb2 && pb2->hasHeader() && pb2->blockId() == 0) blocks[2] = pb2;
			}
		}
	}
	// The delegate, its shader and their blocks belong to this material only
	std::string shared;
	{
		const CSceneClass *owned[5] = { del, shader, blocks[0], blocks[1], blocks[2] };
		const CSceneClass *owners[5] = { object(index), del, del, del, shader };
		for (uint k = 0; k < 5 && shared.empty(); ++k)
		{
			std::map<const CSceneClass *, std::vector<SReferrer>>::const_iterator it = owned[k] ? m_Referrers.find(owned[k]) : m_Referrers.end();
			for (size_t r = 0; it != m_Referrers.end() && r < it->second.size() && shared.empty(); ++r)
				if (it->second[r].Owner != owners[k] && !isView(it->second[r].Owner)) shared = "the delegate is shared with " + describeReferrer(it->second[r]);
		}
	}
	for (size_t i = 0; i < sizeof(mirrors) / sizeof(mirrors[0]); ++i)
	{
		const SMirror &m = mirrors[i];
		const CParamValue v = getParam(after, m.Param);
		if (sameValue(getParam(before, m.Param), v)) continue;
		CParamBlock2 *pb2 = blocks[m.Where];
		const CParamBlock2::SParam *p = pb2 ? pb2->findParam(m.Id) : nullptr;
		std::string why;
		if (!shared.empty()) why = shared;
		else if (!del || del->classDesc()->classId() != s_StdMat2ClassId) why = "the material has no Standard delegate";
		else if (m.Where == 2 && (!shader || shader->classDesc()->classId() != s_BlinnClassId)) why = "the delegate's shader is a " + displayName(shader) + ", not Blinn";
		else if (!p) why = "the delegate does not store it";
		else if (p->IsTab || !p->HasConstant) why = "a " + displayName(dynamic_cast<CSceneClass *>(pb2->refValue(*p))) + " controller drives it on the delegate";
		else if (!storedTypeFits(paramInfo(m.Param).Type, p->baseType())) why = "the delegate stores it with another type";
		else if (apply && !setConstant(pb2, m.Id, paramInfo(m.Param).Type, v)) why = "the delegate's constant does not take it";
		if (!why.empty())
			notes.push_back(label + ": the Standard delegate's " + m.Name + " is not kept in step (" + why + "); the modelling program shows its old value until the material's rollout updates it");
	}
}

// ---------------------------------------------------------------------------------------------

bool CMaxMaterialWriter::writeMaterial(uint32 index, const CMaterialParams &after, bool apply, std::vector<std::string> &problems,
    std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index);
	const size_t problemsBefore = problems.size();
	std::string reason;
	if (!materialCheck(index, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (apply) forgetReads();
	CMaterialParams before;
	if (!fileParams(index, before, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (before.Kind != after.Kind || before.Version != after.Version)
	{
		problems.push_back(label + ": the material's kind or script version differs from the file's");
		return false;
	}

	// Scalar parameters (the flags derived from the shader type go with it)
	const bool shaderChanged = before.iShaderType != after.iShaderType;
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		if (rows[i].Type == ParamTexMap) continue;
		const CParamValue v = getParam(after, rows[i].Id);
		if (sameValue(getParam(before, rows[i].Id), v)) continue;
		if (shaderChanged && (rows[i].Flags & FlagDerived)) continue;
		std::string problem;
		if (!writeScalar(index, rows[i].Id, v, apply, problem)) problems.push_back(label + ": " + problem);
	}
	if (shaderChanged) writeDerivedFlags(index, after, apply, problems);

	// Name
	if (before.Name != after.Name)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(object(index));
		if (!mb->hasName()) problems.push_back(label + ": the material stores no name chunk: adding one is a structural edit");
		else if (apply && !mb->setName(after.Name, reason)) problems.push_back(label + ": the name " + quoted(after.Name) + " cannot be written: " + reason);
		else if (!apply && !validText(after.Name))
			problems.push_back(label + ": the name " + quoted(after.Name) + " is not valid UTF-8 text without NUL characters");
	}

	// Texture slots
	for (uint s = 0; s < NumTextureSlots; ++s)
		writeSlot(index, s, before.Slots[s], after.Slots[s], apply, problems, notes);

	// The Standard delegate
	writeDelegateValues(index, before, after, apply && problems.size() == problemsBefore, notes);

	if (!apply || problems.size() != problemsBefore) return problems.size() == problemsBefore;

	// Read back: the extraction of the written material must be the edited parameters
	forgetReads();
	CMaterialParams now;
	if (!fileParams(index, now, reason))
	{
		problems.push_back(label + ": after the write: " + reason);
		return false;
	}
	std::vector<std::string> differences = paramDifferences(now, after);
	for (size_t i = 0; i < differences.size(); ++i)
		problems.push_back(label + ": after the write, " + differences[i]);
	return differences.empty();
}

std::vector<std::string> paramDifferences(const CMaterialParams &file, const CMaterialParams &document)
{
	std::vector<std::string> out;
	if (file.Kind != document.Kind) out.push_back("the material kind differs");
	if (file.Version != document.Version) out.push_back("the script version is " + NLMISC::toString(file.Version) + " in the file and " + NLMISC::toString(document.Version) + " in the document");
	if (file.Name != document.Name) out.push_back("the name is " + quoted(file.Name) + " in the file and " + quoted(document.Name) + " in the document");
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		if (rows[i].Type == ParamTexMap) continue;
		const CParamValue a = getParam(file, rows[i].Id), b = getParam(document, rows[i].Id);
		if (!sameValue(a, b)) out.push_back(rows[i].Name + " is " + a.toString() + " in the file and " + b.toString() + " in the document");
	}
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (uint s = 0; s < NumTextureSlots; ++s)
	{
		for (size_t f = 0; f < fields.size(); ++f)
		{
			const CParamValue a = getTexField(file.Slots[s], fields[f].Id), b = getTexField(document.Slots[s], fields[f].Id);
			if (!sameValue(a, b))
				out.push_back(paramInfo(textureParam(s)).Name + "." + fields[f].Name + " is " + a.toString() + " in the file and " + b.toString() + " in the document");
		}
		for (uint c = 0; c < NumTexMatCoords; ++c)
			if (!sameTrack(file.Slots[s].Tracks[c], document.Slots[s].Tracks[c]))
				out.push_back("the animation of " + texFieldInfo(texMatCoordField((TTexMatCoord)c)).Name + " of texture slot " + NLMISC::toString(s + 1) + " differs");
	}
	if (!(file.Notes == document.Notes)) out.push_back("the notes about stored values differ");
	return out;
}

} /* namespace NLMTLDOC */

/* end of file */
