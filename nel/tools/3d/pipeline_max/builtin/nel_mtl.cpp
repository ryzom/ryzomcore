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
#include <set>

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../class_directory_3.h"
#include "../config.h"
#include "../scene.h"
#include "../scene_referrers.h"
#include "../storage_bytes.h"
#include "control_keyframer.h"
#include "multi_mtl.h"
#include "node_impl.h"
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

namespace {

// One use of a material that an edit which puts another material in its place changes
struct SUseOfMaterial
{
	enum TKind
	{
		// the material of a node
		UseNode,
		// a slot of a Multi/Sub-Object
		UseSlot,
		// an entry of the scene's material library
		UseList
	};
	TKind Kind;
	CSceneClass *Owner;
	uint Index;
};

std::string nameOfNode(const CNodeImpl *node)
{
	return node->userName().toUtf8();
}

// The nodes an object serves, for a sentence that says where to find it: the referrers of the object are followed
// up to the first node on each way (a modifier: its derived object, then the node that shows it), as "the node
// 'Box01'" or "the nodes 'Box01' and 'Box02'"; empty when no node is found that way
std::string nodesServed(const CReferrerIndex &uses, const CSceneClass *object)
{
	std::vector<std::string> names;
	std::set<const CSceneClass *> seen;
	std::vector<const CSceneClass *> now(1, object);
	seen.insert(object);
	// (a derived object can be under another one: a few steps reach the node of any modifier stack)
	for (uint depth = 0; depth < 8 && !now.empty(); ++depth)
	{
		std::vector<const CSceneClass *> next;
		for (size_t i = 0; i < now.size(); ++i)
		{
			const std::vector<SReferrer> &refs = uses.referrers(now[i]);
			for (size_t r = 0; r < refs.size(); ++r)
			{
				const CSceneClass *owner = refs[r].Owner;
				if (!owner || !seen.insert(owner).second || CReferrerIndex::isMaterialLibrary(owner) || CReferrerIndex::isMaterialEditorSlots(owner)) continue;
				if (const CNodeImpl *node = dynamic_cast<const CNodeImpl *>(owner)) names.push_back("'" + nameOfNode(node) + "'");
				else next.push_back(owner);
			}
		}
		now.swap(next);
	}
	if (names.empty()) return std::string();
	if (names.size() == 1) return "the node " + names[0];
	std::string s = "the nodes ";
	const size_t shown = names.size() > 4 ? 3 : names.size();
	for (size_t i = 0; i < shown; ++i)
		s += (i == 0 ? "" : (i + 1 == shown && shown == names.size() ? " and " : ", ")) + names[i];
	if (shown < names.size()) s += NLMISC::toString(" and %u more", (uint32)(names.size() - shown));
	return s;
}

// The uses of a material that such an edit changes, the use by \a but aside (the NeL Material that holds the
// Standard material under it). A sample slot of the modelling program's material editor is no such use: it goes
// on showing the material it shows (the program gives the material of a slot a custom attribute container of
// its own, which this edit does not make); sampleSlots counts them. False with why at the first use the edit
// neither changes nor leaves.
bool usesToChange(const CReferrerIndex &uses, const CSceneClass *material, const CSceneClass *but, std::vector<SUseOfMaterial> &out, uint &sampleSlots,
    std::string &why)
{
	out.clear();
	sampleSlots = 0;
	const std::vector<SReferrer> &refs = uses.referrers(material);
	for (size_t r = 0; r < refs.size(); ++r)
	{
		CSceneClass *owner = refs[r].Owner;
		if (owner == but) continue;
		SUseOfMaterial use;
		use.Owner = owner;
		use.Index = 0;
		if (CNodeImpl *node = dynamic_cast<CNodeImpl *>(owner))
		{
			if (refs[r].Slot != (sint32)CNodeImpl::MaterialReference)
			{
				why = NLMISC::toString("the node '%s' holds it at its reference %d, which is not the material of a node", nameOfNode(node).c_str(), refs[r].Slot);
				return false;
			}
			use.Kind = SUseOfMaterial::UseNode;
			out.push_back(use);
		}
		else if (CMultiMtl *multi = dynamic_cast<CMultiMtl *>(owner))
		{
			if (refs[r].Slot < 1)
			{
				why = "the Multi/Sub-Object '" + multi->name() + "' holds it in the place of its parameter block";
				return false;
			}
			use.Kind = SUseOfMaterial::UseSlot;
			use.Index = (uint)(refs[r].Slot - 1);
			out.push_back(use);
		}
		else if (CReferrerIndex::isMaterialEditorSlots(owner))
		{
			++sampleSlots;
		}
		else if (CReferrerIndex::isMaterialLibrary(owner))
		{
			if (refs[r].Slot < 0)
			{
				why = "the scene's material library holds it otherwise than as a reference";
				return false;
			}
			use.Kind = SUseOfMaterial::UseList;
			use.Index = (uint)refs[r].Slot;
			out.push_back(use);
		}
		else if (CNelMaterial *nel = dynamic_cast<CNelMaterial *>(owner))
		{
			why = refs[r].Slot == 0 ? "it is the Standard material under the NeL Material '" + nel->name() + "' already" : "the NeL Material '" + nel->name() + "' holds it at another place than the material under it";
			return false;
		}
		else
		{
			// the parameter block of a Multi/Sub-Object may list the material of a slot again: that element goes with
			// the slot (CMultiMtl::setSubMaterial)
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(owner);
			bool ofSlot = false;
			if (pb2 && refs[r].Slot < 0 && refs[r].Slot > -0x40000000)
			{
				const uint element = (uint)(-1 - refs[r].Slot);
				const std::vector<SReferrer> &holders = uses.referrers(pb2);
				for (size_t h = 0; h < holders.size() && !ofSlot; ++h)
				{
					const CMultiMtl *holder = dynamic_cast<const CMultiMtl *>(holders[h].Owner);
					ofSlot = holder && holder->paramsBlock() == pb2 && element + 1 < holder->nbReferences() && holder->getReference(element + 1) == material;
				}
			}
			if (!ofSlot)
			{
				// (named with the nodes it serves: a scene may have the same kind of holder on many nodes)
				const std::string nodes = nodesServed(uses, owner);
				why = "it is also used by " + uses.describe(refs[r]) + (nodes.empty() ? std::string() : " on " + nodes) + ", which the edit does not change";
				return false;
			}
		}
	}
	return true;
}

// Gives a use another material; false with why
bool changeUse(const SUseOfMaterial &use, CReferenceMaker *material, std::string &why)
{
	switch (use.Kind)
	{
	case SUseOfMaterial::UseNode:
		return static_cast<CNodeImpl *>(use.Owner)->setMaterial(material, why);
	case SUseOfMaterial::UseSlot:
		return static_cast<CMultiMtl *>(use.Owner)->setSubMaterial(use.Index, material, why);
	case SUseOfMaterial::UseList:
		break;
	}
	CReferenceMaker *list = dynamic_cast<CReferenceMaker *>(use.Owner);
	if (!list)
	{
		why = "the scene's material library holds no references";
		return false;
	}
	return list->replaceReference(use.Index, material, why);
}

// Whether a use can be given another material, in the form the file stores it; false with why
bool canChangeUse(const SUseOfMaterial &use, const CReferenceMaker *material, std::string &why)
{
	switch (use.Kind)
	{
	case SUseOfMaterial::UseNode: {
		const CNodeImpl *node = static_cast<const CNodeImpl *>(use.Owner);
		if (node->canSetMaterial(material, why)) return true;
		why = "the node '" + nameOfNode(node) + "' does not take another material: " + why;
		return false;
	}
	case SUseOfMaterial::UseSlot: {
		const CMultiMtl *multi = static_cast<const CMultiMtl *>(use.Owner);
		if (multi->canSetSubMaterial(use.Index, why)) return true;
		why = NLMISC::toString("slot %u of the Multi/Sub-Object '%s' does not take another material: ", use.Index + 1, multi->name().c_str()) + why;
		return false;
	}
	case SUseOfMaterial::UseList:
		break;
	}
	const CReferenceMaker *list = dynamic_cast<const CReferenceMaker *>(use.Owner);
	if (!list)
	{
		why = "the scene's material library holds no references";
		return false;
	}
	if (list->canReplaceReference(use.Index, why)) return true;
	why = "the scene's material library does not take another material in the place of this one: " + why;
	return false;
}

// The flags of a material (chunk 0x4003, in its base container 0x4000 or bare on the object); false without one
bool flagsOf(const CSceneClass *material, uint32 &flags)
{
	const CStorageContainer::TStorageObjectContainer &orphans = material->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		const CStorageRaw *raw = nullptr;
		if (it->first == 0x4003) raw = dynamic_cast<const CStorageRaw *>(it->second);
		else if (it->first == 0x4000)
		{
			const CStorageContainer *base = dynamic_cast<const CStorageContainer *>(it->second);
			raw = base ? dynamic_cast<const CStorageRaw *>(base->findStorageObject(0x4003)) : nullptr;
		}
		if (raw && raw->getU32(flags)) return true;
	}
	return false;
}

