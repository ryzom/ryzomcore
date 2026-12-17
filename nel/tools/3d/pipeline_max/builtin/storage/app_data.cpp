/**
 * \file app_data.cpp
 * \brief CAppData
 * \date 2012-08-21 11:47GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 * \author Claude Fable 5
 * CAppData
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
#include "app_data.h"

#include "../../scene_class.h"
#include "../../stored_text.h"

#include <nel/misc/common.h>

// STL includes
#include <algorithm>
#include <clocale>
#include <cstdio>
#include <cstring>

// NeL includes
// #include <nel/misc/debug.h>

// Project includes

using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {
namespace STORAGE {

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

#define PMBS_APP_DATA_PARSE 1

// Elevate warnings to errors in this file for stricter reading
#undef nlwarning
#define nlwarning nlerror

// Elevate debug to error in this file for debugging
// #undef nldebug
// #define nldebug nlerror

// Chunk identifiers
#define PMBS_APP_DATA_HEADER_CHUNK_ID 0x0100
#define PMBS_APP_DATA_ENTRY_CHUNK_ID 0x0110
#define PMBS_APP_DATA_ENTRY_KEY_CHUNK_ID 0x0120

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CAppData::TKey::TKey(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId) : ClassId(classId), SuperClassId(superClassId), SubId(subId)
{

}

bool CAppData::TKey::operator<(const CAppData::TKey &right) const
{
	if (ClassId < right.ClassId)
		return true;
	if (ClassId > right.ClassId)
		return false;
	if (SuperClassId < right.SuperClassId)
		return true;
	if (SuperClassId > right.SuperClassId)
		return false;
	if (SubId < right.SubId)
		return true;
	if (SubId > right.SubId)
		return false;
	return false;
}

bool CAppData::TKey::operator>(const CAppData::TKey &right) const
{
	if (ClassId > right.ClassId)
		return true;
	if (ClassId < right.ClassId)
		return false;
	if (SuperClassId > right.SuperClassId)
		return true;
	if (SuperClassId < right.SuperClassId)
		return false;
	if (SubId > right.SubId)
		return true;
	if (SubId < right.SubId)
		return false;
	return false;
}

bool CAppData::TKey::operator==(const CAppData::TKey &right) const
{
	return ClassId == right.ClassId && SuperClassId == right.SuperClassId && SubId == right.SubId;
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CAppData::CAppData()
    : m_Owner(nullptr)
    , m_StoredInFile(false)
{

}

CAppData::~CAppData()
{
	if (!m_ChunksOwnsPointers)
	{
		for (TMap::const_iterator subit = m_Entries.begin(), subend = m_Entries.end(); subit != subend; ++subit)
			delete subit->second;
		m_Entries.clear();
	}
}

std::string CAppData::className() const
{
	return "AppData";
}

void CAppData::toString(std::ostream &ostream, const std::string &pad) const
{
	if (m_ChunksOwnsPointers)
	{
		CStorageContainer::toString(ostream, pad);
	}
	else
	{
		ostream << "(" << className() << ") [" << m_Entries.size() << "] PARSED { ";
		std::string padpad = pad + "\t";
		uint subi = 0;
		for (TMap::const_iterator subit = m_Entries.begin(), subend = m_Entries.end(); subit != subend; ++subit)
		{
			ostream << "\n" << pad << "Entries[" << subi << "]: ";
			subit->second->toString(ostream, padpad);
			++subi;
		}
		ostream << "} ";
	}
}

void CAppData::parse(uint16 version, uint filter)
{
#if PMBS_APP_DATA_PARSE
	// Cannot be parsed yet
	if (!m_ChunksOwnsPointers) { nlerror("Already parsed"); return; }

	// First parse all the child nodes
	CStorageContainer::parse(version);

	// Verify
	// The header alone, with a count of 0, is what the modelling program stores for an object whose
	// last entry was deleted
	if (m_Chunks.size() < 1)
	{
		nlwarning("Bad container size %i", m_Chunks.size());
		disown();
		return;
	}

	// Header
	TStorageObjectContainer::iterator it = m_Chunks.begin();
	if (it->first != PMBS_APP_DATA_HEADER_CHUNK_ID) { nlwarning("Bad id %x, expected %x", (uint32)it->first, PMBS_APP_DATA_HEADER_CHUNK_ID); disown();  return; }
	uint32 headerSize = static_cast<CStorageValue<uint32> *>(it->second)->Value;
	++it;

	// Entries
	for (TStorageObjectContainer::iterator end = m_Chunks.end(); it != end; ++it)
	{
		if (it->first != PMBS_APP_DATA_ENTRY_CHUNK_ID) { nlwarning("Bad id %x, expected %x", (uint32)it->first, PMBS_APP_DATA_ENTRY_CHUNK_ID); disown(); return; }
		CAppDataEntry *entry = static_cast<CAppDataEntry *>(it->second);
		TKey key(entry->key()->ClassId, entry->key()->SuperClassId, entry->key()->SubId);
		if (m_Entries.find(key) != m_Entries.end()) { nlwarning("Duplicate entry"); disown(); return; }
		m_Entries[key] = entry;
		m_EntryOrder.push_back(entry);
	}

	// Verify or fail
	if (m_Entries.size() != headerSize) { nlwarning("Entry count %i does not match header %i", m_Entries.size(), headerSize); disown(); return; }

	// Take local ownership
	m_ChunksOwnsPointers = false;
	m_StoredInFile = true;
#else
	CStorageContainer::parse(version);
#endif
}

void CAppData::clean()
{
#if PMBS_APP_DATA_PARSE
	if (m_ChunksOwnsPointers) { nldebug("Not parsed, or disowned"); return; } // Must have local ownership
	if (m_Chunks.size() == 0) { nlwarning("Already cleaned (or did not build due to coding error)"); return; } // Already cleaned
	if (m_Chunks.begin()->first != PMBS_APP_DATA_HEADER_CHUNK_ID) { nlerror("Bad id %x, expected %x", (uint32)m_Chunks.begin()->first, PMBS_APP_DATA_HEADER_CHUNK_ID); return; } // Cannot happen, because we won't have local ownership if parsing failed
	delete m_Chunks.begin()->second; // Delete the header chunk, since we own it
	m_Chunks.clear(); // Clear the remaining chunks

	// Clean raw storage
	for (TMap::const_iterator subit = m_Entries.begin(), subend = m_Entries.end(); subit != subend; ++subit)
		subit->second->clean();

#else
	CStorageContainer::clean();
#endif
}

void CAppData::build(uint16 version, uint filter)
{
#if PMBS_APP_DATA_PARSE
	// Must be clean first
	if (!m_ChunksOwnsPointers && m_Chunks.size() != 0) { nlerror("Not cleaned"); return; }
	if (m_Chunks.size() != 0) { nldebug("Not parsed, or disowned"); return; }

	// Set up the header in the chunks container
	CStorageValue<uint32> *headerSize = new CStorageValue<uint32>(); // Owned locally, not by m_Chunks
	headerSize->Value = m_Entries.size();
	m_Chunks.push_back(TStorageObjectWithId(PMBS_APP_DATA_HEADER_CHUNK_ID, headerSize));

	// Set up the entries in original file order (or creation order), NOT m_Entries' key-sorted
	// order — the source exporter does not insert entries sorted by (ClassId,SuperClassId,SubId),
	// so iterating the map here would silently reorder chunks and break byte-identity (see the
	// m_EntryOrder comment in the header).
	nlassert(m_EntryOrder.size() == m_Entries.size());
	for (std::vector<CAppDataEntry *>::iterator it = m_EntryOrder.begin(), end = m_EntryOrder.end(); it != end; ++it)
		m_Chunks.push_back(TStorageObjectWithId(PMBS_APP_DATA_ENTRY_CHUNK_ID, *it));

	// Rebuild raw storage
	CStorageContainer::build(version);
#else
	CStorageContainer::build(version);
#endif
}

void CAppData::disown()
{
#if PMBS_APP_DATA_PARSE
	if (m_ChunksOwnsPointers) { nldebug("Not parsed"); }
	if (!m_ChunksOwnsPointers && (m_Chunks.size() != (m_Entries.size() + 1))) { nlerror("Not built"); return; } // If chunks is not the owner, built chunks must match the parsed data
	// NOTE: m_Chunks must be valid at this point!

	// Disown locally
	m_Entries.clear();
	m_EntryOrder.clear();

	// Give ownership back
	m_ChunksOwnsPointers = true;

	// Disown all the child chunks
	CStorageContainer::disown();
#else
	CStorageContainer::disown();
#endif
}

void CAppData::init()
{
	// Cannot be init yet
	if (!m_ChunksOwnsPointers) { nlerror("Already parsed"); return; }
	if (m_Chunks.size() != 0) { nlerror("Already built or serialized"); return; }

	// We own this
	m_ChunksOwnsPointers = false;
}
/*
const uint8 *CAppData::read(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId, uint32 &size) const
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return NULL; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	if (it == m_Entries.end()) { nldebug("Trying to read non-existant key, this is allowed, returning NULL"); return NULL; }
	size = it->second->value()->Value.size();
	return &it->second->value()->Value[0];
}

uint8 *CAppData::lock(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId, uint32 capacity)
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return NULL; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	CAppDataEntry *appDataEntry;
	if (it == m_Entries.end())
	{
		appDataEntry = new CAppDataEntry();
		m_Entries[key] = appDataEntry;
		appDataEntry->key()->ClassId = classId;
		appDataEntry->key()->SuperClassId = superClassId;
		appDataEntry->key()->SubId = subId;
	}
	else
	{
		appDataEntry = it->second;
	}
	appDataEntry->key()->Size = capacity;
	appDataEntry->value()->Value.resize(capacity);
	return &appDataEntry->value()->Value[0];
}

void CAppData::unlock(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId, uint32 size)
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	if (it == m_Entries.end()) { nlerror("Unlocking non-existant key"); return; }
	CAppDataEntry *appDataEntry = it->second;
	appDataEntry->key()->Size = size;
	appDataEntry->value()->Value.resize(size);
}

void CAppData::fill(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId, uint8 *buffer, uint32 size)
{
	uint8 *dest = lock(classId, superClassId, subId, size);
	memcpy(dest, buffer, size);

	// Internally not necessary, since we sent the correct size.
	// Outside classes should unlock in case the implementation changes.
	// unlock(classId, superClassId, subId, size);
}
*/
const NLMISC::CClassId CAppData::ScriptClassId = NLMISC::CClassId(0x04d64858, 0x16d1751d);
const TSClassId CAppData::ScriptSuperClassId = 4128;

