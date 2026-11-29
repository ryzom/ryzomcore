/**
 * \file ut_nel_gltf_material.test.cpp
 * \brief Built NeL materials through the nel_gltf material codec (materialToExtras /
 * materialFromExtras): the decoded material serializes to the same bytes, for every shader type
 * the builder produces, the UserColor shader included.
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

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nel/misc/mem_stream.h>
#include <nel/3d/material.h>
#include <nel/3d/register_3d.h>

#include "../../nel_gltf/gltf_material.h"
#include "../../nel_gltf/json_value.h"
#include "../material_build.h"
#include "../material_logic.h"
#include "../material_params.h"

using namespace NLMTL;
using NL3D::CMaterial;
using NLGLTF::CJsonValue;

namespace {

std::vector<uint8> serialBytes(const CMaterial &m)
{
	static bool s_Registered = false;
	if (!s_Registered)
	{
		NL3D::registerSerial3d();
		s_Registered = true;
	}
	NLMISC::CMemStream ms(false);
	const_cast<CMaterial &>(m).serial(ms);
	return std::vector<uint8>(ms.buffer(), ms.buffer() + ms.length());
}

CMaterialParams withTexture(sint32 shaderType)
{
	CMaterialParams p = newMaterialParams("m");
	applyShaderType(p, shaderType);
	p.Slots[0].Kind = TexMapBitmap;
	p.Slots[0].File = "skin.tga";
	p.Slots[1].Enabled = true;
	p.Slots[1].Kind = TexMapMultiBitmap;
	p.Slots[1].MultiFiles[0] = "a.tga";
	p.Slots[1].MultiFiles[3] = "d.tga";
	return p;
}

// Encode the built material, decode it into a fresh one, compare the serialized bytes.
void expectCodecRoundTrip(const CMaterialParams &p)
{
	CMaterial built;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), built, info));
	// Serialized before encoding: the encoder reads the user texture matrices through
	// CMatrix::get(), which sets a cache bit of their state that serial() writes.
	std::vector<uint8> b = serialBytes(built);
	CJsonValue extras;
	std::string err;
	ASSERT_TRUE(NLGLTF::materialToExtras(built, extras, &err)) << err;
	std::string text;
	extras.write(text);
	CJsonValue back;
	ASSERT_TRUE(back.parse(text, &err)) << err;
	CMaterial decoded;
	ASSERT_TRUE(NLGLTF::materialFromExtras(back, decoded, &err)) << err;
	std::vector<uint8> a = serialBytes(decoded);
	size_t diff = 0;
	while (diff < a.size() && diff < b.size() && a[diff] == b[diff])
		++diff;
	std::string around;
	for (size_t k = diff < 8 ? 0 : diff - 8; k < diff + 8 && k < a.size() && k < b.size(); ++k)
	{
		char buf[16];
		snprintf(buf, sizeof(buf), " %02x/%02x", b[k], a[k]);
		around += buf;
	}
	EXPECT_TRUE(a == b) << "first difference at byte " << diff << " of " << b.size() << " (decoded " << a.size() << "), built/decoded:" << around << "\n"
	                    << text;
	EXPECT_EQ(decoded.getStainedGlassWindow(), built.getStainedGlassWindow());
}

} // namespace

TEST(NelGltfMaterial, NormalRoundTrip)
{
	CMaterialParams p = withTexture(ShaderNormal);
	applyStagePreset(p, StagePresetAddTwoTextures);
	p.Stages[1].iTextureShader = 4;
	p.bExportTextureMatrix = true;
	p.Slots[0].UOffset = 0.5f;
	expectCodecRoundTrip(p);
}

TEST(NelGltfMaterial, SpecularRoundTrip)
{
	expectCodecRoundTrip(withTexture(ShaderSpecular));
}

TEST(NelGltfMaterial, LightMapAndPerPixelRoundTrip)
{
	expectCodecRoundTrip(withTexture(ShaderLightMap));
	expectCodecRoundTrip(withTexture(ShaderPerPixelLighting));
	expectCodecRoundTrip(withTexture(ShaderPerPixelLightingNoSpec));
	expectCodecRoundTrip(withTexture(ShaderBump));
}

// NL3D mirrors the stage 0 texture of a UserColor material into stage 1, so the encoder writes a
// stage 1 texture; setting it back is refused by NL3D under that shader.
TEST(NelGltfMaterial, UserColorRoundTrip)
{
	CMaterialParams p = withTexture(ShaderUserColor);
	p.cUserColor = CColorF(1.f, 0.5f, 0.f);
	expectCodecRoundTrip(p);
}

namespace {

CMaterialParams cubeMaterial(const char *const files[6])
{
	CMaterialParams p = newMaterialParams("cube");
	p.Slots[0].Kind = TexMapCube;
	for (uint f = 0; f < 6; ++f)
		p.Slots[0].CubeFiles[f] = files[f];
	return p;
}

} // namespace

// The keys hold one texture for the six faces of a cube: a cube of one file goes through, one of
// several files or with an empty face is refused with the face and the remedy.
TEST(NelGltfMaterial, ACubeIsOneTextureOnSixFaces)
{
	const char *same[6] = { "sky.tga", "sky.tga", "sky.tga", "sky.tga", "sky.tga", "sky.tga" };
	expectCodecRoundTrip(cubeMaterial(same));

	const char *different[6] = { "px.tga", "px.tga", "nx.tga", "px.tga", "px.tga", "px.tga" };
	const char *empty[6] = { "px.tga", "px.tga", "px.tga", "", "px.tga", "px.tga" };
	const char *expected[2] = { "cube texture whose face 2 is 'nx.tga' and face 0 'px.tga'", "cube texture whose face 3 has no texture" };
	const char *const *cases[2] = { different, empty };
	for (uint c = 0; c < 2; ++c)
	{
		SCOPED_TRACE(expected[c]);
		CMaterial built;
		SMaterialInfo info;
		ASSERT_TRUE(buildMaterial(cubeMaterial(cases[c]), CBaseNameResolver(), CBuildOptions(), built, info));
		CJsonValue extras;
		std::string err;
		EXPECT_FALSE(NLGLTF::materialToExtras(built, extras, &err));
		EXPECT_EQ(err, std::string(expected[c]) + ": the nel_* keys hold one texture for all six faces of a cube; give the six faces the same file");
	}
}

// A UserColor material whose stage 1 does not repeat stage 0 cannot come from NL3D: refused.
TEST(NelGltfMaterial, UserColorStage1MustMirrorStage0)
{
	CMaterialParams p = withTexture(ShaderUserColor);
	CMaterial built;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), CBuildOptions(), built, info));
	CJsonValue extras;
	std::string err;
	ASSERT_TRUE(NLGLTF::materialToExtras(built, extras, &err)) << err;
	ASSERT_NE(extras.get("nel_tex1_file"), nullptr);
	extras.setString("nel_tex1_file", "other.tga");
	CMaterial decoded;
	EXPECT_FALSE(NLGLTF::materialFromExtras(extras, decoded, &err));
	EXPECT_NE(err.find("nel_tex1"), std::string::npos) << err;
}
