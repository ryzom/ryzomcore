/**
 * \file convert_test.cpp
 * \brief --mtl-convert-test: a NeL Material built as files store it, and made over Standard materials of a file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * Two proofs on one file, printed as lines that start with "C " (nel_census.py --mode converttest
 * counts them over a corpus):
 *
 * - The builders against the file. The definition of the NeL Material script the library writes is the
 *   one the file stores. Every NeL Material of the file built from its references, its name and its
 *   flags (CNelMaterial::buildContent) is its stored bytes, and every one of its blocks built from the
 *   definition (CParamBlock2::buildContent) is its stored bytes but for the values of its records. A
 *   material or a block in a form the builders do not make (a chunk of custom attributes, a value a
 *   controller drives) is counted apart.
 * - The edit on the file. Up to six Standard materials that take it (three a node holds, three only
 *   slots of Multi/Sub-Objects hold) are put under a new NeL Material (CNelMaterial::makeOver). The
 *   streams a save writes are read back object by object: every object of the file is its stored
 *   bytes but the holders of the materials, which hold the new materials; the new objects are the
 *   blocks and the materials, of the stored definition, over the Standard materials, with their ten
 *   values and their maps; the written Scene parses again and rebuilds to its bytes; the class
 *   directory and the Config have the class entry and the definition when the file had none. Taken off
 *   again in the reverse order, a save writes every stream of the file as it was.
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
#include "mtl_tests.h"

#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nel/misc/app_context.h>
#include <nel/misc/common.h>

#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_referrers.h"
#include "../pipeline_max/full_registry.h"
#include "../pipeline_max/max_document.h"
#include "../pipeline_max/builtin/multi_mtl.h"
#include "../pipeline_max/builtin/nel_mtl.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/std_mat_2.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<uint8> TBytes;

std::string tok(const std::string &s, size_t max = 110)
{
	if (s.empty()) return "-";
	std::string r = s.size() > max ? s.substr(0, max) + ".." : s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || r[i] == '\t' || r[i] == '\n' || r[i] == '\r' || (uint8)r[i] < 0x20 || r[i] == '=') r[i] = '_';
	return r;
}

// A reason without what differs from file to file: the names in quotes and the numbers
std::string reasonKind(const std::string &why)
{
	std::string r;
	bool quoted = false;
	for (size_t i = 0; i < why.size(); ++i)
	{
		if (why[i] == '\'')
		{
			quoted = !quoted;
			if (quoted) r += "'..'";
			continue;
		}
		if (quoted) continue;
		if (why[i] >= '0' && why[i] <= '9')
		{
			if (r.empty() || r[r.size() - 1] != '#') r += '#';
			continue;
		}
		r += why[i];
	}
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
			std::cout << "C " << Order[i] << " n=" << Count.find(Order[i])->second << "\n";
	}
};

uint32 get32(const TBytes &b, size_t at)
{
	return (uint32)b[at] | ((uint32)b[at + 1] << 8) | ((uint32)b[at + 2] << 16) | ((uint32)b[at + 3] << 24);
}

// The chunks of an object's content, one after the other: the id, where the content of the chunk starts and
// how long it is. False for bytes that do not read as chunks.
struct SChunk
{
	uint16 Id;
	size_t Content, Size;
};
bool chunksOf(const TBytes &b, std::vector<SChunk> &out)
{
	out.clear();
	size_t at = 0;
	while (at + 6 <= b.size())
	{
		SChunk c;
		c.Id = (uint16)(b[at] | (b[at + 1] << 8));
		const uint32 word = get32(b, at + 2);
		size_t header = 6, size = 0;
		if (word == 0)
		{
			if (at + 14 > b.size()) return false;
			size = get32(b, at + 6);
			header = 14;
		}
		else
			size = word & 0x7fffffffu;
		if (size < header || at + size > b.size()) return false;
		c.Content = at + header;
		c.Size = size - header;
		out.push_back(c);
		at += size;
	}
	return at == b.size();
}

// Whether a block as built is the block as stored, the values of its records aside: the same chunks, each
// with the same bytes, a record with the same fifteen bytes before its value and a value of the same size.
// The bit 0x20 of the flag byte of a record is no difference: the modelling program sets it on a record whose
// value was set in the session that saved the file, and its next load and save clears it.
bool sameBlockButValues(const TBytes &built, const TBytes &stored, std::string &what)
{
	std::vector<SChunk> a, b;
	if (!chunksOf(built, a) || !chunksOf(stored, b))
	{
		what = "the bytes do not read as chunks";
		return false;
	}
	if (a.size() != b.size())
	{
		what = NLMISC::toString("%u chunks built, %u stored", (uint32)a.size(), (uint32)b.size());
		return false;
	}
	for (size_t i = 0; i < a.size(); ++i)
	{
		if (a[i].Id != b[i].Id || a[i].Size != b[i].Size)
		{
			what = NLMISC::toString("chunk %u: 0x%04x of %u bytes built, 0x%04x of %u stored", (uint32)i, (uint32)a[i].Id, (uint32)a[i].Size, (uint32)b[i].Id, (uint32)b[i].Size);
			return false;
		}
		const bool record = a[i].Id == 0x000e && a[i].Size >= 15;
		const size_t compare = record ? 14 : a[i].Size;
		if ((compare && memcmp(&built[a[i].Content], &stored[b[i].Content], compare) != 0)
		    || (record && ((built[a[i].Content + 14] ^ stored[b[i].Content + 14]) & 0xdf) != 0))
		{
			what = NLMISC::toString("chunk %u (0x%04x) has other bytes", (uint32)i, (uint32)a[i].Id);
			return false;
		}
	}
	return true;
}

// The objects of a Scene stream as their stored bytes, with their class indices
bool rawObjectsOf(const TBytes &dllBytes, const TBytes &classBytes, const TBytes &sceneBytes, std::vector<TBytes> &bytes, std::vector<uint16> &classIndex, std::string &err)
{
	bytes.clear();
	classIndex.clear();
	try
	{
		CDllDirectory dll;
		CClassDirectory3 cd(&dll);
		{
			CStorageStream ss(dllBytes);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		{
			CStorageStream ss(classBytes);
			cd.serial(ss);
			cd.parse(VersionUnknown);
		}
		CScene scene(fullSceneClassRegistry(), &dll, &cd);
		{
			CStorageStream ss(sceneBytes);
			scene.serial(ss);
		}
		CSceneClassContainer *ssc = scene.container();
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
		{
			CStorageStream ss;
			it->second->serial(ss);
			TBytes b;
			ss.swapBuffer(b);
			bytes.push_back(b);
			classIndex.push_back(it->first);
		}
	}
	catch (const std::exception &e)
	{
		err = e.what();
		return false;
	}
	return true;
}

const TBytes *streamOf(const std::vector<CMaxDocument::TStream> &streams, const char *name)
{
	for (size_t i = 0; i < streams.size(); ++i)
		if (streams[i].first == name) return &streams[i].second;
	return nullptr;
}

// The flags of a material (chunk 0x4003, in its base container 0x4000 or bare on the object)
bool flagsOf(const CSceneClass *material, uint32 &flags)
{
	const CStorageContainer::TStorageObjectContainer &orphans = material->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		const CStorageRaw *raw = nullptr;
		if (it->first == 0x4003) raw = dynamic_cast<const CStorageRaw *>(it->second);
		else if (it->first == 0x4000)
		{
			const CStorageContainer *base = dynamic_cast<const CStorageContainer *>(it->second);
			raw = base ? dynamic_cast<const CStorageRaw *>(base->findStorageObject(0x4003)) : nullptr;
		}
		if (raw && raw->getU32(flags)) return true;
	}
	return false;
}

sint32 indexOf(CSceneClassContainer *container, const CSceneClass *object)
{
	uint32 index = 0;
	return object && container->findStorageIndex(object, index) ? (sint32)index : -1;
}

// The ten basic values of a NeL Material against the values of the Standard material under it; empty when
// they are the same (a value of the Standard material that is no constant is not compared)
std::string basicValuesDiffer(const CNelMaterial *nel, const SScriptClassDef &def, const CStdMat2 *standard)
{
	static const struct
	{
		const char *Name;
		CStdMat2::TValue Value;
	} values[] = {
		{ "bTwoSided", CStdMat2::TwoSided },
		{ "cAmbient", CStdMat2::Ambient },
		{ "cDiffuse", CStdMat2::Diffuse },
		{ "pOpacity", CStdMat2::Opacity },
		{ "cSpecular", CStdMat2::Specular },
		{ "pSpecularLevel", CStdMat2::SpecularLevel },
		{ "pGlossiness", CStdMat2::Glossiness },
		{ "cSelfIllumColor", CStdMat2::SelfIllumColor },
		{ "pSelfIllumAmount", CStdMat2::SelfIllumAmount },
		{ "bUseSelfIllumColor", CStdMat2::UseSelfIllumColor },
	};
	for (size_t v = 0; v < sizeof(values) / sizeof(values[0]); ++v)
	{
		CParamBlock2 *to = nullptr;
		uint16 toId = 0;
		std::string err;
		if (!nel->findParam(def, values[v].Name, to, toId, err)) return std::string(values[v].Name) + ": " + err;
		const CParamBlock2::SParam *have = to->findParam(toId);
		const CParamBlock2::SParam *want = CStdMat2::valueParamOf(standard, values[v].Value);
		if (!have || !have->HasConstant) return std::string(values[v].Name) + " is no constant";
		if (!want || !want->HasConstant || want->IsTab) continue;
		const size_t size = have->Chunk->Value.size() - have->PayloadOff;
		if (want->Chunk->Value.size() - want->PayloadOff != size || memcmp(&have->Chunk->Value[have->PayloadOff], &want->Chunk->Value[want->PayloadOff], size) != 0)
			return std::string(values[v].Name) + " is not the value of the Standard material";
	}
	return std::string();
}

// One use of a Standard material before it is converted: the holder and the reference it holds it at
struct SHolder
{
	uint32 Owner;
	uint Reference;
};

} // namespace

int convertTest(const std::string &maxFile, bool verbose)
{
	NLMISC::CApplicationContext appContext;
	SLines lines;
	std::string fail;
	const uint maxPerKind = 3;
	uint converted = 0, materials = 0, materialsApart = 0, blocks = 0, blocksApart = 0, candidates = 0;
	do
	{
		CMaxDocument doc;
		std::string err;
		if (!doc.load(maxFile, err, true))
		{
			fail = "load: " + err;
			break;
		}
		if (!doc.isWritable(err))
		{
			lines.add("file writable=0 why=" + tok(reasonKind(err)));
			break;
		}
		CScene *scene = doc.scene();
		CSceneClassContainer *container = scene->container();
		CClassDirectory3 *cd = doc.classDirectory();
		CConfig *config = doc.config();
		if (!config)
		{
			lines.add("file config=0 why=" + tok(reasonKind(doc.configError())));
			break;
		}
		const std::vector<CMaxDocument::TStream> stored = doc.streams();
		const TBytes *dllBytes = streamOf(stored, "DllDirectory"), *classBytes = streamOf(stored, "ClassDirectory3"), *sceneBytes = streamOf(stored, "Scene");
		if (!dllBytes || !classBytes || !sceneBytes)
		{
			fail = "a stream is missing";
			break;
		}
		std::vector<TBytes> raw;
		std::vector<uint16> rawClass;
		if (!rawObjectsOf(*dllBytes, *classBytes, *sceneBytes, raw, rawClass, err))
		{
			fail = "the objects of the Scene: " + err;
			break;
		}
		const uint32 count = container->storageObjectCount();
		if (raw.size() != count)
		{
			fail = "the Scene holds another number of objects than its parse";
			break;
		}

		// ---- the builders against the file
		SScriptValue definition14;
		CNelMaterial::definitionOfVersion14(definition14);
		TBytes written14;
		CConfig::buildScriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition14, written14);
		TBytes storedDefinition;
		const bool hasDefinition = config->scriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, storedDefinition);
		lines.add(std::string("definition ") + (!hasDefinition ? "none" : (storedDefinition == written14 ? "same" : "other")));
		if (hasDefinition && storedDefinition != written14)
		{
			fail = "the file stores another definition of the NeL Material script than the library writes";
			break;
		}
		SScriptClassDef def;
		if (hasDefinition && !CNelMaterial::definition(*config, def, err))
		{
			fail = "the definition does not decode: " + err;
			break;
		}
		for (uint32 i = 0; i < count && fail.empty(); ++i)
		{
			CNelMaterial *nel = dynamic_cast<CNelMaterial *>(container->getByStorageIndex(i));
			if (!nel) continue;
			// the material
			std::vector<sint32> references;
			for (uint r = 0; r < nel->nbReferences(); ++r)
				references.push_back(indexOf(container, nel->getReference(r)));
			uint32 flags = 0;
			TBytes built;
			const std::vector<uint8> *name = nel->nameBytes();
			if (!nel->hasScriptVersion() || nel->scriptVersion() != CNelMaterial::Version14 || nel->blockCount() != CNelMaterial::Version14Blocks || !flagsOf(nel, flags) || !name
			    || !CNelMaterial::buildContent(scene->version(), nel->chunksWere64Bit(), references, *name, flags, built, err))
			{
				++materialsApart;
				lines.add("material apart=version_or_form");
				continue;
			}
			if (built == raw[i])
				++materials;
			else
			{
				// a material with a chunk the builder does not make (custom attributes) is another form
				std::vector<SChunk> a, b;
				chunksOf(built, a);
				chunksOf(raw[i], b);
				if (b.size() > a.size())
				{
					++materialsApart;
					lines.add("material apart=more_chunks");
				}
				else
				{
					size_t at = 0;
					while (at < built.size() && at < raw[i].size() && built[at] == raw[i][at])
						++at;
					fail = NLMISC::toString("the NeL Material at %u is not built as it is stored: %u bytes built, %u stored, the first other byte at %u", i, (uint32)built.size(),
					    (uint32)raw[i].size(), (uint32)at);
					if (verbose)
					{
						std::string a, b;
						for (size_t k = at; k < at + 24 && k < built.size(); ++k)
							a += NLMISC::toString("%02x", (uint32)built[k]);
						for (size_t k = at; k < at + 24 && k < raw[i].size(); ++k)
							b += NLMISC::toString("%02x", (uint32)raw[i][k]);
						fail += " (built " + a + ", stored " + b + ")";
					}
					break;
				}
			}
			// its blocks
			for (uint r = 1; r < nel->nbReferences() && r <= def.Blocks.size() && fail.empty(); ++r)
			{
				CParamBlock2 *pb2 = dynamic_cast<CParamBlock2 *>(nel->getReference(r));
				const sint32 at = indexOf(container, pb2);
				if (!pb2 || at < 0) continue;
				const SScriptBlockDef &block = def.Blocks[r - 1];
				// its state (the chunk 0x000c) and its references are what the block stores
				uint32 state = 0;
				bool hasState = false;
				std::vector<SChunk> chunks;
				chunksOf(raw[at], chunks);
				for (size_t c = 0; c < chunks.size(); ++c)
				{
					if (chunks[c].Id != 0x000c || chunks[c].Size != 10) continue;
					state = get32(raw[at], chunks[c].Content + 4);
					hasState = true;
				}
				std::vector<sint32> blockReferences;
				for (size_t p = 0; p < pb2->params().size(); ++p)
					if (pb2->params()[p].RefBacked && CParamBlock2::SParam::typeIsRefKind(pb2->params()[p].baseType())) blockReferences.push_back(indexOf(container, pb2->refValue(pb2->params()[p])));
				TBytes content;
				std::string what;
				if (!hasState || !CParamBlock2::buildContent(block, scene->version(), pb2->chunksWere64Bit(), pb2->ownerClassIndex(), pb2->ownerStorageIndex(), state, blockReferences, content, what))
				{
					fail = NLMISC::toString("the block %u of the NeL Material at %u is not built: ", r - 1, i) + what;
					break;
				}
				if (sameBlockButValues(content, raw[at], what))
					++blocks;
				else
				{
					// a value a controller drives, references in the array form, a record with another flag than a
					// constant has: forms the builder does not make
					const char *apart = pb2->referencesAsMap() || !pb2->hasReferencesChunk() ? nullptr : "array";
					for (size_t p = 0; p < pb2->params().size() && !apart; ++p)
					{
						const CParamBlock2::SParam &param = pb2->params()[p];
						const bool reference = CParamBlock2::SParam::typeIsRefKind(param.baseType());
						const uint8 flag = param.Chunk && param.Chunk->Value.size() >= 15 ? param.Chunk->Value[14] : 0;
						if (!reference && !param.HasConstant) apart = "controller";
						else if ((flag & 0xdf) != (reference ? 0x40 : 0xc0)) apart = "flag";
					}
					if (!apart)
					{
						fail = NLMISC::toString("the block %u of the NeL Material at %u is not built as it is stored: ", r - 1, i) + what;
						break;
					}
					++blocksApart;
					lines.add(NLMISC::toString("block apart=%s id=%u", apart, r - 1));
				}
			}
		}
		if (!fail.empty()) break;

		// ---- the edit on the file
		std::string why;
		if (!CSceneClass::layoutVersionKnown(scene->version(), why))
		{
			lines.add("file version=refused");
			break;
		}
		// the Standard materials that take it, and why the others do not
		std::vector<CStdMat2 *> take;
		{
			uint withNodes = 0, slotsOnly = 0;
			for (uint32 i = 0; i < count; ++i)
			{
				CStdMat2 *standard = dynamic_cast<CStdMat2 *>(container->getByStorageIndex(i));
				if (!standard) continue;
				CNelMaterial::SOver plan;
				if (!CNelMaterial::canMakeOver(scene, cd, config, standard, plan, why))
				{
					lines.add("refused why=" + tok(reasonKind(why)));
					continue;
				}
				++candidates;
				lines.add(NLMISC::toString("candidate nodes=%s slots=%s library=%u sampleslots=%s", plan.Nodes ? "some" : "none", plan.Slots ? "some" : "none", plan.Library ? 1u : 0u,
				    plan.SampleSlots ? "some" : "none"));
				if (plan.Nodes && withNodes < maxPerKind)
				{
					++withNodes;
					take.push_back(standard);
				}
				else if (!plan.Nodes && slotsOnly < maxPerKind)
				{
					++slotsOnly;
					take.push_back(standard);
				}
			}
		}
		if (take.empty()) break;
		const uint16 classesBefore = cd->entryCount();
		const uint definitionsBefore = config->scriptClassCount();
		std::vector<CNelMaterial::SOver> made;
		std::vector<std::vector<SHolder>> holders;
		std::set<uint32> holderIndices;
		// the sample slots that show a material that is converted, each with the storage index of that material
		std::vector<std::pair<SHolder, uint32>> sampleSlots;
		for (size_t t = 0; t < take.size() && fail.empty(); ++t)
		{
			// what holds the material now
			std::vector<SHolder> held;
			{
				const CReferrerIndex uses(container);
				const std::vector<SReferrer> &refs = uses.referrers(take[t]);
				for (size_t r = 0; r < refs.size(); ++r)
				{
					SHolder h;
					h.Owner = uses.storageIndex(refs[r].Owner);
					h.Reference = refs[r].Slot < 0 ? 0 : (uint)refs[r].Slot;
					// a sample slot goes on showing the Standard material: its object does not change
					if (CReferrerIndex::isMaterialEditorSlots(refs[r].Owner))
					{
						sampleSlots.push_back(std::make_pair(h, uses.storageIndex(take[t])));
						continue;
					}
					holderIndices.insert(h.Owner);
					if (refs[r].Slot < 0) continue;
					held.push_back(h);
				}
			}
			// the check, asked again after the conversions before this one, says what the conversion then does, and
			// the record of the conversion finds its objects
			CNelMaterial::SOver planned, over, found;
			if (!CNelMaterial::canMakeOver(scene, cd, config, take[t], planned, why))
			{
				fail = "a material that takes the edit does not take it after the conversions before it: " + why;
				break;
			}
			if (!CNelMaterial::makeOver(scene, cd, config, take[t], over, why))
			{
				fail = "a material that takes the edit was not converted: " + why;
				break;
			}
			std::string what;
			if (!CNelMaterial::sameOver(planned, over, what) || planned.NotConstant.size() != over.NotConstant.size())
			{
				fail = "the check and the conversion differ in " + (what.empty() ? std::string("the values a controller drives") : what);
				break;
			}
			if (!CNelMaterial::findOver(scene, planned, found, why) || found.Material != over.Material || found.Standard != over.Standard)
			{
				fail = "the record of the conversion does not find its objects: " + why;
				break;
			}
			made.push_back(over);
			holders.push_back(held);
			++converted;
			lines.add(NLMISC::toString("made addsclass=%u addsdefinition=%u nodes=%u slots=%u library=%u sampleslots=%u notconstant=%u", over.AddsClassEntry ? 1u : 0u, over.AddsDefinition ? 1u : 0u,
			    over.Nodes, over.Slots, over.Library ? 1u : 0u, over.SampleSlots, (uint32)over.NotConstant.size()));
		}
		if (!fail.empty()) break;

		// what a save writes, read back
		std::vector<CMaxDocument::TStream> streams;
		if (!doc.buildStreams(streams, err))
		{
			fail = "the streams of a save: " + err;
			break;
		}
		const TBytes *newClass = streamOf(streams, "ClassDirectory3"), *newScene = streamOf(streams, "Scene"), *newConfig = streamOf(streams, "Config");
		for (size_t s = 0; s < streams.size() && fail.empty(); ++s)
		{
			const TBytes *before = streamOf(stored, streams[s].first.c_str());
			const bool changes = streams[s].first == "Scene" || (streams[s].first == "ClassDirectory3" && cd->entryCount() != classesBefore)
			    || (streams[s].first == "Config" && config->scriptClassCount() != definitionsBefore);
			if (!before || ((*before == streams[s].second) == changes)) fail = "the stream " + streams[s].first + (changes ? " is not written with the edit" : " is not the stored one");
		}
		if (!fail.empty()) break;
		std::vector<TBytes> after;
		std::vector<uint16> afterClass;
		if (!rawObjectsOf(*dllBytes, *newClass, *newScene, after, afterClass, err))
		{
			fail = "the objects of the written Scene: " + err;
			break;
		}
		if (after.size() != raw.size() + 10 * made.size())
		{
			fail = "the written Scene does not hold the objects of the file and ten per material";
			break;
		}
		for (size_t i = 0; i + 1 < raw.size() && fail.empty(); ++i)
			if ((after[i] != raw[i]) != (holderIndices.count((uint32)i) != 0)) fail = NLMISC::toString("object %u of the file %s", (uint32)i, after[i] != raw[i] ? "changed" : "holds a material and did not change");
		if (fail.empty() && after.back() != raw.back()) fail = "the scene object changed";
		if (!fail.empty()) break;
		// the written file parsed in a scene of its own
		{
			CDllDirectory dll2;
			CClassDirectory3 cd2(&dll2);
			CScene scene2(fullSceneClassRegistry(), &dll2, &cd2);
			CConfig config2;
			try
			{
				{
					CStorageStream ss(*dllBytes);
					dll2.serial(ss);
					dll2.parse(VersionUnknown);
				}
				{
					CStorageStream ss(*newClass);
					cd2.serial(ss);
					cd2.parse(VersionUnknown);
				}
				{
					CStorageStream ss(*newConfig);
					config2.serial(ss);
					config2.parse(VersionUnknown);
				}
				{
					CStorageStream ss(*newScene);
					scene2.serial(ss);
					scene2.parse(VersionUnknown);
				}
			}
			catch (const std::exception &e)
			{
				fail = std::string("the written file does not parse: ") + e.what();
				break;
			}
			CSceneClassContainer *c2 = scene2.container();
			SScriptClassDef def2;
			TBytes definition2;
			if (!config2.scriptClassBytes(CNelMaterial::SuperClassId, CNelMaterial::ClassId, definition2) || definition2 != written14 || !CNelMaterial::definition(config2, def2, err))
				fail = "the written Config does not hold the definition the library writes";
			uint16 classIndex = 0;
			if (fail.empty() && !cd2.findIndex(CNelMaterial::SuperClassId, CNelMaterial::ClassId, classIndex)) fail = "the written class directory has no entry of the NeL Material";
			for (size_t m = 0; m < made.size() && fail.empty(); ++m)
			{
				const uint32 at = made[m].FirstIndex + made[m].Objects - 1;
				const sint32 under = indexOf(container, made[m].Standard);
				CNelMaterial *nel = dynamic_cast<CNelMaterial *>(c2->getByStorageIndex(at));
				CStdMat2 *standard = under >= 0 ? dynamic_cast<CStdMat2 *>(c2->getByStorageIndex((uint32)under)) : nullptr;
				std::string what;
				if (!nel || !standard) fail = "the written material is no NeL Material over a Standard material";
				else if (afterClass[at] != classIndex) fail = "the written material is not of the class of the entry";
				else if (nel->delegate() != standard || nel->scriptVersion() != CNelMaterial::Version14 || nel->blockCount() != CNelMaterial::Version14Blocks) fail = "the written material is not of script version 14 over its Standard material";
				// (the seven blocks that have parameters are those a reader by position finds)
				else if (!nel->checkBlocks(def2, what) || !nel->checkPositionalBlocks(def2, 7, what)) fail = "the blocks of the written material: " + what;
				else if (nel->name() != standard->name()) fail = "the written material has another name than its Standard material";
				else if (!(what = basicValuesDiffer(nel, def2, standard)).empty()) fail = "the written material: " + what;
				if (!fail.empty()) break;
				// its first texture is the Diffuse map of the Standard material, the same object
				bool enabled = false;
				CSceneClass *diffuse = nullptr;
				CStdMat2::mapOf(standard, CStdMat2::MapDiffuse, enabled, diffuse);
				if (nel->texture(def2, 0, what) != diffuse) fail = "the first texture of the written material is not the Diffuse map of its Standard material";
				// every holder holds it
				for (size_t h = 0; h < holders[m].size() && fail.empty(); ++h)
				{
					CReferenceMaker *owner = dynamic_cast<CReferenceMaker *>(c2->getByStorageIndex(holders[m][h].Owner));
					if (!owner || holders[m][h].Reference >= owner->nbReferences() || owner->getReference(holders[m][h].Reference) != nel)
						fail = NLMISC::toString("the object %u that held the Standard material does not hold the NeL Material", holders[m][h].Owner);
				}
			}
			// a sample slot that showed a Standard material shows it still
			for (size_t s = 0; s < sampleSlots.size() && fail.empty(); ++s)
			{
				CReferenceMaker *slots = dynamic_cast<CReferenceMaker *>(c2->getByStorageIndex(sampleSlots[s].first.Owner));
				if (!slots || sampleSlots[s].first.Reference >= slots->nbReferences() || slots->getReference(sampleSlots[s].first.Reference) != c2->getByStorageIndex(sampleSlots[s].second))
					fail = "a sample slot that showed the Standard material does not show it any more";
			}
			if (!fail.empty()) break;
			// and it rebuilds to its bytes
			TBytes rebuilt;
			try
			{
				scene2.clean();
				scene2.build(VersionUnknown);
				scene2.disown();
				CStorageStream out;
				scene2.serial(out);
				out.swapBuffer(rebuilt);
			}
			catch (const std::exception &e)
			{
				fail = std::string("the written Scene does not rebuild: ") + e.what();
				break;
			}
			if (rebuilt != *newScene)
			{
				fail = "the written Scene, parsed again, does not rebuild to its bytes";
				break;
			}
		}

		// taken off in the reverse order, a save writes the file as it was
		for (size_t m = made.size(); m > 0 && fail.empty(); --m)
		{
			if (m >= 2 && CNelMaterial::takeOff(scene, cd, config, made[m - 2], why))
			{
				fail = "a material that is not the last one added was taken off";
				break;
			}
			if (!CNelMaterial::takeOff(scene, cd, config, made[m - 1], why)) fail = "a material was not taken off: " + why;
		}
		if (!fail.empty()) break;
		std::vector<CMaxDocument::TStream> back;
		if (!doc.buildStreams(back, err))
		{
			fail = "the streams of a save after the edit was taken off: " + err;
			break;
		}
		if (back != stored) fail = "with the edit taken off a save does not write the streams of the file";
	} while (false);

	lines.print();
	if (fail.empty())
		std::cout << "C result=ok candidates=" << candidates << " converted=" << converted << " materials=" << materials << " materialsapart=" << materialsApart << " blocks=" << blocks
		          << " blocksapart=" << blocksApart << "\n";
	else
		std::cout << "C result=fail what=" << tok(fail, 300) << "\n";
	std::cout << "C done\n";
	return fail.empty() ? 0 : 1;
}

int directoriesTest(const std::string &maxFile, bool verbose)
{
	NLMISC::CApplicationContext appContext;
	CMaxDocument doc;
	std::string err;
	if (!doc.load(maxFile, err, true))
	{
		std::cout << "W result=fail what=" << tok("load: " + err, 300) << "\nW done\n";
		return 1;
	}
	// (a Config the library does not read is no stream an edit writes: the class directory alone is compared then)
	if (!doc.config()) std::cout << "W config read=0 why=" << tok(reasonKind(doc.configError())) << "\n";
	const bool same = doc.directoriesWriteBack(err);
	std::string kind = "same";
	if (!same) kind = err.find("class directory") != std::string::npos ? "classdirectory" : "config";
	std::cout << "W writeback " << kind << "\n";
	if (!same) std::cout << "W why " << tok(err, 300) << "\n";
	if (verbose) std::cout << "W file " << tok(maxFile, 300) << "\n";
	std::cout << "W done\n";
	return 0;
}

/* end of file */