bool CAppData::getScriptString(uint32 subId, std::string &out)
{
	// Deliberately NOT get<T>: absent sub-ids are the NORM on this read path (every exporter
	// queries dozens of optional flags per node), and get<T>'s miss-path nldebug is not free —
	// beyond the volume, the colored std displayer leaves its ANSI reset leading the NEXT
	// stdout line, which corrupted the exporters' machine-readable tag lines (LIGHTMAP/MAPEXT
	// et al) and silently broke the corpus drivers' startswith parsing. Quiet miss, like the
	// pre-typed readers.
	if (m_ChunksOwnsPointers) return false; // not parsed
	TMap::const_iterator it = m_Entries.find(TKey(ScriptClassId, ScriptSuperClassId, subId));
	if (it == m_Entries.end()) return false;
	CStorageRaw *raw = it->second->value<CStorageRaw>();
	if (!raw) return false;
	// The text of an entry runs from its start to its first NUL, or to its end where it holds none, as the export plugin
	// reads it. Some entries hold the text, a NUL and what the buffer they were stored from held behind it, whose last
	// byte is not always 0; some hold a text that filled their buffer exactly, without a NUL. An empty entry reads as
	// absent.
	const std::vector<uint8> &value = raw->Value;
	if (value.empty()) return false;
	out.assign(value.begin(), std::find(value.begin(), value.end(), (uint8)0));
	return true;
}

