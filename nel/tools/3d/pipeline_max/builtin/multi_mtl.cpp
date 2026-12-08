/**
 * \file multi_mtl.cpp
 * \brief CMultiMtl
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * CMultiMtl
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
#include "multi_mtl.h"

// STL includes
#include <cstring>

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "param_block_2.h"
#include "../scene.h"
#include "../stored_text.h"

using namespace std;

#define PMB_MULTI_SUBCOUNT_CHUNK_ID 0x4002
#define PMB_MULTI_ENABLES_PARAM 1
#define PMB_MULTI_NAMES_PARAM 2
#define PMB_MULTI_IDS_PARAM 3

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CMultiMtl::CMultiMtl(CScene *scene) : CMtlBase(scene), m_NumSubMaterials(0)
{

}

CMultiMtl::~CMultiMtl()
{

}

const ucstring CMultiMtl::DisplayName = ucstring("MultiMtl");
const char *CMultiMtl::InternalName = "MultiMtl";
const NLMISC::CClassId CMultiMtl::ClassId = NLMISC::CClassId(0x00000200, 0x00000000);
const TSClassId CMultiMtl::SuperClassId = 0x00000c00;
const CMultiMtlClassDesc MultiMtlClassDesc(&DllPluginDescBuiltin);

void CMultiMtl::parse(uint16 version, uint filter)
{
	CMtlBase::parse(version);
	if (!m_ChunksOwnsPointers)
	{
		m_NumSubMaterials = 0;
		const TStorageObjectContainer &orphans = orphanedChunks();
		for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		{
			if (it->first != PMB_MULTI_SUBCOUNT_CHUNK_ID) continue;
			CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
			if (raw && raw->Value.size() >= 4)
			{
				uint32 n;
				memcpy(&n, nlVectorData(raw->Value), 4);
				m_NumSubMaterials = n;
			}
			break;
		}
	}
}

void CMultiMtl::clean()
{
	CMtlBase::clean();
}

void CMultiMtl::build(uint16 version, uint filter)
{
	CMtlBase::build(version);
}

void CMultiMtl::disown()
{
	m_NumSubMaterials = 0;
	CMtlBase::disown();
}

void CMultiMtl::init()
{
	CMtlBase::init();
}

bool CMultiMtl::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CMtlBase::inherits(classId);
}

const ISceneClassDesc *CMultiMtl::classDesc() const
{
	return &MultiMtlClassDesc;
}

CMtlBase *CMultiMtl::subMaterial(uint i) const
{
	if (i >= m_NumSubMaterials || i + 1 >= nbReferences()) return nullptr;
	// Sub-materials are references 1..N (reference 0 is the material's own ParamBlock2).
	CMtlBase *m = dynamic_cast<CMtlBase *>(getReference(i + 1));
	return m && m->classDesc()->superClassId() == SuperClassId ? m : nullptr;
}

void CMultiMtl::usedSubMaterials(std::vector<CMtlBase *> &subs, std::vector<uint> *slots) const
{
	subs.clear();
	if (slots) slots->clear();
	for (uint i = 0; i < m_NumSubMaterials; ++i)
	{
		CMtlBase *m = subMaterial(i);
		if (!m) continue;
		subs.push_back(m);
		if (slots) slots->push_back(i);
	}
}

CParamBlock2 *CMultiMtl::paramsBlock() const
{
	std::vector<CParamBlock2 *> blocks;
	CParamBlock2::positionalBlocks(this, blocks);
	return blocks.empty() ? nullptr : blocks[0];
}

namespace {

const CParamBlock2::SParam *slotTab(const CParamBlock2 *pb2, uint16 id, uint16 type)
{
	const CParamBlock2::SParam *p = pb2 ? pb2->findParam(id) : nullptr;
	if (!p || !p->IsTab || p->baseType() != type) return nullptr;
	return p;
}

} /* anonymous namespace */

