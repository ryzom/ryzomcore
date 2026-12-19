/**
 * \file xref_resolve.cpp
 * \brief See xref_resolve.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.7 (1M context)
 * \author Claude Opus 5.5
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

#include "xref_resolve.h"

#include "db_path.h"
#include "max_load.h"

#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/builtin/derived_object.h"

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include <cstring>
#include <map>
#include <set>
#include <string>

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace XREFRESOLVE {

namespace {

/// The handle of a node in its file (node chunk 0x0a32), false when it stores none
bool nodeHandle(const CNodeImpl *node, uint32 &out)
{
	const CStorageContainer::TStorageObjectContainer &orphans = node->orphanedChunks();
	for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
	{
		if (it->first != 0x0a32)
			continue;
		const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(it->second);
		return raw && raw->getU32(out);
	}
	return false;
}

std::string nodeName(const CNodeImpl *node)
{
	return ucstring(node->userName()).toUtf8();
}

/// The nodes of a loaded source file by their name without case (in the file's storage order) and by their handle: many
/// XRef objects name few files, and each walk of a node's chain asks again
struct SNodeIndex
{
	std::map<std::string, std::vector<CNodeImpl *> > ByName;
	std::map<uint32, CNodeImpl *> ByHandle;
};

/// The index of each source scene of the load cache, for as long as the cache drops none (PMAXLOAD::cacheGeneration)
std::map<CScene *, SNodeIndex> s_Indexes;
uint s_IndexesGeneration = 0;

const SNodeIndex &nodeIndexOf(CScene *scene)
{
	if (s_IndexesGeneration != PMAXLOAD::cacheGeneration())
	{
		s_Indexes.clear();
		s_IndexesGeneration = PMAXLOAD::cacheGeneration();
	}
	std::map<CScene *, SNodeIndex>::iterator found = s_Indexes.find(scene);
	if (found != s_Indexes.end())
		return found->second;
	SNodeIndex &index = s_Indexes[scene];
	CSceneClassContainer *ssc = scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node)
			continue;
		index.ByName[NLMISC::toLowerAscii(nodeName(node))].push_back(node);
		uint32 handle;
		if (nodeHandle(node, handle) && !index.ByHandle.count(handle))
			index.ByHandle[handle] = node;
	}
	return index;
}

/// How the rule maps a stored path, for the error texts
std::string ruleText()
{
	const std::string &root = DBPATH::defaultRoot();
	return "the drive and the first folder 'graphics' (or 'database') of the stored path are dropped and the rest is looked up "
	       "without case in the graphics folder"
	    + (root.empty() ? std::string(" (none was given)") : " '" + root + "'") + ", a prefix given by --path-alias first";
}

} /* anonymous namespace */

