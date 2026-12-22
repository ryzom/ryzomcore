/**
 * \file scene_node.cpp
 * \brief See scene_node.h.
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

#include "scene_node.h"

#include <nel/misc/common.h>

#include <algorithm>

namespace NLMTLDOC {

bool nodeNameIsSkeletonRoot(const std::string &name)
{
	return NLMISC::toLower(name) == "bip01";
}

const char *sceneNodeKindName(TSceneNodeKind kind)
{
	switch (kind)
	{
	case SceneNodeMesh: return "mesh";
	case SceneNodePatch: return "patch";
	case SceneNodeShape: return "shape";
	case SceneNodeLight: return "light";
	case SceneNodeCamera: return "camera";
	case SceneNodeHelper: return "helper";
	case SceneNodeBone: return "bone";
	case SceneNodeParticles: return "particles";
	case SceneNodeTarget: return "target";
	case SceneNodeXRef: return "xref";
	case SceneNodeNelObject: return "nel_object";
	case SceneNodePlain: return "plain";
	default: return "other";
	}
}

std::vector<const char *> sceneExportNames(uint32 mask)
{
	static const struct
	{
		uint32 Flag;
		const char *Name;
	} s_Names[] = {
		{ ExportShape, "shape" },
		{ ExportLod, "lod" },
		{ ExportCollision, "collision" },
		{ ExportPacs, "pacs" },
		{ ExportAccelerator, "accelerator" },
		{ ExportLightmapLight, "lightmap_light" },
		{ ExportRealtimeLight, "realtime_light" },
		{ ExportSun, "sun" },
		{ ExportSkeleton, "skeleton" },
		{ ExportZone, "zone" },
		{ ExportParticles, "particles" },
		{ ExportFlaggedOff, "flagged_off" },
		{ ExportNoShape, "no_shape" },
		{ ExportInstanceGroup, "instance_group" },
	};
	std::vector<const char *> names;
	for (size_t i = 0; i < sizeof(s_Names) / sizeof(s_Names[0]); ++i)
		if (mask & s_Names[i].Flag)
			names.push_back(s_Names[i].Name);
	return names;
}

std::vector<TNodeId> SSceneNode::materials() const
{
	std::vector<TNodeId> result;
	if (Material != NoNode)
		result.push_back(Material);
	for (size_t i = 0; i < Primitives.size(); ++i)
		if (Primitives[i].Material != NoNode && std::find(result.begin(), result.end(), Primitives[i].Material) == result.end())
			result.push_back(Primitives[i].Material);
	return result;
}

bool SSceneNode::sameContent(const SSceneNode &o, QString *difference) const
{
	QString what;
	if (Id != o.Id)
		what = "id";
	else if (Parent != o.Parent)
		what = "parent";
	else if (Children != o.Children)
		what = "children";
	else if (Name != o.Name)
		what = "name";
	else if (Kind != o.Kind)
		what = "kind";
	else if (ClassName != o.ClassName)
		what = "class";
	else if (Hidden != o.Hidden)
		what = "hidden";
	else if (Export != o.Export || ExportText != o.ExportText)
		what = QString("export ('%1' / '%2')").arg(ExportText, o.ExportText);
	else if (LodOf != o.LodOf || Lod != o.Lod)
		what = "LOD";
	else if (InstanceGroup != o.InstanceGroup)
		what = "instance group";
	else if (Material != o.Material)
		what = "material";
	else if (Primitives != o.Primitives)
		what = "primitives";
	else if (TakesMaterial != o.TakesMaterial || MaterialUnavailable != o.MaterialUnavailable)
		what = "whether it takes a material";
	else if (ShapeProcess != o.ShapeProcess)
		what = "whether the shape process considers it";
	else if (Problem != o.Problem)
		what = QString("problem ('%1' / '%2')").arg(Problem, o.Problem);
	else if (FileLight != o.FileLight)
		what = "whether it is a light of the file";
	else if (HelperProblem != o.HelperProblem)
		what = QString("reason the view draws nothing for it ('%1' / '%2')").arg(HelperProblem, o.HelperProblem);
	else if (Helpers != o.Helpers || HelperProblems != o.HelperProblems)
		what = "markers the view draws on it";
	if (what.isEmpty())
		return true;
	if (difference)
		*difference = QString("node %1 '%2': the %3 differs").arg(Id).arg(Name, what);
	return false;
}

QString skippedNodeWords(const std::string &reason)
{
	if (reason == "mesh-eval")
		return "its mesh is not evaluated";
	if (reason == "skinned-physique")
		return "its skin cannot be read";
	if (reason == "water")
		return "its water material does not make a water shape";
	if (reason == "no-shape-builder")
		return "no shape is built for a node of its kind";
	if (reason == "ambiguous-lod-name")
		return "its LOD list names a node by a name several nodes have";
	if (reason == "mrm-numbers")
		return "the MRM distances, steps count or divisor of the node or of one of its LODs are not ones an MRM can be built with (the finest "
		       "distance is 0 or more, the middle one above it, the coarsest above the middle; steps and divisor are 1 or more)";
	if (reason == "remanence-trail")
		return "its remanence has more points in its trail than can be drawn: give it fewer slices or fewer corners (the corners times the slices plus one "
		       "are at most 65536)";
	if (reason == "xref-source")
		return "the object of another file its XRef object shows is not found, and the file holds no copy of it";
	if (reason == "value-at-time")
		return "a value it is made of is not read at the time the file was saved at";
	if (reason == "unusable-name")
		return "its name cannot name a file";
	if (reason == "unread-material")
		return "a material of it is not read";
	return QString::fromUtf8(reason.c_str()).replace('-', ' ');
}

} /* namespace NLMTLDOC */

/* end of file */
