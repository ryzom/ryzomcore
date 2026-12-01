/**
 * \file object_dump.cpp
 * \brief --object-dump: the streams, directories and objects of a .max file as text for comparing two saves.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * One line per stream, dll entry, class entry, stored script definition and object, and under each
 * object one line per chunk (size, checksum and the first bytes; the chunks of a container indented
 * under it), its application data entries in stored order and its references by storage index. Two
 * saves of a scene that differ by one step of an edit then differ in the lines of what the step
 * touched: the dump is the tool the stored form of a new object is read with.
 */

/*
 * Copyright (C) 2026  by authors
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
#include "mtl_tests.h"

#include <cstdio>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

std::string tok(const std::string &s, size_t max = 120)
{
	if (s.empty()) return "-";
	std::string r = s.size() > max ? s.substr(0, max) + ".." : s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || r[i] == '\t' || r[i] == '\n' || r[i] == '\r' || (uint8)r[i] < 0x20 || (uint8)r[i] >= 0x7f) r[i] = '_';
	return r;
}

uint32 crc32Of(const std::vector<uint8> &v)
{
	uint32 crc = 0xffffffffu;
	for (size_t i = 0; i < v.size(); ++i)
	{
		crc ^= v[i];
		for (int k = 0; k < 8; ++k)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

std::string hexHead(const std::vector<uint8> &v, size_t max)
{
	std::string s;
	for (size_t i = 0; i < v.size() && i < max; ++i)
		s += NLMISC::toString("%02x", (uint32)v[i]);
	if (v.size() > max) s += "..";
	return s.empty() ? "-" : s;
}

void dumpChunks(const CStorageContainer *c, const std::string &pad, uint depth, size_t head)
{
	for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it)
	{
		if (it->second->isContainer())
		{
			std::cout << pad << NLMISC::toString("%04x", (uint32)it->first) << " container\n";
			if (depth < 4) dumpChunks(static_cast<CStorageContainer *>(it->second), pad + "  ", depth + 1, head);
			continue;
		}
		STORAGE::CAppDataEntryKey *key = dynamic_cast<STORAGE::CAppDataEntryKey *>(it->second);
		if (key)
		{
			std::cout << pad << NLMISC::toString("%04x", (uint32)it->first) << " key class=" << NLMISC::toString("%08x-%08x", key->ClassId.a(), key->ClassId.b())
			          << NLMISC::toString(" s=0x%x sub=%u size=%u\n", key->SuperClassId, key->SubId, key->Size);
			continue;
		}
		CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
		if (raw)
		{
			std::cout << pad << NLMISC::toString("%04x size=%u crc=%08x head=", (uint32)it->first, (uint32)raw->Value.size(), crc32Of(raw->Value)) << hexHead(raw->Value, head) << "\n";
			continue;
		}
		// a typed leaf: its bytes as it writes them
		NLMISC::CMemStream mem;
		it->second->serial(mem);
		std::vector<uint8> bytes(mem.buffer(), mem.buffer() + mem.length());
		std::cout << pad << NLMISC::toString("%04x typed size=%u crc=%08x head=", (uint32)it->first, (uint32)bytes.size(), crc32Of(bytes)) << hexHead(bytes, head) << "\n";
	}
}

} // namespace

int objectDump(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	const size_t head = verbose ? 4096 : 40;
	for (size_t i = 0; i < in.streamNames().size(); ++i)
	{
		std::vector<uint8> b;
		in.readStream(in.streamNames()[i].c_str(), b);
		std::cout << "STREAM " << tok(in.streamNames()[i]) << " size=" << b.size() << NLMISC::toString(" crc=%08x\n", crc32Of(b));
	}
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b)) return 1;
		{
			CStorageStream ss(b);
			dll.serial(ss);
			std::cout << "DLLDIRECTORY\n";
			dumpChunks(&dll, "  ", 0, 96);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b)) return 1;
		{
			CStorageStream ss(b);
			cd.serial(ss);
			std::cout << "CLASSDIRECTORY\n";
			dumpChunks(&cd, "  ", 0, 96);
			cd.parse(VersionUnknown);
		}
		if (in.readStream("Config", b))
		{
			CConfig config;
			CStorageStream ss(b);
			config.serial(ss);
			std::cout << "CONFIG\n";
			for (CStorageContainer::TStorageObjectConstIt it = config.chunks().begin(); it != config.chunks().end(); ++it)
			{
				if (it->first == 0x2180 && it->second->isContainer())
				{
					std::cout << "  2180 scriptdefinitions\n";
					dumpChunks(static_cast<CStorageContainer *>(it->second), "    ", 0, verbose ? 4096 : 64);
				}
				else if (it->second->isContainer())
					std::cout << NLMISC::toString("  %04x container\n", (uint32)it->first);
				else
				{
					CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
					if (raw) std::cout << NLMISC::toString("  %04x size=%u crc=%08x\n", (uint32)it->first, (uint32)raw->Value.size(), crc32Of(raw->Value));
				}
			}
		}
		if (in.readStream("ClassData", b))
		{
			CStorageContainer classData;
			CStorageStream ss(b);
			classData.serial(ss);
			std::cout << "CLASSDATA\n";
			dumpChunks(&classData, "  ", 0, 48);
		}
		if (!in.readStream("Scene", b)) return 1;
		CStorageStream ss(b);
		scene.serial(ss);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL object-dump: " << e.what() << "\n";
		return 1;
	}
	CSceneClassContainer *ssc = scene.container();
	std::cout << NLMISC::toString("SCENE version=0x%04x objects=%u\n", (uint32)scene.version(), (uint32)ssc->chunks().size());
	// the raw chunks of every object, kept as text until the parse gave the references
	std::vector<CSceneClass *> objects;
	std::vector<std::string> names;
	std::map<CSceneClass *, uint32> indexOf;
	std::vector<std::string> texts;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = static_cast<CSceneClass *>(it->second);
		std::string name = "Derived";
		if (it->first != 0x2032 && it->first != 0x2033)
		{
			const CClassEntry *e = cd.get(it->first);
			name = e ? tok(e->displayName().toUtf8()) : "?";
		}
		indexOf[sc] = (uint32)objects.size();
		objects.push_back(sc);
		names.push_back(name + NLMISC::toString("(class %u)", (uint32)it->first));
	}
	// print the raw chunks now (the parse changes what the objects hold)
	for (size_t i = 0; i < objects.size(); ++i)
	{
		std::cout << "OBJ " << i << " " << names[i] << "\n";
		dumpChunks(objects[i], "  ", 0, head);
	}
	try
	{
		scene.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL object-dump: parse: " << e.what() << "\n";
		return 1;
	}
	std::cout << "REFERENCES\n";
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(objects[i]);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(objects[i]);
		std::string line;
		if (node)
		{
			line += " name='" + tok(node->userName().toUtf8()) + "'";
			INode *parent = node->parent();
			std::map<CSceneClass *, uint32>::const_iterator pi = parent ? indexOf.find(parent) : indexOf.end();
			if (pi != indexOf.end()) line += NLMISC::toString(" parent=%u", pi->second);
		}
		if (rm)
		{
			line += std::string(" refs(") + (rm->hasReferencesChunk() ? (rm->referencesAsMap() ? "map" : "array") : "none") + ")=";
			for (uint r = 0; r < rm->nbReferences(); ++r)
			{
				CSceneClass *t = rm->getReference(r);
				if (!t) continue;
				std::map<CSceneClass *, uint32>::const_iterator ti = indexOf.find(t);
				line += NLMISC::toString("%u:%d%s ", r, ti != indexOf.end() ? (sint32)ti->second : -1, (ti != indexOf.end() && ti->second > i) ? "(forward)" : "");
			}
		}
		if (!line.empty()) std::cout << "R " << i << " " << names[i] << line << "\n";
	}
	std::cout << "DONE\n";
	return 0;
}

/* end of file */
