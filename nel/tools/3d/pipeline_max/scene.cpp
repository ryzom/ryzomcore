/**
 * \file scene.cpp
 * \brief CScene
 * \date 2012-08-18 19:25GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5
 * \author Claude Opus 5.5
 * CScene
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
#include "scene.h"

#include "storage_stream.h"

// STL includes
#include <iostream>
#include <set>

// NeL includes
// #include <nel/misc/debug.h>
#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

// Project includes
#include "config.h"
#include "dll_directory.h"
#include "class_directory_3.h"
#include "scene_class_registry.h"
#include "scene_class_unknown.h"
#include "scene_referrers.h"
#include "builtin/scene_impl.h"
#include "builtin/node_impl.h"
#include "builtin/derived_object.h"
#include "builtin/wsm_derived_object.h"

using namespace std;
// using namespace NLMISC;

namespace PIPELINE {
namespace MAX {

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CScene::CScene(const CSceneClassRegistry *sceneClassRegistry, CDllDirectory *dllDirectory, CClassDirectory3 *classDirectory3)
    : m_SceneClassRegistry(sceneClassRegistry)
    , m_DllDirectory(dllDirectory)
    , m_ClassDirectory3(classDirectory3)
    , m_FileTimeKnown(true)
    , m_FileTime(0)
    , m_FrameRate(30)
    , m_FrameRateKnown(true)
    , m_FrameGiven(false)
    , m_GivenFrame(0)
    , m_GivenTicks(0)
{

}

CScene::~CScene()
{

}

std::string CScene::className() const
{
	return "Scene";
}

void CScene::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CScene::parse(uint16 version, uint filter)
{
	CStorageContainer::parse(version);
	nlassert(m_Chunks.size() == 1);
}

void CScene::clean()
{
	CStorageContainer::clean();
}

void CScene::build(uint16 version, uint filter)
{
	nlassert(m_Chunks.size() == 1);
	CStorageContainer::build(this->version());
}

void CScene::disown()
{
	CStorageContainer::disown();
}

uint16 CScene::version()
{
	nlassert(m_Chunks.size() == 1);
	return m_Chunks.begin()->first;
}

CSceneClassContainer *CScene::container()
{
	nlassert(m_Chunks.size() == 1);
	return static_cast<CSceneClassContainer *>(m_Chunks.begin()->second);
}

bool CScene::fileTime(sint32 &ticks, std::string &why) const
{
	if (!m_FileTimeKnown)
	{
		why = m_FileTimeUnknown;
		return false;
	}
	ticks = m_FileTime;
	return true;
}

sint32 CScene::frameRate() const
{
	return m_FrameRate;
}

std::string CScene::timeText(sint32 ticks) const
{
	const sint32 perFrame = m_FrameRate > 0 && 4800 % m_FrameRate == 0 ? 4800 / m_FrameRate : 0;
	if (ticks == 0)
		return "frame 0";
	if (perFrame && ticks % perFrame == 0)
		return NLMISC::toString("frame %d", (int)(ticks / perFrame));
	if (m_FrameRate > 0)
		return NLMISC::toString("tick %d (frame %.2f)", (int)ticks, (double)ticks * m_FrameRate / 4800.0);
	return NLMISC::toString("tick %d", (int)ticks);
}

void CScene::readFileTime(const CConfig &config)
{
	std::string why;
	sint32 ticks = 0;
	sint32 rate = 0;
	const CConfigTime *time = config.timeConfiguration();
	m_FrameRateKnown = time && time->frameRate(rate) && rate > 0;
	m_FrameRate = m_FrameRateKnown ? rate : 30;
	if (!config.storedTime(ticks, why))
	{
		m_FileTimeKnown = false;
		m_FileTimeUnknown = why;
		return;
	}
	m_FileTimeKnown = true;
	m_FileTime = ticks;
	m_FileTimeUnknown.clear();
}

bool CScene::setGivenFrame(uint32 frame, std::string &why)
{
	if (frame == 0)
	{
		m_FrameGiven = true;
		m_GivenFrame = 0;
		m_GivenTicks = 0;
		return true;
	}
	if (!m_FrameRateKnown)
	{
		why = NLMISC::toString("the file stores no frame rate, which says the time of frame %u", frame);
		return false;
	}
	const sint64 scaled = (sint64)frame * 4800;
	if (scaled % m_FrameRate != 0 || scaled / m_FrameRate > 0x7fffffff)
	{
		why = NLMISC::toString("frame %u is %s at the %d frames a second of the file", frame,
		    scaled % m_FrameRate != 0 ? "no whole number of ticks (4800 a second)" : "past the last time a file holds", (int)m_FrameRate);
		return false;
	}
	m_FrameGiven = true;
	m_GivenFrame = frame;
	m_GivenTicks = (sint32)(scaled / m_FrameRate);
	return true;
}

void CScene::clearGivenFrame()
{
	m_FrameGiven = false;
	m_GivenFrame = 0;
	m_GivenTicks = 0;
}

bool CScene::givenFrame(uint32 &frame) const
{
	frame = m_GivenFrame;
	return m_FrameGiven;
}

bool CScene::readTime(sint32 &ticks, std::string &why) const
{
	if (m_FrameGiven)
	{
		ticks = m_GivenTicks;
		return true;
	}
	return fileTime(ticks, why);
}

std::string CScene::readTimeWords() const
{
	return m_FrameGiven ? "the given frame" : "the time of the file";
}

void CScene::readFileTime(const std::vector<uint8> *configStream)
{
	if (!configStream)
	{
		m_FileTimeKnown = false;
		m_FrameRateKnown = false;
		m_FrameRate = 30;
		m_FileTimeUnknown = "the file has no Config stream, which stores the time it was saved at";
		return;
	}
	CConfig config;
	try
	{
		CStorageStream stream(*configStream);
		config.serial(stream);
		config.parse(VersionUnknown);
	}
	catch (const std::exception &e)
	{
		m_FileTimeKnown = false;
		m_FrameRateKnown = false;
		m_FrameRate = 30;
		m_FileTimeUnknown = std::string("the Config stream of the file, which stores the time it was saved at, cannot be read: ") + e.what();
		return;
	}
	readFileTime(config);
}

IStorageObject *CScene::createChunkById(uint16 id, bool container)
{
	if (container)
	{
		// Return the scene class container. There can be only one.
		return new CSceneClassContainer(this, m_SceneClassRegistry, m_DllDirectory, m_ClassDirectory3);
	}
	return CStorageContainer::createChunkById(id, container);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

CSceneClassContainer::CSceneClassContainer(CScene *scene, const CSceneClassRegistry *sceneClassRegistry, CDllDirectory *dllDirectory, CClassDirectory3 *classDirectory3)
    : m_Scene(scene)
    , m_SceneClassRegistry(sceneClassRegistry)
    , m_DllDirectory(dllDirectory)
    , m_ClassDirectory3(classDirectory3)
    , m_BuiltinScene(nullptr)
    , m_ParseVersion(0)
    , m_AppendWarned(false)
{

}

CSceneClassContainer::~CSceneClassContainer()
{

}

std::string CSceneClassContainer::className() const
{
	return "SceneClassContainer";
}

void CSceneClassContainer::toString(std::ostream &ostream, const std::string &pad) const
{
	CStorageContainer::toString(ostream, pad);
}

void CSceneClassContainer::parse(uint16 version, uint filter)
{
	// Temporary 'readonly' implementation, not modifying m_Chunks!
	m_ParseVersion = version;
	m_StorageObjectByIndex.resize(m_Chunks.size());
	TStorageObjectIterator it = m_Chunks.begin();
	for (std::vector<CSceneClass *>::size_type i = 0; i < m_StorageObjectByIndex.size(); ++i)
	{
		m_StorageObjectByIndex[i] = static_cast<CSceneClass *>(it->second);
		++it;
	}
	// the index of each object, as build() makes it: findStorageIndex looks objects up in it (a tool asks it per
	// node and material of a scene of thousands of objects)
	m_StorageObjectToIndex.clear();
	for (std::vector<CSceneClass *>::size_type i = 0; i < m_StorageObjectByIndex.size(); ++i)
		m_StorageObjectToIndex[m_StorageObjectByIndex[i]] = (uint32)i;
	CSceneClass *builtinScene = m_StorageObjectByIndex[m_StorageObjectByIndex.size() - 1];
	nlassert(builtinScene);
	m_BuiltinScene = dynamic_cast<BUILTIN::CSceneImpl *>(builtinScene);
	nlassert(m_BuiltinScene);
	CStorageContainer::parse(version);
}

void CSceneClassContainer::clean()
{
	// Temporary 'readonly' implementation, not modifying m_Chunks!
	CStorageContainer::clean();
}

void CSceneClassContainer::build(uint16 version, uint filter)
{
	// Temporary 'readonly' implementation, not modifying m_Chunks!
	for (std::vector<CSceneClass *>::size_type i = 0; i < m_StorageObjectByIndex.size(); ++i)
	{
		m_StorageObjectToIndex[m_StorageObjectByIndex[i]] = i;
	}
	CStorageContainer::build(version);
}

void CSceneClassContainer::disown()
{
	// Temporary 'readonly' implementation, not modifying m_Chunks!
	CStorageContainer::disown();
}

CSceneClass *CSceneClassContainer::getByStorageIndex(uint32 index) const
{
	// Temporary 'readonly' implementation, not modifying m_Chunks!
	if (index >= m_StorageObjectByIndex.size()) { nlerror("Index %i is outside size %i", index, m_StorageObjectByIndex.size()); return nullptr; }
	return m_StorageObjectByIndex[index];
}

uint32 CSceneClassContainer::getOrCreateStorageIndex(CSceneClass *storageObject)
{
	// Temporary 'readonly' implementation, not modifying m_Chunks! An object the container does
	// not hold (one created in memory and referenced without being inserted) has no index: it
	// must not silently become a reference to storage index 0.
	std::map<CSceneClass *, uint32>::const_iterator it = m_StorageObjectToIndex.find(storageObject);
	if (it == m_StorageObjectToIndex.end())
	{
		std::string msg = "Scene build: a reference points at an object that is not in the scene container ("
		    + (storageObject ? (ucstring(storageObject->classDesc()->displayName()).toUtf8() + " " + storageObject->classDesc()->classId().toString()) : std::string("null"))
		    + "); objects must be added to the container before they are referenced";
		nlwarning("%s", msg.c_str());
		throw EStorage(msg.c_str());
	}
	return it->second;
}

namespace {

// Whether a storage index a new object refers to is an object the scene holds once the object is added, of the
// kind wanted. The new object takes the index the scene object had, which moves up by one.
bool referenceResolves(sint32 index, const std::vector<CSceneClass *> &objects, CSceneClass *added, bool node, const char *what, std::string &why)
{
	const uint32 own = (uint32)objects.size() - 1;
	if (index < 0 || (uint32)index > own + 1)
	{
		why = NLMISC::toString("%s of the content is the storage index %d; the scene holds the objects 0 to %u after the object is added", what, index, own + 1);
		return false;
	}
	if (node && (uint32)index == own)
	{
		why = NLMISC::toString("%s of the content is the storage index %d, the node itself", what, index);
		return false;
	}
	CSceneClass *target = (uint32)index < own ? objects[index] : ((uint32)index == own ? added : objects[own]);
	if (node ? dynamic_cast<BUILTIN::INode *>(target) == nullptr : dynamic_cast<BUILTIN::CReferenceMaker *>(target) == nullptr)
	{
		why = NLMISC::toString("%s of the content is the storage index %d, an object of the class %s, which is no %s", what, index,
		    target ? target->classDesc()->classId().toString().c_str() : "(none)", node ? "node" : "object that can be referenced");
		return false;
	}
	return true;
}

} /* anonymous namespace */

