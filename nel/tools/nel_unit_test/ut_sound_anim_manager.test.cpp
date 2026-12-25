// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nel/misc/types_nl.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <nel/sound/sound_anim_manager.h>
#include <nel/sound/sound_animation.h>

using NLSOUND::CSoundAnimation;
using NLSOUND::CSoundAnimationNoId;
using NLSOUND::CSoundAnimManager;
using NLSOUND::TSoundAnimId;
using std::string;

// The sound animation manager only needs its mixer to play. The tests load sound animations from files they write, and
// play nothing.

namespace {

class CUTSoundAnimManager : public testing::Test
{
protected:
	string m_Dir;
	CSoundAnimManager *m_Manager;

	void SetUp() override
	{
		ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
#ifdef NL_OS_WINDOWS
		const uint processId = (uint)GetCurrentProcessId();
#else
		const uint processId = (uint)getpid();
#endif
		m_Dir = NLMISC::CPath::getTemporaryDirectory() + NLMISC::toString("nel_ut_sound_anim_%u/", processId);
		// a run that was stopped may have left the directory
		removeDir();
		ASSERT_TRUE(NLMISC::CFile::createDirectory(m_Dir)) << m_Dir;
		ASSERT_EQ(nullptr, CSoundAnimManager::instance());
		m_Manager = new CSoundAnimManager(nullptr);
	}

	void TearDown() override
	{
		delete m_Manager;
		m_Manager = nullptr;
		NLMISC::CPath::clearMap();
		removeDir();
	}

	void removeDir()
	{
		if (m_Dir.empty() || !NLMISC::CFile::isDirectory(m_Dir))
			return;
		std::vector<string> content;
		NLMISC::CPath::getPathContent(m_Dir, false, false, true, content, nullptr, true);
		for (size_t i = 0; i < content.size(); ++i)
			NLMISC::CFile::deleteFile(content[i]);
		NLMISC::CFile::deleteDirectory(m_Dir);
	}

	// writes a sound animation file and makes the directory known to the search paths
	void writeSoundAnim(const string &name, const string &xml)
	{
		NLMISC::COFile file;
		ASSERT_TRUE(file.open(m_Dir + name + ".sound_anim")) << name;
		file.serialBuffer((uint8 *)xml.data(), (uint)xml.size());
		file.close();
		NLMISC::CPath::clearMap();
		NLMISC::CPath::addSearchPath(m_Dir, false, false);
	}
};

const char *const TwoMarkers = "<?xml version=\"1.0\"?>\n"
                               "<SOUNDANIMATION>\n"
                               " <MARKER time=\"0.25\"><SOUND name=\"ut_step_left\"/></MARKER>\n"
                               " <MARKER time=\"0.75\"><SOUND name=\"ut_step_right\"/></MARKER>\n"
                               "</SOUNDANIMATION>\n";

// a marker without its time: the load throws
const char *const BrokenMarker = "<?xml version=\"1.0\"?>\n"
                                 "<SOUNDANIMATION>\n"
                                 " <MARKER><SOUND name=\"ut_step_left\"/></MARKER>\n"
                                 "</SOUNDANIMATION>\n";

} // namespace

// The client loads its animation sets again at each character selection, with the same sound animation manager.
TEST_F(CUTSoundAnimManager, aSecondLoadOfANameGivesTheSameAnimation)
{
	writeSoundAnim("ut_walk", TwoMarkers);

	string name = "ut_walk.anim";
	TSoundAnimId first = m_Manager->loadAnimation(name);
	ASSERT_NE(CSoundAnimationNoId, first);
	CSoundAnimation *anim = m_Manager->findAnimation(name);
	ASSERT_NE(nullptr, anim);
	EXPECT_EQ(2u, anim->countMarkers());

	TSoundAnimId second = m_Manager->loadAnimation(name);
	EXPECT_EQ(first, second);
	EXPECT_EQ(anim, m_Manager->findAnimation(name));
	EXPECT_EQ(2u, anim->countMarkers());

	// another name gets the next id, not one after an entry of the second load
	writeSoundAnim("ut_run", TwoMarkers);
	string other = "ut_run.anim";
	EXPECT_EQ(first + 1, m_Manager->loadAnimation(other));
}

TEST_F(CUTSoundAnimManager, aSecondCreationOfANameIsRefused)
{
	string name = "ut_made";
	TSoundAnimId first = m_Manager->createAnimation(name);
	ASSERT_NE(CSoundAnimationNoId, first);
	EXPECT_EQ(CSoundAnimationNoId, m_Manager->createAnimation(name));
	EXPECT_EQ(first, m_Manager->getAnimationFromName(name));

	// the refused creation took no id
	string other = "ut_made_too";
	EXPECT_EQ(first + 1, m_Manager->createAnimation(other));
}

TEST_F(CUTSoundAnimManager, anAnimationThatDoesNotLoadIsNotKept)
{
	writeSoundAnim("ut_broken", BrokenMarker);

	string name = "ut_broken.anim";
	EXPECT_ANY_THROW(m_Manager->loadAnimation(name));
	EXPECT_EQ(CSoundAnimationNoId, m_Manager->getAnimationFromName(name));
	EXPECT_EQ(nullptr, m_Manager->findAnimation(name));

	// the file is read again once it is repaired, and the name can be created
	writeSoundAnim("ut_broken", TwoMarkers);
	TSoundAnimId id = m_Manager->loadAnimation(name);
	ASSERT_NE(CSoundAnimationNoId, id);
	EXPECT_EQ(0, id);
	EXPECT_EQ(2u, m_Manager->findAnimation(name)->countMarkers());
}
