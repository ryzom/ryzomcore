/**
 * \file ut_3d_animation_read.test.cpp
 * \brief An animation read from bytes that do not hold one whole: a stream error with the reason, before anything uses its
 * tracks; one read from the bytes it wrote is the same animation.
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
#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/stream.h>

#include <nel/3d/animation.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/track.h>

#include <cfloat>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

/// The bytes of an animation as CAnimation::serial writes them: its name, the ids of the names of its tracks, the tracks
/// (each object a stream holds once, by its id), its minimum end time and the shapes of its skeleton spawn script
std::vector<uint8> animationBytes(const std::map<std::string, uint32> &ids, std::vector<NLMISC::IStreamable *> objects)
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
	return std::vector<uint8>(f.buffer(), f.buffer() + f.length());
}

NL3D::CTrackDefaultVector *vectorTrack(float x)
{
	NL3D::CTrackDefaultVector *track = new NL3D::CTrackDefaultVector();
	track->setDefaultValue(NLMISC::CVector(x, 2.f, 3.f));
	return track;
}

/// Reads an animation from the bytes; the stream error's text, empty when it read
std::string readAnimation(const std::vector<uint8> &bytes, NL3D::CAnimation *&animation)
{
	animation = new NL3D::CAnimation();
	try
	{
		NLMISC::CMemStream f(true);
		f.fill(&bytes[0], (uint32)bytes.size());
		animation->serial(f);
	}
	catch (const NLMISC::EStream &e)
	{
		return e.what();
	}
	return std::string();
}

} // namespace

// An animation with tracks of two names, written and read back: the same names, each with its track and its value
TEST(CUTAnimationRead, AnAnimationReadsBackAsItWasWritten)
{
	NL3D::registerSerial3d();
	NL3D::CAnimation written;
	written.addTrack("pos", vectorTrack(1.f));
	written.addTrack("scale", vectorTrack(5.f));
	NLMISC::CMemStream out(false);
	written.serial(out);
	NL3D::CAnimation *read = nullptr;
	const std::string error = readAnimation(std::vector<uint8>(out.buffer(), out.buffer() + out.length()), read);
	EXPECT_TRUE(error.empty()) << error;
	std::set<std::string> names;
	read->getTrackNames(names);
	EXPECT_EQ((std::set<std::string> { "pos", "scale" }), names);
	for (const char *name : { "pos", "scale" })
	{
		const uint id = read->getIdTrackByName(name);
		ASSERT_LT(id, 2u) << name;
		NLMISC::CVector value;
		ASSERT_TRUE(read->getTrack(id)->interpolate(0.f, value)) << name;
		EXPECT_EQ(std::string(name) == "pos" ? 1.f : 5.f, value.x) << name;
	}
	delete read;
}

// Bytes whose tracks the names do not match: a name with the number of a track the animation does not have, a track that holds no
// object, an object read as a track that is of another class, one object read twice as two tracks. Each is a stream error that says
// which, and the animation read so far is deleted as any other (each object it holds once)
TEST(CUTAnimationRead, TracksThatDoNotMatchTheirNamesAreAStreamError)
{
	NL3D::registerSerial3d();
	struct SCase
	{
		const char *Name;
		std::vector<uint8> Bytes;
		const char *Error;
	};
	NL3D::CTrackDefaultVector *twice = vectorTrack(1.f);
	NL3D::CTextureFile *texture = new NL3D::CTextureFile("not_a_track.tga");
	NL3D::CTrackDefaultVector *pos = vectorTrack(1.f);
	NL3D::CTrackDefaultVector *scale = vectorTrack(2.f);
	const SCase cases[] = {
		{ "a name of a track it does not have", animationBytes({ { "pos", 0 }, { "scale", 7 } }, { pos, scale }), "the track 'scale' is number 7 of 2 tracks" },
		{ "a track that holds no object", animationBytes({ { "pos", 0 }, { "scale", 1 } }, { pos, nullptr }), "track 1 holds no object" },
		{ "an object of another class", animationBytes({ { "pos", 0 }, { "scale", 1 } }, { pos, texture }), "an object of the class CTextureFile, which is not the class its reader takes" },
		{ "one object as two tracks", animationBytes({ { "pos", 0 }, { "scale", 1 } }, { twice, twice }), "track 1 is an object read before it" },
	};
	delete twice;
	delete texture;
	delete pos;
	delete scale;
	for (const SCase &c : cases)
	{
		NL3D::CAnimation *read = nullptr;
		const std::string error = readAnimation(c.Bytes, read);
		EXPECT_NE(error.find(c.Error), std::string::npos) << c.Name << ": " << (error.empty() ? std::string("read") : error);
		// (an animation read without the error may hold an object twice, or one that is no track: it is left)
		if (!error.empty())
			delete read;
	}
}
