/**
 * \file ut_3d_skeleton_shape.test.cpp
 * \brief NL3D::CSkeletonShape streams: the levels of detail of a built skeleton through a file and the lod it answers
 * for a distance, and a file without a level of detail (which the build never writes) refused with an asset error,
 * by its stream and by the shape bank.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/async_file_manager.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/smart_ptr.h>
#include <nel/misc/stream.h>

#include <nel/3d/async_file_manager_3d.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/skeleton_shape.h>

#include <chrono>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ut_pipeline_scratch.h"

namespace {

// An exception that ends a loading thread ends this process without the system's crash dialog
struct CNoCrashDialog
{
	CNoCrashDialog()
	{
#ifdef NL_OS_WINDOWS
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	}
};
CNoCrashDialog s_NoCrashDialog;

/// A root always kept, an arm left out from 10 m, its hand from 20 m (the build brings it to its father's 10 m) and
/// a head from 20 m: the build makes the lods of 0, 10 and 20 m
std::vector<NL3D::CBoneBase> lodBones()
{
	std::vector<NL3D::CBoneBase> bones(4);
	const char *const names[] = { "root", "arm", "hand", "head" };
	const sint32 fathers[] = { -1, 0, 1, 0 };
	const float distances[] = { 0.f, 10.f, 20.f, 20.f };
	for (uint i = 0; i < 4; ++i)
	{
		bones[i].Name = names[i];
		bones[i].FatherId = fathers[i];
		bones[i].LodDisableDistance = distances[i];
	}
	return bones;
}

std::string shapeBytes(NL3D::IShape *shape)
{
	NLMISC::CMemStream s(false);
	NL3D::CShapeStream ss(shape);
	ss.serial(s);
	return std::string((const char *)s.buffer(), s.length());
}

/// A skeleton shape stream written field by field, as the skeleton export writes one, with the lods given
std::string handWrittenSkeleton(std::vector<NL3D::CSkeletonShape::CLod> lods)
{
	NLMISC::CMemStream s(false);
	s.serialCheck(NELID("PAHS"));
	// the polymorphic pointer: its id, then its class
	uint64 id = 1;
	s.serial(id);
	std::string className = "CSkeletonShape";
	s.serial(className);
	(void)s.serialVersion(1);
	std::vector<NL3D::CBoneBase> bones = lodBones();
	s.serialCont(bones);
	std::map<std::string, uint32> boneMap;
	for (uint32 i = 0; i < bones.size(); ++i)
		boneMap[bones[i].Name] = i;
	s.serialCont(boneMap);
	s.serialCont(lods);
	return std::string((const char *)s.buffer(), s.length());
}

/// The lod of 0 m, every bone kept, as the build makes it
std::vector<NL3D::CSkeletonShape::CLod> oneLod()
{
	std::vector<NL3D::CSkeletonShape::CLod> lods(1);
	lods[0].Distance = 0.f;
	lods[0].ActiveBones.resize(lodBones().size(), 0xFF);
	return lods;
}

/// Reads a shape stream; the shape, or the exception that refused it
NL3D::IShape *readShape(const std::string &bytes, std::string &refused)
{
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream ss;
	try
	{
		ss.serial(s);
	}
	catch (const NLMISC::EStream &e)
	{
		refused = e.what();
		return nullptr;
	}
	return ss.getShapePointer();
}

/// The warnings logged while it lives
class CWarnings
{
public:
	CWarnings()
	    : m_Override((NLMISC::createDebug(), &m_Log))
	{
		m_Log.addDisplayer(&m_Displayer);
	}
	~CWarnings() { m_Log.removeDisplayer(&m_Displayer); }

	/// The asset errors among them
	std::vector<std::string> assetErrors()
	{
		std::vector<std::string> result;
		const std::deque<std::string> &strings = m_Displayer.lockStrings();
		for (size_t i = 0; i < strings.size(); ++i)
			if (strings[i].find("ASSET ERROR") != std::string::npos)
				result.push_back(strings[i]);
		m_Displayer.unlockStrings();
		return result;
	}

private:
	NLMISC::CLightMemDisplayer m_Displayer;
	NLMISC::CLog m_Log;
	NLMISC::CNLWarningOverride m_Override;
};

class CRegister3d : public testing::Environment
{
public:
	void SetUp() override { NL3D::registerSerial3d(); }
};
testing::Environment *const s_Register3d = testing::AddGlobalTestEnvironment(new CRegister3d);

} // namespace

TEST(CUT3DSkeletonShape, theLodsOfABuiltSkeletonGoThroughItsFile)
{
	NLMISC::CSmartPtr<NL3D::CSkeletonShape> built = new NL3D::CSkeletonShape();
	built->build(lodBones());
	std::string refused;
	NLMISC::CSmartPtr<NL3D::IShape> read = readShape(shapeBytes(built), refused);
	ASSERT_TRUE(read) << refused;
	NL3D::CSkeletonShape *skeleton = dynamic_cast<NL3D::CSkeletonShape *>((NL3D::IShape *)read);
	ASSERT_TRUE(skeleton);
	ASSERT_EQ(3u, skeleton->getNumLods());
	const float distances[] = { 0.f, 10.f, 20.f };
	// the bones each lod keeps: root, arm, hand, head
	const uint8 kept[3][4] = { { 0xFF, 0xFF, 0xFF, 0xFF }, { 0xFF, 0, 0, 0xFF }, { 0xFF, 0, 0, 0 } };
	for (uint l = 0; l < 3; ++l)
	{
		SCOPED_TRACE(l);
		EXPECT_EQ(distances[l], skeleton->getLod(l).Distance);
		ASSERT_EQ(4u, skeleton->getLod(l).ActiveBones.size());
		for (uint b = 0; b < 4; ++b)
			EXPECT_EQ(kept[l][b], skeleton->getLod(l).ActiveBones[b]) << b;
	}
	// the lod of a distance: the last one that begins at it or before, at and around each boundary
	const float asked[] = { -1.f, 0.f, 9.99f, 10.f, 10.01f, 19.99f, 20.f, 20.01f, 1000.f };
	const uint expected[] = { 0, 0, 0, 1, 1, 1, 2, 2, 2 };
	for (uint i = 0; i < sizeof(asked) / sizeof(asked[0]); ++i)
		EXPECT_EQ(expected[i], skeleton->getLodForDistance(asked[i])) << asked[i];
}

TEST(CUT3DSkeletonShape, aStreamWithoutALevelOfDetailIsRefused)
{
	// the stream written by hand reads with the lod the build makes
	{
		std::string refused;
		NLMISC::CSmartPtr<NL3D::IShape> read = readShape(handWrittenSkeleton(oneLod()), refused);
		ASSERT_TRUE(read) << refused;
		NL3D::CSkeletonShape *skeleton = dynamic_cast<NL3D::CSkeletonShape *>((NL3D::IShape *)read);
		ASSERT_TRUE(skeleton);
		EXPECT_EQ(1u, skeleton->getNumLods());
		EXPECT_EQ(0u, skeleton->getLodForDistance(50.f));
	}
	// without one it is refused, with an asset error that says what to do
	CWarnings warnings;
	std::string refused;
	NL3D::IShape *read = readShape(handWrittenSkeleton(std::vector<NL3D::CSkeletonShape::CLod>()), refused);
	EXPECT_FALSE(read);
	EXPECT_NE(std::string::npos, refused.find("level of detail")) << refused;
	const std::vector<std::string> errors = warnings.assetErrors();
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("no level of detail")) << errors[0];
	EXPECT_NE(std::string::npos, errors[0].find("skeleton export")) << errors[0];
}

TEST(CUT3DSkeletonShape, theShapeBankLeavesOutASkeletonWithoutALevelOfDetail)
{
	NLUTPIPELINE::CScratchDir scratch("skeleton_shape");
	scratch.write("ut_skeleton_without_lod.skel", handWrittenSkeleton(std::vector<NL3D::CSkeletonShape::CLod>()));
	NLMISC::CSmartPtr<NL3D::CSkeletonShape> built = new NL3D::CSkeletonShape();
	built->build(lodBones());
	scratch.write("ut_skeleton_with_lods.skel", shapeBytes(built));
	NLMISC::CPath::addSearchPath(scratch.dir(), false, false);

	NL3D::CShapeBank bank;
	{
		// not loaded, as a file that cannot be opened, with the asset error that names the file
		CWarnings warnings;
		EXPECT_NO_THROW(bank.load("ut_skeleton_without_lod.skel"));
		EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_skeleton_without_lod.skel"));
		const std::vector<std::string> errors = warnings.assetErrors();
		ASSERT_FALSE(errors.empty());
		for (size_t i = 0; i < errors.size(); ++i)
			EXPECT_NE(std::string::npos, errors[i].find("ut_skeleton_without_lod.skel")) << errors[i];
	}
	bank.load("ut_skeleton_with_lods.skel");
	EXPECT_EQ(NL3D::CShapeBank::Present, bank.getPresentState("ut_skeleton_with_lods.skel"));
	NLMISC::CPath::clearMap();
}

TEST(CUT3DSkeletonShape, theAsynchronousLoadLeavesOutASkeletonWithoutALevelOfDetail)
{
	// the loading thread refuses the file as it refuses one it does not find, and goes on
	NLUTPIPELINE::CScratchDir scratch("skeleton_shape_async");
	scratch.write("ut_skeleton_without_lod_async.skel", handWrittenSkeleton(std::vector<NL3D::CSkeletonShape::CLod>()));
	NLMISC::CSmartPtr<NL3D::CSkeletonShape> built = new NL3D::CSkeletonShape();
	built->build(lodBones());
	scratch.write("ut_skeleton_with_lods_async.skel", shapeBytes(built));
	NLMISC::CPath::addSearchPath(scratch.dir(), false, false);

	NL3D::CShapeBank bank;
	const char *const names[] = { "ut_skeleton_without_lod_async.skel", "ut_skeleton_with_lods_async.skel" };
	const NL3D::CShapeBank::TShapeState expected[] = { NL3D::CShapeBank::AsyncLoad_Error, NL3D::CShapeBank::Present };
	for (uint i = 0; i < 2; ++i)
	{
		SCOPED_TRACE(names[i]);
		CWarnings warnings;
		bank.loadAsync(names[i], nullptr, NLMISC::CVector::Null, nullptr, 0);
		NL3D::CShapeBank::TShapeState state = bank.getPresentState(names[i]);
		for (uint wait = 0; wait < 1000 && state != NL3D::CShapeBank::AsyncLoad_Error && state != NL3D::CShapeBank::Present; ++wait)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
			bank.processWaitingShapes();
			state = bank.getPresentState(names[i]);
		}
		EXPECT_EQ(expected[i], state);
		const std::vector<std::string> errors = warnings.assetErrors();
		EXPECT_EQ(i == 0, !errors.empty());
		for (size_t e = 0; e < errors.size(); ++e)
			EXPECT_NE(std::string::npos, errors[e].find(names[i])) << errors[e];
	}
	bank.cancelLoadAsync(names[0]);
	NL3D::CAsyncFileManager3D::terminate();
	NLMISC::CAsyncFileManager::terminate();
	NLMISC::CPath::clearMap();
}

/* end of file */
