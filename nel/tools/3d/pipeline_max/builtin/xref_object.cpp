/**
 * \file xref_object.cpp
 * \brief CXRefObject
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
#include "xref_object.h"

// STL includes
#include <cstring>

// NeL includes
#include <nel/misc/ucstring.h>

// Project includes

using namespace std;

#define PMB_XREF_SOURCE_RECORD_CHUNK_ID 0x0170
#define PMB_XREF_PROXY_RECORD_CHUNK_ID 0x0180
#define PMB_XREF_RECORD_FILE_CHUNK_ID 0x0100
#define PMB_XREF_RECORD_OBJECT_CHUNK_ID 0x0110
#define PMB_XREF_RECORD_HANDLE_CHUNK_ID 0x0140

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

CXRefObject::CXRefObject(CScene *scene)
    : CReferenceTarget(scene)
    , m_Valid(false)
    , m_SourceHandle(0)
{
}

CXRefObject::~CXRefObject()
{
}

const ucstring CXRefObject::DisplayName = ucstring("XRefObject");
const char *CXRefObject::InternalName = "XRefObject";
const NLMISC::CClassId CXRefObject::ClassId = NLMISC::CClassId(0x92aab38c, 0x00000000);
const TSClassId CXRefObject::SuperClassId = 0x00000060;
const CXRefObjectClassDesc XRefObjectClassDesc(&DllPluginDescBuiltin);

void CXRefObject::parse(uint16 version, uint filter)
{
	CReferenceTarget::parse(version);
	if (!m_ChunksOwnsPointers)
		decodeLayout();
}

void CXRefObject::clean()
{
	CReferenceTarget::clean();
}

void CXRefObject::build(uint16 version, uint filter)
{
	// Raw chunks stay authoritative: re-emitted verbatim
	CReferenceTarget::build(version);
}

void CXRefObject::disown()
{
	m_Valid = false;
	m_LayoutError.clear();
	m_FileName.clear();
	m_ObjectName.clear();
	m_SourceHandle = 0;
	m_ProxyFileName.clear();
	m_ProxyObjectName.clear();
	CReferenceTarget::disown();
}

void CXRefObject::init()
{
	CReferenceTarget::init();
}

bool CXRefObject::inherits(const NLMISC::CClassId classId) const
{
	if (classId == classDesc()->classId()) return true;
	return CReferenceTarget::inherits(classId);
}

const ISceneClassDesc *CXRefObject::classDesc() const
{
	return &XRefObjectClassDesc;
}

bool CXRefObject::isXRefObject(const CSceneClass *object)
{
	return object && object->classDesc()->classId().a() == ClassId.a();
}

CSceneClass *CXRefObject::storedObject() const
{
	return nbReferences() > 0 ? dynamic_cast<CSceneClass *>(getReference(0)) : nullptr;
}

namespace {

/// The leaf of a record container, NULL when it has none or it is a container
const CStorageRaw *recordLeaf(const CStorageContainer *record, uint16 id)
{
	for (CStorageContainer::TStorageObjectConstIt it = record->chunks().begin(); it != record->chunks().end(); ++it)
		if (it->first == id)
			return dynamic_cast<const CStorageRaw *>(it->second);
	return nullptr;
}

/// A UTF-16 name leaf as UTF-8; false when the leaf has an odd size
bool recordName(const CStorageRaw *leaf, std::string &out)
{
	if (leaf->Value.size() % 2)
		return false;
	ucstring us;
	us.resize(leaf->Value.size() / 2);
	if (!us.empty())
		memcpy(&us[0], &leaf->Value[0], us.size() * 2);
	out = us.toUtf8();
	return true;
}

} /* anonymous namespace */

void CXRefObject::decodeLayout()
{
	m_Valid = false;
	m_LayoutError.clear();
	m_FileName.clear();
	m_ObjectName.clear();
	m_SourceHandle = 0;
	m_ProxyFileName.clear();
	m_ProxyObjectName.clear();
	const CStorageContainer *source = nullptr;
	const CStorageContainer *proxy = nullptr;
	const TStorageObjectContainer &orphans = orphanedChunks();
	for (TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first == PMB_XREF_SOURCE_RECORD_CHUNK_ID && !source)
			source = dynamic_cast<const CStorageContainer *>(it->second);
		else if (it->first == PMB_XREF_PROXY_RECORD_CHUNK_ID && !proxy)
			proxy = dynamic_cast<const CStorageContainer *>(it->second);
	}
	if (!source)
	{
		m_LayoutError = "the XRef object has no record of its source (a 0x0170 container)";
		return;
	}
	const CStorageRaw *file = recordLeaf(source, PMB_XREF_RECORD_FILE_CHUNK_ID);
	const CStorageRaw *object = recordLeaf(source, PMB_XREF_RECORD_OBJECT_CHUNK_ID);
	if (!file || !object || !recordName(file, m_FileName) || !recordName(object, m_ObjectName))
	{
		m_LayoutError = "the record of the source of the XRef object does not name a file and a node (UTF-16 leaves 0x0100 and 0x0110 of 0x0170)";
		m_FileName.clear();
		m_ObjectName.clear();
		return;
	}
	const CStorageRaw *handle = recordLeaf(source, PMB_XREF_RECORD_HANDLE_CHUNK_ID);
	if (handle && !handle->getU32(m_SourceHandle))
	{
		m_LayoutError = "the handle of the record of the source of the XRef object is not a 4-byte value (0x0140 of 0x0170)";
		m_FileName.clear();
		m_ObjectName.clear();
		m_SourceHandle = 0;
		return;
	}
	if (proxy)
	{
		const CStorageRaw *pfile = recordLeaf(proxy, PMB_XREF_RECORD_FILE_CHUNK_ID);
		const CStorageRaw *pobject = recordLeaf(proxy, PMB_XREF_RECORD_OBJECT_CHUNK_ID);
		if ((pfile && !recordName(pfile, m_ProxyFileName)) || (pobject && !recordName(pobject, m_ProxyObjectName)))
		{
			m_LayoutError = "the record of the proxy of the XRef object has a name leaf of an odd size (0x0100 or 0x0110 of 0x0180)";
			m_FileName.clear();
			m_ObjectName.clear();
			m_SourceHandle = 0;
			m_ProxyFileName.clear();
			m_ProxyObjectName.clear();
			return;
		}
	}
	m_Valid = true;
}

void CXRefObject::toStringLocal(std::ostream &ostream, const std::string &pad, uint filter) const
{
	CReferenceTarget::toStringLocal(ostream, pad);
	if (m_Valid)
	{
		ostream << "\n"
		        << pad << "XRef: file '" << m_FileName << "', node '" << m_ObjectName << "', handle " << m_SourceHandle;
		if (!m_ProxyFileName.empty() || !m_ProxyObjectName.empty())
			ostream << ", proxy file '" << m_ProxyFileName << "', node '" << m_ProxyObjectName << "'";
	}
	else
	{
		ostream << "\n"
		        << pad << "XRef: " << m_LayoutError;
	}
}

IStorageObject *CXRefObject::createChunkById(uint16 id, bool container)
{
	return CReferenceTarget::createChunkById(id, container);
}

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
