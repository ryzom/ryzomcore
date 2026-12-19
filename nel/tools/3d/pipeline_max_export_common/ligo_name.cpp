/**
 * \file ligo_name.cpp
 * \brief The names of the ligo bricks (LIGONAME).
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
#include "ligo_name.h"

namespace LIGONAME {

void split(const std::string &stem, std::vector<std::string> &parts)
{
	parts.clear();
	std::string::size_type start = 0;
	for (std::string::size_type i = 0; i <= stem.size(); ++i)
	{
		if (i == stem.size() || stem[i] == '-')
		{
			parts.push_back(stem.substr(start, i - start));
			start = i + 1;
		}
	}
}

TBrick brickOf(const std::string &stem, std::vector<std::string> *parts)
{
	std::vector<std::string> own;
	std::vector<std::string> &p = parts ? *parts : own;
	split(stem, p);
	if (p.size() == 3 && p[0] == "zonematerial")
		return Material;
	if (p.size() == 4 && p[0] == "zonetransition")
		return Transition;
	if (p.size() == 2 && p[0] == "zonespecial")
		return Special;
	return NotABrick;
}

bool isBrickName(const std::string &stem)
{
	return brickOf(stem) != NotABrick;
}

} /* namespace LIGONAME */

/* end of file */
