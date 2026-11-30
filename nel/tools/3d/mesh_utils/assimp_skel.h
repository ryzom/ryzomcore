// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2026  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#ifndef NL_ASSIMP_SKEL_H
#define NL_ASSIMP_SKEL_H
#include <nel/misc/types_nl.h>

#include <string>

struct CMeshUtilsContext;

// Walk the skeleton root's subtree (the first "Bip01"-named descendant of the scene root) and
// build the skeleton into context.Skeleton using the same convertMatrix + root-reset conventions as
// pipeline_max_export_skel and the reference exporter plugin. Called after flagging bones.
void buildSkels(CMeshUtilsContext &context);

// Write context.Skeleton, when there is one, as <destination>/<source stem>.skel. False, with the reason in
// error (and the error log), when it cannot be written (writeShapeFile).
bool writeSkels(CMeshUtilsContext &context, std::string &error);

#endif /* NL_ASSIMP_SKEL_H */