bool CAppData::getScriptText(uint32 subId, std::string &utf8)
{
	std::string bytes;
	if (!getScriptString(subId, bytes)) return false;
	utf8 = storedTextToUtf8(bytes);
	return true;
}

bool CAppData::setScriptText(uint32 subId, const std::string &utf8, uint *replaced)
{
	if (replaced) *replaced = 0;
	if (utf8.find('\0') != std::string::npos) return false;
	return setScriptString(subId, utf8ToStoredText(utf8, replaced));
}

bool CAppData::scriptStringWritable(uint32 subId, std::string &why) const
{
	if (m_Owner && !m_Owner->layoutVersionKnown(why)) return false;
	TMap::const_iterator it = m_Entries.find(TKey(ScriptClassId, ScriptSuperClassId, subId));
	if (it == m_Entries.end()) return true;
	CStorageRaw *stored = it->second->value<CStorageRaw>();
	if (!stored)
	{
		why = NLMISC::toString("the script entry %u is not stored as bytes", subId);
		return false;
	}
	return true;
}

bool CAppData::getScriptBytes(uint32 subId, std::vector<uint8> &bytes, uint32 *position) const
{
	if (m_ChunksOwnsPointers) return false; // not parsed
	TMap::const_iterator it = m_Entries.find(TKey(ScriptClassId, ScriptSuperClassId, subId));
	if (it == m_Entries.end()) return false;
	CStorageRaw *raw = it->second->value<CStorageRaw>();
	if (!raw) return false;
	bytes = raw->Value;
	if (position)
	{
		*position = (uint32)m_EntryOrder.size();
		for (std::vector<CAppDataEntry *>::size_type i = 0; i < m_EntryOrder.size(); ++i)
		{
			if (m_EntryOrder[i] == it->second)
			{
				*position = (uint32)i;
				break;
			}
		}
	}
	return true;
}