CSceneClass *CSceneClassContainer::appendObject(uint16 classIndex, const std::vector<uint8> &content, std::string &why, std::string *unverified)
{
	if (unverified) unverified->clear();
	if (m_StorageObjectByIndex.empty() || m_Chunks.size() != m_StorageObjectByIndex.size())
	{
		why = "the scene is not parsed";
		return nullptr;
	}
	if (!CSceneClass::layoutVersionKnown(m_Scene->version(), why)) return nullptr;
	if (classIndex != 0x2032 && classIndex != 0x2033 && !m_ClassDirectory3->hasIndex(classIndex))
	{
		why = NLMISC::toString("the class directory of the file has no class %u", (uint32)classIndex);
		return nullptr;
	}
	CSceneClass *object = static_cast<CSceneClass *>(createChunkById(classIndex, true));
	try
	{
		std::vector<uint8> bytes = content;
		CStorageStream stream(bytes);
		object->serial(stream);
	}
	catch (const std::exception &e)
	{
		why = std::string("the content of the object does not read as chunks: ") + e.what();
		delete object;
		return nullptr;
	}
	// The references of the content resolve against the objects as they are numbered after the call. The parse
	// below stops the process on one that names no object, or an object that cannot be referenced: such a content
	// is refused here instead.
	if (dynamic_cast<BUILTIN::CReferenceMaker *>(object))
	{
		const bool isNode = dynamic_cast<BUILTIN::CNodeImpl *>(object) != nullptr;
		bool hasParent = false, hasVersion = false, hasName = false, hasArray = false, hasMap = false;
		std::string problem;
		for (TStorageObjectConstIt it = object->chunks().begin(), end = object->chunks().end(); it != end && problem.empty(); ++it)
		{
			hasArray = hasArray || it->first == 0x2034;
			hasMap = hasMap || it->first == 0x2035;
			hasVersion = hasVersion || it->first == 0x09ce;
			hasName = hasName || it->first == 0x0962;
			if (it->first == 0x2034)
			{
				// the references as an array of storage indices, -1 for none
				const CStorageArray<sint32> *refs = dynamic_cast<const CStorageArray<sint32> *>(it->second);
				for (size_t i = 0; refs && i < refs->Value.size() && problem.empty(); ++i)
					if (refs->Value[i] >= 0) referenceResolves(refs->Value[i], m_StorageObjectByIndex, object, false, "a reference", problem);
			}
			else if (it->first == 0x2035)
			{
				// a header, then pairs of a reference slot and a storage index
				const CStorageArray<sint32> *refs = dynamic_cast<const CStorageArray<sint32> *>(it->second);
				if (refs && refs->Value.size() % 2 != 1)
					problem = NLMISC::toString("the reference chunk of the content has %u values, which is no header and pairs of a slot and an object", (uint32)refs->Value.size());
				for (size_t i = 2; refs && i < refs->Value.size() && problem.empty(); i += 2)
				{
					if (refs->Value[i - 1] < 0)
						problem = NLMISC::toString("the reference chunk of the content names the reference slot %d", refs->Value[i - 1]);
					else
						referenceResolves(refs->Value[i], m_StorageObjectByIndex, object, false, "a reference", problem);
				}
			}
			else if (it->first == 0x0960 && isNode)
			{
				// the parent of a node and its flags
				const CStorageArray<uint32> *parent = dynamic_cast<const CStorageArray<uint32> *>(it->second);
				hasParent = parent && parent->Value.size() == 2;
				if (hasParent) referenceResolves((sint32)parent->Value[0], m_StorageObjectByIndex, object, true, "the parent of the node", problem);
			}
		}
		if (problem.empty() && hasArray && hasMap) problem = "the content has its references twice, as an array and as pairs of a slot and an object";
		if (problem.empty() && isNode && !hasParent) problem = "the content of the node has no parent (a chunk of two values: the parent and its flags)";
		if (problem.empty() && isNode && !hasVersion) problem = "the content of the node has no version chunk";
		if (problem.empty() && isNode && !hasName) problem = "the content of the node has no name";
		if (!problem.empty())
		{
			why = problem;
			delete object;
			return nullptr;
		}
	}
	// What is not verified for the version of the file, said once per scene
	if (m_Scene->version() != Version9)
	{
		const std::string note = NLMISC::toString("the classes that make new objects are proven on files of the Scene version 0x%04x, and their files were opened in "
		                                          "that version of the modelling program; this file is of the version 0x%04x, where an added object has not been "
		                                          "opened in the program yet",
		    (uint32)Version9, (uint32)m_Scene->version());
		if (unverified) *unverified = note;
		if (!m_AppendWarned)
		{
			m_AppendWarned = true;
			nlwarning("An object is added to a scene whose result is not verified: %s", note.c_str());
		}
	}
	// before the scene object, the last of the file
	TStorageObjectIterator last = m_Chunks.end();
	--last;
	m_Chunks.insert(last, TStorageObjectWithId(classIndex, object));
	m_StorageObjectByIndex.insert(m_StorageObjectByIndex.end() - 1, object);
	m_StorageObjectToIndex.clear();
	for (std::vector<CSceneClass *>::size_type i = 0; i < m_StorageObjectByIndex.size(); ++i)
		m_StorageObjectToIndex[m_StorageObjectByIndex[i]] = (uint32)i;
	// its references resolve against the objects as they are numbered now
	object->parse(m_ParseVersion);
	return object;
}

