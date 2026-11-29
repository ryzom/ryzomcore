/**
 * \file nel_sidecar_name.cpp
 * \brief See nel_sidecar_name.h.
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

#include <nel/misc/types_nl.h>
#include "nel_sidecar_name.h"

#include <nel/misc/common.h>

namespace NLGLTF {

namespace {

const char *s_Suffix = ".nel.gltf";

bool endsWithAscii(const std::string &text, const std::string &lowerSuffix)
{
	const std::string lower = NLMISC::toLowerAscii(text);
	return lower.size() > lowerSuffix.size() && lower.compare(lower.size() - lowerSuffix.size(), lowerSuffix.size(), lowerSuffix) == 0;
}

} // namespace

std::string nelSidecarPathOf(const std::string &modelPath)
{
	// The shape process has its own copy of this rule (build_gamedata processes/shape/1_export.py,
	// nelSidecarPathOf): keep the two in step
	const std::string gltf = ".gltf";
	if (endsWithAscii(modelPath, gltf))
		return modelPath.substr(0, modelPath.size() - gltf.size()) + s_Suffix;
	return modelPath + s_Suffix;
}

bool isNelSidecarFileName(const std::string &path)
{
	return endsWithAscii(path, s_Suffix);
}

} /* namespace NLGLTF */

/* end of file */
