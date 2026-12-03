// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#ifndef NL_RENDER_PAGES_H
#define NL_RENDER_PAGES_H

#include <string>
#include <vector>

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

// not in a final build (see client_config.cpp)
#if !FINAL_VERSION

class CClient_configDlg;

/**
 * Renders every page of the dialog into a picture, for checking the look of the tool without a window and for
 * comparing it with the Qt tool, which writes the same files.
 *
 * Nothing appears on the screen: the tool runs on a desktop of its own (client_config.cpp), where its windows
 * are shown and print themselves into a bitmap. For each language, the files
 * <language>_<number>_<page>.png and <language>_about.png are written into the directory. render_pages.txt lists
 * them with the size of the dialog and its fonts, and render_geometry.txt the place of every control of every page,
 * in the units of the form.
 *
 * \param dialog the dialog, created on a desktop that is not the one on the screen
 * \param directory where the pictures go; it is made when missing
 * \param languages the languages to render, empty for the one that is loaded
 * \return the exit code of the tool: 0 when every picture was written
 */
int renderPages(CClient_configDlg &dialog, const std::string &directory, const std::vector<std::string> &languages);

#endif // !FINAL_VERSION

#endif // NL_RENDER_PAGES_H

/* End of render_pages.h */
