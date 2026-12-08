/**
 * \file convert_census.cpp
 * \brief --mtl-convert-census: what a NeL Material made over a Standard material has to be stored as, one line per fact.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * Every line starts with "V " and a tag, followed by key=value tokens; a line that repeats in a
 * file carries n=<count>. nel_census.py --mode convert counts the lines over a corpus. The census is
 * the evidence for the edit that puts a Standard material under a new NeL Material: the chunks of
 * every NeL Material with their content, its references, each of its parameter blocks with its
 * header and the header of every record, where the blocks, the material and the Standard material
 * under it are stored relative to each other, the definition of the script in the Config stream
 * and its class entry, and what refers to a Standard material that is under no NeL Material (the
 * nodes, the slots of a Multi/Sub-Object, the sample slots, the scene material library, anything
 * else).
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

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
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
#include "../pipeline_max/scene_referrers.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/multi_mtl.h"
#include "../pipeline_max/builtin/nel_mtl.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/std_mat_2.h"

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
			std::cout << "V " << Order[i] << " n=" << Count.find(Order[i])->second << "\n";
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

std::string hexOf(const uint8 *p, size_t n)
{
	std::string s;
	for (size_t i = 0; i < n; ++i)
		s += NLMISC::toString("%02x", (uint32)p[i]);
	return s.empty() ? "-" : s;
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

// A chunk before the parse, whole: the bytes of a leaf, the children of a container
std::string deepText(IStorageObject *chunk, size_t maxBytes)
{
	if (chunk->isContainer())
	{
		CStorageContainer *c = static_cast<CStorageContainer *>(chunk);
		std::string s = "{";
		for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it)
		{
			if (it != c->chunks().begin()) s += ",";
			s += NLMISC::toString("%x:", (uint32)it->first) + deepText(it->second, maxBytes);
		}
		return s + "}";
	}
	CStorageRaw *raw = dynamic_cast<CStorageRaw *>(chunk);
	if (!raw) return "typed";
	if (raw->Value.empty()) return "-";
	return hexOf(&raw->Value[0], raw->Value.size() < maxBytes ? raw->Value.size() : maxBytes) + (raw->Value.size() > maxBytes ? ".." : "");
}

// The chunk of an id of an object before the parse, whole; "none" without one
std::string chunkOf(const CStorageContainer *object, uint16 id, size_t maxBytes = 64)
{
	for (CStorageContainer::TStorageObjectConstIt it = object->chunks().begin(); it != object->chunks().end(); ++it)
		if (it->first == id) return deepText(it->second, maxBytes);
	return "none";
}

const NLMISC::CClassId s_NelMtl(0x64c75fec, 0x222b9eb9);
const uint32 s_MaterialSuperClass = 0x00000c00;

// An object before the parse: what the parse claims is no longer among its chunks afterwards
struct SRaw
{
	uint16 ClassIndex;
	std::string ClassName;
	std::string Sig;
	// the chunks the census prints of a material or a block, by id, as text
	std::map<uint16, std::string> Chunks;
	// a parameter block: the bytes of its header (0x0009)
	std::vector<uint8> Header;
	SRaw()
	    : ClassIndex(0)
	{
	}
};

// The places of a stored object where a four-byte value equals one of three values (the storage index of the scene
// object, and the two beside it, which no object stores as an index of the scene object: the noise of a value that
// happens to be equal), outside its reference chunks: "class chunk-path at" (the offset; "large" in a chunk of more
// than 64 bytes, where values of geometry and tables make the offset meaningless)
void valuesOfIndex(const std::string &className, const IStorageObject *so, const std::string &path, const uint32 values[3], std::set<std::string> found[3])
{
	if (const CStorageContainer *c = dynamic_cast<const CStorageContainer *>(so))
	{
		for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it)
		{
			// (the references of an object, in either form, and the one byte a later version stores beside them)
			if (path.empty() && (it->first == 0x2034 || it->first == 0x2035 || it->first == 0x204b)) continue;
			valuesOfIndex(className, it->second, path + NLMISC::toString(path.empty() ? "%x" : "/%x", (uint32)it->first), values, found);
		}
		return;
	}
	const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(so);
	if (!raw || raw->Value.size() < 4) return;
	for (size_t at = 0; at + 4 <= raw->Value.size(); ++at)
	{
		const uint32 v = (uint32)raw->Value[at] | ((uint32)raw->Value[at + 1] << 8) | ((uint32)raw->Value[at + 2] << 16) | ((uint32)raw->Value[at + 3] << 24);
		for (uint k = 0; k < 3; ++k)
			if (v == values[k])
				found[k].insert("class=" + className + " chunk=" + path + (raw->Value.size() > 64 ? std::string(" at=large") : NLMISC::toString(" at=%u", (uint32)at)));
	}
}

} // namespace

int convertCensus(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	CConfig config;
	SLines lines;
	uint classEntries = 0;
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b))
		{
			std::cout << "FAIL mtl-convert-census: no DllDirectory\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b))
		{
			std::cout << "FAIL mtl-convert-census: no ClassDirectory3\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			cd.serial(ss);
			for (CStorageContainer::TStorageObjectConstIt it = cd.chunks().begin(); it != cd.chunks().end(); ++it)
				if (it->first == 0x2040) ++classEntries;
			cd.parse(VersionUnknown);
		}
		// The definitions of the scripted plugins: where they are kept, and the bytes of the NeL Material's
		if (!in.readStream("Config", b))
		{
			lines.add("config stream=absent");
		}
		else
		{
			CStorageStream ss(b);
			config.serial(ss);
			bool found = false;
			for (CStorageContainer::TStorageObjectConstIt it = config.chunks().begin(); it != config.chunks().end(); ++it)
			{
				if (it->first != 0x2180) continue;
				found = true;
				CConfigScript *script = dynamic_cast<CConfigScript *>(it->second);
				if (!script)
				{
					CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
					lines.add(NLMISC::toString("config definitions=leaf size=%u", raw ? (uint32)raw->Value.size() : 0xffffffffu));
					continue;
				}
				uint count = 0, at = 0;
				bool nel = false;
				for (CStorageContainer::TStorageObjectConstIt et = script->chunks().begin(); et != script->chunks().end(); ++et, ++at)
				{
					if (et->first != 0x0040)
					{
						lines.add(NLMISC::toString("config otherchunk id=%x", (uint32)et->first));
						continue;
					}
					++count;
					CConfigScriptEntry *entry = dynamic_cast<CConfigScriptEntry *>(et->second);
					const CConfigScriptHeader *header = nullptr;
					for (CStorageContainer::TStorageObjectConstIt ht = entry->chunks().begin(); entry && ht != entry->chunks().end(); ++ht)
						if (ht->first == 0x0050) header = dynamic_cast<const CConfigScriptHeader *>(ht->second);
					if (!header || header->ClassID != s_NelMtl || header->SuperClassID != s_MaterialSuperClass) continue;
					nel = true;
					// the entry as the file stores it
					CStorageStream out;
					entry->serial(out);
					std::vector<uint8> bytes;
					out.swapBuffer(bytes);
					lines.add(NLMISC::toString("neldef size=%u crc=%08x place=%u", (uint32)bytes.size(), crc32Of(bytes), at));
				}
				lines.add(NLMISC::toString("config definitions=container count=%u nel=%u", count, nel ? 1u : 0u));
			}
			if (!found) lines.add("config definitions=none");
		}
		if (!in.readStream("Scene", b))
		{
			std::cout << "FAIL mtl-convert-census: no Scene\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			scene.serial(ss);
		}
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL mtl-convert-census: " << e.what() << "\n";
		return 1;
	}
	CSceneClassContainer *ssc = scene.container();

	// Before the parse: the chunks of the materials and of the parameter blocks
	std::vector<CSceneClass *> objects;
	std::map<CSceneClass *, SRaw> raws;
	objects.reserve(ssc->chunks().size());
	uint16 lastClassIndex = 0;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *object = static_cast<CSceneClass *>(it->second);
		objects.push_back(object);
		lastClassIndex = it->first;
		SRaw &r = raws[object];
		r.ClassIndex = it->first;
		if (it->first != 0x2032 && it->first != 0x2033)
		{
			const CClassEntry *e = cd.get(it->first);
			r.ClassName = e ? tok(e->displayName().toUtf8()) : "?";
		}
		else
			r.ClassName = "Derived";
		const uint32 super = object->classDesc()->superClassId();
		const bool block = super == 0x00000082;
		if (super != s_MaterialSuperClass && !block && object->classDesc()->classId() != NLMISC::CClassId(0x0c80, 0)
		    && object->classDesc()->classId() != NLMISC::CClassId(0x3333, 0))
			continue;
		r.Sig = chunkSig(object);
		for (CStorageContainer::TStorageObjectConstIt c = object->chunks().begin(); c != object->chunks().end(); ++c)
		{
			if (block && c->first == 0x000e) continue;
			if (c->first == 0x0009)
			{
				CStorageRaw *raw = dynamic_cast<CStorageRaw *>(c->second);
				if (raw) r.Header = raw->Value;
				continue;
			}
			r.Chunks[c->first] = deepText(c->second, 64);
		}
	}
	// Objects added to a file move the storage index of the scene object, the last one, which a reference names by its
	// place: a stored value elsewhere that is that index would keep the old one. Every chunk outside the references, as
	// stored, against the index and the two values beside it (lines "sceneindex value=index|below|above ...", one per file
	// and place)
	{
		const uint32 sceneIndex = objects.empty() ? 0 : (uint32)objects.size() - 1;
		const uint32 values[3] = { sceneIndex, sceneIndex - 1, sceneIndex + 1 };
		const char *names[3] = { "index", "below", "above" };
		std::set<std::string> found[3];
		for (size_t i = 0; i < objects.size(); ++i)
			valuesOfIndex(raws[objects[i]].ClassName, objects[i], std::string(), values, found);
		for (uint k = 0; k < 3; ++k)
			for (std::set<std::string>::const_iterator it = found[k].begin(); it != found[k].end(); ++it)
				lines.add(std::string("sceneindex value=") + names[k] + " " + *it);
	}
	// the class entry of the NeL Material, and whether the class of the scene object is the last entry
	{
		uint16 index = 0;
		const bool has = cd.findIndex(s_MaterialSuperClass, s_NelMtl, index);
		const CClassEntry *e = has ? cd.get(index) : nullptr;
		lines.add(NLMISC::toString("classentry nel=%u dll=%d sceneclasslast=%u", has ? 1u : 0u, e ? e->dllIndex() : 0, (uint32)lastClassIndex + 1 == classEntries ? 1u : 0u)
		    + (has ? NLMISC::toString(" name=") + tok(e->displayName().toUtf8()) : std::string()));
	}

	try
	{
		scene.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL mtl-convert-census: parse: " << e.what() << "\n";
		return 1;
	}
	std::map<const CSceneClass *, uint32> indexOf;
	for (size_t i = 0; i < objects.size(); ++i)
		indexOf[objects[i]] = (uint32)i;
	CReferrerIndex uses(ssc);

	// how an object is used, as "class:kind" of each use, sorted, each once with its count
	struct SUses
	{
		static std::string of(const CReferrerIndex &uses, const std::map<CSceneClass *, SRaw> &raws, const CSceneClass *target, const CSceneClass *but)
		{
			std::map<std::string, uint> kinds;
			const std::vector<SReferrer> &refs = uses.referrers(target);
			for (size_t r = 0; r < refs.size(); ++r)
			{
				if (refs[r].Owner == but) continue;
				std::map<CSceneClass *, SRaw>::const_iterator raw = raws.find(const_cast<CSceneClass *>(refs[r].Owner));
				std::string name = raw != raws.end() ? raw->second.ClassName : std::string("?");
				// a parameter block speaks for the class of the object that holds it
				if (dynamic_cast<const CParamBlock2 *>(refs[r].Owner))
				{
					const std::vector<SReferrer> &up = uses.referrers(refs[r].Owner);
					std::map<CSceneClass *, SRaw>::const_iterator upRaw = up.empty() ? raws.end() : raws.find(const_cast<CSceneClass *>(up[0].Owner));
					name = "block_of_" + (upRaw != raws.end() ? upRaw->second.ClassName : std::string("?"));
				}
				std::string kind;
				if (refs[r].Slot >= 0)
					kind = dynamic_cast<const CNodeImpl *>(refs[r].Owner) ? NLMISC::toString("ref%d", refs[r].Slot) : std::string("ref");
				else if (refs[r].Slot > -0x40000000)
					kind = "tab";
				else
					kind = "inline";
				++kinds[name + ":" + kind];
			}
			std::string s;
			for (std::map<std::string, uint>::const_iterator k = kinds.begin(); k != kinds.end(); ++k)
				s += (s.empty() ? "" : "+") + k->first + (k->second > 1 ? "*" : "");
			return s.empty() ? "nothing" : s;
		}
	};

	std::set<const CSceneClass *> delegates;
	uint nelMaterials = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		CNelMaterial *nel = dynamic_cast<CNelMaterial *>(objects[i]);
		if (!nel) continue;
		++nelMaterials;
		const SRaw &raw = raws[objects[i]];
		CSceneClass *delegate = nel->delegate();
		if (delegate) delegates.insert(delegate);
		lines.add("nelmtl sig=" + raw.Sig + NLMISC::toString(" refs=%u version=%u blocks=%u", nel->nbReferences(), nel->scriptVersion(), nel->blockCount()));
		static const uint16 ids[] = { 0x2045, 0x2047, 0x21b0, 0x204b, 0x4003, 0x4020, 0x4030 };
		for (size_t c = 0; c < sizeof(ids) / sizeof(ids[0]); ++c)
		{
			std::map<uint16, std::string>::const_iterator ch = raw.Chunks.find(ids[c]);
			if (ch != raw.Chunks.end()) lines.add(NLMISC::toString("nelchunk id=%x refs=%u value=", (uint32)ids[c], nel->nbReferences()) + ch->second);
		}
		// the material under it
		{
			std::map<CSceneClass *, SRaw>::const_iterator d = delegate ? raws.find(delegate) : raws.end();
			CMtlBase *base = dynamic_cast<CMtlBase *>(delegate);
			lines.add(std::string("delegate class=") + (d != raws.end() ? d->second.ClassName : std::string("none")) + " sig=" + (d != raws.end() ? d->second.Sig : std::string("-"))
			    + " named=" + (base && !base->name().empty() ? "1" : "0") + " samename=" + (base && base->name() == nel->name() ? "1" : "0")
			    + " otheruses=" + (delegate ? SUses::of(uses, raws, delegate, nel) : std::string("-")));
			if (d != raws.end())
			{
				std::map<uint16, std::string>::const_iterator ch = d->second.Chunks.find(0x4000);
				if (ch != d->second.Chunks.end())
				{
					// without the name
					std::string value = ch->second;
					const std::string::size_type at = value.find("4001:");
					const std::string::size_type end = at == std::string::npos ? at : value.find(',', at);
					if (at != std::string::npos && end != std::string::npos) value.erase(at, end - at + 1);
					lines.add("delegatechunk id=4000 value=" + value);
				}
			}
		}
		// its blocks, and where they are stored
		bool before = true, contiguous = true;
		uint blocks = 0;
		for (uint r = 1; r < nel->nbReferences(); ++r)
		{
			CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(nel->getReference(r));
			if (!pb2)
			{
				lines.add(NLMISC::toString("nelref slot=%u holds=", r) + (nel->getReference(r) ? raws[nel->getReference(r)].ClassName : std::string("nothing")));
				continue;
			}
			++blocks;
			const SRaw &br = raws[pb2];
			const uint32 at = indexOf[pb2];
			if (at > i) before = false;
			if (at + (nel->nbReferences() - r) != i) contiguous = false;
			std::string header = "header=none";
			if (br.Header.size() == 16)
			{
				uint32 ownerClass, owner;
				uint16 blockId, mark, magic, count;
				memcpy(&ownerClass, &br.Header[0], 4);
				memcpy(&blockId, &br.Header[4], 2);
				memcpy(&mark, &br.Header[6], 2);
				memcpy(&magic, &br.Header[8], 2);
				memcpy(&count, &br.Header[10], 2);
				memcpy(&owner, &br.Header[12], 4);
				header = NLMISC::toString("blockid=%u ownerclass=%s mark=%04x magic=%04x count=%u owner=%s", (uint32)blockId, ownerClass == raw.ClassIndex ? "itsclass" : "other",
				    (uint32)mark, (uint32)magic, (uint32)count, owner == i ? "itsmaterial" : "other");
			}
			else if (!br.Header.empty())
				header = NLMISC::toString("header=size%u", (uint32)br.Header.size());
			lines.add(NLMISC::toString("block ref=%u ", r) + header + " sig=" + br.Sig + NLMISC::toString(" records=%u", (uint32)pb2->params().size()) + " users="
			    + SUses::of(uses, raws, pb2, nullptr));
			for (std::map<uint16, std::string>::const_iterator ch = br.Chunks.begin(); ch != br.Chunks.end(); ++ch)
				lines.add(NLMISC::toString("blockchunk block=%u id=%x value=", (uint32)pb2->blockId(), (uint32)ch->first) + ch->second);
			for (size_t p = 0; p < pb2->params().size(); ++p)
			{
				const CParamBlock2::SParam &param = pb2->params()[p];
				if (!param.Chunk || param.Chunk->Value.size() < 15) continue;
				const std::vector<uint8> &v = param.Chunk->Value;
				lines.add(NLMISC::toString("record block=%u id=%u type=%x head=", (uint32)pb2->blockId(), (uint32)param.Id, (uint32)param.Type) + hexOf(&v[4], 10)
				    + NLMISC::toString(" flag=%02x size=%u place=%u", (uint32)v[14], (uint32)v.size(), (uint32)p) + (param.RefBacked ? " ref=1" : ""));
			}
		}
		const uint32 delegateAt = delegate ? indexOf[delegate] : 0xffffffffu;
		lines.add(NLMISC::toString("nelorder blocks=%u blocksbefore=%u contiguous=%u delegate=%s", blocks, before ? 1u : 0u, contiguous ? 1u : 0u,
		    !delegate ? "none" : (delegateAt < i ? "before" : "after")));
	}

	// What uses a Standard material that is under no NeL Material, and the two lists of materials a file keeps
	uint standards = 0;
	for (size_t i = 0; i < objects.size(); ++i)
	{
		const SRaw &raw = raws[objects[i]];
		if (CReferrerIndex::isMaterialLibrary(objects[i]) || CReferrerIndex::isMaterialEditorSlots(objects[i]))
		{
			CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(objects[i]);
			std::map<std::string, uint> held;
			uint filled = 0;
			for (uint r = 0; rm && r < rm->nbReferences(); ++r)
			{
				CSceneClass *t = rm->getReference(r);
				if (!t) continue;
				++filled;
				++held[std::string(delegates.count(t) ? "under_nel:" : "") + raws[t].ClassName];
			}
			std::string holds;
			for (std::map<std::string, uint>::const_iterator h = held.begin(); h != held.end(); ++h)
				holds += (holds.empty() ? "" : "+") + h->first;
			std::map<uint16, std::string>::const_iterator count = raw.Chunks.find(0x4110);
			lines.add(std::string(CReferrerIndex::isMaterialLibrary(objects[i]) ? "library" : "sampleslots") + " sig=" + raw.Sig + " refsform="
			    + (rm && rm->referencesAsMap() ? "pairs" : "array") + NLMISC::toString(" refs=%s filled=%s", rm && rm->nbReferences() == filled ? "all" : "some", filled ? "some" : "none")
			    + " holds=" + (holds.empty() ? std::string("nothing") : holds) + " users=" + SUses::of(uses, raws, objects[i], nullptr));
			if (count != raw.Chunks.end())
			{
				// the count chunk against the references
				uint32 n = 0;
				for (uint k = 0; k < 4 && count->second.size() >= 8; ++k)
					n |= (uint32)strtoul(count->second.substr(k * 2, 2).c_str(), nullptr, 16) << (8 * k);
				lines.add(std::string(CReferrerIndex::isMaterialLibrary(objects[i]) ? "librarycount" : "sampleslotscount") + " equalsrefs=" + (rm && n == rm->nbReferences() ? "1" : "0"));
			}
			continue;
		}
		if (objects[i]->classDesc()->superClassId() != s_MaterialSuperClass || delegates.count(objects[i])) continue;
		if (dynamic_cast<CNelMaterial *>(objects[i]) || dynamic_cast<CMultiMtl *>(objects[i])) continue;
		const bool standard = dynamic_cast<CStdMat2 *>(objects[i]) != nullptr;
		if (standard) ++standards;
		// (a chunk 0x21b0 names the custom attribute container of a material: a material of a sample slot has one)
		// (the maps the conversion reads of a Standard material: its Diffuse, Specular and Opacity maps, each none, off or on)
		std::string maps;
		if (standard)
		{
			static const struct
			{
				const char *Name;
				uint Map;
			} slots[] = { { "diffuse", CStdMat2::MapDiffuse }, { "specular", CStdMat2::MapSpecular }, { "opacitymap", CStdMat2::MapOpacity } };
			for (uint s = 0; s < sizeof(slots) / sizeof(slots[0]); ++s)
			{
				bool enabled = false;
				CSceneClass *texmap = nullptr;
				const bool has = CStdMat2::mapOf(dynamic_cast<CStdMat2 *>(objects[i]), slots[s].Map, enabled, texmap) && texmap;
				maps += std::string(" ") + slots[s].Name + "=" + (!has ? "none" : (enabled ? "on" : "off"));
			}
			// (its opacity type and whether it is opaque: the blend functions the conversion gives follow the type)
			uint16 id = 0;
			const CParamBlock2 *block = CStdMat2::valueBlockOf(dynamic_cast<CStdMat2 *>(objects[i]), CStdMat2::OpacityType, id);
			const CParamBlock2::SParam *type = block ? block->findParam(id) : nullptr;
			maps += type && type->HasConstant && !type->IsTab ? NLMISC::toString(" opacitytype=%d", (sint32)type->I) : std::string(" opacitytype=none");
			block = CStdMat2::valueBlockOf(dynamic_cast<CStdMat2 *>(objects[i]), CStdMat2::Opacity, id);
			const CParamBlock2::SParam *opacity = block ? block->findParam(id) : nullptr;
			maps += opacity && opacity->HasConstant && !opacity->IsTab ? (opacity->F[0] >= 1.0f ? " opacity=full" : " opacity=below") : " opacity=driven";
		}
		lines.add(std::string("material class=") + raw.ClassName + " users=" + SUses::of(uses, raws, objects[i], nullptr)
		    + " customattributes=" + (raw.Chunks.count(0x21b0) ? "1" : "0") + maps);
	}
	// (objects added to a file move the storage index of the scene object, the last one: a parameter block whose header
	// names the scene object as its owner would keep the old index)
	{
		uint owned = 0, headers = 0;
		const uint32 sceneIndex = objects.empty() ? 0 : (uint32)objects.size() - 1;
		for (size_t i = 0; i < objects.size(); ++i)
		{
			const CParamBlock2 *pb2 = dynamic_cast<const CParamBlock2 *>(objects[i]);
			if (!pb2 || !pb2->hasHeader()) continue;
			++headers;
			if (pb2->ownerStorageIndex() == sceneIndex) ++owned;
		}
		lines.add(NLMISC::toString("sceneowner blocks=%s headers=%s", owned ? "some" : "none", headers ? "some" : "none"));
		for (uint k = 0; k < owned; ++k)
			lines.add("sceneownerblock");
	}
	lines.add(NLMISC::toString("file nelmaterials=%s standards=%s version=%04x", nelMaterials ? "some" : "none", standards ? "some" : "none", (uint32)scene.version()));
	lines.print();
	std::cout << "V done\n";
	return 0;
}

/* end of file */
