/**
 * \file zone_view.h
 * \brief The zones of a scene in the view: the zone CLandscape draws, and a mesh of its patches for picking.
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

#ifndef NL_MATERIAL_EDITOR_VIEWPORT_ZONE_VIEW_H
#define NL_MATERIAL_EDITOR_VIEWPORT_ZONE_VIEW_H

#include <nel/misc/smart_ptr.h>
#include <nel/misc/types_nl.h>
#include <nel/3d/material.h>
#include <nel/3d/shape.h>
#include <nel/3d/zone.h>

#include <vector>

/// The zone of the view: CZone::build of the patches of a document's zone under the view's own zone id, their
/// bindings within the zone moved to that id (each zone of the view needs an id of its own; the document's are
/// the export's, 0 for every ligo brick).
void buildViewZone(const std::vector<NL3D::CPatchInfo> &patches, sint32 exportId, uint16 viewId, NL3D::CZone &zone);

/// A mesh of the patches, a quad of two triangles per tile of each patch on its Bezier surface (the landscape's
/// tessellation and tile noise left out), one material, its UVs a unit per patch: what the view picks the
/// landscape with, and shows in place of it when the tile bank is not found.
NLMISC::CSmartPtr<NL3D::IShape> buildZoneMesh(const std::vector<NL3D::CPatchInfo> &patches, const NL3D::CMaterial &material);

#endif // NL_MATERIAL_EDITOR_VIEWPORT_ZONE_VIEW_H
