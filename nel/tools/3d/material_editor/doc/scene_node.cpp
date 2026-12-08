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

} /* namespace NLMTLDOC */

/* end of file */
