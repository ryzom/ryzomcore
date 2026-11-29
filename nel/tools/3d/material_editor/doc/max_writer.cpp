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
#include "../../pipeline_max/builtin/reference_maker.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max_export_common/max_document.h"
#include "../../pipeline_max_export_shape/material_build.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMTL;

namespace NLMTLDOC {

namespace {

// What the NeL Material script means (not how the file stores it)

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

/// The values of the Standard delegate the script copies from the nlbp block
struct SMirror
{
	TParamId Param;
	PMAXMTL::CStdMatDelegate::TValue Value;
};
const SMirror s_Mirrors[] = {
	{ P_bTwoSided, PMAXMTL::CStdMatDelegate::TwoSided },
	{ P_pOpacity, PMAXMTL::CStdMatDelegate::Opacity },
	{ P_cAmbient, PMAXMTL::CStdMatDelegate::Ambient },
	{ P_cDiffuse, PMAXMTL::CStdMatDelegate::Diffuse },
	{ P_cSpecular, PMAXMTL::CStdMatDelegate::Specular },
	{ P_pSpecularLevel, PMAXMTL::CStdMatDelegate::SpecularLevel },
	{ P_pGlossiness, PMAXMTL::CStdMatDelegate::Glossiness },
	{ P_cSelfIllumColor, PMAXMTL::CStdMatDelegate::SelfIllumColor },
	{ P_pSelfIllumAmount, PMAXMTL::CStdMatDelegate::SelfIllumAmount },
	{ P_bUseSelfIllumColor, PMAXMTL::CStdMatDelegate::UseSelfIllumColor },
};

/// Texture slot 1 is the one the script copies into the delegate's diffuse map
const uint s_DiffuseSlot = 0;

std::string displayName(const CSceneClass *sc)
{
	if (!sc) return "missing";
	return ucstring(sc->classDesc()->displayName()).toUtf8();
}

// Whether a stored record type takes a value of a catalogue type through the typed setters
bool storedTypeFits(TParamType type, uint16 stored)
{
	switch (type)
	{
	case ParamBool: return CParamBlock2::typeIsBool(stored);
	case ParamInt: return CParamBlock2::typeIsInt(stored);
	case ParamFloat:
	case ParamPercent: return CParamBlock2::typeIsFloat(stored);
	case ParamColor: return CParamBlock2::typeIsColor(stored);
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

/// Valid UTF-8 without NUL characters: what names take
bool validText(const std::string &utf8)
{
	return utf8.find('\0') == std::string::npos && NLMISC::CUtfStringView(NLMISC::CUtfStringView(utf8).toUtf16()).toUtf8() == utf8;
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

TTexMapKind kindOf(const PMAXMTL::STexmapParts &parts)
{
	if (!parts.Texmap) return TexMapNone;
	switch (parts.Kind)
	{
	case PMAXMTL::TexmapBitmap: return TexMapBitmap;
	case PMAXMTL::TexmapMultiBitmap: return TexMapMultiBitmap;
	default: return TexMapUnsupported;
	}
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
    , m_Uses(document.scene() ? document.scene()->container() : nullptr)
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
	if (!document.config())
	{
		m_NelDefError = document.configError().empty() ? std::string("the file has no Config stream, which holds the NeL Material definition") : document.configError();
		m_MultiDefError = m_NelDefError;
	}
	else
	{
		m_HaveNelDef = PMAXMTL::nelMaterialDefinition(*document.config(), m_NelDef, m_NelDefError);
		m_HaveMultiDef = PMAXMTL::nelMultiBitmapDefinition(*document.config(), m_MultiDef, m_MultiDefError);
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

std::string CMaxMaterialWriter::materialLabel(uint32 index) const
{
	CMtlBase *mb = dynamic_cast<CMtlBase *>(object(index));
	return "material " + quoted(mb ? mb->name() : NLMISC::toString("#%u", index));
}

bool CMaxMaterialWriter::ownedOnly(const std::vector<std::pair<CSceneClass *, CSceneClass *>> &objectAndOwner, std::string &why) const
{
	for (size_t i = 0; i < objectAndOwner.size(); ++i)
	{
		if (const PMAXREF::SReferrer *other = m_Uses.otherOwner(objectAndOwner[i].first, objectAndOwner[i].second))
		{
			why = "a part of it is also used by " + m_Uses.describe(*other);
			return false;
		}
	}
	return true;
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
	if (!PMAXMTL::checkScriptedBlocks(mtl, m_NelDef, reason)) return false;
	// The exporter reads the catalogue's blocks by position and their parameters by the ids of the
	// script version: the stored definition must give the same ones
	if (!PMAXMTL::checkPositionalBlocks(mtl, m_NelDef, (uint)NumBlocks, reason)) return false;
	std::vector<PMAXMTL::SExpectedParam> expected;
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const sint pid = scriptParamId(rows[i].Id, version);
		if (pid < 0) continue;
		PMAXMTL::SExpectedParam e;
		e.Name = rows[i].Name;
		e.Block = (uint)rows[i].Block;
		e.Id = (uint16)pid;
		expected.push_back(e);
	}
	return PMAXMTL::checkDefinitionIds(m_NelDef, expected, reason);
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
	else if (!mb || sc->classDesc()->classId() != PMAXMTL::CLASSID_MULTI_MTL)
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
	if (!validText(name))
	{
		problems.push_back(label + ": the name " + quoted(name) + " is not valid UTF-8 text without NUL characters");
		return false;
	}
	if (apply && !mb->setName(name, reason))
	{
		problems.push_back(label + ": the name " + quoted(name) + " cannot be written: " + reason);
		return false;
	}
	if (apply) forgetReads();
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
	std::vector<PMAXREF::TAllowedUse> allowed(1, PMAXREF::TAllowedUse(s.Block, (sint32)p->RefSlot));
	if (const PMAXREF::SReferrer *other = m_Uses.otherUse(s.Controller, allowed))
	{
		s.Reason = quoted(info.Name) + " is driven by a " + displayName(s.Controller) + " controller that "
		    + (other->Owner == s.Block ? std::string("another parameter of the same block") : m_Uses.describe(*other)) + " uses too";
		return s;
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
		if (PMAXMTL::COnOffController(s.Controller).valid())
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
	std::string err;
	if (s.Kind == SScalar::Constant)
	{
		if (apply && !setConstant(s.Block, s.Id, info.Type, value))
		{
			problem = quoted(info.Name) + ": the stored constant does not take " + value.toString();
			return false;
		}
		return true;
	}
	if (s.Kind == SScalar::OnOff)
	{
		if (apply && !PMAXMTL::COnOffController(s.Controller).setStateAt0(value.asBool(), err))
		{
			problem = quoted(info.Name) + ": " + err;
			return false;
		}
		return true;
	}
	// A Linear or Bezier Float controller
	if (!PMAXMTL::canSetFloatControllerAt0(s.Controller, err))
	{
		problem = quoted(info.Name) + ": " + err;
		return false;
	}
	const float f = info.Type == ParamInt ? (float)value.asInt() : value.asFloat();
	if (apply && !PMAXMTL::setFloatControllerAt0(s.Controller, f, err))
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
	if (s.Kind == SScalar::FloatController && !PMAXMTL::canSetFloatControllerAt0(s.Controller, reason))
	{
		reason = quoted(paramInfo(id).Name) + ": " + reason;
		return false;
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
		else if (apply && !PMAXMTL::COnOffController(s.Controller).setStateAt0(target, err))
		{
			// An On/Off controller: its state at tick 0 follows the shader type (the parameters keep
			// what the exporter reads for the flag)
			problems.push_back(label + ": " + quoted(paramInfo(id).Name) + ": " + err);
			ok = false;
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

PMAXMTL::CStdMatDelegate CMaxMaterialWriter::delegateOf(uint32 index) const
{
	return PMAXMTL::CStdMatDelegate(PMAXMTL::nelMaterialDelegate(dynamic_cast<CReferenceMaker *>(object(index))));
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
	CParamBlock2 *textures = nullptr;
	sint refSlot = -1;
	std::string err;
	// The uses the slot itself makes: its reference, and the maps of the material's own Standard
	// delegate (the script mirrors the slots there; the delegate is the same material's view in the
	// modelling program)
	std::vector<PMAXREF::TAllowedUse> own;
	if (PMAXMTL::nelTextureReference(mtl, m_NelDef, slot, textures, refSlot, err)) own.push_back(PMAXREF::TAllowedUse(textures, (sint32)refSlot));
	PMAXMTL::CStdMatDelegate del = delegateOf(index);
	if (del.texmapsObject()) own.push_back(PMAXREF::TAllowedUse(del.texmapsObject(), PMAXREF::AnySlot));
	if (del.mapsBlock()) own.push_back(PMAXREF::TAllowedUse(del.mapsBlock(), PMAXREF::AnySlot));
	const CMtlBase *mb = dynamic_cast<const CMtlBase *>(texmap);
	const std::string name = quoted(mb ? mb->name() : std::string());
	if (const PMAXREF::SReferrer *other = m_Uses.otherUse(texmap, own))
	{
		reason = "the texmap " + name + " is also used by " + m_Uses.describe(*other) + ": editing it here would change that too";
		return false;
	}
	// Every object an edit in place writes, with the only owner it may have
	std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
	PMAXMTL::texmapEditedObjects(PMAXMTL::texmapParts(texmap), parts);
	if (!ownedOnly(parts, reason))
	{
		reason = "the texmap " + name + ": " + reason + ": editing it here would change that too";
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::writeSlotInPlace(uint32 index, uint slot, const CTextureSlot &before, const CTextureSlot &after, bool apply,
    std::vector<std::string> &problems, bool track)
{
	const std::string label = materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
	const size_t problemsBefore = problems.size();
	CSceneClass *texmap = slotTexmap(index, slot);
	const PMAXMTL::STexmapParts parts = PMAXMTL::texmapParts(texmap);
	std::string reason, err;
	if (!texmap)
	{
		problems.push_back(label + ": the slot holds no texmap: a new texmap is a structural edit");
		return false;
	}
	if (kindOf(parts) != after.Kind)
	{
		problems.push_back(label + ": the slot holds " + kindName(kindOf(parts)) + ": " + kindName(after.Kind) + " in its place is a structural edit");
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
		if (!parts.Bitmap) problems.push_back(label + ": the texmap has no bitmap");
		else if (!PMAXMTL::checkBitmapPath(parts.Bitmap, after.File, reason)) problems.push_back(label + ": the path " + quoted(after.File) + " cannot be written: " + reason);
		else if (!PMAXMTL::bitmapPathReadWhereWritten(parts.Bitmap, reason)) problems.push_back(label + ": " + reason);
		else if (apply && !PMAXMTL::setBitmapPath(parts.Bitmap, after.File, err)) problems.push_back(label + ": the path " + quoted(after.File) + " cannot be written: " + err);
	}

	// The eight file names of a NeL Multi Bitmap
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
	{
		if (before.MultiFiles[k] == after.MultiFiles[k]) continue;
		const std::string what = label + ", file " + NLMISC::toString(k + 1);
		if (!m_HaveMultiDef) problems.push_back(what + ": " + m_MultiDefError);
		else if (!PMAXMTL::canSetMultiBitmapFile(parts, m_MultiDef, k, after.MultiFiles[k], reason)) problems.push_back(what + ": " + reason);
		else if (apply && !PMAXMTL::setMultiBitmapFile(parts, m_MultiDef, k, after.MultiFiles[k], err)) problems.push_back(what + ": " + err);
	}

	// Placement
	PMAXMTL::CUVGenPlacement placement(parts.Placement);
	const float beforeValues[7] = { before.UOffset, before.VOffset, before.UTiling, before.VTiling, before.UAngle, before.VAngle, before.WAngle };
	const float afterValues[7] = { after.UOffset, after.VOffset, after.UTiling, after.VTiling, after.UAngle, after.VAngle, after.WAngle };
	static const PMAXMTL::CUVGenPlacement::TCoord coords[7] = { PMAXMTL::CUVGenPlacement::UOffset, PMAXMTL::CUVGenPlacement::VOffset, PMAXMTL::CUVGenPlacement::UTiling,
		PMAXMTL::CUVGenPlacement::VTiling, PMAXMTL::CUVGenPlacement::UAngle, PMAXMTL::CUVGenPlacement::VAngle, PMAXMTL::CUVGenPlacement::WAngle };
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
			if (!placement.canSetValue(coords[c], reason)) problems.push_back(label + ": the " + coordNames[c] + ": " + reason);
			else if (apply && !placement.setValue(coords[c], afterValues[c], err)) problems.push_back(label + ": the " + coordNames[c] + ": " + err);
		}
		if ((before.WrapU != after.WrapU || before.WrapV != after.WrapV) && apply && !placement.setWrap(after.WrapU, after.WrapV, err))
			problems.push_back(label + ": " + err);
		if (before.MapChannel != after.MapChannel)
		{
			if (!placement.canSetMapChannel(after.MapChannel, reason)) problems.push_back(label + ": " + reason);
			else if (apply && !placement.setMapChannel(after.MapChannel, err)) problems.push_back(label + ": " + err);
		}
	}

	// Crop
	PMAXMTL::CBitmapCrop crop(parts.BitmapParams);
	const float cropBefore[4] = { before.CropU, before.CropV, before.CropW, before.CropH };
	const float cropAfter[4] = { after.CropU, after.CropV, after.CropW, after.CropH };
	static const char *cropNames[4] = { "crop U", "crop V", "crop width", "crop height" };
	for (uint c = 0; c < 4; ++c)
	{
		if (sameFloat(cropBefore[c], cropAfter[c])) continue;
		const PMAXMTL::CBitmapCrop::TValue v = (PMAXMTL::CBitmapCrop::TValue)c;
		if (!crop.canSetValue(v, reason)) problems.push_back(label + ": the " + cropNames[c] + ": " + reason);
		else if (apply && !crop.setValue(v, cropAfter[c], err)) problems.push_back(label + ": the " + cropNames[c] + ": " + err);
	}
	if (before.CropApply != after.CropApply)
	{
		if (!crop.canSetApply(reason)) problems.push_back(label + ": " + reason);
		else if (apply && !crop.setApply(after.CropApply, err)) problems.push_back(label + ": " + err);
	}

	// Keys of the animated coordinates
	for (uint c = 0; c < NumTexMatCoords; ++c)
	{
		const CParamTrack &bt = before.Tracks[c];
		const CParamTrack &at = after.Tracks[c];
		if (sameTrack(bt, at)) continue;
		const PMAXMTL::CUVGenPlacement::TCoord coord = PMAXMTL::CUVGenPlacement::animatableCoord(c);
		const std::string what = label + ", animation of the " + coordNames[coord];
		if (at.Interpolation != CParamTrack::Linear || !at.ControllerClass.empty())
		{
			problems.push_back(what + ": the track is not a linear track");
			continue;
		}
		std::vector<sint32> times;
		std::vector<float> values;
		for (size_t k = 0; k < at.Keys.size(); ++k)
		{
			times.push_back(at.Keys[k].Time);
			values.push_back(at.Keys[k].Value);
		}
		if (!placement.valid()) problems.push_back(what + ": the texmap has no placement with the known layout");
		else if (!placement.canSetKeys(coord, times, at.HasRange, at.RangeBegin, at.RangeEnd, reason)) problems.push_back(what + ": " + reason);
		else if (apply && !placement.setKeys(coord, times, values, err)) problems.push_back(what + ": " + err);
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
		if (PMAXMTL::texmapParts(sc).Kind == PMAXMTL::TexmapOther) continue;
		if (m_EditedTexmaps.count(sc)) continue;
		// Not the bitmap inside a NeL Multi Bitmap (a slot would share it with that texmap)
		if (m_Uses.usedByClass(sc, PMAXMTL::CLASSID_NEL_MULTI_BITMAP.a(), PMAXMTL::CLASSID_NEL_MULTI_BITMAP.b())) continue;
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
	CParamBlock2 *textures;
	sint refSlot;
	if (!PMAXMTL::nelTextureReference(mtl, m_NelDef, slot, textures, refSlot, err))
	{
		problems.push_back(label + ": " + err);
		return false;
	}
	if (apply && !PMAXMTL::setNelTexture(mtl, m_NelDef, slot, dynamic_cast<CReferenceMaker *>(texmap), err))
	{
		problems.push_back(label + ": " + err);
		return false;
	}
	if (texmap) m_PointedTexmaps.insert(texmap);
	if (slot != s_DiffuseSlot) return true;

	// The Standard delegate's diffuse map follows texture slot 1, as the script sets it
	PMAXMTL::CStdMatDelegate del = delegateOf(index);
	std::string why;
	std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
	if (del.valid())
	{
		parts.push_back(std::make_pair(del.material(), object(index)));
		del.writtenObjects(parts);
	}
	if (!del.valid()) why = "the material has no Standard delegate";
	else if (!del.canSetDiffuseMap(texmap != nullptr, why)) { }
	else if (!ownedOnly(parts, why)) { }
	if (!why.empty())
	{
		notes.push_back(label + ": the Standard delegate's diffuse map is not kept in step (" + why + "); in the modelling program it stays as it was");
		return true;
	}
	if (apply && !del.setDiffuseMap(texmap, texmap ? (sint32)m_Uses.storageIndex(texmap) : -1, err))
	{
		problems.push_back(label + ": the Standard delegate's diffuse map: " + err);
		return false;
	}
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
	const TTexMapKind stored = kindOf(PMAXMTL::texmapParts(texmap));
	if (kind == TexMapNone)
	{
		if (!texmap) reason = "the slot holds no texmap";
		return texmap != nullptr;
	}
	if (texmap && stored == kind) return true;
	reason = std::string("the slot holds ") + kindName(stored) + ": " + kindName(kind) + " in its place is a structural edit (a texmap of the file with the same values can take the slot)";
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
	const std::string label = materialLabel(index);
	PMAXMTL::CStdMatDelegate del = delegateOf(index);
	// The delegate, its shader and their blocks belong to this material only
	std::string shared;
	if (del.valid())
	{
		std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
		parts.push_back(std::make_pair(del.material(), object(index)));
		del.writtenObjects(parts);
		ownedOnly(parts, shared);
	}
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		const SMirror &m = s_Mirrors[i];
		const CParamValue v = getParam(after, m.Param);
		if (sameValue(getParam(before, m.Param), v)) continue;
		std::string why;
		if (!del.valid()) why = "the material has no Standard delegate";
		else if (!shared.empty()) why = "the delegate is shared: " + shared;
		else if (!del.canSetValue(m.Value, why)) { }
		else if (apply)
		{
			const float c[3] = { v.asColor().R, v.asColor().G, v.asColor().B };
			switch (v.type())
			{
			case CParamValue::TypeBool: del.setBool(m.Value, v.asBool(), why); break;
			case CParamValue::TypeFloat: del.setFloat(m.Value, v.asFloat(), why); break;
			case CParamValue::TypeColor: del.setColor(m.Value, c, why); break;
			default: why = "a value of another kind"; break;
			}
		}
		if (!why.empty())
			notes.push_back(label + ": the Standard delegate's " + PMAXMTL::CStdMatDelegate::valueName(m.Value) + " is not kept in step (" + why
			    + "); the modelling program shows its old value until the material's rollout updates it");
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
		else if (!validText(after.Name)) problems.push_back(label + ": the name " + quoted(after.Name) + " is not valid UTF-8 text without NUL characters");
		else if (apply && !mb->setName(after.Name, reason)) problems.push_back(label + ": the name " + quoted(after.Name) + " cannot be written: " + reason);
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
