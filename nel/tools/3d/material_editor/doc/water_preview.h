/**
 * \file water_preview.h
 * \brief The water shape of a node made again from the parameters of its NeL water material, so that
 * the view shows edits of a water material.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The shape process builds a water shape from the material object in the scene (its parameters by
 * their stored ids), not from the parameter set an editor holds. The editor keeps that build as the
 * document's shape and derives the shape the view shows from it: the geometry (the convex outline),
 * the placement and the distance stay as built, everything the material gives is set again from the
 * current parameters by the rules of the water build. The derivation of the unedited parameters with
 * the exporters' bare texture names is the built shape byte for byte (a test checks it on the water
 * files of the graphics checkout).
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

#ifndef NLMTLDOC_WATER_PREVIEW_H
#define NLMTLDOC_WATER_PREVIEW_H

#include <nel/misc/types_nl.h>
#include <nel/misc/smart_ptr.h>

#include <string>

#include "../../nel_material/material_build.h"
#include "../../nel_material/material_params.h"

namespace NL3D {
class CWaterShape;
class IShape;
}

namespace NLMTLDOC {

/**
 * The water shape of built with what params give: the environment maps above and under the water
 * (texture slots 1 and 3, each blended with slot 2 and 4 when those hold a texmap), the bump and the
 * displacement maps (slots 5 and 6) with their scales and speeds, the colour map (slot 7, when it
 * holds a texmap, whether the slot is enabled or not), the wave height factor and the pool. The files
 * are named by the resolver. False, with the reason, when the parameters give no water shape, as the
 * water build skips it (slots 1, 5 and 6 must be enabled and hold a bitmap or a multi bitmap, and
 * slot 7, when it is enabled and holds a texmap, a bitmap or a multi bitmap).
 */
bool rebuildWaterShape(const NL3D::CWaterShape &built, const NLMTL::CMaterialParams &params, const NLMTL::ITextureResolver &resolver,
    NLMISC::CSmartPtr<NL3D::IShape> &out, std::string &error);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_WATER_PREVIEW_H */

/* end of file */
