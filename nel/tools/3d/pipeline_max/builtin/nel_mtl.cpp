/**
 * \file nel_mtl.cpp
 * \brief CNelMaterial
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
#include "nel_mtl.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../config.h"
#include "../scene.h"
#include "std_mat_2.h"

using namespace std;

#define PMB_SCLASS_TEXMAP 0x00000c10

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CNelMaterial::CNelMaterial(CScene *scene)
    : CMtl(scene)
    , m_HasVersion(false)
    , m_ScriptVersion(0)
    , m_BlockCount(0)
{
}

CNelMaterial::~CNelMaterial()
{
}

const ucstring CNelMaterial::DisplayName = ucstring("NeL Material");
const char *CNelMaterial::InternalName = "NelMaterial";
const NLMISC::CClassId CNelMaterial::ClassId = NLMISC::CClassId(0x64c75fec, 0x222b9eb9);
const TSClassId CNelMaterial::SuperClassId = 0x00000c00;
const CNelMaterialClassDesc NelMaterialClassDesc(&DllPluginDescScript);
const uint32 CNelMaterial::Version14;
const uint32 CNelMaterial::Version14Blocks;

void CNelMaterial::parse(uint16 version, uint filter)
{
	CMtl::parse(version);
	if (!m_ChunksOwnsPointers)
		m_HasVersion = CScriptedPlugin::scriptVersion(this, m_ScriptVersion, m_BlockCount);
}

void CNelMaterial::clean()
{
	CMtl::clean();
}

void CNelMaterial::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CMtl::build(version);
}

void CNelMaterial::disown()
{
	m_HasVersion = false;
	m_ScriptVersion = 0;
	m_BlockCount = 0;
	CMtl::disown();
}

void CNelMaterial::init()
{
	CMtl::init();
}

bool CNelMaterial::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CMtl::inherits(classId);
}

const ISceneClassDesc *CNelMaterial::classDesc() const
{
	return &NelMaterialClassDesc;
}

void CNelMaterial::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CMtl::toStringLocal(ostream, pad);
	if (m_HasVersion)
		ostream << "\n"
		        << pad << "NelMaterial: script version " << m_ScriptVersion << ", " << m_BlockCount << " blocks";
}

bool CNelMaterial::definition(const CConfig &config, SScriptClassDef &out, std::string &err)
{
	if (config.findScriptClass(SuperClassId, ClassId, out, err)) return true;
	if (err.empty()) err = "the file stores no definition of the NeL Material script in its Config stream";
	return false;
}

namespace {

// A parameter of the script as its definition is stored: the type keyword, the default (0: none; 'b' a
// boolean, 'i' an integer, 'f' a float, 'c' a color, of the kind of the literal the script wrote) and the
// control ("ui"), NULL for none.
struct SDefinitionRow
{
	const char *Name;
	const char *Type;
	char Default;
	sint32 I;
	float F0, F1, F2;
	const char *Ui;
};

// clang-format off
const SDefinitionRow s_Nlbp14[] = {
	{ "bTwoSided",          "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "cAmbient",           "color",   0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "cDiffuse",           "color",   0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "pOpacity",           "percent", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "cSpecular",          "color",   0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "pSpecularLevel",     "percent", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "pGlossiness",        "percent", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "cSelfIllumColor",    "color",   0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "pSelfIllumAmount",   "percent", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bUseSelfIllumColor", "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
};

const SDefinitionRow s_Main14[] = {
	{ "bLightMap",                 "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bUnlighted",                "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbUnlighted" },
	{ "bStainedGlassWindow",       "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbStainedGlassWindow" },
	{ "bAlphaTest",                "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbAlphaTest" },
	{ "bForceZWrite",              "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbForceZWrite" },
	{ "bForceNoZWrite",            "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbForceNoZWrite" },
	{ "bWater",                    "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bWaterUseSceneEnvMapAbove", "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbWaterUseSceneEnvMapAbove" },
	{ "bWaterUseSceneEnvMapUnder", "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbWaterUseSceneEnvMapUnder" },
	{ "fBumpUScale",               "float",   'f', 0, 0.01f, 0.0f, 0.0f, "cfBumpUScale" },
	{ "fBumpVScale",               "float",   'f', 0, 0.01f, 0.0f, 0.0f, "cfBumpVScale" },
	{ "fBumpUSpeed",               "float",   'f', 0, 0.01f, 0.0f, 0.0f, "cfBumpUSpeed" },
	{ "fBumpVSpeed",               "float",   'f', 0, 0.01f, 0.0f, 0.0f, "cfBumpVSpeed" },
	{ "fDisplaceMapUScale",        "float",   'f', 0, 0.005f, 0.0f, 0.0f, "cfDisplaceMapUScale" },
	{ "fDisplaceMapVScale",        "float",   'f', 0, 0.005f, 0.0f, 0.0f, "cfDisplaceMapVScale" },
	{ "fDisplaceMapUSpeed",        "float",   'f', 0, 0.005f, 0.0f, 0.0f, "cfDisplaceMapUSpeed" },
	{ "fDisplaceMapVSpeed",        "float",   'f', 0, 0.005f, 0.0f, 0.0f, "cfDisplaceMapVSpeed" },
	{ "fWaterHeightFactor",        "float",   'f', 0, 1.0f, 0.0f, 0.0f, "cfWaterHeightFactor" },
	{ "iWaterPoolID",              "integer", 'i', 0, 0.0f, 0.0f, 0.0f, "ciWaterPoolID" },
	{ "bCalcWaterLightmap",        "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbCalcWaterLightmap" },
	{ "bEnableWaterSplash",        "boolean", 'b', 1, 0.0f, 0.0f, 0.0f, "cbEnableWaterSplash" },
	{ "bColorVertex",              "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbColorVertex" },
	{ "bAlphaVertex",              "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbAlphaVertex" },
	{ "iAlphaVertexChannel",       "integer", 'i', 0, 0.0f, 0.0f, 0.0f, "ciAlphaVertexChannel" },
	{ "bAlphaBlend",               "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbAlphaBlend" },
	{ "iBlendSrcFunc",             "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iBlendDestFunc",            "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iShader",                   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	// (the script writes the default of this float as the integer 0, and so it is stored)
	{ "fZBias",                    "float",   'i', 0, 0.0f, 0.0f, 0.0f, "cfZBias" },
	{ "iLightMapChannel",          "integer", 'i', 2, 0.0f, 0.0f, 0.0f, "ciLightMapChannel" },
	{ "iShaderType",               "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "bUserColor",                "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bSpecular",                 "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bNormalShader",             "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "bPerPixelLightingShader",   "boolean", 0, 0, 0.0f, 0.0f, 0.0f, NULL },
	{ "cUserColor",                "color",   'c', 0, 255.0f, 0.0f, 255.0f, "cpUserColor" },
	{ "bExportTextureMatrix",      "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbExportTextureMatrix" },
};

// One of the four slot blocks: the names without the "_<slot>" every one of them ends in
const SDefinitionRow s_Slot14[] = {
	{ "cConstant",         "color",   'c', 0, 255.0f, 255.0f, 255.0f, "cpConstant" },
	{ "iRgbOperation",     "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbBlendSource",   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg0",          "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg1",          "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg2",          "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg0Operand",   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg1Operand",   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iRgbArg2Operand",   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaOperation",   "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaBlendSource", "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg0",        "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg1",        "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg2",        "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg0Operand", "integer", 'i', 3, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg1Operand", "integer", 'i', 3, 0.0f, 0.0f, 0.0f, NULL },
	{ "iAlphaArg2Operand", "integer", 'i', 3, 0.0f, 0.0f, 0.0f, NULL },
	{ "iTextureShader",    "integer", 'i', 1, 0.0f, 0.0f, 0.0f, NULL },
	{ "iConstantAlpha",    "integer", 'i', 255, 0.0f, 0.0f, 0.0f, "sdConstantAlpha" },
};
// clang-format on

// A parameter as a definition stores it: its name, then its keywords with their values
SScriptValue definitionParam(const std::string &name, const char *type, char def, sint32 i, float f0, float f1, float f2, const std::string &ui)
{
	SScriptValue keywords = SScriptValue::makeList();
	keywords.add(SScriptValue::makeName("type")).add(SScriptValue::makeName(type));
	if (def)
	{
		keywords.add(SScriptValue::makeName("default"));
		if (def == 'b') keywords.add(SScriptValue::makeBool(i != 0));
		else if (def == 'i') keywords.add(SScriptValue::makeInt(i));
		else if (def == 'f') keywords.add(SScriptValue::makeFloat(f0));
		else keywords.add(SScriptValue::makeColor(f0, f1, f2));
	}
	if (!ui.empty())
	{
		SScriptValue controls = SScriptValue::makeList();
		controls.add(SScriptValue::makeName(ui));
		keywords.add(SScriptValue::makeName("ui")).add(controls);
	}
	SScriptValue param = SScriptValue::makeList();
	param.add(SScriptValue::makeName(name)).add(keywords);
	return param;
}

SScriptValue definitionParam(const SDefinitionRow &row, const std::string &suffix)
{
	return definitionParam(row.Name + suffix, row.Type, row.Default, row.I, row.F0, row.F1, row.F2, row.Ui ? row.Ui : "");
}

// A block as a definition stores it, without its parameters: its name, its block id, the reference of the
// object that holds it, its keywords (the rollout, when it has one)
SScriptValue definitionBlock(const char *name, sint32 blockId, const char *rollout)
{
	SScriptValue keywords = SScriptValue::makeList();
	if (rollout) keywords.add(SScriptValue::makeName("rollout")).add(SScriptValue::makeName(rollout));
	SScriptValue block = SScriptValue::makeList();
	// reference 0 of the material is the Standard material under it: block i is reference i + 1
	block.add(SScriptValue::makeName(name)).add(SScriptValue::makeInt(blockId)).add(SScriptValue::makeInt(blockId + 1)).add(keywords);
	return block;
}

} /* anonymous namespace */

