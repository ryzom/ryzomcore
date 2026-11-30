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

bool CStdMat2::canSetDiffuseMap(bool setMap, std::string &why) const
{
	CTexmapContainer *tm = texmaps();
	CParamBlock2 *maps = block(BlockMaps);
	const CParamBlock2::SParam *tex = maps ? maps->findParam(PMB_STD_MAPS_MAPS) : nullptr;
	const CParamBlock2::SParam *en = maps ? maps->findParam(PMB_STD_MAPS_ENABLES) : nullptr;
	uint32 mask;
	const uint e = MapDiffuse;
	const bool layout = tm && tm->mask(mask) && (!setMap || (tm->amountController(e) && tm->hasMapSlot(e))) && tex && en && tex->IsTab && en->IsTab && tex->TabComplete && en->TabComplete
	    && tex->baseType() == CParamBlock2::TYPE_TEXMAP && en->baseType() == CParamBlock2::TYPE_BOOL && tex->TabI.size() > e && en->TabI.size() > e
	    && tex->TabFlags.size() > e && en->TabFlags.size() > e && (tex->TabFlags[e] & 0x40) != 0 && (en->TabFlags[e] & 0x40) != 0;
	if (layout) return true;
	why = "the Standard material holds no diffuse map entry of the known layout";
	return false;
}

bool CStdMat2::setDiffuseMap(CSceneClass *texmap, std::string &err)
{
	if (!canSetDiffuseMap(texmap != nullptr, err)) return false;
	uint32 index = 0;
	if (texmap && (!container() || !container()->findStorageIndex(texmap, index)))
	{
		err = "the texmap is not an object of this scene";
		return false;
	}
	const uint e = MapDiffuse;
	CParamBlock2 *maps = block(BlockMaps);
	if (!maps->setTabRefIndex(PMB_STD_MAPS_MAPS, e, texmap ? (sint32)index : -1) || !maps->setTabBool(PMB_STD_MAPS_ENABLES, e, texmap != nullptr))
	{
		err = "the map table did not take the diffuse map";
		return false;
	}
	CTexmapContainer *tm = texmaps();
	if (!tm->setMap(e, dynamic_cast<CReferenceMaker *>(texmap), err)) return false;
	return tm->setMaskBit(e, texmap != nullptr, err);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