// A map of the Standard material that a texture slot of the NeL Material takes: its storage index, -1 for
// none. False with why for a map that is no texture map or no object of the scene.
bool mapForSlot(const CStdMat2 *standard, uint mapSlot, bool onlyEnabled, const char *label, sint32 &index, std::string &why)
{
	index = -1;
	bool enabled = false;
	CSceneClass *texmap = nullptr;
	if (!CStdMat2::mapOf(standard, mapSlot, enabled, texmap) || !texmap) return true;
	if (onlyEnabled && !enabled) return true;
	uint32 at = 0;
	if (texmap->classDesc()->superClassId() != PMB_SCLASS_TEXMAP || !standard->container() || !standard->container()->findStorageIndex(texmap, at))
	{
		why = std::string("its ") + label + " map is no texture map of the scene";
		return false;
	}
	index = (sint32)at;
	return true;
}

// The Specular map of the Standard material as texture slot 2: its storage index, -1 for none. As stored it
// is the map that is there and switched on; told to take it, a material without the map is refused
bool specularForSlot(const CStdMat2 *standard, CNelMaterial::TSpecularTexture specular, sint32 &index, std::string &why)
{
	index = -1;
	if (specular == CNelMaterial::NoSpecularTexture) return true;
	if (!mapForSlot(standard, CStdMat2::MapSpecular, specular == CNelMaterial::SpecularAsStored, "Specular", index, why)) return false;
	if (specular == CNelMaterial::SpecularTexture && index < 0)
	{
		why = "the Standard material has no Specular map to make the second texture of";
		return false;
	}
	return true;
}