void CNelMaterial::definitionOfVersion14(SScriptValue &out)
{
	out = SScriptValue::makeList();
	{
		SScriptValue block = definitionBlock("nlbp", 0, "nelBasicParameters");
		for (size_t i = 0; i < sizeof(s_Nlbp14) / sizeof(s_Nlbp14[0]); ++i)
			block.add(definitionParam(s_Nlbp14[i], ""));
		out.add(block);
	}
	{
		SScriptValue block = definitionBlock("main", 1, "NelParams");
		for (size_t i = 0; i < sizeof(s_Main14) / sizeof(s_Main14[0]); ++i)
			block.add(definitionParam(s_Main14[i], ""));
		out.add(block);
	}
	{
		// eight enables, eight texture coordinate generation switches, eight textures
		SScriptValue block = definitionBlock("textures", 2, "NelTexture");
		for (uint s = 1; s <= 8; ++s)
			block.add(definitionParam("bEnableSlot_" + NLMISC::toString(s), "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbEnableSlot_" + NLMISC::toString(s)));
		for (uint s = 1; s <= 8; ++s)
			block.add(definitionParam("bTexGen_" + NLMISC::toString(s), "boolean", 'b', 0, 0.0f, 0.0f, 0.0f, "cbTexGen_" + NLMISC::toString(s)));
		for (uint s = 1; s <= 8; ++s)
			block.add(definitionParam("tTexture_" + NLMISC::toString(s), "textureMap", 0, 0, 0.0f, 0.0f, 0.0f, "mbTexture_" + NLMISC::toString(s)));
		out.add(block);
	}
	for (uint s = 1; s <= 4; ++s)
	{
		SScriptValue block = definitionBlock(("slot" + NLMISC::toString(s)).c_str(), (sint32)s + 2, ("NelMultitextureSlot" + NLMISC::toString(s)).c_str());
		for (size_t i = 0; i < sizeof(s_Slot14) / sizeof(s_Slot14[0]); ++i)
			block.add(definitionParam(s_Slot14[i], "_" + NLMISC::toString(s)));
		out.add(block);
	}
	// two blocks without a parameter and without a rollout
	out.add(definitionBlock("slot5", 7, NULL));
	out.add(definitionBlock("slot6", 8, NULL));
}

