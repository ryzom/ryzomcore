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

#include <nel/misc/common.h>

namespace LIGONAME {

void split(const std::string &stem, std::vector<std::string> &parts)
{
	// filterString of the script: the parts between the dashes, an empty one (two dashes, a dash at an end) dropped
	parts.clear();
	std::string::size_type start = 0;
	for (std::string::size_type i = 0; i <= stem.size(); ++i)
	{
		if (i == stem.size() || stem[i] == '-')
		{
			if (i > start)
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
	// the script compares the first word with the == of its language, which ignores the letter case
	const std::string word = p.empty() ? std::string() : NLMISC::toLowerAscii(p[0]);
	if (p.size() == 3 && word == "zonematerial")
		return Material;
	if (p.size() == 4 && word == "zonetransition")
		return Transition;
	if (p.size() == 2 && word == "zonespecial")
		return Special;
	return NotABrick;
}

bool isBrickName(const std::string &stem)
{
	return brickOf(stem) != NotABrick;
}

} /* namespace LIGONAME */

/* end of file */
