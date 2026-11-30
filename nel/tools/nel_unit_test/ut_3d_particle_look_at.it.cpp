/**
 * \file ut_3d_particle_look_at.it.cpp
 * \brief Look-at particles face the camera of every render of a frame, drawn with the drivers of the
 * build into a window that is never shown.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * A particle system with one look-at particle (a square billboard) stands still while the camera
 * turns around it. A frame renders the scene the ways the client does: once; once per eye with two
 * cameras; a water reflection pass through the mirrored camera before the view; one reflection pass
 * before each eye; and several renders of one animation step with the camera turning between them.
 * After each render the pixels of its view are counted: a billboard that faces the camera of that
 * render covers a square of known size, one that faces another camera covers less, down to a line
 * when it is seen edge on.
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
#include <string>
#include <vector>

#include <nel/misc/types_nl.h>
#include <nel/misc/aabbox.h>
#include <nel/misc/app_context.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/matrix.h>
#include <nel/misc/vector.h>
#include <nel/misc/vector_2f.h>

#include <nel/3d/driver.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/primitive_profile.h>
#include <nel/3d/ps_face_look_at.h>
#include <nel/3d/ps_located.h>
#include <nel/3d/scene.h>
#include <nel/3d/scene_user.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/u_camera.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/u_instance.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/viewport.h>
#include <nel/3d/water_reflection_manager.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

// A view is a square of this many pixels; the window holds two side by side
const uint32 s_ViewSize = 128;
// The camera turns around the system at this distance, looking down at it at this angle
const float s_Distance = 10.f;
const float s_Pitch = (float)NLMISC::Pi / 6.f;
const float s_Fov = (float)NLMISC::Pi / 3.f;
// The particle is a square of twice this size
const float s_HalfSide = 2.f;
// The water plane of the reflection passes, below the particle
const float s_WaterZ = -3.f;
// Frames per case, and the turn of the camera from one to the next
const uint s_NumFrames = 8;
const float s_YawStep = (float)NLMISC::Pi * 37.f / 180.f;
// The second camera of a frame looks from a quarter turn further: a billboard that still faced
// the first camera would show about a quarter of its area to it
const float s_SecondViewYaw = (float)NLMISC::Pi / 2.f;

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

#ifdef NL_OS_WINDOWS
/// A top level window that is never shown, with a child window a driver draws into
class CHiddenDriverWindow
{
public:
	CHiddenDriverWindow(int width, int height)
	{
		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.style = CS_DBLCLKS;
		windowClass.lpfnWndProc = DefWindowProcW;
		windowClass.hInstance = GetModuleHandleW(nullptr);
		windowClass.lpszClassName = L"nl_ut_3d_particle_look_at";
		RegisterClassExW(&windowClass);
		// no WS_VISIBLE on the top level window, and nothing shows it
		m_TopLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
		    nullptr, nullptr, windowClass.hInstance, nullptr);
		if (m_TopLevel)
			m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width,
			    height, m_TopLevel, nullptr, windowClass.hInstance, nullptr);
		if (!m_Child)
			m_Error = NLMISC::toString("The hidden window could not be made (error %u).", (uint)GetLastError());
	}
	~CHiddenDriverWindow()
	{
		if (m_TopLevel)
			DestroyWindow(m_TopLevel);
	}
	bool isValid() const { return m_Child != nullptr && !IsWindowVisible(m_TopLevel); }
	const std::string &error() const { return m_Error; }
	nlWindow child() const { return m_Child; }

private:
	HWND m_TopLevel = nullptr;
	HWND m_Child = nullptr;
	std::string m_Error;
};
#endif

enum TArrangement
{
	OneRender, // one render per frame
	TwoViews, // two renders per frame with two cameras, as the eyes of a stereo display
	ReflectionFirst, // a water reflection pass through the mirrored camera, then the view
	TwoViewsReflections, // per eye: its water reflection pass, then the eye
	RendersOfOneStep, // several renders of one animation step, the camera turning between them
};

struct CCase
{
	NL3D::UDriver::TDriver Driver;
	NL3D::CParticleSystem::TAnimType AnimType;
	TArrangement Arrangement;
};

const char *driverName(NL3D::UDriver::TDriver driver)
{
	switch (driver)
	{
	case NL3D::UDriver::OpenGl:
		return "OpenGl";
	case NL3D::UDriver::OpenGl3:
		return "OpenGl3";
	case NL3D::UDriver::Direct3d:
		return "Direct3d";
	default:
		return "Other";
	}
}

/// Whether this build has the driver; the test depends on the drivers it has, so a missing library is a fault
bool driverBuilt(NL3D::UDriver::TDriver driver)
{
	switch (driver)
	{
	case NL3D::UDriver::OpenGl:
#ifdef NL_UT_DRIVER_OPENGL
		return true;
#else
		return false;
#endif
	case NL3D::UDriver::OpenGl3:
#ifdef NL_UT_DRIVER_OPENGL3
		return true;
#else
		return false;
#endif
	case NL3D::UDriver::Direct3d:
#ifdef NL_UT_DRIVER_DIRECT3D
		return true;
#else
		return false;
#endif
	default:
		return false;
	}
}

const char *animTypeName(NL3D::CParticleSystem::TAnimType animType)
{
	switch (animType)
	{
	case NL3D::CParticleSystem::AnimVisible:
		return "AnimVisible";
	case NL3D::CParticleSystem::AnimInCluster:
		return "AnimInCluster";
	case NL3D::CParticleSystem::AnimAlways:
		return "AnimAlways";
	default:
		return "Other";
	}
}

const char *arrangementName(TArrangement arrangement)
{
	switch (arrangement)
	{
	case OneRender:
		return "OneRender";
	case TwoViews:
		return "TwoViews";
	case ReflectionFirst:
		return "ReflectionFirst";
	case TwoViewsReflections:
		return "TwoViewsReflections";
	case RendersOfOneStep:
		return "RendersOfOneStep";
	default:
		return "Other";
	}
}

/// A system with one look-at particle that lives forever at its origin, drawn at full detail
NL3D::CParticleSystemShape *buildLookAtShape(NL3D::CParticleSystem::TAnimType animType)
{
	NL3D::CParticleSystem ps;
	ps.setAnimType(animType);
	ps.enableLoadBalancing(false);
	ps.setMaxViewDist(100.f);
	ps.setAutoComputeBBox(false);
	NLMISC::CAABBox box;
	box.setCenter(NLMISC::CVector::Null);
	box.setHalfSize(NLMISC::CVector(s_HalfSide, s_HalfSide, s_HalfSide) * 1.5f);
	ps.setPrecomputedBBox(box);
	NL3D::CPSLocated *located = new NL3D::CPSLocated();
	located->setLastForever();
	ps.attach(located);
	NL3D::CPSFaceLookAt *lookAt = new NL3D::CPSFaceLookAt();
	lookAt->setSize(s_HalfSide);
	lookAt->setColor(NLMISC::CRGBA::White);
	located->bind(lookAt);
	located->newElement(NLMISC::CVector::Null, NLMISC::CVector::Null, nullptr, 0, NL3D::PSFXWorldMatrix, false);
	NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape();
	shape->buildFromPS(ps);
	return shape;
}

/// A camera on a circle around the origin, looking at it from above
NLMISC::CMatrix orbitCamera(float yaw)
{
	const NLMISC::CVector pos(s_Distance * cosf(s_Pitch) * sinf(yaw), -s_Distance * cosf(s_Pitch) * cosf(yaw), s_Distance * sinf(s_Pitch));
	const NLMISC::CVector j = (-pos).normed();
	const NLMISC::CVector i = (j ^ NLMISC::CVector::K).normed();
	const NLMISC::CVector k = i ^ j;
	NLMISC::CMatrix m;
	m.identity();
	m.setRot(i, j, k);
	m.setPos(pos);
	return m;
}

/// Pixels of a square that faces the camera
float facingPixels()
{
	const float side = (float)s_ViewSize * (2.f * s_HalfSide) / (2.f * s_Distance * tanf(s_Fov * 0.5f));
	return side * side;
}

/// The lit pixels of a view
uint countLitPixels(const NLMISC::CBitmap &frame, uint view)
{
	uint count = 0;
	const uint x0 = view * s_ViewSize;
	for (uint y = 0; y < s_ViewSize && y < frame.getHeight(); ++y)
	{
		for (uint x = x0; x < x0 + s_ViewSize && x < frame.getWidth(); ++x)
		{
			if (frame.getPixelColor(x, y).R > 127)
				++count;
		}
	}
	return count;
}

/// The viewport of a view in the window
NL3D::CViewport viewViewport(uint view)
{
	NL3D::CViewport viewport;
	viewport.init(0.5f * (float)view, 0.f, 0.5f, 1.f);
	return viewport;
}

class CLookAtRenders
{
public:
	CLookAtRenders()
	    : m_Driver(nullptr)
	    , m_Scene(nullptr)
	    , m_Time(0.0)
	{
	}

	~CLookAtRenders() { release(); }

	/// Driver, scene and system; false with the reason when the driver cannot draw here
	bool init(const CCase &c, nlWindow window, std::string &error)
	{
		try
		{
			m_Driver = NL3D::UDriver::createDriver(0, c.Driver);
		}
		catch (const NLMISC::Exception &e)
		{
			error = NLMISC::toString("The %s driver cannot be loaded: %s", driverName(c.Driver), e.what());
			m_Driver = nullptr;
			return false;
		}
		if (!m_Driver)
		{
			error = NLMISC::toString("The %s driver cannot be loaded.", driverName(c.Driver));
			return false;
		}
		if (!m_Driver->setDisplay(window, NL3D::UDriver::CMode((uint16)(2 * s_ViewSize), (uint16)s_ViewSize, 32, true), false, true))
		{
			error = NLMISC::toString("The %s driver cannot draw into the hidden window (its log says why).", driverName(c.Driver));
			return false;
		}
#ifdef NL_OS_WINDOWS
		// The driver learns the size of a window it did not create from WM_SIZE, which reaches it
		// only through its window procedure: nothing passes the messages of the hidden window on
		NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
		typedef void (*TWindowProc)(NL3D::IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)driver->getWindowProc();
		if (proc)
			proc(driver, (HWND)window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(2 * s_ViewSize, s_ViewSize));
#endif
		m_Scene = m_Driver->createScene(false);
		NL3D::CScene &scene = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene();
		const std::string shapeName = NLMISC::toString("ut_look_at_%s.ps", animTypeName(c.AnimType));
		scene.getShapeBank()->add(shapeName, buildLookAtShape(c.AnimType));
		m_Instance = m_Scene->createInstance(shapeName);
		if (m_Instance.empty())
		{
			error = "The particle system has no instance.";
			return false;
		}
		m_Instance.setTransformMode(NL3D::UTransformable::DirectMatrix);
		m_Instance.setMatrix(NLMISC::CMatrix::Identity);
		m_Camera = m_Scene->getCam();
		m_Camera.setTransformMode(NL3D::UTransformable::DirectMatrix);
		m_Camera.setPerspective(s_Fov, 1.f, 0.1f, 1000.f);
		return true;
	}

	void release()
	{
		if (m_Scene)
		{
			if (!m_Instance.empty())
				m_Scene->deleteInstance(m_Instance);
			m_Driver->deleteScene(m_Scene);
			m_Scene = nullptr;
		}
		if (m_Driver)
		{
			m_Driver->release();
			delete m_Driver;
			m_Driver = nullptr;
		}
	}

	NL3D::UDriver &driver() { return *m_Driver; }
	NL3D::UScene &scene() { return *m_Scene; }

	/// A new animation step of the scene
	void animate()
	{
		m_Time += 0.04;
		m_Scene->animate(m_Time);
	}

	void clear()
	{
		m_Driver->setViewport(NL3D::CViewport());
		m_Driver->clearBuffers(NLMISC::CRGBA(0, 0, 0, 255));
	}

	/// The camera of a view, as the render loop of the client sets it up for each of its passes
	void setView(uint view, float yaw)
	{
		const NL3D::CViewport viewport = viewViewport(view);
		m_Driver->setViewport(viewport);
		m_Scene->setViewport(viewport);
		m_Camera.setMatrix(orbitCamera(yaw));
	}

	/// One render of the scene in two parts, as the client renders it; keepTrav for all but the
	/// last render of a frame
	void render(bool doTrav, bool keepTrav)
	{
		m_Scene->beginPartRender();
		m_Scene->renderPart(NL3D::UScene::RenderOpaque, true, doTrav, keepTrav);
		m_Scene->renderPart((NL3D::UScene::TRenderPart)(NL3D::UScene::RenderTransparent | NL3D::UScene::RenderFlare), true, doTrav, keepTrav);
		m_Scene->endPartRender(!keepTrav, true, keepTrav);
	}

	/// The reflection pass of the current view, rendered as the client renders it; the number of
	/// quads it drew
	uint renderReflection()
	{
		NL3D::CPrimitiveProfile before, after, unused;
		m_Driver->profileRenderedPrimitives(before, unused);
		NL3D::UWaterReflectionInfo info;
		m_Scene->beginWaterReflectionPass(0, info);
		render(false, true);
		m_Scene->endWaterReflectionPass(0);
		m_Driver->profileRenderedPrimitives(after, unused);
		// the OpenGL drivers count the quads, Direct3D two triangles for each
		return (after.NQuads - before.NQuads) + (after.NTriangles - before.NTriangles) / 2;
	}

	/// What the water of the scene would report in the main view: the plane below the system, over
	/// the whole view, so that the reflected view is the whole mirrored frustum
	void reportWater()
	{
		NL3D::CScene &scene = static_cast<NL3D::CSceneUser *>(m_Scene)->getScene();
		scene.getWaterReflectionManager().reportVisibleSurface(s_WaterZ, 1.f, NLMISC::CVector2f(0.f, 0.f), NLMISC::CVector2f(1.f, 1.f), true);
	}

private:
	NL3D::UDriver *m_Driver;
	NL3D::UScene *m_Scene;
	NL3D::UInstance m_Instance;
	NL3D::UCamera m_Camera;
	double m_Time;
};

class CUT3DParticleLookAt : public ::testing::TestWithParam<CCase>
{
};

/// The billboard of a view faces the camera of that view: the pixels of the square it is from there
void expectFacing(const NLMISC::CBitmap &frame, uint view, uint frameIndex, float yaw, const char *render)
{
	const float expected = facingPixels();
	const uint lit = countLitPixels(frame, view);
	EXPECT_GE((float)lit, 0.85f * expected) << "frame " << frameIndex << ", " << render << " (camera at " << (int)(yaw * 180.f / NLMISC::Pi) % 360
	                                        << " degrees): " << lit << " pixels lit, a billboard that faces this camera covers " << (int)expected;
	EXPECT_LE((float)lit, 1.15f * expected) << "frame " << frameIndex << ", " << render << ": " << lit << " pixels lit, a billboard that faces this camera covers "
	                                        << (int)expected;
}

TEST_P(CUT3DParticleLookAt, billboardsFaceTheCameraOfEachRender)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden native window of this test is made on Windows only";
#else
	const CCase c = GetParam();
	if (!driverBuilt(c.Driver))
		GTEST_SKIP() << "this build has no " << driverName(c.Driver) << " driver";

	CHiddenDriverWindow window(2 * s_ViewSize, s_ViewSize);
	ASSERT_TRUE(window.isValid()) << window.error();
	CLookAtRenders renders;
	std::string error;
	ASSERT_TRUE(renders.init(c, window.child(), error)) << error;

	const bool reflections = c.Arrangement == ReflectionFirst || c.Arrangement == TwoViewsReflections;
	const uint numViews = (c.Arrangement == TwoViews || c.Arrangement == TwoViewsReflections) ? 2 : 1;
	NLMISC::CBitmap frame;

	if (reflections)
	{
		// The passes of a frame are chosen from what the water reported in the frame before
		renders.animate();
		renders.clear();
		EXPECT_EQ(renders.scene().beginWaterReflectionPasses(), 0u);
		renders.setView(0, 0.f);
		renders.render(true, false);
		renders.scene().endWaterReflectionPasses();
		renders.reportWater();
		renders.driver().swapBuffers();
	}

	for (uint f = 0; f < s_NumFrames; ++f)
	{
		const float yaw = s_YawStep * (float)f;
		if (c.Arrangement == RendersOfOneStep)
		{
			// one step, then the camera turns from render to render
			renders.animate();
			for (uint r = 0; r < 3; ++r)
			{
				const float renderYaw = yaw + s_SecondViewYaw * (float)r;
				renders.clear();
				renders.setView(0, renderYaw);
				renders.render(r == 0, r != 2);
				renders.driver().getBuffer(frame);
				expectFacing(frame, 0, f, renderYaw, NLMISC::toString("render %u of the step", r).c_str());
				renders.driver().swapBuffers();
			}
			continue;
		}

		renders.animate();
		renders.clear();
		uint numPasses = 0;
		if (reflections)
		{
			// the camera of the frame is set up before the passes are chosen
			renders.setView(0, yaw);
			numPasses = renders.scene().beginWaterReflectionPasses();
			if (numPasses == 0)
				GTEST_SKIP() << "the " << driverName(c.Driver) << " driver renders no water reflection (no user clip planes with vertex programs)";
			ASSERT_EQ(numPasses, 1u);
		}
		for (uint v = 0; v < numViews; ++v)
		{
			const float viewYaw = yaw + s_SecondViewYaw * (float)v;
			if (reflections)
			{
				// the billboard is drawn in the reflection, facing the mirrored camera, before the view
				renders.scene().setWaterReflectionView(v);
				renders.setView(v, viewYaw);
				EXPECT_GT(renders.renderReflection(), 0u) << "frame " << f << ": the reflection pass of view " << v << " draws no billboard";
			}
			renders.setView(v, viewYaw);
			renders.render(v == 0, v + 1 != numViews);
		}
		if (reflections)
		{
			renders.scene().endWaterReflectionPasses();
			renders.reportWater();
		}
		renders.driver().getBuffer(frame);
		ASSERT_EQ(frame.getWidth(), 2 * s_ViewSize);
		ASSERT_EQ(frame.getHeight(), s_ViewSize);
		for (uint v = 0; v < numViews; ++v)
			expectFacing(frame, v, f, yaw + s_SecondViewYaw * (float)v, v == 0 ? "first view" : "second view");
		renders.driver().swapBuffers();
	}
#endif
}

std::vector<CCase> allCases()
{
	std::vector<CCase> cases;
	const NL3D::UDriver::TDriver drivers[] = { NL3D::UDriver::OpenGl, NL3D::UDriver::OpenGl3, NL3D::UDriver::Direct3d };
	const NL3D::CParticleSystem::TAnimType animTypes[] = { NL3D::CParticleSystem::AnimVisible, NL3D::CParticleSystem::AnimInCluster,
		NL3D::CParticleSystem::AnimAlways };
	const TArrangement arrangements[] = { OneRender, TwoViews, ReflectionFirst, TwoViewsReflections, RendersOfOneStep };
	for (uint d = 0; d < sizeof(drivers) / sizeof(drivers[0]); ++d)
	{
		for (uint a = 0; a < sizeof(animTypes) / sizeof(animTypes[0]); ++a)
		{
			for (uint r = 0; r < sizeof(arrangements) / sizeof(arrangements[0]); ++r)
			{
				CCase c;
				c.Driver = drivers[d];
				c.AnimType = animTypes[a];
				c.Arrangement = arrangements[r];
				cases.push_back(c);
			}
		}
	}
	return cases;
}

std::string caseName(const ::testing::TestParamInfo<CCase> &info)
{
	return std::string(driverName(info.param.Driver)) + "_" + animTypeName(info.param.AnimType) + "_" + arrangementName(info.param.Arrangement);
}

INSTANTIATE_TEST_SUITE_P(Renders, CUT3DParticleLookAt, ::testing::ValuesIn(allCases()), caseName);

} // namespace
