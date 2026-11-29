/**
 * \file material_scene.cpp
 * \brief See material_scene.h.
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
#include "material_scene.h"

#include <cstring>

#include "../pipeline_max/builtin/reference_maker.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace MATSCENE {

bool isMultiMaterial(CSceneClass *mtl)
{
	return mtl && mtl->classDesc()->classId() == CLASSID_MULTI_MTL;
}

uint compactSubMaterials(CSceneClass *multi, std::vector<CSceneClass *> &subs, std::vector<sint> *slots)
{
	// The rule of the material build (material_build.cpp getSubMaterials): reference 0 of a
	// Multi/Sub-Object is its ParamBlock2, references 1..N its sub-materials.
	subs.clear();
	if (slots)
		slots->clear();
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(multi);
	if (!rm)
		return 0;
	uint count = 0;
	CStorageRaw *raw = findRawChunk(multi, 0x4002);
	if (raw && raw->Value.size() >= 4)
	{
		uint32 n;
		memcpy(&n, nlVectorData(raw->Value), 4);
		count = n;
	}
	for (uint i = 1; i < rm->nbReferences() && subs.size() < count; ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		TSClassId scid = r ? r->classDesc()->superClassId() : 0;
		if (r && scid == 0xc00)
		{
			subs.push_back(r);
			if (slots)
				slots->push_back((sint)i - 1);
		}
	}
	return count;
}

void nodeSceneMaterials(INode &node, std::vector<SSceneMaterial> &out)
{
	out.clear();
	CSceneClass *mtl = materialOf(node);
	if (!mtl)
		return;
	if (isMultiMaterial(mtl))
	{
		std::vector<CSceneClass *> subs;
		std::vector<sint> slots;
		compactSubMaterials(mtl, subs, &slots);
		if (!subs.empty())
		{
			out.resize(subs.size());
			for (uint i = 0; i < subs.size(); ++i)
			{
				out[i].Material = subs[i];
				out[i].Multi = mtl;
				out[i].Slot = slots[i];
			}
			return;
		}
	}
	// A single material, or a Multi/Sub-Object without usable sub-materials, which the build
	// builds as one material.
	out.resize(1);
	out[0].Material = mtl;
}

} /* namespace MATSCENE */

/* end of file */