// A fault the tests of a caller make in the next makeOver (CNelMaterial::failNextMakeOverForTests)
enum TFailForTests
{
	FailNone,
	FailAndTakeBack,
	FailAndKeep
};
TFailForTests s_FailNextMakeOver = FailNone;

// The basic values of the NeL Material and the values of the Standard material they are taken from
struct SBasicValue
{
	const char *Name;
	CStdMat2::TValue Value;
	// 'b' a boolean, 'f' a float, 'c' a color
	char Kind;
};
const SBasicValue s_BasicValues[] = {
	{ "bTwoSided", CStdMat2::TwoSided, 'b' },
	{ "cAmbient", CStdMat2::Ambient, 'c' },
	{ "cDiffuse", CStdMat2::Diffuse, 'c' },
	{ "pOpacity", CStdMat2::Opacity, 'f' },
	{ "cSpecular", CStdMat2::Specular, 'c' },
	{ "pSpecularLevel", CStdMat2::SpecularLevel, 'f' },
	{ "pGlossiness", CStdMat2::Glossiness, 'f' },
	{ "cSelfIllumColor", CStdMat2::SelfIllumColor, 'c' },
	{ "pSelfIllumAmount", CStdMat2::SelfIllumAmount, 'f' },
	{ "bUseSelfIllumColor", CStdMat2::UseSelfIllumColor, 'b' },
};

