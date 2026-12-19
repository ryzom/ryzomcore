/**
 * \file ligo_name.h
 * \brief The names of the ligo bricks: which file the ligo export takes as a brick, of which kind, by its name.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The ligo export (nel_ligo_export.ms) takes a .max file of the folder of the bricks by its name without the extension,
 * split at its dashes (filterString, which drops an empty part: two dashes are one), the first part compared without
 * regard to the letter case (the == of the script language): zonematerial-<material>-<cell> is one brick of a material,
 * zonetransition-<a>-<b>-<number> the nine bricks of a transition, zonespecial-<name> one brick of the material
 * "special"; it passes any other file over.
 * The zone, instance group and collision exports of a brick, their ligo modes, the glTF converter, the NeL Material
 * Editor and the zone painter all take a brick by this rule, and the names of the zones and instance groups of a brick
 * from its parts.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_LIGO_NAME_H
#define PIPELINE_MAX_EXPORT_COMMON_LIGO_NAME_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

namespace LIGONAME {

/// The kind of brick a file name names
enum TBrick
{
	/// No name of a brick: the ligo export passes the file over
	NotABrick,
	/// zonematerial-<material>-<cell>: one brick
	Material,
	/// zonetransition-<a>-<b>-<number>: nine bricks
	Transition,
	/// zonespecial-<name>: one brick of the material "special"
	Special
};

/// The parts of a file name without its extension between its dashes, as the export script splits it: without the empty
/// ones (two dashes in a row, a dash at an end).
void split(const std::string &stem, std::vector<std::string> &parts);

/// The kind of brick a file name without its extension names, its first part in any letter case; parts, when given, gets
/// its parts (split, as written), from which the export makes the names of the zones and instance groups of the brick.
TBrick brickOf(const std::string &stem, std::vector<std::string> *parts = NULL);

/// Whether a file name without its extension names a brick (brickOf is not NotABrick).
bool isBrickName(const std::string &stem);

} /* namespace LIGONAME */

#endif /* PIPELINE_MAX_EXPORT_COMMON_LIGO_NAME_H */

/* end of file */
