/**
 * \file app_log.h
 * \brief The log of the editor: a file in the per-user NeL application directory.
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

#ifndef NL_MATERIAL_EDITOR_APP_LOG_H
#define NL_MATERIAL_EDITOR_APP_LOG_H

#include <string>

/**
 * Sets up the NeL logs: no log.log in the current directory (which may be the graphics folder), and
 * every log level into NLMTLDOC::userLogFile() (`nl_material_editor.log` in the editor's per-user
 * folder). The log is kept the way NeL's file displayer keeps the client's: appended to, moved to
 * `nl_material_editor000.log` (001, ...) when it grows past 5 MB, and those moved logs removed at
 * the next start. The path is returned; when the folder cannot be made or written, false with a
 * message that names the path, and the editor runs without a log file (the message goes to the
 * status bar).
 */
bool setupApplicationLog(std::string &logPath, std::string &error);

#endif // NL_MATERIAL_EDITOR_APP_LOG_H
