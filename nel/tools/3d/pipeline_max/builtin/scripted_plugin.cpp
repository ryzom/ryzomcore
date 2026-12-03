/**
 * \file scripted_plugin.cpp
 * \brief CScriptedPlugin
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
#include "scripted_plugin.h"

// STL includes
#include <cstring>
#include <set>

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../scene_class.h"
#include "reference_maker.h"
#include "param_block_2.h"

using namespace std;

#define PMB_SCRIPTED_VERSION_CHUNK_ID 0x0010

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

bool CScriptedPlugin::scriptVersion(const CSceneClass *obj, uint32 &version, uint32 &blockCount)
{
	if (!obj) return false;
	const CStorageContainer::TStorageObjectContainer &orphans = obj->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != PMB_SCRIPTED_VERSION_CHUNK_ID) continue;
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (!raw || raw->Value.size() < 8) return false;
		memcpy(&version, &raw->Value[0], 4);
		memcpy(&blockCount, &raw->Value[4], 4);
		return true;
	}
	return false;
}

CParamBlock2 *CScriptedPlugin::definedBlock(const CReferenceMaker *obj, const SScriptBlockDef &block)
{
	if (!obj || block.RefIndex < 0 || (uint)block.RefIndex >= obj->nbReferences()) return nullptr;
	CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(obj->getReference((uint)block.RefIndex));
	if (!pb2 || !pb2->hasHeader() || (sint32)pb2->blockId() != block.BlockId) return nullptr;
	return pb2;
}

bool CScriptedPlugin::checkBlocks(const CReferenceMaker *obj, const SScriptClassDef &def, std::string &why)
{
	for (size_t b = 0; b < def.Blocks.size(); ++b)
	{
		const SScriptBlockDef &bd = def.Blocks[b];
		CParamBlock2 *pb2 = obj && bd.RefIndex >= 0 && (uint)bd.RefIndex < obj->nbReferences() ? dynamic_cast<CParamBlock2 *>(obj->getReference((uint)bd.RefIndex)) : nullptr;
		if (!pb2 || !pb2->hasHeader())
		{
			why = "the stored definition has a block '" + bd.Name + "' at reference " + NLMISC::toString(bd.RefIndex) + ", which the object does not hold";
			return false;
		}
		if ((sint32)pb2->blockId() != bd.BlockId || pb2->declaredParamCount() != bd.Params.size())
		{
			why = "its block '" + bd.Name + "' does not match the stored definition (block id or parameter count)";
			return false;
		}
		std::set<uint16> seen;
		for (size_t k = 0; k < pb2->params().size(); ++k)
		{
			const CParamBlock2::SParam &p = pb2->params()[k];
			if (p.Id >= bd.Params.size())
			{
				why = NLMISC::toString("its block '%s' stores a parameter of id %u, and the stored definition has %u", bd.Name.c_str(), (uint32)p.Id, (uint32)bd.Params.size());
				return false;
			}
			// A reader by id takes the first record of an id: a second one would be a value nothing reads
			if (!seen.insert(p.Id).second)
			{
				why = NLMISC::toString("its block '%s' stores two records of parameter '%s' (id %u)", bd.Name.c_str(), bd.Params[p.Id].Name.c_str(), (uint32)p.Id);
				return false;
			}
			uint16 type;
			if (!CParamBlock2::typeOfScriptKeyword(bd.Params[p.Id].Type, type))
			{
				why = NLMISC::toString("the stored definition gives parameter '%s' of block '%s' the type '%s', whose stored form is not known", bd.Params[p.Id].Name.c_str(), bd.Name.c_str(), bd.Params[p.Id].Type.c_str());
				return false;
			}
			if (type != p.Type)
			{
				why = NLMISC::toString("its block '%s' stores parameter '%s' with the type 0x%x, and the stored definition makes it a %s (0x%x)", bd.Name.c_str(), bd.Params[p.Id].Name.c_str(), (uint32)p.Type, bd.Params[p.Id].Type.c_str(), (uint32)type);
				return false;
			}
		}
	}
	return true;
}

bool CScriptedPlugin::checkPositionalBlocks(const CReferenceMaker *obj, const SScriptClassDef &def, uint count, std::string &why)
{
	std::vector<CParamBlock2 *> positional;
	CParamBlock2::positionalBlocks(obj, positional);
	for (uint b = 0; b < count; ++b)
	{
		CParamBlock2 *defined = obj && b < def.Blocks.size() && def.Blocks[b].RefIndex >= 0 && (uint)def.Blocks[b].RefIndex < obj->nbReferences()
		    ? dynamic_cast<CParamBlock2 *>(obj->getReference((uint)def.Blocks[b].RefIndex))
		    : nullptr;
		if (!defined || b >= positional.size() || positional[b] != defined)
		{
			why = "its block '" + (b < def.Blocks.size() ? def.Blocks[b].Name : NLMISC::toString(b)) + "' is not where a reader by position finds it";
			return false;
		}
	}
	return true;
}

bool CScriptedPlugin::checkDefinitionIds(const SScriptClassDef &def, const std::vector<SExpectedParam> &expected, std::string &why)
{
	for (size_t i = 0; i < expected.size(); ++i)
	{
		uint bi;
		uint16 id;
		if (!def.findParam(expected[i].Name, bi, id))
		{
			why = "the stored definition has no parameter '" + expected[i].Name + "'";
			return false;
		}
		if (bi != expected[i].Block || id != expected[i].Id)
		{
			why = "the stored definition puts '" + expected[i].Name + "' at block " + NLMISC::toString(bi) + " id " + NLMISC::toString(id) + ", where block "
			    + NLMISC::toString(expected[i].Block) + " id " + NLMISC::toString(expected[i].Id) + " is read";
			return false;
		}
	}
	return true;
}

bool CScriptedPlugin::findParam(const CReferenceMaker *obj, const SScriptClassDef &def, const std::string &name, CParamBlock2 *&pb2, uint16 &id, std::string &err)
{
	pb2 = nullptr;
	uint bi;
	if (!def.findParam(name, bi, id))
	{
		err = "the stored script definition has no parameter '" + name + "'";
		return false;
	}
	const SScriptBlockDef &block = def.Blocks[bi];
	if (!obj || block.RefIndex < 0)
	{
		err = "no object for parameter '" + name + "'";
		return false;
	}
	pb2 = definedBlock(obj, block);
	if (!pb2)
	{
		err = "block '" + block.Name + "' of parameter '" + name + "' is not at reference " + NLMISC::toString(block.RefIndex) + " of the object";
		return false;
	}
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
