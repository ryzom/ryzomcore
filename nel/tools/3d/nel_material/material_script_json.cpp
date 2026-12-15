/**
 * \file material_script_json.cpp
 * \brief See material_script_json.h.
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

#include <nel/misc/types_nl.h>

#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "material_script_json.h"

#include <cmath>
#include <cstdio>
#include <set>

#include <nel/misc/common.h>
#include <nel/3d/material.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "../nel_gltf/json_value.h"

#include "material_catalogue.h"
#include "material_logic.h"

using namespace NLMISC;
using namespace NL3D;
using NLGLTF::CJsonValue;

namespace NLMTL {

const char *ScriptJsonKey = "nel_material_script";

namespace {

const char *s_InterpolationKeywords[] = { "linear", "bezier", "other" };

// 8-bit channel of a stored colour channel, with the builder's +0.5 rounding
uint8 channel8(float f)
{
	float v = f * 255.f + 0.5f;
	clamp(v, 0.f, 255.f);
	return (uint8)v;
}

std::string colorToHex(const CColorF &c)
{
	char buf[8];
	snprintf(buf, sizeof(buf), "%02x%02x%02x", (uint)channel8(c.R), (uint)channel8(c.G), (uint)channel8(c.B));
	return buf;
}

bool exact8(const CColorF &c)
{
	return (float)channel8(c.R) / 255.f == c.R && (float)channel8(c.G) / 255.f == c.G && (float)channel8(c.B) / 255.f == c.B;
}

bool hexToColor(const std::string &s, CColorF &out)
{
	if (s.size() != 6) return false;
	uint v[3];
	for (uint i = 0; i < 3; ++i)
	{
		uint x = 0;
		for (uint k = 0; k < 2; ++k)
		{
			char h = s[i * 2 + k];
			x <<= 4;
			if (h >= '0' && h <= '9') x |= (uint)(h - '0');
			else if (h >= 'a' && h <= 'f') x |= (uint)(h - 'a' + 10);
			else if (h >= 'A' && h <= 'F') x |= (uint)(h - 'A' + 10);
			else return false;
		}
		v[i] = x;
	}
	out = CColorF((float)v[0] / 255.f, (float)v[1] / 255.f, (float)v[2] / 255.f);
	return true;
}

void valueToJson(const CParamValue &v, CJsonValue &dst)
{
	switch (v.type())
	{
	case CParamValue::TypeBool: dst.setBool(v.asBool()); break;
	case CParamValue::TypeInt: dst.setInt(v.asInt()); break;
	case CParamValue::TypeFloat: dst.setDouble(v.asFloat()); break;
	case CParamValue::TypeColor: dst.setString(colorToHex(v.asColor())); break;
	case CParamValue::TypeString: dst.setString(v.asString()); break;
	case CParamValue::TypeNone: dst.setNull(); break;
	}
}

const char *jsonTypeName(const CJsonValue &v)
{
	switch (v.type())
	{
	case CJsonValue::Null: return "null";
	case CJsonValue::Bool: return "a boolean";
	case CJsonValue::Int: return "an integer";
	case CJsonValue::Double: return "a number";
	case CJsonValue::String: return "a string";
	case CJsonValue::Array: return "an array";
	case CJsonValue::Object: return "an object";
	}
	return "";
}

// A number as the file writes it, for the reports.
std::string numberText(const CJsonValue &v)
{
	if (v.isInt())
	{
		std::string text;
		v.write(text);
		return text;
	}
	return NLGLTF::formatJsonDouble(v.asDouble());
}

// A JSON integer that fits 32 bits; false with the reason in err.
bool int32FromJson(const CJsonValue &v, sint32 &out, std::string &err)
{
	if (!v.isInt())
	{
		err = "is " + std::string(jsonTypeName(v)) + ", expected an integer";
		return false;
	}
	if (v.asInt() < -2147483647 - 1 || v.asInt() > 2147483647)
	{
		err = "is " + numberText(v) + ", beyond 32 bits";
		return false;
	}
	out = (sint32)v.asInt();
	return true;
}

// A value inside the catalogue range of its parameter or texmap field, or a line that says why not.
void checkRange(const std::string &where, const CParamValue &value, bool dropDown, uint items, bool hasRange, float rangeMin,
    float rangeMax, CScriptJsonReport &report)
{
	char buf[256];
	if (dropDown)
	{
		if (value.asInt() < 1 || value.asInt() > (sint32)items)
		{
			snprintf(buf, sizeof(buf), " is %d, outside its list (1 to %u)", (int)value.asInt(), items);
			report.OutOfRange.push_back(where + buf);
		}
		return;
	}
	if (!hasRange)
		return;
	if (value.type() == CParamValue::TypeInt && (value.asInt() < rangeMin || value.asInt() > rangeMax))
	{
		// the ranges of integer parameters are whole numbers
		snprintf(buf, sizeof(buf), " is %d, outside %d to %d", (int)value.asInt(), (int)rangeMin, (int)rangeMax);
		report.OutOfRange.push_back(where + buf);
	}
	else if (value.type() == CParamValue::TypeFloat && (value.asFloat() < rangeMin || value.asFloat() > rangeMax))
	{
		report.OutOfRange.push_back(where + " is " + NLGLTF::formatJsonFloat(value.asFloat()) + ", outside " + NLGLTF::formatJsonFloat(rangeMin) + " to "
		    + NLGLTF::formatJsonFloat(rangeMax));
	}
}

// Reads a JSON value as a value of the given type; false with the reason in err.
bool valueFromJson(const CJsonValue &src, CParamValue::TType type, CParamValue &out, std::string &err)
{
	switch (type)
	{
	case CParamValue::TypeBool:
		if (!src.isBool()) break;
		out = CParamValue::fromBool(src.asBool());
		return true;
	case CParamValue::TypeInt: {
		if (!src.isNumber()) break;
		double d = src.asDouble();
		if (d != floor(d) || d < -2147483648.0 || d > 2147483647.0)
		{
			err = "is " + numberText(src) + ", not an integer of 32 bits";
			return false;
		}
		out = CParamValue::fromInt((sint32)d);
		return true;
	}
	case CParamValue::TypeFloat: {
		if (!src.isNumber()) break;
		double d = src.asDouble();
		if (d > 3.4028234663852886e38 || d < -3.4028234663852886e38)
		{
			err = "is " + numberText(src) + ", beyond what a float holds";
			return false;
		}
		out = CParamValue::fromFloat((float)d);
		return true;
	}
	case CParamValue::TypeColor: {
		if (!src.isString()) break;
		CColorF c;
		if (!hexToColor(src.asString(), c))
		{
			err = "is \"" + src.asString() + "\", not an rrggbb hex color";
			return false;
		}
		out = CParamValue::fromColor(c);
		return true;
	}
	case CParamValue::TypeString:
		if (!src.isString()) break;
		out = CParamValue::fromString(src.asString());
		return true;
	case CParamValue::TypeNone:
		break;
	}
	static const char *expected[] = { "nothing", "a boolean", "an integer", "a number", "an rrggbb hex string", "a string" };
	err = std::string("is ") + jsonTypeName(src) + ", expected " + expected[type];
	return false;
}

void trackToJson(const CParamTrack &t, CJsonValue &dst)
{
	dst.setString("interpolation", s_InterpolationKeywords[t.Interpolation]);
	if (t.HasRange)
	{
		CJsonValue *r = dst.setArray("range");
		r->pushInt(t.RangeBegin);
		r->pushInt(t.RangeEnd);
	}
	if (!t.ControllerClass.empty())
		dst.setString("controllerClass", t.ControllerClass);
	if (t.AtTime)
		dst.setBool("atTime", true);
	CJsonValue *keys = dst.setArray("keys");
	for (uint i = 0; i < t.Keys.size(); ++i)
	{
		CJsonValue *k = keys->push();
		k->pushInt(t.Keys[i].Time);
		k->pushDouble(t.Keys[i].Value);
	}
}

bool trackFromJson(const CJsonValue &src, const std::string &where, CParamTrack &t, CScriptJsonReport &report)
{
	t = CParamTrack();
	if (!src.isObject())
	{
		report.Errors.push_back(where + " is " + jsonTypeName(src) + ", expected an object");
		return false;
	}
	bool ok = true;
	std::set<std::string> seen;
	for (uint m = 0; m < src.members().size(); ++m)
	{
		const std::string &key = src.members()[m].first;
		const CJsonValue &v = *src.members()[m].second;
		if (!seen.insert(key).second)
		{
			report.Errors.push_back(where + "." + key + " is given twice: remove one of them");
			ok = false;
			continue;
		}
		if (key == "interpolation")
		{
			bool found = false;
			for (uint i = 0; i < 3; ++i)
			{
				if (v.isString() && v.asString() == s_InterpolationKeywords[i])
				{
					t.Interpolation = (CParamTrack::TInterpolation)i;
					found = true;
				}
			}
			if (!found)
			{
				report.Errors.push_back(where + ".interpolation is not one of linear, bezier, other");
				ok = false;
			}
		}
		else if (key == "range")
		{
			std::string err;
			sint32 begin = 0, end = 0;
			if (!v.isArray() || v.size() != 2)
				err = "is not [begin, end] in ticks";
			else if (int32FromJson(*v.at(0), begin, err))
				int32FromJson(*v.at(1), end, err);
			if (!err.empty())
			{
				report.Errors.push_back(where + ".range " + (v.isArray() && v.size() == 2 ? "[begin, end] in ticks: a value " : "") + err);
				ok = false;
				continue;
			}
			t.HasRange = true;
			t.RangeBegin = begin;
			t.RangeEnd = end;
		}
		else if (key == "controllerClass")
		{
			if (!v.isString())
			{
				report.Errors.push_back(where + ".controllerClass is not a string");
				ok = false;
				continue;
			}
			t.ControllerClass = v.asString();
		}
		else if (key == "atTime")
		{
			if (!v.isBool())
			{
				report.Errors.push_back(where + ".atTime is not a boolean");
				ok = false;
				continue;
			}
			t.AtTime = v.asBool();
		}
		else if (key == "keys")
		{
			if (!v.isArray())
			{
				report.Errors.push_back(where + ".keys is not an array");
				ok = false;
				continue;
			}
			for (uint i = 0; i < v.size(); ++i)
			{
				const CJsonValue *k = v.at(i);
				char buf[32];
				snprintf(buf, sizeof(buf), "%u", i);
				if (!k->isArray() || k->size() != 2 || !k->at(0)->isInt() || !k->at(1)->isNumber())
				{
					report.Errors.push_back(where + ".keys[" + buf + "] is not [ticks, value]");
					ok = false;
					continue;
				}
				std::string err;
				sint32 ticks = 0;
				CParamValue value;
				if (!int32FromJson(*k->at(0), ticks, err) || !valueFromJson(*k->at(1), CParamValue::TypeFloat, value, err))
				{
					report.Errors.push_back(where + ".keys[" + buf + "]: a value " + err);
					ok = false;
					continue;
				}
				t.Keys.push_back(CTrackKey(ticks, value.asFloat()));
			}
		}
		else
		{
			report.UnknownKeys.push_back(where + "." + key);
		}
	}
	return ok;
}

void texMapToJson(const CTextureSlot &slot, CJsonValue &dst)
{
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (uint f = 0; f < fields.size(); ++f)
	{
		const CTexFieldInfo &fi = fields[f];
		CParamValue v = getTexField(slot, fi.Id);
		if (fi.Id == TexFieldKind)
			dst.setString(fi.Name.c_str(), fi.Keywords[v.asInt()]);
		else
			valueToJson(v, *dst.set(fi.Name.c_str()));
	}
	bool anyTrack = false;
	for (uint c = 0; c < NumTexMatCoords; ++c)
		anyTrack = anyTrack || !slot.Tracks[c].empty();
	if (anyTrack)
	{
		CJsonValue *tracks = dst.setObject("tracks");
		for (uint c = 0; c < NumTexMatCoords; ++c)
			if (!slot.Tracks[c].empty())
				trackToJson(slot.Tracks[c], *tracks->setObject(texFieldInfo(texMatCoordField((TTexMatCoord)c)).Name.c_str()));
	}
}

bool texMapFromJson(const CJsonValue &src, const std::string &paramName, CTextureSlot &slot, CScriptJsonReport &report)
{
	slot.resetTexMap();
	if (src.isNull())
		return true; // an empty slot
	if (!src.isObject())
	{
		report.Errors.push_back(paramName + " is " + jsonTypeName(src) + ", expected an object or null");
		return false;
	}
	bool ok = true;
	std::set<std::string> seen;
	for (uint m = 0; m < src.members().size(); ++m)
	{
		const std::string &key = src.members()[m].first;
		const CJsonValue &v = *src.members()[m].second;
		std::string where = paramName + "." + key;
		if (!seen.insert(key).second)
		{
			report.Errors.push_back(where + " is given twice: remove one of them");
			ok = false;
			continue;
		}
		if (key == "tracks")
		{
			if (!v.isObject())
			{
				report.Errors.push_back(where + " is " + jsonTypeName(v) + ", expected an object");
				ok = false;
				continue;
			}
			std::set<std::string> coords;
			for (uint t = 0; t < v.members().size(); ++t)
			{
				const std::string &coordName = v.members()[t].first;
				if (!coords.insert(coordName).second)
				{
					report.Errors.push_back(where + "." + coordName + " is given twice: remove one of them");
					ok = false;
					continue;
				}
				TTexField field;
				sint coord = -1;
				if (findTexField(coordName, field))
					coord = texFieldInfo(field).TrackCoord;
				if (coord < 0)
				{
					report.UnknownKeys.push_back(where + "." + coordName);
					continue;
				}
				ok = trackFromJson(*v.members()[t].second, where + "." + coordName, slot.Tracks[coord], report) && ok;
			}
			continue;
		}
		TTexField field;
		if (!findTexField(key, field))
		{
			report.UnknownKeys.push_back(where);
			continue;
		}
		const CTexFieldInfo &fi = texFieldInfo(field);
		CParamValue value;
		if (field == TexFieldKind)
		{
			sint kind = -1;
			for (uint k = 0; k < fi.Keywords.size(); ++k)
				if (v.isString() && v.asString() == fi.Keywords[k]) kind = (sint)k;
			if (kind < 0)
			{
				report.Errors.push_back(where + " is not one of the texmap kinds (none, bitmap, multi_bitmap, cube, unsupported)");
				ok = false;
				continue;
			}
			value = CParamValue::fromInt(kind);
		}
		else
		{
			std::string err;
			if (!valueFromJson(v, fi.Type, value, err))
			{
				report.Errors.push_back(where + " " + err);
				ok = false;
				continue;
			}
			checkRange(where, value, false, 0, fi.HasRange, fi.RangeMin, fi.RangeMax, report);
		}
		setTexField(slot, field, value);
	}
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (uint f = 0; f < fields.size(); ++f)
		if (seen.find(fields[f].Name) == seen.end())
			report.MissingKeys.push_back(paramName + "." + fields[f].Name);
	return ok;
}

}

void scriptParamsToJson(const CMaterialParams &params, CJsonValue &obj, std::vector<std::string> *warnings)
{
	obj.clear();
	obj.setInt("version", (sint64)params.Version);
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
	{
		const CParamInfo &r = rows[i];
		if (r.Type == ParamTexMap)
		{
			texMapToJson(params.Slots[r.Slot], *obj.setObject(r.Name.c_str()));
			continue;
		}
		CParamValue v = getParam(params, r.Id);
		if (warnings && v.type() == CParamValue::TypeColor && !exact8(v.asColor()))
			warnings->push_back(r.Name + " " + v.toString() + " does not fit 8 bits per channel, written as " + colorToHex(v.asColor()));
		valueToJson(v, *obj.set(r.Name.c_str()));
	}
}

bool scriptParamsFromJson(const CJsonValue &obj, CMaterialParams &params, CScriptJsonReport &report)
{
	params = CMaterialParams();
	params.Kind = MaterialNel;
	if (!obj.isObject())
	{
		report.Errors.push_back(std::string(ScriptJsonKey) + " is " + jsonTypeName(obj) + ", expected an object");
		return false;
	}
	bool ok = true;
	std::set<std::string> seen;
	bool versionSeen = false;
	for (uint m = 0; m < obj.members().size(); ++m)
	{
		const std::string &key = obj.members()[m].first;
		const CJsonValue &v = *obj.members()[m].second;
		if (!seen.insert(key).second)
		{
			report.Errors.push_back(key + " is given twice: remove one of them");
			ok = false;
			continue;
		}
		if (key == "version")
		{
			versionSeen = true;
			if (!v.isInt() || v.asInt() < 0 || v.asInt() > SINT64_CONSTANT(0xffffffff) || !hasParamTable((uint32)v.asInt()))
			{
				report.Errors.push_back("version is " + (v.isNumber() ? numberText(v) : std::string(jsonTypeName(v)))
				    + ", not 14 or 15, the script versions this tool knows");
				ok = false;
				continue;
			}
			params.Version = (uint32)v.asInt();
			continue;
		}
		TParamId id;
		if (!findParam(key, id))
		{
			report.UnknownKeys.push_back(key);
			continue;
		}
		const CParamInfo &r = paramInfo(id);
		if (r.Type == ParamTexMap)
		{
			ok = texMapFromJson(v, key, params.Slots[r.Slot], report) && ok;
			continue;
		}
		CParamValue value;
		std::string err;
		if (!valueFromJson(v, valueTypeOf(r.Type), value, err))
		{
			report.Errors.push_back(key + " " + err);
			ok = false;
			continue;
		}
		checkRange(key, value, r.isDropDown(), (uint)r.Items.size(), r.HasRange, r.RangeMin, r.RangeMax, report);
		setParam(params, id, value);
	}
	if (!versionSeen)
		report.MissingKeys.push_back("version");
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		if (seen.find(rows[i].Name) == seen.end())
			report.MissingKeys.push_back(rows[i].Name);
	return ok && report.Errors.empty();
}

// ---------------------------------------------------------------------------------------------
// Reverse mapping from a built material (analysis 03 section 5.2)

static CColorF colorFrom8(CRGBA c)
{
	return CColorF((float)c.R / 255.f, (float)c.G / 255.f, (float)c.B / 255.f);
}

static bool texMapFromTexture(ITexture *tex, CTextureSlot &slot, bool allowCube)
{
	if (CTextureFile *tf = dynamic_cast<CTextureFile *>(tex))
	{
		slot.Kind = TexMapBitmap;
		slot.File = tf->getFileName();
		return true;
	}
	if (CTextureMultiFile *tm = dynamic_cast<CTextureMultiFile *>(tex))
	{
		slot.Kind = TexMapMultiBitmap;
		for (uint k = 0; k < tm->getNumFileName() && k < NumMultiBitmapFiles; ++k)
			slot.MultiFiles[k] = tm->getFileName(k);
		return true;
	}
	if (allowCube)
	{
		if (CTextureCube *tc = dynamic_cast<CTextureCube *>(tex))
		{
			slot.Kind = TexMapCube;
			for (uint f = 0; f < NumCubeFaces; ++f)
			{
				CTextureFile *face = dynamic_cast<CTextureFile *>(tc->getTexture((CTextureCube::TFace)f));
				if (face) slot.CubeFiles[f] = face->getFileName();
			}
			return true;
		}
	}
	return false;
}

void importFromBuiltMaterial(const CMaterial &material, const std::string &name, CMaterialParams &params, std::vector<std::string> &undetermined)
{
	// Several NL3D getters are not const; the material is only read.
	CMaterial &m = const_cast<CMaterial &>(material);
	params = newMaterialParams(name);

	// Shader type
	sint32 shaderType = ShaderNormal;
	switch (m.getShader())
	{
	case CMaterial::Normal:
		shaderType = ShaderNormal;
		undetermined.push_back("Shaders Type: Normal as stored, but the material may have been a Water sub-material or a LightMap material");
		break;
	case CMaterial::Bump: shaderType = ShaderBump; break;
	case CMaterial::UserColor: shaderType = ShaderUserColor; break;
	case CMaterial::LightMap: shaderType = ShaderLightMap; break;
	case CMaterial::Specular: shaderType = ShaderSpecular; break;
	case CMaterial::PerPixelLighting: shaderType = ShaderPerPixelLighting; break;
	case CMaterial::PerPixelLightingNoSpec: shaderType = ShaderPerPixelLightingNoSpec; break;
	default:
		undetermined.push_back("Shaders Type: the stored shader is not one of the NeL Material's, Normal is shown");
		break;
	}
	applyShaderType(params, shaderType);
	bool lightmap = shaderType == ShaderLightMap;

	// Light
	if (lightmap)
		undetermined.push_back("Unlighted: not stored for a LightMap material, which is always unlit");
	else
		params.bUnlighted = !m.isLighted();
	params.bStainedGlassWindow = m.getStainedGlassWindow();
	if (m.isLighted())
		params.bColorVertex = m.isLightedVertexColor();
	else
		undetermined.push_back("Color Vertex: not stored for an unlit material");

	// Alpha and Z
	params.bAlphaBlend = m.getBlend();
	params.bAlphaTest = m.getAlphaTest();
	if (lightmap)
		undetermined.push_back("Blend Source, Blend Destination: not stored for a LightMap material, which always blends with Source Alpha and Inverse Source Alpha");
	else
	{
		params.iBlendSrcFunc = (sint32)m.getSrcBlend() + 1;
		params.iBlendDestFunc = (sint32)m.getDstBlend() + 1;
	}
	params.fZBias = m.getZBias();
	if (params.bAlphaBlend)
	{
		params.bForceZWrite = m.getZWrite();
		undetermined.push_back("Force No ZWrite: not stored for a material with Alpha Blend, which stores Force ZWrite only");
	}
	else
	{
		params.bForceNoZWrite = !m.getZWrite();
		undetermined.push_back("Force ZWrite: not stored for a material without Alpha Blend, which stores Force No ZWrite only");
	}
	undetermined.push_back("Alpha Vertex, Alpha Vertex Channel: part of the mesh, not stored with the material");

	// Colours (8 bits per channel)
	CRGBA diffuse = m.isLighted() ? m.getDiffuse() : m.getColor();
	params.cDiffuse = colorFrom8(diffuse);
	params.pOpacity = (float)diffuse.A / 255.f;
	params.cAmbient = colorFrom8(m.getAmbient());
	CRGBA emissive = m.getEmissive();
	if (emissive.R || emissive.G || emissive.B)
	{
		params.bUseSelfIllumColor = true;
		params.cSelfIllumColor = colorFrom8(emissive);
		undetermined.push_back("Self Illum: only the resulting color is stored, shown as Use Color with that color");
	}
	CRGBA specular = m.getSpecular();
	if (specular.R || specular.G || specular.B)
	{
		params.cSpecular = colorFrom8(specular);
		params.pSpecularLevel = 1.f;
		undetermined.push_back("Specular, Level: only their product is stored, shown as that color at level 100");
	}
	else
	{
		params.pSpecularLevel = 0.f;
	}
	float shininess = m.getShininess();
	if (shininess > 0.f)
		params.pGlossiness = (float)(log(shininess / 4.0) / log(2.0) / 10.0);
	if (shaderType == ShaderUserColor)
		params.cUserColor = colorFrom8(m.getUserColor());
	else
		undetermined.push_back("User Color: only stored for a UserColor material");
	params.bTwoSided = m.getDoubleSided();

	// Textures
	uint stageCount = materialStageCount(shaderType);
	bool anyUserTexMat = false;
	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
	{
		CTextureSlot &slot = params.Slots[i];
		slot.Enabled = false;
		ITexture *stageTex = i < stageCount ? m.getTexture((uint8)i) : nullptr;
		if (!stageTex) continue;
		ITexture *tex = stageTex;
		bool specularCube = shaderType == ShaderSpecular && i == 1;
		if (specularCube)
		{
			// The builder copies the specular map onto the six faces of a cube (the wrap is the cube's)
			CTextureCube *tc = dynamic_cast<CTextureCube *>(stageTex);
			if (tc && tc->getTexture(CTextureCube::positive_x))
				tex = tc->getTexture(CTextureCube::positive_x);
		}
		if (!texMapFromTexture(tex, slot, !specularCube))
		{
			undetermined.push_back(std::string("a stored texture of the kind ") + tex->getClassName() + " is not one a texture slot of the NeL Material holds: the slot is left empty");
			continue;
		}
		slot.Enabled = true;
		slot.WrapU = stageTex->getWrapS() == ITexture::Repeat;
		slot.WrapV = stageTex->getWrapT() == ITexture::Repeat;
		if (!specularCube)
			slot.TexGen = m.getTexCoordGen(i);
		if (m.isUserTexMatEnabled(i))
		{
			// The inverse of the placement matrix with its U and V angles at 0: the NeL matrix back in
			// the modelling program's convention (the V flip undoes itself), then the tiling, the W
			// angle and the offset from its rows. CMaterial::decompUserTexMat is the runtime's
			// decomposition, which is not that inverse.
			anyUserTexMat = true;
			NLMISC::CMatrix convert;
			convert.setRot(CVector::I, -CVector::J, CVector::K);
			convert.setPos(CVector::J);
			NLMISC::CMatrix d = convert * m.getUserTexMat(i) * convert;
			CVector ri = d.getI(), rj = d.getJ(), rp = d.getPos();
			// (placementMatrix: uv' = (uv - offset - middle) * turn * tiling + middle, so the rows of the matrix are
			// those of the turn with U scaled by the U tiling and V by the V tiling)
			const float uTiling = sqrtf(ri.x * ri.x + rj.x * rj.x), vTiling = sqrtf(ri.y * ri.y + rj.y * rj.y);
			slot.UTiling = uTiling;
			slot.VTiling = vTiling;
			slot.WAngle = uTiling > 0.f && vTiling > 0.f ? atan2f(ri.y / vTiling, ri.x / uTiling) : 0.f;
			// the offset: the point that the matrix sends to the middle of the map, less the middle
			const float det = ri.x * rj.y - ri.y * rj.x;
			if (det != 0.f)
			{
				const float qx = 0.5f - rp.x, qy = 0.5f - rp.y;
				slot.UOffset = (qx * rj.y - qy * rj.x) / det - 0.5f;
				slot.VOffset = (qy * ri.x - qx * ri.y) / det - 0.5f;
			}
			else
			{
				// A matrix without an inverse puts the whole map on a line or a point (a tiling of 0, or U and V along
				// one line): no offset gives it, and a placement built from what is shown here is not this matrix. The
				// W angle is read from the matrix unless a tiling is 0
				const bool noAngle = uTiling == 0.f || vTiling == 0.f;
				std::string text = "Texture " + NLMISC::toString(i + 1) + " placement: the stored texture matrix has no inverse";
				if (uTiling == 0.f && vTiling == 0.f)
					text += " (its U and V tilings are 0)";
				else if (noAngle)
					text += uTiling == 0.f ? " (its U tiling is 0)" : " (its V tiling is 0)";
				text += noAngle ? ": its offset and W angle cannot be read from it and are shown as 0" : ": its offset cannot be read from it and is shown as 0";
				text += ", so the material built from these values has another texture matrix";
				undetermined.push_back(text);
			}
			char buf[96];
			snprintf(buf, sizeof(buf), "Texture %u placement: the U and V angles are shown as 0, a negative tiling as positive", i + 1);
			undetermined.push_back(buf);
		}
		else
		{
			char buf[96];
			snprintf(buf, sizeof(buf), "Texture %u placement: offset, tiling and angles are only stored with Export texture matrix", i + 1);
			undetermined.push_back(buf);
		}
	}
	params.bExportTextureMatrix = anyUserTexMat;
	undetermined.push_back("Map Channel, Crop and the U and V angles of the textures: part of the mesh UVs, not stored with the material");
	undetermined.push_back("Map names and texture folders: only the file names of the textures are stored");

	// Combiner (Normal shader only)
	if (shaderType == ShaderNormal)
	{
		bool texAddr = (m.getFlags() & IDRV_MAT_TEX_ADDR) != 0;
		for (uint s = 0; s < NumStages; ++s)
		{
			CStageParams &st = params.Stages[s];
			const CMaterial::CTexEnv &env = m._TexEnvs[s];
			sint32 op = (sint32)env.Env.OpRGB;
			if (op <= CMaterial::AddSigned) st.iRgbOperation = op + 1;
			else if (op == CMaterial::Mad) st.iRgbOperation = 6;
			else if (op >= CMaterial::InterpolateTexture && op <= CMaterial::InterpolateConstant)
			{
				st.iRgbOperation = 5;
				st.iRgbBlendSource = op - 3;
			}
			st.iRgbArg0 = (sint32)env.Env.SrcArg0RGB + 1;
			st.iRgbArg0Operand = (sint32)env.Env.OpArg0RGB + 1;
			st.iRgbArg1 = env.Env.SrcArg1RGB == CMaterial::Texture ? 4 : (sint32)env.Env.SrcArg1RGB;
			st.iRgbArg1Operand = (sint32)env.Env.OpArg1RGB + 1;
			st.iRgbArg2 = env.Env.SrcArg2RGB == CMaterial::Texture ? 4 : (sint32)env.Env.SrcArg2RGB;
			st.iRgbArg2Operand = (sint32)env.Env.OpArg2RGB + 1;
			op = (sint32)env.Env.OpAlpha;
			if (op <= CMaterial::AddSigned) st.iAlphaOperation = op + 1;
			else if (op == CMaterial::Mad) st.iAlphaOperation = 6;
			else if (op >= CMaterial::InterpolateTexture && op <= CMaterial::InterpolateConstant)
			{
				st.iAlphaOperation = 5;
				st.iAlphaBlendSource = op - 3;
			}
			st.iAlphaArg0 = (sint32)env.Env.SrcArg0Alpha + 1;
			st.iAlphaArg0Operand = (sint32)env.Env.OpArg0Alpha + 1;
			st.iAlphaArg1 = env.Env.SrcArg1Alpha == CMaterial::Texture ? 4 : (sint32)env.Env.SrcArg1Alpha;
			st.iAlphaArg1Operand = (sint32)env.Env.OpArg1Alpha + 1;
			st.iAlphaArg2 = env.Env.SrcArg2Alpha == CMaterial::Texture ? 4 : (sint32)env.Env.SrcArg2Alpha;
			st.iAlphaArg2Operand = (sint32)env.Env.OpArg2Alpha + 1;
			st.cConstant = colorFrom8(env.ConstantColor);
			st.iConstantAlpha = env.ConstantColor.A;
			st.iTextureShader = texAddr ? (sint32)m._TexAddrMode[s] + 2 : 1;
		}
		undetermined.push_back("Blend Source of the NeL Slots: only stored when the Operation is Alpha Blend");
		if (texAddr)
			undetermined.push_back("Texture Shader: a NeL Slot on Disable is stored as TextureOff when another slot has a texture shader");
	}
	else
	{
		undetermined.push_back("NeL Slot 1 to 4: only stored for a Normal material");
	}

	undetermined.push_back("Lightmap Texture Channel: part of the mesh, not stored with the material");
	undetermined.push_back("Water: the water parameters are stored with the water shape, not with the material");
	undetermined.push_back("Setup Stage: not exported");
}

} /* namespace NLMTL */

/* end of file */
