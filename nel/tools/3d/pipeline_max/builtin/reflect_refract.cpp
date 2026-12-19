/**
 * \file reflect_refract.cpp
 * \brief CReflectRefract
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
#include "reflect_refract.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "param_block_2.h"
#include "../stored_text.h"

using namespace std;

#define PMB_ACUBIC_BLOCK_ID 0
#define PMB_ACUBIC_SOURCE_PARAM 5
#define PMB_ACUBIC_BITMAP_NAMES_PARAM 10

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CReflectRefract::CReflectRefract(CScene *scene)
    : CTexmap(scene)
{
}

CReflectRefract::~CReflectRefract()
{
}

const ucstring CReflectRefract::DisplayName = ucstring("Reflect/Refract");
const char *CReflectRefract::InternalName = "ReflectRefract";
const NLMISC::CClassId CReflectRefract::ClassId = NLMISC::CClassId(0x00000250, 0x00000000);
const TSClassId CReflectRefract::SuperClassId = 0x00000c10;
const CReflectRefractClassDesc ReflectRefractClassDesc(&DllPluginDescBuiltin);

void CReflectRefract::parse(uint16 version, uint filter)
{
	CTexmap::parse(version);
}

void CReflectRefract::clean()
{
	CTexmap::clean();
}

void CReflectRefract::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CTexmap::build(version);
}

void CReflectRefract::disown()
{
	CTexmap::disown();
}

void CReflectRefract::init()
{
	CTexmap::init();
}

bool CReflectRefract::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CTexmap::inherits(classId);
}

const ISceneClassDesc *CReflectRefract::classDesc() const
{
	return &ReflectRefractClassDesc;
}

CParamBlock2 *CReflectRefract::paramsBlock() const
{
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(this, blocks);
	return blocks.empty() ? nullptr : blocks[0];
}

bool CReflectRefract::source(sint32 &out) const
{
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *p = pb2 && pb2->hasHeader() && pb2->blockId() == PMB_ACUBIC_BLOCK_ID ? pb2->findParam(PMB_ACUBIC_SOURCE_PARAM) : nullptr;
	if (!p || p->IsTab || !p->HasConstant || !CParamBlock2::typeIsInt(p->Type)) return false;
	out = p->I;
	return true;
}

bool CReflectRefract::bitmapNames(std::vector<std::string> &utf8, std::string &why) const
{
	utf8.clear();
	CParamBlock2 *pb2 = paramsBlock();
	if (!pb2 || !pb2->hasHeader() || pb2->blockId() != PMB_ACUBIC_BLOCK_ID)
	{
		why = "the texmap has no parameter block of block id 0";
		return false;
	}
	const CParamBlock2::SParam *p = pb2->findParam(PMB_ACUBIC_BITMAP_NAMES_PARAM);
	if (!p)
	{
		why = "its parameter block stores no parameter 10, the bitmap names";
		return false;
	}
	if (!p->IsTab || (p->baseType() != CParamBlock2::TYPE_FILENAME && p->baseType() != CParamBlock2::TYPE_STRING))
	{
		why = NLMISC::toString("parameter 10 of its parameter block is of type 0x%x, not a tab of file names", (uint32)p->Type);
		return false;
	}
	if (!p->TabComplete || p->TabS.size() != p->TabCount)
	{
		why = NLMISC::toString("the tab of bitmap names ends before its %u names", (uint32)p->TabCount);
		return false;
	}
	for (size_t i = 0; i < p->TabS.size(); ++i)
		utf8.push_back(storedTextToUtf8(p->TabS[i]));
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
