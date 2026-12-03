/**
 * \file config.cpp
 * \brief CConfig
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7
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

#include <nel/misc/types_nl.h>
#include "config.h"

// STL includes

// NeL includes
// #include <nel/misc/debug.h>
#include <nel/misc/common.h>
#include <nel/misc/vector.h>

// Project includes

using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfig::CConfig()
{

}

CConfig::~CConfig()
{

}

std::string CConfig::className() const
{
	return "Config";
}

void CConfig::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfig::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfig::clean()
{
	CStorageContainer::clean();
}

void CConfig::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfig::disown()
{
	CStorageContainer::disown();
}

// The scripted plugin definitions: 0x2180 ConfigScript holds one 0x0040 entry per scripted
// class = { 0x0050 header (superclass, class id), 0x0007 meta container }. A meta container
// starts with a 0x0060 count of the elements that follow. The class container lists the blocks;
// a block is { name, block id (0x0003), reference index (0x0003), keyword container
// { k1, v1, k2, v2, ... }, then one container per parameter { name, attribute container
// { "type", type name, "default", value, "ui", ... } } } (Config dumps of files of the version 3
// and 2010 file formats in pipeline_max_dump).

namespace {

// The elements of a meta container after its 0x0060 count, checked against the count.
static bool metaElements(const IStorageObject *so, std::vector<std::pair<uint16, const IStorageObject *> > &out, std::string &err, const char *where)
{
	out.clear();
	const CConfigScriptMetaContainer *mc = dynamic_cast<const CConfigScriptMetaContainer *>(so);
	if (!mc)
	{
		err = std::string(where) + ": not a meta container";
		return false;
	}
	const CStorageContainer::TStorageObjectContainer &ch = mc->chunks();
	CStorageContainer::TStorageObjectConstIt it = ch.begin();
	if (it == ch.end() || it->first != 0x0060)
	{
		err = std::string(where) + ": no element count";
		return false;
	}
	const CStorageValue<uint32> *count = dynamic_cast<const CStorageValue<uint32> *>(it->second);
	if (!count)
	{
		err = std::string(where) + ": element count of an unexpected size";
		return false;
	}
	for (++it; it != ch.end(); ++it)
		out.push_back(std::make_pair(it->first, (const IStorageObject *)it->second));
	if (out.size() != count->Value)
	{
		err = std::string(where) + ": element count " + NLMISC::toString(count->Value) + " for " + NLMISC::toString((uint32)out.size()) + " elements";
		return false;
	}
	return true;
}

static bool metaString(const IStorageObject *so, std::string &out)
{
	const CConfigScriptMetaString *ms = dynamic_cast<const CConfigScriptMetaString *>(so);
	if (!ms) return false;
	out = ms->Value;
	return true;
}

// A keyword value as text: strings as they are, numbers in decimal, colors as "r,g,b".
static std::string metaValueText(uint16 id, const IStorageObject *so)
{
	std::string s;
	if (metaString(so, s)) return s;
	if (const CStorageValue<uint32> *v = dynamic_cast<const CStorageValue<uint32> *>(so)) return NLMISC::toString(v->Value);
	if (const CStorageValue<sint32> *v = dynamic_cast<const CStorageValue<sint32> *>(so)) return NLMISC::toString(v->Value);
	if (const CStorageValue<float> *v = dynamic_cast<const CStorageValue<float> *>(so)) return NLMISC::toString(v->Value);
	if (const CStorageValue<NLMISC::CVector> *v = dynamic_cast<const CStorageValue<NLMISC::CVector> *>(so))
		return NLMISC::toString(v->Value.x) + "," + NLMISC::toString(v->Value.y) + "," + NLMISC::toString(v->Value.z);
	if (dynamic_cast<const CStorageContainer *>(so)) return "(container)";
	return "(value 0x" + NLMISC::toString("%04x", (uint32)id) + ")";
}

static bool decodeScriptBlock(const IStorageObject *so, SScriptBlockDef &block, std::string &err, const std::string &where)
{
	std::vector<std::pair<uint16, const IStorageObject *> > el;
	if (!metaElements(so, el, err, where.c_str())) return false;
	if (el.size() < 4)
	{
		err = where + ": fewer than four elements";
		return false;
	}
	if (!metaString(el[0].second, block.Name))
	{
		err = where + ": no block name";
		return false;
	}
	const CStorageValue<sint32> *blockId = dynamic_cast<const CStorageValue<sint32> *>(el[1].second);
	const CStorageValue<sint32> *refIndex = dynamic_cast<const CStorageValue<sint32> *>(el[2].second);
	if (!blockId || !refIndex)
	{
		err = where + " '" + block.Name + "': no block id and reference index";
		return false;
	}
	block.BlockId = blockId->Value;
	block.RefIndex = refIndex->Value;
	std::string bw = where + " '" + block.Name + "'";
	{
		std::vector<std::pair<uint16, const IStorageObject *> > kw;
		if (!metaElements(el[3].second, kw, err, (bw + " keywords").c_str())) return false;
		if (kw.size() % 2)
		{
			err = bw + ": odd number of keyword elements";
			return false;
		}
		for (size_t i = 0; i < kw.size(); i += 2)
		{
			std::string k;
			if (!metaString(kw[i].second, k))
			{
				err = bw + ": keyword name is not a string";
				return false;
			}
			block.Keywords.push_back(std::make_pair(k, metaValueText(kw[i + 1].first, kw[i + 1].second)));
		}
	}
	for (size_t i = 4; i < el.size(); ++i)
	{
		std::string pw = bw + " parameter " + NLMISC::toString((uint32)(i - 4));
		std::vector<std::pair<uint16, const IStorageObject *> > pe;
		if (!metaElements(el[i].second, pe, err, pw.c_str())) return false;
		SScriptParamDef param;
		if (pe.size() != 2 || !metaString(pe[0].second, param.Name))
		{
			err = pw + ": not a { name, attributes } pair";
			return false;
		}
		std::vector<std::pair<uint16, const IStorageObject *> > attr;
		if (!metaElements(pe[1].second, attr, err, (pw + " '" + param.Name + "' attributes").c_str())) return false;
		for (size_t a = 0; a + 1 < attr.size(); a += 2)
		{
			std::string k;
			if (metaString(attr[a].second, k) && NLMISC::nlstricmp(k, "type") == 0)
			{
				param.Type = metaValueText(attr[a + 1].first, attr[a + 1].second);
				break;
			}
		}
		block.Params.push_back(param);
	}
	return true;
}

static bool decodeScriptEntry(const IStorageObject *so, SScriptClassDef &def, std::string &err)
{
	const CConfigScriptEntry *entry = dynamic_cast<const CConfigScriptEntry *>(so);
	if (!entry)
	{
		err = "ConfigScript entry: not a container";
		return false;
	}
	const CConfigScriptHeader *header = nullptr;
	const IStorageObject *meta = nullptr;
	for (CStorageContainer::TStorageObjectConstIt it = entry->chunks().begin(); it != entry->chunks().end(); ++it)
	{
		if (it->first == 0x0050) header = dynamic_cast<const CConfigScriptHeader *>(it->second);
		else if (it->first == 0x0007 && !meta) meta = it->second;
	}
	if (!header || !meta)
	{
		err = "ConfigScript entry: no header or no definition";
		return false;
	}
	def.SuperClassId = header->SuperClassID;
	def.ClassId = header->ClassID;
	std::string where = "ConfigScript " + NLMISC::toString("0x%x", def.SuperClassId) + " " + def.ClassId.toString();
	std::vector<std::pair<uint16, const IStorageObject *> > blocks;
	if (!metaElements(meta, blocks, err, where.c_str())) return false;
	for (size_t i = 0; i < blocks.size(); ++i)
	{
		SScriptBlockDef block;
		if (!decodeScriptBlock(blocks[i].second, block, err, where + " block " + NLMISC::toString((uint32)i))) return false;
		def.Blocks.push_back(block);
	}
	return true;
}

} /* anonymous namespace */