bool CAppData::setScriptBytes(uint32 subId, const std::vector<uint8> &bytes, uint32 position, std::string &why)
{
	if (m_ChunksOwnsPointers)
	{
		why = "the application data is not parsed";
		return false;
	}
	if (!scriptStringWritable(subId, why)) return false;
	const bool stored = m_Entries.find(TKey(ScriptClassId, ScriptSuperClassId, subId)) != m_Entries.end();
	CStorageRaw *raw = getOrCreate<CStorageRaw>(ScriptClassId, ScriptSuperClassId, subId);
	if (!raw)
	{
		why = NLMISC::toString("the script entry %u is not stored as bytes", subId);
		return false;
	}
	raw->Value = bytes;
	if (!stored && position + 1 < m_EntryOrder.size())
	{
		// a new entry is the last one: to its place
		CAppDataEntry *entry = m_EntryOrder.back();
		m_EntryOrder.pop_back();
		m_EntryOrder.insert(m_EntryOrder.begin() + position, entry);
	}
	return true;
}

bool CAppData::setScriptString(uint32 subId, const std::string &value)
{
	std::string why;
	if (!scriptStringWritable(subId, why)) return false;
	if (value.find('\0') != std::string::npos) return false;
	CStorageRaw *raw = getOrCreate<CStorageRaw>(ScriptClassId, ScriptSuperClassId, subId);
	if (!raw) return false;
	raw->Value.resize(value.size() + 1);
	if (!value.empty()) memcpy(&raw->Value[0], value.c_str(), value.size());
	raw->Value[value.size()] = '\0';
	return true;
}

bool CAppData::hasScriptEntry(uint32 subId) const
{
	if (m_ChunksOwnsPointers) return false;
	return m_Entries.find(TKey(ScriptClassId, ScriptSuperClassId, subId)) != m_Entries.end();
}

bool CAppData::eraseScriptString(uint32 subId, std::string &why)
{
	if (m_ChunksOwnsPointers)
	{
		why = "the application data is not parsed";
		return false;
	}
	TKey key(ScriptClassId, ScriptSuperClassId, subId);
	TMap::iterator it = m_Entries.find(key);
	if (it == m_Entries.end()) return true;
	if (!scriptStringWritable(subId, why)) return false;
	CAppDataEntry *entry = it->second;
	for (std::vector<CAppDataEntry *>::iterator oit = m_EntryOrder.begin(), oend = m_EntryOrder.end(); oit != oend; ++oit)
	{
		if (*oit == entry)
		{
			m_EntryOrder.erase(oit);
			break;
		}
	}
	m_Entries.erase(it);
	delete entry;
	return true;
}

std::string CAppData::scriptTextOfInt(sint32 value)
{
	return NLMISC::toString("%d", value);
}

std::string CAppData::scriptTextOfFloat(float value)
{
	// "%g" as the reference writes it under the C locale: a locale with a decimal comma gives a comma
	// here, which is made the point
	std::string text = NLMISC::toString("%g", value);
	for (std::string::size_type i = 0; i < text.size(); ++i)
		if (text[i] == ',') text[i] = '.';
	return text;
}

std::string CAppData::scriptTextOfColor(uint8 r, uint8 g, uint8 b, uint8 a)
{
	return NLMISC::toString("%d %d %d %d", (sint)r, (sint)g, (sint)b, (sint)a);
}

