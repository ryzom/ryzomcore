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
 *
 * --nel-object-test: the parameters and sizes of every PACS primitive and the file name, application
 * data entry and first user parameter of every particle system of the file are changed through the
 * library's classes, read back from the written Scene stream with every other object unchanged, and
 * put back to the original stream. Lines start with "O ".
 *
 * --nel-write-samples: copies of the file, each with one kind of these edits, saved through the document
 * class into --temp-dir: the files a probe opens in the modelling program. Lines start with "S ".
 *
 * --nel-clone-test: the first node of each kind of NeL scripted object is copied with everything only it
 * uses (CSceneClassContainer::appendObject: the copies are stored before the scene object); the copy has
 * the parent, layer and values of the original and an object of its own (the object of the original when
 * other nodes show it too: the copy is one more instance), every object of the file is
 * written as it was, and the written stream parses and writes itself. Lines start with "K ".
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
#include <nel/misc/path.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class_registry.h"
#include "../pipeline_max/builtin/storage/app_data.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/nel_objects.h"
#include "../pipeline_max/max_document.h"
#include "../pipeline_max/full_registry.h"
#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<uint8> TBytes;

// A scene of the file's directories, read from the bytes of a Scene stream.
struct SScene
{
	CScene Scene;
	SScene(const CSceneClassRegistry *reg, CDllDirectory *dll, CClassDirectory3 *cd)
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
	std::string After;
	// the entry as the file stores it and its place among the entries, which put it back
	std::vector<uint8> BeforeBytes;
	uint32 Position;
	// the entry was stored in another form than the written one (a NUL inside, no terminator)
	bool BufferForm;
	SEdit()
	    : Object(0)
	    , HadAppData(false)
	    , NewId(0)
	    , HasChanged(false)
	    , ChangedId(0)
	    , Position(0)
	    , BufferForm(false)
	{
	}
};

