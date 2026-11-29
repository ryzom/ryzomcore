/**
 * \file config.h
 * \brief CConfig
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CConfig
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

#ifndef PIPELINE_CONFIG_H
#define PIPELINE_CONFIG_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

// NeL includes
#include <nel/misc/class_id.h>

// Project includes
#include "storage_object.h"
#include "storage_value.h"

namespace PIPELINE {
namespace MAX {

/// One parameter of a scripted plugin's parameter block, as stored in the file's Config stream.
/// The parameter id the ParamBlock2 records carry is the position of the parameter in its block.
struct SScriptParamDef
{
	std::string Name;
	/// The "type" keyword as written by the script (case as stored: "boolean", "Boolean", "color", ...)
	std::string Type;
};

/// One parameter block of a scripted plugin definition.
struct SScriptBlockDef
{
	std::string Name;
	/// The block id written in the ParamBlock2 header (0x0009 chunk)
	sint32 BlockId;
	/// The reference index of the block's ParamBlock2 on the scripted object
	sint32 RefIndex;
	/// Block keywords (for example "rollout" and the rollout name), in stored order
	std::vector<std::pair<std::string, std::string> > Keywords;
	/// Parameters in declaration order: Params[id] is the parameter with id `id`
	std::vector<SScriptParamDef> Params;

	SScriptBlockDef()
	    : BlockId(-1)
	    , RefIndex(-1)
	{
	}
	/// Parameter id for a name (case-insensitive, as script names are), -1 when absent
	sint32 findParam(const std::string &name) const;
};

/// The definition of one scripted plugin class (scripted material, texmap, ...) that the file
/// was saved with: the 0x2180 ConfigScript entry of the Config stream.
struct SScriptClassDef
{
	uint32 SuperClassId;
	NLMISC::CClassId ClassId;
	std::vector<SScriptBlockDef> Blocks;

	SScriptClassDef()
	    : SuperClassId(0)
	    , ClassId(NLMISC::CClassId::Null)
	{
	}
	/// Index of a block in Blocks by name (case-insensitive), -1 when absent
	sint32 findBlock(const std::string &name) const;
	/// Locate a parameter by name over all blocks (names are unique over a scripted plugin's
	/// blocks). Returns false when the name is absent.
	bool findParam(const std::string &name, uint &blockIndex, uint16 &paramId) const;
};

/**
 * \brief CConfig
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CConfig
 */
class CConfig : public CStorageContainer
{
public:
	CConfig();
	virtual ~CConfig() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	/// Decode the stored definition of the scripted plugin class (superClassId, classId). Valid
	/// after serial (and parse). Returns false when the file carries no definition for that class
	/// (err is then empty) or when the stored definition does not have the expected layout (err
	/// says where).
	bool findScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, SScriptClassDef &out, std::string &err) const;
	/// Every scripted plugin class definition the file carries, in stored order. Returns false
	/// and fills err on the first definition that does not have the expected layout.
	bool scriptClasses(std::vector<SScriptClassDef> &out, std::string &err) const;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfig */

/**
 * \brief CConfig20a0
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfig
 */
class CConfig20a0 : public CStorageContainer
{
public:
	CConfig20a0();
	virtual ~CConfig20a0() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfig20a0 */

/**
 * \brief CConfig20a0Entry
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfig20a0Entry
 */
class CConfig20a0Entry : public CStorageContainer
{
public:
	CConfig20a0Entry();
	virtual ~CConfig20a0Entry() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfig20a0Entry */

/**
 * \brief CConfigScript
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfig
 */
class CConfigScript : public CStorageContainer
{
public:
	CConfigScript();
	virtual ~CConfigScript() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfigScript */

/**
 * \brief CConfigScriptEntry
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfig
 */
class CConfigScriptEntry : public CStorageContainer
{
public:
	CConfigScriptEntry();
	virtual ~CConfigScriptEntry() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfigScriptEntry */

/**
 * \brief CConfigScriptHeader
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfigScriptHeader
 */
class CConfigScriptHeader : public IStorageObject
{
public:
	CConfigScriptHeader();
	virtual ~CConfigScriptHeader() NL_OVERRIDE;

	// public data
	uint32 SuperClassID;
	NLMISC::CClassId ClassID;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void serial(NLMISC::IStream &stream) NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

}; /* class CConfigScriptHeader */

/**
 * \brief CConfigScriptMetaContainer
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfigScriptMetaContainer
 * This is totally hilarious.
 */
class CConfigScriptMetaContainer : public CStorageContainer
{
public:
	CConfigScriptMetaContainer();
	virtual ~CConfigScriptMetaContainer() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

}; /* class CConfigScriptMetaContainer */

/**
 * \brief CConfigScriptMetaString
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * CConfigScriptMetaString
 */
class CConfigScriptMetaString : public IStorageObject
{
public:
	CConfigScriptMetaString();
	virtual ~CConfigScriptMetaString() NL_OVERRIDE;

	// public data
	std::string Value;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void serial(NLMISC::IStream &stream) NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;

}; /* class CConfigScriptMetaString */

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_CONFIG_H */

/* end of file */
