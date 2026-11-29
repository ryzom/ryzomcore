/**
 * \file full_registry.h
 * \brief fullSceneClassRegistry
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The class registry with every class this library types.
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

#ifndef PIPELINE_FULL_REGISTRY_H
#define PIPELINE_FULL_REGISTRY_H
#include <nel/misc/types_nl.h>

namespace PIPELINE {
namespace MAX {

class CSceneClassRegistry;

/// The registry of every class of the library (builtin, update1, epoly, biped, nelpatch), made
/// on the first call and kept for the process. Chunks of unregistered classes parse as raw
/// containers, so this full set is the default for every tool.
CSceneClassRegistry *fullSceneClassRegistry();

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* PIPELINE_FULL_REGISTRY_H */

/* end of file */
