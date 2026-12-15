/**
 * \file time_census.cpp
 * \brief --time-census: the time a file was saved at, and every controller with keys a node of it reaches, by what of
 * the node it drives (its transform, its object, a modifier, its visibility, its material, a map placement), with
 * whether the value it stores holds at the time of the file. One line per controller; time_census.py adds them up over
 * a folder.
 * \author Jan Boon (Kaetemi)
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

#include <nel/misc/types_nl.h>
#include <nel/misc/ucstring.h>

#include <iostream>
#include <set>
#include <string>

#include "../pipeline_max_export_common/max_load.h"
#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/control_on_off.h"
#include "../pipeline_max/builtin/control_transform.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/std_uv_gen.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

std::string classNameOf(const CSceneClass *c)
{
	return ucstring(c->classDesc()->displayName()).toUtf8();
}

struct SWalk
{
	std::string Node;
	sint32 Ticks;
	bool TimeKnown;
	std::set<const CSceneClass *> Seen;
};

void walk(SWalk &w, CSceneClass *obj, const std::string &kind)
{
	if (!obj || !w.Seen.insert(obj).second)
		return;
	// another node (the target of a Look At, a bone): its own lines
	if (dynamic_cast<INode *>(obj))
		return;
	if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(obj))
	{
		if (kf->hasKeyTable() && kf->keyCount() > 0)
		{
			sint32 start = 0, end = 0;
			const bool interval = kf->storedInterval(start, end);
			const bool holds = interval && w.TimeKnown && start <= w.Ticks && w.Ticks <= end;
			std::cout << "KEYED\t" << kind << "\t" << classNameOf(obj) << "\t" << (holds ? "holds" : "stale") << "\t" << w.Node << "\n";
		}
	}
	else if (COnOffController *onOff = dynamic_cast<COnOffController *>(obj))
	{
		if (onOff->keyCount() > 0)
			std::cout << "KEYED\t" << kind << "\tOn/Off\ttoggles\t" << w.Node << "\n";
	}
	if (CControlPRS *prs = dynamic_cast<CControlPRS *>(obj))
	{
		walk(w, dynamic_cast<CSceneClass *>(prs->positionController()), kind + " position");
		walk(w, dynamic_cast<CSceneClass *>(prs->rotationController()), kind + " rotation");
		walk(w, dynamic_cast<CSceneClass *>(prs->scaleController()), kind + " scale");
	}
	else if (CControlLookAt *la = dynamic_cast<CControlLookAt *>(obj))
	{
		walk(w, dynamic_cast<CSceneClass *>(la->positionController()), kind + " position");
		walk(w, dynamic_cast<CSceneClass *>(la->rollController()), kind + " roll");
		walk(w, dynamic_cast<CSceneClass *>(la->scaleController()), kind + " scale");
	}
	else if (CDerivedObject *derived = dynamic_cast<CDerivedObject *>(obj))
	{
		for (uint m = 0; m < derived->modifierCount(); ++m)
			walk(w, derived->modifier(m), "modifier " + (derived->modifier(m) ? classNameOf(derived->modifier(m)) : std::string("?")));
		CSceneClass *base = derived->baseObject();
		if (base)
			walk(w, base, (dynamic_cast<CDerivedObject *>(base) ? kind : "object " + classNameOf(base)));
	}
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(obj);
	for (uint r = 0; rm && r < rm->nbReferences(); ++r)
	{
		CSceneClass *ref = dynamic_cast<CSceneClass *>(rm->getReference(r));
		walk(w, ref, dynamic_cast<CStdUVGen *>(ref) ? std::string("map placement") : kind);
	}
}

} /* anonymous namespace */

int timeCensus(const std::string &maxFile)
{
	PMAXLOAD::SLoadedMax lm;
	if (!PMAXLOAD::loadMaxFile(maxFile, lm))
	{
		std::cout << "FAIL time-census: the file does not load\n";
		return 1;
	}
	SWalk w;
	std::string why;
	w.Ticks = 0;
	w.TimeKnown = lm.Scene->fileTime(w.Ticks, why);
	if (w.TimeKnown)
		std::cout << "TIME\t" << w.Ticks << "\t" << lm.Scene->frameRate() << "\n";
	else
		std::cout << "TIME\tunknown\t" << why << "\n";
	CSceneClassContainer *container = lm.Scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(container->getByStorageIndex(i));
		if (!node)
			continue;
		w.Node = ucstring(node->userName()).toUtf8();
		w.Seen.clear();
		walk(w, dynamic_cast<CSceneClass *>(node->getReference(0)), "transform");
		CSceneClass *object = dynamic_cast<CSceneClass *>(node->getReference(1));
		walk(w, object, object && !dynamic_cast<CDerivedObject *>(object) ? "object " + classNameOf(object) : std::string("object"));
		walk(w, dynamic_cast<CSceneClass *>(node->getReference(2)), "visibility");
		walk(w, dynamic_cast<CSceneClass *>(node->material()), "material");
	}
	PMAXLOAD::freeLoadedMax(lm);
	return 0;
}

/* end of file */