bool CAppData::scriptTextToInt(const std::string &text, sint32 &value)
{
	sint32 v = 0;
	if (!NLMISC::fromString(text, v)) return false;
	value = v;
	return true;
}

bool CAppData::scriptTextToFloat(const std::string &text, float &value)
{
	// The reference: the first comma made a point, then sscanf("%g") under the C locale. The number is
	// cut out here and given to sscanf with the decimal point of the locale of the process, so that the
	// result is the reference's under any locale.
	std::string s = text;
	std::string::size_type comma = s.find(',');
	if (comma != std::string::npos) s[comma] = '.';
	std::string::size_type i = 0;
	while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || s[i] == '\f' || s[i] == '\v')) ++i;
	std::string number;
	if (i < s.size() && (s[i] == '+' || s[i] == '-')) number += s[i++];
	bool digits = false;
	while (i < s.size() && s[i] >= '0' && s[i] <= '9')
	{
		number += s[i++];
		digits = true;
	}
	if (i < s.size() && s[i] == '.')
	{
		const struct lconv *lc = localeconv();
		number += (lc && lc->decimal_point && lc->decimal_point[0]) ? lc->decimal_point[0] : '.';
		++i;
		while (i < s.size() && s[i] >= '0' && s[i] <= '9')
		{
			number += s[i++];
			digits = true;
		}
	}
	if (!digits) return false;
	if (i < s.size() && (s[i] == 'e' || s[i] == 'E'))
	{
		std::string::size_type j = i + 1;
		std::string exponent(1, s[i]);
		if (j < s.size() && (s[j] == '+' || s[j] == '-')) exponent += s[j++];
		bool expDigits = false;
		while (j < s.size() && s[j] >= '0' && s[j] <= '9')
		{
			exponent += s[j++];
			expDigits = true;
		}
		if (expDigits) number += exponent;
	}
	float v = 0.0f;
	if (sscanf(number.c_str(), "%g", &v) != 1) return false;
	value = v;
	return true;
}

void CAppData::scriptTextToColor(const std::string &text, uint8 rgba[4])
{
	int c[4] = { 255, 255, 255, 255 };
	sscanf(text.c_str(), "%d %d %d %d", &c[0], &c[1], &c[2], &c[3]);
	for (uint i = 0; i < 4; ++i)
		rgba[i] = (uint8)(c[i] < 0 ? 0 : (c[i] > 255 ? 255 : c[i]));
}

sint32 CAppData::getScriptInt(uint32 subId, sint32 def)
{
	std::string text;
	sint32 value = def;
	if (!getScriptString(subId, text) || !scriptTextToInt(text, value)) return def;
	return value;
}

float CAppData::getScriptFloat(uint32 subId, float def)
{
	std::string text;
	float value = def;
	if (!getScriptString(subId, text) || !scriptTextToFloat(text, value)) return def;
	return value;
}

bool CAppData::getScriptColor(uint32 subId, uint8 rgba[4])
{
	std::string text;
	if (!getScriptString(subId, text)) return false;
	scriptTextToColor(text, rgba);
	return true;
}

void CAppData::erase(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId)
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	if (it == m_Entries.end()) { nldebug("Trying to erase non-existant key, this is allowed, doing nothing"); return; }
	for (std::vector<CAppDataEntry *>::iterator oit = m_EntryOrder.begin(), oend = m_EntryOrder.end(); oit != oend; ++oit)
	{
		if (*oit == it->second) { m_EntryOrder.erase(oit); break; }
	}
	m_Entries.erase(key);
}

