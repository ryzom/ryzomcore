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

// The tests of this program use NeL classes, which want a NeL context, and the texts of the tools, which come from
// a file of texts as the game has them.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/app_context.h"
#include "nel/misc/debug.h"
#include "nel/misc/i18n.h"
#include "nel/misc/path.h"

#include "test_files.h"

namespace /* anonymous */ {

class CNelContextEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		if (!NLMISC::INelContext::isContextInitialised())
			m_Context = new NLMISC::CApplicationContext();
		NLMISC::createDebug(nullptr);

		// the texts the library asks for
		std::string directory = makeTestDirectory("texts");
		writeTestFile(directory + "en.uxt",
		    "LanguageName\t[English]\n"
		    "uiConfigAuto\t[Auto]\n"
		    "uiConfigOpenGL\t[OpenGL]\n"
		    "uiConfigOpenGL3\t[OpenGL 3]\n"
		    "uiConfigDirect3D\t[Direct3D]\n"
		    "uiConfigOpenGLES3\t[OpenGL ES 3]\n"
		    "uiConfigBits\t[bits]\n"
		    "uiConfigHz\t[Hz]\n"
		    "uiConfigTracks\t[Tracks]\n"
		    "uiConfigExtensions\t[Extensions: ]\n"
		    "uiConfigDriverExtensions\t[Extensions]\n"
		    "uiConfigDriverChecking\t[Checking...]\n"
		    "uiConfigSystemInfoVideoNotKnown\t[Not known: no 3D driver started]\n"
		    "uiConfigSystemInfoSoftwareRenderer\t[%s (software renderer)]\n"
		    "uiConfigSoundDriverDoesNotLoad\t[%s (does not load)]\n"
		    "uiConfigDriverStarts\t[Starts on this computer]\n"
		    "uiConfigDriverDoesNotStart\t[Does not start on this computer]\n"
		    "uiConfigDriverNotChecked\t[Not checked]\n"
		    "uiConfigDriverFailure\t[Why the driver does not start]\n"
		    "uiConfigDriverLastLines\t[Last lines of the driver]\n"
		    "uiConfigDriverIdentity\t[Driver and device]\n"
		    "uiConfigDriverFeatures\t[Game features]\n"
		    "uiConfigDriverCapabilities\t[Capabilities]\n"
		    "uiConfigDriverLimits\t[Limits]\n"
		    "uiConfigDriverDecisions\t[Decisions and quirks]\n");
		NLMISC::CPath::addSearchPath(directory, false, false);
		NLMISC::CI18N::load("en");
	}

private:
	NLMISC::CApplicationContext *m_Context = nullptr;
};

::testing::Environment *const s_NelContextEnvironment = ::testing::AddGlobalTestEnvironment(new CNelContextEnvironment());

} /* anonymous namespace */

/* end of file */