bool CSceneClassContainer::canRemoveLast(uint count, std::string &why, const CSceneClass *givenBack) const
{
	if (m_StorageObjectByIndex.empty() || m_Chunks.size() != m_StorageObjectByIndex.size())
	{
		why = "the scene is not parsed";
		return false;
	}
	if (count == 0) return true;
	if ((size_t)count + 1 > m_StorageObjectByIndex.size())
	{
		why = NLMISC::toString("the scene holds %u objects before the scene object, %u cannot be taken out", (uint32)m_StorageObjectByIndex.size() - 1, count);
		return false;
	}
	const size_t first = m_StorageObjectByIndex.size() - 1 - count;
	std::set<const CSceneClass *> going;
	for (size_t i = first; i + 1 < m_StorageObjectByIndex.size(); ++i)
		going.insert(m_StorageObjectByIndex[i]);
	// nothing that stays may refer to an object that goes (but to the one the caller gives its holders back from)
	const CReferrerIndex uses(const_cast<CSceneClassContainer *>(this));
	for (size_t i = first; i + 1 < m_StorageObjectByIndex.size(); ++i)
	{
		if (m_StorageObjectByIndex[i] == givenBack) continue;
		const std::vector<SReferrer> &refs = uses.referrers(m_StorageObjectByIndex[i]);
		for (size_t r = 0; r < refs.size(); ++r)
		{
			if (going.count(refs[r].Owner)) continue;
			why = NLMISC::toString("the object at the storage index %u is still used by the object at %u (%s)", (uint32)i, uses.storageIndex(refs[r].Owner),
			    uses.describe(refs[r]).c_str());
			return false;
		}
	}
	return true;
}