IStorageObject *CAppData::createChunkById(uint16 id, bool container)
{
	switch (id)
	{
	case PMBS_APP_DATA_HEADER_CHUNK_ID:
		nlassert(!container);
		return new CStorageValue<uint32>();
		break;
	case PMBS_APP_DATA_ENTRY_CHUNK_ID:
		nlassert(container);
		return new CAppDataEntry();
		break;
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CAppDataEntryKey::CAppDataEntryKey()
{

}

CAppDataEntryKey::~CAppDataEntryKey()
{

}

std::string CAppDataEntryKey::className() const
{
	return "AppDataEntryKey";
}

void CAppDataEntryKey::serial(NLMISC::IStream &stream)
{
	stream.serial(ClassId);
	stream.serial(SuperClassId);
	stream.serial(SubId);
	stream.serial(Size);
}

void CAppDataEntryKey::toString(std::ostream &ostream, const std::string &pad) const
{
	ostream << "(" << className() << ") { ";
	ostream << "\n" << pad << "ClassId: " << NLMISC::toString(ClassId);
	ostream << "\n" << pad << "SuperClassId: " << SuperClassId;
	ostream << "\n" << pad << "SubId: " << SubId;
	ostream << "\n" << pad << "Size: " << Size;
	ostream << " } ";
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CAppDataEntry::CAppDataEntry() : m_Key(nullptr)
    , m_Raw(nullptr)
    , m_Value(nullptr)
{

}

CAppDataEntry::~CAppDataEntry()
{
	delete m_Value;
	m_Value = nullptr;
}

std::string CAppDataEntry::className() const
{
	return "AppDataEntry";
}

void CAppDataEntry::toString(std::ostream &ostream, const std::string &pad) const
{
	if (m_Key && m_Value)
	{
		ostream << "(" << className() << ") [" << m_Chunks.size() << "] PARSED { ";
		std::string padpad = pad + "\t";
		ostream << "\n" << pad << "Key: ";
		m_Key->toString(ostream, padpad);
		ostream << "\n" << pad << "Value: ";
		m_Value->toString(ostream, padpad);
		ostream << "} ";
	}
	else
	{
		CStorageContainer::toString(ostream, pad);
	}
}

void CAppDataEntry::parse(uint16 version, uint filter)
{
	// CStorageContainer::parse(version);
	// if (!m_ChunksOwnsPointers) { nlwarning("Already parsed"); return; }
	if (m_Chunks.size() != 2) { nlwarning("Bad container size"); disown(); return; }

	TStorageObjectContainer::iterator it = m_Chunks.begin();
	if (it->first != PMBS_APP_DATA_ENTRY_KEY_CHUNK_ID) { nlwarning("Bad id %x, expected %x", (uint32)it->first, PMBS_APP_DATA_ENTRY_KEY_CHUNK_ID); disown();  return; }
	m_Key = static_cast<CAppDataEntryKey *>(it->second);

	++it;
	if (it->first != PMBS_APP_DATA_ENTRY_VALUE_CHUNK_ID) { nlwarning("Bad id %x, expected %x", (uint32)it->first, PMBS_APP_DATA_ENTRY_VALUE_CHUNK_ID); disown(); return; }
	m_Raw = static_cast<CStorageRaw *>(it->second);

	// m_ChunksOwnsPointers = false;
	nlassert(m_ChunksOwnsPointers); // Never set false here
}

void CAppDataEntry::clean()
{
	// CStorageContainer::clean();
	if (m_Value)
	{
		nlassert(m_Raw);
		m_Raw->Value.resize(0);
		m_Key->Size = 0xFFFFFFFF;
	}
}

void CAppDataEntry::build(uint16 version, uint filter)
{
	// CStorageContainer::build(version);
	if (m_Value)
	{
		nlassert(m_Raw);
		NLMISC::CMemStream mem;
		m_Value->serial(mem);
		m_Raw->setSize(mem.getPos());
		mem.invert();
		m_Raw->serial(mem);
		m_Key->Size = m_Raw->Value.size();
	}
}

void CAppDataEntry::disown()
{
	// CStorageContainer::disown();
	if (m_Chunks.size() != 2) { nlerror("Not built"); return; } // Built chunks must match the parsed data
	m_Key = nullptr;
	m_Raw = nullptr;
	delete m_Value;
	m_Value = nullptr;
}

void CAppDataEntry::init()
{
	nlassert(m_Chunks.size() == 0);
	m_Key = new CAppDataEntryKey();
	m_Chunks.push_back(TStorageObjectWithId(PMBS_APP_DATA_ENTRY_KEY_CHUNK_ID, m_Key));
	m_Raw = new CStorageRaw();
	m_Chunks.push_back(TStorageObjectWithId(PMBS_APP_DATA_ENTRY_VALUE_CHUNK_ID, m_Raw));
}

IStorageObject *CAppDataEntry::createChunkById(uint16 id, bool container)
{
	switch (id)
	{
	case PMBS_APP_DATA_ENTRY_KEY_CHUNK_ID:
		nlassert(!container);
		return new CAppDataEntryKey();
	case PMBS_APP_DATA_ENTRY_VALUE_CHUNK_ID:
		nlassert(!container);
		return new CStorageRaw();
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

} /* namespace STORAGE */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