CSceneClass *CNelMaterial::delegate() const
{
	return nbReferences() > 0 ? getReference(0) : nullptr;
}

CStdMat2 *CNelMaterial::standardDelegate() const
{
	return dynamic_cast<CStdMat2 *>(delegate());
}

void CNelMaterial::positionalBlocks(std::vector<CParamBlock2 *> &out) const
{
	CParamBlock2::positionalBlocks(this, out);
}

CParamBlock2 *CNelMaterial::positionalBlock(uint index) const
{
	std::vector<CParamBlock2 *> blocks;
	positionalBlocks(blocks);
	return index < blocks.size() ? blocks[index] : nullptr;
}

bool CNelMaterial::checkBlocks(const SScriptClassDef &def, std::string &why) const
{
	return CScriptedPlugin::checkBlocks(this, def, why);
}

bool CNelMaterial::checkPositionalBlocks(const SScriptClassDef &def, uint count, std::string &why) const
{
	return CScriptedPlugin::checkPositionalBlocks(this, def, count, why);
}

bool CNelMaterial::findParam(const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err) const
{
	return CScriptedPlugin::findParam(this, def, name, pb2, id, err);
}

const CParamBlock2::SParam *CNelMaterial::textureRecord(const SScriptClassDef &def, uint slot, CParamBlock2 *&pb2, std::string &err) const
{
	if (slot >= 8)
	{
		err = "texture slots are 0 to 7";
		return nullptr;
	}
	uint16 id;
	if (!findParam(def, "tTexture_" + NLMISC::toString(slot + 1), pb2, id, err)) return nullptr;
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p || p->IsTab || p->baseType() != CParamBlock2::TYPE_TEXMAP || !p->RefBacked || p->RefSlot < 0)
	{
		err = "tTexture_" + NLMISC::toString(slot + 1) + " is not stored as a texmap reference";
		return nullptr;
	}
	return p;
}

