// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2015  Winch Gate Property Limited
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
//
// Author: Jan BOON (Kaetemi) <jan.boon@kaetemi.be>

#include <nel/misc/types_nl.h>

#include <string>

struct CMeshUtilsContext;
struct CNodeContext;

/// Builds the shape of a node with meshes into nodeContext.Shape. False, with why and the remedy in reason, for
/// meshes a NeL mesh cannot hold (more than two vertex colour sets or more texture coordinate sets than it has
/// stages, no normals).
bool assimpShape(CMeshUtilsContext &context, CNodeContext &nodeContext, std::string &reason);

/* end of file */
