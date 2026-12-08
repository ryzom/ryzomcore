/**
 * \file ut_mtled_doc_scene_survey.test.cpp
 * \brief A survey of the scenes of the graphics folder: the object classes of the nodes, the flags of
 * the nodes by kind, how the nodes store their references, what holds each material and how many
 * materials no node uses. Disabled by default; it prints tables for the design of the Scene panel and
 * of the material assignment.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * --gtest_also_run_disabled_tests --gtest_filter=*SceneSurvey*, with NEL_GRAPHICS_DIR and
 * MTLED_SCENE_SURVEY set to "count=<files>;seed=<seed>" (defaults 300, 1; count 0 is every file).
 *
 * The light survey (*LightGroupSurvey*) reads the files listed in MTLED_LIGHT_SURVEY_LIST (paths relative
 * to the graphics folder, one per line) and writes its tables to stdout, and to MTLED_LIGHT_SURVEY_OUT
 * when that is set: per light its type, whether it is a lightmap light, its light group, its animated
 * light and the sun flag, with the defaults the lightmap scene build reads them with.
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

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <set>
#include <string>
#include <vector>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "doc_test_util.h"

#ifdef NL_MTLED_WITH_MAX

#include "../../../pipeline_max/class_directory_3.h"
#include "../../../pipeline_max/scene.h"
#include "../../../pipeline_max/scene_class.h"
#include "../../../pipeline_max/scene_referrers.h"
#include "../../../pipeline_max/builtin/derived_object.h"
#include "../../../pipeline_max/builtin/multi_mtl.h"
#include "../../../pipeline_max/builtin/nel_mtl.h"
#include "../../../pipeline_max/builtin/node_impl.h"
#include "../../../pipeline_max/builtin/reference_maker.h"
#include "../../../pipeline_max_export_common/appdata_util.h"
#include "../../../pipeline_max_export_common/export_ids.h"
#include "../../../pipeline_max_export_common/max_load.h"
#include "../../../pipeline_max_export_shape/max_shape_build.h"
#include "../../../pipeline_max_export_shape/material_build.h"
#include "../../../pipeline_max/builtin/param_block_2.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MTLEDTEST;

namespace {

const TSClassId s_Material = 0xc00;

struct SSurveyOptions
{
	uint Count;
	uint32 Seed;
	/// Only the files of index Slice modulo Slices (a run too long for one process)
	uint Slice, Slices;
	SSurveyOptions()
	    : Count(300)
	    , Seed(1)
	    , Slice(0)
	    , Slices(1)
	{
	}
};

SSurveyOptions surveyOptions()
{
	SSurveyOptions o;
	const char *v = getenv("MTLED_SCENE_SURVEY");
	if (!v) return o;
	std::vector<std::string> parts;
	NLMISC::explode(std::string(v), std::string(";"), parts, true);
	for (size_t i = 0; i < parts.size(); ++i)
	{
		std::string::size_type eq = parts[i].find('=');
		if (eq == std::string::npos) continue;
		const std::string k = parts[i].substr(0, eq), val = parts[i].substr(eq + 1);
		if (k == "count") NLMISC::fromString(val, o.Count);
		else if (k == "seed") NLMISC::fromString(val, o.Seed);
		else if (k == "slice")
		{
			std::string::size_type sl = val.find('/');
			if (sl != std::string::npos)
			{
				NLMISC::fromString(val.substr(0, sl), o.Slice);
				NLMISC::fromString(val.substr(sl + 1), o.Slices);
			}
		}
	}
	if (o.Slices == 0) o.Slices = 1;
	return o;
}

std::string className(CClassDirectory3 *cd, const CSceneClass *sc)
{
	if (!sc) return "(none)";
	uint16 index;
	std::string name = ucstring(sc->classDesc()->displayName()).toUtf8();
	if (cd && cd->findIndex(sc->classDesc()->superClassId(), sc->classDesc()->classId(), index) && cd->get(index))
		name = cd->get(index)->displayName().toUtf8();
	return NLMISC::toString("0x%x ", sc->classDesc()->superClassId()) + sc->classDesc()->classId().toString() + " " + name;
}

/// "0", "1-4", "5-24", "25+" for small 5 and large 25
std::string countBucket(uint n, uint small, uint large)
{
	if (n == 0) return "0";
	if (n < small) return NLMISC::toString("1-%u", small - 1);
	if (n < large) return NLMISC::toString("%u-%u", small, large - 1);
	return NLMISC::toString("%u+", large);
}

/// Counts of things, with the files they appear in.
struct CTally
{
	std::map<std::string, uint> Count;
	std::map<std::string, std::set<std::string>> Files;
	void add(const std::string &key, const std::string &file, uint n = 1)
	{
		Count[key] += n;
		Files[key].insert(file);
	}
	void print(const char *title) const
	{
		std::cout << "SURVEY TABLE " << title << std::endl;
		std::vector<std::pair<uint, std::string>> rows;
		for (std::map<std::string, uint>::const_iterator it = Count.begin(); it != Count.end(); ++it)
			rows.push_back(std::make_pair(it->second, it->first));
		std::sort(rows.rbegin(), rows.rend());
		for (size_t i = 0; i < rows.size(); ++i)
		{
			const std::set<std::string> &files = Files.find(rows[i].second)->second;
			std::cout << "SURVEY ROW\t" << rows[i].first << "\t" << files.size() << "\t" << rows[i].second << "\te.g. " << *files.begin() << std::endl;
		}
	}
};

} // namespace

TEST(CUTMtledDocSceneSurvey, DISABLED_SceneSurvey)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty()) GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const SSurveyOptions opt = surveyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max") all.push_back(files[i].substr(graphics.size()));
		std::sort(all.begin(), all.end());
	}
	std::mt19937 pick(opt.Seed);
	std::shuffle(all.begin(), all.end(), pick);
	if (opt.Count && all.size() > opt.Count) all.resize(opt.Count);

	CTally objectClasses, flagBits, refForms, materialClasses, holders, unassigned, nested, perFile;
	std::vector<std::pair<uint, std::string>> nodeCounts;
	uint files = 0, failed = 0;
	for (size_t f = 0; f < all.size(); ++f)
	{
		if (f % opt.Slices != opt.Slice) continue;
		const std::string &rel = all[f];
		PMAXLOAD::SLoadedMax lm;
		if (!PMAXLOAD::loadMaxFile(graphics + rel, lm))
		{
			++failed;
			continue;
		}
		++files;
		CSceneClassContainer *container = lm.Scene->container();
		CReferrerIndex uses(container);
		uint nodes = 0;
		std::set<CSceneClass *> nodeMaterials;
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
			if (!node) continue;
			++nodes;
			// the object, through the modifier wrappers
			CSceneClass *object = dynamic_cast<CSceneClass *>(node->getReference(1));
			uint wrappers = 0;
			while (CDerivedObject *d = dynamic_cast<CDerivedObject *>(object))
			{
				++wrappers;
				object = d->baseObject();
			}
			const std::string kind = className(lm.Cd, object);
			objectClasses.add(kind, rel);
			uint32 flags = 0;
			if (node->objectCategory(flags))
			{
				for (uint b = 0; b < 32; ++b)
					if (flags & (1u << b)) flagBits.add(NLMISC::toString("bit %2u ", b) + kind, rel);
			}
			else
			{
				flagBits.add("no flags chunk " + kind, rel);
			}
			if (!node->children().empty()) flagBits.add("has children " + kind, rel);
			{
				const CStorageContainer::TStorageObjectContainer &orphans = node->orphanedChunks();
				for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
				{
					const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
					if (it->first != 0x0963 || !raw) continue;
					flagBits.add(NLMISC::toString("flags chunk of %u bytes ", (uint32)raw->Value.size()) + kind, rel);
					for (size_t w = 1; w * 4 + 4 <= raw->Value.size(); ++w)
					{
						uint32 word;
						memcpy(&word, &raw->Value[w * 4], 4);
						for (uint b = 0; b < 32; ++b)
							if (word & (1u << b)) flagBits.add(NLMISC::toString("word %u bit %2u ", (uint32)w, b) + kind, rel);
					}
					break;
				}
			}
			// the references of the node
			CSceneClass *mtl = dynamic_cast<CSceneClass *>(node->getReference(3));
			std::string form = !node->hasReferencesChunk() ? std::string("none") : (node->referencesAsMap() ? std::string("2035") : NLMISC::toString("2034 length %u", node->referencesArrayLength()));
			form += NLMISC::toString(" refs %u", node->nbReferences());
			form += mtl ? " material" : " no material";
			if (node->hasReferencesChunk() && node->referencesAsMap()) form += NLMISC::toString(" header %u", node->referencesMapHeader());
			refForms.add(form, rel);
			for (uint r = 0; r < node->nbReferences(); ++r)
				if (CSceneClass *t = dynamic_cast<CSceneClass *>(node->getReference(r)))
					refForms.add(NLMISC::toString("slot %u ", r) + className(lm.Cd, t).substr(0, 6), rel);
			if (mtl)
			{
				materialClasses.add("on a node: " + className(lm.Cd, mtl), rel);
				nodeMaterials.insert(mtl);
			}
		}
		nodeCounts.push_back(std::make_pair(nodes, rel));
		// the materials the nodes reach (through Multi/Sub-Objects, nested ones too)
		std::set<CSceneClass *> reached;
		std::vector<CSceneClass *> todo(nodeMaterials.begin(), nodeMaterials.end());
		while (!todo.empty())
		{
			CSceneClass *m = todo.back();
			todo.pop_back();
			if (!reached.insert(m).second) continue;
			if (CMultiMtl *mm = dynamic_cast<CMultiMtl *>(m))
			{
				for (uint s = 0; s < mm->numSubMaterials(); ++s)
				{
					CMtlBase *sub = mm->subMaterial(s);
					if (!sub) continue;
					if (dynamic_cast<CMultiMtl *>(sub)) nested.add("a Multi/Sub-Object inside a Multi/Sub-Object", rel);
					todo.push_back(sub);
				}
			}
		}
		// every material of the file and what holds it
		uint notOnNodes = 0, notOnNodesNel = 0;
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CSceneClass *sc = container->getByStorageIndex(i);
			if (!sc || sc->classDesc()->superClassId() != s_Material) continue;
			const std::vector<SReferrer> &refs = uses.referrers(sc);
			std::set<std::string> by;
			bool delegate = false;
			uint onNodes = 0, inMultis = 0;
			for (size_t r = 0; r < refs.size(); ++r)
			{
				const CSceneClass *owner = refs[r].Owner;
				if (dynamic_cast<const CNodeImpl *>(owner) && refs[r].Slot == 3)
				{
					++onNodes;
					by.insert("node");
				}
				else if (dynamic_cast<const CMultiMtl *>(owner) && refs[r].Slot >= 1)
				{
					++inMultis;
					by.insert("multi/sub");
				}
				else if (dynamic_cast<const CNelMaterial *>(owner) && refs[r].Slot == 0)
				{
					delegate = true;
					by.insert("delegate of a NeL material");
				}
				else if (owner->classDesc()->classId() == NLMISC::CClassId(0xc80, 0))
					by.insert("material editor slots");
				else if (owner->classDesc()->classId() == NLMISC::CClassId(0x3333, 0))
					by.insert("scene material library");
				else
				{
					std::string who = NLMISC::toString("slot %d of ", refs[r].Slot) + className(lm.Cd, owner);
					// a parameter block speaks for the objects that hold it
					const std::vector<SReferrer> &up = uses.referrers(owner);
					if (!up.empty() && dynamic_cast<const CMultiMtl *>(up[0].Owner) && refs[r].Slot < 0)
					{
						by.insert("the material list of a multi/sub");
						continue;
					}
					for (size_t u = 0; u < up.size() && u < 2; ++u)
						who += NLMISC::toString(" (slot %d of ", up[u].Slot) + className(lm.Cd, up[u].Owner) + ")";
					by.insert(who);
				}
			}
			std::string key;
			for (std::set<std::string>::const_iterator it = by.begin(); it != by.end(); ++it)
				key += (key.empty() ? "" : " + ") + *it;
			if (key.empty()) key = "nothing";
			const bool isNel = dynamic_cast<CNelMaterial *>(sc) != nullptr;
			holders.add(std::string(isNel ? "NeL: " : "other: ") + key, rel);
			if (onNodes > 1) holders.add("shared by several nodes", rel);
			if (inMultis > 1) holders.add("in several Multi/Sub-Object slots", rel);
			if (onNodes && inMultis) holders.add("on a node and in a Multi/Sub-Object", rel);
			if (!reached.count(sc) && !delegate)
			{
				++notOnNodes;
				if (isNel) ++notOnNodesNel;
				unassigned.add(std::string(isNel ? "NeL, held by: " : "other (") + (isNel ? key : className(lm.Cd, sc) + "), held by: " + key), rel);
			}
		}
		perFile.add("files with " + countBucket(notOnNodes, 5, 25) + " materials no node uses", rel);
		perFile.add("files with " + countBucket(notOnNodesNel, 5, 25) + " NeL materials no node uses", rel);
		// the scene material library: its count chunk against its references
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CReferenceMaker *lib = dynamic_cast<CReferenceMaker *>(container->getByStorageIndex(i));
			if (!lib || lib->classDesc()->classId() != NLMISC::CClassId(0x3333, 0)) continue;
			uint refs = 0;
			for (uint r = 0; r < lib->nbReferences(); ++r)
				if (lib->getReference(r)) ++refs;
			const CStorageContainer::TStorageObjectContainer &orphans = lib->orphanedChunks();
			std::string chunks;
			for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
			{
				const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
				uint32 v = 0;
				if (raw && raw->Value.size() == 4) memcpy(&v, &raw->Value[0], 4);
				chunks += NLMISC::toString(" 0x%04x", (uint32)it->first) + (raw && raw->Value.size() == 4 ? NLMISC::toString("=%u", v) : std::string());
				if (raw && raw->Value.size() == 4 && it->first == 0x4110) perFile.add(v == refs ? "library count chunk equals its references" : "library count chunk differs from its references", rel);
			}
			perFile.add("library chunks:" + chunks.substr(0, 40), rel);
		}
		delete lm.Scene;
		delete lm.Cd;
		delete lm.Dll;
		delete lm.Config;
	}
	std::cout << "SURVEY files=" << files << " failed=" << failed << std::endl;
	objectClasses.print("node object classes (count, files, superclass class id name)");
	flagBits.print("node flag bits by object class");
	refForms.print("node reference chunks");
	materialClasses.print("node material classes");
	holders.print("materials by holder");
	unassigned.print("materials no node uses (directly or through a Multi/Sub-Object), delegates aside");
	nested.print("nesting");
	perFile.print("per file");
	std::sort(nodeCounts.rbegin(), nodeCounts.rend());
	for (size_t i = 0; i < nodeCounts.size() && i < 12; ++i)
		std::cout << "SURVEY LARGEST\t" << nodeCounts[i].first << "\t" << nodeCounts[i].second << std::endl;
}

namespace {

const char *lightTypeName(uint32 classA)
{
	switch (classA)
	{
	case 0x1011: return "omni";
	case 0x1012: return "target spot";
	case 0x1014: return "free spot";
	case 0x1013: return "free directional";
	case 0x1015: return "target directional";
	default: return "other";
	}
}

bool isDirectional(uint32 classA)
{
	return classA == 0x1013 || classA == 0x1015;
}

void printTally(std::ostringstream &o, const CTally &t, const char *title)
{
	o << "\n"
	  << title << "\n"
	  << "lights\tfiles\twhat\texample file\n";
	std::vector<std::pair<uint, std::string>> rows;
	for (std::map<std::string, uint>::const_iterator it = t.Count.begin(); it != t.Count.end(); ++it)
		rows.push_back(std::make_pair(it->second, it->first));
	std::sort(rows.rbegin(), rows.rend());
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const std::set<std::string> &fs = t.Files.find(rows[i].second)->second;
		o << rows[i].first << "\t" << fs.size() << "\t" << rows[i].second << "\t" << *fs.begin() << "\n";
	}
}

bool readsAsNone(const std::string &anim)
{
	return anim == "Sun" || anim == "GlobalLight" || anim == "(Use NelLight Modifier)";
}

} // namespace

TEST(CUTMtledDocSceneSurvey, DISABLED_LightGroupSurvey)
{
	const std::string graphics = graphicsDir();
	const char *listPath = getenv("MTLED_LIGHT_SURVEY_LIST");
	if (graphics.empty() || !listPath) GTEST_SKIP() << "NEL_GRAPHICS_DIR or MTLED_LIGHT_SURVEY_LIST is not set";
	std::vector<std::string> list;
	{
		std::vector<std::string> lines;
		NLMISC::explode(fileText(listPath), std::string("\n"), lines, true);
		for (size_t i = 0; i < lines.size(); ++i)
		{
			const std::string l = NLMISC::trim(lines[i]);
			if (!l.empty()) list.push_back(l);
		}
	}
	ASSERT_FALSE(list.empty()) << listPath;
	MAXSHAPE::setDatabaseRoot(NLMISC::CPath::standardizePath(graphics, true));
	std::ostringstream failures;
	CTally byType, animated, dirGroup1Names, dirOtherGroups, perFile;
	uint files = 0, failed = 0, lights = 0, filesDirGroup1 = 0, filesDirOther = 0, buildings = 0, buildingsWithoutDir = 0, landscapeWithoutDir = 0;
	std::vector<std::string> buildingsWithoutDirList;
	for (size_t f = 0; f < list.size(); ++f)
	{
		const std::string &rel = list[f];
		PMAXLOAD::SLoadedMax lm;
		if (!PMAXLOAD::loadMaxFile(graphics + rel, lm))
		{
			++failed;
			failures << "load failed: " << rel << "\n";
			continue;
		}
		++files;
		std::vector<MAXSHAPE::SSceneLight> found;
		MAXSHAPE::listSceneLights(lm, found);
		bool dirGroup1 = false, dirOther = false, anyDirLm = false;
		uint lmLights = 0;
		for (size_t i = 0; i < found.size(); ++i)
		{
			CNodeImpl *n = dynamic_cast<CNodeImpl *>(found[i].Node);
			CSceneClass *obj = SCENELIB::baseObjectOf(*found[i].Node, nullptr, nullptr);
			const uint32 classA = obj ? obj->classDesc()->classId().a() : 0;
			const bool lightmap = APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT, 1) == 1;
			const sint32 group = APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_LM_LIGHT_GROUP, 0);
			const std::string anim = APPDATA::getScriptAppDataStr(n, NEL3D_APPDATA_LM_ANIMATED_LIGHT, "");
			const bool sun = APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT, 0) == 1;
			const bool realtime = APPDATA::getScriptAppDataInt(n, NEL3D_APPDATA_EXPORT_REALTIME_LIGHT, 1) == 1;
			++lights;
			std::string type = lightTypeName(classA);
			if (type == "other") type += NLMISC::toString(" 0x%08x", classA);
			byType.add(type + (lightmap ? " | lightmap" : " | not lightmap") + NLMISC::toString(" | group %d", group) + (sun ? " | sun" : "")
			        + (realtime ? " | realtime" : " | not realtime") + (lightmap && !found[i].Lightmap ? " | NOT DECODED" : ""),
			    rel);
			if (!lightmap) continue;
			++lmLights;
			animated.add(NLMISC::toString("group %d | animated light '", group) + anim + "'" + (readsAsNone(anim) ? " (read as none)" : "") + " | " + lightTypeName(classA), rel);
			if (!isDirectional(classA)) continue;
			anyDirLm = true;
			const std::string what = "'" + found[i].Name + "'" + (sun ? " sun" : "") + " animated '" + anim + "'";
			if (group == 1)
			{
				dirGroup1 = true;
				dirGroup1Names.add(what, rel);
			}
			else
			{
				dirOther = true;
				dirOtherGroups.add(NLMISC::toString("group %d ", group) + what, rel);
			}
		}
		if (dirGroup1) ++filesDirGroup1;
		if (dirOther) ++filesDirOther;
		const bool landscape = rel.compare(0, 10, "landscape/") == 0;
		perFile.add(std::string(landscape ? "landscape/" : "not landscape/")
		        + " | " + countBucket(lmLights, 5, 20) + " lightmap lights"
		        + (anyDirLm ? " | directional lightmap light" : " | no directional lightmap light"),
		    rel);
		if (!landscape)
		{
			++buildings;
			if (!anyDirLm)
			{
				++buildingsWithoutDir;
				buildingsWithoutDirList.push_back(rel);
			}
		}
		else if (!anyDirLm)
		{
			++landscapeWithoutDir;
		}
		delete lm.Scene;
		delete lm.Cd;
		delete lm.Dll;
		delete lm.Config;
	}
	MAXSHAPE::resetSceneCaches();
	std::ostringstream o;
	o << "Light survey of the lightmap sources listed in " << listPath << ": " << files << " files read, " << failed << " not, " << lights << " light nodes.\n"
	  << "The properties are read as the lightmap scene build reads them: lightmap light = export lightmap light, default on; group = the light "
	     "group, default 0; animated light = the name as stored (Sun, GlobalLight and (Use NelLight Modifier) read as none); sun = export as sun "
	     "light, default off; realtime = export realtime light, default on. Types by class: omni 0x1011, target spot 0x1012, free directional "
	     "0x1013, free spot 0x1014, target directional 0x1015. Every light node of a file is counted (hidden ones too), in node-tree pre-order.\n"
	  << "\nFiles with a directional lightmap light in group 1: " << filesDirGroup1 << "\n"
	  << "Files with a directional lightmap light in another group: " << filesDirOther << "\n"
	  << "Files outside landscape/ (building-like): " << buildings << ", of which without any directional lightmap light: " << buildingsWithoutDir << "\n"
	  << "Files under landscape/ without any directional lightmap light: " << landscapeWithoutDir << "\n";
	printTally(o, byType, "Per light type | lightmap | group | sun | realtime:");
	printTally(o, dirGroup1Names, "Directional lightmap lights in group 1 (name, sun flag, animated light):");
	printTally(o, dirOtherGroups, "Directional lightmap lights in another group:");
	printTally(o, animated, "Lightmap lights by group and animated light:");
	printTally(o, perFile, "Files by place, lightmap light count and directional lightmap lights (the count is files):");
	o << "\nBuilding-like files without a directional lightmap light:\n";
	for (size_t i = 0; i < buildingsWithoutDirList.size(); ++i)
		o << buildingsWithoutDirList[i] << "\n";
	o << failures.str();
	std::cout << o.str() << std::endl;
	if (const char *outPath = getenv("MTLED_LIGHT_SURVEY_OUT"))
	{
		NLMISC::COFile file;
		ASSERT_TRUE(file.open(outPath, false, true)) << outPath;
		const std::string text = o.str();
		file.serialBuffer((uint8 *)text.data(), (uint)text.size());
		file.close();
	}
}

namespace {

/// The values of a NeL Material the water build reads, with the value it took for a parameter not stored as
/// a constant before it read them through the extraction (the CWaterShape default, or 0 for a flag)
struct SWaterValue
{
	NLMTL::TParamId Id;
	float OldDefault;
};

std::vector<SWaterValue> waterValues()
{
	std::vector<SWaterValue> v;
	const SWaterValue fixed[] = { { NLMTL::P_bWater, 0.f }, { NLMTL::P_iShaderType, 0.f }, { NLMTL::P_fBumpUScale, 1.f }, { NLMTL::P_fBumpVScale, 1.f },
		{ NLMTL::P_fBumpUSpeed, 0.f }, { NLMTL::P_fBumpVSpeed, 0.f }, { NLMTL::P_fDisplaceMapUScale, 1.f }, { NLMTL::P_fDisplaceMapVScale, 1.f },
		{ NLMTL::P_fDisplaceMapUSpeed, 0.f }, { NLMTL::P_fDisplaceMapVSpeed, 0.f }, { NLMTL::P_fWaterHeightFactor, 1.f }, { NLMTL::P_iWaterPoolID, 0.f } };
	v.assign(fixed, fixed + sizeof(fixed) / sizeof(fixed[0]));
	for (uint s = 0; s < 7; ++s)
	{
		SWaterValue e = { NLMTL::enableSlotParam(s), 0.f };
		v.push_back(e);
	}
	return v;
}

float asNumber(const NLMTL::CParamValue &v)
{
	switch (v.type())
	{
	case NLMTL::CParamValue::TypeBool: return v.asBool() ? 1.f : 0.f;
	case NLMTL::CParamValue::TypeInt: return (float)v.asInt();
	default: return v.asFloat();
	}
}

} // namespace

TEST(CUTMtledDocSceneSurvey, DISABLED_WaterControllerSurvey)
{
	const std::string graphics = graphicsDir();
	if (graphics.empty()) GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const SSurveyOptions opt = surveyOptions();
	std::vector<std::string> all;
	{
		std::vector<std::string> files;
		NLMISC::CPath::getPathContent(graphics, true, false, true, files);
		for (size_t i = 0; i < files.size(); ++i)
			if (NLMISC::toLowerAscii(NLMISC::CFile::getExtension(files[i])) == "max") all.push_back(files[i].substr(graphics.size()));
		std::sort(all.begin(), all.end());
	}
	const std::vector<SWaterValue> values = waterValues();
	uint files = 0, failed = 0, nelMaterials = 0, waterMaterials = 0, driven = 0;
	for (size_t f = 0; f < all.size(); ++f)
	{
		if (f % opt.Slices != opt.Slice) continue;
		const std::string &rel = all[f];
		PMAXLOAD::SLoadedMax lm;
		if (!PMAXLOAD::loadMaxFile(graphics + rel, lm))
		{
			++failed;
			continue;
		}
		++files;
		CSceneClassContainer *container = lm.Scene->container();
		for (uint32 i = 0; i < container->storageObjectCount(); ++i)
		{
			CNelMaterial *nel = dynamic_cast<CNelMaterial *>(container->getByStorageIndex(i));
			if (!nel || !MATBUILD::nelMaterialHasParamTable(nel)) continue;
			++nelMaterials;
			NLMTL::CMaterialParams params;
			std::vector<std::string> messages;
			const bool extracted = MATBUILD::extractNelMaterial(nel, params, messages);
			bool constantWater = false;
			{
				CParamBlock2 *pb2 = nel->positionalBlock((uint)NLMTL::paramInfo(NLMTL::P_bWater).Block);
				const CParamBlock2::SParam *p = pb2 ? pb2->findParam(MATBUILD::nelParamIdFor(nel, NLMTL::P_bWater)) : nullptr;
				constantWater = p && p->HasConstant && p->I != 0;
			}
			const bool water = constantWater || (extracted && params.bWater);
			if (water) ++waterMaterials;
			for (size_t k = 0; k < values.size(); ++k)
			{
				const NLMTL::TParamId id = values[k].Id;
				// a value the water build reads only for a water material, the water flag and the shader of every one
				if (!water && id != NLMTL::P_bWater && id != NLMTL::P_iShaderType) continue;
				CParamBlock2 *pb2 = nel->positionalBlock((uint)NLMTL::paramInfo(id).Block);
				const CParamBlock2::SParam *p = pb2 ? pb2->findParam(MATBUILD::nelParamIdFor(nel, id)) : nullptr;
				if (p && p->HasConstant) continue;
				++driven;
				const CSceneClass *controller = p && p->RefBacked ? pb2->refValue(*p) : nullptr;
				std::cout << "WATERVALUE\t" << rel << "\t" << MATBUILD::materialName(nel) << "\t" << NLMTL::paramInfo(id).Name << "\t"
				          << (p ? (controller ? ucstring(controller->classDesc()->displayName()).toUtf8() : std::string("no controller")) : std::string("not stored")) << "\t"
				          << values[k].OldDefault << "\t" << (extracted ? asNumber(NLMTL::getParam(params, id)) : -1.f) << "\t" << (constantWater ? "water" : (water ? "water at tick 0" : "not water"))
				          << std::endl;
			}
		}
		PMAXLOAD::freeLoadedMax(lm);
	}
	std::cout << "WATERSURVEY files=" << files << " failed=" << failed << " nel-materials=" << nelMaterials << " water=" << waterMaterials << " driven=" << driven
	          << std::endl;
}

#endif // NL_MTLED_WITH_MAX
