/**
 * \file doc_types.cpp
 * \brief See doc_types.h.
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

#include "doc_types.h"

#include <QDateTime>
#include <QFileInfo>

#include <nel/misc/common.h>

namespace NLMTLDOC {

const char *shapeRoleName(TShapeRole role)
{
	switch (role)
	{
	case ShapeExported:
		return "exported";
	case ShapeCollision:
		return "collision";
	case ShapeCollisionExterior:
		return "collision_exterior";
	case ShapeAccelerator:
		return "accelerator";
	case ShapeNotExported:
	case ShapeRoleCount:
		break;
	}
	return "not_exported";
}

bool shapeRoleShown(TShapeRole role, bool everything)
{
	return role == ShapeExported || everything;
}

SFileStamp SFileStamp::of(const QString &path)
{
	SFileStamp stamp;
	QFileInfo info(path);
	if (!info.exists() || !info.isFile())
		return stamp;
	stamp.Exists = true;
	stamp.Size = info.size();
	stamp.Modified = info.lastModified().toMSecsSinceEpoch();
	stamp.Writable = info.isWritable();
	return stamp;
}

std::string paramLabel(const NLMTL::CParamKey &key)
{
	using namespace NLMTL;
	if (key.isStandardField())
		return standardFieldInfo(key.Standard).Label;
	if (key.isTexField())
		return texFieldInfo(key.Field).Label + " of texture slot " + NLMISC::toString(paramInfo(key.Param).Slot + 1);
	const CParamInfo &info = paramInfo(key.Param);
	std::string label = info.Label;
	if (label.empty())
		return info.Name;
	const bool combiner = info.Rollout == RolloutSlot1 || info.Rollout == RolloutSlot2 || info.Rollout == RolloutSlot3 || info.Rollout == RolloutSlot4;
	if (!info.RowLabel.empty())
		label = info.RowLabel + " " + label;
	else if (!info.Group.empty() && combiner)
		label = info.Group + " " + label;
	if (info.Type == ParamColor && !QString::fromUtf8(label.c_str()).endsWith("Color", Qt::CaseInsensitive))
		label += " color";
	if (combiner)
		label += " of NeL Slot " + NLMISC::toString(info.Slot + 1);
	return label;
}

std::string standardMapLabel(const NLMTL::CParamKey &key)
{
	using namespace NLMTL;
	if (key.isStandardField())
		return standardFieldInfo(key.Standard).Label;
	if ((uint)key.Param >= (uint)ParamCount)
		return std::string();
	const CParamInfo &info = paramInfo(key.Param);
	const bool enable = !key.isTexField() && (key.Param == enableSlotParam(0) || key.Param == enableSlotParam(1));
	if ((!enable && info.Type != ParamTexMap) || (info.Slot != 0 && info.Slot != 1))
		return std::string();
	const std::string map = info.Slot == 0 ? "Diffuse map" : "Specular map";
	return key.isTexField() ? texFieldInfo(key.Field).Label + " of the " + map : map;
}

} /* namespace NLMTLDOC */

/* end of file */
