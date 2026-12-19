/**
 * \file std_mat_2.cpp
 * \brief CStdMat2
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CStdMat2
 */

/*
 * Copyright (C) 2012  by authors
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
#include "std_mat_2.h"

// STL includes
#include <algorithm>

// NeL includes
#include <nel/misc/ucstring.h>

// Project includes
#include "../scene.h"
#include "texmap_container.h"

using namespace std;

#define PMB_SCLASS_SHADER 0x000010b0
#define PMB_STD_MAPS_ENABLES 0
#define PMB_STD_MAPS_MAPS 1

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

namespace {

const NLMISC::CClassId s_BlinnClassId(0x00000038, 0x00000000);

} /* anonymous namespace */

CStdMat2::CStdMat2(CScene *scene) : CStdMat(scene)
{

}

CStdMat2::~CStdMat2()
{

}

const ucstring CStdMat2::DisplayName = ucstring("Standard");
const char *CStdMat2::InternalName = "StdMat2";
const NLMISC::CClassId CStdMat2::ClassId = NLMISC::CClassId(0x00000002, 0x00000000);
const TSClassId CStdMat2::SuperClassId = 0x00000c00;
const CStdMat2ClassDesc StdMat2ClassDesc(&DllPluginDescBuiltin);

void CStdMat2::parse(uint16 version, uint filter)
{
	CStdMat::parse(version);
}

void CStdMat2::clean()
{
	CStdMat::clean();
}

void CStdMat2::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CStdMat::build(version);
}

void CStdMat2::disown()
{
	CStdMat::disown();
}

void CStdMat2::init()
{
	CStdMat::init();
}

bool CStdMat2::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CStdMat::inherits(classId);
}

const ISceneClassDesc *CStdMat2::classDesc() const
{
	return &StdMat2ClassDesc;
}

const char *CStdMat2::valueName(TValue v)
{
	static const char *names[NumValues] = { "twoSided", "opacity", "ambient", "diffuse", "specular", "specularLevel", "glossiness", "selfIllumColor", "selfIllumAmount", "useSelfIllumColor", "opacityType" };
	return (uint)v < (uint)NumValues ? names[v] : "?";
}

CParamBlock2 *CStdMat2::blockOf(const CReferenceMaker *mtl, uint16 blockId)
{
	return CParamBlock2::positionalBlockById(mtl, blockId);
}

CReferenceMaker *CStdMat2::shaderOf(const CReferenceMaker *mtl)
{
	for (uint i = 0; mtl && i < mtl->nbReferences(); ++i)
	{
		CReferenceMaker *r = mtl->getReference(i);
		if (r && r->classDesc()->superClassId() == PMB_SCLASS_SHADER) return r;
	}
	return nullptr;
}

CParamBlock2 *CStdMat2::shaderParamsOf(const CReferenceMaker *mtl)
{
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(shaderOf(mtl), blocks);
	return blocks.empty() ? nullptr : blocks[0];
}

CParamBlock2 *CStdMat2::valueBlockOf(const CReferenceMaker *mtl, TValue v, uint16 &id)
{
	switch (v)
	{
	case TwoSided: id = 2; return blockOf(mtl, BlockShader);
	case OpacityType: id = 0; return blockOf(mtl, BlockExtended);
	case Opacity: id = 1; return blockOf(mtl, BlockExtended);
	case Ambient: id = 0; return shaderParamsOf(mtl);
	case Diffuse: id = 1; return shaderParamsOf(mtl);
	case Specular: id = 2; return shaderParamsOf(mtl);
	case UseSelfIllumColor: id = 6; return shaderParamsOf(mtl);
	case SelfIllumAmount: id = 7; return shaderParamsOf(mtl);
	case SelfIllumColor: id = 8; return shaderParamsOf(mtl);
	case SpecularLevel: id = 9; return shaderParamsOf(mtl);
	case Glossiness: id = 10; return shaderParamsOf(mtl);
	default: id = 0; return nullptr;
	}
}

const CParamBlock2::SParam *CStdMat2::valueParamOf(const CReferenceMaker *mtl, TValue v)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlockOf(mtl, v, id);
	return pb2 ? pb2->findParam(id) : nullptr;
}

uint CStdMat2::mapCountOf(const CReferenceMaker *mtl)
{
	CParamBlock2 *maps = blockOf(mtl, BlockMaps);
	const CParamBlock2::SParam *en = maps ? maps->findParam(PMB_STD_MAPS_ENABLES) : nullptr;
	const CParamBlock2::SParam *tex = maps ? maps->findParam(PMB_STD_MAPS_MAPS) : nullptr;
	if (!en || !tex) return 0;
	return (uint)std::min(en->TabI.size(), tex->TabI.size());
}