sint32 SScriptBlockDef::findParam(const std::string &name) const
{
	for (size_t i = 0; i < Params.size(); ++i)
		if (NLMISC::nlstricmp(Params[i].Name, name) == 0) return (sint32)i;
	return -1;
}

sint32 SScriptClassDef::findBlock(const std::string &name) const
{
	for (size_t i = 0; i < Blocks.size(); ++i)
		if (NLMISC::nlstricmp(Blocks[i].Name, name) == 0) return (sint32)i;
	return -1;
}

bool SScriptClassDef::findParam(const std::string &name, uint &blockIndex, uint16 &paramId) const
{
	for (size_t b = 0; b < Blocks.size(); ++b)
	{
		sint32 id = Blocks[b].findParam(name);
		if (id >= 0)
		{
			blockIndex = (uint)b;
			paramId = (uint16)id;
			return true;
		}
	}
	return false;
}

bool CConfig::scriptClasses(std::vector<SScriptClassDef> &out, std::string &err) const
{
	out.clear();
	for (TStorageObjectConstIt it = m_Chunks.begin(); it != m_Chunks.end(); ++it)
	{
		if (it->first != 0x2180) continue;
		const CConfigScript *script = dynamic_cast<const CConfigScript *>(it->second);
		if (!script)
		{
			// A file without scripted plugin instances stores 0x2180 as an empty leaf.
			const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
			if (raw && raw->Value.empty()) continue;
			err = "ConfigScript 0x2180 is neither a container nor empty";
			return false;
		}
		for (TStorageObjectConstIt et = script->chunks().begin(); et != script->chunks().end(); ++et)
		{
			if (et->first != 0x0040) continue;
			SScriptClassDef def;
			if (!decodeScriptEntry(et->second, def, err)) return false;
			out.push_back(def);
		}
	}
	return true;
}