// Everything that holds the NeL Material holds the Standard material again, the objects go (the last \a objects
// of the scene), and with them the class entry and the definition the edit added. Every step that can refuse is
// checked before anything is changed: false with why and nothing changed (asBefore true). What a step of makeOver
// that fails calls too (made.Material then NULL when the material was not made).
bool undoOver(CScene *scene, CClassDirectory3 *classDirectory, CConfig *config, const CNelMaterial::SOver &made, uint objects, std::string &why, bool &asBefore)
{
	asBefore = true;
	CSceneClassContainer *container = scene->container();
	std::vector<SUseOfMaterial> list;
	if (made.Material)
	{
		const CReferrerIndex uses(container);
		uint sampleSlots = 0;
		if (!usesToChange(uses, made.Material, nullptr, list, sampleSlots, why)) return false;
		if (sampleSlots)
		{
			why = "a sample slot of the material editor holds the NeL Material";
			return false;
		}
		for (size_t i = 0; i < list.size(); ++i)
			if (!canChangeUse(list[i], made.Standard, why)) return false;
	}
	// (the holders of the material are given the Standard material first: their references to it do not count)
	if (!container->canRemoveLast(objects, why, made.Material)) return false;
	if (made.AddsDefinition && !config->canRemoveLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, why)) return false;
	if (made.AddsClassEntry && !classDirectory->canRemoveLastEntry(CNelMaterial::SuperClassId, CNelMaterial::ClassId, made.ClassIndex, why)) return false;
	// what was checked above is what is done below: a step that still refuses leaves the parse changed (asBefore false)
	asBefore = false;
	for (size_t i = 0; i < list.size(); ++i)
		if (!changeUse(list[i], made.Standard, why)) return false;
	if (!container->removeLast(objects, why)) return false;
	if (made.AddsDefinition && !config->removeLastScriptClass(CNelMaterial::SuperClassId, CNelMaterial::ClassId, why)) return false;
	if (made.AddsClassEntry && !classDirectory->removeLastEntry(CNelMaterial::SuperClassId, CNelMaterial::ClassId, made.ClassIndex, why)) return false;
	return true;
}

} /* anonymous namespace */

