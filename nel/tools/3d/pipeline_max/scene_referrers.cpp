/**
 * \file scene_referrers.cpp
 * \brief CReferrerIndex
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
#include "scene_referrers.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "scene.h"
#include "scene_class.h"
#include "builtin/mtl_base.h"
#include "builtin/param_block_2.h"
#include "builtin/reference_maker.h"

using namespace std;
using namespace PIPELINE::MAX::BUILTIN;

namespace PIPELINE {
namespace MAX {

namespace {

const NLMISC::CClassId s_MaterialEditorClassId(0x00000c80, 0x00000000);
const NLMISC::CClassId s_MtlBaseLibClassId(0x00003333, 0x00000000);
const uint32 s_SClassReferenceTarget = 0x00000100;
const uint32 s_SClassPBlock2 = 0x00000082;

} /* anonymous namespace */

const sint32 CReferrerIndex::AnySlot = -0x7fffffff;

bool CReferrerIndex::isMaterialView(const CSceneClass *sc)
{
	return isMaterialEditorSlots(sc) || isMaterialLibrary(sc);
}

bool CReferrerIndex::isMaterialEditorSlots(const CSceneClass *sc)
{
	return sc && sc->classDesc()->superClassId() == s_SClassReferenceTarget && sc->classDesc()->classId() == s_MaterialEditorClassId;
}

bool CReferrerIndex::isMaterialLibrary(const CSceneClass *sc)
{
	return sc && sc->classDesc()->superClassId() == s_SClassReferenceTarget && sc->classDesc()->classId() == s_MtlBaseLibClassId;
}

CReferrerIndex::CReferrerIndex(CSceneClassContainer *container)
{
	if (!container) return;
	const uint32 n = container->storageObjectCount();
	for (uint32 i = 0; i < n; ++i)
		if (CSceneClass *sc = container->getByStorageIndex(i)) m_IndexOf[sc] = i;
	for (uint32 i = 0; i < n; ++i)
	{
		CSceneClass *sc = container->getByStorageIndex(i);
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc);
		if (!rm)
		{
			// References this library does not read
			const CStorageContainer::TStorageObjectContainer &orphans = sc->orphanedChunks();
			for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
			{
				if (it->first == 0x2034 || it->first == 0x2035)
				{
					m_UnreadUsers.push_back(sc);
					break;
				}
			}
			continue;
		}
		for (uint r = 0; r < rm->nbReferences(); ++r)
		{
			if (CSceneClass *target = rm->getReference(r))
			{
				SReferrer ref = { sc, (sint32)r };
				m_Referrers[target].push_back(ref);
			}
		}
		CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(sc);
		if (!pb2) continue;
		for (size_t k = 0; k < pb2->params().size(); ++k)
		{
			const CParamBlock2::SParam &p = pb2->params()[k];
			if (!CParamBlock2::SParam::typeIsRefKind(p.baseType())) continue;
			// The older form of a reference: a storage index stored as an inline constant
			if (!p.IsTab && p.HasConstant && !p.RefBacked && p.I >= 0 && (uint32)p.I < n)
			{
				if (CSceneClass *target = container->getByStorageIndex((uint32)p.I))
				{
					SReferrer ref = { sc, inlineSlot(p.Id) };
					m_Referrers[target].push_back(ref);
				}
			}
			if (!p.IsTab) continue;
			for (size_t e = 0; e < p.TabI.size(); ++e)
			{
				if (p.TabI[e] < 0 || (uint32)p.TabI[e] >= n) continue;
				if (CSceneClass *target = container->getByStorageIndex((uint32)p.TabI[e]))
				{
					SReferrer ref = { sc, tabElementSlot((uint)e) };
					m_Referrers[target].push_back(ref);
				}
			}
		}
	}
}

const std::vector<SReferrer> &CReferrerIndex::referrers(const CSceneClass *target) const
{
	std::map<const CSceneClass *, std::vector<SReferrer> >::const_iterator it = m_Referrers.find(target);
	return it != m_Referrers.end() ? it->second : m_None;
}

uint32 CReferrerIndex::storageIndex(const CSceneClass *sc) const
{
	std::map<const CSceneClass *, uint32>::const_iterator it = m_IndexOf.find(sc);
	return it != m_IndexOf.end() ? it->second : 0xffffffff;
}

const SReferrer *CReferrerIndex::otherUse(const CSceneClass *target, const std::vector<TAllowedUse> &allowed) const
{
	const std::vector<SReferrer> &uses = referrers(target);
	for (size_t i = 0; i < uses.size(); ++i)
	{
		if (isMaterialView(uses[i].Owner)) continue;
		bool ok = false;
		for (size_t a = 0; a < allowed.size() && !ok; ++a)
			ok = allowed[a].first == uses[i].Owner && (allowed[a].second == AnySlot || allowed[a].second == uses[i].Slot);
		if (!ok) return &uses[i];
	}
	return nullptr;
}

const SReferrer *CReferrerIndex::otherOwner(const CSceneClass *target, const CSceneClass *owner) const
{
	std::vector<TAllowedUse> allowed(1, TAllowedUse(owner, AnySlot));
	return otherUse(target, allowed);
}

bool CReferrerIndex::usedByClass(const CSceneClass *target, uint32 classIdA, uint32 classIdB) const
{
	const std::vector<SReferrer> &uses = referrers(target);
	for (size_t i = 0; i < uses.size(); ++i)
		if (uses[i].Owner->classDesc()->classId() == NLMISC::CClassId(classIdA, classIdB)) return true;
	return false;
}

std::string CReferrerIndex::describe(const SReferrer &r) const
{
	const CSceneClass *owner = r.Owner;
	if (owner && owner->classDesc()->superClassId() == s_SClassPBlock2)
	{
		const std::vector<SReferrer> &uses = referrers(owner);
		if (!uses.empty()) owner = uses[0].Owner;
	}
	if (!owner) return "missing";
	std::string s = ucstring(owner->classDesc()->displayName()).toUtf8();
	if (const CMtlBase *mb = dynamic_cast<const CMtlBase *>(owner))
		if (mb->hasName()) s += " '" + mb->name() + "'";
	return s;
}

std::string CReferrerIndex::describeUnreadUsers() const
{
	if (m_UnreadUsers.empty()) return std::string();
	std::string s = "an object of class " + ucstring(m_UnreadUsers[0]->classDesc()->displayName()).toUtf8() + " " + m_UnreadUsers[0]->classDesc()->classId().toString();
	if (m_UnreadUsers.size() > 1) s += " (and " + NLMISC::toString((uint32)m_UnreadUsers.size() - 1) + " more)";
	return s;
}

std::string CReferrerIndex::otherOwnerOf(const std::vector<std::pair<CSceneClass *, CSceneClass *> > &objectAndOwner) const
{
	for (size_t i = 0; i < objectAndOwner.size(); ++i)
		if (const SReferrer *other = otherOwner(objectAndOwner[i].first, objectAndOwner[i].second))
			return describe(*other);
	return std::string();
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
