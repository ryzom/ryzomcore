/**
 * \file gltf_material.cpp
 * \brief See gltf_material.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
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

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "gltf_material.h"

#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "hex_blob.h"
#include "json_checks.h"

using namespace NLMISC;
using namespace NL3D;

namespace NLGLTF {

// ---------------------------------------------------------------------------------------------
// Small helpers

static std::string rgbaToHex(CRGBA c)
{
	char buf[12];
	snprintf(buf, sizeof(buf), "%02x%02x%02x%02x", c.R, c.G, c.B, c.A);
	return buf;
}

static bool hexToRgba(const std::string &s, CRGBA &out)
{
	if (s.size() != 8) return false;
	unsigned v[4];
	for (int i = 0; i < 4; ++i)
	{
		unsigned x = 0;
		for (int k = 0; k < 2; ++k)
		{
			char h = s[i * 2 + k];
			x <<= 4;
			if (h >= '0' && h <= '9') x |= (unsigned)(h - '0');
			else if (h >= 'a' && h <= 'f') x |= (unsigned)(h - 'a' + 10);
			else if (h >= 'A' && h <= 'F') x |= (unsigned)(h - 'A' + 10);
			else return false;
		}
		v[i] = x;
	}
	out.set((uint8)v[0], (uint8)v[1], (uint8)v[2], (uint8)v[3]);
	return true;
}

// Canonical CTexEnv packing, independent of the compiler's bitfield layout. LSB upward:
// OpRGB(4) SrcArg0RGB(2) OpArg0RGB(2) SrcArg1RGB(2) OpArg1RGB(2) SrcArg2RGB(2) OpArg2RGB(2)
// OpAlpha(4) SrcArg0Alpha(2) OpArg0Alpha(2) SrcArg1Alpha(2) OpArg1Alpha(2) SrcArg2Alpha(2)
// OpArg2Alpha(2) — 32 bits total.
static uint32 packTexEnv(const CMaterial::CTexEnv &e)
{
	uint32 v = 0;
	uint shift = 0;
	v |= (e.Env.OpRGB & 0xF) << shift; shift += 4;
	v |= (e.Env.SrcArg0RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg0RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.SrcArg1RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg1RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.SrcArg2RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg2RGB & 0x3) << shift; shift += 2;
	v |= (e.Env.OpAlpha & 0xF) << shift; shift += 4;
	v |= (e.Env.SrcArg0Alpha & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg0Alpha & 0x3) << shift; shift += 2;
	v |= (e.Env.SrcArg1Alpha & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg1Alpha & 0x3) << shift; shift += 2;
	v |= (e.Env.SrcArg2Alpha & 0x3) << shift; shift += 2;
	v |= (e.Env.OpArg2Alpha & 0x3) << shift; shift += 2;
	return v;
}

static void unpackTexEnv(uint32 v, CMaterial::CTexEnv &e)
{
	uint shift = 0;
	e.Env.OpRGB = (v >> shift) & 0xF; shift += 4;
	e.Env.SrcArg0RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg0RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.SrcArg1RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg1RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.SrcArg2RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg2RGB = (v >> shift) & 0x3; shift += 2;
	e.Env.OpAlpha = (v >> shift) & 0xF; shift += 4;
	e.Env.SrcArg0Alpha = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg0Alpha = (v >> shift) & 0x3; shift += 2;
	e.Env.SrcArg1Alpha = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg1Alpha = (v >> shift) & 0x3; shift += 2;
	e.Env.SrcArg2Alpha = (v >> shift) & 0x3; shift += 2;
	e.Env.OpArg2Alpha = (v >> shift) & 0x3; shift += 2;
}

static uint32 defaultTexEnvPacked()
{
	CMaterial::CTexEnv def; // ctor = setDefault()
	return packTexEnv(def);
}

// ---------------------------------------------------------------------------------------------
// Texture descriptors. Key prefix is "nel_tex<i>_" (or "nel_tex<i>_cube_" for the cube's inner
// texture descriptor, "nel_tex<i>_face<f>_" for each face of a cube of six textures).

static void textureBaseToExtras(const ITexture &tex, CJsonValue &extras, const std::string &prefix)
{
	// ITexture base state, serialized subset (upload format, wraps, filters, grayscale-as-alpha)
	extras.setInt((prefix + "upload").c_str(), (sint64)tex.getUploadFormat());
	extras.setInt((prefix + "wrap_s").c_str(), (sint64)tex.getWrapS());
	extras.setInt((prefix + "wrap_t").c_str(), (sint64)tex.getWrapT());
	extras.setInt((prefix + "min_filter").c_str(), (sint64)tex.getMinFilter());
	extras.setInt((prefix + "mag_filter").c_str(), (sint64)tex.getMagFilter());
	extras.setBool((prefix + "gray_alpha").c_str(), tex.isGrayscaleAsAlpha());
}

// The limit of a member that is a value of an enumeration of the engine with count values
static std::string enumLimit(const char *what, int count)
{
	return NLMISC::toString("it is one of the %d %s, from 0 to %d", count, what, count - 1);
}

static bool textureBaseFromExtras(ITexture &tex, const CJsonValue &extras, const std::string &prefix, CJsonChecks &checks)
{
	sint64 upload = ITexture::Auto, wrapS = ITexture::Repeat, wrapT = ITexture::Repeat, mag = ITexture::Linear, min = ITexture::LinearMipMapLinear;
	bool grayAlpha = true;
	if (!checks.integer(&extras, "", (prefix + "upload").c_str(), 0, ITexture::UploadFormatCount - 1, upload, false,
	        enumLimit("upload formats of a texture", ITexture::UploadFormatCount))
	    || !checks.integer(&extras, "", (prefix + "wrap_s").c_str(), 0, ITexture::WrapModeCount - 1, wrapS, false,
	        enumLimit("wrap modes of a texture", ITexture::WrapModeCount))
	    || !checks.integer(&extras, "", (prefix + "wrap_t").c_str(), 0, ITexture::WrapModeCount - 1, wrapT, false,
	        enumLimit("wrap modes of a texture", ITexture::WrapModeCount))
	    || !checks.integer(&extras, "", (prefix + "mag_filter").c_str(), 0, ITexture::MagFilterCount - 1, mag, false,
	        enumLimit("magnification filters of a texture", ITexture::MagFilterCount))
	    || !checks.integer(&extras, "", (prefix + "min_filter").c_str(), 0, ITexture::MinFilterCount - 1, min, false,
	        enumLimit("minification filters of a texture", ITexture::MinFilterCount))
	    || !checks.boolean(&extras, "", (prefix + "gray_alpha").c_str(), grayAlpha))
		return false;
	tex.setUploadFormat((ITexture::TUploadFormat)upload);
	tex.setWrapS((ITexture::TWrapMode)wrapS);
	tex.setWrapT((ITexture::TWrapMode)wrapT);
	tex.setFilterMode((ITexture::TMagFilter)mag, (ITexture::TMinFilter)min);
	tex.loadGrayscaleAsAlpha(grayAlpha);
	return true;
}

// The inner (non-cube) texture: CTextureFile or CTextureMultiFile.
static bool flatTextureToExtras(const ITexture *tex, CJsonValue &extras, const std::string &prefix,
                                std::string *err)
{
	if (const CTextureFile *tf = dynamic_cast<const CTextureFile *>(tex))
	{
		extras.setString((prefix + "class").c_str(), "file");
		extras.setString((prefix + "file").c_str(), tf->getFileName());
		extras.setBool((prefix + "degrade").c_str(), tf->allowDegradation());
		return true;
	}
	if (const CTextureMultiFile *tm = dynamic_cast<const CTextureMultiFile *>(tex))
	{
		extras.setString((prefix + "class").c_str(), "multi");
		CJsonValue *files = extras.setArray((prefix + "files").c_str());
		for (uint i = 0; i < tm->getNumFileName(); ++i)
			files->pushString(tm->getFileName(i));
		// _CurrSelectedTexture serializes; default ctor value 0
		extras.setInt((prefix + "sel").c_str(), 0);
		return true;
	}
	if (err) *err = "unsupported texture class " + std::string(const_cast<ITexture *>(tex)->getClassName());
	return false;
}

static ITexture *flatTextureFromExtras(const CJsonValue &extras, const std::string &prefix, CJsonChecks &checks)
{
	// (the class of a texture is there: the class of the texture itself, or that of the texture of a cube, which the
	// converter writes with it)
	std::string cls;
	if (!checks.text(&extras, "", (prefix + "class").c_str(), cls, true))
		return nullptr;
	if (cls == "file")
	{
		std::string file;
		bool degrade = true;
		if (!checks.text(&extras, "", (prefix + "file").c_str(), file) || !checks.boolean(&extras, "", (prefix + "degrade").c_str(), degrade))
			return nullptr;
		CTextureFile *tf = new CTextureFile;
		tf->setFileName(file);
		tf->setAllowDegradation(degrade);
		return tf;
	}
	if (cls == "multi")
	{
		const std::string key = prefix + "files";
		const CJsonValue *files = checks.array(&extras, "", key.c_str(), false);
		if (!checks.ok())
			return nullptr;
		std::vector<std::string> names(files ? files->size() : 0);
		for (size_t i = 0; i < names.size(); ++i)
			if (!checks.textAt(*files, key, i, names[i]))
				return nullptr;
		CTextureMultiFile *tm = new CTextureMultiFile((uint)names.size());
		for (uint i = 0; i < (uint)names.size(); ++i)
			tm->setFileName(i, names[i].c_str());
		return tm;
	}
	checks.fail(prefix + "class", *extras.get((prefix + "class").c_str()),
	    "the class of a texture is 'file' or 'multi' (of a stage also 'cube' or 'cube_faces', of a face of a cube also 'none')");
	return nullptr;
}

// The keys of a face of a cube as text, the texture and the state of its base, for the comparison of the faces; false
// (with *err) for a texture the codec does not write
static bool faceKeysText(const ITexture *face, std::string &text, std::string *err)
{
	CJsonValue keys(CJsonValue::Object);
	if (!flatTextureToExtras(face, keys, "", err))
		return false;
	textureBaseToExtras(*face, keys, "");
	keys.write(text);
	return true;
}

static bool textureToExtras(const ITexture *tex, CJsonValue &extras, const std::string &prefix,
                            std::string *err)
{
	if (const CTextureCube *tc = dynamic_cast<const CTextureCube *>(tex))
	{
		// The cube of the specular shader's stage 1 holds six copies of one texture (buildATexture copies its 2D
		// texture onto the faces): the class "cube", and that texture once under "cube_". A cube of six bitmaps (a
		// Reflect/Refract texmap) holds a texture of its own on each face, or none: the class "cube_faces", and each
		// face under "face<f>_" (f in the order of CTextureCube::TFace), the class "none" for a face without a texture.
		CTextureCube *ncc = const_cast<CTextureCube *>(tc);
		bool oneTexture = true;
		std::string text0;
		for (uint i = 0; i < 6 && oneTexture; ++i)
		{
			const ITexture *fi = ncc->getTexture((CTextureCube::TFace)i);
			std::string text;
			if (!fi)
				oneTexture = false;
			else if (!faceKeysText(fi, text, err))
				return false;
			else if (i == 0)
				text0 = text;
			else if (text != text0)
				oneTexture = false;
		}
		if (oneTexture)
		{
			const ITexture *face0 = ncc->getTexture((CTextureCube::TFace)0);
			extras.setString((prefix + "class").c_str(), "cube");
			if (!flatTextureToExtras(face0, extras, prefix + "cube_", err))
				return false;
			textureBaseToExtras(*face0, extras, prefix + "cube_");
			textureBaseToExtras(*tex, extras, prefix);
			return true;
		}
		extras.setString((prefix + "class").c_str(), "cube_faces");
		for (uint i = 0; i < 6; ++i)
		{
			const std::string facePrefix = prefix + NLMISC::toString("face%u_", i);
			const ITexture *fi = ncc->getTexture((CTextureCube::TFace)i);
			if (!fi)
			{
				extras.setString((facePrefix + "class").c_str(), "none");
				continue;
			}
			if (!flatTextureToExtras(fi, extras, facePrefix, err))
				return false;
			textureBaseToExtras(*fi, extras, facePrefix);
		}
		textureBaseToExtras(*tex, extras, prefix);
		return true;
	}
	if (!flatTextureToExtras(tex, extras, prefix, err))
		return false;
	textureBaseToExtras(*tex, extras, prefix);
	return true;
}

static ITexture *textureFromExtras(const CJsonValue &extras, const std::string &prefix, CJsonChecks &checks)
{
	std::string cls;
	if (!checks.text(&extras, "", (prefix + "class").c_str(), cls) || cls.empty())
		return nullptr;
	if (cls == "cube")
	{
		// Rebuild the source texture, then duplicate into the 6 faces in the same face order
		// buildATexture uses (positive_z, negative_z, negative_x, positive_x, positive_y,
		// negative_y — but since all faces are copies of one texture, order only matters for
		// the serialPolyPtr id sequence, which follows the _Textures array order regardless).
		ITexture *src = flatTextureFromExtras(extras, prefix + "cube_", checks);
		if (!src) return nullptr;
		if (!textureBaseFromExtras(*src, extras, prefix + "cube_", checks))
		{
			delete src;
			return nullptr;
		}
		CTextureCube *cube = new CTextureCube;
		for (uint i = 0; i < 6; ++i)
		{
			ITexture *copy;
			if (CTextureMultiFile *tm = dynamic_cast<CTextureMultiFile *>(src))
				copy = new CTextureMultiFile(*tm);
			else
				copy = new CTextureFile(*static_cast<CTextureFile *>(src));
			cube->setTexture((CTextureCube::TFace)i, copy);
		}
		delete src;
		if (!textureBaseFromExtras(*cube, extras, prefix, checks))
		{
			delete cube;
			return nullptr;
		}
		return cube;
	}
	if (cls == "cube_faces")
	{
		// Each face its own texture, or none
		CTextureCube *cube = new CTextureCube;
		for (uint i = 0; i < 6; ++i)
		{
			const std::string facePrefix = prefix + NLMISC::toString("face%u_", i);
			std::string faceClass;
			if (!checks.text(&extras, "", (facePrefix + "class").c_str(), faceClass, true))
			{
				delete cube;
				return nullptr;
			}
			if (faceClass == "none")
				continue;
			ITexture *face = flatTextureFromExtras(extras, facePrefix, checks);
			if (!face || !textureBaseFromExtras(*face, extras, facePrefix, checks))
			{
				delete face;
				delete cube;
				return nullptr;
			}
			cube->setTexture((CTextureCube::TFace)i, face);
		}
		if (!textureBaseFromExtras(*cube, extras, prefix, checks))
		{
			delete cube;
			return nullptr;
		}
		return cube;
	}
	ITexture *tex = flatTextureFromExtras(extras, prefix, checks);
	if (!tex) return nullptr;
	if (!textureBaseFromExtras(*tex, extras, prefix, checks))
	{
		delete tex;
		return nullptr;
	}
	return tex;
}

// Keys of a stage that describe its texture rather than the stage (texgen, environment, user
// texture matrix and addressing mode belong to the stage).
static bool isStageTextureKey(const std::string &suffix)
{
	return suffix != "gen" && suffix != "gen_mode" && suffix != "env" && suffix != "env_color" && suffix != "usermat"
	    && suffix != "usermat_blob" && suffix != "addr";
}

// Do two stages carry the same texture keys with the same values?
static bool sameStageTexture(const CJsonValue &extras, const std::string &prefixA, const std::string &prefixB)
{
	const std::vector<std::pair<std::string, CJsonValue *> > &members = extras.members();
	uint countA = 0, countB = 0;
	for (size_t m = 0; m < members.size(); ++m)
	{
		const std::string &key = members[m].first;
		if (key.compare(0, prefixA.size(), prefixA) == 0 && isStageTextureKey(key.substr(prefixA.size())))
			++countA;
		if (key.compare(0, prefixB.size(), prefixB) != 0) continue;
		std::string suffix = key.substr(prefixB.size());
		if (!isStageTextureKey(suffix)) continue;
		++countB;
		const CJsonValue *a = extras.get((prefixA + suffix).c_str());
		if (!a) return false;
		std::string va, vb;
		a->write(va);
		members[m].second->write(vb);
		if (va != vb) return false;
	}
	return countA == countB;
}

// ---------------------------------------------------------------------------------------------

bool materialToExtras(const CMaterial &mat, CJsonValue &extras, std::string *err)
{
	CMaterial &m = const_cast<CMaterial &>(mat); // several getters are non-const

	if (!m._LightMaps.empty())
	{
		if (err) *err = "material carries lightmaps (out of codec scope; 1_export is unmapped)";
		return false;
	}

	extras.setInt("nel_mtl", 1); // codec schema version
	extras.setInt("nel_flags", (sint64)m.getFlags()); // verification dword
	extras.setBool("nel_lighted", m.isLighted());
	extras.setInt("nel_shader", (sint64)m.getShader());
	extras.setBool("nel_blend", m.getBlend());
	extras.setInt("nel_src_blend", (sint64)m.getSrcBlend());
	extras.setInt("nel_dst_blend", (sint64)m.getDstBlend());
	extras.setBool("nel_alpha_test", m.getAlphaTest());
	extras.setDouble("nel_alpha_test_thr", m.getAlphaTestThreshold());
	extras.setBool("nel_zwrite", m.getZWrite());
	extras.setInt("nel_zfunc", (sint64)m.getZFunc());
	extras.setDouble("nel_zbias", m.getZBias());
	extras.setString("nel_color", rgbaToHex(m.getColor()));
	extras.setString("nel_emissive", rgbaToHex(m.getEmissive()));
	extras.setString("nel_ambient", rgbaToHex(m.getAmbient()));
	extras.setString("nel_diffuse", rgbaToHex(m.getDiffuse()));
	extras.setString("nel_specular", rgbaToHex(m.getSpecular()));
	extras.setDouble("nel_shininess", m.getShininess());
	extras.setBool("nel_double_sided", m.getDoubleSided());
	extras.setBool("nel_lighted_vcolor", m.isLightedVertexColor());
	extras.setBool("nel_stained_glass", m.getStainedGlassWindow());

	bool texAddr = false;
	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
	{
		char prefixBuf[24];
		snprintf(prefixBuf, sizeof(prefixBuf), "nel_tex%u_", i);
		std::string prefix = prefixBuf;

		ITexture *tex = m.getTexture((uint8)i);
		if (tex)
		{
			if (!textureToExtras(tex, extras, prefix, err))
				return false;
		}

		// TexCoordGen + mode (only meaningful with a texture, but flags are per-stage)
		if (m.getTexCoordGen(i))
		{
			extras.setBool((prefix + "gen").c_str(), true);
			extras.setInt((prefix + "gen_mode").c_str(), (sint64)m.getTexCoordGenMode(i));
		}

		// TexEnv, when not default
		uint32 env = packTexEnv(m._TexEnvs[i]);
		CRGBA envColor = m._TexEnvs[i].ConstantColor;
		if (env != defaultTexEnvPacked() || envColor != CRGBA(255, 255, 255, 255))
		{
			extras.setInt((prefix + "env").c_str(), (sint64)env);
			extras.setString((prefix + "env_color").c_str(), rgbaToHex(envColor));
		}

		// User texture matrix: friendly floats + the exact CMatrix serial stream (StateBit-
		// conditional layout — the blob is what reproduces the .shape bytes; the floats are the
		// artist-visible view).
		if (m.isUserTexMatEnabled(i))
		{
			const NLMISC::CMatrix &um = m.getUserTexMat(i);
			CJsonValue *arr = extras.setArray((prefix + "usermat").c_str());
			const float *mm = um.get();
			for (uint k = 0; k < 16; ++k)
				arr->pushDouble(mm[k]);
			CMemStream ms;
			nlassert(!ms.isReading());
			const_cast<NLMISC::CMatrix &>(um).serial(ms);
			extras.setString((prefix + "usermat_blob").c_str(),
			                 bytesToHex(ms.buffer(), ms.length()));
		}

		if (m.getFlags() & IDRV_MAT_TEX_ADDR)
		{
			extras.setInt((prefix + "addr").c_str(), (sint64)m._TexAddrMode[i]);
			texAddr = true;
		}
	}
	(void)texAddr;

	return true;
}

// A color of the codec, 8 hexadecimal digits: the color when the member is one, unchanged when absent
static bool readColor(const CJsonValue &extras, const std::string &key, CRGBA &color, CJsonChecks &checks)
{
	std::string hex;
	if (!checks.text(&extras, "", key.c_str(), hex))
		return false;
	const CJsonValue *v = extras.get(key.c_str());
	if (v && !hexToRgba(hex, color))
		return checks.fail(key, *v, "a color is 8 hexadecimal digits (red, green, blue, alpha)");
	return true;
}

// The material of the keys, each checked where it is read (the place of a problem is the key)
static bool decodeMaterial(const CJsonValue &extras, CMaterial &mat, CJsonChecks &checks)
{
	sint64 version = 0;
	if (!checks.integer(&extras, "", "nel_mtl", 1, 1, version, true, "this reader reads the version 1 of the NeL data of a material"))
		return false;

	// The setter sequence mirrors material_build's reachable state space; order matters
	// (setShader resets textures, init* resets everything).
	bool lighted = false;
	sint64 shader = CMaterial::Normal;
	if (!checks.boolean(&extras, "", "nel_lighted", lighted)
	    || !checks.integer(&extras, "", "nel_shader", 0, CMaterial::shaderCount - 1, shader, false, enumLimit("shaders of a material", CMaterial::shaderCount)))
		return false;
	if (lighted)
		mat.initLighted();
	else
		mat.initUnlit();
	mat.setShader((CMaterial::TShader)shader);

	// Textures
	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
	{
		char prefixBuf[24];
		snprintf(prefixBuf, sizeof(prefixBuf), "nel_tex%u_", i);
		std::string prefix = prefixBuf;

		std::string cls;
		if (!checks.text(&extras, "", (prefix + "class").c_str(), cls))
			return false;
		if (!cls.empty())
		{
			if (i == 1 && mat.getShader() == CMaterial::UserColor)
			{
				// NL3D sets the stage 0 texture of a UserColor material into stages 0 and 1 and
				// refuses a stage 1 texture of its own, so the encoder writes the mirrored copy:
				// it must repeat stage 0, and stage 0 already set it.
				if (!sameStageTexture(extras, "nel_tex0_", prefix))
					return checks.fail("UserColor material whose stage 1 texture (" + prefix + "*) differs from stage 0: NL3D uses the stage 0 texture on both");
			}
			else if (i > 0 && (mat.getShader() == CMaterial::UserColor || mat.getShader() == CMaterial::LightMap))
			{
				// (NL3D takes no texture of its own past stage 0 for these two shaders)
				return checks.fail(prefix + "class", *extras.get((prefix + "class").c_str()),
				    mat.getShader() == CMaterial::UserColor ? "a material of the shader UserColor has a texture in stage 0 alone (stage 1 repeats it)"
				                                            : "a material of the shader LightMap has a texture in stage 0 alone");
			}
			else
			{
				ITexture *tex = textureFromExtras(extras, prefix, checks);
				if (!tex)
					return false;
				mat.setTexture((uint8)i, tex);
			}
		}

		bool gen = false;
		if (!checks.boolean(&extras, "", (prefix + "gen").c_str(), gen))
			return false;
		if (gen)
		{
			sint64 mode = CMaterial::TexCoordGenReflect;
			if (!checks.integer(&extras, "", (prefix + "gen_mode").c_str(), 0, CMaterial::numTexCoordGenMode - 1, mode, false,
			        enumLimit("generation modes of texture coordinates", CMaterial::numTexCoordGenMode)))
				return false;
			mat.setTexCoordGen(i, true);
			mat.setTexCoordGenMode(i, (CMaterial::TTexCoordGenMode)mode);
		}

		const std::string envKey = prefix + "env";
		const CJsonValue *env = extras.get(envKey.c_str());
		if (env)
		{
			sint64 packed = 0;
			if (!checks.integer(&extras, "", envKey.c_str(), 0, 0xFFFFFFFF, packed, false,
			        "it is the packed environment of a stage, a whole number from 0 to 4294967295"))
				return false;
			// (the operators of the color and of the alpha: 4 bits each, of the operators of a stage)
			const uint32 opRgb = (uint32)packed & 0xF, opAlpha = ((uint32)packed >> 16) & 0xF;
			if (opRgb >= (uint32)CMaterial::TexOperatorCount || opAlpha >= (uint32)CMaterial::TexOperatorCount)
				return checks.fail(envKey, *env,
				    NLMISC::toString("its operators of the color (bits 0 to 3) and of the alpha (bits 16 to 19) are %u and %u: a stage has %d operators, from 0 to %d",
				        opRgb, opAlpha, (int)CMaterial::TexOperatorCount, (int)CMaterial::TexOperatorCount - 1));
			unpackTexEnv((uint32)packed, mat._TexEnvs[i]);
			CRGBA envColor(255, 255, 255, 255);
			if (!readColor(extras, prefix + "env_color", envColor, checks))
				return false;
			mat._TexEnvs[i].ConstantColor = envColor;
		}

		const std::string blobKey = prefix + "usermat_blob";
		std::string blob;
		if (!checks.text(&extras, "", blobKey.c_str(), blob))
			return false;
		if (!blob.empty())
		{
			std::vector<uint8> bytes;
			if (!hexToBytes(blob, bytes) || bytes.empty())
				return checks.fail(blobKey, *extras.get(blobKey.c_str()), "it is the bytes of a matrix in hexadecimal digits");
			// (the bytes are one matrix as CMatrix::serial writes it, and nothing more)
			NLMISC::CMatrix um;
			bool read = false;
			try
			{
				CMemStream ms(true); // input stream
				ms.fill(&bytes[0], (uint32)bytes.size());
				um.serial(ms);
				read = ms.getPos() == (sint32)bytes.size();
			}
			catch (const NLMISC::EStream &)
			{
			}
			if (!read)
				return checks.fail(NLMISC::toString("%s holds %u bytes, which are not one matrix as NeL writes it", blobKey.c_str(), (uint)bytes.size()));
			mat.enableUserTexMat(i, true);
			mat.setUserTexMat(i, um);
		}

		const std::string addrKey = prefix + "addr";
		if (extras.get(addrKey.c_str()))
		{
			sint64 mode = 0;
			if (!checks.integer(&extras, "", addrKey.c_str(), 0, CMaterial::TexAddrCount - 1, mode, false,
			        enumLimit("addressing modes of a texture", CMaterial::TexAddrCount)))
				return false;
			if (!(mat.getFlags() & IDRV_MAT_TEX_ADDR))
				mat.enableTexAddrMode(true);
			mat.setTexAddressingMode((uint8)i, (CMaterial::TTexAddressingMode)mode);
		}
	}

	// Blend / alpha / z, colors
	bool blend = false, alphaTest = false, zwrite = true, doubleSided = false, lightedVertexColor = false, stainedGlass = false;
	sint64 srcBlend = CMaterial::srcalpha, dstBlend = CMaterial::invsrcalpha, zfunc = CMaterial::lessequal;
	double alphaTestThreshold = 0.5, zbias = 0.0, shininess = 0.0;
	CRGBA color(255, 255, 255, 255), emissive(0, 0, 0, 255), ambient(0, 0, 0, 255), diffuse(255, 255, 255, 255), specular(0, 0, 0, 255);
	if (!checks.boolean(&extras, "", "nel_blend", blend)
	    || !checks.integer(&extras, "", "nel_src_blend", 0, CMaterial::blendCount - 1, srcBlend, false, enumLimit("blend factors", CMaterial::blendCount))
	    || !checks.integer(&extras, "", "nel_dst_blend", 0, CMaterial::blendCount - 1, dstBlend, false, enumLimit("blend factors", CMaterial::blendCount))
	    || !checks.boolean(&extras, "", "nel_alpha_test", alphaTest) || !checks.number(&extras, "", "nel_alpha_test_thr", alphaTestThreshold)
	    || !checks.boolean(&extras, "", "nel_zwrite", zwrite)
	    || !checks.integer(&extras, "", "nel_zfunc", 0, CMaterial::zfuncCount - 1, zfunc, false, enumLimit("depth tests", CMaterial::zfuncCount))
	    || !checks.number(&extras, "", "nel_zbias", zbias) || !readColor(extras, "nel_color", color, checks) || !readColor(extras, "nel_emissive", emissive, checks)
	    || !readColor(extras, "nel_ambient", ambient, checks) || !readColor(extras, "nel_diffuse", diffuse, checks)
	    || !readColor(extras, "nel_specular", specular, checks) || !checks.number(&extras, "", "nel_shininess", shininess)
	    || !checks.boolean(&extras, "", "nel_double_sided", doubleSided) || !checks.boolean(&extras, "", "nel_lighted_vcolor", lightedVertexColor)
	    || !checks.boolean(&extras, "", "nel_stained_glass", stainedGlass))
		return false;
	mat.setBlend(blend);
	mat.setSrcBlend((CMaterial::TBlend)srcBlend);
	mat.setDstBlend((CMaterial::TBlend)dstBlend);
	mat.setAlphaTest(alphaTest);
	mat.setAlphaTestThreshold((float)alphaTestThreshold);
	mat.setZWrite(zwrite);
	mat.setZFunc((CMaterial::ZFunc)zfunc);
	mat.setZBias((float)zbias);
	mat.setColor(color);
	mat.setEmissive(emissive);
	mat.setAmbient(ambient);
	// setDiffuse keeps the current opacity (A rides setOpacity in the NL3D API)
	mat.setDiffuse(diffuse);
	mat.setOpacity(diffuse.A);
	mat.setSpecular(specular);
	mat.setShininess((float)shininess);
	mat.setDoubleSided(doubleSided);
	mat.setLightedVertexColor(lightedVertexColor);
	mat.setStainedGlassWindow(stainedGlass);

	// Verification: the reconstructed flag dword must equal what the writer saw. A mismatch
	// means the codec's field set has a gap (or the extras were hand-edited inconsistently).
	sint64 expected = -1;
	if (!checks.integer(&extras, "", "nel_flags", 0, 0xFFFFFFFF, expected, false, "it is the flags of a material, a whole number from 0 to 4294967295"))
		return false;
	if (expected >= 0 && (uint32)expected != mat.getFlags())
		return checks.fail(NLMISC::toString("flag mismatch: reconstructed 0x%08x, expected 0x%08x", mat.getFlags(), (uint32)expected));
	return true;
}

bool materialFromExtras(const CJsonValue &extras, CMaterial &mat, std::string *err)
{
	CJsonChecks checks;
	if (decodeMaterial(extras, mat, checks))
		return true;
	if (err)
		*err = checks.problem();
	return false;
}

} /* namespace NLGLTF */

/* end of file */
