/**
 * \file ut_nel_material_extract.test.cpp
 * \brief The shape exporter's reading of a NeL Material's ParamBlock2 records into its parameter
 * set, for script versions 14 and 15, with the ids of the analysis tables written by hand (the
 * corpus has no version 15 material): values, the exporter's fallbacks for parameters that are
 * not stored constants and the kinds of their notes, and the refusal of versions without a table.
 * With NEL_GRAPHICS_DIR, files of the graphics folder: the refusal of materials whose blocks do
 * not match the definition the file stores.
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

#include <cstdlib>

#include <nel/misc/app_context.h>
#include <nel/misc/path.h>
#include <nel/3d/material.h>

#include <nel/misc/file.h>

#include "../../pipeline_max/scene.h"
#include "../../pipeline_max_export_common/max_load.h"
#include "../../../nel_unit_test/ut_max_material_block.h"
#include "../../pipeline_max_export_shape/material_build.h"
#include "../material_build.h"
#include "../material_catalogue.h"

using namespace SCENELIB;
using namespace NLMTL;

static NLMISC::CApplicationContext s_Context;

namespace {

SPB2Param record(uint16 id, uint16 type)
{
	SPB2Param p;
	p.Id = id;
	p.Type = type;
	p.HasConstant = true;
	p.RefBacked = false;
	p.RefSlot = -1;
	p.F[0] = p.F[1] = p.F[2] = p.F[3] = 0.f;
	p.I = 0;
	p.IsTab = false;
	return p;
}

void setInt(SPB2Block &b, uint16 id, sint32 v, uint16 type = PB2_INT)
{
	SPB2Param p = record(id, type);
	p.I = v;
	b.Params[id] = p;
}

void setFloat(SPB2Block &b, uint16 id, float v, uint16 type = PB2_FLOAT)
{
	SPB2Param p = record(id, type);
	p.F[0] = v;
	b.Params[id] = p;
}

void setColor(SPB2Block &b, uint16 id, float r, float g, float bl)
{
	SPB2Param p = record(id, PB2_RGBA);
	p.F[0] = r;
	p.F[1] = g;
	p.F[2] = bl;
	b.Params[id] = p;
}

void setAnimated(SPB2Block &b, uint16 id, uint16 type)
{
	SPB2Param p = record(id, type);
	p.HasConstant = false;
	p.RefBacked = true;
	p.RefSlot = 0;
	b.Params[id] = p;
}

// The seven blocks of a NeL Material (nlbp, main, textures, slot1..slot4), every parameter of the
// version stored at its catalogue default; the tests then write chosen values at hand-written ids.
std::vector<SPB2Block> defaultBlocks(uint32 version)
{
	std::vector<SPB2Block> blocks(NumBlocks);
	for (uint b = 0; b < NumBlocks; ++b)
	{
		blocks[b].ScriptVersion = version;
		blocks[b].BlockId = (uint16)b;
		blocks[b].ParamCount = 0;
		blocks[b].Object = nullptr;
	}
	for (const CParamInfo &r : paramCatalogue())
	{
		sint id = scriptParamId(r.Id, version);
		if (id < 0 || r.Type == ParamTexMap) continue;
		SPB2Block &b = blocks[r.Block];
		switch (r.Type)
		{
		case ParamBool: setInt(b, (uint16)id, r.Default.asBool() ? 1 : 0, PB2_BOOL); break;
		case ParamInt: setInt(b, (uint16)id, r.Default.asInt()); break;
		case ParamFloat: setFloat(b, (uint16)id, r.Default.asFloat()); break;
		case ParamPercent: setFloat(b, (uint16)id, r.Default.asFloat(), PB2_PCNT_FRAC); break;
		case ParamColor: setColor(b, (uint16)id, r.Default.asColor().R, r.Default.asColor().G, r.Default.asColor().B); break;
		default: break;
		}
	}
	return blocks;
}

} // namespace

TEST(NelMaterialExtract, Version15Ids)
{
	std::vector<SPB2Block> blocks = defaultBlocks(15);
	SPB2Block &main = blocks[BlockMain];
	// ids of the version 15 main block (analysis 01 section 11.2)
	setInt(main, 21, 1, PB2_BOOL); // bWaterRealtimeReflection
	setFloat(main, 23, 0.3f); // fWaterFresnelBias
	setInt(main, 26, 1, PB2_BOOL); // bColorVertex
	setInt(main, 29, 1, PB2_BOOL); // bAlphaBlend
	setInt(main, 30, 3); // iBlendSrcFunc
	setInt(main, 31, 2); // iBlendDestFunc
	setFloat(main, 33, 0.25f); // fZBias
	setInt(main, 34, 5); // iLightMapChannel
	setInt(main, 35, ShaderUserColor); // iShaderType
	setColor(main, 40, 0.f, 1.f, 0.f); // cUserColor
	setInt(main, 41, 1, PB2_BOOL); // bExportTextureMatrix
	setColor(blocks[BlockNlbp], 2, 1.f, 0.f, 0.f); // cDiffuse
	setInt(blocks[BlockTextures], 0, 1, PB2_BOOL); // bEnableSlot_1
	setInt(blocks[BlockSlot2], 18, 77); // iConstantAlpha_2

	CMaterialParams p;
	std::vector<std::string> messages;
	ASSERT_TRUE(MATBUILD::extractNelMaterialBlocks(blocks, 15, p, messages));
	EXPECT_TRUE(p.Notes.empty()) << p.Notes[0].Text;
	EXPECT_EQ(p.Version, 15u);
	EXPECT_TRUE(p.bWaterRealtimeReflection);
	EXPECT_EQ(p.fWaterFresnelBias, 0.3f);
	EXPECT_TRUE(p.bColorVertex);
	EXPECT_TRUE(p.bAlphaBlend);
	EXPECT_EQ(p.iBlendSrcFunc, 3);
	EXPECT_EQ(p.iBlendDestFunc, 2);
	EXPECT_EQ(p.fZBias, 0.25f);
	EXPECT_EQ(p.iLightMapChannel, 5);
	EXPECT_EQ(p.iShaderType, ShaderUserColor);
	EXPECT_EQ(p.cUserColor, CColorF(0.f, 1.f, 0.f));
	EXPECT_TRUE(p.bExportTextureMatrix);
	EXPECT_EQ(p.cDiffuse, CColorF(1.f, 0.f, 0.f));
	EXPECT_TRUE(p.Slots[0].Enabled);
	EXPECT_EQ(p.Slots[0].Kind, TexMapNone);
	EXPECT_EQ(p.Stages[1].iConstantAlpha, 77);

	NL3D::CMaterial m;
	SMaterialInfo info;
	CBuildOptions o;
	o.CheckValues = false;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), o, m, info));
	EXPECT_EQ(m.getShader(), NL3D::CMaterial::UserColor);
	EXPECT_EQ(m.getUserColor(), NLMISC::CRGBA(0, 255, 0, 255));
	EXPECT_TRUE(m.getBlend());
	EXPECT_EQ(m.getSrcBlend(), NL3D::CMaterial::srcalpha);
	EXPECT_EQ(m.getDstBlend(), NL3D::CMaterial::zero);
	EXPECT_TRUE(info.ColorVertex);
	EXPECT_TRUE(info.TextureMatrixEnabled);
}

TEST(NelMaterialExtract, Version14Ids)
{
	std::vector<SPB2Block> blocks = defaultBlocks(14);
	SPB2Block &main = blocks[BlockMain];
	// ids of the version 14 main block, as the exporter always read them
	setInt(main, 0x14, 0, PB2_BOOL); // bEnableWaterSplash
	setInt(main, 0x15, 1, PB2_BOOL); // bColorVertex
	setInt(main, 0x18, 1, PB2_BOOL); // bAlphaBlend
	setInt(main, 0x19, 3); // iBlendSrcFunc
	setInt(main, 0x1d, 4); // iLightMapChannel
	setInt(main, 0x1e, ShaderSpecular); // iShaderType
	setColor(main, 0x23, 0.f, 0.f, 1.f); // cUserColor
	setInt(main, 0x24, 1, PB2_BOOL); // bExportTextureMatrix

	CMaterialParams p;
	std::vector<std::string> messages;
	ASSERT_TRUE(MATBUILD::extractNelMaterialBlocks(blocks, 14, p, messages));
	EXPECT_TRUE(p.Notes.empty());
	EXPECT_EQ(p.Version, 14u);
	EXPECT_FALSE(p.bEnableWaterSplash);
	EXPECT_TRUE(p.bColorVertex);
	EXPECT_TRUE(p.bAlphaBlend);
	EXPECT_EQ(p.iBlendSrcFunc, 3);
	EXPECT_EQ(p.iLightMapChannel, 4);
	EXPECT_EQ(p.iShaderType, ShaderSpecular);
	EXPECT_EQ(p.cUserColor, CColorF(0.f, 0.f, 1.f));
	EXPECT_TRUE(p.bExportTextureMatrix);
	// The parameters version 15 added keep their defaults
	EXPECT_EQ(p.fWaterFresnelScale, 0.85f);
	EXPECT_FALSE(p.bWaterRealtimeReflection);

	// The same records read with the version 15 table are other parameters: the reason for the
	// tables (a version 15 material read with the version 14 ids came out wrong)
	CMaterialParams q;
	ASSERT_TRUE(MATBUILD::extractNelMaterialBlocks(blocks, 15, q, messages));
	EXPECT_NE(q.iShaderType, ShaderSpecular);
}

TEST(NelMaterialExtract, ExporterFallbacks)
{
	std::vector<SPB2Block> blocks = defaultBlocks(14);
	setAnimated(blocks[BlockNlbp], 2, PB2_RGBA); // cDiffuse
	setFloat(blocks[BlockNlbp], 8, 1.f, PB2_PCNT_FRAC); // pSelfIllumAmount
	blocks[BlockMain].Params.erase(0x1e); // iShaderType not stored
	setAnimated(blocks[BlockMain], 0x24, PB2_BOOL); // bExportTextureMatrix without an On/Off controller
	setAnimated(blocks[BlockSlot1], 1, PB2_INT); // iRgbOperation_1

	CMaterialParams p;
	std::vector<std::string> messages;
	ASSERT_TRUE(MATBUILD::extractNelMaterialBlocks(blocks, 14, p, messages));
	EXPECT_EQ(p.cDiffuse, CColorF(1.f, 1.f, 1.f));
	EXPECT_FALSE(p.isConstant(P_cDiffuse));
	EXPECT_EQ(p.iShaderType, 0);
	EXPECT_FALSE(p.isConstant(P_iShaderType));
	EXPECT_FALSE(p.bExportTextureMatrix);
	EXPECT_FALSE(p.isConstant(P_bExportTextureMatrix));
	EXPECT_EQ(p.Stages[0].iRgbOperation, 0);
	ASSERT_EQ(p.Notes.size(), 4u);
	// each note says what it is by its kind, not only by its words: none of these controllers is read (the blocks
	// hold no controller object), and the shader type is not stored at all
	for (size_t i = 0; i < p.Notes.size(); ++i)
		EXPECT_EQ(p.Notes[i].Kind, p.Notes[i].Param == P_iShaderType ? NoteNotStored : NoteControllerNotRead) << p.Notes[i].Text;

	// The exporter's build of that: unknown shader type as Normal, white diffuse, black emissive
	NL3D::CMaterial m;
	SMaterialInfo info;
	CBuildOptions o;
	o.CheckValues = false;
	CBuildReport report;
	ASSERT_TRUE(buildMaterial(p, CBaseNameResolver(), o, m, info, &report));
	EXPECT_EQ(m.getShader(), NL3D::CMaterial::Normal);
	EXPECT_EQ(m.getEmissive(), NLMISC::CRGBA(0, 0, 0, 255));
	ASSERT_EQ(report.Warnings.size(), 1u);
	EXPECT_EQ(report.Warnings[0], "unknown iShaderType 0");
}

// ---------------------------------------------------------------------------------------------
// Files of the graphics folder (NEL_GRAPHICS_DIR)

namespace {

std::string graphicsDir()
{
	const char *v = getenv("NEL_GRAPHICS_DIR");
	return v && *v ? NLMISC::CPath::standardizePath(v, true) : std::string();
}

// The NeL Materials of a loaded scene, in storage order
std::vector<CSceneClass *> nelMaterials(const PMAXLOAD::SLoadedMax &lm)
{
	std::vector<CSceneClass *> out;
	PIPELINE::MAX::CSceneClassContainer *container = lm.Scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		if (MATBUILD::isNelMaterialObject(container->getByStorageIndex(i)))
			out.push_back(container->getByStorageIndex(i));
	return out;
}

// The nodes of a loaded scene
std::vector<INode *> sceneNodes(const PMAXLOAD::SLoadedMax &lm)
{
	std::vector<INode *> out;
	PIPELINE::MAX::CSceneClassContainer *container = lm.Scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		if (INode *n = dynamic_cast<INode *>(container->getByStorageIndex(i)))
			out.push_back(n);
	return out;
}

} // namespace

// A file whose NeL Materials do not match the definition it stores: a copy of ma_hof_armor01.max whose 25 materials
// do not hold the block 'slot6' of that definition at its reference 9 (a file of the graphics folder of an older time
// had its materials so; that folder's file has them whole): with the definition, none of them is read, the build makes
// the default material of each, and every node with one of them is named; without it (a caller that does not load the
// file's Config stream) they read as before.
TEST(NelMaterialExtract, BlocksThatDoNotMatchTheStoredDefinitionAreNotRead)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string copy = NLMISC::CPath::getTemporaryDirectory() + "nel_material_extract_without_slot6.max";
	uint changed = 0;
	std::string why;
	ASSERT_TRUE(NLUTPIPELINE::materialsWithoutBlockCopy(graphics + "stuff/matis/agents/actors/female/ma_hof_armor01.max", copy, "slot6", changed, why)) << why;
	EXPECT_EQ(25u, changed);
	PMAXLOAD::SLoadedMax lm;
	const bool loaded = PMAXLOAD::loadMaxFile(copy, lm, true);
	NLMISC::CFile::deleteFile(copy);
	ASSERT_TRUE(loaded);
	ASSERT_TRUE(lm.Config != nullptr);
	const std::vector<CSceneClass *> nel = nelMaterials(lm);
	ASSERT_EQ(nel.size(), 25u);
	for (size_t i = 0; i < nel.size(); ++i)
	{
		SCOPED_TRACE(MATBUILD::materialName(nel[i]));
		CMaterialParams p;
		std::vector<std::string> messages;
		EXPECT_FALSE(MATBUILD::nelMaterialBlocksMismatch(nel[i], why));
		EXPECT_TRUE(MATBUILD::extractNelMaterial(nel[i], p, messages));
	}
	{
		MATBUILD::CMaterialConfigScope scope(lm.Config);
		EXPECT_EQ(MATBUILD::materialConfig(), lm.Config);
		for (size_t i = 0; i < nel.size(); ++i)
		{
			SCOPED_TRACE(MATBUILD::materialName(nel[i]));
			ASSERT_TRUE(MATBUILD::nelMaterialBlocksMismatch(nel[i], why));
			EXPECT_EQ(why, "the stored definition has a block 'slot6' at reference 9, which the object does not hold");
			CMaterialParams p;
			std::vector<std::string> messages;
			EXPECT_FALSE(MATBUILD::extractNelMaterial(nel[i], p, messages));
			ASSERT_EQ(messages.size(), 1u);
			EXPECT_EQ(messages[0], "its stored data does not match the NeL Material definition stored in the file (" + why + "), so its values are not read");
			EXPECT_FALSE(MATBUILD::nelMaterialParamsAtFileTime(nel[i], p));
			// the default material: lit, white diffuse and specular, black ambient and emissive
			NL3D::CMaterial built;
			SMaterialInfo info;
			MATBUILD::buildSceneMaterial(built, info, nel[i], false);
			EXPECT_EQ(built.getShader(), NL3D::CMaterial::Normal);
			EXPECT_TRUE(built.isLighted());
			EXPECT_EQ(built.getDiffuse(), NLMISC::CRGBA::White);
			EXPECT_EQ(built.getTexture(0), (NL3D::ITexture *)nullptr);
			EXPECT_EQ(info.MaterialName, MATBUILD::materialName(nel[i]));
		}
		// the nodes with one of them, the exporters' refusal
		uint refused = 0;
		const std::vector<INode *> nodes = sceneNodes(lm);
		for (size_t i = 0; i < nodes.size(); ++i)
		{
			std::string material;
			if (!MATBUILD::nodeMaterialBlocksMismatch(*nodes[i], material, why))
				continue;
			++refused;
			EXPECT_FALSE(material.empty());
			EXPECT_EQ(MATBUILD::unreadMaterialText(material, why),
			    "its material '" + material + "' is not read: its stored data does not match the NeL Material definition stored in the file (" + why
			        + "). Open the file in the modelling program and save it, which rewrites the material");
		}
		EXPECT_GT(refused, 0u);
	}
	EXPECT_EQ(MATBUILD::materialConfig(), (const PIPELINE::MAX::CConfig *)nullptr);
	EXPECT_FALSE(MATBUILD::nelMaterialBlocksMismatch(nel[0], why));
	PMAXLOAD::freeLoadedMax(lm);
}

// A file whose NeL Materials match the definition it stores reads the same with the check. The kinds of the notes
// of the mektoub's material: its iShader, driven by a Bezier Float controller, is read at frame 0; its water switch,
// a flag derived from the shader type and driven by an On/Off controller, is not read (the exporter uses false)
TEST(NelMaterialExtract, BlocksThatMatchTheStoredDefinitionAreRead)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const char *files[] = { "stuff/tryker/decors/constructions/tr_coffre.max",
		"stuff/tryker/agents/monsters/cheval/animation/anims/tr_mo_mektoub_engarde_demitour_droite.max" };
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(graphics + files[f], lm, true));
		ASSERT_TRUE(lm.Config != nullptr);
		const std::vector<CSceneClass *> nel = nelMaterials(lm);
		ASSERT_FALSE(nel.empty());
		bool shaderRead = false, waterNotRead = false;
		std::string notes;
		for (size_t i = 0; i < nel.size(); ++i)
		{
			SCOPED_TRACE(MATBUILD::materialName(nel[i]));
			CMaterialParams unchecked, checked;
			std::vector<std::string> messages;
			ASSERT_TRUE(MATBUILD::extractNelMaterial(nel[i], unchecked, messages));
			MATBUILD::CMaterialConfigScope scope(lm.Config);
			std::string why;
			EXPECT_FALSE(MATBUILD::nelMaterialBlocksMismatch(nel[i], why)) << why;
			ASSERT_TRUE(MATBUILD::extractNelMaterial(nel[i], checked, messages));
			EXPECT_TRUE(checked == unchecked);
			for (size_t k = 0; k < checked.Notes.size(); ++k)
			{
				shaderRead = shaderRead || (checked.Notes[k].Param == P_iShader && checked.Notes[k].Kind == NoteControllerRead);
				waterNotRead = waterNotRead || (checked.Notes[k].Param == P_bWater && checked.Notes[k].Kind == NoteControllerNotRead);
				notes += NLMISC::toString("%s %d: %s\n", paramInfo(checked.Notes[k].Param).Name.c_str(), (int)checked.Notes[k].Kind, checked.Notes[k].Text.c_str());
			}
		}
		EXPECT_EQ(shaderRead, f == 1) << notes;
		EXPECT_EQ(waterNotRead, f == 1) << notes;
		PMAXLOAD::freeLoadedMax(lm);
	}
}

TEST(NelMaterialExtract, VersionsWithoutTable)
{
	std::vector<SPB2Block> blocks = defaultBlocks(14);
	for (uint32 v = 0; v < 20; ++v)
	{
		if (v == 14 || v == 15) continue;
		CMaterialParams p;
		std::vector<std::string> messages;
		EXPECT_FALSE(MATBUILD::extractNelMaterialBlocks(blocks, v, p, messages)) << v;
		ASSERT_EQ(messages.size(), 1u);
		EXPECT_NE(messages[0].find("is not one the exporter reads"), std::string::npos);
	}
}
