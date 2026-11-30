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

#include <nel/misc/mutex.h>

// Project includes
#include "scene_class_registry.h"
#include "builtin/builtin.h"
#include "update1/update1.h"
#include "epoly/epoly.h"
#include "biped/biped.h"
#include "nelpatch/nelpatch.h"

namespace PIPELINE {
namespace MAX {

namespace {

// The first use may come from two threads at once (two documents loaded in threads of their own): the
// registry is filled under the lock and published only when every class is in it. The mutex is a
// namespace-scope object, constructed before main, so it exists before any thread asks.
NLMISC::CMutex s_RegistryMutex;
CSceneClassRegistry *s_Registry = nullptr;

} /* anonymous namespace */

CSceneClassRegistry *fullSceneClassRegistry()
{
	NLMISC::CAutoMutex<NLMISC::CMutex> lock(s_RegistryMutex);
	if (!s_Registry)
	{
		CSceneClassRegistry *registry = new CSceneClassRegistry();
		BUILTIN::CBuiltin::registerClasses(registry);
		UPDATE1::CUpdate1::registerClasses(registry);
		EPOLY::CEPoly::registerClasses(registry);
		BIPED::CBiped::registerClasses(registry);
		NELPATCH::CNelPatch::registerClasses(registry);
		s_Registry = registry;
	}
	return s_Registry;
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