bool CSceneClassContainer::removeLast(uint count, std::string &why)
{
	if (!canRemoveLast(count, why)) return false;
	if (count == 0) return true;
	const size_t first = m_StorageObjectByIndex.size() - 1 - count;
	// each object gives its chunks back as a save would, and goes
	std::vector<CSceneClass *> removed(m_StorageObjectByIndex.begin() + first, m_StorageObjectByIndex.end() - 1);
	for (size_t i = removed.size(); i > 0; --i)
	{
		CSceneClass *object = removed[i - 1];
		object->clean();
		object->build(m_ParseVersion);
		object->disown();
	}
	TStorageObjectIterator last = m_Chunks.end();
	--last;
	for (uint i = 0; i < count; ++i)
	{
		TStorageObjectIterator it = last;
		--it;
		m_Chunks.erase(it);
	}
	m_StorageObjectByIndex.erase(m_StorageObjectByIndex.begin() + first, m_StorageObjectByIndex.end() - 1);
	m_StorageObjectToIndex.clear();
	for (std::vector<CSceneClass *>::size_type i = 0; i < m_StorageObjectByIndex.size(); ++i)
		m_StorageObjectToIndex[m_StorageObjectByIndex[i]] = (uint32)i;
	for (size_t i = 0; i < removed.size(); ++i)
		delete removed[i];
	return true;
}

