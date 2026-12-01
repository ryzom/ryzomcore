/**
 * \file appdata_tests.cpp
 * \brief --appdata-structural-test: script application data added to, changed on and taken off the nodes of a real file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * On up to eight nodes without application data and eight with (of every kind the file has, in file
 * order): an entry is written where none was, an entry is added to the stored ones and a stored one is
 * given a longer value. The Scene stream written with these edits must parse again, give every value
 * back, and hold every other object byte for byte as it was; the same edits taken back in the same
 * session must write the original Scene stream; and the entries erased from the written stream must
 * leave a stream that parses and writes itself again. Lines start with "A ".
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

#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <nel/misc/common.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/node_impl.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<uint8> TBytes;

// A scene of the file's directories, read from the bytes of a Scene stream.
struct SScene
{
	CScene Scene;
	SScene(CSceneClassRegistry *reg, CDllDirectory *dll, CClassDirectory3 *cd)
	    : Scene(reg, dll, cd)
	{
	}
	void read(const TBytes &bytes, bool parse)
	{
		CStorageStream ss(bytes);
		Scene.serial(ss);
		if (parse) Scene.parse(VersionUnknown);
	}
	// the stream as the library writes it; the scene is not usable afterwards
	TBytes write()
	{
		Scene.clean();
		Scene.build(VersionUnknown);
		Scene.disown();
		CStorageStream out;
		Scene.serial(out);
		TBytes b;
		out.swapBuffer(b);
		return b;
	}
	std::vector<CSceneClass *> objects()
	{
		std::vector<CSceneClass *> o;
		CSceneClassContainer *ssc = Scene.container();
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
			o.push_back(static_cast<CSceneClass *>(it->second));
		return o;
	}
};

// The bytes of every object of a Scene stream, unparsed.
bool objectBytes(CSceneClassRegistry *reg, CDllDirectory *dll, CClassDirectory3 *cd, const TBytes &stream, std::vector<TBytes> &out)
{
	SScene s(reg, dll, cd);
	s.read(stream, false);
	std::vector<CSceneClass *> o = s.objects();
	out.resize(o.size());
	for (size_t i = 0; i < o.size(); ++i)
	{
		CStorageStream ss;
		o[i]->serial(ss);
		ss.swapBuffer(out[i]);
	}
	return true;
}

// The sub-ids the test writes: an entry of the node properties dialog that the node may lack, and spares.
const uint32 s_TestIds[] = { 1423062565, 1423062672, 1423062802, 1423062570 };

struct SEdit
{
	uint32 Object; // storage index of the node
	bool HadAppData;
	uint32 NewId; // the entry added
	bool HasChanged; // an existing entry was given a longer value
	uint32 ChangedId;
	std::string Before, After;
	SEdit()
	    : Object(0)
	    , HadAppData(false)
	    , NewId(0)
	    , HasChanged(false)
	    , ChangedId(0)
	{
	}
};

} // namespace

int appDataStructuralTest(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	CDllDirectory dll;
	CClassDirectory3 cd(&dll);
	TBytes original;
	try
	{
		TBytes b;
		if (!in.readStream("DllDirectory", b) || b.empty()) return 1;
		{
			CStorageStream ss(b);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		if (!in.readStream("ClassDirectory3", b) || b.empty()) return 1;
		{
			CStorageStream ss(b);
			cd.serial(ss);
			cd.parse(VersionUnknown);
		}
		if (!in.readStream("Scene", original)) return 1;
	}
	catch (const std::exception &e)
	{
		std::cout << "A result=fail what=directories:" << e.what() << "\nA done\n";
		return 1;
	}
	std::string fail;
	std::vector<SEdit> edits;
	uint fresh = 0, existing = 0;
	uint16 version = 0;
	try
	{
		// 1. the edits, written
		TBytes edited;
		{
			SScene s(reg, &dll, &cd);
			s.read(original, true);
			version = s.Scene.version();
			std::string why;
			if (!CSceneClass::layoutVersionKnown(version, why))
			{
				// the write is refused for the version: say so, and that nothing changed
				std::vector<CSceneClass *> o = s.objects();
				bool refused = true;
				for (size_t i = 0; i < o.size() && refused; ++i)
				{
					CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[i]);
					if (!node) continue;
					if (node->appData()->setScriptString(s_TestIds[0], "1")) refused = false;
					break;
				}
				const bool same = s.write() == original;
				std::cout << "A result=" << (refused && same ? "refused-version" : "fail") << NLMISC::toString(" version=0x%04x", (uint32)version) << "\nA done\n";
				return refused && same ? 0 : 1;
			}
			std::vector<CSceneClass *> o = s.objects();
			std::set<std::string> kindsFresh, kindsExisting;
			for (size_t i = 0; i < o.size(); ++i)
			{
				CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[i]);
				if (!node) continue;
				CSceneClass *object = node->nbReferences() > 1 ? node->getReference(1) : nullptr;
				const std::string kind = object ? object->classDesc()->classId().toString() : std::string("none");
				STORAGE::CAppData *had = node->existingAppData();
				SEdit e;
				e.Object = (uint32)i;
				e.HadAppData = had != nullptr;
				if (!had)
				{
					if (fresh >= 8 || !kindsFresh.insert(kind).second) continue;
					e.NewId = s_TestIds[0];
					if (!node->appData()->setScriptString(e.NewId, "1"))
					{
						fail = NLMISC::toString("new entry refused on object %u without application data", e.Object);
						break;
					}
					++fresh;
				}
				else
				{
					if (existing >= 8 || !kindsExisting.insert(kind).second) continue;
					for (size_t k = 0; k < sizeof(s_TestIds) / sizeof(s_TestIds[0]) && !e.NewId; ++k)
						if (!had->hasScriptEntry(s_TestIds[k])) e.NewId = s_TestIds[k];
					if (e.NewId && !had->setScriptString(e.NewId, "1"))
					{
						// an entry of this object in a form the write refuses is no fault of the test
						e.NewId = 0;
					}
					// the first stored script entry in the written form gets a longer value
					for (STORAGE::CAppData::TMap::const_iterator it = had->entries().begin(); it != had->entries().end(); ++it)
					{
						if (it->first.ClassId != STORAGE::CAppData::ScriptClassId || it->first.SuperClassId != STORAGE::CAppData::ScriptSuperClassId) continue;
						if (it->first.SubId == e.NewId) continue;
						std::string text, w;
						if (!had->getScriptString(it->first.SubId, text) || !had->scriptStringWritable(it->first.SubId, w)) continue;
						e.HasChanged = true;
						e.ChangedId = it->first.SubId;
						e.Before = text;
						e.After = text + "_longer_value_of_the_test";
						if (!had->setScriptString(e.ChangedId, e.After)) fail = NLMISC::toString("change refused on object %u entry %u", e.Object, e.ChangedId);
						break;
					}
					if (!e.NewId && !e.HasChanged) continue;
					++existing;
				}
				edits.push_back(e);
				if (!fail.empty()) break;
			}
			if (fail.empty()) edited = s.write();
		}
		// 2. the written stream parses, gives the values back, and holds every other object as it was
		if (fail.empty() && !edits.empty())
		{
			std::vector<TBytes> before, after;
			objectBytes(reg, &dll, &cd, original, before);
			objectBytes(reg, &dll, &cd, edited, after);
			std::set<uint32> touched;
			for (size_t i = 0; i < edits.size(); ++i) touched.insert(edits[i].Object);
			if (before.size() != after.size())
				fail = "the number of objects changed";
			for (size_t i = 0; i < before.size() && fail.empty(); ++i)
				if (!touched.count((uint32)i) && before[i] != after[i]) fail = NLMISC::toString("object %u changed without an edit", (uint32)i);
			TBytes erased;
			if (fail.empty())
			{
				SScene s(reg, &dll, &cd);
				s.read(edited, true);
				std::vector<CSceneClass *> o = s.objects();
				for (size_t i = 0; i < edits.size() && fail.empty(); ++i)
				{
					const SEdit &e = edits[i];
					CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[e.Object]);
					STORAGE::CAppData *ad = node ? node->existingAppData() : nullptr;
					std::string text, why;
					if (!ad)
						fail = NLMISC::toString("object %u lost its application data", e.Object);
					else if (e.NewId && (!ad->getScriptString(e.NewId, text) || text != "1"))
						fail = NLMISC::toString("object %u entry %u does not read back", e.Object, e.NewId);
					else if (e.HasChanged && (!ad->getScriptString(e.ChangedId, text) || text != e.After))
						fail = NLMISC::toString("object %u entry %u does not read back its longer value", e.Object, e.ChangedId);
					else if (e.NewId && !ad->eraseScriptString(e.NewId, why))
						fail = NLMISC::toString("object %u entry %u is not erased: ", e.Object, e.NewId) + why;
					else if (e.HasChanged && !ad->setScriptString(e.ChangedId, e.Before))
						fail = NLMISC::toString("object %u entry %u is not put back", e.Object, e.ChangedId);
				}
				if (fail.empty()) erased = s.write();
			}
			// 3. what is left after the erase parses and writes itself; a node that had application data is
			// its original again, one that had none keeps an empty chunk
			if (fail.empty())
			{
				std::vector<TBytes> left;
				objectBytes(reg, &dll, &cd, erased, left);
				for (size_t i = 0; i < edits.size() && fail.empty(); ++i)
					if (edits[i].HadAppData && left[edits[i].Object] != before[edits[i].Object])
						fail = NLMISC::toString("object %u is not its original after the edits were taken back", edits[i].Object);
				SScene s(reg, &dll, &cd);
				s.read(erased, true);
				if (fail.empty() && s.write() != erased) fail = "the stream left after the erase does not write itself";
			}
		}
		// 4. the same edits taken back in the session that made them: the original stream
		if (fail.empty() && !edits.empty())
		{
			SScene s(reg, &dll, &cd);
			s.read(original, true);
			std::vector<CSceneClass *> o = s.objects();
			for (size_t i = 0; i < edits.size() && fail.empty(); ++i)
			{
				const SEdit &e = edits[i];
				CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[e.Object]);
				std::string why;
				STORAGE::CAppData *ad = node->appData();
				if (e.NewId && !ad->setScriptString(e.NewId, "1")) fail = "the edit is refused the second time";
				if (e.HasChanged && !ad->setScriptString(e.ChangedId, e.After)) fail = "the change is refused the second time";
				if (e.HasChanged && !ad->setScriptString(e.ChangedId, e.Before)) fail = "the value is not put back";
				if (e.NewId && !ad->eraseScriptString(e.NewId, why)) fail = "the entry is not erased: " + why;
			}
			if (fail.empty() && s.write() != original) fail = "edits taken back in their session do not give the original stream";
		}
	}
	catch (const std::exception &e)
	{
		fail = std::string("exception: ") + e.what();
	}
	if (verbose)
		for (size_t i = 0; i < edits.size(); ++i)
			std::cout << "A edit object=" << edits[i].Object << " had=" << edits[i].HadAppData << " new=" << edits[i].NewId << " changed=" << (edits[i].HasChanged ? edits[i].ChangedId : 0) << "\n";
	std::string f = fail;
	for (std::string::size_type i = 0; i < f.size(); ++i)
		if (f[i] == ' ') f[i] = '_';
	std::cout << "A result=" << (fail.empty() ? "ok" : "fail") << NLMISC::toString(" version=0x%04x fresh=%u existing=%u", (uint32)version, fresh, existing) << (fail.empty() ? "" : " what=" + f) << "\nA done\n";
	return fail.empty() ? 0 : 1;
}

/* end of file */