bool CNelMaterial::buildContent(uint16 sceneVersion, bool wideHeaders, const std::vector<sint32> &references, const std::vector<uint8> &nameBytes, uint32 flags,
    std::vector<uint8> &content, std::string &why)
{
	const bool wide = wideHeaders;
	content.clear();
	if (sceneVersion != Version9 && sceneVersion != Version2010)
	{
		why = NLMISC::toString("a NeL Material is built for files of the Scene versions 0x%04x and 0x%04x, this file is 0x%04x", (uint32)Version9, (uint32)Version2010,
		    (uint32)sceneVersion);
		return false;
	}
	{
		std::vector<uint8> refs;
		std::vector<bool> filled(references.size(), false);
		for (size_t i = 0; i < references.size(); ++i)
		{
			bytesPut32(refs, (uint32)references[i]);
			filled[i] = references[i] >= 0;
		}
		bytesPutLeaf(content, 0x2034, refs, wide);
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
	{
		// the script version and the number of its blocks
		std::vector<uint8> version;
		bytesPut32(version, Version14);
		bytesPut32(version, Version14Blocks);
		bytesPutLeaf(content, 0x0010, version, wide);
	}
	// the name, the flags, and the two chunks every material of the graphics repository stores with one value
	bytesPutLeaf(content, 0x4001, nameBytes, wide);
	bytesPutLeaf32(content, 0x4003, flags, wide);
	bytesPutLeaf32(content, 0x4020, 0, wide);
	{
		std::vector<uint8> last(12, (uint8)0);
		bytesPutFloat(last, 1.0f);
		bytesPutLeaf(content, 0x4030, last, wide);
	}
	return true;
}

bool CNelMaterial::canMakeOver(CScene *scene, CClassDirectory3 *classDirectory, const CConfig *config, const CStdMat2 *standard, SOver &plan, std::string &why,
    TSpecularTexture specular)
{
	plan = SOver();
	if (!scene || !classDirectory || !standard)
	{
		why = "no scene, class directory or material";
		return false;
	}
	CSceneClassContainer *container = scene->container();
	if (!container || container->storageObjectCount() == 0 || !container->scene())
	{
		why = "the scene is not parsed";
		return false;
	}
	if (!layoutVersionKnown(scene->version(), why)) return false;
	uint32 standardIndex = 0;
	if (standard->container() != container || !container->findStorageIndex(standard, standardIndex))
	{
		why = "the material is none of this scene";
		return false;
	}
	if (!config)
	{
		why = "the definitions of the scripted classes of the file (its Config stream) were not read";
		return false;
	}
	// the definition the file stores is the one the material is built from, or the file has none
	{
		std::vector<uint8> stored;
		if (config->scriptClassBytes(SuperClassId, ClassId, stored))
		{
			SScriptValue definition;
			definitionOfVersion14(definition);
			std::vector<uint8> written;
			CConfig::buildScriptClassBytes(SuperClassId, ClassId, definition, written);
			if (stored != written)
			{
				why = NLMISC::toString("the file stores another definition of the NeL Material script than the one of script version %u that a NeL Material is "
				                       "made of (its NeL Materials were saved by another version of the script)",
				    Version14);
				return false;
			}
		}
		else
		{
			if (!config->canAddScriptClass(SuperClassId, ClassId, why)) return false;
			plan.AddsDefinition = true;
		}
	}
	// the classes of the new objects
	uint16 classIndex = 0;
	if (!classDirectory->findIndex(CParamBlock2::SuperClassId, CParamBlock2::ClassId, classIndex))
	{
		why = "the class directory of the file has no parameter block class";
		return false;
	}
	plan.AddsClassEntry = !classDirectory->findIndex(SuperClassId, ClassId, classIndex);
	if (plan.AddsClassEntry && !classDirectory->canCreateIndex(&NelMaterialClassDesc, why)) return false;
	// (a new entry is the last one)
	plan.ClassIndex = plan.AddsClassEntry ? classDirectory->entryCount() : classIndex;
	// what the new material takes of the Standard material
	uint32 flags = 0;
	if (!flagsOf(standard, flags))
	{
		why = "the Standard material stores no flags chunk (0x4003)";
		return false;
	}
	sint32 map = -1;
	if (!mapForSlot(standard, CStdMat2::MapDiffuse, false, "Diffuse", map, why) || !specularForSlot(standard, specular, map, why)) return false;
	plan.SpecularSlot = map >= 0;
	// its uses
	const CReferrerIndex uses(container);
	if (!uses.unreadUsers().empty())
	{
		why = "the file holds objects whose references the library does not read (" + uses.describeUnreadUsers() + "): whether one of them uses the material cannot be told";
		return false;
	}
	std::vector<SUseOfMaterial> list;
	if (!usesToChange(uses, standard, nullptr, list, plan.SampleSlots, why)) return false;
	for (size_t i = 0; i < list.size(); ++i)
	{
		if (!canChangeUse(list[i], standard, why)) return false;
		if (list[i].Kind == SUseOfMaterial::UseNode) ++plan.Nodes;
		else if (list[i].Kind == SUseOfMaterial::UseSlot) ++plan.Slots;
		else plan.Library = true;
	}
	if (plan.Nodes == 0 && plan.Slots == 0)
	{
		why = "no node and no slot of a Multi/Sub-Object holds the material: a NeL Material nothing uses is one the modelling program does not keep";
		return false;
	}
	// what the new material takes of the Standard material that is no map (after the holders: a material that is no
	// candidate says why it is none first)
	if (!standard->nameBytes())
	{
		why = "the Standard material stores no name (chunk 0x4001), which the NeL Material takes from it: give it a name in the modelling program";
		return false;
	}
	// the basic values a controller drives: the material gets their value at the time of the file (the time the export
	// plugin and the editor show the scene at), which the library must read (a value it does not read would be no value
	// the material is given)
	for (size_t v = 0; v < sizeof(s_BasicValues) / sizeof(s_BasicValues[0]); ++v)
	{
		uint16 id = 0;
		const CParamBlock2 *from = CStdMat2::valueBlockOf(standard, s_BasicValues[v].Value, id);
		const CParamBlock2::SParam *p = from ? from->findParam(id) : NULL;
		if (p && p->HasConstant && !p->IsTab) continue;
		float f = 0.0f, c[3] = { 0.0f, 0.0f, 0.0f };
		const char kind = s_BasicValues[v].Kind;
		bool read = false;
		try
		{
			read = from && ((kind == 'f' && from->getFloatAtFileTime(id, f)) || (kind == 'c' && from->getColorAtFileTime(id, c)));
		}
		catch (const EValueAtTime &e)
		{
			why = std::string("the value ") + s_BasicValues[v].Name + " of the Standard material is driven by a controller whose value the library does not read: "
			    + e.text() + ". Give it a value without a controller in the modelling program, or save the file at frame 0";
			return false;
		}
		if (!read)
		{
			why = std::string("the value ") + s_BasicValues[v].Name + " of the Standard material is not stored as a constant, and the library does not read "
			    + "what drives it: give it a value without a controller in the modelling program";
			return false;
		}
		plan.NotConstant.push_back(s_BasicValues[v].Name);
	}
	plan.FirstIndex = container->storageObjectCount() - 1;
	plan.Objects = Version14Blocks + 1;
	plan.MaterialIndex = plan.FirstIndex + Version14Blocks;
	plan.StandardIndex = standardIndex;
	return true;
}

bool CNelMaterial::makeOver(CScene *scene, CClassDirectory3 *classDirectory, CConfig *config, CStdMat2 *standard, SOver &made, std::string &why,
    TSpecularTexture specular, bool *asBefore)
{
	if (asBefore) *asBefore = true;
	if (!canMakeOver(scene, classDirectory, config, standard, made, why, specular)) return false;
	// (named again below, with what the library read of each)
	made.NotConstant.clear();
	CSceneClassContainer *container = scene->container();
	made.Standard = standard;
	uint32 standardIndex = 0;
	container->findStorageIndex(standard, standardIndex);
	uint16 blockClass = 0, materialClass = 0;
	classDirectory->findIndex(CParamBlock2::SuperClassId, CParamBlock2::ClassId, blockClass);
	if (made.AddsClassEntry) materialClass = classDirectory->getOrCreateIndex(&NelMaterialClassDesc);
	else classDirectory->findIndex(SuperClassId, ClassId, materialClass);
	uint added = 0;
	std::string failed;
	SScriptClassDef def;
	SScriptValue written;
	if (made.AddsDefinition) definitionOfVersion14(written);
	if (materialClass != made.ClassIndex) failed = "the class entry of the NeL Material is not where the check said it would be";
	if (!failed.empty() || (made.AddsDefinition && !config->addScriptClass(SuperClassId, ClassId, written, failed)))
	{
		// nothing but the class entry was made
		std::string undone;
		if (made.AddsClassEntry && !classDirectory->removeLastEntry(SuperClassId, ClassId, materialClass, undone))
		{
			failed += " (and the class entry made could not be taken out again: " + undone + ")";
			if (asBefore) *asBefore = false;
		}
		made = SOver();
		why = failed;
		return false;
	}
	if (!definition(*config, def, failed) || def.Blocks.size() != Version14Blocks) failed = failed.empty() ? std::string("the definition of the script does not have its nine blocks") : failed;

	// the nine blocks, then the material: the blocks name it by the storage index it will have. Their chunks
	// have headers of the width the chunks of the Standard material have: the file's
	const bool wide = standard->chunksWere64Bit();
	const uint32 materialIndex = made.FirstIndex + Version14Blocks;
	const sint32 texturesBlock = def.findBlock("textures");
	for (uint b = 0; failed.empty() && b < Version14Blocks; ++b)
	{
		std::vector<sint32> references;
		if ((sint32)b == texturesBlock)
		{
			// texture slot 1 is the Diffuse map of the Standard material; slot 2 its Specular map when that is
			// there and switched on. The textures are the last parameters of the block, and its only references
			const sint32 firstTexture = def.Blocks[b].findParam("tTexture_1");
			if (firstTexture < 0 || def.Blocks[b].Params.size() - (size_t)firstTexture < 2)
			{
				failed = "the textures block of the definition has no texture slots";
			}
			else
			{
				references.assign(def.Blocks[b].Params.size() - (size_t)firstTexture, -1);
				if (mapForSlot(standard, CStdMat2::MapDiffuse, false, "Diffuse", references[0], failed))
					specularForSlot(standard, specular, references[1], failed);
			}
		}
		// (the state of a block the program keeps in its chunk 0x000c: 1 on every block of a material of the
		// graphics repository but the textures block)
		std::vector<uint8> content;
		if (failed.empty() && CParamBlock2::buildContent(def.Blocks[b], scene->version(), wide, materialClass, materialIndex, (sint32)b == texturesBlock ? 0 : 1, references, content, failed)
		    && container->appendObject(blockClass, content, failed, &made.Unverified))
			++added;
		else if (failed.empty())
			failed = "a block of the new material was not made";
	}
	if (failed.empty())
	{
		std::vector<sint32> references;
		references.push_back((sint32)standardIndex);
		for (uint b = 0; b < Version14Blocks; ++b)
			references.push_back((sint32)(made.FirstIndex + b));
		uint32 flags = 0;
		flagsOf(standard, flags);
		// (canMakeOver refused a material without a name)
		const std::vector<uint8> *name = standard->nameBytes();
		std::vector<uint8> content;
		if (buildContent(scene->version(), wide, references, *name, flags, content, failed))
		{
			made.Material = dynamic_cast<CNelMaterial *>(container->appendObject(materialClass, content, failed, &made.Unverified));
			if (made.Material) ++added;
			else if (failed.empty()) failed = "the object added is no NeL Material";
		}
	}
	// the material is what the definition says, and its ten basic values are those of the Standard material
	if (failed.empty() && !made.Material->checkBlocks(def, failed) && failed.empty()) failed = "the blocks of the new material do not match the definition";
	for (size_t v = 0; failed.empty() && v < sizeof(s_BasicValues) / sizeof(s_BasicValues[0]); ++v)
	{
		const SBasicValue &basic = s_BasicValues[v];
		CParamBlock2 *to = nullptr;
		uint16 toId = 0;
		if (!made.Material->findParam(def, basic.Name, to, toId, failed)) break;
		uint16 fromId = 0;
		CParamBlock2 *from = CStdMat2::valueBlockOf(standard, basic.Value, fromId);
		const CParamBlock2::SParam *p = from ? from->findParam(fromId) : nullptr;
		bool set = true;
		if (p && p->HasConstant && !p->IsTab)
		{
			if (basic.Kind == 'b') set = to->setBool(toId, p->I != 0);
			else if (basic.Kind == 'f') set = to->setFloat(toId, p->F[0]);
			else set = to->setColor(toId, p->F);
		}
		else
		{
			// no constant: a controller drives the value (canMakeOver refused a value it does not read)
			float f = 0.0f, c[3] = { 0.0f, 0.0f, 0.0f };
			if (basic.Kind == 'f' && from && from->getFloatAtFileTime(fromId, f)) set = to->setFloat(toId, f);
			else if (basic.Kind == 'c' && from && from->getColorAtFileTime(fromId, c)) set = to->setColor(toId, c);
			else set = false;
			made.NotConstant.push_back(basic.Name);
		}
		if (!set) failed = std::string("the parameter '") + basic.Name + "' of the new material did not take its value";
	}
	if (failed.empty() && s_FailNextMakeOver != FailNone) failed = "a fault made by a test after the objects were added";
	// everything that held the Standard material holds the NeL Material
	if (failed.empty())
	{
		// (the new material holds the Standard material now: that use is not one to change)
		const CReferrerIndex uses(container);
		std::vector<SUseOfMaterial> list;
		uint sampleSlots = 0;
		if (usesToChange(uses, standard, made.Material, list, sampleSlots, failed))
		{
			for (size_t i = 0; failed.empty() && i < list.size(); ++i)
				if (!changeUse(list[i], made.Material, failed) && failed.empty()) failed = "a use of the Standard material did not take the new material";
		}
	}
	if (!failed.empty())
	{
		std::string undone;
		bool intact = true;
		const TFailForTests fault = s_FailNextMakeOver;
		s_FailNextMakeOver = FailNone;
		if (fault == FailAndKeep) undone = "a fault made by a test keeps it";
		if (fault == FailAndKeep || !undoOver(scene, classDirectory, config, made, added, undone, intact))
		{
			failed += " (and what was made could not be taken out again: " + undone + ")";
			if (asBefore) *asBefore = false;
		}
		made = SOver();
		why = failed;
		return false;
	}
	return true;
}

void CNelMaterial::failNextMakeOverForTests(bool keep)
{
	s_FailNextMakeOver = keep ? FailAndKeep : FailAndTakeBack;
}

bool CNelMaterial::takeOff(CScene *scene, CClassDirectory3 *classDirectory, CConfig *config, const SOver &made, std::string &why, bool *asBefore)
{
	if (asBefore) *asBefore = true;
	if (!scene || !classDirectory || !config || !made.Material || !made.Standard)
	{
		why = "no scene, class directory, Config or material";
		return false;
	}
	CSceneClassContainer *container = scene->container();
	const uint32 count = container ? container->storageObjectCount() : 0;
	if (count < made.Objects + 1 || made.FirstIndex + made.Objects != count - 1 || container->getByStorageIndex(count - 2) != made.Material)
	{
		why = "the NeL Material is not the last object added to the scene: what was added after it is taken off first";
		return false;
	}
	bool intact = true;
	if (undoOver(scene, classDirectory, config, made, made.Objects, why, intact)) return true;
	if (asBefore) *asBefore = intact;
	return false;
}

bool CNelMaterial::findOver(CScene *scene, const SOver &record, SOver &found, std::string &why)
{
	found = record;
	found.Material = NULL;
	found.Standard = NULL;
	CSceneClassContainer *container = scene ? scene->container() : NULL;
	const uint32 count = container ? container->storageObjectCount() : 0;
	CNelMaterial *material = record.MaterialIndex < count ? dynamic_cast<CNelMaterial *>(container->getByStorageIndex(record.MaterialIndex)) : NULL;
	CStdMat2 *standard = record.StandardIndex < count ? dynamic_cast<CStdMat2 *>(container->getByStorageIndex(record.StandardIndex)) : NULL;
	if (!material || !standard || material->delegate() != standard)
	{
		why = NLMISC::toString("the object at storage index %u is no NeL Material over the Standard material at storage index %u", record.MaterialIndex,
		    record.StandardIndex);
		return false;
	}
	found.Material = material;
	found.Standard = standard;
	return true;
}

namespace {

bool sameNumber(uint32 a, uint32 b, const char *name, std::string &what)
{
	if (a == b) return true;
	what = NLMISC::toString("%s (%u and %u)", name, a, b);
	return false;
}

} /* anonymous namespace */

bool CNelMaterial::sameOver(const SOver &a, const SOver &b, std::string &what)
{
	return sameNumber(a.StandardIndex, b.StandardIndex, "the storage index of the Standard material", what)
	    && sameNumber(a.MaterialIndex, b.MaterialIndex, "the storage index of the NeL Material", what)
	    && sameNumber(a.FirstIndex, b.FirstIndex, "the storage index of the first object added", what) && sameNumber(a.Objects, b.Objects, "the objects added", what)
	    && sameNumber(a.ClassIndex, b.ClassIndex, "the class index of the NeL Material", what)
	    && sameNumber(a.AddsClassEntry ? 1 : 0, b.AddsClassEntry ? 1 : 0, "whether the class entry is added", what)
	    && sameNumber(a.AddsDefinition ? 1 : 0, b.AddsDefinition ? 1 : 0, "whether the definition of the script is added", what)
	    && sameNumber(a.Nodes, b.Nodes, "the nodes that held the material", what) && sameNumber(a.Slots, b.Slots, "the slots of Multi/Sub-Objects that held the material", what)
	    && sameNumber(a.Library ? 1 : 0, b.Library ? 1 : 0, "whether the scene's material library listed the material", what)
	    && sameNumber(a.SampleSlots, b.SampleSlots, "the sample slots that show the material", what)
	    && sameNumber(a.SpecularSlot ? 1 : 0, b.SpecularSlot ? 1 : 0, "whether the Specular map is the second texture", what);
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
