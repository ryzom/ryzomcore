/**
 * \file material_scene.h
 * \brief The material scene objects a node's shape build reads, in build order: the node
 * material, or the compacted sub-materials of its Multi/Sub-Object. A tool that keeps the scene
 * open maps every built NL3D material back to the object it came from with this list; the
 * material build uses the same rule (its own copy in material_build.cpp until the two are joined).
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

#ifndef PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_SCENE_H
#define PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_SCENE_H

#include <nel/misc/types_nl.h>

#include <vector>

#include "scene_lib.h"

namespace MATSCENE {

using namespace SCENELIB;

/// One material of a node's build, in the order of the build (material index k of the mesh build).
struct SSceneMaterial
{
	/// The material scene object the build reads for this index. NULL for the lighted "Default"
	/// material the build adds for a node without a material.
	CSceneClass *Material;
	/// The Multi/Sub-Object that holds Material as a sub-material; NULL when Material is the node
	/// material itself (also for a Multi/Sub-Object without usable sub-materials, which the build
	/// then builds as one material).
	CSceneClass *Multi;
	/// The slot of Material in Multi, counted from 0 (slot n is reference n + 1 of the Multi). -1
	/// when Multi is NULL. Slots are not build indices: empty slots are skipped by the build.
	sint Slot;

	SSceneMaterial()
	    : Material(nullptr)
	    , Multi(nullptr)
	    , Slot(-1)
	{
	}
};

/// Is this scene object a Multi/Sub-Object material?
bool isMultiMaterial(CSceneClass *mtl);

/// The sub-materials of a Multi/Sub-Object as the build uses them: the references from slot 0 on
/// that are materials (superclass 0xc00), until the sub-material count stored in the Multi (chunk
/// 0x4002) is reached. When slots is not NULL it receives the slot of each sub-material. Returns
/// the stored count, which is larger than subs.size() when slots are empty or not materials.
uint compactSubMaterials(CSceneClass *multi, std::vector<CSceneClass *> &subs, std::vector<sint> *slots);

/// The materials of a node in build order: the compacted sub-materials when the node material is
/// a Multi/Sub-Object with at least one, else the node material. Empty for a node without a
/// material (the build then adds one "Default" material, which has no scene object).
void nodeSceneMaterials(INode &node, std::vector<SSceneMaterial> &out);

} /* namespace MATSCENE */

#endif /* PIPELINE_MAX_EXPORT_SHAPE_MATERIAL_SCENE_H */

/* end of file */
