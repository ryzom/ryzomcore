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
#include "doc_types.h"

#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

#include "../../nel_material/material_logic.h"
#include "../../pipeline_max/scene.h"
#include "../../pipeline_max/scene_class.h"
#include "../../pipeline_max/max_document.h"
#include "../../pipeline_max/builtin/reference_maker.h"
#include "../../pipeline_max/builtin/mtl_base.h"
#include "../../pipeline_max/builtin/multi_mtl.h"
#include "../../pipeline_max/builtin/param_block_2.h"
#include "../../pipeline_max/builtin/control_keyframer.h"
#include "../../pipeline_max/builtin/control_on_off.h"
#include "../../pipeline_max/builtin/bitmap_tex.h"
#include "../../pipeline_max/builtin/reflect_refract.h"
#include "../../pipeline_max/builtin/std_uv_gen.h"
#include "../../pipeline_max/builtin/std_mat_2.h"
#include "../../pipeline_max/builtin/nel_mtl.h"
#include "../../pipeline_max/builtin/nel_multi_bitmap.h"
#include "../../pipeline_max/builtin/node_impl.h"
#include "../../pipeline_max/builtin/scene_impl.h"
#include "../../pipeline_max_export_shape/material_build.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMTL;

namespace NLMTLDOC {

const uint32 CMaxMaterialWriter::NoMaterial;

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
	CStdMat2::TValue Value;
};
const SMirror s_Mirrors[] = {
	{ P_bTwoSided, CStdMat2::TwoSided },
	{ P_pOpacity, CStdMat2::Opacity },
	{ P_cAmbient, CStdMat2::Ambient },
	{ P_cDiffuse, CStdMat2::Diffuse },
	{ P_cSpecular, CStdMat2::Specular },
	{ P_pSpecularLevel, CStdMat2::SpecularLevel },
	{ P_pGlossiness, CStdMat2::Glossiness },
	{ P_cSelfIllumColor, CStdMat2::SelfIllumColor },
	{ P_pSelfIllumAmount, CStdMat2::SelfIllumAmount },
	{ P_bUseSelfIllumColor, CStdMat2::UseSelfIllumColor },
};

/// The objects of a texmap a slot can hold: a bitmap texmap, or a NeL Multi Bitmap and the bitmap it
/// extends
struct STexmapParts
{
	CSceneClass *Texmap;
	CNelMultiBitmap *Multi;
	CBitmapTex *Bitmap;
	explicit STexmapParts(CSceneClass *texmap)
	    : Texmap(texmap)
	    , Multi(dynamic_cast<CNelMultiBitmap *>(texmap))
	    , Bitmap(Multi ? Multi->bitmap() : dynamic_cast<CBitmapTex *>(texmap))
	{
	}
	bool known() const { return Multi || dynamic_cast<CBitmapTex *>(Texmap); }
	CStdUVGen *placement() const { return Bitmap ? Bitmap->placement() : nullptr; }
	/// Every object an edit in place writes, with the one owner it may have
	void editedObjects(std::vector<std::pair<CSceneClass *, CSceneClass *>> &out) const
	{
		if (Multi) Multi->editedObjects(out);
		else if (Bitmap) Bitmap->editedObjects(out);
	}
};

/// The value at tick 0 of a float controller can be set (Linear or Bezier Float); why otherwise
bool canSetFloatAt0(CSceneClass *controller, std::string &why)
{
	if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller)) return lin->canSetValueAt0(why);
	if (CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(controller)) return bez->canSetValueAt0(why);
	why = "not a Linear or Bezier Float controller";
	return false;
}

bool setFloatAt0(CSceneClass *controller, float value, std::string &err)
{
	if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(controller)) return lin->setValueAt0(value, err);
	if (CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(controller)) return bez->setValueAt0(value, err);
	err = "not a Linear or Bezier Float controller";
	return false;
}

/// The stored definition of the NeL Multi Bitmap script of a file, or why there is none
struct SMultiDefinition
{
	bool Have;
	const SScriptClassDef *Def;
	const std::string *Error;
};

/// The fields of a texmap that differ between before and after, written into its objects (parts; copies:
/// the bitmaps of the Standard material under a NeL Material that take the file and the crop with it). No use
/// by another object is checked here. notes may be NULL.
bool writeTexmapContent(const STexmapParts &parts, const std::vector<CBitmapTex *> &copies, const std::string &label, const SMultiDefinition &multiDef,
    const CTextureSlot &before, const CTextureSlot &after, bool apply, std::vector<std::string> &problems, std::vector<std::string> *notes);

/// The maps of the Standard delegate the script mirrors from the texture slots, each with the slot's
/// enable (nel_material.ms, the rollout update and the texture handlers)
struct SMapMirror
{
	uint Slot;
	uint Map;
	TParamId Enable;
};
const SMapMirror s_MapMirrors[] = {
	{ 0, CStdMat2::MapDiffuse, P_bEnableSlot_1 },
	{ 0, CStdMat2::MapAmbient, P_bEnableSlot_1 },
	{ 1, CStdMat2::MapSpecular, (TParamId)(P_bEnableSlot_1 + 1) },
};

std::string displayName(const CSceneClass *sc)
{
	if (!sc) return "missing";
	return ucstring(sc->classDesc()->displayName()).toUtf8();
}

/// The map slots of a Standard material whose enable the export's Standard path reads, in the order of
/// standardEnable: the Diffuse map (the texture), the Specular map (its presence selects the Specular
/// shader), the Opacity map (its presence beside a Diffuse map that is a bitmap switches alpha test on)
struct SStandardEnable
{
	uint Map;
	const char *Name;
};
const SStandardEnable s_StandardEnables[] = {
	{ CStdMat2::MapDiffuse, "Diffuse" },
	{ CStdMat2::MapSpecular, "Specular" },
	{ CStdMat2::MapOpacity, "Opacity" },
};
const uint s_StandardEnableCount = sizeof(s_StandardEnables) / sizeof(s_StandardEnables[0]);

/// Where the parameters of a Standard material hold the enable of each of those slots, and whether the slot
/// holds a map
bool standardEnable(const CMaterialParams &params, uint i)
{
	return i < 2 ? params.Slots[i].Enabled : params.OpacityMap.Enabled;
}

bool standardMapPresent(const CMaterialParams &params, uint i)
{
	return i < 2 ? params.Slots[i].Kind != TexMapNone : params.OpacityMap.Present;
}

/// The enables of before that differ in after, written into the Standard material. The Ambient map, which the
/// export does not read, is not written (no Standard material of the graphics repository that is not under a NeL
/// Material has one). label goes before each problem.
bool writeStandardEnables(CStdMat2 *material, const CMaterialParams &before, const CMaterialParams &after, bool apply, const std::string &label,
    std::vector<std::string> &problems)
{
	const size_t problemsBefore = problems.size();
	for (uint i = 0; i < s_StandardEnableCount; ++i)
	{
		const bool value = standardEnable(after, i);
		if (standardEnable(before, i) == value) continue;
		const std::string what = label + "the enable of the " + s_StandardEnables[i].Name + " map";
		std::string reason;
		if (!material->canSetMapEnabled(s_StandardEnables[i].Map, reason)) problems.push_back(what + " cannot be written: " + reason);
		else if (apply && !material->setMapEnabled(s_StandardEnables[i].Map, value, reason)) problems.push_back(what + " cannot be written: " + reason);
	}
	return problems.size() == problemsBefore;
}

/// Whether an edit of the Diffuse map's texmap leaves the other maps of the material that the document holds as it
/// holds them: a Specular map that shows the same texmap would show any edit of it (the document holds the Specular
/// map as it was), an Opacity map that shows it a new name (the page shows its name). Another map slot that shows it
/// shows the edit too, which nothing reads. anyField: an edit of a field; name: of the name. reason says which map.
bool diffuseEditAlone(const CStdMat2 *material, bool anyField, bool name, std::string &reason)
{
	bool on = false;
	CSceneClass *diffuse = nullptr, *other = nullptr;
	if (!CStdMat2::mapOf(material, CStdMat2::MapDiffuse, on, diffuse) || !diffuse) return true;
	if (anyField && CStdMat2::mapOf(material, CStdMat2::MapSpecular, on, other) && other == diffuse)
	{
		reason = "the Specular map shows the same map as the Diffuse map, so an edit of the Diffuse map would change the Specular map too, which "
		         "the editor does not change: give the Specular map a map of its own in 3ds Max";
		return false;
	}
	if (name && CStdMat2::mapOf(material, CStdMat2::MapOpacity, on, other) && other == diffuse)
	{
		reason = "the Opacity map shows the same map as the Diffuse map, so a new name would rename the Opacity map too, whose name this page shows: "
		         "rename it in 3ds Max, or give the Opacity map a map of its own";
		return false;
	}
	return true;
}

bool sameTexmap(const CTextureSlot &a, const CTextureSlot &b);

/// What of the maps of a Standard material differs between two parameter sets, by the name of each: of the Opacity
/// map, whose name and class the editor does not write, only whether there is one
void standardMapDifferences(const CMaterialParams &a, const CMaterialParams &b, std::vector<std::string> &differences)
{
	if (!sameTexmap(a.Slots[0], b.Slots[0])) differences.push_back("Diffuse map");
	if (!sameTexmap(a.Slots[1], b.Slots[1])) differences.push_back("Specular map");
	if (a.OpacityMap.Present != b.OpacityMap.Present) differences.push_back("Opacity map");
	for (uint i = 0; i < s_StandardEnableCount; ++i)
		if (standardEnable(a, i) != standardEnable(b, i)) differences.push_back(std::string("enable of the ") + s_StandardEnables[i].Name + " map");
}

/// "a Bezier Float controller", "an On/Off controller"
std::string controllerPhrase(const CSceneClass *controller)
{
	const std::string name = displayName(controller);
	const bool vowel = !name.empty() && std::strchr("AEIOUaeiou", name[0]) != nullptr;
	return (vowel ? "an " : "a ") + name + " controller";
}

