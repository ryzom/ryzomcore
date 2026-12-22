/**
 * \file zp_value_at_time.h
 * \brief The painter's one way to say a value of a .max file that is not read at the time of the file
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The readers of the library evaluate an animated value at the time the file was saved at, and throw
 * PIPELINE::MAX::BUILTIN::EValueAtTime where they do not (keys of a kind the library does not evaluate:
 * CControlKeyFramerBase::keysValueAt; a file that does not store its time). Every read of the painter that can throw it goes through
 * read() below, which says the error with the file, what the painter does about it, what is not read, and
 * the error's own words (the node, the controller, the time, why, and the remedy). What the painter does
 * is decided per read:
 * - an object shown around the zones (a context mesh or light): left out of the view, the rest loads; no
 *   save renews a file's thumbnail from that view (leftOutOfView);
 * - a zone of an opened file, of a neighbour file or of a placed context brick, whose place decides where
 *   patches are painted and welded: the open, or the operation, is refused as a whole;
 * - a command line mode: its error line and exit code 1.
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

#ifndef ZONE_PAINTER_ZP_VALUE_AT_TIME_H
#define ZONE_PAINTER_ZP_VALUE_AT_TIME_H

#include <nel/misc/types_nl.h>

#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../pipeline_max/builtin/control_keyframer.h"

namespace ZPTIME {

/// Where a read of values at the time of a file happens: the file, and what the painter does when one of them is not
/// read ("the file is not opened", "the mesh 'box01' is left out of the view")
struct SWhere
{
	std::string File;
	std::string Consequence;
	SWhere(const std::string &file, const std::string &consequence)
	    : File(file)
	    , Consequence(consequence)
	{
	}
};

/// "<file>: <consequence>: <subject> is not read at the time of the file (<the error>)". The node of subject (empty: none)
/// is left out of the error's own words, which then name another node only (a parent, a target)
inline std::string text(const SWhere &where, const std::string &subject, const std::string &node, const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
{
	PIPELINE::MAX::BUILTIN::EValueAtTime own = e;
	if (!node.empty() && own.Node == node)
		own.Node.clear();
	return where.File + ": " + where.Consequence + ": " + subject + " is not read at the time of the file (" + own.text() + ")";
}

/// Says a text as an ERROR line on the standard error, once in a run: a read that runs again (the scene lights are decoded
/// for the paint lights and for the driver lights) says nothing new
inline void say(const std::string &line)
{
	static std::set<std::string> s_Said;
	if (!s_Said.insert(line).second)
		return;
	fflush(stdout); // (between the lines printed before it in a log that takes both)
	fprintf(stderr, "ERROR: %s\n", line.c_str());
	fflush(stderr);
}

/// Runs fn. Where a value it reads is not read at the time of its file: the text of it in err when the caller hands the
/// error on (an operation of the board or of a script, which says it its own way), else said here; false
template <class TRead>
bool read(const SWhere &where, const std::string &subject, const std::string &node, TRead &&fn, std::string *err = nullptr)
{
	try
	{
		fn();
		return true;
	}
	catch (const PIPELINE::MAX::BUILTIN::EValueAtTime &e)
	{
		const std::string line = text(where, subject, node, e);
		if (err)
			*err = line;
		else
			say(line);
		return false;
	}
}

/// The objects left out of the view because a value of them is not read at the time of their file ("the mesh 'box01'"),
/// each once: a picture of the view lacks them, so while any is left out no save renews a file's thumbnail from it
inline std::vector<std::string> &leftOutOfView()
{
	static std::vector<std::string> s_LeftOut;
	return s_LeftOut;
}

/// Notes an object left out of the view (once)
inline void noteLeftOutOfView(const std::string &what)
{
	std::vector<std::string> &all = leftOutOfView();
	for (size_t i = 0; i < all.size(); ++i)
		if (all[i] == what)
			return;
	all.push_back(what);
}

} /* namespace ZPTIME */

#endif /* #ifndef ZONE_PAINTER_ZP_VALUE_AT_TIME_H */

/* end of file */
