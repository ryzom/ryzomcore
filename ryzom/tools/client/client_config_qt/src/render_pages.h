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

#ifndef RENDER_PAGES_H
#define RENDER_PAGES_H

#include <QString>
#include <QStringList>

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

// not in a final build (see main.cpp)
#if !FINAL_VERSION

class CClientConfigDialog;

/**
 @brief Renders every page of the dialog into a picture, for checking the look of the tool without a window.
 @details The dialog is never shown. For each language, the files <language>_<number>_<page>.png and
          <language>_about.png are written into the directory. render_pages.txt lists them with the size of the
          dialog and its fonts, then every text that does not fit its place (cut, elided, or wrapped onto more
          lines than it has room for) with its language, page and text key. render_geometry.txt lists the place of
          every widget of every page, in the units of the form: the MFC tool writes the same file, and the two
          compare line by line.
 @param dialog     -  the dialog, built and not shown
 @param directory  -  where the pictures go; it is made when missing
 @param languages  -  the languages to render, empty for the one that is loaded
 @return Returns the exit code of the tool: 0 when every picture was written.
*/
int renderPages(CClientConfigDialog &dialog, const QString &directory, const QStringList &languages);

#endif // !FINAL_VERSION

#endif // RENDER_PAGES_H
