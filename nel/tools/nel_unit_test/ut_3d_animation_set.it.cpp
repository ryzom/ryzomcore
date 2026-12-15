/**
 * \file ut_3d_animation_set.it.cpp
 * \brief The animation set a driver makes (UAnimationSet::addAnimation): a file of an animation that does not read is not
 * added, as a file that is not found, and the log says it with the file and the reason; a whole file is added. With the first
 * driver of the build that loads, which opens no window.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE.
 * RYZOM CORE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/mem_stream.h>

#include <nel/3d/animation.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/track.h>
#include <nel/3d/u_animation_set.h>
#include <nel/3d/u_driver.h>

#include <cfloat>
#include <map>
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"

namespace {

class CNelEnvironment : public ::testing::Environment
{
public:
	void SetUp() override
	{
		if (!NLMISC::INelContext::isContextInitialised())
			m_Context = new NLMISC::CApplicationContext();
	}
	void TearDown() override
	{
		delete m_Context;
		m_Context = nullptr;
	}

private:
	NLMISC::CApplicationContext *m_Context = nullptr;
};

::testing::Environment *const s_NelEnvironment = ::testing::AddGlobalTestEnvironment(new CNelEnvironment());

/// The warnings NeL logs while it lives
struct SWarnings : public NLMISC::IDisplayer
{
	std::vector<std::string> Lines;
	SWarnings() { NLMISC::WarningLog->addDisplayer(this); }
	~SWarnings() override { NLMISC::WarningLog->removeDisplayer(this); }
	void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) override
	{
		(void)args;
		Lines.push_back(message);
	}
	/// The lines that hold what
	std::string with(const std::string &what) const
	{
		std::string out;
		for (const std::string &line : Lines)
			if (line.find(what) != std::string::npos)
				out += line;
		return out;
	}
};

/// The bytes of an animation as CAnimation::serial writes them, with the ids of the names and the objects of the tracks as given
std::string animationBytes(const std::map<std::string, uint32> &ids, std::vector<NLMISC::IStreamable *> objects)
{
	NLMISC::CMemStream f(false);
	f.serialCheck(NELID("_LEN"));
	f.serialCheck(NELID("MINA"));
	f.serialVersion(2);
	std::string name("damaged");
	f.serial(name);
	std::map<std::string, uint32> map(ids);
	f.serialCont(map);
	f.serialContPolyPtr(objects);
	float minEnd = -FLT_MAX;
	f.serial(minEnd);
	std::vector<std::string> shapes;
	f.serialCont(shapes);
	return std::string((const char *)f.buffer(), f.length());
}

/// The first driver of the build that loads, without a window; NULL, with why, for none
NL3D::UDriver *firstDriver(std::string &why)
{
	std::vector<NL3D::UDriver::TDriver> drivers;
#ifdef NL_UT_DRIVER_OPENGL
	drivers.push_back(NL3D::UDriver::OpenGl);
#endif
#ifdef NL_UT_DRIVER_OPENGL3
	drivers.push_back(NL3D::UDriver::OpenGl3);
#endif
#if defined(NL_OS_WINDOWS) && defined(NL_UT_DRIVER_DIRECT3D)
	drivers.push_back(NL3D::UDriver::Direct3d);
#endif
	why = drivers.empty() ? "this build has no 3D driver" : std::string();
	for (NL3D::UDriver::TDriver type : drivers)
	{
		try
		{
			NL3D::UDriver *driver = NL3D::UDriver::createDriver(0, type);
			if (driver)
				return driver;
		}
		catch (const NLMISC::Exception &e)
		{
			why += (why.empty() ? "" : "; ") + std::string(e.what());
		}
	}
	return nullptr;
}

} // namespace

// Files of animations added to the animation set of a driver: a whole one is added; one cut in half, one whose name of a track has
// the number of a track it does not have, and one whose track is of a class this build does not have are not added, each said with
// its file and why (an ASSET ERROR, as for a shape file that does not read), as a file that is not found is not added (without such a
// line); the set holds the whole one alone
TEST(CUT3DAnimationSet, AnAnimationFileThatDoesNotReadIsNotAdded)
{
	NL3D::registerSerial3d();
	std::string why;
	NL3D::UDriver *driver = firstDriver(why);
	if (!driver)
		GTEST_SKIP() << "no driver of the build loads: " << why;
	NLUTPIPELINE::CScratchDir scratch("animation_set");
	std::string whole;
	{
		NL3D::CAnimation animation;
		NL3D::CTrackDefaultVector *pos = new NL3D::CTrackDefaultVector();
		pos->setDefaultValue(NLMISC::CVector(1.f, 2.f, 3.f));
		animation.addTrack("pos", pos);
		NLMISC::CMemStream f(false);
		animation.serial(f);
		whole.assign((const char *)f.buffer(), f.length());
	}
	std::string unmatched;
	{
		NL3D::CTrackDefaultVector track;
		unmatched = animationBytes({ { "pos", 3 } }, { &track });
	}
	// (the name of the class of the track, one letter changed)
	std::string unknownClass = whole;
	const std::string::size_type className = unknownClass.find("CTrackDefaultVector");
	ASSERT_NE(std::string::npos, className);
	unknownClass[className + 1] = 'X';
	const struct
	{
		const char *File;
		std::string Bytes;
		/// words of why it does not read, nullptr for a file that is added
		const char *Why;
	} cases[] = {
		{ "whole.anim", whole, nullptr },
		{ "cut.anim", whole.substr(0, whole.size() / 2), "" },
		{ "unmatched.anim", unmatched, "the track 'pos' is number 3 of 1 tracks" },
		{ "unknown_class.anim", unknownClass, "CXrackDefaultVector" },
	};
	NL3D::UAnimationSet *set = driver->createAnimationSet();
	ASSERT_TRUE(set);
	SWarnings warnings;
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.File);
		const std::string path = scratch.write(c.File, c.Bytes);
		warnings.Lines.clear();
		const uint id = set->addAnimation(path.c_str(), c.File);
		const std::string said = warnings.with("ASSET ERROR: the animation file '" + path + "' does not read and is not loaded: ");
		if (!c.Why)
		{
			EXPECT_NE((uint)NL3D::UAnimationSet::NotFound, id);
			EXPECT_TRUE(said.empty()) << said;
			continue;
		}
		EXPECT_EQ((uint)NL3D::UAnimationSet::NotFound, id);
		EXPECT_FALSE(said.empty()) << "the log does not say it";
		EXPECT_NE(std::string::npos, said.find(c.Why)) << said;
	}
	// a file that is not there: not added either, and no such line
	warnings.Lines.clear();
	EXPECT_EQ((uint)NL3D::UAnimationSet::NotFound, set->addAnimation((scratch.dir() + "none.anim").c_str(), "none", false));
	EXPECT_TRUE(warnings.with("ASSET ERROR").empty()) << warnings.with("ASSET ERROR");
	EXPECT_EQ(1u, set->getNumAnimation());
	EXPECT_NE((uint)NL3D::UAnimationSet::NotFound, set->getAnimationIdByName("whole.anim"));
	driver->deleteAnimationSet(set);
	driver->release();
	delete driver;
}

/* end of file */
