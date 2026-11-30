/**
 * \file mtl_base.cpp
 * \brief CMtlBase
 * \date 2012-08-22 08:53GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
 * CMtlBase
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
#include "mtl_base.h"

// STL includes
#include <cstring>

// NeL includes
#include <nel/misc/ucstring.h>
#include <nel/misc/utf_string_view.h>

// Project includes

using namespace std;

#define PMB_MTL_BASE_CHUNK_ID 0x4000
#define PMB_MTL_NAME_CHUNK_ID 0x4001

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CMtlBase::CMtlBase(CScene *scene)
    : CReferenceTarget(scene)
    , m_NameChunk(nullptr)
    , m_NameIsBare(false)
{

}

CMtlBase::~CMtlBase()
{

}

const ucstring CMtlBase::DisplayName = ucstring("MtlBase");
const char *CMtlBase::InternalName = "MtlBase";
const char *CMtlBase::InternalNameUnknown = "MtlBaseUnknown";
const NLMISC::CClassId CMtlBase::ClassId = NLMISC::CClassId(0x0000c000, 0x00000000); /* Not official, please correct */
const TSClassId CMtlBase::SuperClassId = 0x00000c00;
const CMtlBaseClassDesc MtlBaseClassDesc(&DllPluginDescBuiltin);

void CMtlBase::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
		decodeName();
}

void CMtlBase::clean()
{
	CReferenceTarget::clean();
}

void CMtlBase::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative — verbatim re-emit, byte-exact roundtrip.
	CReferenceTarget::build(version);
}

void CMtlBase::disown()
{
	m_NameChunk = nullptr;
	m_NameIsBare = false;
	CReferenceTarget::disown();
}

void CMtlBase::init()
{
	CReferenceTarget::init();
}

bool CMtlBase::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *CMtlBase::classDesc() const
{
	return &MtlBaseClassDesc;
}

// Locate the name chunk without moving anything: a bare 0x4001 leaf on the object, or the 0x4001
// child of the 0x4000 material-base container.
void CMtlBase::decodeName()
{
	m_NameChunk = nullptr;
	m_NameIsBare = false;
	const TStorageObjectContainer &orphans = orphanedChunks();
	for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first == PMB_MTL_NAME_CHUNK_ID)
		{
			m_NameChunk = dynamic_cast<CStorageRaw *>(it->second);
			if (m_NameChunk)
			{
				m_NameIsBare = true;
				return;
			}
		}
	}
	for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != PMB_MTL_BASE_CHUNK_ID) continue;
		CStorageContainer *base = dynamic_cast<CStorageContainer *>(it->second);
		if (!base) continue;
		IStorageObject *so = base->findStorageObject(PMB_MTL_NAME_CHUNK_ID);
		m_NameChunk = dynamic_cast<CStorageRaw *>(so);
		if (m_NameChunk) return;
	}
}

std::string CMtlBase::name() const
{
	// The name chunk is raw UTF-16 sized by the chunk (no length prefix). Returned verbatim
	// (trailing bytes as stored) — a consumer that wants a display-clean name strips its own
	// trailing nulls; the exporter relies on the verbatim form for byte-exact animated-material
	// names.
	if (!m_NameChunk || m_NameChunk->Value.empty()) return std::string();
	ucstring us;
	us.resize(m_NameChunk->Value.size() / 2);
	memcpy(&us[0], nlVectorData(m_NameChunk->Value), us.size() * 2);
	return us.toUtf8();
}

bool CMtlBase::nameWritable(std::string &why) const
{
	if (!layoutVersionKnown(why)) return false;
	if (!m_NameChunk)
	{
		why = "the object has no name chunk (0x4001); adding one is a structural edit";
		return false;
	}
	// The stored name in the form the edit writes: whole UTF-16 code units without a NUL, which give
	// the same units back through UTF-8 (the reader returns trailing NULs and drops an odd byte)
	const std::vector<uint8> &stored = m_NameChunk->Value;
	if (stored.size() % 2)
	{
		why = NLMISC::toString("the stored name is %u bytes, not whole UTF-16 characters; the edit would not write it back in the form it was read", (uint32)stored.size());
		return false;
	}
	ucstring units;
	units.resize(stored.size() / 2);
	for (ucstring::size_type i = 0; i < units.size(); ++i)
		units[i] = (ucchar)(stored[i * 2] | (stored[i * 2 + 1] << 8));
	for (ucstring::size_type i = 0; i < units.size(); ++i)
	{
		if (units[i] == 0)
		{
			why = NLMISC::toString("the stored name has a NUL at character %u of %u; the edit would not write it back in the form it was read", (uint32)i, (uint32)units.size());
			return false;
		}
	}
	if (NLMISC::CUtfStringView(NLMISC::CUtfStringView(units).toUtf8()).toUtf16() != units)
	{
		why = "the stored name is not valid UTF-16 (an unpaired surrogate); the edit would not write it back in the form it was read";
		return false;
	}
	return true;
}

bool CMtlBase::setName(const std::string &utf8, std::string &err)
{
	if (!nameWritable(err)) return false;
	// Strict UTF-8: decoding and encoding again must give the same bytes (invalid sequences
	// decode to replacement characters and would not).
	ucstring us = NLMISC::CUtfStringView(utf8).toUtf16();
	if (NLMISC::CUtfStringView(us).toUtf8() != utf8)
	{
		err = "the name is not valid UTF-8";
		return false;
	}
	for (ucstring::size_type i = 0; i < us.size(); ++i)
	{
		if (us[i] == 0)
		{
			err = "the name contains a NUL character";
			return false;
		}
	}
	std::vector<uint8> &v = m_NameChunk->Value;
	v.resize(us.size() * 2);
	for (ucstring::size_type i = 0; i < us.size(); ++i)
	{
		v[i * 2] = (uint8)(us[i] & 0xff);
		v[i * 2 + 1] = (uint8)((us[i] >> 8) & 0xff);
	}
	return true;
}

const std::vector<uint8> *CMtlBase::nameBytes() const
{
	return m_NameChunk ? &m_NameChunk->Value : nullptr;
}

bool CMtlBase::setNameRaw(const std::vector<uint8> &bytes, std::string &err)
{
	if (!layoutVersionKnown(err)) return false;
	if (!m_NameChunk)
	{
		err = "the object has no name chunk (0x4001); adding one is a structural edit";
		return false;
	}
	m_NameChunk->Value = bytes;
	return true;
}

void CMtlBase::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	if (m_NameChunk)
		ostream << "\n" << pad << "MtlBase name: " << name();
}

IStorageObject *CMtlBase::createChunkById(uint16 id, bool container)
{
	// The 0x4000 base is a container, 0x4001 a raw leaf — both default correctly; raw stays
	// authoritative.
	return CReferenceTarget::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
