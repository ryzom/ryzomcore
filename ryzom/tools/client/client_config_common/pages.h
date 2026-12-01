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

#ifndef CLIENT_CONFIG_COMMON_PAGES_H
#define CLIENT_CONFIG_COMMON_PAGES_H

#include "nel/misc/types_nl.h"

#include "hardware.h"

namespace CLIENT_CONFIG {

/// The pages of the tools, in the order of the tree
enum TPage
{
	PageNone = -1,
	PageGeneral = 0,
	PageDisplay,
	PageDisplayDetails,
	PageDisplayAdvanced,
	PageSound,
	PageSystemInfo,
	/// The pages of the 3D drivers, in the order of TDriver3D; a driver that is not installed has no page
	PageOpenGLInfo,
	PageOpenGL3Info,
	PageDirect3DInfo,
	PageOpenGLES3Info,
	PageCount
};

/// The picture beside the title of a page (the *_icon pictures of the tools)
enum TPageIcon
{
	IconGeneral,
	IconDisplay,
	IconDisplayDetails,
	IconDisplayAdvanced,
	IconSound,
	IconCard
};

struct CPageDesc
{
	TPage Id;
	/// The page it is under in the tree, PageNone at the top. A page at the top is shown in bold.
	TPage Parent;
	/// The name of the page in the tree and in the title bar
	const char *TextKey;
	TPageIcon Icon;
	/// The 3D driver the page tells about, Driver3DOther for a page that is not the one of a driver
	TDriver3D Driver;
};

/// The pages, indexed by TPage
extern const CPageDesc Pages[PageCount];

/// The page of a 3D driver, PageNone for Auto and for no driver
TPage getDriverPage(TDriver3D driver);

} /* namespace CLIENT_CONFIG */

#endif /* #ifndef CLIENT_CONFIG_COMMON_PAGES_H */

/* end of file */