bool CSceneClassContainer::findStorageIndex(const CSceneClass *storageObject, uint32 &index) const
{
	// the index parse() made (the objects do not change until the next parse)
	std::map<CSceneClass *, uint32>::const_iterator it = m_StorageObjectToIndex.find(const_cast<CSceneClass *>(storageObject));
	if (it == m_StorageObjectToIndex.end())
		return false;
	index = it->second;
	return true;
}

IStorageObject *CSceneClassContainer::createChunkById(uint16 id, bool container)
{
	// nldebug("Scene class id %x (%i)", (uint32)id, (uint32)id);
	CSceneClass *sceneClass = nullptr;
	switch (id)
	{
		// Special identifiers NOT resolved through ClassDirectory3 — the derived-object wrappers
		// (the modifier-stack holders) live at fixed chunk ids. Resolve through the registry's
		// exact class entries (superclass 0x0 — the file stores none; CBuiltin registers
		// CDerivedObject/CWSMDerivedObject there), falling back to a reference-target-typed
		// unknown for registries that don't carry the typed classes.
	case 0x2032:
		sceneClass = m_SceneClassRegistry->create(m_Scene, BUILTIN::CDerivedObject::SuperClassId, BUILTIN::CDerivedObject::ClassId);
		if (!sceneClass)
			sceneClass = m_SceneClassRegistry->createUnknown(m_Scene, 0x0, NLMISC::CClassId(0x29263a68, 0x405f22f5), ucstring("OSM Derived"), ucstring("Internal"), ucstring("Internal"));
		break;
	case 0x2033:
		sceneClass = m_SceneClassRegistry->create(m_Scene, BUILTIN::CWSMDerivedObject::SuperClassId, BUILTIN::CWSMDerivedObject::ClassId);
		if (!sceneClass)
			sceneClass = m_SceneClassRegistry->createUnknown(m_Scene, 0x0, NLMISC::CClassId(0x4ec13906, 0x5578130e), ucstring("WSM Derived"), ucstring("Internal"), ucstring("Internal"));
		break;
	default:
		{
			const CClassEntry *classEntry = m_ClassDirectory3->get(id);
			sceneClass = m_SceneClassRegistry->create(m_Scene, classEntry->superClassId(), classEntry->classId());
			if (!sceneClass)
			{
				const CDllEntry *dllEntry = m_DllDirectory->get(classEntry->dllIndex());
				sceneClass = m_SceneClassRegistry->createUnknown(m_Scene, classEntry->superClassId(), classEntry->classId(), classEntry->displayName(), dllEntry->dllFilename(), dllEntry->dllDescription());
				if (!sceneClass)
				{
					// Create an invalid unknown scene class
					sceneClass = new CSceneClassUnknown<CSceneClass>(m_Scene, classEntry->classId(), classEntry->superClassId(), classEntry->displayName(), "SceneClassUnknown", dllEntry->dllFilename(), dllEntry->dllDescription());
				}
			}
		}
		break;
	}
	// A scene-class chunk is always typed as a container object (every CSceneClass is a
	// CStorageContainer), but the source file may have stored this specific slot with the
	// container bit unset (observed as a literal 0-byte leaf — some object types are sometimes
	// emitted empty by the Max exporter). Remember that so build() re-emits the same bit; see
	// CSceneClass::writeAsContainer.
	if (!container) sceneClass->setReadAsLeaf(true);
	return static_cast<IStorageObject *>(sceneClass);
}

////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
