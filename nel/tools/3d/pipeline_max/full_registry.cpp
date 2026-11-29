/**
 * \file full_registry.cpp
 * \brief fullSceneClassRegistry
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "full_registry.h"

// Project includes
#include "scene_class_registry.h"
#include "builtin/builtin.h"
#include "update1/update1.h"
#include "epoly/epoly.h"
#include "biped/biped.h"
#include "nelpatch/nelpatch.h"

namespace PIPELINE {
namespace MAX {

CSceneClassRegistry *fullSceneClassRegistry()
{
	static CSceneClassRegistry *registry = nullptr;
	if (!registry)
	{
		registry = new CSceneClassRegistry();
		BUILTIN::CBuiltin::registerClasses(registry);
		UPDATE1::CUpdate1::registerClasses(registry);
		EPOLY::CEPoly::registerClasses(registry);
		BIPED::CBiped::registerClasses(registry);
		NELPATCH::CNelPatch::registerClasses(registry);
	}
	return registry;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
