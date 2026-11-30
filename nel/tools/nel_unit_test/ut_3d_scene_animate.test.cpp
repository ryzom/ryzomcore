/**
 * \file ut_3d_scene_animate.test.cpp
 * \brief The time of a scene's animate() for each kind of animation, without a driver: the default call against the
 * times the scene gave before it took flags, a kind left out and named again, the animated lightmaps.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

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

#include <cmath>
#include <cstdlib>
#include <vector>

#include <nel/misc/rgba.h>
#include <nel/misc/smart_ptr.h>

#include <nel/3d/animated_lightmap.h>
#include <nel/3d/animation.h>
#include <nel/3d/animation_playlist.h>
#include <nel/3d/animation_set.h>
#include <nel/3d/channel_mixer.h>
#include <nel/3d/key.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/track_keyframer.h>
#include <nel/3d/transform_shape.h>

using NL3D::CScene;
using NL3D::UScene;

namespace {

/// The times animate() gave before it took flags, worked out as it worked them out: the reference of the default call
struct CReferenceClock
{
	bool First = true;
	double Real = 0.0;
	double Current = 0.0;
	float Ellapsed = 0.f;

	void animate(double atTime)
	{
		if (First)
		{
			Real = atTime;
			Ellapsed = 0.01f;
			First = false;
		}
		else
		{
			Ellapsed = (float)(atTime - Real);
			if (Ellapsed < 0.0f)
				Ellapsed = 0.01f;
			Ellapsed = fabsf(Ellapsed);
			Real = atTime;
			Current += Ellapsed;
		}
	}
};

const UScene::TAnimateFlag s_Kinds[] = { UScene::AnimateFlares, UScene::AnimateShadowFades, UScene::AnimateParticles, UScene::AnimateWater,
	UScene::AnimateWind, UScene::AnimateAutoAnimations, UScene::AnimateLightmaps, UScene::AnimateTrails };
const uint s_NumKinds = sizeof(s_Kinds) / sizeof(s_Kinds[0]);

/// The times of the calls of a run: frames of a client, a call at the time of the call before, a time before it (the
/// patch of the old clock), a long frame, and frames again
std::vector<double> testTimes()
{
	std::vector<double> times;
	double t = 12.25;
	for (uint i = 0; i < 6; ++i)
	{
		times.push_back(t);
		t += 1.0 / 60.0;
	}
	times.push_back(times.back());
	times.push_back(times.back() - 0.005);
	t = times.back() + 1.75;
	times.push_back(t);
	for (uint i = 0; i < 6; ++i)
	{
		t += 1.0 / 30.0;
		times.push_back(t);
	}
	return times;
}

/// A scene without a driver
class CTestScene
{
public:
	CTestScene()
	{
		CScene::registerBasics();
		m_Scene = new CScene(false);
		m_Scene->initDefaultRoots();
	}
	~CTestScene() { delete m_Scene; }
	CScene &operator*() { return *m_Scene; }
	CScene *operator->() { return m_Scene; }

private:
	CScene *m_Scene;
};

/// Every kind and the scene's own time against the reference clock
void expectAsReference(CScene &scene, const CReferenceClock &reference, const char *what, uint call)
{
	EXPECT_EQ(scene.getEllapsedTime(), reference.Ellapsed) << what << ", call " << call;
	EXPECT_EQ(scene.getCurrentTime(), reference.Current) << what << ", call " << call;
	for (uint k = 0; k < s_NumKinds; ++k)
	{
		EXPECT_EQ(scene.getEllapsedTime(s_Kinds[k]), reference.Ellapsed) << what << ", call " << call << ", kind " << (uint)s_Kinds[k];
		EXPECT_EQ(scene.getCurrentTime(s_Kinds[k]), reference.Current) << what << ", call " << call << ", kind " << (uint)s_Kinds[k];
	}
}

} // namespace

// The call of before, and the same with every kind named, give the times the scene gave before it took flags, exactly:
// the scene's own time and that of every kind; each call is a frame
TEST(CUT3DSceneAnimate, theDefaultCallGivesTheTimesOfBefore)
{
	const std::vector<double> times = testTimes();
	for (uint form = 0; form < 2; ++form)
	{
		CTestScene scene;
		EXPECT_EQ(scene->getAnimateFlags(), (uint32)UScene::AnimateAll) << "before the first call";
		CReferenceClock reference;
		uint64 frame = scene->getFrameId();
		for (uint i = 0; i < times.size(); ++i)
		{
			if (form == 0)
				scene->animate(times[i]);
			else
				scene->animate(times[i], UScene::AnimateAll);
			reference.animate(times[i]);
			++frame;
			EXPECT_EQ(scene->getFrameId(), frame) << "call " << i;
			EXPECT_EQ(scene->getAnimateFlags(), (uint32)UScene::AnimateAll);
			expectAsReference(*scene, reference, form == 0 ? "animate(time)" : "animate(time, AnimateAll)", i);
		}
		// the run went through the cases of the old clock
		EXPECT_EQ(reference.Current, scene->getCurrentTime());
		EXPECT_GT(scene->getCurrentTime(), 1.75);
	}
}

// A kind left out of calls has no ellapsed time and its time stands still, while the scene's own time and the other kinds
// go on as before; named again, it goes on from where it stood by the time since the call before (one frame), not by the
// time it stood still; the frame id goes on with every call
TEST(CUT3DSceneAnimate, aKindLeftOutStandsStillAndGoesOn)
{
	const std::vector<double> times = testTimes();
	// left out of the calls from the third to the long frame and the one after it
	const uint leftFrom = 2, leftTo = 9;
	ASSERT_LT(leftTo + 1, times.size());
	for (uint k = 0; k < s_NumKinds; ++k)
	{
		const UScene::TAnimateFlag kind = s_Kinds[k];
		CTestScene scene;
		CReferenceClock reference;
		double kindTime = 0.0;
		uint64 frame = scene->getFrameId();
		for (uint i = 0; i < times.size(); ++i)
		{
			const bool leftOut = i >= leftFrom && i <= leftTo;
			const uint32 flags = leftOut ? (UScene::AnimateAll & ~(uint32)kind) : (uint32)UScene::AnimateAll;
			scene->animate(times[i], flags);
			reference.animate(times[i]);
			++frame;
			EXPECT_EQ(scene->getFrameId(), frame) << "kind " << (uint)kind << ", call " << i;
			EXPECT_EQ(scene->getAnimateFlags(), flags);
			EXPECT_EQ(scene->getEllapsedTime(), reference.Ellapsed) << "the scene's own time, kind " << (uint)kind << " left out, call " << i;
			EXPECT_EQ(scene->getCurrentTime(), reference.Current) << "the scene's own time, kind " << (uint)kind << " left out, call " << i;
			for (uint other = 0; other < s_NumKinds; ++other)
			{
				if (other == k)
					continue;
				EXPECT_EQ(scene->getEllapsedTime(s_Kinds[other]), reference.Ellapsed) << "kind " << (uint)s_Kinds[other] << ", call " << i;
				EXPECT_EQ(scene->getCurrentTime(s_Kinds[other]), reference.Current) << "kind " << (uint)s_Kinds[other] << ", call " << i;
			}
			if (leftOut)
			{
				EXPECT_EQ(scene->getEllapsedTime(kind), 0.f) << "kind " << (uint)kind << " left out, call " << i;
				EXPECT_EQ(scene->getCurrentTime(kind), kindTime) << "kind " << (uint)kind << " left out, call " << i;
			}
			else
			{
				EXPECT_EQ(scene->getEllapsedTime(kind), reference.Ellapsed) << "kind " << (uint)kind << ", call " << i;
				if (i > 0)
					kindTime += reference.Ellapsed;
				EXPECT_EQ(scene->getCurrentTime(kind), kindTime) << "kind " << (uint)kind << ", call " << i;
			}
			if (i == leftTo + 1)
			{
				// one frame of the client, not the two seconds it stood still
				EXPECT_FLOAT_EQ(scene->getEllapsedTime(kind), (float)(times[i] - times[i - 1])) << "kind " << (uint)kind;
				EXPECT_LT(scene->getEllapsedTime(kind), 0.1f) << "kind " << (uint)kind << " leapt ahead by the time it stood still";
				EXPECT_LT(scene->getCurrentTime(kind), scene->getCurrentTime() - 1.7) << "kind " << (uint)kind;
			}
		}
	}
}

// The first call may leave kinds out: they start with no time, and go on from 0 when they are named
TEST(CUT3DSceneAnimate, theFirstCallMayLeaveKindsOut)
{
	CTestScene scene;
	scene->animate(3.0, UScene::AnimateFlares);
	EXPECT_EQ(scene->getEllapsedTime(UScene::AnimateFlares), 0.01f) << "the first call gives the time of a frame";
	EXPECT_EQ(scene->getEllapsedTime(UScene::AnimateParticles), 0.f);
	EXPECT_EQ(scene->getEllapsedTime(), 0.01f);
	for (uint k = 0; k < s_NumKinds; ++k)
		EXPECT_EQ(scene->getCurrentTime(s_Kinds[k]), 0.0);
	scene->animate(3.5, UScene::AnimateAll);
	for (uint k = 0; k < s_NumKinds; ++k)
	{
		EXPECT_EQ(scene->getEllapsedTime(s_Kinds[k]), 0.5f);
		EXPECT_EQ(scene->getCurrentTime(s_Kinds[k]), 0.5);
	}
	// no kind at all: a frame of the scene all the same
	const uint64 frame = scene->getFrameId();
	scene->animate(4.0, 0);
	EXPECT_EQ(scene->getFrameId(), frame + 1);
	EXPECT_EQ(scene->getEllapsedTime(), 0.5f);
	EXPECT_EQ(scene->getCurrentTime(), 1.0);
	for (uint k = 0; k < s_NumKinds; ++k)
	{
		EXPECT_EQ(scene->getEllapsedTime(s_Kinds[k]), 0.f);
		EXPECT_EQ(scene->getCurrentTime(s_Kinds[k]), 0.5);
	}
}

// A shape that plays its animation by itself (the automatic animation set holds an animation of its name): the mixer the
// scene made for it takes the time of the automatic animations, wrapped by the length of the animation, and stands still
// while they are left out, at the time they stood at; a mixer the application gave the instance keeps the time the
// application set while they are left out, and takes the scene's time again when they are named
TEST(CUT3DSceneAnimate, automaticAnimationsStandStillAndLeaveTheApplicationsMixer)
{
	// a triangle whose animation moves it 1 m along x per second, over 4 seconds
	NL3D::CMesh::CMeshBuild build;
	build.VertexFlags = NL3D::CVertexBuffer::PositionFlag;
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	build.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	build.Faces.resize(1);
	build.Faces[0].MaterialId = 0;
	for (uint k = 0; k < 3; ++k)
		build.Faces[0].Corner[k].Vertex = (sint32)k;
	NL3D::CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	base.Materials[0].initUnlit();
	NL3D::CMesh *mesh = new NL3D::CMesh();
	mesh->build(base, build);
	mesh->setAutoAnim(true);
	NLMISC::CSmartPtr<NL3D::CAnimationSet> set = new NL3D::CAnimationSet();
	NL3D::CAnimation *animation = new NL3D::CAnimation();
	NL3D::CTrackKeyFramerLinearVector *track = new NL3D::CTrackKeyFramerLinearVector();
	NL3D::CKeyVector key;
	key.Value = NLMISC::CVector(0.f, 0.f, 0.f);
	track->addKey(key, 0.f);
	key.Value = NLMISC::CVector(4.f, 0.f, 0.f);
	track->addKey(key, 4.f);
	animation->addTrack(NL3D::ITransformable::getPosValueName(), track);
	set->addAnimation("ut_auto", animation);
	set->build();

	CTestScene scene;
	NL3D::CShapeBank bank;
	scene->setShapeBank(&bank);
	bank.add("ut_auto.shape", mesh);
	scene->setAutomaticAnimationSet(set);
	const uint32 notAutomatic = UScene::AnimateAll & ~(uint32)UScene::AnimateAutoAnimations;
	// the automatic animations at 1.5 seconds (from 0 at the first call) before the instance is made
	scene->animate(10.0);
	scene->animate(11.5);
	NL3D::CTransformShape *instance = scene->createInstance("ut_auto.shape");
	ASSERT_TRUE(instance != nullptr);
	ASSERT_TRUE(instance->getChannelMixerOwnerShip()) << "the scene made no mixer for the automatic animation";
	// the hierarchy traversal of a frame sets the time of the mixer and evaluates it
	const auto shownAt = [&instance]() {
		instance->traverseHrc();
		return instance->getPos().x;
	};

	// made while they are left out: the scene's mixer takes the time they stand at, from its first frame
	scene->animate(12.0, notAutomatic);
	EXPECT_NEAR(shownAt(), 1.5f, 1e-4f) << "a mixer made while the automatic animations are left out";
	scene->animate(12.5, notAutomatic);
	EXPECT_NEAR(shownAt(), 1.5f, 1e-4f);
	// named: on by the time since the call before, wrapped by the 4 seconds
	scene->animate(13.0);
	EXPECT_NEAR(shownAt(), 2.f, 1e-4f);
	scene->animate(17.25);
	EXPECT_NEAR(shownAt(), 2.25f, 1e-4f) << "6.25 seconds into an animation of 4";
	// left out: it stands still where it was, whatever time passes
	for (double t = 17.5; t < 19.25; t += 0.5)
	{
		scene->animate(t, notAutomatic);
		EXPECT_NEAR(shownAt(), 2.25f, 1e-4f) << "time " << t;
	}
	// named again: on from there by the time since the call before (0.75 s)
	scene->animate(19.75, UScene::AnimateAll);
	EXPECT_NEAR(shownAt(), 3.f, 1e-4f);

	// a mixer of the application: its time stays while the automatic animations are left out
	NL3D::CChannelMixer *mixer = new NL3D::CChannelMixer();
	mixer->setAnimationSet(set);
	instance->registerToChannelMixer(mixer, "");
	mixer->setSlotAnimation(0, 0);
	mixer->setSlotTime(0, 0.5f);
	EXPECT_FALSE(instance->getChannelMixerOwnerShip());
	scene->animate(20.25, notAutomatic);
	EXPECT_NEAR(shownAt(), 0.5f, 1e-4f) << "the scene set the time of the application's mixer";
	scene->animate(20.75, notAutomatic);
	EXPECT_NEAR(shownAt(), 0.5f, 1e-4f);
	// named, the scene sets it again: 7 seconds of automatic animation and the half second since the call before
	scene->animate(21.25, UScene::AnimateAll);
	EXPECT_NEAR(shownAt(), 3.5f, 1e-4f);
	// the mixer is the application's: it goes first, the instance does not delete it
	delete mixer;
	scene->deleteInstance(instance);
}

// The animated lightmaps of the automatic animation set: with every kind named they show the factor of the time given, as
// the scene evaluated them before (a playlist of the light's animation, repeated, evaluated at that time); left out they
// stand still; named again they go on from where they stood by the time since the call before
TEST(CUT3DSceneAnimate, theAnimatedLightmapsStandStillAndGoOn)
{
	// a light whose factor goes from black to white over 10 seconds
	NLMISC::CSmartPtr<NL3D::CAnimationSet> set = new NL3D::CAnimationSet();
	NL3D::CAnimation *animation = new NL3D::CAnimation();
	NL3D::CTrackKeyFramerLinearRGBA *track = new NL3D::CTrackKeyFramerLinearRGBA();
	NL3D::CKeyRGBA key;
	key.Value = NLMISC::CRGBA(0, 0, 0, 255);
	track->addKey(key, 0.f);
	key.Value = NLMISC::CRGBA(250, 250, 250, 255);
	track->addKey(key, 10.f);
	animation->addTrack("LightmapController.light0", track);
	set->addAnimation("lights", animation);
	set->build();

	// what the scene did for it before: the light's playlist evaluated at the time given
	NL3D::CAnimatedLightmap reference(0);
	reference.setName("LightmapController.light0");
	NL3D::CChannelMixer mixer;
	mixer.setAnimationSet(set);
	mixer.addChannel(reference.getName(), &reference, reference.getValue(NL3D::CAnimatedLightmap::FactorValue),
	    reference.getDefaultTrack(NL3D::CAnimatedLightmap::FactorValue), NL3D::CAnimatedLightmap::FactorValue, NL3D::CAnimatedLightmap::OwnerBit, false);
	NL3D::CAnimationPlaylist playlist;
	playlist.setAnimation(0, 0);
	playlist.setWrapMode(0, NL3D::CAnimationPlaylist::Repeat);
	const auto referenceAt = [&playlist, &mixer, &reference](double time) {
		playlist.setupMixer(mixer, time);
		mixer.eval(false);
		return reference.getFactor(0);
	};

	CTestScene scene;
	scene->setAutomaticAnimationSet(set);
	const sint light = scene->getAnimatedLightNameToIndex("light0");
	ASSERT_EQ(light, 0);

	// every kind named: the factor of the time given, over more than a loop of the animation
	double t = 1.0;
	for (uint i = 0; i < 28; ++i, t += 0.5)
	{
		scene->animate(t);
		EXPECT_TRUE(scene->getAnimatedLightFactor(light, 0) == referenceAt(t)) << "time " << t << ": " << scene->getAnimatedLightFactor(light, 0).toString() << " for "
		                                                                       << referenceAt(t).toString();
	}
	EXPECT_NE(referenceAt(t - 0.5).R, referenceAt(t - 1.0).R) << "the factor moves with the time";

	// left out: the factor of the last call named, while the time goes on
	const double stoodAt = t - 0.5;
	const NLMISC::CRGBA stood = scene->getAnimatedLightFactor(light, 0);
	for (uint i = 0; i < 6; ++i, t += 0.5)
	{
		scene->animate(t, UScene::AnimateAll & ~(uint32)UScene::AnimateLightmaps);
		EXPECT_TRUE(scene->getAnimatedLightFactor(light, 0) == stood) << "time " << t;
	}
	// named again: from where it stood, by the half second since the call before
	const double lastCall = t - 0.5;
	for (uint i = 0; i < 4; ++i, t += 0.5)
	{
		scene->animate(t, UScene::AnimateLightmaps);
		const NLMISC::CRGBA expected = referenceAt(stoodAt + (t - lastCall));
		const NLMISC::CRGBA shown = scene->getAnimatedLightFactor(light, 0);
		EXPECT_LE(std::abs((int)shown.R - (int)expected.R), 1) << "time " << t << ": " << shown.toString() << " for " << expected.toString();
		EXPECT_LE(std::abs((int)shown.G - (int)expected.G), 1) << "time " << t;
		EXPECT_LE(std::abs((int)shown.B - (int)expected.B), 1) << "time " << t;
	}
}