bool CStdMat2::mapOf(const CReferenceMaker *mtl, uint i, bool &enabled, CSceneClass *&texmap)
{
	CParamBlock2 *maps = blockOf(mtl, BlockMaps);
	const CParamBlock2::SParam *en = maps ? maps->findParam(PMB_STD_MAPS_ENABLES) : nullptr;
	const CParamBlock2::SParam *tex = maps ? maps->findParam(PMB_STD_MAPS_MAPS) : nullptr;
	if (!en || !tex || i >= en->TabI.size() || i >= tex->TabI.size()) return false;
	enabled = en->TabI[i] != 0;
	texmap = maps->tabReference(PMB_STD_MAPS_MAPS, i);
	return true;
}

CSceneClass *CStdMat2::subTexmapOf(const CReferenceMaker *mtl, uint i)
{
	const CTexmapContainer *tm = mtl && mtl->nbReferences() > 1 ? dynamic_cast<const CTexmapContainer *>(mtl->getReference(1)) : nullptr;
	return tm ? dynamic_cast<CSceneClass *>(tm->map(i)) : nullptr;
}

bool CStdMat2::shaderIsBlinn() const
{
	CReferenceMaker *s = shader();
	return s && s->classDesc()->classId() == s_BlinnClassId;
}

CTexmapContainer *CStdMat2::texmaps() const
{
	return nbReferences() > 1 ? dynamic_cast<CTexmapContainer *>(getReference(1)) : nullptr;
}

bool CStdMat2::canSetValue(TValue v, std::string &why) const
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlockOf(this, v, id);
	const bool shaderValue = v != TwoSided && v != Opacity && v != OpacityType;
	if (shaderValue && !shaderIsBlinn())
	{
		why = "the shader is a " + (shader() ? ucstring(shader()->classDesc()->displayName()).toUtf8() : std::string("missing one")) + ", not Blinn";
		return false;
	}
	if (!pb2)
	{
		why = "the block that holds it is missing";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(id);
	if (!p)
	{
		why = "it is not stored";
		return false;
	}
	if (p->IsTab || !p->HasConstant)
	{
		CReferenceMaker *ctrl = pb2->refValue(*p);
		why = "a " + (ctrl ? ucstring(ctrl->classDesc()->displayName()).toUtf8() : std::string("missing")) + " controller drives it";
		return false;
	}
	const bool fits = (v == TwoSided || v == UseSelfIllumColor)                  ? CParamBlock2::typeIsBool(p->Type)
	    : (v == Ambient || v == Diffuse || v == Specular || v == SelfIllumColor) ? CParamBlock2::typeIsColor(p->Type)
	    : v == OpacityType                                                       ? CParamBlock2::typeIsInt(p->Type)
	                                                                             : CParamBlock2::typeIsFloat(p->Type);
	if (!fits)
	{
		why = "it is stored with another type";
		return false;
	}
	return pb2->canWrite(id, why);
}

bool CStdMat2::setBool(TValue v, bool value, std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlockOf(this, v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setBool(id, value)) return true;
	err = "the constant does not take a boolean";
	return false;
}

bool CStdMat2::setFloat(TValue v, float value, std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlockOf(this, v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setFloat(id, value)) return true;
	err = "the constant does not take a float";
	return false;
}

bool CStdMat2::setColor(TValue v, const float rgb[3], std::string &err)
{
	uint16 id;
	CParamBlock2 *pb2 = valueBlockOf(this, v, id);
	if (!canSetValue(v, err)) return false;
	if (pb2->setColor(id, rgb)) return true;
	err = "the constant does not take a colour";
	return false;
}

void CStdMat2::writtenObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &out) const
{
	CSceneClass *self = const_cast<CStdMat2 *>(this);
	if (CParamBlock2 *b = block(BlockShader)) out.push_back(std::make_pair((CSceneClass *)b, self));
	if (CParamBlock2 *b = block(BlockExtended)) out.push_back(std::make_pair((CSceneClass *)b, self));
	if (CParamBlock2 *b = block(BlockMaps)) out.push_back(std::make_pair((CSceneClass *)b, self));
	if (nbReferences() > 1 && getReference(1)) out.push_back(std::make_pair((CSceneClass *)getReference(1), self));
	CReferenceMaker *s = shader();
	if (!s) return;
	out.push_back(std::make_pair((CSceneClass *)s, self));
	if (CParamBlock2 *b = shaderParams()) out.push_back(std::make_pair((CSceneClass *)b, (CSceneClass *)s));
}

const char *CStdMat2::mapName(uint slot)
{
	static const char *names[12] = { "ambient", "diffuse", "specular", "specular level", "glossiness", "self-illumination", "opacity", "filter color", "bump",
		"reflection", "refraction", "displacement" };
	return slot < 12 ? names[slot] : "?";
}

