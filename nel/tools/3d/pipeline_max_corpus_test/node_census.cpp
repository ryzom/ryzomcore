/**
 * \file node_census.cpp
 * \brief --node-census: one line per node of a .max file with what the exports read of a node to choose it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * One line per node, in the order of the scene container, tab separated:
 *
 *   N <index> <name> flag=<0|1> chunk=<0|1> hidden=<0|1> cat=<category|none> base=<class id> <class name>
 *     mods=<class id> <class name>;... xref=<0|1> swt=<value|->
 *
 * flag: the frozen bit (0x00200000) of the flags the parent chunk stores; chunk: whether the node stores an orphaned
 * chunk 0x0976 (with its size when it is not empty: chunk=1:<size>); hidden: CNodeImpl::isHidden; cat: the category of
 * the object (CNodeImpl::objectCategory); base: the object of the node through the modifier wrappers; mods: the
 * modifiers of every wrapper from the node's reference down to the base object, each wrapper's in its own order; xref:
 * CNodeImpl::showsXRefObject; swt: the skeleton weight entry of the node's application data. The lines are counted over
 * a corpus by a driver.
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
#include <set>
#include <string>

#include <nel/misc/common.h>
#include <nel/misc/ucstring.h>

#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max_export_common/appdata_util.h"
#include "../pipeline_max_export_common/export_ids.h"
#include "../pipeline_max_export_common/max_load.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

std::string classText(const CSceneClass *sc)
{
	return sc->classDesc()->classId().toString() + " " + sc->className();
}

} /* anonymous namespace */

int nodeCensus(const std::string &maxFile)
{
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(maxFile, lm))
	{
		std::cout << "FAIL node-census: the file does not load\n";
		return 1;
	}
	CSceneClassContainer *ssc = lm.Scene->container();
	uint index = 0;
	for (CStorageContainer::TStorageObjectConstIt it = ssc->chunks().begin(); it != ssc->chunks().end(); ++it, ++index)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (!node)
			continue;
		std::string chunk = "0";
		const CStorageContainer::TStorageObjectContainer &orphans = node->orphanedChunks();
		for (CStorageContainer::TStorageObjectConstIt c = orphans.begin(); c != orphans.end(); ++c)
		{
			if (c->first != 0x0976)
				continue;
			const CStorageRaw *raw = dynamic_cast<const CStorageRaw *>(c->second);
			chunk = (raw && raw->Value.empty()) ? "1" : ("1:" + NLMISC::toString(raw ? (uint)raw->Value.size() : 0u) + (raw ? "" : "c"));
			break;
		}
		uint32 category = 0;
		const bool hasCategory = node->objectCategory(category);
		std::string mods;
		std::string base = "none";
		const CSceneClass *object = dynamic_cast<const CSceneClass *>(node->getReference(1));
		std::set<const CSceneClass *> seen;
		while (object && seen.insert(object).second)
		{
			const CDerivedObject *derived = dynamic_cast<const CDerivedObject *>(object);
			if (!derived)
			{
				base = classText(object);
				break;
			}
			for (uint i = 0; i < derived->modifierCount(); ++i)
			{
				const CSceneClass *mod = derived->modifier(i);
				if (!mods.empty())
					mods += ";";
				mods += mod ? classText(mod) : std::string("null");
			}
			object = derived->baseObject();
		}
		std::string swt;
		if (!APPDATA::getScriptAppData(node, NEL3D_APPDATA_EXPORT_SWT, swt))
			swt = "-";
		std::cout << "N\t" << index << "\t" << ucstring(node->userName()).toUtf8()
		          << "\tflag=" << (((node->parentFlags() & 0x00200000) != 0) ? 1 : 0)
		          << "\tchunk=" << chunk
		          << "\thidden=" << (node->isHidden() ? 1 : 0)
		          << "\tcat=" << (hasCategory ? NLMISC::toString("0x%x", category) : std::string("none"))
		          << "\tbase=" << base
		          << "\tmods=" << mods
		          << "\txref=" << (node->showsXRefObject() ? 1 : 0)
		          << "\tswt=" << swt << "\n";
	}
	PMAXLOAD::freeLoadedMax(lm);
	return 0;
}

/* end of file */