// Whether the bytes of a script entry are the form a write gives: characters without a NUL, then one NUL
bool isWrittenForm(const std::vector<uint8> &bytes)
{
	if (bytes.empty() || bytes[bytes.size() - 1] != 0) return false;
	for (size_t i = 0; i + 1 < bytes.size(); ++i)
		if (bytes[i] == 0) return false;
	return true;
}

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
						fail = NLMISC::toString("new entry refused on object %u with application data", e.Object);
						break;
					}
					// a stored script entry gets a longer value: one the reference dialog wrote from its buffer (a NUL inside,
					// no terminator) when the node has one, else the first
					uint32 chosen = 0;
					bool have = false, haveBuffer = false;
					for (STORAGE::CAppData::TMap::const_iterator it = had->entries().begin(); it != had->entries().end() && !haveBuffer; ++it)
					{
						if (it->first.ClassId != STORAGE::CAppData::ScriptClassId || it->first.SuperClassId != STORAGE::CAppData::ScriptSuperClassId) continue;
						if (it->first.SubId == e.NewId) continue;
						std::vector<uint8> bytes;
						if (!had->getScriptBytes(it->first.SubId, bytes)) continue;
						haveBuffer = !isWrittenForm(bytes);
						if (haveBuffer || !have) chosen = it->first.SubId;
						have = true;
					}
					if (have)
					{
						e.HasChanged = true;
						e.ChangedId = chosen;
						e.BufferForm = haveBuffer;
						had->getScriptBytes(chosen, e.BeforeBytes, &e.Position);
						// the text the readers see: the characters before the first NUL
						std::string text;
						for (size_t k = 0; k < e.BeforeBytes.size() && e.BeforeBytes[k] != 0; ++k) text += (char)e.BeforeBytes[k];
						e.After = text + "_longer_value_of_the_test";
						if (!had->setScriptString(e.ChangedId, e.After)) fail = NLMISC::toString("change refused on object %u entry %u", e.Object, e.ChangedId);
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
					else if (e.HasChanged && !ad->setScriptBytes(e.ChangedId, e.BeforeBytes, e.Position, why))
						fail = NLMISC::toString("object %u entry %u is not put back: ", e.Object, e.ChangedId) + why;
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
				if (e.HasChanged && !ad->setScriptBytes(e.ChangedId, e.BeforeBytes, e.Position, why)) fail = "the value is not put back: " + why;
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
			std::cout << "A edit object=" << edits[i].Object << " had=" << edits[i].HadAppData << " new=" << edits[i].NewId << " changed=" << (edits[i].HasChanged ? edits[i].ChangedId : 0) << " buffer=" << edits[i].BufferForm << "\n";
	std::string f = fail;
	for (std::string::size_type i = 0; i < f.size(); ++i)
		if (f[i] == ' ') f[i] = '_';
	std::cout << "A result=" << (fail.empty() ? "ok" : "fail") << NLMISC::toString(" version=0x%04x fresh=%u existing=%u", (uint32)version, fresh, existing) << (fail.empty() ? "" : " what=" + f) << "\nA done\n";
	return fail.empty() ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------

namespace {

// What one object held before the test changed it.
struct SObjectEdit
{
	uint32 Object;
	int Kind; // 0 PACS primitive, 1 particle system
	CNelPacsPrimitive::SValues Values;
	float Size[3];
	std::string FileName;
	bool NameNull;
	bool HadEntry;
	std::string Entry;
	float User0;
	bool HasUser0;
	SObjectEdit()
	    : Object(0)
	    , Kind(0)
	    , NameNull(false)
	    , HadEntry(false)
	    , User0(0.0f)
	    , HasUser0(false)
	{
		Size[0] = Size[1] = Size[2] = 0.0f;
	}
};

CNelPacsPrimitive::SValues changedValues(const CNelPacsPrimitive::SValues &v)
{
	CNelPacsPrimitive::SValues c = v;
	c.Reaction = v.Reaction == 4 ? 2 : v.Reaction + 1;
	c.EnterTrigger = !v.EnterTrigger;
	c.Obstacle = !v.Obstacle;
	c.CollisionMask = v.CollisionMask ^ 5;
	c.OcclusionMask = v.OcclusionMask ^ 2;
	c.Absorbtion = v.Absorbtion == 0.25f ? 0.5f : 0.25f;
	c.UserData[0] = v.UserData[0] ^ 1;
	c.UserData[3] = v.UserData[3] ^ 7;
	return c;
}

} // namespace

int nelObjectTest(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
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
		std::cout << "O result=fail what=directories:" << e.what() << "\nO done\n";
		return 1;
	}
	std::string fail;
	std::vector<SObjectEdit> edits;
	uint pacs = 0, ps = 0, refused = 0;
	uint16 version = 0;
	const std::string testName = "R:\\graphics\\sfx\\test\\a_longer_particle_system_file_name_of_the_test.ps";
	try
	{
		TBytes edited;
		{
			SScene s(reg, &dll, &cd);
			s.read(original, true);
			version = s.Scene.version();
			std::vector<CSceneClass *> o = s.objects();
			for (size_t i = 0; i < o.size() && fail.empty(); ++i)
			{
				std::string why;
				CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(o[i]);
				CNelParticleSystem *system = dynamic_cast<CNelParticleSystem *>(o[i]);
				SObjectEdit e;
				e.Object = (uint32)i;
				if (prim)
				{
					if (!prim->values(e.Values, why) || !prim->size(e.Size, why))
					{
						fail = NLMISC::toString("PACS primitive %u is not read: ", e.Object) + why;
						break;
					}
					if (!prim->canSetValues(why) || !prim->canSetSize(why))
					{
						++refused;
						continue;
					}
					float size[3] = { e.Size[0] + 0.5f, e.Size[1] * 2.0f + 0.125f, e.Size[2] + 1.0f };
					if (!prim->setValues(changedValues(e.Values), why) || !prim->setSize(size, why))
					{
						fail = NLMISC::toString("PACS primitive %u is not written: ", e.Object) + why;
						break;
					}
					e.Kind = 0;
					++pacs;
					edits.push_back(e);
				}
				else if (system)
				{
					if (!system->fileName(e.FileName))
					{
						fail = NLMISC::toString("particle system %u has no file name", e.Object);
						break;
					}
					const CParamBlock2::SParam *nameParam = system->paramBlock() ? system->paramBlock()->findParam((uint16)CNelParticleSystem::ParamFileName) : nullptr;
					e.NameNull = nameParam && nameParam->StringNull;
					STORAGE::CAppData *ad = system->existingAppData();
					e.HadEntry = ad && ad->getScriptString(CNelParticleSystem::InstanceShapeEntry, e.Entry);
					e.HasUser0 = system->userParam(0, e.User0);
					if (!system->canSetFileName(why) || (e.HasUser0 && !system->canSetUserParam(0, why)))
					{
						++refused;
						continue;
					}
					if (!system->setFileName(testName, why) || (e.HasUser0 && !system->setUserParam(0, e.User0 == 0.75f ? 0.5f : 0.75f, why)))
					{
						fail = NLMISC::toString("particle system %u is not written: ", e.Object) + why;
						break;
					}
					e.Kind = 1;
					++ps;
					edits.push_back(e);
				}
			}
			if (fail.empty()) edited = s.write();
		}
		if (fail.empty() && !edits.empty())
		{
			// the written stream: every other object as it was (the parameter blocks of the edited objects
			// and their application data are the only objects that may differ), the values read back
			std::vector<TBytes> before, after;
			objectBytes(reg, &dll, &cd, original, before);
			objectBytes(reg, &dll, &cd, edited, after);
			if (before.size() != after.size()) fail = "the number of objects changed";
			TBytes back;
			if (fail.empty())
			{
				SScene s(reg, &dll, &cd);
				s.read(edited, true);
				std::vector<CSceneClass *> o = s.objects();
				std::set<CSceneClass *> touched;
				for (size_t i = 0; i < edits.size() && fail.empty(); ++i)
				{
					const SObjectEdit &e = edits[i];
					std::string why;
					CNelScriptedObject *so = dynamic_cast<CNelScriptedObject *>(o[e.Object]);
					touched.insert(o[e.Object]);
					touched.insert(so->paramBlock());
					touched.insert(so->delegateParamBlock());
					if (e.Kind == 0)
					{
						CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(o[e.Object]);
						CNelPacsPrimitive::SValues v;
						float size[3];
						const float want[3] = { e.Size[0] + 0.5f, e.Size[1] * 2.0f + 0.125f, e.Size[2] + 1.0f };
						if (!prim->values(v, why) || !(v == changedValues(e.Values)))
							fail = NLMISC::toString("PACS primitive %u does not read back its values", e.Object);
						else if (!prim->size(size, why) || size[0] != want[0] || size[1] != want[1] || (prim->isBox() && size[2] != want[2]))
							fail = NLMISC::toString("PACS primitive %u does not read back its size", e.Object);
						else if (!prim->setValues(e.Values, why) || !prim->setSize(e.Size, why))
							fail = NLMISC::toString("PACS primitive %u is not put back: ", e.Object) + why;
					}
					else
					{
						CNelParticleSystem *system = dynamic_cast<CNelParticleSystem *>(o[e.Object]);
						std::string name, entry;
						float user = -1.0f;
						if (!system->fileName(name) || name != testName)
							fail = NLMISC::toString("particle system %u does not read back its file name", e.Object);
						else if (!system->existingAppData() || !system->existingAppData()->getScriptString(CNelParticleSystem::InstanceShapeEntry, entry) || entry != testName)
							fail = NLMISC::toString("particle system %u does not read back its entry 1970", e.Object);
						else if (e.HasUser0 && (!system->userParam(0, user) || user != (e.User0 == 0.75f ? 0.5f : 0.75f)))
							fail = NLMISC::toString("particle system %u does not read back its user parameter", e.Object);
					}
				}
				for (size_t i = 0; i < o.size() && fail.empty(); ++i)
					if (!touched.count(o[i]) && before[i] != after[i]) fail = NLMISC::toString("object %u changed without an edit", (uint32)i);
			}
		}
		// the same edits put back in the session that made them: the original stream
		if (fail.empty() && !edits.empty())
		{
			SScene s(reg, &dll, &cd);
			s.read(original, true);
			std::vector<CSceneClass *> o = s.objects();
			for (size_t i = 0; i < edits.size() && fail.empty(); ++i)
			{
				const SObjectEdit &e = edits[i];
				std::string why;
				bool ok = true;
				if (e.Kind == 0)
				{
					CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(o[e.Object]);
					float size[3] = { e.Size[0] + 0.5f, e.Size[1] * 2.0f + 0.125f, e.Size[2] + 1.0f };
					ok = prim->setValues(changedValues(e.Values), why) && prim->setSize(size, why) && prim->setValues(e.Values, why) && prim->setSize(e.Size, why);
				}
				else
				{
					CNelParticleSystem *system = dynamic_cast<CNelParticleSystem *>(o[e.Object]);
					ok = system->setFileName(testName, why);
					// back: the parameter as its bytes were, the entry as it was or gone
					ok = ok && system->paramBlock()->setStringRaw(CNelParticleSystem::ParamFileName, e.FileName, e.NameNull, why);
					if (ok && e.HadEntry)
						ok = system->appData()->setScriptString(CNelParticleSystem::InstanceShapeEntry, e.Entry);
					else if (ok)
						ok = system->appData()->eraseScriptString(CNelParticleSystem::InstanceShapeEntry, why);
					if (ok && e.HasUser0) ok = system->setUserParam(0, 0.75f, why) && system->paramBlock()->setFloat((uint16)CNelParticleSystem::ParamUser0, e.User0);
				}
				if (!ok) fail = NLMISC::toString("object %u is not put back: ", e.Object) + why;
			}
			if (fail.empty() && s.write() != original) fail = "edits put back in their session do not give the original stream";
		}
	}
	catch (const std::exception &e)
	{
		fail = std::string("exception: ") + e.what();
	}
	std::string f = fail;
	for (std::string::size_type i = 0; i < f.size(); ++i)
		if (f[i] == ' ') f[i] = '_';
	std::cout << "O result=" << (fail.empty() ? "ok" : "fail") << NLMISC::toString(" version=0x%04x pacs=%u ps=%u refused=%u", (uint32)version, pacs, ps, refused) << (fail.empty() ? "" : " what=" + f) << "\nO done\n";
	return fail.empty() ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------

namespace {

void put32(TBytes &b, size_t at, uint32 v)
{
	for (int i = 0; i < 4; ++i) b[at + i] = (uint8)(v >> (8 * i));
}

uint32 get32(const TBytes &b, size_t at)
{
	return (uint32)b[at] | ((uint32)b[at + 1] << 8) | ((uint32)b[at + 2] << 16) | ((uint32)b[at + 3] << 24);
}

// The content of an object with its references pointed at the copies of the objects that are copied with
// it, and for the node its name replaced. Only the chunks at the top of the object are looked at: the two
// reference chunks (0x2034 an array of indices, 0x2035 a header and pairs of slot and index) and the name
// of a node (0x0962), with a header of either form. False for content that does not read as chunks.
bool remapObject(const TBytes &in, const std::map<uint32, uint32> &indexMap, const ucstring *newName, TBytes &out)
{
	out.clear();
	size_t at = 0;
	while (at + 6 <= in.size())
	{
		// a chunk header: the id, then its size with the header in 32 bits (the top bit says container),
		// or 0 and the size in 64 bits
		const uint16 id = (uint16)(in[at] | (in[at + 1] << 8));
		const uint32 word = get32(in, at + 2);
		size_t header = 6, size = 0;
		bool container = false;
		if (word == 0)
		{
			if (at + 14 > in.size()) return false;
			const uint32 low = get32(in, at + 6), high = get32(in, at + 10);
			if (high & 0x7fffffffu) return false;
			container = (high & 0x80000000u) != 0;
			size = low;
			header = 14;
		}
		else
		{
			container = (word & 0x80000000u) != 0;
			size = word & 0x7fffffffu;
		}
		if (size < header || at + size > in.size()) return false;
		TBytes chunk(in.begin() + at, in.begin() + at + size);
		if (id == 0x2034 && !container)
		{
			for (size_t q = header; q + 4 <= chunk.size(); q += 4)
			{
				std::map<uint32, uint32>::const_iterator m = indexMap.find(get32(chunk, q));
				if (m != indexMap.end()) put32(chunk, q, m->second);
			}
		}
		else if (id == 0x2035 && !container)
		{
			for (size_t q = header + 4; q + 8 <= chunk.size(); q += 8)
			{
				std::map<uint32, uint32>::const_iterator m = indexMap.find(get32(chunk, q + 4));
				if (m != indexMap.end()) put32(chunk, q + 4, m->second);
			}
		}
		else if (id == 0x0962 && newName && !container)
		{
			chunk.resize(header);
			for (size_t c = 0; c < newName->size(); ++c)
			{
				chunk.push_back((uint8)((*newName)[c] & 0xff));
				chunk.push_back((uint8)((*newName)[c] >> 8));
			}
			// the size in the form of the header it has
			put32(chunk, header == 14 ? 6 : 2, (uint32)chunk.size());
		}
		out.insert(out.end(), chunk.begin(), chunk.end());
		at += size;
	}
	return at == in.size();
}

// Copies a node of a NeL scripted object with everything only it uses (its transform controller and
// their parts, its object, the primitive under it and their parameter blocks) into the scene, stored
// before the scene object. The layer, the material and whatever another object uses too are shared.
// Returns the new node, NULL with why.
CNodeImpl *cloneNode(CScene &scene, const std::vector<TBytes> &raw, const std::vector<uint16> &classIndex, uint32 nodeIndex, const ucstring &name, uint &copied, std::string &why)
{
	std::vector<CSceneClass *> o;
	for (CStorageContainer::TStorageObjectConstIt it = scene.container()->chunks().begin(); it != scene.container()->chunks().end(); ++it)
		o.push_back(static_cast<CSceneClass *>(it->second));
	std::map<CSceneClass *, uint32> indexOf;
	for (size_t i = 0; i < o.size(); ++i) indexOf[o[i]] = (uint32)i;
	CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[nodeIndex]);
	if (!node)
	{
		why = "not a node";
		return nullptr;
	}
	// what the node reaches, but for its material (3) and its layer (6)
	std::set<uint32> set;
	std::vector<uint32> todo;
	set.insert(nodeIndex);
	todo.push_back(nodeIndex);
	while (!todo.empty())
	{
		const uint32 i = todo.back();
		todo.pop_back();
		CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(o[i]);
		if (!rm) continue;
		for (uint r = 0; r < rm->nbReferences(); ++r)
		{
			if (i == nodeIndex && (r == 3 || r == 6)) continue;
			CSceneClass *t = rm->getReference(r);
			std::map<CSceneClass *, uint32>::const_iterator ti = t ? indexOf.find(t) : indexOf.end();
			if (ti == indexOf.end() || dynamic_cast<CNodeImpl *>(t)) continue;
			if (set.insert(ti->second).second) todo.push_back(ti->second);
		}
	}
	// an object something outside the set uses too is shared, not copied
	bool changed = true;
	while (changed)
	{
		changed = false;
		for (size_t i = 0; i < o.size(); ++i)
		{
			if (set.count((uint32)i)) continue;
			CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(o[i]);
			if (!rm) continue;
			for (uint r = 0; r < rm->nbReferences(); ++r)
			{
				std::map<CSceneClass *, uint32>::const_iterator ti = rm->getReference(r) ? indexOf.find(rm->getReference(r)) : indexOf.end();
				if (ti != indexOf.end() && ti->second != nodeIndex && set.erase(ti->second)) changed = true;
			}
		}
	}
	// the copies take the indices from the scene object's on, in the order of the originals
	std::map<uint32, uint32> indexMap;
	uint32 next = (uint32)o.size() - 1;
	for (std::set<uint32>::const_iterator it = set.begin(); it != set.end(); ++it) indexMap[*it] = next++;
	CNodeImpl *result = nullptr;
	copied = 0;
	for (std::set<uint32>::const_iterator it = set.begin(); it != set.end(); ++it)
	{
		TBytes content;
		if (!remapObject(raw[*it], indexMap, *it == nodeIndex ? &name : nullptr, content))
		{
			why = NLMISC::toString("object %u has a chunk the copy does not read (%u bytes, head %02x %02x %02x %02x %02x %02x)", *it, (uint32)raw[*it].size(), raw[*it].size() > 0 ? raw[*it][0] : 0, raw[*it].size() > 1 ? raw[*it][1] : 0, raw[*it].size() > 2 ? raw[*it][2] : 0, raw[*it].size() > 3 ? raw[*it][3] : 0, raw[*it].size() > 4 ? raw[*it][4] : 0, raw[*it].size() > 5 ? raw[*it][5] : 0);
			return nullptr;
		}
		CSceneClass *made = scene.container()->appendObject(classIndex[*it], content, why);
		if (!made) return nullptr;
		++copied;
		if (*it == nodeIndex) result = dynamic_cast<CNodeImpl *>(made);
	}
	if (!result) why = "the copy of the node is not a node";
	return result;
}

bool rawObjects(const CSceneClassRegistry *reg, CDllDirectory *dll, CClassDirectory3 *cd, const TBytes &stream, std::vector<TBytes> &bytes, std::vector<uint16> &classIndex)
{
	SScene s(reg, dll, cd);
	s.read(stream, false);
	CSceneClassContainer *ssc = s.Scene.container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CStorageStream ss;
		it->second->serial(ss);
		TBytes b;
		ss.swapBuffer(b);
		bytes.push_back(b);
		classIndex.push_back(it->first);
	}
	return true;
}

} // namespace

