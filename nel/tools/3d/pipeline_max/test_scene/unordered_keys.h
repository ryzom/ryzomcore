/**
 * \file unordered_keys.h
 * \brief Key controllers the library does not evaluate, for the tests
 * \date 2026-12-22
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
 * The tests of what the tools do with a value they do not read at a time make one from a test scene: the library
 * evaluates every controller of the test scenes at every time.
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

#ifndef PIPELINE_TEST_UNORDERED_KEYS_H
#define PIPELINE_TEST_UNORDERED_KEYS_H
#include <nel/misc/types_nl.h>

// STL includes
#include <algorithm>

// Project includes
#include "../builtin/control_keyframer.h"
#include "../scene.h"
#include "../storage_object.h"

namespace PIPELINE_TEST {

/// Exchanges the times of the first two keys of every key controller of a scene that has two: keys that are not in the order
/// of their times are not evaluated at any time (CControlKeyFramerBase::keysValueAt). The value the file stores of the
/// controller stays, and is read over its interval: a test scene saved at frame 0 is read as before at frame 0. Returns
/// how many controllers were changed.
inline uint unorderKeys(PIPELINE::MAX::CScene *scene)
{
	using namespace PIPELINE::MAX;
	uint changed = 0;
	CSceneClassContainer *container = scene->container();
	for (uint32 i = 0; i < container->storageObjectCount(); ++i)
	{
		BUILTIN::CControlKeyFramerBase *controller = dynamic_cast<BUILTIN::CControlKeyFramerBase *>(container->getByStorageIndex(i));
		if (!controller || controller->keyCount() < 2) continue;
		const CStorageContainer::TStorageObjectContainer &chunks = controller->claimedChunks();
		for (CStorageContainer::TStorageObjectConstIt it = chunks.begin(); it != chunks.end(); ++it)
		{
			// the key tables of the typed controllers
			CStorageRaw *table = it->first >= 0x2511 && it->first <= 0x2528 ? dynamic_cast<CStorageRaw *>(it->second) : nullptr;
			if (!table) continue;
			const size_t keySize = table->Value.size() / controller->keyCount();
			for (size_t b = 0; b < 4; ++b)
				std::swap(table->Value[b], table->Value[keySize + b]);
			++changed;
		}
	}
	return changed;
}

} /* namespace PIPELINE_TEST */

#endif /* #ifndef PIPELINE_TEST_UNORDERED_KEYS_H */

/* end of file */
