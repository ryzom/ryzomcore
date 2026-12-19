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

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/material.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/texture_cube.h>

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

// A cube of one texture on its six faces (the specular shader's copies, or a cube kind whose faces have no file name)
// is that texture once, under "cube_"; a cube of six textures (a Reflect/Refract texmap) is each face under "face<f>_",
// and a face without a texture (a cube built elsewhere) the class "none": each gives the cube back to the byte
TEST(NelGltfMaterial, ACubeIsOneTextureOrOneTexturePerFace)
{
	const char *same[6] = { "sky.tga", "sky.tga", "sky.tga", "sky.tga", "sky.tga", "sky.tga" };
	const char *different[6] = { "px.tga", "px.tga", "nx.tga", "px.tga", "px.tga", "px.tga" };
	const char *empty[6] = { "px.tga", "px.tga", "px.tga", "", "px.tga", "px.tga" };
	const char *none[6] = { "", "", "", "", "", "" };
	const struct
	{
		const char *const *Files;
		const char *Class;
	} cases[] = { { same, "cube" }, { different, "cube_faces" }, { empty, "cube_faces" }, { none, "cube" } };
	for (const auto &c : cases)
	{
		SCOPED_TRACE(std::string(c.Files[2]) + "/" + c.Files[3]);
		expectCodecRoundTrip(cubeMaterial(c.Files));
		CMaterial built;
		SMaterialInfo info;
		ASSERT_TRUE(buildMaterial(cubeMaterial(c.Files), CBaseNameResolver(), CBuildOptions(), built, info));
		CJsonValue extras;
		std::string err;
		ASSERT_TRUE(NLGLTF::materialToExtras(built, extras, &err)) << err;
		EXPECT_EQ(c.Class, extras.getString("nel_tex0_class", ""));
		if (std::string(c.Class) == "cube")
		{
			EXPECT_EQ(c.Files[0], extras.getString("nel_tex0_cube_file", "?"));
			EXPECT_FALSE(extras.get("nel_tex0_face0_class"));
			continue;
		}
		EXPECT_FALSE(extras.get("nel_tex0_cube_class"));
		for (uint f = 0; f < 6; ++f)
		{
			const std::string face = NLMISC::toString("nel_tex0_face%u_", f);
			EXPECT_EQ("file", extras.getString((face + "class").c_str(), "")) << face;
			EXPECT_EQ(c.Files[f], extras.getString((face + "file").c_str(), "?")) << face;
		}
	}

	// A cube with a face without a texture
	{
		CMaterial built;
		SMaterialInfo info;
		ASSERT_TRUE(buildMaterial(cubeMaterial(different), CBaseNameResolver(), CBuildOptions(), built, info));
		NL3D::CTextureCube *cube = dynamic_cast<NL3D::CTextureCube *>(built.getTexture(0));
		ASSERT_TRUE(cube);
		cube->setTexture(NL3D::CTextureCube::negative_x, nullptr);
		const std::vector<uint8> bytes = serialBytes(built);
		CJsonValue extras;
		std::string err;
		ASSERT_TRUE(NLGLTF::materialToExtras(built, extras, &err)) << err;
		EXPECT_EQ("cube_faces", extras.getString("nel_tex0_class", ""));
		EXPECT_EQ("none", extras.getString("nel_tex0_face1_class", ""));
		EXPECT_FALSE(extras.get("nel_tex0_face1_file"));
		CMaterial decoded;
		ASSERT_TRUE(NLGLTF::materialFromExtras(extras, decoded, &err)) << err;
		EXPECT_TRUE(serialBytes(decoded) == bytes);
	}

	// A face of another class is refused where it is read
	CMaterial built;
	SMaterialInfo info;
	ASSERT_TRUE(buildMaterial(cubeMaterial(different), CBaseNameResolver(), CBuildOptions(), built, info));
	CJsonValue extras;
	std::string err;
	ASSERT_TRUE(NLGLTF::materialToExtras(built, extras, &err)) << err;
	extras.setString("nel_tex0_face4_class", "cube");
	CMaterial decoded;
	EXPECT_FALSE(NLGLTF::materialFromExtras(extras, decoded, &err));
	EXPECT_NE(std::string::npos, err.find("nel_tex0_face4_class")) << err;
	EXPECT_NE(std::string::npos, err.find("of a face of a cube also 'none'")) << err;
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