bool findSource(CSceneClass *xrefObj, SSource &out, std::string &error)
{
	out = SSource();
	const CXRefObject *xref = dynamic_cast<const CXRefObject *>(xrefObj);
	if (!xref)
	{
		error = isXRefObject(xrefObj) ? "the XRef object is of a class the library does not read" : "the object is no XRef object";
		return false;
	}
	if (!xref->valid())
	{
		error = "the XRef object is not read: " + xref->layoutError();
		return false;
	}
	out.StoredFile = xref->fileName();
	out.ObjectName = xref->objectName();
	out.Handle = xref->sourceHandle();
	const std::string names = "the XRef object shows the node '" + out.ObjectName + "' of '" + out.StoredFile + "'";
	if (!DBPATH::resolve(out.StoredFile, out.Path))
	{
		error = names + ", and that file is not found: " + ruleText()
		    + ". Give the graphics folder the scene was made against, or make the XRef point at a file of it in the modelling program";
		return false;
	}
	PMAXLOAD::SLoadedMax *lm = PMAXLOAD::loadMaxFileCached(out.Path);
	if (!lm || !lm->Scene)
	{
		error = names + ", found as '" + out.Path + "', which does not load as a scene";
		return false;
	}
	// The modelling program shows the object as it is at the time of this file; the tools read the other file at the time
	// it was saved at (CScene::fileTime): the same time only where both files were saved at it. A scene given a frame to be
	// read at gives the other file the same frame (in the frames of that file), so that both are read at it
	uint32 givenFrame = 0;
	if (xrefObj->givenFrame(givenFrame))
	{
		std::string why;
		if (!lm->Scene->setGivenFrame(givenFrame, why))
		{
			error = names + ", found as '" + out.Path + "', which is not read at the given frame: " + why;
			return false;
		}
	}
	else
	{
		lm->Scene->clearGivenFrame();
		sint32 here = 0, there = 0;
		std::string whyHere, whyThere;
		// (a file that does not store its time reads what does not depend on it, and refuses the rest: EValueAtTime)
		const bool hereKnown = xrefObj->fileTime(here, whyHere), thereKnown = lm->Scene->fileTime(there, whyThere);
		if (hereKnown && thereKnown && here != there)
		{
			error = names + ", found as '" + out.Path + "', which was saved at " + lm->Scene->timeText(there) + ", while this file was saved at "
			    + xrefObj->timeText(here)
			    + ": the modelling program shows the object at the time of this file, and the tools read the other file at its own. Save both "
			      "files at the same frame";
			return false;
		}
	}
	const SNodeIndex &index = nodeIndexOf(lm->Scene);
	std::map<std::string, std::vector<CNodeImpl *> >::const_iterator byName = index.ByName.find(NLMISC::toLowerAscii(out.ObjectName));
	const std::vector<CNodeImpl *> named = byName != index.ByName.end() ? byName->second : std::vector<CNodeImpl *>();
	std::map<uint32, CNodeImpl *>::const_iterator handleIt = out.Handle ? index.ByHandle.find(out.Handle) : index.ByHandle.end();
	CNodeImpl *byHandle = handleIt != index.ByHandle.end() ? handleIt->second : NULL;
	if (named.empty())
	{
		error = names + ", found as '" + out.Path + "', which has no node of that name (names compared without case)";
		return false;
	}
	if (named.size() > 1)
	{
		for (size_t i = 0; i < named.size() && !out.Node; ++i)
			if (named[i] == byHandle)
				out.Node = byHandle;
		if (!out.Node && out.Handle)
		{
			error = names + ", found as '" + out.Path + "', which has " + NLMISC::toString((uint)named.size())
			    + " nodes of that name (names compared without case), and the handle " + NLMISC::toString(out.Handle)
			    + " the record holds is that of none of them: the modelling program shows an XRef object only where the name and the "
			      "handle are those of one node, so it shows none here either. Make the XRef again in the modelling program";
			return false;
		}
		if (!out.Node)
		{
			// the rule the reference shows (xref_resolve.h): the first of them in the file's storage order
			out.Node = named[0];
			out.Warning = names + ", found as '" + out.Path + "', which has " + NLMISC::toString((uint)named.size())
			    + " nodes of that name (names compared without case) and the record holds no handle: the first of them in the "
			      "file is taken, as the export plugin takes it. Rename the nodes of that file apart";
		}
	}
	else
	{
		out.Node = named[0];
		if (out.Handle && byHandle != out.Node)
		{
			error = names + ", found as '" + out.Path + "', and holds the handle " + NLMISC::toString(out.Handle) + ", which is "
			    + (byHandle ? "that of the node '" + nodeName(byHandle) + "'" : std::string("the handle of no node")) + " of that file: "
			    + "the modelling program shows an XRef object only where the name and the handle are those of one node, so it shows "
			      "none here either. Make the XRef again in the modelling program";
			out.Node = NULL;
			return false;
		}
	}
	out.Object = dynamic_cast<CSceneClass *>(out.Node->getReference(1));
	if (!out.Object)
	{
		error = names + ", found as '" + out.Path + "', and that node has no object";
		out.Node = NULL;
		return false;
	}
	return true;
}

CSceneClass *resolveXRefObject(CSceneClass *xrefObj)
{
	SSource source;
	std::string error;
	return findSource(xrefObj, source, error) ? source.Object : NULL;
}

CSceneClass *baseObjectOfObj(CSceneClass *obj, std::vector<CSceneClass *> *mods)
{
	std::set<CSceneClass *> seen;
	while (obj && seen.insert(obj).second)
	{
		if (isXRefObject(obj))
		{
			CSceneClass *source = resolveXRefObject(obj);
			if (!source)
				return obj; // not resolved: the XRef object, for the caller to tell apart (unresolvedXRefOf says why)
			obj = source;
			continue;
		}
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj);
		if (!derived)
			break;
		for (uint i = 0; mods && i < derived->modifierCount(); ++i)
			mods->push_back(derived->modifier(i));
		CSceneClass *base = derived->baseObject();
		if (!base)
			break;
		obj = base;
	}
	return obj;
}

