/**
 * \file layout_census.cpp
 * \brief --layout-census: how the objects that a NeL scene setup adds are stored, one line per fact.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * Every line starts with "L " and a tag, followed by key=value tokens; a line that repeats in a
 * file carries n=<count>. layout_census.py counts the lines over a corpus. The census is the
 * evidence for writing new objects into a scene: for the classes a node of a NeL scripted plugin
 * is made of (the node, its transform controllers, the scripted object, its delegate and their
 * parameter blocks) and for the classes of a NeL material and a bitmap texture, the chunks each
 * object stores in order with the content of each, the order the objects have in the file relative
 * to each other, the references that point forward in the file, and the directory entries of
 * their classes.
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
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/root_node.h"
#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

std::string tok(const std::string &s, size_t max = 96)
{
	if (s.empty()) return "-";
	std::string r = s.size() > max ? s.substr(0, max) + ".." : s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || r[i] == '\t' || r[i] == '\n' || r[i] == '\r' || (uint8)r[i] < 0x20 || r[i] == '=') r[i] = '_';
	return r;
}

std::string classIdText(const NLMISC::CClassId &id)
{
	return NLMISC::toString("%08x-%08x", id.a(), id.b());
}

struct SLines
{
	std::map<std::string, uint> Count;
	std::vector<std::string> Order;
	void add(const std::string &line)
	{
		std::map<std::string, uint>::iterator it = Count.find(line);
		if (it == Count.end())
		{
			Count[line] = 1;
			Order.push_back(line);
		}
		else
			++it->second;
	}
	void print() const
	{
		for (size_t i = 0; i < Order.size(); ++i)
			std::cout << "L " << Order[i] << " n=" << Count.find(Order[i])->second << "\n";
	}
};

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

// A chunk of an object before the parse: its bytes, or for a container the ids of its children.
std::string chunkText(uint16 id, IStorageObject *chunk, size_t headBytes)
{
	if (chunk->isContainer())
	{
		CStorageContainer *c = static_cast<CStorageContainer *>(chunk);
		std::string s = NLMISC::toString("id=%x container=", (uint32)id);
		size_t n = 0;
		for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it, ++n)
		{
			if (n) s += ",";
			if (n >= 16)
			{
				s += "..";
				break;
			}
			s += NLMISC::toString("%x", (uint32)it->first);
		}
		if (!n) s += "-";
		return s;
	}
	CStorageRaw *raw = dynamic_cast<CStorageRaw *>(chunk);
	if (!raw) return NLMISC::toString("id=%x typed", (uint32)id);
	return NLMISC::toString("id=%x size=%u crc=%08x head=", (uint32)id, (uint32)raw->Value.size(), crc32Of(raw->Value)) + hexHead(raw->Value, headBytes);
}

std::string chunkSig(const CStorageContainer *c)
{
	std::string s;
	for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it)
	{
		if (!s.empty()) s += ",";
		s += NLMISC::toString("%x", (uint32)it->first);
	}
	return s.empty() ? "-" : s;
}

const uint32 s_PartAPs = 0x58ce2893;
const uint32 s_PartAFlare = 0x4e913532;
const NLMISC::CClassId s_PacsBox(0x7f374277, 0x5d3971df);
const NLMISC::CClassId s_PacsCyl(0x62a56810, 0x4b3d601c);
const NLMISC::CClassId s_NelMtl(0x64c75fec, 0x222b9eb9);
const NLMISC::CClassId s_NelBitmap(0x5a8003f9, 0x043e0955);

const char *nelObjectKind(const NLMISC::CClassId &id)
{
	if (id == s_PacsBox) return "pacsbox";
	if (id == s_PacsCyl) return "pacscyl";
	if (id.a() == s_PartAPs) return "ps";
	if (id.a() == s_PartAFlare) return "flare";
	return nullptr;
}

struct SRawObject
{
	uint16 ClassIndex;
	CSceneClass *Object;
	// the chunks before the parse, as text
	std::vector<std::string> Chunks;
	std::string Sig;
	std::string ClassName;
	NLMISC::CClassId ClassId;
	uint32 SuperClassId;
	SRawObject()
	    : ClassIndex(0)
	    , Object(nullptr)
	    , SuperClassId(0)
	{
	}
};

} // namespace

int layoutCensus(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	SLines lines;
	std::vector<uint8> classDataBytes;
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b))
		{
			std::cout << "FAIL layout-census: no DllDirectory\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			dll.serial(ss);
			// the entries as stored, before the parse
			for (CStorageContainer::TStorageObjectConstIt it = dll.chunks().begin(); it != dll.chunks().end(); ++it)
			{
				if (it->second->isContainer())
				{
					CStorageContainer *e = static_cast<CStorageContainer *>(it->second);
					std::string line = NLMISC::toString("dllentry id=%x children=", (uint32)it->first) + chunkSig(e);
					for (CStorageContainer::TStorageObjectConstIt c = e->chunks().begin(); c != e->chunks().end(); ++c)
					{
						CStorageValue<ucstring> *s = dynamic_cast<CStorageValue<ucstring> *>(c->second);
						if (s) line += NLMISC::toString(" s%x=", (uint32)c->first) + tok(s->Value.toUtf8());
					}
					lines.add(line);
				}
				else
					lines.add("dllchunk " + chunkText(it->first, it->second, 16));
			}
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b))
		{
			std::cout << "FAIL layout-census: no ClassDirectory3\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			cd.serial(ss);
			for (CStorageContainer::TStorageObjectConstIt it = cd.chunks().begin(); it != cd.chunks().end(); ++it)
			{
				if (it->second->isContainer())
					lines.add(NLMISC::toString("classentry id=%x children=", (uint32)it->first) + chunkSig(static_cast<CStorageContainer *>(it->second)));
				else
					lines.add("classchunk " + chunkText(it->first, it->second, 16));
			}
			cd.parse(VersionUnknown);
		}
		if (!in.readStream("Scene", b))
		{
			std::cout << "FAIL layout-census: no Scene\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			scene.serial(ss);
		}
		lines.add(std::string("stream classdata=") + (in.readStream("ClassData", classDataBytes) ? "present" : "absent"));
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL layout-census: " << e.what() << "\n";
		return 1;
	}
	CSceneClassContainer *ssc = scene.container();

	// Before the parse: every object's chunks
	std::vector<SRawObject> objects;
	objects.reserve(ssc->chunks().size());
	std::map<CSceneClass *, uint32> indexOf;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		SRawObject o;
		o.ClassIndex = it->first;
		o.Object = static_cast<CSceneClass *>(it->second);
		o.ClassId = o.Object->classDesc()->classId();
		o.SuperClassId = o.Object->classDesc()->superClassId();
		if (it->first != 0x2032 && it->first != 0x2033)
		{
			const CClassEntry *e = cd.get(it->first);
			o.ClassName = e ? tok(e->displayName().toUtf8()) : "?";
		}
		else
			o.ClassName = "Derived";
		o.Sig = chunkSig(o.Object);
		for (CStorageContainer::TStorageObjectConstIt c = o.Object->chunks().begin(); c != o.Object->chunks().end(); ++c)
			o.Chunks.push_back(chunkText(c->first, c->second, 48));
		indexOf[o.Object] = (uint32)objects.size();
		objects.push_back(o);
	}

	try
	{
		scene.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL layout-census: parse: " << e.what() << "\n";
		return 1;
	}

	// Forward references: a reference to an object stored later in the file
	uint forward = 0, backward = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(objects[i].Object);
		if (!rm) continue;
		for (uint r = 0; r < rm->nbReferences(); ++r)
		{
			CSceneClass *t = rm->getReference(r);
			if (!t) continue;
			std::map<CSceneClass *, uint32>::const_iterator ti = indexOf.find(t);
			if (ti == indexOf.end()) continue;
			if (ti->second > i)
			{
				++forward;
				lines.add("forwardref from=" + objects[i].ClassName + " to=" + objects[ti->second].ClassName + NLMISC::toString(" slot=%u", r));
			}
			else
				++backward;
		}
	}
	std::cout << "L refs forward=" << forward << " backward=" << backward << " n=1\n";

	// The parent of a node, stored as an index: forward or backward
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(objects[i].Object);
		if (!node) continue;
		INode *parent = node->parent();
		std::map<CSceneClass *, uint32>::const_iterator pi = parent ? indexOf.find(parent) : indexOf.end();
		lines.add(std::string("nodeparent order=") + (pi == indexOf.end() ? "none" : (pi->second > i ? "forward" : "backward")) + " parent=" + (pi == indexOf.end() ? std::string("none") : objects[pi->second].ClassName));
	}

	// The layers: how many, and which the nodes use
	{
		std::set<CSceneClass *> layers;
		uint layerObjects = 0;
		for (size_t i = 0; i < objects.size(); ++i)
			if (objects[i].ClassName == "Base_Layer") ++layerObjects;
		for (size_t i = 0; i < objects.size(); ++i)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(objects[i].Object);
			if (!node || node->nbReferences() <= 6 || !node->getReference(6)) continue;
			layers.insert(node->getReference(6));
		}
		std::cout << "L layers objects=" << layerObjects << " usedbynodes=" << layers.size() << " n=1\n";
	}

	// The objects a node of a NeL scripted plugin is made of, each with its chunks, and their order in the file
	std::set<CSceneClass *> done;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(objects[i].Object);
		if (!node) continue;
		CSceneClass *object = node->nbReferences() > 1 ? node->getReference(1) : nullptr;
		const char *kind = object ? nelObjectKind(object->classDesc()->classId()) : nullptr;
		if (!kind) continue;
		// role -> object
		std::vector<std::pair<std::string, CSceneClass *>> parts;
		parts.push_back(std::make_pair(std::string("node"), (CSceneClass *)node));
		CReferenceMaker *tm = dynamic_cast<CReferenceMaker *>(node->getReference(0));
		if (tm)
		{
			parts.push_back(std::make_pair(std::string("tm"), (CSceneClass *)tm));
			static const char *names[] = { "pos", "rot", "scale" };
			for (uint r = 0; r < 3 && r < tm->nbReferences(); ++r)
				if (tm->getReference(r)) parts.push_back(std::make_pair(std::string(names[r]), (CSceneClass *)tm->getReference(r)));
		}
		parts.push_back(std::make_pair(std::string("object"), object));
		CReferenceMaker *orm = dynamic_cast<CReferenceMaker *>(object);
		if (orm)
		{
			for (uint r = 0; r < orm->nbReferences(); ++r)
			{
				CReferenceMaker *p = orm->getReference(r);
				if (!p) continue;
				if (p->classDesc()->superClassId() == 0x00000010)
				{
					parts.push_back(std::make_pair(std::string("delegate"), (CSceneClass *)p));
					for (uint k = 0; k < p->nbReferences(); ++k)
						if (p->getReference(k)) parts.push_back(std::make_pair(NLMISC::toString("delegatepb%u", k), (CSceneClass *)p->getReference(k)));
				}
				else
					parts.push_back(std::make_pair(NLMISC::toString("objectref%u", r), (CSceneClass *)p));
			}
		}
		// their order in the file
		std::multimap<uint32, std::string> order;
		for (size_t p = 0; p < parts.size(); ++p)
		{
			std::map<CSceneClass *, uint32>::const_iterator pi = indexOf.find(parts[p].second);
			if (pi != indexOf.end()) order.insert(std::make_pair(pi->second, parts[p].first));
		}
		std::string orderText;
		bool contiguous = true;
		uint32 last = 0;
		bool first = true;
		for (std::multimap<uint32, std::string>::const_iterator o = order.begin(); o != order.end(); ++o)
		{
			if (!orderText.empty()) orderText += "<";
			orderText += o->second;
			if (!first && o->first != last + 1) contiguous = false;
			last = o->first;
			first = false;
		}
		lines.add(std::string("nelorder kind=") + kind + " order=" + orderText + " contiguous=" + (contiguous ? "1" : "0"));
		for (size_t p = 0; p < parts.size(); ++p)
		{
			std::map<CSceneClass *, uint32>::const_iterator pi = indexOf.find(parts[p].second);
			if (pi == indexOf.end()) continue;
			const SRawObject &o = objects[pi->second];
			// a part shared by several nodes is counted once
			const bool shared = !done.insert(parts[p].second).second;
			const std::string who = std::string("kind=") + kind + " role=" + parts[p].first + " class=" + o.ClassName;
			lines.add("nelpart " + who + " sig=" + o.Sig + (shared ? " shared=1" : ""));
			if (shared) continue;
			for (size_t c = 0; c < o.Chunks.size(); ++c)
				lines.add("nelchunk " + who + " " + o.Chunks[c]);
		}
	}

	// The classes of a material and a texture: the chunks of each object
	for (size_t i = 0; i < objects.size(); ++i)
	{
		const SRawObject &o = objects[i];
		const bool wanted = o.ClassId == s_NelMtl || o.ClassId == s_NelBitmap || (o.SuperClassId == 0x00000c10 && o.ClassId == NLMISC::CClassId(0x240, 0))
		    || (o.SuperClassId == 0x00000c20 && o.ClassId == NLMISC::CClassId(0x100, 0)) || (o.SuperClassId == 0x00000c40 && o.ClassId == NLMISC::CClassId(0x100, 0))
		    || (o.SuperClassId == 0x00000c00 && o.ClassId == NLMISC::CClassId(0x200, 0)) || o.ClassName == "Base_Layer";
		if (!wanted) continue;
		lines.add("mtlpart class=" + o.ClassName + " sig=" + o.Sig);
		for (size_t c = 0; c < o.Chunks.size(); ++c)
		{
			// the parameter blocks and the references differ per object: their heads are enough
			lines.add("mtlchunk class=" + o.ClassName + " " + o.Chunks[c].substr(0, o.Chunks[c].find(" crc=") == std::string::npos ? std::string::npos : o.Chunks[c].find(" crc=")));
		}
	}
	lines.print();
	std::cout << "L done n=1\n";
	return 0;
}

/* end of file */
