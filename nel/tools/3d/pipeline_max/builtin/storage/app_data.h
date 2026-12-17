/**
 * \file app_data.h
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

#ifndef PIPELINE_APP_DATA_H
#define PIPELINE_APP_DATA_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes
#include <nel/misc/class_id.h>
#include <nel/misc/mem_stream.h>

// Project includes
#include "../../typedefs.h"
#include "../../storage_object.h"
#include "../../storage_value.h"

namespace PIPELINE {
namespace MAX {
class CSceneClass;
namespace BUILTIN {
namespace STORAGE {

#define PMBS_APP_DATA_CHUNK_ID 0x2150
#define PMBS_APP_DATA_ENTRY_VALUE_CHUNK_ID 0x0130

class CAppDataEntry;

/**
 * \brief CAppData
 * \date 2012-08-21 11:47GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 * This implements the AppData chunk in the storage
 */
class CAppData : public CStorageContainer
{
public:
	struct TKey
	{
		TKey(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId);
		NLMISC::CClassId ClassId;
		TSClassId SuperClassId;
		uint32 SubId;
		bool operator<(const TKey &right) const;
		bool operator>(const TKey &right) const;
		bool operator==(const TKey &right) const;
	};
	typedef std::map<TKey, CAppDataEntry *> TMap;

public:
	CAppData();
	virtual ~CAppData() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	// init
	/// Initialize a new instance of this chunk
	void init();

	// public
	/// Gets an appdata chunk storage object, returns NULL if it does not exist
	template <typename T>
	T *get(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId);
	/// Gets or creates a chunk storage object
	template <typename T>
	T *getOrCreate(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId);
	/// Erases an appdata chunk.
	void erase(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId);

	//! \name NeL export script AppData entries
	//! Every `NEL3D_APPDATA_*` entry the NeL export scripts store is keyed
	//! (ScriptClassId, ScriptSuperClassId, subId) with a null-terminated string payload
	//! (booleans/enums as decimal-string text — see plugin_max/nel_mesh_lib/export_appdata.h
	//! for the key catalog).
	//@{
	/// The MAXSCRIPT utility key the NeL export script entries are stored under.
	static const NLMISC::CClassId ScriptClassId;   // (0x04d64858, 0x16d1751d)
	static const TSClassId ScriptSuperClassId;     // 4128
	/// Read a script entry's string value: the bytes from its start to its first NUL, or to its end
	/// where it holds none, as the export plugin reads it (some entries hold the text, a NUL and what
	/// the buffer they were stored from held behind it, whose last byte is not always 0; some hold a
	/// text that filled their buffer exactly, without a NUL). Returns false when the entry is absent or
	/// empty.
	bool getScriptString(uint32 subId, std::string &out);
	/// The text of a script entry, as UTF-8: the characters of getScriptString, which the file stores as 8-bit
	/// characters of a code page, read as Windows-1252 (stored_text.h). False as getScriptString.
	bool getScriptText(uint32 subId, std::string &utf8);
	/// Create-or-overwrite a script entry with the null-terminated string convention — the
	/// write half of programmatic export-flag editing (e.g. toggling DONOTEXPORT). The entry
	/// value re-serializes through the normal entry build, so the rewrite stays byte-exact for
	/// an unchanged value and byte-local for a changed one. An entry stored in another form than
	/// the one written (the reference dialog wrote some from a fixed buffer: the text, a NUL and
	/// what the buffer held behind it, or the buffer without a terminator) is replaced as a whole.
	/// What the readers see of the first form is the text before its first NUL, whatever its last
	/// byte; of the second, its whole bytes as the text. What a caller needs to
	/// put the entry back as it was is its bytes (getScriptBytes before the write, setScriptBytes to
	/// take it back). False
	/// (nothing written) for a value with a NUL, and an owner in a scene of a version whose layouts
	/// the edits were not checked on (CSceneClass::layoutVersionKnown).
	bool setScriptString(uint32 subId, const std::string &value);
	/// Stores a text as a script entry in the form the file takes it: Windows-1252, and a character
	/// it cannot hold as the replacement character, counted in \a replaced when given (the caller
	/// then shows the text as stored, getScriptText, and says so). The rules of setScriptString.
	bool setScriptText(uint32 subId, const std::string &utf8, uint *replaced = NULL);
	/// Whether setScriptString can write a script entry (the version above; an entry that is not stored
	/// as bytes); why otherwise
	bool scriptStringWritable(uint32 subId, std::string &why) const;
	/// The bytes of a script entry exactly as the file stores them, whatever their form, and with
	/// \a position its place among the entries of this application data. False when it is not stored.
	bool getScriptBytes(uint32 subId, std::vector<uint8> &bytes, uint32 *position = NULL) const;
	/// Stores a script entry with exactly these bytes: over the entry when it is stored, else as a new
	/// entry at \a position among the entries (at the end when there are fewer). With the bytes and the
	/// place getScriptBytes gave before a setScriptString or an eraseScriptString, it takes that edit back
	/// and the application data is written as it was. False with why under scriptStringWritable.
	bool setScriptBytes(uint32 subId, const std::vector<uint8> &bytes, uint32 position, std::string &why);
	/// Whether the script entry is stored (whatever its form)
	bool hasScriptEntry(uint32 subId) const;
	/// Takes a script entry out (the reverse of a setScriptString that made it). True when it is gone,
	/// also when it was not there; false with why, and nothing changed, under the rules of
	/// scriptStringWritable (setScriptBytes puts an entry back as it was). An AppData read from a file stays in the
	/// file when its last entry goes, as an empty one (the form the modelling program itself stores
	/// after the last entry of a node was deleted); one made by CAnimatable::appData() goes with its
	/// last entry, so that the object is stored as it was before.
	bool eraseScriptString(uint32 subId, std::string &why);
	//@}

