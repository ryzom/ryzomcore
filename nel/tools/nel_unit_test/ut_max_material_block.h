/**
 * \file ut_max_material_block.h
 * \brief A copy of a .max file whose NeL Materials do not hold a block of the NeL Material definition the file stores,
 * for the tests of what the readers do with materials whose stored data does not match that definition.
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

#ifndef NL_UT_MAX_MATERIAL_BLOCK_H
#define NL_UT_MAX_MATERIAL_BLOCK_H

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>

#include <string>

#include "../3d/pipeline_max/config.h"
#include "../3d/pipeline_max/max_document.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/builtin/nel_mtl.h"

namespace NLUTPIPELINE {

/// Saves a copy of a .max file whose NeL Materials hold nothing at the reference of the block of the given name of the
/// NeL Material definition the file stores, as a file whose materials were saved without that block (a file of the
/// graphics folder of an older time had its materials without the block 'slot6' at reference 9): their stored data
/// does not match the definition, and the readers do not read their values. The number of materials changed in
/// changed. False with the reason.
inline bool materialsWithoutBlockCopy(const std::string &source, const std::string &target, const std::string &block, uint &changed, std::string &why)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	changed = 0;
	CMaxDocument document;
	if (!document.load(source, why, true))
		return false;
	SScriptClassDef definition;
	if (!document.config() || !CNelMaterial::definition(*document.config(), definition, why))
	{
		why = source + " stores no NeL Material definition: " + why;
		return false;
	}
	const sint32 b = definition.findBlock(block);
	if (b < 0 || definition.Blocks[b].RefIndex < 0)
	{
		why = "the NeL Material definition of " + source + " has no block '" + block + "'";
		return false;
	}
	const uint reference = (uint)definition.Blocks[b].RefIndex;
	CSceneClassContainer *container = document.scene()->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNelMaterial *material = dynamic_cast<CNelMaterial *>(it->second);
		if (material && reference < material->nbReferences() && material->getReference(reference))
		{
			material->setReference(reference, NULL);
			++changed;
		}
	}
	CMaxDocument::SSaveOptions options;
	options.KeepBackup = false;
	return document.saveCopy(target, why, options);
}

} /* namespace NLUTPIPELINE */

#endif /* NL_UT_MAX_MATERIAL_BLOCK_H */

/* end of file */