// ---------------------------------------------------------------------------------------------

namespace {

// Loads the file, applies one kind of edit, saves a copy named after it. Returns false with why when
// the file offers nothing for the edit (no copy is written then).
bool writeSample(const std::string &maxFile, const std::string &outDir, const char *edit, std::string &what)
{
	CMaxDocument doc;
	std::string err;
	if (!doc.load(maxFile, err))
	{
		what = "load: " + err;
		return false;
	}
	if (!doc.isWritable(err))
	{
		what = "not writable: " + err;
		return false;
	}
	CSceneClassContainer *ssc = doc.scene()->container();
	const std::string kind = edit;
	uint done = 0;
	if (kind == "node_cloned")
	{
		// the first node of a PACS primitive and the first of a particle system copied, the copies stored
		// before the scene object
		const std::vector<uint8> *sceneBytes = doc.stream("Scene");
		std::vector<TBytes> raw;
		std::vector<uint16> classIndex;
		if (!sceneBytes || !rawObjects(fullSceneClassRegistry(), doc.dllDirectory(), doc.classDirectory(), *sceneBytes, raw, classIndex))
		{
			what = "the Scene stream is not read";
			return false;
		}
		std::vector<CSceneClass *> o;
		for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
			o.push_back(static_cast<CSceneClass *>(it->second));
		bool pacs = false, system = false;
		for (size_t i = 0; i < o.size(); ++i)
		{
			CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[i]);
			CSceneClass *object = node && node->nbReferences() > 1 ? node->getReference(1) : nullptr;
			const bool isPacs = dynamic_cast<CNelPacsPrimitive *>(object) != nullptr, isSystem = dynamic_cast<CNelParticleSystem *>(object) != nullptr;
			if ((isPacs && !pacs) || (isSystem && !system))
			{
				uint copied = 0;
				std::string why;
				ucstring name = node->userName();
				name += ucstring("_copy");
				if (!cloneNode(*doc.scene(), raw, classIndex, (uint32)i, name, copied, why))
				{
					what = "copy: " + why;
					return false;
				}
				++done;
				pacs = pacs || isPacs;
				system = system || isSystem;
			}
		}
	}
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CSceneClass *sc = static_cast<CSceneClass *>(it->second);
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(sc);
		std::string why;
		if (kind == "appdata_new" && node && !node->existingAppData() && done < 2)
		{
			// a node that had no application data: do not export, and an instance group name
			if (node->appData()->setScriptString(1423062565, "1") && node->appData()->setScriptString(1423062564, "probe_ig")) ++done;
		}
		else if (kind == "appdata_more" && node && node->existingAppData() && done < 2)
		{
			// a node that has some: one more entry, and the LOD distance as a longer value
			STORAGE::CAppData *ad = node->existingAppData();
			if (ad->setScriptString(1423062613, "1") && ad->setScriptString(1423062552, "123.456")) ++done;
		}
		else if (kind == "appdata_erased" && node && node->existingAppData() && done < 1)
		{
			// every script entry of the node taken off: the chunk stays, empty
			STORAGE::CAppData *ad = node->existingAppData();
			std::vector<uint32> ids;
			for (STORAGE::CAppData::TMap::const_iterator e = ad->entries().begin(); e != ad->entries().end(); ++e)
				if (e->first.ClassId == STORAGE::CAppData::ScriptClassId && e->first.SuperClassId == STORAGE::CAppData::ScriptSuperClassId) ids.push_back(e->first.SubId);
			bool ok = !ids.empty();
			for (size_t i = 0; i < ids.size() && ok; ++i)
				ok = ad->eraseScriptString(ids[i], why);
			if (ok) ++done;
		}
		else if (kind == "pacs_values")
		{
			CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(sc);
			CNelPacsPrimitive::SValues v;
			float size[3];
			if (prim && prim->values(v, why) && prim->size(size, why))
			{
				v.Reaction = 3;
				v.EnterTrigger = true;
				v.CollisionMask = 5;
				v.OcclusionMask = 3;
				v.Obstacle = false;
				v.Absorbtion = 0.25f;
				v.UserData[1] = 77;
				size[0] += 1.5f;
				size[1] += 2.5f;
				size[2] += 0.75f;
				if (prim->setValues(v, why) && prim->setSize(size, why)) ++done;
			}
		}
		else if (kind == "ps_file")
		{
			CNelParticleSystem *system = dynamic_cast<CNelParticleSystem *>(sc);
			if (system && system->setFileName("R:\\graphics\\sfx\\buildings\\fy_candle_flame.ps", why) && system->setUserParam(1, 0.5f, why) && system->setTrigger(true, why)) ++done;
		}
	}
	if (!done)
	{
		what = "nothing to edit";
		return false;
	}
	std::string stem = NLMISC::CFile::getFilenameWithoutExtension(maxFile);
	std::string target = outDir + stem + "_" + kind + ".max";
	if (!doc.saveCopy(target, err))
	{
		what = "save: " + err;
		return false;
	}
	what = NLMISC::toString("%u object(s) edited, saved ", done) + target;
	return true;
}

} // namespace

