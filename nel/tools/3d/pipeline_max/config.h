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

class CConfigTime;

/// A value of the stored definition of a scripted plugin class. The Config stream keeps a definition as a
/// tree of these, each a chunk of the id of its kind: the blocks of the class, each with its name, block
/// id, reference index, keywords and parameters, each parameter with its name and its keywords ("type",
/// "default", "ui") as the script wrote them.
struct SScriptValue
{
	enum TKind
	{
		/// Chunk 0x0001: a boolean, in four bytes (I)
		Bool,
		/// Chunk 0x0003: an integer (I)
		Int,
		/// Chunk 0x0004: a float (F[0])
		Float,
		/// Chunk 0x0005: a string value (S)
		Text,
		/// Chunk 0x0006: a name or a keyword (S)
		Name,
		/// Chunk 0x0008: three floats (F), a color as the script wrote it (0 to 255)
		Color,
		/// Chunk 0x0007: a count (chunk 0x0060) and that many values (Values)
		List
	};
	TKind Kind;
	sint32 I;
	float F[3];
	std::string S;
	std::vector<SScriptValue> Values;

	SScriptValue()
	    : Kind(List)
	    , I(0)
	{
		F[0] = F[1] = F[2] = 0.0f;
	}
	static SScriptValue makeBool(bool v);
	static SScriptValue makeInt(sint32 v);
	static SScriptValue makeFloat(float v);
	static SScriptValue makeName(const std::string &v);
	static SScriptValue makeColor(float r, float g, float b);
	static SScriptValue makeList();
	/// Adds a value to a list and returns the list
	SScriptValue &add(const SScriptValue &v);
};

/// One parameter of a scripted plugin's parameter block, as stored in the file's Config stream.
/// The parameter id the ParamBlock2 records carry is the position of the parameter in its block.
struct SScriptParamDef
{
	std::string Name;
	/// The "type" keyword as written by the script (case as stored: "boolean", "Boolean", "color", ...)
	std::string Type;
	/// The "default" keyword: whether the script gives the parameter one, and its value as stored (a Bool, an
	/// Int, a Float or a Color: the kind of the literal the script wrote, so a float parameter may have an Int)
	bool HasDefault;
	SScriptValue Default;
	/// The keywords of the parameter in stored order ("type", "default", "ui", ...), as the script wrote them
	std::vector<std::string> Keywords;

	SScriptParamDef()
	    : HasDefault(false)
	{
	}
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

	//! \name The stored definitions as they are written (an edit that adds the first object of a scripted
	//! class to a file adds the definition of the class: the modelling program stores one per scripted
	//! class a file holds an object of)
	//@{
	/// The number of definitions the file carries
	uint scriptClassCount() const;
	/// The whole stored definition of a class as a tree of values (a List of its blocks). False when the
	/// file carries none for the class (err is then empty), or when it holds a chunk that is no value of
	/// SScriptValue (err names it).
	bool readScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, SScriptValue &out, std::string &err) const;
	/// The bytes of the stored definition of a class (its entry of the definitions chunk: the header and the
	/// tree), for comparing two definitions; false when the file carries none for the class
	bool scriptClassBytes(uint32 superClassId, const NLMISC::CClassId &classId, std::vector<uint8> &out) const;
	/// The bytes addScriptClass stores for a definition, without a file
	static void buildScriptClassBytes(uint32 superClassId, const NLMISC::CClassId &classId, const SScriptValue &definition, std::vector<uint8> &out);
	/// Whether addScriptClass can add the definition of a class: the file has a definitions chunk, as an empty
	/// leaf or as a container, and carries no definition of the class. False with err otherwise.
	bool canAddScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, std::string &err) const;
	/// Adds the definition of a class after the definitions the file carries. A file without an object of
	/// a scripted class stores its definitions chunk (0x2180) as an empty leaf: it becomes a container, the
	/// form the modelling program gives it with the first scripted object. Returns false with err, and
	/// nothing changed, when the file carries a definition of the class already, has no definitions chunk, or
	/// stores it in another form than an empty leaf or a container, or when the definition is no List.
	bool addScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, const SScriptValue &definition, std::string &err);
	/// Takes the definition of a class out again when it is the last one: the inverse of the addScriptClass
	/// that added it, for an edit that is taken back before a save (a container that addScriptClass made of
	/// an empty leaf becomes the empty leaf again when it holds no definition any more). False with err, and
	/// nothing changed, when the last definition is not of that class.
	bool removeLastScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, std::string &err);
	/// Whether removeLastScriptClass takes the last definition out: it is that of the class. False with err.
	bool canRemoveLastScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, std::string &err) const;
	//@}

	/// The time configuration of the file (container 0x20b0), NULL when the stream holds none
	const CConfigTime *timeConfiguration() const;
	/// The time the file was saved at, in ticks (CConfigTime::currentTime). False with why when the stream holds no
	/// time configuration, or no time in it.
	bool storedTime(sint32 &ticks, std::string &why) const;

protected:
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	/// The definitions chunk was an empty leaf that addScriptClass made a container
	bool m_MadeDefinitionsContainer;

}; /* class CConfig */

/**
 * \brief CConfigTime
 * The time configuration of a file, container 0x20b0 of the Config stream: the frame rate (leaf 0x0010, in frames a
 * second), the animation range (0x0050 its start, 0x0060 its end, in ticks: 4800 a second) and the time the time slider
 * was at when the file was saved (0x0070, in ticks), which is the time the file opens at. The two files of the probe
 * P_keyed_default, saved with the time slider at frame 50 and at frame 0 of a range of 0 to 100 frames at 30 frames a
 * second, hold 30, 0, 16000, and 8000 and 0 there, and differ in the Config stream in 0x0070 only. The other chunks of
 * the container are not read. Every chunk stays as it is stored: a value is read from its leaf, and the leaves are
 * written back unchanged.
 */
class CConfigTime : public CStorageContainer
{
public:
	CConfigTime();
	virtual ~CConfigTime() NL_OVERRIDE;

	// inherited
	virtual std::string className() const NL_OVERRIDE;
	virtual void toString(std::ostream &ostream, const std::string &pad = "") const NL_OVERRIDE;
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;

	/// The frame rate, in frames a second; false when the container holds no 4-byte leaf 0x0010
	bool frameRate(sint32 &framesPerSecond) const;
	/// The start and the end of the animation range, in ticks; false without both 4-byte leaves
	bool animationRange(sint32 &start, sint32 &end) const;
	/// The time the time slider was at when the file was saved, in ticks; false without its 4-byte leaf
	bool currentTime(sint32 &ticks) const;

private:
	/// The value of the 4-byte leaf of the id; false when the container holds none
	bool leafValue(uint16 id, sint32 &value) const;

}; /* class CConfigTime */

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