CSceneClass *baseObjectOf(INode &node)
{
	return baseObjectOfObj(dynamic_cast<CSceneClass *>(node.getReference(1)));
}

// the superclasses of the bases the walk to the geometry goes into
static const TSClassId SCLASS_GEOMETRY = 0x00000010;
static const TSClassId SCLASS_SHAPE_OBJECT = 0x00000040;

CSceneClass *geometryObjectOfObj(CSceneClass *obj, INode *owner, std::vector<CSceneClass *> *mods,
    std::vector<CStorageContainer *> *modApps, std::vector<INode *> *modNodes)
{
	// Deep OSM chains exist in the corpus (cococlaw LOD: 20+ nested OSM Derived wrappers
	// before the Editable Mesh). Guard must clear that depth; a seen-set breaks pure cycles.
	int guard = 256;
	std::set<CSceneClass *> seen;
	while (obj && guard-- > 0)
	{
		if (!seen.insert(obj).second)
			break; // cycle
		if (isXRefObject(obj))
		{
			// the object of the source node, evaluated through its own stack: its modifiers and their node follow
			SSource source;
			std::string error;
			if (!findSource(obj, source, error))
				return obj; // not resolved: the XRef object (unresolvedXRefOf says why)
			obj = source.Object;
			owner = source.Node;
			continue;
		}
		CDerivedObject *d = dynamic_cast<CDerivedObject *>(obj);
		if (!d) break;
		for (uint i = 0; i < d->modifierCount(); ++i)
		{
			if (mods) mods->push_back(d->modifier(i));
			if (modApps) modApps->push_back(d->modApp(i));
			if (modNodes) modNodes->push_back(owner);
		}
		// This walk only descends into GeomObject / Shape / nested-wrapper / XRef bases; a
		// Helper or Camera base (the corpus "MO" wrapper class) stops it and returns the
		// wrapper — the historical allow-list behavior, which mesh consumers rely on.
		CSceneClass *base = d->baseObject();
		if (!base) break;
		TSClassId scid = base->classDesc()->superClassId();
		if (scid != SCLASS_GEOMETRY && scid != SCLASS_SHAPE_OBJECT
		    && !dynamic_cast<CDerivedObject *>(base)
		    && !isXRefObject(base))
			break;
		obj = base;
	}
	return obj;
}

bool xrefSourcesOf(INode &node, std::vector<SSource> &sources, std::string &error)
{
	sources.clear();
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node.getReference(1));
	std::set<CSceneClass *> seen;
	while (obj)
	{
		if (!seen.insert(obj).second)
		{
			error = "node '" + ucstring(node.userName()).toUtf8() + "': its object comes back to itself through the XRef objects";
			for (size_t i = 0; i < sources.size(); ++i)
				error += std::string(i ? "," : "") + " '" + sources[i].StoredFile + "' (node '" + sources[i].ObjectName + "')";
			error += ": the modelling program cannot show it either. Make the XRef point at another node";
			return false;
		}
		if (isXRefObject(obj))
		{
			SSource source;
			std::string why;
			if (!findSource(obj, source, why))
			{
				error = "node '" + ucstring(node.userName()).toUtf8() + "': " + why;
				return false;
			}
			sources.push_back(source);
			obj = source.Object;
			continue;
		}
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj);
		if (!derived)
			break;
		obj = derived->baseObject();
	}
	return true;
}

bool unresolvedXRefOf(INode &node, std::string &error)
{
	std::vector<SSource> sources;
	return !xrefSourcesOf(node, sources, error);
}

bool checkXRefsOf(INode &node, std::string &error, std::vector<std::string> &warnings)
{
	std::vector<SSource> sources;
	if (!xrefSourcesOf(node, sources, error))
		return false;
	for (size_t i = 0; i < sources.size(); ++i)
		if (!sources[i].Warning.empty())
			warnings.push_back("node '" + ucstring(node.userName()).toUtf8() + "': " + sources[i].Warning);
	return true;
}

} /* namespace XREFRESOLVE */

/* end of file */
