/**
 * \file physique_skin.h
 * \brief Decode Physique and Skin per-node vertex weights into NeL CMeshBuild
 * skinning fields — the headless counterpart of CExportNel::buildSkinning for the Physique
 * path (plugin_max/nel_mesh_lib/export_skinning.cpp). Format: max_geometry_formats.md Part M;
 * design doc §10z-quat / §10z-six.
 *
 * Scope (2026-07-09 production path):
 *  - Physique mod-app 0x2500 → 0x2512 → 0x2504 → N × (0x2506 → 0x0989) per-vertex records.
 *  - A record names links of the modifier's link tree by their number (negative for a rigid link, positive for a
 *    deformable one). A link deforms by the joint it starts at, which is the one its parent link ends at in that tree,
 *    whatever node the end of the link hangs below in the scene. A link can have no bone: the vertices on it are
 *    deformed by their other links.
 *  - Skeleton bone-id map = scene-tree walk from the skeleton root (first resolvable bone's
 *    top-level ancestor), matching the reference's buildSkeletonShape mapId order via
 *    orderedChildrenOf.
 *  - The weights of a vertex of several links divided by their sum, as the program's Physique interface gives
 *    them; then the top-4 highest weights, normalize by sum — same as the reference.
 *  - Vertices that resolve to no valid skeleton bone fall back to skeleton root weight 1.0
 *    (covers the ConvertToRigid root-link promotion class approximately; see Part M §M.3).
 *
 * Skin: the bone table on the modifier and the per-vertex records of the per-node data (see
 * decodeSkinWeights in the source); a node with both modifiers exports through the Skin, as the
 * reference does. Its errors fail the node instead of the root fallback.
 * \author Jan Boon (Kaetemi)
 * \author Grok 4.5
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_PHYSIQUE_SKIN_H
#define PIPELINE_MAX_EXPORT_COMMON_PHYSIQUE_SKIN_H

#include <nel/misc/types_nl.h>
#include <nel/misc/class_id.h>
#include <nel/3d/mesh.h>

#include <map>
#include <string>
#include <vector>

#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/storage_object.h"

namespace PHYSIQUESKIN {

// Physique = (0x100, 0) with SuperClassId 0x810 (object-space modifier); the class id alone is shared
// with three classes of other superclasses. Skin = (0x0095c723, 0x00015666), SuperClassId 0x810.
extern const NLMISC::CClassId CLASSID_PHYSIQUE;
extern const NLMISC::CClassId CLASSID_SKIN;
const PIPELINE::MAX::TSClassId SCLASS_OSMODIFIER = 0x00000810;

bool isPhysiqueModifier(PIPELINE::MAX::CSceneClass *mod);
bool isSkinModifier(PIPELINE::MAX::CSceneClass *mod);

/// Whether the modifiers of a node (those baseObjectOf gives) skin its mesh: a Skin or a Physique modifier, the two
/// applyPhysiqueSkinning decodes. The one rule the shape build, the converter and the editor's view ask of a node,
/// and of the node with a LOD list for the basis of its LOD nodes (MESHBUILD::lodNodeBasis).
bool hasSkinModifier(const std::vector<PIPELINE::MAX::CSceneClass *> &mods);

/// One resolved per-bone influence on a vertex (pre top-4 / normalize).
struct SBoneWeight
{
	PIPELINE::MAX::BUILTIN::INode *Bone; ///< NULL for a Physique link without a bone, which is left out
	float Weight;
};

/// A link of a Physique modifier without a bone that vertices are weighted on: it starts at a joint the file stores no node
/// for (see SPhysiqueLink in the source).
struct SPhysiqueBonelessLink
{
	uint Link; ///< its number in the link tree
	PIPELINE::MAX::BUILTIN::INode *End; ///< the node its slot refers to, or NULL
	uint Vertices; ///< the vertices weighted on it
};

/// Decode Physique mod-app 0x2500 payload into per-vertex bone weights (mesh vertex order).
/// `mod` is the Physique scene object (for its reference bone table); `modApp` is the per-node
/// 0x2500 container on the OSM Derived wrapper. Returns false if the payload is unreadable.
/// Vertices that cannot resolve any bone get an empty list (caller may assign root fallback).
/// `weightless` (optional) receives the vertices blended between several links that all weigh 0: they get an empty
/// list too (the export plugin divides their weights by a sum of 0). `bonelessLinks` (optional) receives the links
/// without a bone the vertices are weighted on; the weight of such a link is in the list of the vertex with a NULL bone, as
/// the weights of the other links are divided by a sum it counts in.
// clang-format off
bool decodePhysiqueWeights(PIPELINE::MAX::CSceneClass *mod,
                           PIPELINE::MAX::CStorageContainer *modApp,
                           std::vector<std::vector<SBoneWeight> > &outVertWeights,
                           std::string *err = nullptr,
                           std::vector<uint> *weightless = nullptr,
                           std::vector<SPhysiqueBonelessLink> *bonelessLinks = nullptr);
// clang-format on

/// Walk the skeleton tree rooted at `root` (scene-order children) into a bone-id map + name list,
/// matching the reference's buildSkeletonShape mapId convention (duplicate names get "_Second").
void buildSkeletonBoneMap(PIPELINE::MAX::BUILTIN::INode *root,
                          PIPELINE::MAX::CSceneClassContainer *ssc,
                          std::map<PIPELINE::MAX::BUILTIN::INode *, sint32> &mapId,
                          std::vector<std::string> &bonesNames);

/// Climb to the top-level skeleton root (child of the scene root) from any bone node.
PIPELINE::MAX::BUILTIN::INode *skeletonRootOf(PIPELINE::MAX::BUILTIN::INode *bone);

/// Full Skin or Physique -> CMeshBuild.SkinWeights + BonesNames. Looks for a Skin, then a Physique on the
/// node (via the supplied mods/modApps parallel arrays from baseObjectOf). `ssc` is needed for
/// orderedChildrenOf during the skeleton walk. On success, `buildMesh.SkinWeights` has one entry
/// per vertex (same count as buildMesh.Vertices) and `BonesNames` is the full skeleton bone list
/// (mesh build later remaps to the used subset). Returns false with a reason in `err` when the
/// decode cannot produce usable weights (caller should skip the node). `boneNodesOut`
/// (optional) receives the scene nodes behind BonesNames by bone id — exact duplicate-name-safe
/// resolution for consumers that need the joints as nodes (glTF skins).
bool applyPhysiqueSkinning(NL3D::CMesh::CMeshBuild &buildMesh,
                           PIPELINE::MAX::BUILTIN::INode &node,
                           const std::vector<PIPELINE::MAX::CSceneClass *> &mods,
                           const std::vector<PIPELINE::MAX::CStorageContainer *> &modApps,
                           PIPELINE::MAX::CSceneClassContainer *ssc,
                           std::string *err = nullptr,
                           std::vector<PIPELINE::MAX::BUILTIN::INode *> *boneNodesOut = nullptr);

} /* namespace PHYSIQUESKIN */

#endif /* PIPELINE_MAX_EXPORT_COMMON_PHYSIQUE_SKIN_H */

/* end of file */