	//! \name The values of the NeL export script entries as text
	//! The forms the node properties dialog of the reference exporter plugin writes and reads
	//! (plugin_max/nel_mesh_lib/export_script.cpp): an integer as "%d", a float as "%g" with a
	//! point, a color as "%d %d %d %d" (red, green, blue, alpha). Reading: an integer by its
	//! leading digits; a float after the first comma of the text was made a point (entries the
	//! dialog wrote under a locale with a decimal comma: "10,000000"); a color component that is
	//! missing is 255, each clamped to 0..255. Neither direction depends on the locale of the
	//! process.
	//@{
	static std::string scriptTextOfInt(sint32 value);
	static std::string scriptTextOfFloat(float value);
	static std::string scriptTextOfColor(uint8 r, uint8 g, uint8 b, uint8 a);
	/// False when the text does not start with an integer
	static bool scriptTextToInt(const std::string &text, sint32 &value);
	/// False when the text does not start with a number
	static bool scriptTextToFloat(const std::string &text, float &value);
	/// The four components, 255 for each the text does not give
	static void scriptTextToColor(const std::string &text, uint8 rgba[4]);
	/// The entry as an integer or a float; def when it is absent, empty, or does not start with a
	/// number
	sint32 getScriptInt(uint32 subId, sint32 def);
	float getScriptFloat(uint32 subId, float def);
	/// The entry as a color; false, and rgba untouched, when it is absent or empty
	bool getScriptColor(uint32 subId, uint8 rgba[4]);
	//@}

	/// Whether this AppData was read from a file (parse), as opposed to made by init()
	inline bool storedInFile() const { return m_StoredInFile; }

	/// The object whose AppData this is (set by CAnimatable), for the version check of the edits;
	/// NULL for an AppData read on its own
	inline void setOwner(const CSceneClass *owner) { m_Owner = owner; }