/// A parameter as the window names it, in quotes
std::string quotedLabel(TParamId id)
{
	return "'" + paramLabel(CParamKey(id)) + "'";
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

TTexMapKind kindOf(const STexmapParts &parts)
{
	if (!parts.Texmap) return TexMapNone;
	if (parts.Multi) return TexMapMultiBitmap;
	if (parts.known()) return TexMapBitmap;
	// (a cube where the reading makes one of it: MATBUILD::extractTexMapObject)
	if (const CReflectRefract *cube = dynamic_cast<const CReflectRefract *>(parts.Texmap))
	{
		std::vector<std::string> names;
		std::string why;
		return cube->bitmapNames(names, why) ? TexMapCube : TexMapUnsupported;
	}
	return TexMapUnsupported;
}

const char *kindName(TTexMapKind kind)
{
	switch (kind)
	{
	case TexMapNone: return "no texmap";
	case TexMapBitmap: return "a bitmap";
	case TexMapMultiBitmap: return "a NeL Multi Bitmap";
	case TexMapCube: return "a cube map";
	default: return "a texmap the export does not support";
	}
}

/// The release of the modelling program that writes a Scene version, by the version table of the .max library;
/// empty for a version the table does not name
const char *savedBy(uint16 version)
{
	switch (version)
	{
	case Version3: return "3ds Max 3";
	case Version4: return "3ds Max 4";
	case Version5: return "3ds Max 5";
	case Version6: return "3ds Max 6";
	case Version7: return "3ds Max 7";
	case Version8: return "3ds Max 8";
	case Version9: return "3ds Max 9";
	case Version2008: return "3ds Max 2008";
	case Version2010: return "3ds Max 2010";
	default: return "";
	}
}

/// The releases whose stored layouts the library edits (CSceneClass::layoutVersionKnown), as "A or B"
std::string editedReleases()
{
	static const uint16 s_Versions[] = { Version3, Version4, Version5, Version6, Version7, Version8, Version9, Version2008, Version2010 };
	std::vector<std::string> known;
	for (uint16 version : s_Versions)
	{
		std::string reason;
		if (CSceneClass::layoutVersionKnown(version, reason))
			known.push_back(savedBy(version));
	}
	std::string text;
	for (size_t i = 0; i < known.size(); ++i)
	{
		if (i > 0)
			text += i + 1 == known.size() ? " or " : ", ";
		text += known[i];
	}
	return text;
}

/// The refusal of a file version for an artist, the library's own sentence after it
std::string versionRefusal(uint16 version, const std::string &libraryReason)
{
	const std::string by = savedBy(version);
	const std::string saved = by.empty() ? NLMISC::toString("This file was last saved by a version of 3ds Max the editor does not know (Scene version 0x%04x)", (uint32)version)
	                                     : NLMISC::toString("This file was last saved by %s (Scene version 0x%04x)", by.c_str(), (uint32)version);
	const std::string releases = editedReleases();
	return saved + ", and this version of the editor edits the materials of files last saved by " + releases + " only. To edit them here, open the file in "
	    + releases + " and save it there (" + libraryReason + ").";
}

} // namespace

// ---------------------------------------------------------------------------------------------

CMaxMaterialWriter::CMaxMaterialWriter(CMaxDocument &document)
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
	// The stored layouts the writer edits differ between file versions: a file of another version
	// saves as it was loaded, its materials are not edited (the library's rule, its reason after the
	// artist's)
	std::string versionReason;
	if (!CSceneClass::layoutVersionKnown(document.sceneVersion(), versionReason))
		m_EditReason = versionRefusal(document.sceneVersion(), versionReason);
	if (!document.config())
	{
		m_NelDefError = document.configError().empty() ? std::string("the file stores no definition of the NeL Material script") : document.configError();
		m_MultiDefError = m_NelDefError;
	}
	else
	{
		m_HaveNelDef = CNelMaterial::definition(*document.config(), m_NelDef, m_NelDefError);
		m_HaveMultiDef = CNelMultiBitmap::definition(*document.config(), m_MultiDef, m_MultiDefError);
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

CNelMaterial *CMaxMaterialWriter::nelMaterial(uint32 index) const
{
	return dynamic_cast<CNelMaterial *>(object(index));
}

bool CMaxMaterialWriter::ownedOnly(const std::vector<std::pair<CSceneClass *, CSceneClass *>> &objectAndOwner, std::string &why) const
{
	const std::string other = m_Uses.otherOwnerOf(objectAndOwner);
	if (other.empty()) return true;
	why = "a part of it is also used by " + other;
	return false;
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
	if (!m_EditReason.empty())
	{
		reason = m_EditReason;
		return false;
	}
	CNelMaterial *mtl = nelMaterial(index);
	if (!mtl)
	{
		reason = "the material is not a NeL Material";
		return false;
	}
	if (!m_HaveNelDef)
	{
		reason = m_NelDefError;
		return false;
	}
	if (!mtl->hasScriptVersion())
	{
		reason = "the material stores no script version";
		return false;
	}
	const uint32 version = mtl->scriptVersion();
	if (!hasParamTable(version))
	{
		reason = "the editor does not edit materials of version " + NLMISC::toString(version) + " of the NeL Material script";
		return false;
	}
	if (!mtl->checkBlocks(m_NelDef, reason)) return false;
	// The exporter reads the catalogue's blocks by position and their parameters by the ids of the
	// script version: the stored definition must give the same ones
	if (!mtl->checkPositionalBlocks(m_NelDef, (uint)NumBlocks, reason)) return false;
	std::vector<CScriptedPlugin::SExpectedParam> expected;
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const sint pid = scriptParamId(rows[i].Id, version);
		if (pid < 0) continue;
		CScriptedPlugin::SExpectedParam e;
		e.Name = rows[i].Name;
		e.Block = (uint)rows[i].Block;
		e.Id = (uint16)pid;
		expected.push_back(e);
	}
	if (!CScriptedPlugin::checkDefinitionIds(m_NelDef, expected, reason)) return false;
	// A material whose controller has no value the tools read at the time the scene is read at is not read
	// (fileParams), and takes no edit. In a scene read at tick 0 every controller is read
	sint32 ticks = 0;
	std::string noTime;
	if (mtl->readTime(ticks, noTime) && ticks == 0) return true;
	CMaterialParams params;
	return fileParams(index, params, reason);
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
	CSceneClass *sc = nelMaterial(index);
	std::vector<std::string> messages;
	try
	{
		if (!sc || !MATBUILD::extractNelMaterial(sc, params, messages))
		{
			err = messages.empty() ? std::string("not a NeL Material") : messages.back();
			return false;
		}
	}
	catch (const EValueAtTime &e)
	{
		err = std::string("the material is not read at the time the file was saved at: ") + e.what();
		return false;
	}
	m_ParamsCache[index] = params;
	return true;
}