bool CStdMat2::canSetMap(uint slot, bool setMap, std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	const std::string label = std::string("the ") + mapName(slot) + " map (slot " + NLMISC::toString(slot) + ") of the Standard material: ";
	CTexmapContainer *tm = texmaps();
	CParamBlock2 *maps = block(BlockMaps);
	const CParamBlock2::SParam *tex = maps ? maps->findParam(PMB_STD_MAPS_MAPS) : nullptr;
	const CParamBlock2::SParam *en = maps ? maps->findParam(PMB_STD_MAPS_ENABLES) : nullptr;
	uint32 mask;
	if (!tm || !tm->mask(mask))
	{
		why = label + "there is no Texmaps object with a 4-byte mask";
		return false;
	}
	if (setMap && (!tm->amountController(slot) || !tm->hasMapSlot(slot)))
	{
		why = label + "the Texmaps object has no amount controller and reference for it (adding them is a structural edit)";
		return false;
	}
	const bool tabs = tex && en && tex->IsTab && en->IsTab && tex->TabComplete && en->TabComplete && tex->baseType() == CParamBlock2::TYPE_TEXMAP
	    && en->baseType() == CParamBlock2::TYPE_BOOL && tex->TabI.size() > slot && en->TabI.size() > slot && tex->TabFlags.size() > slot && en->TabFlags.size() > slot
	    && (tex->TabFlags[slot] & 0x40) != 0 && (en->TabFlags[slot] & 0x40) != 0;
	if (!tabs)
	{
		why = label + "the maps block does not hold its enable and map elements in the known layout";
		return false;
	}
	std::string record;
	if (!maps->canWrite(PMB_STD_MAPS_MAPS, record) || !maps->canWrite(PMB_STD_MAPS_ENABLES, record))
	{
		why = label + record;
		return false;
	}
	return true;
}

bool CStdMat2::setMap(uint slot, CSceneClass *texmap, bool enabled, std::string &err)
{
	if (!canSetMap(slot, texmap != nullptr, err)) return false;
	uint32 index = 0;
	if (texmap && (!container() || texmap->container() != container() || !container()->findStorageIndex(texmap, index)))
	{
		err = "the texmap is not an object of this scene";
		return false;
	}
	CParamBlock2 *maps = block(BlockMaps);
	if (!maps->setTabRefIndex(PMB_STD_MAPS_MAPS, slot, texmap ? (sint32)index : -1) || !maps->setTabBool(PMB_STD_MAPS_ENABLES, slot, enabled))
	{
		err = std::string("the map table did not take the ") + mapName(slot) + " map";
		return false;
	}
	CTexmapContainer *tm = texmaps();
	if (!tm->setMap(slot, dynamic_cast<CReferenceMaker *>(texmap), err)) return false;
	// (the bit of the mask is the enable of the slot a second time, with a map in the slot or without one)
	return tm->setMaskBit(slot, enabled, err);
}

bool CStdMat2::canSetMapEnabled(uint slot, std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	const std::string label = std::string("the enable of the ") + mapName(slot) + " map (slot " + NLMISC::toString(slot) + ") of the Standard material: ";
	CParamBlock2 *maps = block(BlockMaps);
	const CParamBlock2::SParam *en = maps ? maps->findParam(PMB_STD_MAPS_ENABLES) : nullptr;
	const bool tab = en && en->IsTab && en->TabComplete && en->baseType() == CParamBlock2::TYPE_BOOL && en->TabI.size() > slot && en->TabFlags.size() > slot
	    && (en->TabFlags[slot] & 0x40) != 0;
	if (!tab)
	{
		why = label + "the maps block does not hold its enable element in the known layout";
		return false;
	}
	std::string record;
	if (!maps->canWrite(PMB_STD_MAPS_ENABLES, record))
	{
		why = label + record;
		return false;
	}
	// the mask of the Texmaps object holds the enable a second time
	uint32 mask;
	const CTexmapContainer *tm = texmaps();
	if (!tm || !tm->mask(mask) || slot >= 32)
	{
		why = label + "there is no Texmaps object with a 4-byte mask, which holds the enable too";
		return false;
	}
	return true;
}

bool CStdMat2::setMapEnabled(uint slot, bool enabled, std::string &err)
{
	if (!canSetMapEnabled(slot, err)) return false;
	if (!block(BlockMaps)->setTabBool(PMB_STD_MAPS_ENABLES, slot, enabled))
	{
		err = std::string("the map table did not take the enable of the ") + mapName(slot) + " map";
		return false;
	}
	return texmaps()->setMaskBit(slot, enabled, err);
}

bool CStdMat2::mapState(uint slot, bool &enabled, CSceneClass *&texmap, CReferenceMaker *&reference, bool &maskBit) const
{
	CTexmapContainer *tm = texmaps();
	uint32 mask;
	if (!tm || !tm->mask(mask) || slot >= 32 || !mapOf(this, slot, enabled, texmap)) return false;
	reference = tm->map(slot);
	maskBit = (mask & (1u << slot)) != 0;
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
