/**
 * \file nel_census.cpp
 * \brief --nel-census: the NeL-specific data of a .max file besides its materials, one line per fact.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * Every line starts with "N " and a tag, followed by key=value tokens (values never contain
 * spaces); a line that repeats in a file carries n=<count>. nel_census.py counts the lines and
 * their values over a corpus. The census is the evidence the scene property classes rest on:
 * which application data entries the nodes and objects of real scenes carry and with which
 * values, where the application data chunk sits among the chunks of an object, how the nodes
 * store their references and their transform controllers, which objects of the NeL scripted
 * plugins the scenes hold with which parameters, and which definitions of those plugins the
 * files were saved with.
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
#include <nel/misc/ucstring.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/animatable.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/root_node.h"
#include "../pipeline_max/builtin/scene_impl.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/param_block_2.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/scripted_plugin.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

// A token value without spaces, at most max characters.
std::string tok(const std::string &s, size_t max = 96)
{
	if (s.empty()) return "-";
	std::string r = s.size() > max ? s.substr(0, max) + ".." : s;
	for (std::string::size_type i = 0; i < r.size(); ++i)
		if (r[i] == ' ' || r[i] == '\t' || r[i] == '\n' || r[i] == '\r' || (uint8)r[i] < 0x20 || r[i] == '=') r[i] = '_';
	return r;
}

std::string hex(uint32 v)
{
	return NLMISC::toString("0x%x", v);
}

std::string classIdText(const NLMISC::CClassId &id)
{
	return NLMISC::toString("%08x-%08x", id.a(), id.b());
}

// The lines of a file, counted: a line that repeats is printed once with its count.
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
			std::cout << "N " << Order[i] << " n=" << Count.find(Order[i])->second << "\n";
	}
};

std::string displayNameOf(CClassDirectory3 &cd, const CSceneClass *sc)
{
	if (!sc) return "null";
	uint16 index;
	if (cd.findIndex(sc->classDesc()->superClassId(), sc->classDesc()->classId(), index) && cd.get(index))
		return tok(cd.get(index)->displayName().toUtf8());
	return tok(ucstring(sc->classDesc()->displayName()).toUtf8());
}

std::string classText(CClassDirectory3 &cd, const CSceneClass *sc)
{
	if (!sc) return "null";
	return displayNameOf(cd, sc) + ":" + classIdText(sc->classDesc()->classId()) + ":" + hex(sc->classDesc()->superClassId());
}

// What kind of thing owns an application data chunk.
std::string ownerKind(const CSceneClass *sc)
{
	if (dynamic_cast<const CRootNode *>(sc)) return "rootnode";
	if (dynamic_cast<const CNodeImpl *>(sc)) return "node";
	if (dynamic_cast<const CSceneImpl *>(sc)) return "scene";
	switch (sc->classDesc()->superClassId())
	{
	case 0x00000010: return "geomobject";
	case 0x00000020: return "camera";
	case 0x00000030: return "light";
	case 0x00000040: return "shape";
	case 0x00000050: return "helper";
	case 0x00000810: return "modifier";
	case 0x00000820: return "wsmodifier";
	case 0x00000c00: return "material";
	case 0x00000c10: return "texmap";
	case 0x00000082: return "pb2";
	case 0x00000008: return "pb";
	default: return "sclass" + hex(sc->classDesc()->superClassId());
	}
}

// The object a node shows, through the modifier wrappers.
CSceneClass *shownObject(CNodeImpl *node, std::vector<CSceneClass *> *modifiers)
{
	CSceneClass *object = node->nbReferences() > 1 ? node->getReference(1) : nullptr;
	std::set<CSceneClass *> seen;
	while (object && seen.insert(object).second)
	{
		CDerivedObject *d = dynamic_cast<CDerivedObject *>(object);
		if (!d) break;
		if (modifiers)
			for (uint i = 0; i < d->modifierCount(); ++i)
				if (d->modifier(i)) modifiers->push_back(d->modifier(i));
		object = d->baseObject();
	}
	return object;
}

std::string chunkSig(const CStorageContainer *c, size_t max = 24)
{
	std::string s;
	size_t n = 0;
	for (CStorageContainer::TStorageObjectConstIt it = c->chunks().begin(); it != c->chunks().end(); ++it, ++n)
	{
		if (n >= max)
		{
			s += ",..";
			break;
		}
		if (!s.empty()) s += ",";
		s += NLMISC::toString("%x", (uint32)it->first);
	}
	return s.empty() ? "-" : s;
}

std::string pb2ValueText(const CParamBlock2::SParam &p)
{
	if (p.IsTab) return NLMISC::toString("tab%u", p.TabCount);
	if (p.RefBacked && !p.HasConstant) return NLMISC::toString("ref%d", p.RefSlot);
	const uint16 base = p.baseType();
	if (CParamBlock2::typeIsFloat(p.Type)) return NLMISC::toString("%g", p.F[0]);
	if (CParamBlock2::typeIsColor(p.Type)) return NLMISC::toString("%g,%g,%g", p.F[0], p.F[1], p.F[2]);
	if (CParamBlock2::typeIsInt(p.Type) || CParamBlock2::typeIsBool(p.Type)) return NLMISC::toString("%d", p.I);
	if (base == CParamBlock2::TYPE_STRING || base == CParamBlock2::TYPE_FILENAME) return p.StringNull ? "(null)" : ("'" + tok(p.S) + "'");
	return NLMISC::toString("type%x", (uint32)p.Type);
}

// The parameters of a scripted plugin object by the definition the file stores, one token each.
std::string scriptedParams(CReferenceMaker *obj, const SScriptClassDef &def, bool &animated)
{
	std::string s;
	animated = false;
	for (size_t b = 0; b < def.Blocks.size(); ++b)
	{
		CParamBlock2 *pb2 = CScriptedPlugin::definedBlock(obj, def.Blocks[b]);
		if (!pb2)
		{
			s += " block" + NLMISC::toString("%u", (uint32)b) + "=missing";
			continue;
		}
		for (size_t i = 0; i < def.Blocks[b].Params.size(); ++i)
		{
			const CParamBlock2::SParam *p = pb2->findParam((uint16)i);
			s += " " + tok(def.Blocks[b].Params[i].Name) + "=";
			if (!p)
				s += "(norecord)";
			else
			{
				if (p->RefBacked && !p->IsTab && !CParamBlock2::SParam::typeIsRefKind(p->Type)) animated = true;
				s += pb2ValueText(*p);
			}
		}
	}
	return s;
}

std::string defSig(const SScriptClassDef &def)
{
	std::string s;
	for (size_t b = 0; b < def.Blocks.size(); ++b)
	{
		if (b) s += "|";
		s += tok(def.Blocks[b].Name) + NLMISC::toString("@ref%d,id%d:", def.Blocks[b].RefIndex, def.Blocks[b].BlockId);
		for (size_t i = 0; i < def.Blocks[b].Params.size(); ++i)
		{
			if (i) s += ",";
			s += tok(def.Blocks[b].Params[i].Name) + "/" + tok(NLMISC::toLowerAscii(def.Blocks[b].Params[i].Type));
		}
	}
	return s.empty() ? "-" : s;
}

// The references of an object as "slot:class" pairs.
std::string refSig(CClassDirectory3 &cd, CReferenceMaker *rm, uint max = 12)
{
	std::string s;
	for (uint i = 0; i < rm->nbReferences() && i < max; ++i)
	{
		CSceneClass *r = rm->getReference(i);
		if (!r) continue;
		if (!s.empty()) s += ",";
		s += NLMISC::toString("%u:", i) + displayNameOf(cd, r);
	}
	return s.empty() ? "-" : s;
}

const uint32 s_PartAPs = 0x58ce2893;
const uint32 s_PartAFlare = 0x4e913532;
const uint32 s_PartAWaveMaker = 0x77e24828;
const NLMISC::CClassId s_PacsBox(0x7f374277, 0x5d3971df);
const NLMISC::CClassId s_PacsCyl(0x62a56810, 0x4b3d601c);

const char *nelObjectKind(const NLMISC::CClassId &id)
{
	if (id == s_PacsBox) return "pacsbox";
	if (id == s_PacsCyl) return "pacscyl";
	if (id.a() == s_PartAPs) return "ps";
	if (id.a() == s_PartAFlare) return "flare";
	if (id.a() == s_PartAWaveMaker) return "wavemaker";
	return nullptr;
}

} // namespace

int nelCensus(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	CScene scene(reg, &dll, &cd);
	CConfig config;
	SLines lines;
	try
	{
		std::vector<uint8> b;
		if (!in.readStream("DllDirectory", b))
		{
			std::cout << "FAIL nel-census: no DllDirectory\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b))
		{
			std::cout << "FAIL nel-census: no ClassDirectory3\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			cd.serial(ss);
			cd.parse(VersionUnknown);
		}
		if (!in.readStream("Scene", b))
		{
			std::cout << "FAIL nel-census: no Scene\n";
			return 1;
		}
		{
			CStorageStream ss(b);
			scene.serial(ss);
		}
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL nel-census: " << e.what() << "\n";
		return 1;
	}
	CSceneClassContainer *ssc = scene.container();
	std::cout << "N version v=" << hex(scene.version()) << " objects=" << ssc->chunks().size() << " n=1\n";

	// Before the parse: the chunks of each object in the order of the file.
	{
		std::map<uint16, uint> instances;
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
		{
			++instances[it->first];
			CSceneClass *sc = static_cast<CSceneClass *>(it->second);
			const bool isNode = dynamic_cast<CNodeImpl *>(sc) != nullptr;
			const bool isRoot = dynamic_cast<CRootNode *>(sc) != nullptr;
			bool hasAd = false;
			uint index = 0;
			uint16 prev = 0, next = 0;
			bool found = false;
			for (CStorageContainer::TStorageObjectConstIt c = sc->chunks().begin(); c != sc->chunks().end(); ++c, ++index)
			{
				if (found)
				{
					next = c->first;
					break;
				}
				if (c->first == 0x2150)
				{
					hasAd = true;
					found = true;
					continue;
				}
				prev = c->first;
			}
			if (hasAd)
				lines.add("adpos owner=" + std::string(isRoot ? "rootnode" : isNode ? "node"
				                                                                    : ownerKind(sc))
				    + NLMISC::toString(" prev=%x next=%x", (uint32)prev, (uint32)next));
			if (isNode || isRoot)
				lines.add(std::string(isRoot ? "rootchunks" : "nodechunks") + " ad=" + (hasAd ? "1" : "0") + " sig=" + chunkSig(sc));
		}
		// the classes of the file and their instances
		for (std::map<uint16, uint>::const_iterator ci = instances.begin(); ci != instances.end(); ++ci)
		{
			const uint16 i = ci->first;
			if (i == 0x2032 || i == 0x2033)
			{
				lines.add(NLMISC::toString("class id=derived-%x inst=%u", (uint32)i, ci->second));
				continue;
			}
			const CClassEntry *e = cd.get(i);
			if (!e) continue;
			std::string dllName = "?";
			try
			{
				const CDllEntry *d = dll.get(e->dllIndex());
				if (d) dllName = tok(d->dllFilename().toUtf8());
			}
			catch (...)
			{
			}
			lines.add("class id=" + classIdText(e->classId()) + " s=" + hex(e->superClassId()) + " name=" + tok(e->displayName().toUtf8()) + " dll=" + dllName + NLMISC::toString(" dllindex=%d", e->dllIndex())
			    + NLMISC::toString(" inst=%u", ci->second));
		}
	}

	try
	{
		scene.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		std::cout << "FAIL nel-census: parse: " << e.what() << "\n";
		return 1;
	}

	// Config: the stored scripted plugin definitions
	std::vector<SScriptClassDef> defs;
	{
		std::vector<uint8> b;
		if (!in.readStream("Config", b))
			lines.add("config absent");
		else
		{
			try
			{
				CStorageStream ss(b);
				config.serial(ss);
				config.parse(VersionUnknown);
				std::string err;
				if (!config.scriptClasses(defs, err)) lines.add("config scriptclasses-error=" + tok(err));
			}
			catch (const std::exception &e)
			{
				lines.add("config error=" + tok(e.what()));
			}
		}
	}
	for (size_t i = 0; i < defs.size(); ++i)
		lines.add("def id=" + classIdText(defs[i].ClassId) + " s=" + hex(defs[i].SuperClassId) + " sig=" + tok(defSig(defs[i]), 4000));

	CSceneImpl *sceneObject = ssc->scene();
	uint nodeCount = 0;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = static_cast<CSceneClass *>(it->second);

		// who references the scene object, the last of the file
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(sc);
		if (rm && sc != sceneObject)
			for (uint r = 0; r < rm->nbReferences(); ++r)
				if (rm->getReference(r) == sceneObject) lines.add("sceneref by=" + classText(cd, sc) + NLMISC::toString(" slot=%u", r));

		// application data
		CAnimatable *anim = dynamic_cast<CAnimatable *>(sc);
		STORAGE::CAppData *ad = anim ? anim->existingAppData() : nullptr;
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(sc);
		const std::string owner = ownerKind(sc);
		if (ad)
		{
			uint scriptEntries = 0, otherEntries = 0;
			for (STORAGE::CAppData::TMap::const_iterator e = ad->entries().begin(); e != ad->entries().end(); ++e)
			{
				const bool script = e->first.ClassId == STORAGE::CAppData::ScriptClassId && e->first.SuperClassId == STORAGE::CAppData::ScriptSuperClassId;
				CStorageRaw *raw = e->second->value<CStorageRaw>();
				if (script)
				{
					++scriptEntries;
					std::string form = "ok";
					std::string value;
					if (!raw || raw->Value.empty())
						form = "empty";
					else if (raw->Value[raw->Value.size() - 1] != 0)
						form = "noterminator";
					else
					{
						value.assign(raw->Value.begin(), raw->Value.end() - 1);
						if (value.find('\0') != std::string::npos) form = "nulinside";
						for (size_t k = 0; k < value.size(); ++k)
							if ((uint8)value[k] >= 0x80)
							{
								form = form == "ok" ? "8bit" : form + "+8bit";
								break;
							}
					}
					lines.add("ad owner=" + owner + NLMISC::toString(" sub=%u", e->first.SubId) + " form=" + form + " val=" + tok(value));
				}
				else
				{
					++otherEntries;
					lines.add("adother owner=" + owner + " cls=" + classIdText(e->first.ClassId) + " s=" + hex(e->first.SuperClassId) + NLMISC::toString(" sub=%u size=%u", e->first.SubId, raw ? (uint32)raw->Value.size() : 0));
				}
			}
			lines.add("adowner owner=" + owner + (node ? std::string() : " class=" + classText(cd, sc)) + NLMISC::toString(" script=%u other=%u", scriptEntries, otherEntries));
		}

		if (!node) continue;
		++nodeCount;
		std::vector<CSceneClass *> modifiers;
		CSceneClass *object = shownObject(node, &modifiers);
		lines.add("node kind=" + classText(cd, object) + " ad=" + (ad ? "1" : "0") + " refs=" + (node->hasReferencesChunk() ? (node->referencesAsMap() ? "map" : "array") : "none"));
		lines.add("noderefs sig=" + refSig(cd, node));
		for (size_t m = 0; m < modifiers.size(); ++m)
			lines.add("modifier class=" + classText(cd, modifiers[m]));
		// the transform controller and its parts
		CReferenceMaker *tm = dynamic_cast<CReferenceMaker *>(node->nbReferences() > 0 ? node->getReference(0) : nullptr);
		std::string tmSig = tm ? displayNameOf(cd, tm) + "(" + refSig(cd, tm, 4) + ")" : "none";
		lines.add("tm sig=" + tmSig);

		const char *kind = object ? nelObjectKind(object->classDesc()->classId()) : nullptr;
		if (!kind) continue;
		CReferenceMaker *orm = dynamic_cast<CReferenceMaker *>(object);
		std::string line = std::string("nelobject kind=") + kind + " node=" + tok(node->userName().toUtf8()) + " class=" + classIdText(object->classDesc()->classId());
		uint32 scriptVersion = 0, blockCount = 0;
		if (CScriptedPlugin::scriptVersion(object, scriptVersion, blockCount))
			line += NLMISC::toString(" scriptversion=%u blocks=%u", scriptVersion, blockCount);
		else
			line += " scriptversion=none";
		line += " objrefs=" + (orm ? refSig(cd, orm) : std::string("none"));
		line += " objchunks=" + chunkSig(object);
		// the delegate: the first reference that is a geometry object, and its parameter block
		if (orm)
		{
			for (uint r = 0; r < orm->nbReferences(); ++r)
			{
				CReferenceMaker *d = dynamic_cast<CReferenceMaker *>(orm->getReference(r));
				if (!d || d->classDesc()->superClassId() != 0x00000010) continue;
				line += NLMISC::toString(" delegate=%u:", r) + classText(cd, d) + " delegaterefs=" + refSig(cd, d);
				for (uint k = 0; k < d->nbReferences(); ++k)
				{
					CParamBlock *pb = dynamic_cast<CParamBlock *>(d->getReference(k));
					if (!pb) continue;
					std::string values;
					for (size_t p = 0; p < pb->params().size() && p < 12; ++p)
					{
						const CParamBlock::SParam &sp = pb->params()[p];
						if (!values.empty()) values += ",";
						if (sp.Animated)
							values += "anim";
						else if (!sp.HasConstant)
							values += "?";
						else if (sp.Kind == CParamBlock::KindInt || sp.Kind == CParamBlock::KindBool)
							values += NLMISC::toString("%d", sp.I);
						else
							values += NLMISC::toString("%g", sp.F[0]);
					}
					line += " delegatepb=" + (values.empty() ? std::string("-") : values);
				}
				break;
			}
		}
		// the scripted parameters by the stored definition
		std::string err;
		SScriptClassDef def;
		if (config.findScriptClass(object->classDesc()->superClassId(), object->classDesc()->classId(), def, err))
		{
			bool animated = false;
			std::string why;
			line += std::string(" defcheck=") + (orm && CScriptedPlugin::checkBlocks(orm, def, why) ? "ok" : ("differs:" + tok(why)));
			line += orm ? scriptedParams(orm, def, animated) : std::string();
			line += animated ? " animated=1" : " animated=0";
		}
		else
			line += " def=" + (err.empty() ? std::string("none") : tok(err));
		// the application data of the object itself (the particle system script sets entry 1970 there)
		CAnimatable *oanim = dynamic_cast<CAnimatable *>(object);
		STORAGE::CAppData *oad = oanim ? oanim->existingAppData() : nullptr;
		std::string shape;
		line += " objad1970=" + ((oad && oad->getScriptString(1970, shape)) ? ("'" + tok(shape) + "'") : std::string("none"));
		line += " nodead1970=" + ((ad && ad->getScriptString(1970, shape)) ? ("'" + tok(shape) + "'") : std::string("none"));
		line += " tm=" + tmSig;
		lines.add(line);
	}
	std::cout << "N nodes count=" << nodeCount << " n=1\n";
	lines.print();
	std::cout << "N done n=1\n";
	return 0;
}

/* end of file */
