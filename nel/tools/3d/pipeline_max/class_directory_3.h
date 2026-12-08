/**
 * \file class_directory_3.h
 * \brief CClassDirectory3
 * \date 2012-08-18 18:01GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CClassDirectory3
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

#ifndef PIPELINE_CLASS_DIRECTORY_3_H
#define PIPELINE_CLASS_DIRECTORY_3_H
#include <nel/misc/types_nl.h>

// STL includes
#include <map>
#include <utility>

// NeL includes
#include <nel/misc/class_id.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "storage_object.h"
#include "storage_value.h"
#include "scene_class.h"

namespace PIPELINE {
namespace MAX {

class CDllDirectory;

class CClassEntry;

/**
 * \brief CClassDirectory3
 * \date 2012-08-18 18:01GMT
 * \author Jan Boon (Kaetemi)
 * This class is used for parsing the local class indices in a max file,
 * both reading and writing is supported. It is not used at runtime,
 * and should be reset when no longer necessary. Plugins have their own
 * static copy of the actual ISceneClassDesc. This class only contains
 * CClassEntry instances, which should not be used directly.
 */
class CClassDirectory3 : public CStorageContainer
{
public:
	CClassDirectory3(CDllDirectory *dllDirectory);
	virtual ~CClassDirectory3() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	// public
	// Get a class entry corresponding to a chunk index, pointers become invalid after reset
	const CClassEntry *get(uint16 index) const;
	/// Whether the directory has an entry of that index (get stops on an index it has not)
	bool hasIndex(uint16 index) const;
	// Reset the class directory, all class entry pointers become invalid, use class id and scene class registry
	void reset();
	// Get or create the chunk index for a class by class description (looked up by superclass
	// and class id together)
	uint16 getOrCreateIndex(const ISceneClassDesc *sceneClassDesc);
	// Find the chunk index of the entry for (superclass, class id), false when there is none
	bool findIndex(TSClassId superClassId, const NLMISC::CClassId &classId, uint16 &index) const;
	/// The number of entries (parsed). An entry getOrCreateIndex makes is the last one: a file then stores the
	/// class after the class of its scene object, as files of the modelling program do too (1,178 of the 8,636
	/// files of the graphics repository store classes after it).
	uint16 entryCount() const;
	/// Whether an edit of a file may give it an entry of the class (getOrCreateIndex): a class of the library's
	/// own or of a script (no dll entry), or of a plugin file the file lists already. A save writes no dll
	/// directory, so the entry of a class of a plugin file the file does not list would name a dll entry the
	/// written file does not have: false with why.
	bool canCreateIndex(const ISceneClassDesc *sceneClassDesc, std::string &why) const;
	/// Whether the last entry is the entry of (superclass, class id) at \a index: the one an edit made with
	/// getOrCreateIndex, when entries are added at the end and taken out from the end. False with why.
	bool canRemoveLastEntry(TSClassId superClassId, const NLMISC::CClassId &classId, uint16 index, std::string &why) const;
	/// Takes the last entry out again: the inverse of a getOrCreateIndex that made it, for an edit that is
	/// taken back before a save. The caller makes sure no object of the scene is of that class any more. False
	/// with why, and nothing changed, when the last entry is not the one of that class at that index
	/// (canRemoveLastEntry).
	bool removeLastEntry(TSClassId superClassId, const NLMISC::CClassId &classId, uint16 index, std::string &why);

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	// A class id is only unique within its superclass
	typedef std::pair<TSClassId, NLMISC::CClassId> TClassKey;

	TStorageObjectContainer m_ChunkCache;
	std::vector<CClassEntry *> m_Entries;
	std::map<TClassKey, uint16> m_ClassIdToIndex;

	CDllDirectory *m_DllDirectory;

}; /* class CClassDirectory3 */

/**
 * \brief CClassEntryHeader
 * \date 2012-08-18 18:01GMT
 * \author Jan Boon (Kaetemi)
 * CClassEntryHeader
 */
class CClassEntryHeader : public IStorageObject
{
public:
	CClassEntryHeader();
	virtual ~CClassEntryHeader() NL_OVERRIDE;

	// public data
	sint32 DllIndex;
	NLMISC::CClassId ClassId;
	uint32 SuperClassId;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void serial(NLMISC::IStream &stream) NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

}; /* class CClassEntryHeader */

/**
 * \brief CClassEntry
 * \date 2012-08-18 18:01GMT
 * \author Jan Boon (Kaetemi)
 * CClassEntry
 */
class CClassEntry : public CStorageContainer
{
public:
	CClassEntry();
	CClassEntry(CDllDirectory *dllDirectory, const ISceneClassDesc *sceneClassDesc);
	virtual ~CClassEntry() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	// read access
	const ucstring &displayName() const { return m_Name->Value; }
	sint32 dllIndex() const { return m_Header->DllIndex; }
	NLMISC::CClassId classId() const { return m_Header->ClassId; }
	uint32 superClassId() const { return m_Header->SuperClassId; }

	// debug
	void overrideClassId(NLMISC::CClassId classId) { m_Header->ClassId = classId; }

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;
	CClassEntryHeader *m_Header;
	CStorageValue<ucstring> *m_Name;

}; /* class CClassEntry */

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_CLASS_DIRECTORY_3_H */

/* end of file */