bool CMultiMtl::slotEnabled(uint slot, bool &on) const
{
	const CParamBlock2::SParam *p = slotTab(paramsBlock(), PMB_MULTI_ENABLES_PARAM, CParamBlock2::TYPE_BOOL);
	if (!p || slot >= p->TabI.size()) return false;
	on = p->TabI[slot] != 0;
	return true;
}

bool CMultiMtl::slotName(uint slot, std::string &utf8) const
{
	const CParamBlock2::SParam *p = slotTab(paramsBlock(), PMB_MULTI_NAMES_PARAM, CParamBlock2::TYPE_STRING);
	if (!p || slot >= p->TabS.size()) return false;
	utf8 = storedTextToUtf8(p->TabS[slot]);
	return true;
}

bool CMultiMtl::slotMaterialId(uint slot, sint32 &id) const
{
	const CParamBlock2::SParam *p = slotTab(paramsBlock(), PMB_MULTI_IDS_PARAM, CParamBlock2::TYPE_INT);
	if (!p || slot >= p->TabI.size()) return false;
	id = p->TabI[slot];
	return true;
}

namespace {

// The parameter of the block that lists the materials of the slots: a material tab
const CParamBlock2::SParam *materialTab(const CParamBlock2 *pb2)
{
	if (!pb2) return nullptr;
	for (size_t i = 0; i < pb2->params().size(); ++i)
	{
		const CParamBlock2::SParam &p = pb2->params()[i];
		if (p.IsTab && p.baseType() == CParamBlock2::TYPE_MTL) return &p;
	}
	return nullptr;
}

} /* anonymous namespace */

bool CMultiMtl::canSetSubMaterial(uint slot, std::string &why) const
{
	if (slot >= m_NumSubMaterials)
	{
		why = NLMISC::toString("the Multi/Sub-Object has %u slots, there is no slot %u", m_NumSubMaterials, slot + 1);
		return false;
	}
	if (!canReplaceReference(slot + 1, why)) return false;
	// the block may list the material again
	const CParamBlock2::SParam *tab = materialTab(paramsBlock());
	if (tab && slot < tab->TabI.size() && tab->TabI[slot] >= 0)
	{
		uint32 index = 0;
		if (!container() || !container()->findStorageIndex(getReference(slot + 1), index) || (sint32)index != tab->TabI[slot])
		{
			why = NLMISC::toString("the parameter block of the Multi/Sub-Object lists another object for slot %u than the slot holds", slot + 1);
			return false;
		}
		if (!tab->TabComplete || slot >= tab->TabFlags.size() || tab->TabFlags[slot] != 0x40)
		{
			why = NLMISC::toString("the parameter block of the Multi/Sub-Object stores the material of slot %u in a form the edit does not write", slot + 1);
			return false;
		}
	}
	return true;
}

bool CMultiMtl::setSubMaterial(uint slot, CReferenceMaker *material, std::string &why)
{
	if (!canSetSubMaterial(slot, why)) return false;
	uint32 index = 0;
	if (!material || !container() || material->container() != container() || !container()->findStorageIndex(material, index))
	{
		why = "the material is none of this scene";
		return false;
	}
	CParamBlock2 *pb2 = paramsBlock();
	const CParamBlock2::SParam *tab = materialTab(pb2);
	if (tab && slot < tab->TabI.size() && tab->TabI[slot] >= 0)
	{
		if (!pb2->setTabRefIndex(tab->Id, slot, (sint32)index))
		{
			why = NLMISC::toString("the parameter block of the Multi/Sub-Object did not take the material of slot %u", slot + 1);
			return false;
		}
	}
	return replaceReference(slot + 1, material, why);
}

void CMultiMtl::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CMtlBase::toStringLocal(ostream, pad);
	ostream << "\n" << pad << "MultiMtl: " << m_NumSubMaterials << " sub-materials";
}

IStorageObject *CMultiMtl::createChunkById(uint16 id, bool container)
{
	return CMtlBase::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
