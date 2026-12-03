/**
 * \file texmap_container.cpp
 * \brief CTexmapContainer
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
#include "texmap_container.h"

// STL includes

// NeL includes
#include <nel/misc/common.h>

// Project includes
#include "../scene.h"

using namespace std;

#define PMB_TEXMAPS_MASK_CHUNK_ID 0x5003

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CTexmapContainer::CTexmapContainer(CScene *scene)
    : CReferenceTarget(scene)
    , m_Mask(nullptr)
{
}

CTexmapContainer::~CTexmapContainer()
{
}

const ucstring CTexmapContainer::DisplayName = ucstring("Texmaps");
const char *CTexmapContainer::InternalName = "TexmapContainer";
const NLMISC::CClassId CTexmapContainer::ClassId = NLMISC::CClassId(0x00001200, 0x00000000);
const TSClassId CTexmapContainer::SuperClassId = 0x00001080;
const CTexmapContainerClassDesc TexmapContainerClassDesc(&DllPluginDescBuiltin);

void CTexmapContainer::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
	{
		uint32 v;
		m_Mask = findOrphanRaw(PMB_TEXMAPS_MASK_CHUNK_ID);
		if (m_Mask && !m_Mask->getU32(v)) m_Mask = nullptr;
	}
}

void CTexmapContainer::clean()
{
	CReferenceTarget::clean();
}

void CTexmapContainer::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim (and as edited in place)
	CReferenceTarget::build(version);
}

void CTexmapContainer::disown()
{
	m_Mask = nullptr;
	CReferenceTarget::disown();
}

void CTexmapContainer::init()
{
	CReferenceTarget::init();
}

bool CTexmapContainer::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *CTexmapContainer::classDesc() const
{
	return &TexmapContainerClassDesc;
}

CReferenceMaker *CTexmapContainer::map(uint i) const
{
	return 2 * i + 1 < nbReferences() ? getReference(2 * i + 1) : nullptr;
}

CReferenceMaker *CTexmapContainer::amountController(uint i) const
{
	return 2 * i < nbReferences() ? getReference(2 * i) : nullptr;
}

bool CTexmapContainer::hasMapSlot(uint i) const
{
	return 2 * i + 1 < nbReferences();
}

bool CTexmapContainer::mask(uint32 &out) const
{
	return m_Mask && m_Mask->getU32(out);
}

bool CTexmapContainer::setMap(uint i, CReferenceMaker *texmap, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	if (texmap)
	{
		uint32 index;
		if (!amountController(i))
		{
			err = "map slot " + NLMISC::toString(i) + " of the Texmaps object has no amount controller: adding one is a structural edit";
			return false;
		}
		if (!hasMapSlot(i))
		{
			err = "the reference array of the Texmaps object ends before map slot " + NLMISC::toString(i) + ": making it longer is a structural edit";
			return false;
		}
		if (!container() || texmap->container() != container() || !container()->findStorageIndex(texmap, index))
		{
			err = "the texmap is not an object of this scene";
			return false;
		}
		setReference(2 * i + 1, texmap);
		return true;
	}
	// Clearing a slot the reference array does not reach changes nothing
	if (2 * i + 1 < nbReferences()) setReference(2 * i + 1, nullptr);
	return true;
}

bool CTexmapContainer::setMaskBit(uint i, bool set, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	uint32 bits;
	if (!mask(bits) || i >= 32)
	{
		err = "the Texmaps object stores no mask of 4 bytes (0x5003)";
		return false;
	}
	m_Mask->setU32(set ? (bits | (1u << i)) : (bits & ~(1u << i)));
	return true;
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
