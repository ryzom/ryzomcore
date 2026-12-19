/**
 * \file tool_contracts.h
 * \brief What the export tools tell their callers beside the files they write: the exit code and the text of the line of
 * a file with nothing of a tool's kind, and the extension of the files of each kind. The tools print and name by these,
 * and the NeL Material Editor, which runs the tools and checks the names they write, expects them by these.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Header only: the editor's export plan builds without the libraries of the tools.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_TOOL_CONTRACTS_H
#define PIPELINE_MAX_EXPORT_COMMON_TOOL_CONTRACTS_H

#include "tool_args.h"

namespace TOOLCONTRACTS {

/// A run on a file with nothing of the tool's kind: the tool writes nothing, ends with Code, and says so on a warning line
/// of the standard error that holds Text and names the input
struct SNothing
{
	int Code;
	const char *Text;
};

/// pipeline_max_export_skel: no node named Bip01
const SNothing SkelNothing = { TOOLARGS::ExitNothing, "Bip01 not found" };
/// pipeline_max_export_anim: neither Bip01 nor a node flagged to export its animation
const SNothing AnimNothing = { TOOLARGS::ExitNothing, "no node animated to export" };
/// pipeline_max_export_swt: no node flagged for the skeleton weight template
const SNothing SwtNothing = { TOOLARGS::ExitNothing, "no node flagged for swt export" };
/// pipeline_max_export_ig, without --ligo: no node in an instance group (the ligo mode writes nothing with exit code 0)
const SNothing IgNothing = { TOOLARGS::ExitNothing, "nothing exported" };
/// pipeline_max_export_cmb: no node flagged for collision
const SNothing CmbNothing = { TOOLARGS::ExitNothing, "no collision geometry" };
/// pipeline_max_export_pacs_prim: no PACS box or cylinder
const SNothing PacsPrimNothing = { TOOLARGS::ExitNothing, "no PACS primitives" };
/// pipeline_max_export_zone, without --ligo: no patch of the scene is exported as a zone
const SNothing ZoneNothing = { TOOLARGS::ExitNothing, "no zone found in project" };
/// pipeline_max_export_zone --ligo: a brick without a patch; a warning line that holds this text, exit code 0
const char *const LigoZoneNothingText = "no NelPatchMesh to export";

/// The extensions of the files of each kind. A shape is named after its node in lower case (NLMISC::toLowerAscii), a
/// vegetable, a character LOD and the default animation of a node after the node as it is named, an instance group and a
/// collision mesh after the instance group.
const char *const ShapeExtension = ".shape";
const char *const VegetExtension = ".veget";
const char *const ClodExtension = ".clod";
const char *const AnimExtension = ".anim";
const char *const IgExtension = ".ig";
const char *const CmbExtension = ".cmb";
const char *const SwtExtension = ".swt";
const char *const PacsPrimExtension = ".pacs_prim";
const char *const SkelExtension = ".skel";
const char *const LmsceneExtension = ".lmscene";

} /* namespace TOOLCONTRACTS */

#endif /* PIPELINE_MAX_EXPORT_COMMON_TOOL_CONTRACTS_H */

/* end of file */