	// read access
	/// Return the entries map, do not modify directly
	inline const TMap &entries() const { return m_Entries; }

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	TMap m_Entries;
	const CSceneClass *m_Owner;
	bool m_StoredInFile;
	/// Entries in original file order (or creation order for authored entries). build() writes
	/// entries in this order, not m_Entries' key-sorted order, so files whose exporter didn't
	/// insert entries in (ClassId,SuperClassId,SubId) order still round-trip byte-identically.
	std::vector<CAppDataEntry *> m_EntryOrder;

}; /* class CAppData */

/**
 * \brief CAppDataEntryKey
 * \date 2012-08-18 18:01GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 * CAppDataEntryKey
 */
class CAppDataEntryKey : public IStorageObject
{
public:
	CAppDataEntryKey();
	virtual ~CAppDataEntryKey() NL_OVERRIDE;

	// public data
	NLMISC::CClassId ClassId;
	TSClassId SuperClassId;
	uint32 SubId;
	uint32 Size;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void serial(NLMISC::IStream &stream) NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

}; /* class CAppDataEntryKey */

/**
 * \brief CAppDataEntry
 * \date 2012-08-21 11:47GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 * This implements an entry in the AppData chunk in the storage
 */
class CAppDataEntry : public CStorageContainer
{
public:
	friend class CAppData;

public:
	CAppDataEntry();
	virtual ~CAppDataEntry() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	// public
	// Initializes a new entry
	void init();
	// Returns the key
	inline CAppDataEntryKey *key() { return m_Key; }
	// Returns the value
	template <typename T>
	T *value();

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	CAppDataEntryKey *m_Key;
	CStorageRaw *m_Raw;
	IStorageObject *m_Value;

}; /* class CAppDataEntry */

template <typename T>
T *CAppDataEntry::value()
{
	if (m_Value)
	{
		T *result = dynamic_cast<T *>(m_Value);
		if (result)
		{
			return result;
		}
		else
		{
			nlwarning("AppData value has already been cast to another type, recasting, the previous chunk becomes invalid, this may not be intended");
			NLMISC::CMemStream mem;
			m_Value->serial(mem);
			result = new T();
			result->setSize(mem.getPos());
			mem.invert();
			delete m_Value;
			m_Value = result;
			result->serial(mem);
			return result;
		}
	}
	else
	{
		nlassert(!m_Value);
		nlassert(m_Raw);
		// nldebug("Casting raw to user type");
		NLMISC::CMemStream mem;
		m_Raw->serial(mem);
		T *result = new T();
		result->setSize(mem.getPos());
		// nldebug("Read %i", mem.getPos());
		mem.invert();
		m_Raw->Value.resize(0);
		m_Key->Size = 0xFFFFFFFF;
		m_Value = result;
		result->serial(mem);
		// nldebug("Wrote %i", mem.getPos());
		return result;
	}
}

template <typename T>
T *CAppData::get(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId)
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return nullptr; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	if (it == m_Entries.end()) { nldebug("Trying to read non-existant key, this is allowed, returning NULL"); return nullptr; }
	return it->second->value<T>();
}

template <typename T>
T *CAppData::getOrCreate(NLMISC::CClassId classId, TSClassId superClassId, uint32 subId)
{
	if (m_ChunksOwnsPointers) { nlwarning("Not parsed"); return nullptr; }
	TKey key(classId, superClassId, subId);
	TMap::const_iterator it = m_Entries.find(key);
	CAppDataEntry *appDataEntry;
	if (it == m_Entries.end())
	{
		appDataEntry = new CAppDataEntry();
		appDataEntry->init();
		m_Entries[key] = appDataEntry;
		m_EntryOrder.push_back(appDataEntry);
		appDataEntry->key()->ClassId = classId;
		appDataEntry->key()->SuperClassId = superClassId;
		appDataEntry->key()->SubId = subId;
	}
	else
	{
		appDataEntry = it->second;
	}
	return appDataEntry->value<T>();
}

} /* namespace STORAGE */
} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_APP_DATA_H */

/* end of file */