bool CConfig::findScriptClass(uint32 superClassId, const NLMISC::CClassId &classId, SScriptClassDef &out, std::string &err) const
{
	err.clear();
	for (TStorageObjectConstIt it = m_Chunks.begin(); it != m_Chunks.end(); ++it)
	{
		if (it->first != 0x2180) continue;
		const CConfigScript *script = dynamic_cast<const CConfigScript *>(it->second);
		if (!script)
		{
			// A file without scripted plugin instances stores 0x2180 as an empty leaf.
			const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
			if (raw && raw->Value.empty()) continue;
			err = "ConfigScript 0x2180 is neither a container nor empty";
			return false;
		}
		for (TStorageObjectConstIt et = script->chunks().begin(); et != script->chunks().end(); ++et)
		{
			if (et->first != 0x0040) continue;
			const CConfigScriptEntry *entry = dynamic_cast<const CConfigScriptEntry *>(et->second);
			if (!entry) continue;
			const CConfigScriptHeader *header = dynamic_cast<const CConfigScriptHeader *>(entry->findStorageObject(0x0050));
			if (!header || header->SuperClassID != superClassId || header->ClassID != classId) continue;
			out = SScriptClassDef();
			return decodeScriptEntry(entry, out, err);
		}
	}
	return false;
}

