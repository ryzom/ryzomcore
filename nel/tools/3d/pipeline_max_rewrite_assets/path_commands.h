/**
 * \file path_commands.h
 * \brief The commands of pipeline_max_rewrite_assets on one file: list, share, textures and set
 *
 *   pipeline_max_rewrite_assets list [--db <graphics folder>] <file.max>
 *   pipeline_max_rewrite_assets share [--db <graphics folder>] <file.max> <out.max>
 *   pipeline_max_rewrite_assets textures [--db <graphics folder>] <file.max> <out.max>
 *   pipeline_max_rewrite_assets set [--db <graphics folder>] <file.max> <out.max> <stored path> <new path>...
 *
 * list, share and set are about the paths the export opens a file by as they are stored: the files of the particle systems and
 * the interface files of the nodes (pipeline_max/stored_paths.h, which says what the others are).
 *
 * list writes a line per object that stores such a path, tabs between the fields: "particle system" or "mesh interface",
 * the storage index of the object, where the file is ("graphics": in the graphics folder at that place; "share": the path
 * is one of the historical network share of the database, and the graphics folder has the file at the same place;
 * "missing": the graphics folder has no such file), the path as stored, and the names of the nodes it is for.
 *
 * share stores every path of the historical network share of the database (\\Amiga\3D\Database\...) whose file the graphics
 * folder has as the path of that file in the graphics folder, R:\graphics\..., the rest of the path letter for letter: the
 * form the scenes made since then store. A path of the share without a file in the graphics folder stays, with a warning.
 *
 * textures stores every texture that is not stored as R:\graphics\ and the path of a file that is there, the form of the scenes
 * whose textures the modelling program finds, as that path of the one texture of the graphics folder that has its base name,
 * whatever the folder and the extension stored: the bitmaps, the names of the NeL Multi Bitmaps, the flares. One whose base
 * name no texture has, or several, stays, with a warning. The export writes the name of a texture without its folder: a shape
 * changes where the extension does, and a lightmap where the texture of a transparent object that casts a shadow is found now.
 *
 * set stores a path in place of another one, for every object that stores exactly that one: for a path share does not know
 * how to correct. The new path is one of a file of the graphics folder.
 *
 * What is written is the file as a tool saves it, with other text in those places alone (CMaxDocument, setStoredPath).
 * Exit code 0 when it was done, 1 when the file or a path was refused (the error line says why, nothing is written), 2 for
 * a wrong command line, 3 when share or textures has nothing to store otherwise (nothing is written).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#ifndef PIPELINE_MAX_REWRITE_ASSETS_PATH_COMMANDS_H
#define PIPELINE_MAX_REWRITE_ASSETS_PATH_COMMANDS_H

namespace PATHCOMMANDS {

/// The name of the program, for its messages
extern const char *const Tool;

/// Whether an argument names one of the commands
bool isCommand(const char *command);

/// Runs the command argv[1] with the arguments after it; the exit code
int run(int argc, char **argv);

} /* namespace PATHCOMMANDS */

#endif /* PIPELINE_MAX_REWRITE_ASSETS_PATH_COMMANDS_H */

/* end of file */
