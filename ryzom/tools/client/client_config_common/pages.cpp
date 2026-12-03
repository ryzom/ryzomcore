// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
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

#include "pages.h"

namespace CLIENT_CONFIG {

// clang-format off
const CPageDesc Pages[PageCount] = {
	{ PageGeneral,         PageNone,       "uiConfigGeneral",              IconGeneral,         Driver3DOther },
	{ PageDisplay,         PageNone,       "uiConfigDisplay",              IconDisplay,         Driver3DOther },
	{ PageDisplayDetails,  PageDisplay,    "uiConfigDisplayDetails",       IconDisplayDetails,  Driver3DOther },
	{ PageDisplayAdvanced, PageDisplay,    "uiConfigDisplayAdvanced",      IconDisplayAdvanced, Driver3DOther },
	{ PageSound,           PageNone,       "uiConfigSound",                IconSound,           Driver3DOther },
	{ PageSystemInfo,      PageNone,       "uiConfigDisplaySysInfo",       IconGeneral,         Driver3DOther },
	{ PageOpenGLInfo,      PageSystemInfo, "uiConfigDisplayOpenGLInfo",    IconCard,            Driver3DOpenGL },
	{ PageOpenGL3Info,     PageSystemInfo, "uiConfigDisplayOpenGL3Info",   IconCard,            Driver3DOpenGL3 },
	{ PageDirect3DInfo,    PageSystemInfo, "uiConfigDisplayD3DInfo",       IconCard,            Driver3DDirect3D },
	{ PageOpenGLES3Info,   PageSystemInfo, "uiConfigDisplayOpenGLES3Info", IconCard,            Driver3DOpenGLES3 },
};
// clang-format on

TPage getDriverPage(TDriver3D driver)
{
	if (driver <= Driver3DAuto)
		return PageNone;
	for (sint i = 0; i < PageCount; ++i)
	{
		if (Pages[i].Driver == driver)
			return Pages[i].Id;
	}
	return PageNone;
}

} /* namespace CLIENT_CONFIG */

/* end of file */