CReferenceMaker *CNelMaterial::texture(const SScriptClassDef &def, uint slot, std::string &err) const
{
	CParamBlock2 *pb2;
	const CParamBlock2::SParam *p = textureRecord(def, slot, pb2, err);
	return p ? pb2->refValue(*p) : nullptr;
}

bool CNelMaterial::textureReference(const SScriptClassDef &def, uint slot, CParamBlock2 *&block, sint &refSlot, std::string &err) const
{
	block = nullptr;
	refSlot = -1;
	const CParamBlock2::SParam *p = textureRecord(def, slot, block, err);
	if (!p) return false;
	if (!block->hasReferencesChunk())
	{
		err = "the textures block stores no reference chunk";
		return false;
	}
	refSlot = p->RefSlot;
	return true;
}

bool CNelMaterial::setTexture(const SScriptClassDef &def, uint slot, CReferenceMaker *texmap, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	CParamBlock2 *pb2;
	sint refSlot;
	if (!textureReference(def, slot, pb2, refSlot, err)) return false;
	if (refSlot < 0)
	{
		err = "the texture of slot " + NLMISC::toString(slot + 1) + " has no reference slot in its block";
		return false;
	}
	// The flat form keeps its length (the sparse form holds any slot): a reference past its end is a
	// layout no file was seen with
	if (!pb2->referencesAsMap() && (uint32)refSlot >= pb2->referencesArrayLength())
	{
		err = NLMISC::toString("the textures block stores its references as a flat array of %u, without reference slot %d of texture slot %u: a longer array is a layout no file was seen with",
		    pb2->referencesArrayLength(), refSlot, slot + 1);
		return false;
	}
	if (texmap)
	{
		uint32 index;
		if (texmap->classDesc()->superClassId() != PMB_SCLASS_TEXMAP)
		{
			err = "the object is not a texmap";
			return false;
		}
		if (texmap->container() != pb2->container() || !texmap->container() || !texmap->container()->findStorageIndex(texmap, index))
		{
			err = "the texmap is not an object of this scene";
			return false;
		}
	}
	pb2->setReference((uint)refSlot, texmap);
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