void CMaxMaterialWriter::beginPass()
{
	m_EditedTexmaps.clear();
	m_PointedTexmaps.clear();
	m_SlotTargets.clear();
	m_SlotBefore.clear();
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
	if (nelMaterial(index))
	{
		if (!materialCheck(index, reason)) return false;
	}
	else if (standardMaterial(index))
	{
		if (!standardWritable(index, reason)) return false;
	}
	else if (!dynamic_cast<CMultiMtl *>(sc))
	{
		reason = "only NeL Materials, Standard materials and Multi/Sub-Objects are renamed here";
		return false;
	}
	else if (!fileWritable(reason))
	{
		return false;
	}
	else if (!m_EditReason.empty())
	{
		reason = m_EditReason;
		return false;
	}
	if (!mb || !mb->hasName())
	{
		reason = "the material stores no name, and the editor does not add one to a .max file: name it in 3ds Max";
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
// A Standard material edited in place

bool CMaxMaterialWriter::isStandardValue(TParamId id)
{
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
		if (s_Mirrors[i].Param == id) return true;
	return false;
}

bool CMaxMaterialWriter::isStandardMapKey(const CParamKey &key)
{
	if (key.isStandardField()) return key.Standard == StandardOpacityMapEnabled;
	if (key.isTexField()) return key.Param == textureParam(0);
	return key.Param == enableSlotParam(0) || key.Param == enableSlotParam(1);
}

bool CMaxMaterialWriter::standardValueRange(TParamId id, float &minimum, float &maximum)
{
	switch (id)
	{
	case P_pSpecularLevel:
		minimum = 0.f;
		maximum = 9.99f;
		return true;
	case P_pGlossiness:
	case P_pOpacity:
	case P_pSelfIllumAmount:
		minimum = 0.f;
		maximum = 1.f;
		return true;
	default:
		return false;
	}
}

void CMaxMaterialWriter::standardExportDefaults(CMaterialParams &params)
{
	// what the Standard path of the exporters starts each value from before it reads the stored constant
	params.bTwoSided = false;
	params.cAmbient = CColorF(0.f, 0.f, 0.f);
	params.cDiffuse = CColorF(0.5f, 0.5f, 0.5f);
	params.pOpacity = 0.f;
	params.cSpecular = CColorF(0.f, 0.f, 0.f);
	params.pSpecularLevel = 0.f;
	params.pGlossiness = 0.f;
	params.cSelfIllumColor = CColorF(0.f, 0.f, 0.f);
	params.pSelfIllumAmount = 0.f;
	params.bUseSelfIllumColor = false;
}

CStdMat2 *CMaxMaterialWriter::standardMaterial(uint32 index) const
{
	return dynamic_cast<CStdMat2 *>(object(index));
}

bool CMaxMaterialWriter::standardWritable(uint32 index, std::string &reason) const
{
	CStdMat2 *material = standardMaterial(index);
	if (!material)
	{
		reason = "the material is not of the Standard class";
		return false;
	}
	if (!fileWritable(reason)) return false;
	if (!m_EditReason.empty())
	{
		reason = m_EditReason;
		return false;
	}
	// the Standard material under a NeL Material follows the values of that material
	const std::vector<SReferrer> &uses = m_Uses.referrers(material);
	for (size_t i = 0; i < uses.size(); ++i)
	{
		const CNelMaterial *nel = dynamic_cast<const CNelMaterial *>(uses[i].Owner);
		if (nel && nel->delegate() == material)
		{
			reason = "it is the Standard material under the NeL Material '" + nel->name() + "', which sets its values";
			return false;
		}
	}
	// its blocks, its Texmaps object and its shader are its own
	std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
	material->writtenObjects(parts);
	std::string shared;
	if (!ownedOnly(parts, shared))
	{
		reason = shared;
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::standardValueWritable(uint32 index, TParamId id, std::string &reason) const
{
	if (!standardWritable(index, reason)) return false;
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
		if (s_Mirrors[i].Param == id) return standardMaterial(index)->canSetValue(s_Mirrors[i].Value, reason);
	reason = "the export reads no such value of a Standard material";
	return false;
}

bool CMaxMaterialWriter::standardMapWritable(uint32 index, const CParamKey &key, std::string &reason) const
{
	if (!standardWritable(index, reason)) return false;
	if (!isStandardMapKey(key))
	{
		reason = "the export reads no such map of a Standard material";
		return false;
	}
	const CStdMat2 *material = standardMaterial(index);
	if (key.isTexField())
	{
		switch (key.Field)
		{
		case TexFieldKind:
			reason = "the editor does not put a map into a slot of a Standard material of a .max file, take it out or replace it: change it in 3ds Max";
			return false;
		case TexFieldClassName:
			reason = "the texmap class is read from the file only";
			return false;
		default:
			if (key.Field >= TexFieldCubeFile1 && key.Field < TexFieldCubeFile1 + (int)NumCubeFaces)
			{
				reason = "cube maps are not written into .max files";
				return false;
			}
			if (!diffuseEditAlone(material, true, key.Field == TexFieldName, reason)) return false;
			return fieldWritable(index, 0, key.Field, reason);
		}
	}
	const uint which = key.isStandardField() ? 2 : (key.Param == enableSlotParam(0) ? 0 : 1);
	bool enabled = false;
	CSceneClass *texmap = nullptr;
	if (!CStdMat2::mapOf(material, s_StandardEnables[which].Map, enabled, texmap) || !texmap)
	{
		reason = std::string("the ") + s_StandardEnables[which].Name + " map slot holds no map, so there is nothing to switch on or off";
		return false;
	}
	return material->canSetMapEnabled(s_StandardEnables[which].Map, reason);
}

namespace {

/// A value of a Standard material as stored, in the type of the parameter of the same meaning; false when it is
/// not stored as a constant
bool storedStandardValue(const CStdMat2 *material, const SMirror &m, const CParamValue &like, CParamValue &value)
{
	const CParamBlock2::SParam *p = CStdMat2::valueParamOf(material, m.Value);
	if (!p || !p->HasConstant) return false;
	switch (like.type())
	{
	case CParamValue::TypeBool:
		value = CParamValue::fromBool(p->I != 0);
		return true;
	case CParamValue::TypeFloat:
		value = CParamValue::fromFloat(p->F[0]);
		return true;
	case CParamValue::TypeColor:
		value = CParamValue::fromColor(CColorF(p->F[0], p->F[1], p->F[2]));
		return true;
	default:
		return false;
	}
}

} // namespace

bool CMaxMaterialWriter::standardValues(uint32 index, CMaterialParams &params, std::string &err) const
{
	const CStdMat2 *material = standardMaterial(index);
	if (!material)
	{
		err = "the material is not of the Standard class";
		return false;
	}
	readStandardValues(material, params);
	readStandardMaps(material, params);
	return true;
}

void CMaxMaterialWriter::readStandardMaps(const CStdMat2 *material, CMaterialParams &params, std::vector<std::string> *messages)
{
	for (uint i = 0; i < s_StandardEnableCount; ++i)
	{
		bool enabled = false;
		CSceneClass *texmap = nullptr;
		if (!CStdMat2::mapOf(material, s_StandardEnables[i].Map, enabled, texmap))
		{
			enabled = false;
			texmap = nullptr;
		}
		if (i < 2)
		{
			CTextureSlot &slot = params.Slots[i];
			// (what the reading says of the texmap is in the words of a texture slot of a NeL Material: a bitmap without
			// a crop Apply switch, the one thing it says, is said below in those of the Diffuse map)
			std::vector<std::string> said;
			MATBUILD::extractTexMapObject(texmap, slot, said);
			slot.Enabled = enabled;
			slot.TexGen = false;
			// (the name the file has for the class: the page of a Standard material says what the slot holds)
			if (slot.Kind == TexMapUnsupported) slot.ClassName = displayName(texmap);
			const STexmapParts parts(texmap);
			bool cropApply = false;
			if (messages && i == 0 && parts.known() && !(parts.Bitmap && parts.Bitmap->cropApply(cropApply)))
				messages->push_back("its Bitmap stores no crop Apply switch, so the export does not apply its crop");
			continue;
		}
		params.OpacityMap = CStandardMap();
		params.OpacityMap.Present = texmap != nullptr;
		params.OpacityMap.Enabled = enabled;
		if (texmap)
		{
			params.OpacityMap.ClassName = displayName(texmap);
			params.OpacityMap.Name = MATBUILD::materialName(texmap);
		}
	}
}

void CMaxMaterialWriter::readStandardValues(const CStdMat2 *material, CMaterialParams &params)
{
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		CParamValue value;
		if (storedStandardValue(material, s_Mirrors[i], getParam(params, s_Mirrors[i].Param), value)) setParam(params, s_Mirrors[i].Param, value);
	}
}

std::vector<std::string> CMaxMaterialWriter::standardDifferences(const CMaterialParams &a, const CMaterialParams &b)
{
	std::vector<std::string> differences;
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
		if (!sameValue(getParam(a, s_Mirrors[i].Param), getParam(b, s_Mirrors[i].Param))) differences.push_back(CStdMat2::valueName(s_Mirrors[i].Value));
	standardMapDifferences(a, b, differences);
	return differences;
}

bool CMaxMaterialWriter::setStandardValues(CStdMat2 *material, const CMaterialParams &values, std::string &err)
{
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		const SMirror &m = s_Mirrors[i];
		const CParamValue v = getParam(values, m.Param);
		CParamValue stored;
		// a value that is not stored as a constant is none of the document's either (standardValues leaves it)
		if (!storedStandardValue(material, m, v, stored) || sameValue(stored, v)) continue;
		std::string why;
		bool ok = material->canSetValue(m.Value, why);
		if (ok)
		{
			const float c[3] = { v.asColor().R, v.asColor().G, v.asColor().B };
			switch (v.type())
			{
			case CParamValue::TypeBool: ok = material->setBool(m.Value, v.asBool(), why); break;
			case CParamValue::TypeFloat: ok = material->setFloat(m.Value, v.asFloat(), why); break;
			case CParamValue::TypeColor: ok = material->setColor(m.Value, c, why); break;
			default:
				why = "a value of another kind";
				ok = false;
				break;
			}
		}
		if (!ok)
		{
			err = std::string("the ") + CStdMat2::valueName(m.Value) + " of the Standard material cannot be written: " + why;
			return false;
		}
	}
	return true;
}

bool CMaxMaterialWriter::setStandardMaps(CStdMat2 *material, const CMaterialParams &values, std::string &err) const
{
	CMaterialParams before = values;
	readStandardMaps(material, before);
	std::vector<std::string> problems;
	if (!sameTexmap(before.Slots[0], values.Slots[0]))
	{
		bool enabled = false;
		CSceneClass *texmap = nullptr;
		if (before.Slots[0].Kind != values.Slots[0].Kind || !CStdMat2::mapOf(material, CStdMat2::MapDiffuse, enabled, texmap) || !texmap)
		{
			problems.push_back("the Diffuse map: a map is not put into the slot, taken out of it or replaced");
		}
		else
		{
			const SMultiDefinition multiDef = { m_HaveMultiDef, &m_MultiDef, &m_MultiDefError };
			writeTexmapContent(STexmapParts(texmap), std::vector<CBitmapTex *>(), "the Diffuse map", multiDef, before.Slots[0], values.Slots[0], true, problems,
			    nullptr);
		}
	}
	if (!sameTexmap(before.Slots[1], values.Slots[1])) problems.push_back("the Specular map: the map itself is not written");
	if (before.OpacityMap.Present != values.OpacityMap.Present) problems.push_back("the Opacity map: the map itself is not written");
	if (problems.empty()) writeStandardEnables(material, before, values, true, std::string(), problems);
	if (problems.empty()) return true;
	err = problems[0];
	return false;
}

bool CMaxMaterialWriter::writeStandardMaps(uint32 index, const CMaterialParams &before, const CMaterialParams &after, bool apply,
    std::vector<std::string> &problems, std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index);
	const size_t problemsBefore = problems.size();
	CStdMat2 *material = standardMaterial(index);
	std::string reason;
	if (!sameTexmap(before.Slots[0], after.Slots[0]))
	{
		if (before.Slots[0].Kind != after.Slots[0].Kind)
			problems.push_back(label + ", Diffuse map: the editor does not put a map into a slot of a Standard material of a .max file, take it out or replace it: "
			                           "change it in 3ds Max");
		else if (!diffuseEditAlone(material, true, before.Slots[0].Name != after.Slots[0].Name, reason))
			problems.push_back(label + ", Diffuse map: " + reason);
		else
			writeSlotInPlace(index, 0, before.Slots[0], after.Slots[0], apply, problems, true, &notes);
	}
	// the export reads of these two only that there is a map, enabled
	if (!sameTexmap(before.Slots[1], after.Slots[1])) problems.push_back(label + ", Specular map: the map itself is not written, only its enable");
	if (before.OpacityMap.Present != after.OpacityMap.Present) problems.push_back(label + ", Opacity map: the map itself is not written, only its enable");
	for (uint i = 0; i < s_StandardEnableCount; ++i)
		if (standardEnable(before, i) != standardEnable(after, i) && !standardMapPresent(after, i))
			problems.push_back(label + ": the " + s_StandardEnables[i].Name + " map slot holds no map, so there is nothing to switch on or off");
	if (problems.size() != problemsBefore) return false;
	return writeStandardEnables(material, before, after, apply, label + ": ", problems);
}

bool CMaxMaterialWriter::writeStandard(uint32 index, const CMaterialParams &after, bool apply, std::vector<std::string> &problems,
    std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index);
	std::string reason;
	if (!standardWritable(index, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	CStdMat2 *material = standardMaterial(index);
	const size_t problemsBefore = problems.size();
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		const SMirror &m = s_Mirrors[i];
		const CParamValue v = getParam(after, m.Param);
		CParamValue stored;
		if (!storedStandardValue(material, m, v, stored))
			continue;
		if (sameValue(stored, v)) continue;
		if (!material->canSetValue(m.Value, reason)) problems.push_back(label + ": the " + CStdMat2::valueName(m.Value) + " cannot be written: " + reason);
	}
	// the maps, against the file as it is
	CMaterialParams fileMaps = after;
	readStandardMaps(material, fileMaps);
	writeStandardMaps(index, fileMaps, after, false, problems, notes);
	if (problems.size() != problemsBefore) return false;
	if (!apply) return true;
	if (!setStandardValues(material, after, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (!writeStandardMaps(index, fileMaps, after, true, problems, notes)) return false;
	forgetReads();
	// read back
	CMaterialParams back = after;
	standardValues(index, back, reason);
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		CParamValue stored;
		if (!storedStandardValue(material, s_Mirrors[i], getParam(after, s_Mirrors[i].Param), stored)) continue;
		if (!sameValue(getParam(back, s_Mirrors[i].Param), getParam(after, s_Mirrors[i].Param)))
			problems.push_back(label + ": the " + CStdMat2::valueName(s_Mirrors[i].Value) + " does not read back as it was written");
	}
	std::vector<std::string> mapsBack;
	standardMapDifferences(back, after, mapsBack);
	for (size_t i = 0; i < mapsBack.size(); ++i)
		problems.push_back(label + ": the " + mapsBack[i] + " does not read back as it was written");
	return problems.size() == problemsBefore;
}

// ---------------------------------------------------------------------------------------------
// The material of a node

bool CMaxMaterialWriter::nodeMaterialWritable(uint32 node, uint32 material, std::string &reason) const
{
	if (!fileWritable(reason)) return false;
	if (!m_EditReason.empty())
	{
		reason = m_EditReason;
		return false;
	}
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(object(node));
	if (!n)
	{
		reason = "storage index " + NLMISC::toString(node) + " is not a node";
		return false;
	}
	CReferenceMaker *mtl = nullptr;
	if (material != NoMaterial)
	{
		mtl = dynamic_cast<CReferenceMaker *>(object(material));
		if (!mtl)
		{
			reason = "storage index " + NLMISC::toString(material) + " is not an object of the scene";
			return false;
		}
	}
	return n->canSetMaterial(mtl, reason);
}

bool CMaxMaterialWriter::writeNodeMaterial(uint32 node, uint32 material, bool apply, std::vector<std::string> &problems)
{
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(object(node));
	const std::string label = "node " + quoted(n ? ucstring(n->userName()).toUtf8() : NLMISC::toString("#%u", node));
	std::string reason;
	if (!nodeMaterialWritable(node, material, reason))
	{
		problems.push_back(label + ": its material cannot be written: " + reason);
		return false;
	}
	if (!apply) return true;
	CReferenceMaker *mtl = material != NoMaterial ? dynamic_cast<CReferenceMaker *>(object(material)) : nullptr;
	if (!n->setMaterial(mtl, reason))
	{
		problems.push_back(label + ": its material cannot be written: " + reason);
		return false;
	}
	if (n->material() != mtl)
	{
		problems.push_back(label + ": its material does not read back as written");
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::libraryHolds(uint32 material) const
{
	CSceneClass *mtl = object(material);
	PIPELINE::MAX::BUILTIN::CSceneImpl *scene = m_Container ? m_Container->scene() : nullptr;
	CReferenceMaker *library = scene && scene->nbReferences() > 1 ? scene->getReference(1) : nullptr;
	if (!mtl || !library) return false;
	for (uint r = 0; r < library->nbReferences(); ++r)
		if (library->getReference(r) == mtl) return true;
	return false;
}

std::string CMaxMaterialWriter::materialName(uint32 material) const
{
	CSceneClass *mtl = object(material);
	return mtl ? MATBUILD::materialName(mtl) : NLMISC::toString("#%u", material);
}

// ---------------------------------------------------------------------------------------------
// Scalar parameters

CMaxMaterialWriter::SScalar CMaxMaterialWriter::scalar(uint32 index, TParamId id) const
{
	SScalar s;
	const CParamInfo &info = paramInfo(id);
	CNelMaterial *mtl = nelMaterial(index);
	const uint32 version = mtl ? mtl->scriptVersion() : 0;
	if (!mtl)
	{
		s.Reason = "the material is not a NeL Material";
		return s;
	}
	if (scriptParamId(id, version) < 0)
	{
		s.Reason = quotedLabel(id) + " came with version " + NLMISC::toString(info.Since) + " of the NeL Material script; this material is of the older version " + NLMISC::toString(version) + " and has no such parameter";
		return s;
	}
	std::string err;
	if (!mtl->findParam(m_NelDef, info.Name, s.Block, s.Id, err))
	{
		s.Reason = err;
		return s;
	}
	const CParamBlock2::SParam *p = s.Block->findParam(s.Id);
	if (!p)
	{
		s.Reason = quotedLabel(id) + " is not stored in the material, and the editor does not add values to a .max file";
		return s;
	}
	if (p->IsTab)
	{
		s.Reason = quotedLabel(id) + " is stored as a list";
		return s;
	}
	if (p->HasConstant)
	{
		if (!storedTypeFits(info.Type, p->baseType()))
		{
			s.Reason = quotedLabel(id) + " is stored with type " + NLMISC::toString("0x%x", (uint32)p->Type) + ", which does not take a " + paramTypeName(info.Type);
			return s;
		}
		s.Kind = SScalar::Constant;
		return s;
	}
	s.Controller = p->RefBacked ? dynamic_cast<CSceneClass *>(s.Block->refValue(*p)) : nullptr;
	if (!s.Controller)
	{
		s.Reason = quotedLabel(id) + " is not stored as a constant and has no controller";
		return s;
	}
	// The controller must drive this parameter only (not another parameter of the same block either)
	std::vector<CReferrerIndex::TAllowedUse> allowed(1, CReferrerIndex::TAllowedUse(s.Block, (sint32)p->RefSlot));
	if (const SReferrer *other = m_Uses.otherUse(s.Controller, allowed))
	{
		s.Reason = quotedLabel(id) + " is driven by " + controllerPhrase(s.Controller) + " that "
		    + (other->Owner == s.Block ? std::string("another parameter of the material") : m_Uses.describe(*other)) + " uses too";
		return s;
	}
	CParamValue v;
	const COnOffController *onOff = dynamic_cast<const COnOffController *>(s.Controller);
	if (onOff && !onOff->valid())
	{
		s.Reason = quotedLabel(id) + " is driven by an On/Off controller that is not read: " + onOff->layoutError();
		return s;
	}
	if ((info.Flags & FlagDerived) == 0 && MATBUILD::nelControllerValueAtFileTime(id, s.Controller, v))
	{
		s.Kind = info.Type == ParamBool ? SScalar::OnOff : SScalar::FloatController;
		return s;
	}
	if (info.Flags & FlagDerived)
	{
		// Written with the shader type: an On/Off controller there is set from it
		if (onOff)
		{
			s.Kind = SScalar::OnOff;
			return s;
		}
		s.Reason = quotedLabel(id) + " follows the shader type, but " + controllerPhrase(s.Controller) + " drives it, which cannot be set from the shader type";
		return s;
	}
	s.Reason = quotedLabel(id) + " is driven by " + controllerPhrase(s.Controller) + ", which the export does not read (it uses " + info.ExportFallback.toString() + "): an edit would not change the export";
	return s;
}

std::string CMaxMaterialWriter::controllerNote(uint32 index, TParamId id, const SScalar &s, bool derived) const
{
	const std::string label = materialLabel(index) + ": " + quotedLabel(id);
	if (s.Kind == SScalar::OnOff)
	{
		const COnOffController *onOff = dynamic_cast<const COnOffController *>(s.Controller);
		if (!onOff || onOff->keyCount() == 0) return std::string();
		sint32 ticks = 0;
		std::string why;
		const std::string time = onOff->readTime(ticks, why) ? onOff->timeText(ticks) : std::string("the time of the file");
		return label + " is driven by an On/Off controller with " + NLMISC::toString(onOff->keyCount())
		    + " toggle(s): its state before the first toggle was inverted to give the new value at " + time + ", so its state after each toggle is inverted too"
		    + (derived ? " (the flag follows the shader type; the export reads it at " + time + " only)" : std::string());
	}
	if (s.Kind == SScalar::FloatController)
	{
		const CControlKeyFramerBase *kf = dynamic_cast<const CControlKeyFramerBase *>(s.Controller);
		if (!kf || kf->keyCount() == 0) return std::string();
		return label + " is driven by " + controllerPhrase(s.Controller) + " with " + NLMISC::toString(kf->keyCount())
		    + " key(s): the key that holds the value at frame 0 took the new value, which changes the animation around that key";
	}
	return std::string();
}

bool CMaxMaterialWriter::writeScalar(uint32 index, TParamId id, const CParamValue &value, bool apply, std::string &problem, std::vector<std::string> &notes)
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
			problem = quotedLabel(id) + ": the stored constant does not take " + value.toString();
			return false;
		}
		return true;
	}
	if (s.Kind == SScalar::OnOff)
	{
		const std::string note = controllerNote(index, id, s, false);
		if (apply && !dynamic_cast<COnOffController *>(s.Controller)->setStateAtFileTime(value.asBool(), err))
		{
			problem = quotedLabel(id) + ": " + err;
			return false;
		}
		if (!note.empty()) notes.push_back(note);
		return true;
	}
	// A Linear or Bezier Float controller
	if (!canSetFloatAt0(s.Controller, err))
	{
		problem = quotedLabel(id) + ": " + err;
		return false;
	}
	const std::string note = controllerNote(index, id, s, false);
	const float f = info.Type == ParamInt ? (float)value.asInt() : value.asFloat();
	if (apply && !setFloatAt0(s.Controller, f, err))
	{
		problem = quotedLabel(id) + ": " + err;
		return false;
	}
	if (!note.empty()) notes.push_back(note);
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
	if (s.Kind == SScalar::FloatController && !canSetFloatAt0(s.Controller, reason))
	{
		reason = quotedLabel(id) + ": " + reason;
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::writeDerivedFlags(uint32 index, const CMaterialParams &after, bool apply, std::vector<std::string> &problems, std::vector<std::string> &notes)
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
				problems.push_back(label + ": " + quotedLabel(id) + " is " + getParam(after, id).toString() + ", which does not follow the shader type " + NLMISC::toString(after.iShaderType));
				ok = false;
			}
			else if (apply && !s.Block->setBool(s.Id, target))
			{
				problems.push_back(label + ": " + quotedLabel(id) + " cannot be written as a constant");
				ok = false;
			}
		}
		else
		{
			// An On/Off controller: its state at the time the scene is read at follows the shader type (the
			// parameters keep what the exporter reads for the flag). A controller whose state there is
			// already the target is not touched.
			COnOffController *onOff = dynamic_cast<COnOffController *>(s.Controller);
			sint32 ticks = 0;
			std::string noTime;
			const bool changes = onOff && (!onOff->readTime(ticks, noTime) || onOff->stateAt(ticks) != target);
			if (apply && !onOff->setStateAtFileTime(target, err))
			{
				problems.push_back(label + ": " + quotedLabel(id) + ": " + err);
				ok = false;
			}
			else if (changes)
			{
				const std::string note = controllerNote(index, id, s, true);
				if (!note.empty()) notes.push_back(note);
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
	if (CNelMaterial *mtl = nelMaterial(index)) return mtl->texture(m_NelDef, slot, err);
	// a Standard material: the maps the export reads as the slots (s_MapMirrors: the first map of each slot)
	if (const CStdMat2 *standard = standardMaterial(index))
	{
		for (size_t m = 0; m < sizeof(s_MapMirrors) / sizeof(s_MapMirrors[0]); ++m)
		{
			if (s_MapMirrors[m].Slot != slot) continue;
			bool enabled = false;
			CSceneClass *texmap = nullptr;
			return CStdMat2::mapOf(standard, s_MapMirrors[m].Map, enabled, texmap) ? texmap : nullptr;
		}
	}
	return nullptr;
}

CStdMat2 *CMaxMaterialWriter::delegateOf(uint32 index) const
{
	CNelMaterial *mtl = nelMaterial(index);
	return mtl ? mtl->standardDelegate() : nullptr;
}

CStdMat2 *CMaxMaterialWriter::mapsHolder(uint32 index) const
{
	if (CNelMaterial *mtl = nelMaterial(index)) return mtl->standardDelegate();
	return standardMaterial(index);
}

std::string CMaxMaterialWriter::slotLabel(uint32 index, uint slot) const
{
	if (!nelMaterial(index) && standardMaterial(index) && slot < 2) return materialLabel(index) + (slot == 0 ? ", Diffuse map" : ", Specular map");
	return materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
}

bool CMaxMaterialWriter::slotContent(uint32 index, uint slot, CTextureSlot &content, std::string &reason) const
{
	if (nelMaterial(index))
	{
		CMaterialParams params;
		if (!fileParams(index, params, reason)) return false;
		content = params.Slots[slot];
		return true;
	}
	const CStdMat2 *standard = standardMaterial(index);
	if (!standard || slot >= 2)
	{
		reason = "the material has no such map";
		return false;
	}
	CMaterialParams params;
	readStandardMaps(standard, params);
	content = params.Slots[slot];
	return true;
}

bool CMaxMaterialWriter::slotExclusive(uint32 index, uint slot, std::string &reason) const
{
	CSceneClass *texmap = slotTexmap(index, slot);
	if (!texmap)
	{
		reason = "the slot holds no texmap";
		return false;
	}
	CNelMaterial *mtl = nelMaterial(index);
	CParamBlock2 *textures = nullptr;
	sint refSlot = -1;
	std::string err;
	// An object of a class the library does not read the references of may use the texmap too
	if (!m_Uses.unreadUsers().empty())
	{
		reason = "the file holds " + m_Uses.describeUnreadUsers() + ", which the editor does not read: the texmap may be used there too, so it is not edited here";
		return false;
	}
	// The uses the slot itself makes: its reference, and the maps of the material's own Standard
	// delegate (the script mirrors the slots there; the delegate is the same material's view in the
	// modelling program)
	std::vector<CReferrerIndex::TAllowedUse> own;
	if (mtl && mtl->textureReference(m_NelDef, slot, textures, refSlot, err)) own.push_back(CReferrerIndex::TAllowedUse(textures, (sint32)refSlot));
	// (of a Standard material itself: its own maps, whichever of its map slots show the texmap, as the bump maps of
	// some zone materials show their Diffuse map; standardMapWritable refuses an edit that a map the document holds,
	// the Specular or the Opacity map, would show)
	CStdMat2 *del = mapsHolder(index);
	CSceneClass *delTexmaps = del && del->nbReferences() > 1 ? del->getReference(1) : nullptr;
	if (delTexmaps) own.push_back(CReferrerIndex::TAllowedUse(delTexmaps, CReferrerIndex::AnySlot));
	if (del && del->block(CStdMat2::BlockMaps)) own.push_back(CReferrerIndex::TAllowedUse(del->block(CStdMat2::BlockMaps), CReferrerIndex::AnySlot));
	const CMtlBase *mb = dynamic_cast<const CMtlBase *>(texmap);
	const std::string name = quoted(mb ? mb->name() : std::string());
	if (const SReferrer *other = m_Uses.otherUse(texmap, own))
	{
		reason = "the texmap " + name + " is also used by " + m_Uses.describe(*other) + ": editing it here would change that too";
		return false;
	}
	return true;
}

bool CMaxMaterialWriter::partsExclusive(uint32 index, uint slot, bool placementParts, std::vector<CBitmapTex *> &copies, std::string &reason) const
{
	copies.clear();
	CSceneClass *texmap = slotTexmap(index, slot);
	const STexmapParts parts(texmap);
	std::vector<std::pair<CSceneClass *, CSceneClass *>> edited;
	parts.editedObjects(edited);
	// The objects of the texmap itself: a use by one of them is the texmap's own (the parameter block of a bitmap
	// names its placement and its output through aliases, inline storage indices)
	std::set<const CSceneClass *> own;
	own.insert(texmap);
	for (size_t i = 0; i < edited.size(); ++i)
		own.insert(edited[i].first);
	// The copies of the slot's texmap the material's own Standard delegate shows, as scripts of the time mirrored the
	// slot: in the maps the script sets from this slot (s_MapMirrors: the diffuse and ambient maps from slot 1, the
	// specular map from slot 2), a bitmap with the slot's placement that the delegate alone holds and whose parameter
	// block it alone holds, in a delegate this material alone holds (as writeDelegateMaps requires). A use by one of
	// them is the material's own; a file or crop edit of the slot writes into them. (A Standard material that is the
	// material itself has none: a map of its own that shows another Bitmap with the placement of its Diffuse map uses
	// that placement as another material would.)
	CStdUVGen *placement = parts.placement();
	std::set<const CSceneClass *> delegateOwn;
	CStdMat2 *del = delegateOf(index);
	CSceneClass *holders[2] = { del && del->nbReferences() > 1 ? del->getReference(1) : nullptr, del ? del->block(CStdMat2::BlockMaps) : nullptr };
	std::string delegateShared;
	if (del)
	{
		std::vector<std::pair<CSceneClass *, CSceneClass *>> delegateParts;
		delegateParts.push_back(std::make_pair((CSceneClass *)del, object(index)));
		del->writtenObjects(delegateParts);
		ownedOnly(delegateParts, delegateShared);
	}
	for (size_t m = 0; m < sizeof(s_MapMirrors) / sizeof(s_MapMirrors[0]) && placement && del && delegateShared.empty(); ++m)
	{
		if (s_MapMirrors[m].Slot != slot) continue;
		bool enabled = false, maskBit = false;
		CSceneClass *shown = nullptr;
		CReferenceMaker *reference = nullptr;
		if (!del->mapState(s_MapMirrors[m].Map, enabled, shown, reference, maskBit)) continue;
		CBitmapTex *copy = dynamic_cast<CBitmapTex *>(shown);
		if (!copy || copy == parts.Bitmap || copy == texmap || copy->placement() != placement || delegateOwn.count(copy)) continue;
		// not one a map of another slot shows too: writing into it would change that slot's view
		bool alone = true;
		for (size_t o = 0; o < sizeof(s_MapMirrors) / sizeof(s_MapMirrors[0]) && alone; ++o)
		{
			bool otherEnabled = false, otherMask = false;
			CSceneClass *otherShown = nullptr;
			CReferenceMaker *otherReference = nullptr;
			alone = s_MapMirrors[o].Slot == slot || !del->mapState(s_MapMirrors[o].Map, otherEnabled, otherShown, otherReference, otherMask) || otherShown != copy;
		}
		const std::vector<SReferrer> &users = m_Uses.referrers(copy);
		for (size_t u = 0; u < users.size() && alone; ++u)
			alone = users[u].Owner == holders[0] || users[u].Owner == holders[1];
		CParamBlock2 *block = copy->paramsBlock();
		const std::vector<SReferrer> &blockUsers = block ? m_Uses.referrers(block) : std::vector<SReferrer>();
		for (size_t u = 0; u < blockUsers.size() && alone; ++u)
			alone = blockUsers[u].Owner == copy;
		if (!alone) continue;
		delegateOwn.insert(copy);
		if (block) delegateOwn.insert(block);
		copies.push_back(copy);
	}
	const CSceneClass *placementBlock = placement ? (const CSceneClass *)placement->paramBlock() : nullptr;
	for (size_t i = 0; i < edited.size(); ++i)
	{
		// The placement, its parameter block and the controllers of that block, or the other parts. The bitmap of a
		// NeL Multi Bitmap holds both its block and the placement: whoever else uses it sees either edit, so it is
		// checked for both (the Multi Bitmap itself, the slot's texmap, is checked by slotExclusive).
		const bool ofPlacement = placement && (edited[i].first == placement || edited[i].first == placementBlock || edited[i].second == placementBlock);
		const bool holdsBoth = parts.Multi && edited[i].first == parts.Bitmap;
		if (ofPlacement != placementParts && !holdsBoth) continue;
		const std::vector<SReferrer> &users = m_Uses.referrers(edited[i].first);
		for (size_t u = 0; u < users.size(); ++u)
		{
			const CSceneClass *user = users[u].Owner;
			if (user == edited[i].second || own.count(user) || delegateOwn.count(user)) continue;
			const CMtlBase *mb = dynamic_cast<const CMtlBase *>(texmap);
			reason = "the texmap " + quoted(mb ? mb->name() : std::string()) + ": a part of it is also used by " + m_Uses.describe(users[u])
			    + ": editing it here would change that too";
			return false;
		}
	}
	return true;
}

bool CMaxMaterialWriter::writeSlotInPlace(uint32 index, uint slot, const CTextureSlot &before, const CTextureSlot &after, bool apply,
    std::vector<std::string> &problems, bool track, std::vector<std::string> *notes)
{
	const std::string label = slotLabel(index, slot);
	const size_t problemsBefore = problems.size();
	CSceneClass *texmap = slotTexmap(index, slot);
	const STexmapParts parts(texmap);
	std::string reason, err;
	if (!texmap)
	{
		problems.push_back(label + ": the slot holds no texmap, and the editor does not add one to a .max file: add it in 3ds Max");
		return false;
	}
	if (kindOf(parts) != after.Kind)
	{
		problems.push_back(label + ": the slot holds " + kindName(kindOf(parts)) + ", and the editor does not put " + kindName(after.Kind) + " in its place in a .max file: change it in 3ds Max");
		return false;
	}
	if (!slotExclusive(index, slot, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	// The parts the changed fields write, each group checked alone: a file name edit is not refused for a placement
	// another slot shares
	bool blockChanged = before.File != after.File || before.CropApply != after.CropApply || !sameFloat(before.CropU, after.CropU)
	    || !sameFloat(before.CropV, after.CropV) || !sameFloat(before.CropW, after.CropW) || !sameFloat(before.CropH, after.CropH);
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
		blockChanged = blockChanged || before.MultiFiles[k] != after.MultiFiles[k];
	bool placementWritten = before.WrapU != after.WrapU || before.WrapV != after.WrapV || before.MapChannel != after.MapChannel
	    || !sameFloat(before.UOffset, after.UOffset) || !sameFloat(before.VOffset, after.VOffset) || !sameFloat(before.UTiling, after.UTiling)
	    || !sameFloat(before.VTiling, after.VTiling) || !sameFloat(before.UAngle, after.UAngle) || !sameFloat(before.VAngle, after.VAngle)
	    || !sameFloat(before.WAngle, after.WAngle);
	for (uint c = 0; c < NumTexMatCoords; ++c)
		placementWritten = placementWritten || !sameTrack(before.Tracks[c], after.Tracks[c]);
	std::vector<CBitmapTex *> copies, placementCopies;
	if (blockChanged && !partsExclusive(index, slot, false, copies, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (placementWritten && !partsExclusive(index, slot, true, placementCopies, reason))
	{
		problems.push_back(label + ": " + reason);
		return false;
	}
	if (m_PointedTexmaps.count(texmap))
	{
		problems.push_back(label + ": another slot was pointed at this texmap in the same save, with its values as they were");
		return false;
	}
	const SMultiDefinition multiDef = { m_HaveMultiDef, &m_MultiDef, &m_MultiDefError };
	writeTexmapContent(parts, copies, label, multiDef, before, after, apply, problems, notes);
	if (track && problems.size() == problemsBefore)
	{
		// Recorded in a check as in a write, so that both see the same conflicts between slots
		m_EditedTexmaps.insert(texmap);
		if (apply) m_TexContent.erase(texmap);
	}
	return problems.size() == problemsBefore;
}

namespace {

bool writeTexmapContent(const STexmapParts &parts, const std::vector<CBitmapTex *> &copies, const std::string &label, const SMultiDefinition &multiDef,
    const CTextureSlot &before, const CTextureSlot &after, bool apply, std::vector<std::string> &problems, std::vector<std::string> *notes)
{
	const size_t problemsBefore = problems.size();
	CSceneClass *texmap = parts.Texmap;
	std::string reason, err;

	// Name
	if (before.Name != after.Name)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(texmap);
		if (!mb || !mb->hasName()) problems.push_back(label + ": the texmap stores no name, and the editor does not add one to a .max file: name it in 3ds Max");
		else if (!validText(after.Name)) problems.push_back(label + ": the texmap name " + quoted(after.Name) + " is not valid UTF-8 text without NUL characters");
		else if (apply && !mb->setName(after.Name, err)) problems.push_back(label + ": the texmap name " + quoted(after.Name) + " cannot be written: " + err);
	}

	// Bitmap path
	if (before.File != after.File)
	{
		if (!parts.Bitmap) problems.push_back(label + ": the texmap has no bitmap");
		else if (!parts.Bitmap->canSetPath(after.File, reason)) problems.push_back(label + ": the path " + quoted(after.File) + " cannot be written: " + reason);
		else if (apply)
		{
			uint replaced = 0;
			if (!parts.Bitmap->setPath(after.File, err, &replaced)) problems.push_back(label + ": the path " + quoted(after.File) + " cannot be written: " + err);
			// the path itself holds every character; the 8-bit file name beside it does not
			else if (replaced && notes)
				notes->push_back(label + ": the path " + quoted(after.File)
				    + " is stored in full. The file also keeps an older copy of it as 8-bit text, which cannot hold every character of this "
				      "path: there '_' stands for each of them. Should 3ds Max not find the texture, give it a path of Western European "
				      "characters");
		}
		// the copy the Standard delegate shows takes the same file: the modelling program's viewport shows the slot. A
		// copy that showed another file than the slot before is brought in line too, which the save note says.
		for (size_t c = 0; c < copies.size(); ++c)
		{
			const std::string what = label + ": the copy of the texmap the Standard material under the NeL Material shows, the path " + quoted(after.File);
			std::string shown, ignored;
			const bool stale = copies[c]->path(shown, ignored) && NLMISC::nlstricmp(shown, before.File) != 0;
			if (!copies[c]->canSetPath(after.File, reason)) problems.push_back(what + " cannot be written: " + reason);
			else if (apply && !copies[c]->setPath(after.File, err)) problems.push_back(what + " cannot be written: " + err);
			else if (apply && stale && notes)
				notes->push_back(label + ": the Standard material under the NeL Material showed " + quoted(shown) + " for this slot, not the slot's file; it now shows "
				    + quoted(after.File) + " too");
		}
	}
	// the modelling program shows the preview of a NeL Multi Bitmap from its bitmap, which only Get and the texture sets set from ID 1
	if (apply && notes && parts.Multi && before.MultiFiles[0] != after.MultiFiles[0] && before.File == after.File)
		notes->push_back(label + ": 3ds Max shows the previous image of ID 1 of the NeL Multi Bitmap until Get or a texture set is used there; the export "
		                         "takes the new file");

	// The eight file names of a NeL Multi Bitmap
	for (uint k = 0; k < NumMultiBitmapFiles; ++k)
	{
		if (before.MultiFiles[k] == after.MultiFiles[k]) continue;
		const std::string what = label + ", file " + NLMISC::toString(k + 1);
		if (!multiDef.Have) problems.push_back(what + ": " + *multiDef.Error);
		else if (!parts.Multi) problems.push_back(what + ": the texmap holds no NeL Multi Bitmap file names");
		else if (!parts.Multi->canSetFileName(*multiDef.Def, k, after.MultiFiles[k], reason)) problems.push_back(what + ": " + reason);
		else if (apply && !parts.Multi->setFileName(*multiDef.Def, k, after.MultiFiles[k], err)) problems.push_back(what + ": " + err);
	}

	// Placement
	CStdUVGen *placement = parts.placement();
	const float beforeValues[7] = { before.UOffset, before.VOffset, before.UTiling, before.VTiling, before.UAngle, before.VAngle, before.WAngle };
	const float afterValues[7] = { after.UOffset, after.VOffset, after.UTiling, after.VTiling, after.UAngle, after.VAngle, after.WAngle };
	static const CStdUVGen::TCoord coords[7] = { CStdUVGen::UOffset, CStdUVGen::VOffset, CStdUVGen::UTiling, CStdUVGen::VTiling, CStdUVGen::UAngle, CStdUVGen::VAngle, CStdUVGen::WAngle };
	static const char *coordNames[7] = { "U offset", "V offset", "U tiling", "V tiling", "U angle", "V angle", "W angle" };
	const bool placementChanged = before.WrapU != after.WrapU || before.WrapV != after.WrapV || before.MapChannel != after.MapChannel
	    || memcmp(beforeValues, afterValues, sizeof(beforeValues)) != 0;
	if (placementChanged && (!placement || !placement->valid()))
	{
		problems.push_back(label + ": the texmap stores its coordinates in a form the editor does not write");
	}
	else if (placementChanged)
	{
		for (uint c = 0; c < 7; ++c)
		{
			if (sameFloat(beforeValues[c], afterValues[c])) continue;
			if (!placement->canSetValue(coords[c], reason)) problems.push_back(label + ": the " + coordNames[c] + ": " + reason);
			else if (apply && !placement->setValue(coords[c], afterValues[c], err)) problems.push_back(label + ": the " + coordNames[c] + ": " + err);
		}
		if (before.WrapU != after.WrapU || before.WrapV != after.WrapV)
		{
			if (!placement->canSetWrap(reason)) problems.push_back(label + ": " + reason);
			else if (apply && !placement->setWrap(after.WrapU, after.WrapV, err)) problems.push_back(label + ": " + err);
		}
		if (before.MapChannel != after.MapChannel)
		{
			if (!placement->canSetMapChannel(after.MapChannel, reason)) problems.push_back(label + ": " + reason);
			else if (apply && !placement->setMapChannel(after.MapChannel, err)) problems.push_back(label + ": " + err);
		}
	}

	// Crop
	const float cropBefore[4] = { before.CropU, before.CropV, before.CropW, before.CropH };
	const float cropAfter[4] = { after.CropU, after.CropV, after.CropW, after.CropH };
	static const char *cropNames[4] = { "crop U", "crop V", "crop width", "crop height" };
	bool cropChanged = before.CropApply != after.CropApply;
	for (uint c = 0; c < 4; ++c)
	{
		if (sameFloat(cropBefore[c], cropAfter[c])) continue;
		cropChanged = true;
		const CBitmapTex::TCrop v = (CBitmapTex::TCrop)c;
		if (!parts.Bitmap) problems.push_back(label + ": the texmap has no bitmap");
		else if (!parts.Bitmap->canSetCropValue(v, reason)) problems.push_back(label + ": the " + cropNames[c] + ": " + reason);
		else if (apply && !parts.Bitmap->setCropValue(v, cropAfter[c], err)) problems.push_back(label + ": the " + cropNames[c] + ": " + err);
	}
	if (before.CropApply != after.CropApply)
	{
		if (!parts.Bitmap) problems.push_back(label + ": the texmap has no bitmap");
		else if (!parts.Bitmap->canSetCropApply(reason)) problems.push_back(label + ": " + reason);
		else if (apply && !parts.Bitmap->setCropApply(after.CropApply, err)) problems.push_back(label + ": " + err);
	}
	// the copies the Standard delegate shows take the crop as they take the file: each takes the slot's crop as a whole,
	// and one that showed another crop than the slot before is brought in line too, which the save note says. (A copy
	// keeps its own name: the copies of the files have names of their own.)
	for (size_t k = 0; k < copies.size() && cropChanged; ++k)
	{
		const std::string what = label + ": the copy of the texmap the Standard material under the NeL Material shows";
		bool shownApply = false;
		const bool applyRead = copies[k]->cropApply(shownApply);
		bool stale = !applyRead || shownApply != before.CropApply;
		for (uint c = 0; c < 4; ++c)
		{
			const CBitmapTex::TCrop v = (CBitmapTex::TCrop)c;
			float shown = 0.f;
			const bool read = copies[k]->cropValue(v, shown);
			stale = stale || !read || !sameFloat(shown, cropBefore[c]);
			if (read && sameFloat(shown, cropAfter[c])) continue;
			if (!copies[k]->canSetCropValue(v, reason)) problems.push_back(what + ", the " + cropNames[c] + ": " + reason);
			else if (apply && !copies[k]->setCropValue(v, cropAfter[c], err)) problems.push_back(what + ", the " + cropNames[c] + ": " + err);
		}
		if (!applyRead || shownApply != after.CropApply)
		{
			if (!copies[k]->canSetCropApply(reason)) problems.push_back(what + ": " + reason);
			else if (apply && !copies[k]->setCropApply(after.CropApply, err)) problems.push_back(what + ": " + err);
		}
		if (apply && stale && notes)
			notes->push_back(label + ": the Standard material under the NeL Material showed another crop for this slot than the slot's; it now shows the "
			                         "slot's crop too");
	}

	// Keys of the animated coordinates
	for (uint c = 0; c < NumTexMatCoords; ++c)
	{
		const CParamTrack &bt = before.Tracks[c];
		const CParamTrack &at = after.Tracks[c];
		if (sameTrack(bt, at)) continue;
		const CStdUVGen::TCoord coord = CStdUVGen::animatableCoord(c);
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
		if (!placement || !placement->valid()) problems.push_back(what + ": the texmap stores its coordinates in a form the editor does not write");
		else if (!placement->canSetKeys(coord, times, at.HasRange, at.RangeBegin, at.RangeEnd, reason)) problems.push_back(what + ": " + reason);
		else if (apply && !placement->setKeys(coord, times, values, err)) problems.push_back(what + ": " + err);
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
	return problems.size() == problemsBefore;
}

} // namespace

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
		if (!sc || !STexmapParts(sc).known()) continue;
		if (m_EditedTexmaps.count(sc)) continue;
		// Not the bitmap inside a NeL Multi Bitmap (a slot would share it with that texmap)
		if (m_Uses.usedByClass(sc, CNelMultiBitmap::ClassId.a(), CNelMultiBitmap::ClassId.b())) continue;
		if (sameTexmap(texmapContent(sc), content)) return sc;
	}
	return nullptr;
}

bool CMaxMaterialWriter::pointSlot(uint32 index, uint slot, CSceneClass *texmap, bool apply, std::vector<std::string> &problems,
    std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index) + ", texture slot " + NLMISC::toString(slot + 1);
	CNelMaterial *mtl = nelMaterial(index);
	std::string err;
	// the texmap the slot held before this pass, for the maps of the Standard delegate that followed it
	const std::pair<uint32, uint> key(index, slot);
	if (!m_SlotBefore.count(key)) m_SlotBefore[key] = slotTexmap(index, slot);
	if (texmap && m_EditedTexmaps.count(texmap))
	{
		problems.push_back(label + ": the texmap it would take is edited by another slot in the same save");
		return false;
	}
	CParamBlock2 *textures;
	sint refSlot;
	if (!mtl || !mtl->textureReference(m_NelDef, slot, textures, refSlot, err))
	{
		problems.push_back(label + ": " + (mtl ? err : std::string("not a NeL Material")));
		return false;
	}
	if (apply && !mtl->setTexture(m_NelDef, slot, dynamic_cast<CReferenceMaker *>(texmap), err))
	{
		problems.push_back(label + ": " + err);
		return false;
	}
	if (texmap) m_PointedTexmaps.insert(texmap);
	m_SlotTargets[std::make_pair(index, slot)] = texmap;
	return true;
}

void CMaxMaterialWriter::writeDelegateMaps(uint32 index, const CMaterialParams &before, const CMaterialParams &after, bool apply,
    std::vector<std::string> &problems, std::vector<std::string> &notes)
{
	const std::string label = materialLabel(index);
	CStdMat2 *del = delegateOf(index);
	std::string shared;
	if (del)
	{
		std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
		parts.push_back(std::make_pair((CSceneClass *)del, object(index)));
		del->writtenObjects(parts);
		ownedOnly(parts, shared);
	}
	// the maps this write brings in step for the first time (they did not follow their slot), and those it leaves out of
	// step (they followed it, and cannot be written)
	std::vector<size_t> inStep, outOfStep;
	for (size_t i = 0; i < sizeof(s_MapMirrors) / sizeof(s_MapMirrors[0]); ++i)
	{
		const SMapMirror &m = s_MapMirrors[i];
		std::map<std::pair<uint32, uint>, CSceneClass *>::const_iterator target = m_SlotTargets.find(std::make_pair(index, m.Slot));
		const bool enabled = getParam(after, m.Enable).asBool();
		if (target == m_SlotTargets.end() && getParam(before, m.Enable).asBool() == enabled) continue;
		// the texmap the slot points at after this write
		CSceneClass *texmap = target != m_SlotTargets.end() ? target->second : slotTexmap(index, m.Slot);
		// whether the map followed its slot before (the texmap the slot held, the slot's enable), or is already as it
		// will be (a map without a texmap shows nothing, whatever its enable)
		std::map<std::pair<uint32, uint>, CSceneClass *>::const_iterator held = m_SlotBefore.find(std::make_pair(index, m.Slot));
		CSceneClass *previous = held != m_SlotBefore.end() ? held->second : slotTexmap(index, m.Slot);
		bool shownEnabled = false, maskBit = false;
		CSceneClass *shown = nullptr;
		CReferenceMaker *reference = nullptr;
		const bool stored = del && del->mapState(m.Map, shownEnabled, shown, reference, maskBit);
		const bool followed = stored && shown == previous && (!shown || shownEnabled == getParam(before, m.Enable).asBool());
		const bool already = stored && shown == texmap && (!texmap || shownEnabled == enabled);
		const std::string what = std::string("the Standard material's ") + CStdMat2::mapName(m.Map) + " map, which the NeL Material script sets from texture slot "
		    + NLMISC::toString(m.Slot + 1) + " and its enable,";
		std::string why;
		if (!del) why = "the material has no Standard delegate";
		else if (!shared.empty()) why = "the delegate is shared: " + shared;
		else if (!del->canSetMap(m.Map, texmap != nullptr, why)) { }
		if (!why.empty())
		{
			// not written. The artist hears of it only when the map followed its slot and this write leaves it behind:
			// a map that did not follow before (most files have no ambient map at all) still does not, which the edit
			// did not cause. With the corpus such a map is one of a delegate shared with another material, or whose
			// layout lacks what setMap writes while it still shows the slot's texmap
			nlinfo("Material editor: %s: %s is not written (%s)", label.c_str(), what.c_str(), why.c_str());
			if (followed && !already) outOfStep.push_back(i);
			continue;
		}
		if (!followed && !already) inStep.push_back(i);
		std::string err;
		if (apply && !del->setMap(m.Map, texmap, enabled, err)) problems.push_back(label + ": " + what + " " + err);
	}
	// one note for the material each way, in the words of the material editor of the modelling program
	const auto whichMaps = [](const std::vector<size_t> &mirrors) {
		std::string which;
		for (uint slot = 0; slot < NumTextureSlots; ++slot)
		{
			std::vector<std::string> maps;
			for (size_t k = 0; k < mirrors.size(); ++k)
				if (s_MapMirrors[mirrors[k]].Slot == slot) maps.push_back(CStdMat2::mapName(s_MapMirrors[mirrors[k]].Map));
			if (maps.empty()) continue;
			std::string names = maps[0];
			for (size_t k = 1; k < maps.size(); ++k)
				names += (k + 1 == maps.size() ? " and " : ", ") + maps[k];
			which += std::string(which.empty() ? "" : "; ") + "texture slot " + NLMISC::toString(slot + 1) + " in its " + names + (maps.size() > 1 ? " maps" : " map");
		}
		return which;
	};
	if (!inStep.empty())
		notes.push_back(label + ": the Standard material under the NeL Material now shows " + whichMaps(inStep)
		    + ", as 3ds Max does when the material's rollout is opened; the maps it showed before stay in the file");
	if (!outOfStep.empty())
		notes.push_back(label + ": the Standard material under the NeL Material no longer matches " + whichMaps(outOfStep)
		    + "; 3ds Max brings it in line when the material's rollout is opened");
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
		return writeSlotInPlace(index, slot, before, after, apply, problems, true, &notes);
	if (!texmap) inPlace.push_back(label + ": the slot holds no texmap, and the editor does not add one to a .max file");
	// Or a texmap the file holds with the new values
	if (CSceneClass *other = findTexmapWith(after))
		return pointSlot(index, slot, other, apply, problems, notes);
	for (size_t i = 0; i < inPlace.size(); ++i)
		problems.push_back(inPlace[i] + (i == 0 ? "; nor does the file hold a texmap with the new values that the slot could take" : ""));
	return false;
}

bool CMaxMaterialWriter::fieldWritable(uint32 index, uint slot, TTexField field, std::string &reason) const
{
	CTextureSlot before;
	if (!slotContent(index, slot, before, reason)) return false;
	if (before.Kind != TexMapBitmap && before.Kind != TexMapMultiBitmap)
	{
		reason = std::string("the slot holds ") + kindName(before.Kind) + ": the editor edits the values of a bitmap or a NeL Multi Bitmap only";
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
			reason = quotedLabel(key.Param) + " is a texmap: its fields are written";
			return false;
		}
		if (info.Flags & FlagDerived)
		{
			reason = quotedLabel(key.Param) + " follows the shader type";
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
			reason = "the slot holds no texmap, and the editor does not add one to a .max file: add it in 3ds Max";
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
	const TTexMapKind stored = kindOf(STexmapParts(texmap));
	if (kind == TexMapNone)
	{
		if (!texmap) reason = "the slot holds no texmap";
		return texmap != nullptr;
	}
	if (texmap && stored == kind) return true;
	reason = std::string("the slot holds ") + kindName(stored) + ", and the editor does not put " + kindName(kind) + " in its place in a .max file unless the file holds a texmap with the same values: change it in 3ds Max";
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
		reason = "the coordinate is not animated, and the editor does not animate it: add its keys in 3ds Max";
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
	CStdMat2 *del = delegateOf(index);
	// The delegate, its shader and their blocks belong to this material only
	std::string shared;
	if (del)
	{
		std::vector<std::pair<CSceneClass *, CSceneClass *>> parts;
		parts.push_back(std::make_pair((CSceneClass *)del, object(index)));
		del->writtenObjects(parts);
		ownedOnly(parts, shared);
	}
	for (size_t i = 0; i < sizeof(s_Mirrors) / sizeof(s_Mirrors[0]); ++i)
	{
		const SMirror &m = s_Mirrors[i];
		const CParamValue v = getParam(after, m.Param);
		if (sameValue(getParam(before, m.Param), v)) continue;
		std::string why;
		if (!del) why = "the NeL Material has no Standard material under it";
		else if (!shared.empty()) why = "the Standard material is shared: " + shared;
		else if (!del->canSetValue(m.Value, why)) { }
		else if (apply)
		{
			const float c[3] = { v.asColor().R, v.asColor().G, v.asColor().B };
			switch (v.type())
			{
			case CParamValue::TypeBool: del->setBool(m.Value, v.asBool(), why); break;
			case CParamValue::TypeFloat: del->setFloat(m.Value, v.asFloat(), why); break;
			case CParamValue::TypeColor: del->setColor(m.Value, c, why); break;
			default: why = "a value of another kind"; break;
			}
		}
		if (!why.empty())
			notes.push_back(label + ": the " + CStdMat2::valueName(m.Value) + " of the Standard material under the NeL Material is not kept in step (" + why
			    + "); 3ds Max shows its old value until the material's rollout is opened");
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
		if (!writeScalar(index, rows[i].Id, v, apply, problem, notes)) problems.push_back(label + ": " + problem);
	}
	if (shaderChanged) writeDerivedFlags(index, after, apply, problems, notes);

	// Name
	if (before.Name != after.Name)
	{
		CMtlBase *mb = dynamic_cast<CMtlBase *>(object(index));
		if (!mb->hasName()) problems.push_back(label + ": the material stores no name, and the editor does not add one to a .max file: name it in 3ds Max");
		else if (!validText(after.Name)) problems.push_back(label + ": the name " + quoted(after.Name) + " is not valid UTF-8 text without NUL characters");
		else if (apply && !mb->setName(after.Name, reason)) problems.push_back(label + ": the name " + quoted(after.Name) + " cannot be written: " + reason);
	}

	// Texture slots
	for (uint s = 0; s < NumTextureSlots; ++s)
		writeSlot(index, s, before.Slots[s], after.Slots[s], apply, problems, notes);

	// The Standard delegate
	writeDelegateValues(index, before, after, apply && problems.size() == problemsBefore, notes);
	writeDelegateMaps(index, before, after, apply && problems.size() == problemsBefore, problems, notes);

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
	if (file.Version != document.Version) out.push_back("the script version is " + NLMISC::toString(file.Version) + " in the file and " + NLMISC::toString(document.Version) + " in the editor");
	if (file.Name != document.Name) out.push_back("the name is " + quoted(file.Name) + " in the file and " + quoted(document.Name) + " in the editor");
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		if (rows[i].Type == ParamTexMap) continue;
		const CParamValue a = getParam(file, rows[i].Id), b = getParam(document, rows[i].Id);
		if (!sameValue(a, b)) out.push_back(rows[i].Name + " is " + a.toString() + " in the file and " + b.toString() + " in the editor");
	}
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (uint s = 0; s < NumTextureSlots; ++s)
	{
		for (size_t f = 0; f < fields.size(); ++f)
		{
			const CParamValue a = getTexField(file.Slots[s], fields[f].Id), b = getTexField(document.Slots[s], fields[f].Id);
			if (!sameValue(a, b))
				out.push_back(paramInfo(textureParam(s)).Name + "." + fields[f].Name + " is " + a.toString() + " in the file and " + b.toString() + " in the editor");
		}
		for (uint c = 0; c < NumTexMatCoords; ++c)
			if (!sameTrack(file.Slots[s].Tracks[c], document.Slots[s].Tracks[c]))
				out.push_back("the animation of " + texFieldInfo(texMatCoordField((TTexMatCoord)c)).Name + " of texture slot " + NLMISC::toString(s + 1) + " differs");
	}
	if (!(file.Notes == document.Notes)) out.push_back("the notes about stored values differ");
	return out;
}

std::vector<std::string> CMaxMaterialWriter::copyDifferences(uint32 index, const CMaterialParams &before, const CMaterialParams &after) const
{
	std::vector<std::string> out;
	for (uint s = 0; s < NumTextureSlots; ++s)
	{
		const CTextureSlot &was = before.Slots[s];
		const CTextureSlot &now = after.Slots[s];
		const float cropWas[4] = { was.CropU, was.CropV, was.CropW, was.CropH };
		const float cropNow[4] = { now.CropU, now.CropV, now.CropW, now.CropH };
		const bool fileWritten = was.File != now.File;
		bool cropWritten = was.CropApply != now.CropApply;
		for (uint c = 0; c < 4; ++c)
			cropWritten = cropWritten || !sameFloat(cropWas[c], cropNow[c]);
		if (!fileWritten && !cropWritten) continue;
		std::vector<CBitmapTex *> copies;
		std::string reason;
		if (!partsExclusive(index, s, false, copies, reason)) continue;
		for (size_t k = 0; k < copies.size(); ++k)
		{
			const std::string what = "texture slot " + NLMISC::toString(s + 1) + ": the copy of the texmap the Standard material under the NeL Material shows";
			std::string shown, ignored;
			if (fileWritten && (!copies[k]->path(shown, ignored) || NLMISC::nlstricmp(shown, now.File) != 0))
				out.push_back(what + " reads back with the path " + quoted(shown) + ", not " + quoted(now.File));
			if (!cropWritten) continue;
			bool applies = false;
			bool same = copies[k]->cropApply(applies) && applies == now.CropApply;
			for (uint c = 0; c < 4; ++c)
			{
				float value = 0.f;
				same = same && copies[k]->cropValue((CBitmapTex::TCrop)c, value) && sameFloat(value, cropNow[c]);
			}
			if (!same) out.push_back(what + " does not read back with the crop of the slot");
		}
	}
	return out;
}

} /* namespace NLMTLDOC */

/* end of file */