IStorageObject *CConfig::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x20a0: // unknown
			return new CConfig20a0();
		case 0x2180: // CConfigScript
			return new CConfigScript();
		}
	}
	else
	{
		switch (id)
		{
		case 0x2090: // unknown; known values: 1 (m3), 0 (m9, m2008, m2010)
			return new CStorageValue<sint32>();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfig20a0::CConfig20a0()
{

}

CConfig20a0::~CConfig20a0()
{

}

std::string CConfig20a0::className() const
{
	return "Config20a0";
}

void CConfig20a0::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfig20a0::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfig20a0::clean()
{
	CStorageContainer::clean();
}

void CConfig20a0::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfig20a0::disown()
{
	CStorageContainer::disown();
}

IStorageObject *CConfig20a0::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x0110: // CConfig20a0Entry
			return new CConfig20a0Entry();
		}
	}
	else
	{
		switch (id)
		{
		case 0x0100: // CConfig20a0Header: Number of entries
			return new CStorageValue<sint32>();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfig20a0Entry::CConfig20a0Entry()
{

}

CConfig20a0Entry::~CConfig20a0Entry()
{

}

std::string CConfig20a0Entry::className() const
{
	return "Config20a0Entry";
}

void CConfig20a0Entry::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfig20a0Entry::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfig20a0Entry::clean()
{
	CStorageContainer::clean();
}

void CConfig20a0Entry::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfig20a0Entry::disown()
{
	CStorageContainer::disown();
}

IStorageObject *CConfig20a0Entry::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x0300: // unknown, contains 0x0100 with 4 bytes int value
			return CStorageContainer::createChunkById(id, container);
		}
	}
	else
	{
		switch (id)
		{
		case 0x0100: // unknown
		case 0x0110: // unknown
		case 0x0120: // unknown
		case 0x0130: // unknown
		case 0x0140: // unknown
		case 0x0150: // unknown
		case 0x0160: // unknown
		case 0x0161: // unknown
		case 0x0170: // unknown
		case 0x0180: // unknown
		case 0x0190: // unknown
		case 0x0200: // unknown
		case 0x0210: // unknown
		case 0x0220: // unknown
		case 0x0230: // unknown
		case 0x0240: // unknown
		case 0x0250: // unknown
		case 0x0270: // unknown
		case 0x0280: // unknown
		case 0x0310: // unknown
		case 0x0320: // unknown
			return new CStorageValue<sint32>();
		case 0x0260: // unknown
			return new CStorageValue<sint64>();
		case 0x0330: // unknown, 16 bytes
			return CStorageContainer::createChunkById(id, container);
		case 0x0290: // unknown
		case 0x0390: // unknown
			return new CStorageValue<ucstring>();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfigScript::CConfigScript()
{

}

CConfigScript::~CConfigScript()
{

}

std::string CConfigScript::className() const
{
	return "ConfigScript";
}

void CConfigScript::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfigScript::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfigScript::clean()
{
	CStorageContainer::clean();
}

void CConfigScript::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfigScript::disown()
{
	CStorageContainer::disown();
}

IStorageObject *CConfigScript::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x0040: // ConfigScriptEntry
			return new CConfigScriptEntry();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfigScriptEntry::CConfigScriptEntry()
{

}

CConfigScriptEntry::~CConfigScriptEntry()
{

}

std::string CConfigScriptEntry::className() const
{
	return "ConfigScriptEntry";
}

void CConfigScriptEntry::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfigScriptEntry::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfigScriptEntry::clean()
{
	CStorageContainer::clean();
}

void CConfigScriptEntry::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfigScriptEntry::disown()
{
	CStorageContainer::disown();
}

IStorageObject *CConfigScriptEntry::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x0007: // ConfigScriptMetaContainer
			return new CConfigScriptMetaContainer();
		}
	}
	else
	{
		switch (id)
		{
		case 0x0050: // ConfigScriptHeader
			return new CConfigScriptHeader();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfigScriptHeader::CConfigScriptHeader()
{

}

CConfigScriptHeader::~CConfigScriptHeader()
{

}

std::string CConfigScriptHeader::className() const
{
	return "ConfigScriptHeader";
}

void CConfigScriptHeader::serial(NLMISC::IStream &stream)
{
	stream.serial(SuperClassID);
	stream.serial(ClassID);
}

void CConfigScriptHeader::toString(std::ostream &ostream, const std::string &pad) const
{
	ostream << "(" << className() << ") { ";
	ostream << "\n" << pad << "SuperClassID: " << SuperClassID;
	ostream << "\n" << pad << "ClassID: " << NLMISC::toString(ClassID);
	ostream << " } ";
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfigScriptMetaContainer::CConfigScriptMetaContainer()
{

}

CConfigScriptMetaContainer::~CConfigScriptMetaContainer()
{

}

std::string CConfigScriptMetaContainer::className() const
{
	return "ConfigScriptMetaContainer";
}

void CConfigScriptMetaContainer::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CConfigScriptMetaContainer::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
}

void CConfigScriptMetaContainer::clean()
{
	CStorageContainer::clean();
}

void CConfigScriptMetaContainer::build(uint16 version, uint filter)
{
	CStorageContainer::build(version);
}

void CConfigScriptMetaContainer::disown()
{
	CStorageContainer::disown();
}

IStorageObject *CConfigScriptMetaContainer::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		switch (id)
		{
		case 0x0007: // ConfigScriptMetaContainer
			return new CConfigScriptMetaContainer();
		}
	}
	else
	{
		switch (id)
		{
		case 0x0001: // type: boolean (stored in four bytes, yes)
			return new CStorageValue<uint32>();
		// 0x0002: value kind not seen yet, read as raw bytes (CStorageRaw, the default below)
		case 0x0003: // type: integer (not sure if signed)
			return new CStorageValue<sint32>();
		case 0x0004: // type: float
			return new CStorageValue<float>();
		case 0x0005: // type: string (same format as the meta string)
		case 0x0006: // ConfigScriptMetaString
			return new CConfigScriptMetaString();
		case 0x0008: // type: color (stored as 3 float vector)
			return new CStorageValue<NLMISC::CVector>;
		case 0x0060: // ConfigScriptMetaContainerHeader (contains the number of entries, amusingly)
			return new CStorageValue<uint32>();
		}
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CConfigScriptMetaString::CConfigScriptMetaString()
{

}

CConfigScriptMetaString::~CConfigScriptMetaString()
{

}

std::string CConfigScriptMetaString::className() const
{
	return "ConfigScriptMetaString";
}

void CConfigScriptMetaString::serial(NLMISC::IStream &stream)
{
	if (stream.isReading())
	{
		uint32 size;
		stream.serial(size);
		Value.resize(size - 1);
	}
	else
	{
		uint32 size = Value.size() + 1;
		stream.serial(size);
	}
	if (!Value.empty())
		stream.serialBuffer(static_cast<uint8 *>(static_cast<void *>(&Value[0])), Value.size());
	uint8 endByte = 0;
	stream.serial(endByte);
	nlassert(endByte == 0);
}

void CConfigScriptMetaString::toString(std::ostream &ostream, const std::string &pad) const
{
	ostream << "(" << className() << ") { " << Value << " } ";
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