int nelWriteSamples(const std::string &maxFile, const std::string &outDir)
{
	static const char *edits[] = { "appdata_new", "appdata_more", "appdata_erased", "pacs_values", "ps_file", "node_cloned" };
	uint written = 0;
	for (size_t i = 0; i < sizeof(edits) / sizeof(edits[0]); ++i)
	{
		std::string what;
		try
		{
			if (writeSample(maxFile, outDir, edits[i], what)) ++written;
		}
		catch (const std::exception &e)
		{
			what = std::string("exception: ") + e.what();
		}
		std::cout << "S " << edits[i] << ": " << what << "\n";
	}
	std::cout << "S written=" << written << "\n";
	return written ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------

int nelCloneTest(const std::string &maxFile, CStorageOleIn &in, CSceneClassRegistry *reg, bool verbose)
{
	(void)maxFile;
	(void)verbose;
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
		std::cout << "K result=fail what=directories:" << e.what() << "\nK done\n";
		return 1;
	}
	std::string fail;
	uint clones = 0, objects = 0;
	uint16 version = 0;
	try
	{
		std::vector<TBytes> raw;
		std::vector<uint16> classIndex;
		rawObjects(reg, &dll, &cd, original, raw, classIndex);
		SScene s(reg, &dll, &cd);
		s.read(original, true);
		version = s.Scene.version();
		std::string why;
		if (CSceneClass::layoutVersionKnown(version, why))
		{
			// the first node of each kind of NeL scripted object is copied
			std::vector<CSceneClass *> o = s.objects();
			std::set<std::string> kinds;
			std::vector<std::pair<uint32, CNodeImpl *>> made;
			for (size_t i = 0; i < o.size() && fail.empty(); ++i)
			{
				CNodeImpl *node = dynamic_cast<CNodeImpl *>(o[i]);
				CNelScriptedObject *so = node && node->nbReferences() > 1 ? dynamic_cast<CNelScriptedObject *>(node->getReference(1)) : nullptr;
				if (!so || !kinds.insert(so->classDesc()->classId().toString()).second) continue;
				uint copied = 0;
				ucstring name = node->userName();
				name += ucstring("_copy");
				CNodeImpl *copy = cloneNode(s.Scene, raw, classIndex, (uint32)i, name, copied, why);
				if (!copy)
				{
					fail = NLMISC::toString("node %u is not copied: ", (uint32)i) + why;
					break;
				}
				made.push_back(std::make_pair((uint32)i, copy));
				objects += copied;
				++clones;
				// the copy: the same parent, an object of its own with the values of the original
				CNelScriptedObject *co = copy->nbReferences() > 1 ? dynamic_cast<CNelScriptedObject *>(copy->getReference(1)) : nullptr;
				// an object several nodes show (instances) is shared by the copy too: it is one more instance
				bool instanced = false;
				for (size_t k = 0; k < o.size() && !instanced; ++k)
				{
					CNodeImpl *other = dynamic_cast<CNodeImpl *>(o[k]);
					instanced = other && other != node && other->nbReferences() > 1 && other->getReference(1) == so;
				}
				if (copy->parent() != node->parent()) fail = "the copy has another parent";
				else if (!co || (co == so) != instanced) fail = instanced ? "the copy of an instance has an object of its own" : "the copy has no object of its own";
				else if (copy->userName() != name) fail = "the copy has not its name";
				else if (copy->nbReferences() > 6 && copy->getReference(6) != node->getReference(6)) fail = "the copy is on another layer";
				CNelPacsPrimitive *p0 = dynamic_cast<CNelPacsPrimitive *>(so), *p1 = dynamic_cast<CNelPacsPrimitive *>(co);
				if (fail.empty() && p0 && !instanced)
				{
					CNelPacsPrimitive::SValues v0, v1;
					float s0[3], s1[3];
					if (!p1 || !p0->values(v0, why) || !p1->values(v1, why) || !(v0 == v1) || !p0->size(s0, why) || !p1->size(s1, why) || s0[0] != s1[0] || s0[1] != s1[1])
						fail = "the copy of the PACS primitive has other values";
					// the copy is edited without the original changing
					else
					{
						v1.Reaction = v0.Reaction == 3 ? 2 : 3;
						if (!p1->setValues(v1, why)) fail = "the copy is not written: " + why;
						CNelPacsPrimitive::SValues again;
						if (fail.empty() && (!p0->values(again, why) || !(again == v0))) fail = "the original changed with the copy";
					}
				}
			}
			if (fail.empty() && clones)
			{
				const size_t before = raw.size();
				uint nodesBefore = 0;
				for (size_t i = 0; i < o.size(); ++i)
					if (dynamic_cast<CNodeImpl *>(o[i])) ++nodesBefore;
				TBytes written = s.write();
				// every object of the file as it was, the scene object after the copies
				std::vector<TBytes> after;
				std::vector<uint16> afterIndex;
				rawObjects(reg, &dll, &cd, written, after, afterIndex);
				if (after.size() != before + objects)
					fail = "the number of objects is not the file's and the copies'";
				for (size_t i = 0; i + 1 < before && fail.empty(); ++i)
					if (after[i] != raw[i]) fail = NLMISC::toString("object %u of the file changed", (uint32)i);
				if (fail.empty() && after.back() != raw.back()) fail = "the scene object changed";
				// the written stream parses and writes itself
				if (fail.empty())
				{
					SScene again(reg, &dll, &cd);
					again.read(written, true);
					uint nodes = 0;
					std::vector<CSceneClass *> ao = again.objects();
					for (size_t i = 0; i < ao.size(); ++i)
						if (dynamic_cast<CNodeImpl *>(ao[i])) ++nodes;
					if (nodes != nodesBefore + clones) fail = "the stream with the copies has not their nodes";
					if (fail.empty() && again.write() != written) fail = "the stream with the copies does not write itself";
				}
			}
		}
	}
	catch (const std::exception &e)
	{
		fail = std::string("exception: ") + e.what();
	}
	std::string f = fail;
	for (std::string::size_type i = 0; i < f.size(); ++i)
		if (f[i] == ' ') f[i] = '_';
	std::cout << "K result=" << (fail.empty() ? "ok" : "fail") << NLMISC::toString(" version=0x%04x nodes=%u objects=%u", (uint32)version, clones, objects) << (fail.empty() ? "" : " what=" + f) << "\nK done\n";
	return fail.empty() ? 0 : 1;
}

/* end of file */
