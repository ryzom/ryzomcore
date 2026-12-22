/**
 * \file ut_3d_driver.it.cpp
 * \brief The 3D drivers on the graphics card of the machine that runs the tests: each driver in a window that
 * is never shown, what it logs while it starts, and small scenes drawn with it and read back.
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

#include "ut_3d_driver_support.h"
#include "ut_3d_mrm_levels.h"

#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/plane.h>
#include <nel/misc/time_nl.h>

#include <nel/3d/bloom_effect.h>
#include <nel/3d/camera.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/flare_model.h>
#include <nel/3d/flare_shape.h>
#include <nel/3d/frustum.h>
#include <nel/3d/gpu_skin_vp.h>
#include <nel/3d/landscape.h>
#include <nel/3d/landscape_def.h>
#include <nel/3d/landscapevb_allocator.h>
#include <nel/3d/vegetable_def.h>
#include <nel/3d/light.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mesh_multi_lod_instance.h>
#include <nel/3d/meshvp_per_pixel_light.h>
#include <nel/3d/meshvp_wind_tree.h>
#include <nel/3d/occlusion_query.h>
#include <nel/3d/primitive_profile.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/scene_user.h>
#include <nel/3d/scissor.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/skeleton_model.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/texture_blank.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_mem.h>
#include <nel/3d/texture_offscreen.h>
#include <nel/3d/transform_shape.h>
#include <nel/3d/u_bone.h>
#include <nel/3d/u_camera.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/u_instance.h>
#include <nel/3d/u_point_light.h>
#include <nel/3d/u_scene.h>
#include <nel/3d/u_skeleton.h>
#include <nel/3d/uniform_buffer.h>
#include <nel/3d/vertex_program.h>
#include <nel/3d/water_shape.h>

#include <gtest/gtest.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <sstream>

using namespace NLMISC;
using namespace NL3D;

namespace {

const uint32 s_Size = 128;
const CRGBA s_Background(20, 30, 40, 255);

/// A NeL context for the whole run
class CDriverTestEnvironment : public testing::Environment
{
public:
	void SetUp() override
	{
		m_Context = new CApplicationContext();
		createDebug();
		// the logs of the drivers go into the files of the output directory, the console keeps the results
		CLog *logs[4] = { DebugLog, InfoLog, WarningLog, ErrorLog };
		for (uint i = 0; i < 4; ++i)
			logs[i]->removeDisplayer("DEFAULT_SD");
	}
	void TearDown() override
	{
		delete m_Context;
		m_Context = nullptr;
	}

private:
	CApplicationContext *m_Context = nullptr;
};

testing::Environment *const s_Environment = testing::AddGlobalTestEnvironment(new CDriverTestEnvironment());

std::string logTypeName(CLog::TLogType type)
{
	switch (type)
	{
	case CLog::LOG_DEBUG:
		return "DBG";
	case CLog::LOG_INFO:
		return "INF";
	case CLog::LOG_WARNING:
		return "WRN";
	case CLog::LOG_ERROR:
		return "ERR";
	case CLog::LOG_ASSERT:
		return "AST";
	default:
		return "???";
	}
}

std::string formatLog(const std::vector<CLogCapture::CLine> &lines)
{
	std::string result;
	for (size_t i = 0; i < lines.size(); ++i)
		result += logTypeName(lines[i].Type) + " " + lines[i].Text + "\n";
	return result;
}

std::string formatDebugMessages(const std::vector<CGlDebugMessage> &messages)
{
	std::string result;
	for (size_t i = 0; i < messages.size(); ++i)
		result += toString("source 0x%x type 0x%x id %u severity 0x%x: %s\n", messages[i].Source, messages[i].Type, messages[i].Id,
		    messages[i].Severity, messages[i].Text.c_str());
	return result;
}

/// The lines that say something went wrong or that the driver chose a lesser path
std::vector<std::string> problemLines(const std::vector<CLogCapture::CLine> &lines)
{
	std::vector<std::string> result;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		const std::string lower = toLowerAscii(lines[i].Text);
		// allowed: the extensions the drivers look for and do without (an older card's or another vendor's)
		if (lower.find("opengl extension '") != std::string::npos && lower.find("' was not found") != std::string::npos)
			continue;
		if (lower.find("openggl extension '") != std::string::npos && lower.find("' was not found") != std::string::npos)
			continue;
		bool problem = lines[i].Type == CLog::LOG_WARNING || lines[i].Type == CLog::LOG_ERROR || lines[i].Type == CLog::LOG_ASSERT;
		problem = problem || lower.find("fall back") != std::string::npos || lower.find("falling back") != std::string::npos
		    || lower.find("failed") != std::string::npos;
		if (problem)
			result.push_back(logTypeName(lines[i].Type) + " " + lines[i].Text);
	}
	return result;
}

std::string formatProgramStats(const IDriver::CProgramStats &stats)
{
	return toString("combined programs %s, linked %s, clip planes in the %s; draws: %u linked, %u separable, %u separable because not linkable, %u per-material, %u failed; %u programs held",
	    stats.CombinedPrograms ? "yes" : "NO", stats.LinkedPrograms ? "yes" : "no", stats.PixelClipPlanes ? "pixel programs" : "vertex programs",
	    stats.LinkedDraws, stats.SeparableDraws, stats.UnlinkedDraws, stats.PerMaterialDraws, stats.FailedDraws, stats.HeldPrograms);
}

/** The programs a driver with programs of its own drew with since before: the combined programs only, never a fall
 * back to the programs generated for each material (a reference that the tests select where they compare it, see
 * testPerMaterialCases), no draw it could not set up. */
void checkProgramStats(IDriver *drv, const IDriver::CProgramStats &before, const char *what)
{
	IDriver::CProgramStats stats;
	if (!drv->getProgramStats(stats))
		return;
	EXPECT_TRUE(stats.CombinedPrograms) << what << ": the driver fell back to the programs of each material: " << formatProgramStats(stats);
	EXPECT_EQ(stats.PerMaterialDraws, before.PerMaterialDraws) << what << ": draws with the programs of each material: " << formatProgramStats(stats);
	EXPECT_EQ(stats.FailedDraws, before.FailedDraws) << what << ": draws whose programs could not be set up: " << formatProgramStats(stats);
	EXPECT_EQ(stats.UnlinkedDraws, before.UnlinkedDraws) << what << ": draws with programs that could not be linked: " << formatProgramStats(stats);
}

/// One shared driver for all the tests of a driver
template <TTestDriver D>
class CDriverIT : public testing::Test
{
public:
	static void SetUpTestSuite()
	{
		s_Driver = new CTestDriver();
		s_Skip.clear();
		s_Error.clear();
		TTicks start = CTime::getPerformanceTime();
		s_Open = s_Driver->open(D, s_Size, s_Size, s_Skip, s_Error);
		s_StartupSeconds = CTime::ticksToSecond(CTime::getPerformanceTime() - start);
		std::string text = toString("driver %s, open %s in %.3f s\n", testDriverName(D), s_Open ? "yes" : "no", s_StartupSeconds);
		if (!s_Skip.empty())
			text += "skipped: " + s_Skip + "\n";
		if (!s_Error.empty())
			text += "error: " + s_Error + "\n";
		if (s_Open)
		{
			text += toString("driver information: %s\n", s_Driver->driver()->getDriverInformation());
			text += toString("video card: %s\n", s_Driver->driver()->getVideocardInformation());
			text += s_Driver->glStrings();
			text += toString("GL debug output: %s\n", (s_Driver->diagnostics() & IDriver::DiagnosticDebugOutput) ? "in the log of the driver" : (s_Driver->debugOutputEnabled() ? "caught by the test" : "off"));
			IDriver::CProgramStats stats;
			if (s_Driver->driver()->getProgramStats(stats))
				text += "programs: " + formatProgramStats(stats) + "\n";
		}
		text += "--- startup log ---\n" + formatLog(s_Driver->startupLog());
		saveText(text, toString("%s_open.txt", testDriverName(D)));
	}

	static void TearDownTestSuite()
	{
		if (s_Driver)
		{
			std::string text = formatDebugMessages(s_Driver->debugMessages());
			saveText(text, toString("%s_gl_debug.txt", testDriverName(D)));
		}
		delete s_Driver;
		s_Driver = nullptr;
	}

protected:
	void SetUp() override
	{
		if (!s_Open)
		{
			if (!s_Skip.empty())
				GTEST_SKIP() << s_Skip;
			FAIL() << s_Error;
		}
		// (a test may have made a context of its own current)
		s_Driver->driver()->activate();
		m_LogStart = s_Driver->log().size();
		m_DebugStart = s_Driver->debugMessageCount();
		s_Driver->driver()->getProgramStats(m_StatsBefore);
	}

	void TearDown() override
	{
		if (!s_Open)
			return;
		const testing::TestInfo *info = testing::UnitTest::GetInstance()->current_test_info();
		std::vector<CLogCapture::CLine> lines = s_Driver->log().lines(m_LogStart);
		std::vector<CGlDebugMessage> messages = s_Driver->debugMessages(m_DebugStart);
		std::string text = "--- log ---\n" + formatLog(lines) + "--- GL debug ---\n" + formatDebugMessages(messages);
		saveText(text, toString("%s_%s.txt", testDriverName(D), info->name()));
		std::vector<std::string> problems = problemLines(lines);
		for (size_t i = 0; i < problems.size(); ++i)
			std::cout << "  [" << testDriverName(D) << " log] " << problems[i] << std::endl;
		for (size_t i = 0; i < messages.size(); ++i)
			std::cout << "  [" << testDriverName(D) << " GL debug] " << messages[i].Text << std::endl;
		checkProgramStats(s_Driver->driver(), m_StatsBefore, info->name());
	}

public:
	static CTestDriver *s_Driver;
	static bool s_Open;
	static std::string s_Skip;
	static std::string s_Error;
	static double s_StartupSeconds;
	size_t m_LogStart = 0;
	size_t m_DebugStart = 0;
	IDriver::CProgramStats m_StatsBefore;
};

template <TTestDriver D>
CTestDriver *CDriverIT<D>::s_Driver = nullptr;
template <TTestDriver D>
bool CDriverIT<D>::s_Open = false;
template <TTestDriver D>
std::string CDriverIT<D>::s_Skip;
template <TTestDriver D>
std::string CDriverIT<D>::s_Error;
template <TTestDriver D>
double CDriverIT<D>::s_StartupSeconds = 0.0;

typedef CDriverIT<TestDriverOpenGl> CUTDriverOpenGl;
typedef CDriverIT<TestDriverOpenGl3> CUTDriverOpenGl3;
typedef CDriverIT<TestDriverDirect3d> CUTDriverDirect3d;
typedef CDriverIT<TestDriverOpenGlEs3> CUTDriverOpenGlEs3;

// ***************************************************************************
// Helpers

void drawMesh(IDriver *drv, CVertexBuffer &vb, CIndexBuffer &ib, CMaterial &mat)
{
	CMatrix model;
	model.identity();
	drv->setupModelMatrix(model);
	drv->activeVertexBuffer(vb);
	drv->activeIndexBuffer(ib);
	drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
}

void beginFrame(IDriver *drv)
{
	drv->clear2D(s_Background);
	drv->clearZBuffer();
	drv->clearStencilBuffer();
}

void endFrame(IDriver *drv, CBitmap &picture)
{
	drv->getBuffer(picture);
	drv->swapBuffers();
}

/// A checker texture of 16x16 pixels, colours a and b, alpha 255 on a and 64 on b
CSmartPtr<ITexture> makeChecker(CRGBA a, CRGBA b, uint checks = 4)
{
	const uint size = 16;
	uint8 *pixels = new uint8[size * size * 4];
	for (uint y = 0; y < size; ++y)
	{
		for (uint x = 0; x < size; ++x)
		{
			bool first = (((x * checks) / size) + ((y * checks) / size)) % 2 == 0;
			CRGBA c = first ? a : b;
			uint8 *p = pixels + (y * size + x) * 4;
			p[0] = c.R;
			p[1] = c.G;
			p[2] = c.B;
			p[3] = first ? 255 : 64;
		}
	}
	CTextureMem *texture = new CTextureMem(pixels, size * size * 4, true, false, size, size);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	return texture;
}

CSmartPtr<ITexture> makeSolid(CRGBA c)
{
	const uint size = 4;
	uint8 *pixels = new uint8[size * size * 4];
	for (uint i = 0; i < size * size; ++i)
	{
		pixels[i * 4 + 0] = c.R;
		pixels[i * 4 + 1] = c.G;
		pixels[i * 4 + 2] = c.B;
		pixels[i * 4 + 3] = c.A;
	}
	CTextureMem *texture = new CTextureMem(pixels, size * size * 4, true, false, size, size);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	return texture;
}

CSmartPtr<ITexture> makeCube()
{
	CTextureCube *cube = new CTextureCube();
	const CRGBA colors[6] = { CRGBA(255, 0, 0), CRGBA(0, 255, 0), CRGBA(0, 0, 255), CRGBA(255, 255, 0), CRGBA(255, 0, 255), CRGBA(0, 255, 255) };
	for (uint f = 0; f < 6; ++f)
	{
		// a cube is shared by the names of its faces
		CSmartPtr<ITexture> face = makeSolid(colors[f]);
		static_cast<CTextureMem *>((ITexture *)face)->setShareName(toString("nl_3d_driver_it_cube_face_%u", f));
		cube->setTexture((CTextureCube::TFace)f, face);
	}
	// sharp edges between the faces: OpenGL ES and Direct3D filter across them, desktop OpenGL does not, and the
	// comparisons are about the directions looked up
	cube->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	return cube;
}

// ***************************************************************************
// Tests in a process of their own

#ifdef NL_OS_WINDOWS
/** Runs one test in a process of its own, out of the way of the other tests. The static objects of the engine (the
 * programs of the wind tree and the skinning inserts among them) hold the driver infos of the driver object that set
 * them up for as long as its display lives: another driver object alive at the same time, such as the shared driver of
 * a suite beside the driver of a scene test, would take them for its own. A display that goes takes its infos with it,
 * and the programs it could not build are tried again: the next driver object sets them up anew. Returns RunHere when
 * this is that process, RanElsewhere or SkippedElsewhere when the test ran in its own. */
enum TOwnProcess
{
	RunHere,
	RanElsewhere,
	SkippedElsewhere
};

TOwnProcess runInOwnProcess(const char *suite, const char *test)
{
	char value[8];
	if (GetEnvironmentVariableA("NL_3D_DRIVER_IT_OWN_PROCESS", value, sizeof(value)) > 0)
		return RunHere;
	char exe[MAX_PATH];
	GetModuleFileNameA(nullptr, exe, MAX_PATH);
	std::string command = toString("\"\"%s\" --gtest_filter=%s.%s\"", exe, suite, test);
	SetEnvironmentVariableA("NL_3D_DRIVER_IT_OWN_PROCESS", "1");
	FILE *child = _popen(command.c_str(), "r");
	SetEnvironmentVariableA("NL_3D_DRIVER_IT_OWN_PROCESS", nullptr);
	if (!child)
	{
		ADD_FAILURE() << "the process of " << suite << "." << test << " cannot be started";
		return RanElsewhere;
	}
	std::string output;
	char buffer[512];
	while (fgets(buffer, sizeof(buffer), child))
		output += buffer;
	const int code = _pclose(child);
	std::cout << output;
	if (output.find("[  SKIPPED ]") != std::string::npos && code == 0)
		return SkippedElsewhere;
	EXPECT_EQ(code, 0) << suite << "." << test << " failed in its own process";
	return RanElsewhere;
}
#endif

// ***************************************************************************
// Startup

template <TTestDriver D>
void testStartup(CDriverIT<D> &)
{
	CTestDriver *d = CDriverIT<D>::s_Driver;
	std::vector<std::string> problems = problemLines(d->startupLog());
	std::cout << "  " << testDriverName(D) << " started in " << CDriverIT<D>::s_StartupSeconds << " s" << std::endl;
	std::cout << "  " << d->driver()->getDriverInformation() << " / " << d->driver()->getVideocardInformation() << std::endl;
	std::cout << d->glStrings();
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " startup] " << problems[i] << std::endl;
	IDriver::CProgramStats stats;
	if (d->driver()->getProgramStats(stats))
	{
		std::cout << "  programs: " << formatProgramStats(stats) << std::endl;
		EXPECT_TRUE(stats.CombinedPrograms) << "the driver fell back to the programs of each material";
	}
	EXPECT_TRUE(problems.empty()) << problems.size() << " lines of the startup log say something failed or fell back (see " << testDriverName(D) << "_open.txt)";
}

// ***************************************************************************
// The report of the driver (IDriver::getDriverReport): what the driver draws through, what the application gets, what
// the device can do, and what the driver chose for its display, each choice logged once

template <TTestDriver D>
void testDriverReport(CDriverIT<D> &)
{
	CTestDriver *d = CDriverIT<D>::s_Driver;
	IDriver *drv = d->driver();
	CDriverReport report;
	drv->getDriverReport(report);
	saveText(report.toText(), toString("%s_report.txt", testDriverName(D)));
	std::cout << "  the report of the driver is in " << testDriverName(D) << "_report.txt: " << report.Entries.size() << " lines, "
	          << report.Extensions.size() << " extensions" << std::endl;

	EXPECT_EQ(report.DisplayState, CDriverReport::DisplayStarted);
	EXPECT_TRUE(report.DisplayFailure.empty()) << report.DisplayFailure;
	EXPECT_EQ(report.getValue("driver"), drv->getDriverInformation());

	// every line has its key once, a label and a value, and the lines are by kind
	std::set<std::string> keys;
	uint decisions = 0;
	for (size_t i = 0; i < report.Entries.size(); ++i)
	{
		const CDriverReportEntry &entry = report.Entries[i];
		EXPECT_TRUE(keys.insert(entry.Key).second) << entry.Key << " is there twice";
		EXPECT_FALSE(entry.Key.empty());
		EXPECT_FALSE(entry.Label.empty()) << entry.Key;
		EXPECT_FALSE(entry.Value.empty()) << entry.Key;
		if (i > 0)
			EXPECT_LE(report.Entries[i - 1].Kind, entry.Kind) << entry.Key;
		if (entry.Kind == CDriverReportEntry::Decision)
			++decisions;
	}

	// the lines of the features are what the queries of the driver tell the engine
	EXPECT_EQ(report.isYes("bloom"), drv->supportBloomEffect());
	// the antialiasing filter (CFXAA) needs what the bloom needs, and a profile its pixel program is written in: the
	// line of the feature holds with the lines of the report it rests on
	if (report.isYes("fxaa"))
	{
		EXPECT_TRUE(report.isYes("bloom"));
		EXPECT_TRUE(report.isYes("non_power_of_two_textures"));
		const std::string pixelProfiles = " " + report.getValue("pixel_program_profiles") + " ";
		EXPECT_TRUE(pixelProfiles.find(" glsl300esf ") != std::string::npos || pixelProfiles.find(" glsl330f ") != std::string::npos
		    || pixelProfiles.find(" arbfp1 ") != std::string::npos || pixelProfiles.find(" ps_2_0 ") != std::string::npos)
		    << pixelProfiles;
	}
	// every driver of the tests draws it on a device of today
	EXPECT_TRUE(report.isYes("fxaa")) << report.getValue("fxaa");
	EXPECT_EQ(report.isYes("gpu_skinning"), drv->supportVertexProgram(IProgram::glsl3vi) && drv->supportLargeUBOArrays());
	EXPECT_EQ(report.isYes("water_shader"), drv->supportWaterShader());
	EXPECT_EQ(report.isYes("water_scene_reflections"), drv->supportWaterShader() && drv->supportVertexProgramClipPlanes());
	EXPECT_EQ(report.isYes("lens_flares"), drv->supportOcclusionQuery());
	EXPECT_EQ(report.isYes("monitor_colors"), drv->supportMonitorColorProperties());
	EXPECT_EQ(report.getValue("texture_stages"), toString("%u", drv->getNbTextureStages()));
	EXPECT_EQ(report.isYes("blend_constant_alpha"), drv->supportBlendConstantAlpha());
	// a feature that is not there says why
	for (size_t i = 0; i < report.Entries.size(); ++i)
	{
		const CDriverReportEntry &entry = report.Entries[i];
		if (entry.Kind == CDriverReportEntry::Feature && entry.Value != "yes")
			EXPECT_FALSE(entry.Reason.empty()) << entry.Key << " is '" << entry.Value << "' without a reason";
	}

	// each driver has its device and its choices
	EXPECT_GT(decisions, 0u);
	if (D == TestDriverDirect3d)
	{
		EXPECT_FALSE(report.getValue("adapter").empty());
		EXPECT_FALSE(report.getValue("vertex_processing").empty());
		EXPECT_TRUE(report.Extensions.empty());
	}
	else
	{
		EXPECT_FALSE(report.getValue("renderer").empty());
		EXPECT_FALSE(report.getValue("version").empty());
		EXPECT_GT(report.Extensions.size(), 10u);
		EXPECT_TRUE(std::is_sorted(report.Extensions.begin(), report.Extensions.end()));
	}
	if (D == TestDriverOpenGl)
	{
		EXPECT_FALSE(report.getValue("vertex_buffers").empty());
		EXPECT_FALSE(report.getValue("vertex_programs").empty());
	}
	if (D == TestDriverOpenGl3 || D == TestDriverOpenGlEs3)
	{
		EXPECT_EQ(report.getValue("material_programs"), "combined");
		EXPECT_EQ(report.getValue("combined_program_linking"), "linked programs");
		EXPECT_FALSE(report.getValue("buffer_mode").empty());
		EXPECT_FALSE(report.getValue("linked_program_language").empty());
		EXPECT_FALSE(report.getValue("clip_planes").empty());
		IDriver::CProgramStats stats;
		ASSERT_TRUE(drv->getProgramStats(stats));
		EXPECT_EQ(report.getValue("clip_planes") == "in the pixel programs", stats.PixelClipPlanes);
	}

	// a choice is logged once when the display is set, as the report has it
	const std::vector<CLogCapture::CLine> &startup = d->startupLog();
	for (size_t i = 0; i < report.Entries.size(); ++i)
	{
		const CDriverReportEntry &entry = report.Entries[i];
		if (entry.Kind != CDriverReportEntry::Decision)
			continue;
		const std::string line = "3D: " + entry.Label + ": " + entry.Value;
		uint count = 0;
		for (size_t j = 0; j < startup.size(); ++j)
			count += startup[j].Text.find(line) != std::string::npos ? 1 : 0;
		EXPECT_EQ(count, 1u) << "'" << line << "' in the log of the display";
	}

	// the text form holds all of it
	CDriverReport read;
	EXPECT_TRUE(read.fromText(report.toText()));
	EXPECT_EQ(read.toText(), report.toText());
}

// ***************************************************************************
// A frame is drawn and read back

template <TTestDriver D>
void testReadBack(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, 0.f, 1.f, 1.f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	mat.setColor(CRGBA(220, 40, 30));
	CBitmap picture;
	for (uint frame = 0; frame < 3; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
	}
	savePicture(picture, toString("%s_readback.tga", testDriverName(D)));
	ASSERT_EQ(picture.getWidth(), s_Size);
	ASSERT_EQ(picture.getHeight(), s_Size);
	// the upper half is the rectangle, the lower half the background (y from the top)
	EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 4), CRGBA(220, 40, 30), 3)) << pixelAt(picture, s_Size / 2, s_Size / 4).toString();
	EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, (s_Size * 3) / 4), s_Background, 3)) << pixelAt(picture, s_Size / 2, (s_Size * 3) / 4).toString();
}

// ***************************************************************************
// Clip planes: what the planar water reflections need

struct CClipCase
{
	const char *Name;
	uint Format;
	bool Lighting;
	bool Texture;
	bool Fog;
	bool VertexColor;
	bool LightTable;
	bool LightMap;
	bool NelVP;
};

const CClipCase s_ClipCases[] = {
	{ "unlit", 0, false, false, false, false, false, false, false },
	{ "lit", TestVertexNormal, true, false, false, false, false, false, false },
	{ "textured", TestVertexUV0, false, true, false, false, false, false, false },
	{ "fog", 0, false, false, true, false, false, false, false },
	{ "vertex_color", TestVertexColor, false, false, false, true, false, false, false },
	{ "light_table_ppl", TestVertexNormal, true, false, false, false, true, false, false },
	{ "lightmap", TestVertexUV0 | TestVertexUV1, false, true, false, false, false, true, false },
	{ "nelvp", 0, false, false, false, false, false, false, true },
};

const char *s_ClipNelVP = "!!VP1.0\n"
                          "DP4 o[HPOS].x, c[0], v[OPOS];\n"
                          "DP4 o[HPOS].y, c[1], v[OPOS];\n"
                          "DP4 o[HPOS].z, c[2], v[OPOS];\n"
                          "DP4 o[HPOS].w, c[3], v[OPOS];\n"
                          "MOV o[COL0], c[4];\n"
                          "END\n";

/// The clip cases drawn by a driver, named name in the pictures it saves; the pictures by case and pass in pictures
/// when it is given
void drawClipCases(IDriver *drv, const std::string &name, std::map<std::string, CBitmap> *pictures)
{
	const CRGBA drawn(230, 200, 30);
	CSmartPtr<ITexture> white = makeSolid(CRGBA::White);
	CSmartPtr<CVertexProgram> nelvp = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = "test/clip/nelvp";
		source->setSource(s_ClipNelVP);
		nelvp->addSource(source);
	}

	for (uint c = 0; c < sizeof(s_ClipCases) / sizeof(s_ClipCases[0]); ++c)
	{
		const CClipCase &cc = s_ClipCases[c];
		if (cc.NelVP && (!drv->supportVertexProgram(IProgram::nelvp) || !drv->supportVertexProgramClipPlanes()))
		{
			std::cout << "  clip case " << cc.Name << ": the driver has no nelvp vertex programs that clip, not checked" << std::endl;
			continue;
		}
		CVertexBuffer vb;
		CIndexBuffer ib;
		buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 4, cc.Format | (cc.Lighting ? TestVertexNormal : 0), drawn, drawn);
		CMaterial mat;
		if (cc.Lighting)
		{
			mat.initLighted();
			mat.setDiffuse(CRGBA::White);
			mat.setAmbient(CRGBA::Black);
			mat.setEmissive(CRGBA::Black);
			mat.setSpecular(CRGBA::Black);
		}
		else if (cc.LightMap || cc.NelVP)
		{
			// as the engine draws them: lit materials without lights. (An unlit lightmap material adds its colour to
			// the lightmaps in the OpenGL 3 driver and not in the others; an unlit one with a vertex program draws white
			// in the Direct3D driver: both are other questions than clipping, see materialCases)
			mat.initLighted();
			mat.setDiffuse(CRGBA::Black);
			mat.setAmbient(CRGBA::Black);
			mat.setEmissive(CRGBA::Black);
			mat.setSpecular(CRGBA::Black);
		}
		else
		{
			mat.initUnlit();
			mat.setColor(drawn);
		}
		mat.setDoubleSided(true);
		if (cc.Texture)
			mat.setTexture(0, white);
		if (cc.LightMap)
		{
			mat.setShader(CMaterial::LightMap);
			mat.setTexture(0, white);
			mat.setLightMap(0, makeSolid(drawn));
			mat.setLightMapFactor(0, CRGBA::White);
		}

		// first without the plane, then with it
		CRGBA unclippedTop = CRGBA::Black;
		for (uint pass = 0; pass < 2; ++pass)
		{
			const bool clip = (pass == 1);
			CBitmap picture;
			for (uint frame = 0; frame < 2; ++frame)
			{
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				if (cc.Fog)
				{
					drv->enableFog(true);
					drv->setupFog(100.f, 200.f, CRGBA(255, 0, 255));
					drv->setupFogMode(IDriver::FogLinear);
				}
				if (cc.Lighting && !cc.LightTable)
				{
					CLight light;
					light.setupDirectional(CRGBA::Black, drawn, CRGBA::Black, CVector(0.f, 1.f, 0.f));
					drv->setLight(0, light);
					drv->enableLight(0, true);
					for (uint i = 1; i < 8; ++i)
						drv->enableLight((uint8)i, false);
					drv->setAmbientColor(CRGBA::Black);
				}
				if (cc.LightTable)
				{
					drv->enableLightTableMode(true);
					drv->setLightTableSize(1);
					CLight light;
					light.setupDirectional(CRGBA::Black, drawn, CRGBA::Black, CVector(0.f, 1.f, 0.f));
					drv->setLightTableEntry(0, light);
					sint16 index = 0;
					uint8 factor = 255;
					drv->setLights(&index, &factor, 1, 1, CRGBA::Black, false);
				}
				if (clip)
				{
					CPlane plane;
					plane.make(CVector::K, CVector::Null);
					drv->setClipPlane(0, plane);
					drv->enableClipPlane(0, true);
				}
				if (cc.NelVP)
				{
					drv->activeVertexProgram(nelvp);
					drv->setUniformMatrix(IDriver::VertexProgram, 0, IDriver::ModelViewProjection, IDriver::Identity);
					drv->setUniform4f(IDriver::VertexProgram, 4, drawn.R / 255.f, drawn.G / 255.f, drawn.B / 255.f, 1.f);
				}
				CMatrix model;
				model.identity();
				drv->setupModelMatrix(model);
				drv->activeVertexBuffer(vb);
				drv->activeIndexBuffer(ib);
				if (cc.NelVP)
				{
					drv->setUniformMatrix(IDriver::VertexProgram, 0, IDriver::ModelViewProjection, IDriver::Identity);
					drv->setUniform4f(IDriver::VertexProgram, 4, drawn.R / 255.f, drawn.G / 255.f, drawn.B / 255.f, 1.f);
				}
				drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
				if (cc.NelVP)
					drv->activeVertexProgram(nullptr);
				if (clip)
					drv->enableClipPlane(0, false);
				if (cc.LightTable)
					drv->enableLightTableMode(false);
				if (cc.Fog)
					drv->enableFog(false);
				endFrame(drv, picture);
			}
			savePicture(picture, toString("%s_clip_%s_%s.tga", name.c_str(), cc.Name, clip ? "on" : "off"));
			if (pictures)
				(*pictures)[toString("%s_%s", cc.Name, clip ? "on" : "off")] = picture;
			const CRGBA top = pixelAt(picture, s_Size / 2, s_Size / 4);
			const CRGBA bottom = pixelAt(picture, s_Size / 2, (s_Size * 3) / 4);
			// the colour is the one of the drivers' shading (compared in materialCases); here only the plane matters:
			// what is above it is drawn the same with and without it, what is below it is gone with it
			if (clip)
			{
				EXPECT_FALSE(nearColor(top, s_Background, 3)) << cc.Name << " clipped: nothing above the plane " << top.toString();
				EXPECT_TRUE(nearColor(top, unclippedTop, 3)) << cc.Name << " clipped: above the plane " << top.toString() << ", without the plane " << unclippedTop.toString();
				EXPECT_TRUE(nearColor(bottom, s_Background, 3)) << cc.Name << ": below the plane, not clipped: " << bottom.toString();
			}
			else
			{
				unclippedTop = top;
				EXPECT_FALSE(nearColor(top, s_Background, 3)) << cc.Name << " unclipped: nothing above the plane";
				EXPECT_TRUE(nearColor(bottom, top, 3)) << cc.Name << " unclipped: below the plane " << bottom.toString() << ", above it " << top.toString();
				// every case is made to draw this colour
				EXPECT_TRUE(nearColor(top, drawn, 12)) << cc.Name << ": drawn " << top.toString() << ", made to draw " << drawn.toString();
			}
		}
	}
}

template <TTestDriver D>
void testClipPlane(CDriverIT<D> &)
{
	drawClipCases(CDriverIT<D>::s_Driver->driver(), testDriverName(D), nullptr);
}

// ***************************************************************************
// A program outlives the driver object that builds it, and the next driver object of the process builds it again: the
// static programs of the engine (the wind tree's) where a process opens scenes with one driver after another, as the
// editor's test programs do. A NeL vertex program drawn by a driver object that is then released is drawn by the next as
// by the first, with and without a clip plane, it says nothing, and the program keeps the one source it was made with.

/// A rectangle drawn with the NeL vertex program of the clip cases (s_ClipNelVP), coloured drawn, with a clip plane at
/// z = 0 when clip: its colour above the plane and below it
void drawNelVPRect(IDriver *drv, CVertexProgram *program, CRGBA drawn, bool clip, CRGBA &top, CRGBA &bottom)
{
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 4, 0, drawn, drawn);
	// as the clip cases: a lit material without lights
	CMaterial mat;
	mat.initLighted();
	mat.setDiffuse(CRGBA::Black);
	mat.setAmbient(CRGBA::Black);
	mat.setEmissive(CRGBA::Black);
	mat.setSpecular(CRGBA::Black);
	mat.setDoubleSided(true);
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		if (clip)
		{
			CPlane plane;
			plane.make(CVector::K, CVector::Null);
			drv->setClipPlane(0, plane);
			drv->enableClipPlane(0, true);
		}
		EXPECT_TRUE(drv->activeVertexProgram(program)) << "the program is not built";
		CMatrix model;
		model.identity();
		drv->setupModelMatrix(model);
		drv->activeVertexBuffer(vb);
		drv->activeIndexBuffer(ib);
		drv->setUniformMatrix(IDriver::VertexProgram, 0, IDriver::ModelViewProjection, IDriver::Identity);
		drv->setUniform4f(IDriver::VertexProgram, 4, drawn.R / 255.f, drawn.G / 255.f, drawn.B / 255.f, 1.f);
		drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
		drv->activeVertexProgram(nullptr);
		if (clip)
			drv->enableClipPlane(0, false);
		endFrame(drv, picture);
	}
	top = pixelAt(picture, s_Size / 2, s_Size / 4);
	bottom = pixelAt(picture, s_Size / 2, (s_Size * 3) / 4);
}

/// Draws the program, made with sources sources, with the driver, without a clip plane and with one where the driver
/// clips NeL vertex programs
void checkNelVPRect(CTestDriver &d, CVertexProgram *program, const char *what, uint sources = 1)
{
	const CRGBA drawn(230, 200, 30);
	const size_t logStart = d.log().size();
	for (uint pass = 0; pass < 2; ++pass)
	{
		const bool clip = pass == 1;
		if (clip && !d.driver()->supportVertexProgramClipPlanes())
			continue;
		CRGBA top, bottom;
		drawNelVPRect(d.driver(), program, drawn, clip, top, bottom);
		const char *how = clip ? "with a clip plane" : "without a clip plane";
		EXPECT_TRUE(nearColor(top, drawn, 12)) << what << ", " << how << ": drawn " << top.toString() << ", made to draw " << drawn.toString();
		if (clip)
			EXPECT_TRUE(nearColor(bottom, s_Background, 3)) << what << ": below the plane, not clipped: " << bottom.toString();
		else
			EXPECT_TRUE(nearColor(bottom, drawn, 12)) << what << ", " << how << ": below the middle " << bottom.toString();
	}
	const std::vector<std::string> problems = problemLines(d.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << what << ", log: " << problems[i];
	// the sources of a program are its user's: a driver builds it from them and adds none
	EXPECT_EQ(program->getSourceNb(), sources) << what << ": the program has sources it was not made with";
}

/// The program drawn by a driver object of type first, which is released, then by one of type second
void checkProgramOfAReleasedDriver(TTestDriver first, TTestDriver second)
{
	const std::string pair = toString("built by %s, then by %s", testDriverName(first), testDriverName(second));
	SCOPED_TRACE(pair);
	CSmartPtr<CVertexProgram> program = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = "test/released driver/nelvp";
		source->setSource(s_ClipNelVP);
		program->addSource(source);
	}
	const TTestDriver types[2] = { first, second };
	for (uint i = 0; i < 2; ++i)
	{
		CTestDriver d;
		std::string skip, error;
		if (!d.open(types[i], s_Size, s_Size, skip, error))
		{
			if (skip.empty())
				ADD_FAILURE() << error;
			else
				std::cout << "  " << pair << ": not checked, " << skip << std::endl;
			return;
		}
		if (!d.driver()->supportVertexProgram(IProgram::nelvp))
		{
			std::cout << "  " << pair << ": not checked, the " << testDriverName(types[i]) << " driver has no NeL vertex programs" << std::endl;
			return;
		}
		checkNelVPRect(d, program, i ? "by the second driver" : "by the first driver");
	}
	std::cout << "  " << pair << ": drawn" << std::endl;
}

template <TTestDriver D>
void testProgramOfAReleasedDriver(CDriverIT<D> &)
{
	// from a driver object of the type of the test, then of each other type the build makes
	checkProgramOfAReleasedDriver(D, D);
	const TTestDriver others[] = { TestDriverOpenGl, TestDriverOpenGl3, TestDriverDirect3d, TestDriverOpenGlEs3 };
	for (const TTestDriver first : others)
	{
		if (first != D && testDriverBuilt(first))
			checkProgramOfAReleasedDriver(first, D);
	}
}

// ***************************************************************************
// A program that a driver cannot build is refused by it without another try at each draw, and the refusal is that
// display's: the next driver object of the process builds the program from a source that it takes and the first did not,
// as does the same driver object on a display set again that takes a source the display before did not.

const CRGBA s_OwnProgramColor(51, 153, 230);

/// A vertex program and a pixel program of the user whose sources are all of the profiles of one driver (the OpenGL 3 and
/// OpenGL ES 3.0 drivers take the same): the vertex program puts the rectangles of buildRect at half their size in the
/// middle of the view, the pixel program draws them in s_OwnProgramColor
void makeOwnPrograms(TTestDriver d, CSmartPtr<CVertexProgram> &vp, CSmartPtr<CPixelProgram> &pp)
{
	IProgram::CSource *vs = new IProgram::CSource();
	IProgram::CSource *ps = new IProgram::CSource();
	vs->DisplayName = toString("test/refused program/%s vertex", testDriverName(d));
	ps->DisplayName = toString("test/refused program/%s pixel", testDriverName(d));
	vs->Features.NoUniforms = true;
	ps->Features.NoUniforms = true;
	switch (d)
	{
	case TestDriverOpenGl:
		vs->Profile = IProgram::arbvp1;
		vs->setSource("!!ARBvp1.0\nPARAM half = { 0.5, 0.0, 1.0, 0.0 };\nMUL result.position.xy, vertex.position.xzzz, half.x;\n"
		              "MOV result.position.zw, half.yyyz;\nEND\n");
		ps->Profile = IProgram::arbfp1;
		ps->setSource("!!ARBfp1.0\nPARAM color = { 0.2, 0.6, 0.9, 1.0 };\nMOV result.color, color;\nEND\n");
		break;
	case TestDriverDirect3d:
		vs->Profile = IProgram::vs_2_0;
		vs->setSource("vs_2_0\ndcl_position v0\ndef c95, 0.5, 0.0, 1.0, 0.0\nmul r0.xy, v0.xzzz, c95.x\nmov r0.zw, c95.yyyz\nmov oPos, r0\n");
		ps->Profile = IProgram::ps_2_0;
		ps->setSource("ps_2_0\ndef c0, 0.2, 0.6, 0.9, 1.0\nmov oC0, c0\n");
		break;
	default:
		vs->Profile = IProgram::glsl300esv;
		vs->setSource("#version 300 es\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\n"
		              "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		ps->Profile = IProgram::glsl300esf;
		ps->setSource("#version 300 es\nprecision highp float;\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.2, 0.6, 0.9, 1.0);\n}\n");
		break;
	}
	vp = new CVertexProgram();
	vp->addSource(vs);
	pp = new CPixelProgram();
	pp->addSource(ps);
}

/// Draws a rectangle with the programs, which the driver is to build, and checks that they draw it
void checkOwnPrograms(CTestDriver &d, CVertexProgram *vp, CPixelProgram *pp, const char *what)
{
	IDriver *drv = d.driver();
	const size_t logStart = d.log().size();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_TRUE(drv->activeVertexProgram(vp)) << what << ": the vertex program is not built";
		EXPECT_TRUE(drv->activePixelProgram(pp)) << what << ": the pixel program is not built";
		drawMesh(drv, vb, ib, mat);
		drv->activeVertexProgram(nullptr);
		drv->activePixelProgram(nullptr);
		endFrame(drv, picture);
	}
	const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
	EXPECT_TRUE(nearColor(middle, s_OwnProgramColor, 3)) << what << ": drawn " << middle.toString() << ", made to draw " << s_OwnProgramColor.toString();
	const std::vector<std::string> problems = problemLines(d.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << what << ", log: " << problems[i];
}

/// The programs are refused by the driver, the second time without a word: it does not try them again
void checkOwnProgramsRefused(CTestDriver &d, CVertexProgram *vp, CPixelProgram *pp, const char *what)
{
	IDriver *drv = d.driver();
	size_t logSize = 0;
	for (uint attempt = 0; attempt < 2; ++attempt)
	{
		EXPECT_FALSE(drv->activeVertexProgram(vp)) << what << ": the vertex program is built";
		EXPECT_FALSE(drv->activePixelProgram(pp)) << what << ": the pixel program is built";
		drv->activeVertexProgram(nullptr);
		drv->activePixelProgram(nullptr);
		if (attempt == 1)
			EXPECT_EQ(d.log().size(), logSize) << what << ": the programs are tried again: " << formatLog(d.log().lines(logSize));
		logSize = d.log().size();
	}
}

/// A program that the driver refuses to activate leaves none active: what is drawn after it is drawn as without a program,
/// not with the one that was active before
template <TTestDriver D>
void testRefusedOverActive(CDriverIT<D> &)
{
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	CSmartPtr<CVertexProgram> vp, refusedVp;
	CSmartPtr<CPixelProgram> pp, refusedPp;
	makeOwnPrograms(D, vp, pp);
	makeOwnPrograms(D == TestDriverDirect3d ? TestDriverOpenGl : TestDriverDirect3d, refusedVp, refusedPp);
	if (!drv->supportVertexProgram(vp->getSource(0)->Profile) || !drv->supportPixelProgram(pp->getSource(0)->Profile))
		GTEST_SKIP() << "the display does not take the programs";
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	// without a program; then with the vertex program and with the pixel program active when one is refused, twice:
	// the first time the driver tries the program, the second it knows
	CBitmap plain;
	for (uint draw = 0; draw < 5; ++draw)
	{
		CBitmap picture;
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		if (draw == 1 || draw == 2)
		{
			EXPECT_TRUE(drv->activeVertexProgram(vp));
			EXPECT_FALSE(drv->activeVertexProgram(refusedVp));
		}
		else if (draw)
		{
			EXPECT_TRUE(drv->activePixelProgram(pp));
			EXPECT_FALSE(drv->activePixelProgram(refusedPp));
		}
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
		drv->activeVertexProgram(nullptr);
		drv->activePixelProgram(nullptr);
		if (draw == 0)
			plain = picture;
		else
			EXPECT_EQ(countDiffering(picture, plain, 3), 0u) << (draw < 3 ? "vertex" : "pixel") << " program refused over an active one, time "
			                                                 << (draw + 1) % 2 + 1 << ": drawn otherwise than without a program";
	}
	EXPECT_TRUE(nearColor(pixelAt(plain, s_Size / 2, s_Size / 2), CRGBA(220, 40, 30), 3)) << "nothing is drawn";
}

/// Programs of the profiles of the driver second alone, refused by a driver object of type first, which is released, then
/// drawn by one of type second
void checkProgramRefusedByAReleasedDriver(TTestDriver first, TTestDriver second)
{
	const std::string pair = toString("refused by %s, then drawn by %s", testDriverName(first), testDriverName(second));
	SCOPED_TRACE(pair);
	CSmartPtr<CVertexProgram> vp;
	CSmartPtr<CPixelProgram> pp;
	makeOwnPrograms(second, vp, pp);
	const TTestDriver types[2] = { first, second };
	for (uint i = 0; i < 2; ++i)
	{
		CTestDriver d;
		std::string skip, error;
		if (!d.open(types[i], s_Size, s_Size, skip, error))
		{
			if (skip.empty())
				ADD_FAILURE() << error;
			else
				std::cout << "  " << pair << ": not checked, " << skip << std::endl;
			return;
		}
		const bool vertexTaken = d.driver()->supportVertexProgram(vp->getSource(0)->Profile);
		const bool pixelTaken = d.driver()->supportPixelProgram(pp->getSource(0)->Profile);
		if (i == 0 && (vertexTaken || pixelTaken))
		{
			std::cout << "  " << pair << ": not checked, the first driver takes a source of the programs" << std::endl;
			return;
		}
		if (i == 1 && !(vertexTaken && pixelTaken))
		{
			std::cout << "  " << pair << ": not checked, the " << testDriverName(second) << " driver here has not the profiles of its programs" << std::endl;
			return;
		}
		if (i == 0)
			checkOwnProgramsRefused(d, vp, pp, "by the first driver");
		else
			checkOwnPrograms(d, vp, pp, "by the second driver");
	}
	std::cout << "  " << pair << ": drawn" << std::endl;
}

template <TTestDriver D>
void testProgramRefusedByAReleasedDriver(CDriverIT<D> &)
{
	// refused by a driver object of each other type the build makes
	const TTestDriver others[] = { TestDriverOpenGl, TestDriverOpenGl3, TestDriverDirect3d, TestDriverOpenGlEs3 };
	for (const TTestDriver first : others)
	{
		if (first != D && testDriverBuilt(first))
			checkProgramRefusedByAReleasedDriver(first, D);
	}
}

/// A program refused by a display that takes fewer sources, drawn by the display set again on the same driver object
/// without that diagnostic: on OpenGL 3 a vertex program with a separable source alone, refused by a display without
/// separable programs; on Direct3D a pixel program of pixel shaders 2.0, refused by a display without pixel shaders. In a
/// process of its own: a fault of a driver ends it, and fails the test.
template <TTestDriver D>
void testProgramRefusedByTheDisplayBefore(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverDirect3d)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no display that takes fewer sources than another";
#ifdef NL_OS_WINDOWS
	const TOwnProcess ownProcess = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "programRefusedByTheDisplayBefore");
	if (ownProcess == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (ownProcess == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	const bool vertex = D == TestDriverOpenGl3;
	CSmartPtr<CVertexProgram> vp;
	CSmartPtr<CPixelProgram> pp;
	IProgram::CSource *source = new IProgram::CSource();
	source->Features.NoUniforms = true;
	if (vertex)
	{
		source->Profile = IProgram::glsl330v;
		source->DisplayName = "test/refused program/separable vertex";
		source->setSource("#version 330\nlayout(location = 0) in vec4 vposition;\nout gl_PerVertex\n{\n\tvec4 gl_Position;\n};\n"
		                  "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp = new CVertexProgram();
		vp->addSource(source);
	}
	else
	{
		source->Profile = IProgram::ps_2_0;
		source->DisplayName = "test/refused program/pixel shader 2.0";
		source->setSource("ps_2_0\ndef c0, 0.2, 0.6, 0.9, 1.0\nmov oC0, c0\n");
		pp = new CPixelProgram();
		pp->addSource(source);
	}
	const char *program = vertex ? "a program with a separable source alone" : "a program of pixel shaders 2.0";
	const char *lesser = vertex ? "the display without separable programs" : "the display without pixel shaders";
	const char *full = vertex ? "the display with separable programs" : "the display with pixel shaders";
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | (vertex ? IDriver::DiagnosticNoSeparablePrograms : IDriver::DiagnosticNoPixelShaders)))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	if (!vertex && !(own.diagnostics() & IDriver::DiagnosticNoPixelShaders))
		GTEST_SKIP() << "the driver has no diagnostic for a display without pixel shaders";
	IDriver *drv = own.driver();
	size_t logSize = own.log().size();
	for (uint attempt = 0; attempt < 2; ++attempt)
	{
		EXPECT_FALSE(vertex ? drv->activeVertexProgram(vp) : drv->activePixelProgram(pp)) << lesser << " builds " << program;
		if (vertex)
			drv->activeVertexProgram(nullptr);
		else
			drv->activePixelProgram(nullptr);
		if (attempt == 1)
			EXPECT_EQ(own.log().size(), logSize) << "the program is tried again: " << formatLog(own.log().lines(logSize));
		logSize = own.log().size();
	}
	ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput, error)) << error;
	drv = own.driver();
	if (!vertex && !drv->supportPixelProgram(IProgram::ps_2_0))
		GTEST_SKIP() << "the device has no pixel shaders 2.0";
	const size_t logStart = own.log().size();
	EXPECT_TRUE(vertex ? drv->activeVertexProgram(vp) : drv->activePixelProgram(pp)) << full << " does not build the program that " << lesser << " refused";
	if (vertex)
		drv->activeVertexProgram(nullptr);
	else
		drv->activePixelProgram(nullptr);
	const std::vector<std::string> problems = problemLines(own.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << "log: " << problems[i];
}

// ***************************************************************************
// A NeL vertex program that a driver cannot build is refused at the next draw as at the first, without another try, and
// the driver keeps nothing of it: the draws are the driver's own.

/// A NeL vertex program with a line that is no instruction: no driver parses it
const char *s_UnparsedNelVP = "!!VP1.0\n"
                              "DP4 o[HPOS].x, c[0], v[OPOS];\n"
                              "DP4 o[HPOS].y, c[1], v[OPOS];\n"
                              "DP4 o[HPOS].z, c[2], v[OPOS];\n"
                              "DP4 o[HPOS].w, c[3], v[OPOS];\n"
                              "XYZ o[COL0], c[4];\n"
                              "END\n";

/// A NeL vertex program that the parser takes and that writes a back-face colour, which the vertex shaders of
/// Direct3D have no register for and the OpenGL 3 driver no output
const char *s_BackFaceNelVP = "!!VP1.0\n"
                              "DP4 o[HPOS].x, c[0], v[OPOS];\n"
                              "DP4 o[HPOS].y, c[1], v[OPOS];\n"
                              "DP4 o[HPOS].z, c[2], v[OPOS];\n"
                              "DP4 o[HPOS].w, c[3], v[OPOS];\n"
                              "MOV o[COL0], c[4];\n"
                              "MOV o[BFC0], c[4];\n"
                              "END\n";

/// The current folder of the process, which a line of the log has no reason to carry; empty where it is not known
std::string currentFolder()
{
#ifdef NL_OS_WINDOWS
	char folder[MAX_PATH];
	const DWORD length = GetCurrentDirectoryA(MAX_PATH, folder);
	if (length > 0 && length < MAX_PATH)
		return std::string(folder, length);
#endif
	return std::string();
}

/// The NeL vertex program of the text is refused at two draws, the second time without a word, the first with one line
/// that names it and says said where it is given, and does not carry the current folder of the process; the driver keeps
/// no driver info on it, and the rectangle is drawn as the driver draws it without a program
void checkNelVPRefused(CTestDriver &d, const char *text, const char *name, const char *said = nullptr)
{
	SCOPED_TRACE(name);
	IDriver *drv = d.driver();
	CSmartPtr<CVertexProgram> program = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = toString("test/refused nelvp/%s", name);
		source->setSource(text);
		program->addSource(source);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
	}
	const CRGBA alone = pixelAt(picture, s_Size / 2, s_Size / 2);
	size_t logSize = d.log().size();
	for (uint attempt = 0; attempt < 2; ++attempt)
	{
		const char *what = attempt ? "at the second draw" : "at the first draw";
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_FALSE(drv->activeVertexProgram(program)) << what << ": the program is built";
		EXPECT_TRUE((IProgramDrvInfos *)program->m_DrvInfo == nullptr) << what << ": the driver keeps a driver info on the program it refused";
		drawMesh(drv, vb, ib, mat);
		drv->activeVertexProgram(nullptr);
		endFrame(drv, picture);
		const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
		EXPECT_TRUE(nearColor(middle, alone, 3)) << what << ": drawn " << middle.toString() << ", drawn without a program " << alone.toString();
		const std::vector<CLogCapture::CLine> lines = d.log().lines(logSize);
		if (attempt == 0)
		{
			ASSERT_EQ(lines.size(), 1u) << what << ": not one line: " << formatLog(lines);
			EXPECT_EQ(lines[0].Type, CLog::LOG_WARNING) << what << ": " << formatLog(lines);
			const std::string program = toString("test/refused nelvp/%s", name);
			EXPECT_NE(lines[0].Text.find(program), std::string::npos) << what << ": the line does not name the program " << program << ": " << lines[0].Text;
			if (said)
				EXPECT_NE(lines[0].Text.find(said), std::string::npos) << what << ": the line does not say " << said << ": " << lines[0].Text;
			const std::string folder = currentFolder();
			if (!folder.empty())
				EXPECT_EQ(lines[0].Text.find(folder), std::string::npos) << what << ": the line carries the current folder of the process: " << lines[0].Text;
		}
		else
			EXPECT_TRUE(lines.empty()) << what << ": the program is tried again: " << formatLog(lines);
		logSize = d.log().size();
	}
}

template <TTestDriver D>
void testNelVPRefusedAgain(CDriverIT<D> &)
{
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	if (!d.driver()->supportVertexProgram(IProgram::nelvp))
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no NeL vertex programs";
	// what the parser says of it: the unknown opcode
	checkNelVPRefused(d, s_UnparsedNelVP, "unparsed", "unknow opcode");
	// a back-face colour, which the legacy OpenGL driver gives as the two-sided colour of the context, and which
	// Direct3D, whose assembler has no such register, and OpenGL 3 refuse
	if (D == TestDriverDirect3d)
		checkNelVPRefused(d, s_BackFaceNelVP, "back-face colour", "oBFC0");
	if (D == TestDriverOpenGl3 || D == TestDriverOpenGlEs3)
		checkNelVPRefused(d, s_BackFaceNelVP, "back-face colour", "o[BFC0], a back-face colour");
}

/// A NeL vertex program that the driver built is not built again by a later compileVertexProgram (the wind tree asks
/// for its programs at each mesh block it draws): no text of it goes to a compiler again, and it draws as before
template <TTestDriver D>
void testNelVPBuiltOnce(CDriverIT<D> &)
{
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | IDriver::DiagnosticProgramSources))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	if (!drv->supportVertexProgram(IProgram::nelvp))
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no NeL vertex programs";
	CSmartPtr<CVertexProgram> program = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = "test/built once/nelvp";
		source->setSource(s_ClipNelVP);
		program->addSource(source);
	}
	ASSERT_TRUE(drv->compileVertexProgram(program)) << "the program is not built";
	for (uint call = 0; call < 2; ++call)
	{
		const size_t logSize = own.log().size();
		EXPECT_TRUE(drv->compileVertexProgram(program)) << "the program built is refused";
		const std::vector<CLogCapture::CLine> lines = own.log().lines(logSize);
		EXPECT_TRUE(lines.empty()) << "the program is built again: " << formatLog(lines);
	}
	checkNelVPRect(own, program, "built once");
}

/** The combined pixel programs of the OpenGL 3 driver sample one cube texture, and the driver warns of a material they
 * cannot draw. It does not warn of a draw with another pixel program: a material of the water, whose program is one of
 * the driver, also after the material had another shader, and a material with a pixel program of its user. */
template <TTestDriver D>
void testCubesOfOtherPrograms(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no combined programs";
	// (the driver warns once)
	CTestDriver own;
	std::string skip, error;
	ASSERT_TRUE(own.open(D, s_Size, s_Size, skip, error)) << skip << error;
	IDriver *drv = own.driver();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildSphere(vb, ib, 0.8f, 32, 16, TestVertexNormal);
	const auto draw = [&](CMaterial &mat) {
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		CBitmap picture;
		endFrame(drv, picture);
		return pixelAt(picture, s_Size / 2, s_Size / 2);
	};
	const auto makeCube = [&](CRGBA color) -> CTextureCube * {
		CTextureCube *cube = new CTextureCube();
		for (uint f = 0; f < 6; ++f)
		{
			// (a cube texture shares its driver side by the names of its faces)
			CSmartPtr<ITexture> face = makeSolid(color);
			static_cast<CTextureMem *>((ITexture *)face)->setShareName("nl_3d_driver_it_other_programs_" + color.toString());
			cube->setTexture((CTextureCube::TFace)f, face);
		}
		return cube;
	};
	const size_t logStart = own.log().size();
	{
		// (a user colour material holds its texture on two stages, which its program samples once)
		CMaterial mat;
		mat.initUnlit();
		mat.setShader(CMaterial::UserColor);
		mat.setUserColor(CRGBA(60, 160, 255));
		mat.setTexture(0, makeCube(CRGBA(255, 255, 255)));
		draw(mat);
		mat.setShader(CMaterial::Water);
		for (uint stage = 0; stage < 4; ++stage)
			mat.setTexture((uint8)stage, makeSolid(CRGBA(128, 128, 128)));
		draw(mat);
	}
	{
		CSmartPtr<CPixelProgram> program = new CPixelProgram();
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esf;
		source->DisplayName = "test/two cubes";
		source->setSource("#version 300 es\n"
		                  "precision highp float;\n"
		                  "uniform samplerCube sampler0;\n"
		                  "uniform samplerCube sampler1;\n"
		                  "out vec4 nlCol;\n"
		                  "void main() { nlCol = texture(sampler0, vec3(0.0, 0.0, 1.0)) + texture(sampler1, vec3(0.0, 0.0, 1.0)); }\n");
		program->addSource(source);
		CMaterial mat;
		mat.initUnlit();
		mat.setTexture(0, makeCube(CRGBA(200, 0, 0)));
		mat.setTexture(1, makeCube(CRGBA(0, 100, 0)));
		ASSERT_TRUE(drv->activePixelProgram(program));
		const CRGBA drawn = draw(mat);
		drv->activePixelProgram(nullptr);
		EXPECT_TRUE(nearColor(drawn, CRGBA(200, 100, 0), 3)) << drawn.toString();
	}
	const std::vector<CLogCapture::CLine> lines = own.log().lines(logStart);
	for (size_t i = 0; i < lines.size(); ++i)
		EXPECT_EQ(lines[i].Text.find("mega shaders cannot sample"), std::string::npos) << lines[i].Text;
}

/// A NeL vertex program that also has a GLSL source of a profile the display does not take is built from its NeL source
/// (OpenGL 3, on a display without separable programs, which takes no glsl330v source)
template <TTestDriver D>
void testNelVPBesideUntakenSource(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no display that takes the GLSL of one profile and not of another";
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | IDriver::DiagnosticNoSeparablePrograms))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	ASSERT_TRUE(drv->supportVertexProgram(IProgram::nelvp)) << "the display has no NeL vertex programs";
	ASSERT_FALSE(drv->supportVertexProgram(IProgram::glsl330v)) << "the display without separable programs takes glsl330v";
	CSmartPtr<CVertexProgram> program = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = "test/nelvp beside a glsl330v source/nelvp";
		source->setSource(s_ClipNelVP);
		program->addSource(source);
		IProgram::CSource *separable = new IProgram::CSource();
		separable->Profile = IProgram::glsl330v;
		separable->DisplayName = "test/nelvp beside a glsl330v source/glsl330v";
		separable->Features.NoUniforms = true;
		separable->setSource("#version 330\nlayout(location = 0) in vec4 vposition;\nout gl_PerVertex\n{\n\tvec4 gl_Position;\n};\n"
		                     "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		program->addSource(separable);
	}
	checkNelVPRect(own, program, "nelvp beside a glsl330v source", 2);
}

// ***************************************************************************
// The parameters a caller sets after the driver refused its vertex program, as callers do that set them whatever the
// activation says: the refused program is not the active one, nothing is set on it, and the context says nothing of it.
// On the display of the suite, and on OpenGL 3 also on one without separable programs.

/// Two frames of a rectangle drawn with the NeL vertex program, which the driver refuses, its parameters set as for a
/// program that is built; the GL debug messages of the context in those frames, from the log of a driver that has a
/// debug output of its own, and from that of the context the test catches for one that has not
uint debugMessagesOfRefusedDraws(CTestDriver &d, CVertexProgram *program, std::vector<std::string> &messages)
{
	IDriver *drv = d.driver();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	const size_t logStart = d.log().size();
	const size_t debugStart = d.debugMessageCount();
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_FALSE(drv->activeVertexProgram(program)) << "the program is built";
		CMatrix model;
		model.identity();
		drv->setupModelMatrix(model);
		drv->activeVertexBuffer(vb);
		drv->activeIndexBuffer(ib);
		drv->setUniformMatrix(IDriver::VertexProgram, 0, IDriver::ModelViewProjection, IDriver::Identity);
		drv->setUniform4f(IDriver::VertexProgram, 4, 0.9f, 0.8f, 0.1f, 1.f);
		drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
		drv->activeVertexProgram(nullptr);
		endFrame(drv, picture);
	}
	const std::vector<CLogCapture::CLine> lines = d.log().lines(logStart);
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].Text.find("GL debug") != std::string::npos)
			messages.push_back(lines[i].Text);
	}
	const std::vector<CGlDebugMessage> caught = d.debugMessages(debugStart);
	for (size_t i = 0; i < caught.size(); ++i)
		messages.push_back(caught[i].Text);
	return (uint)messages.size();
}

template <TTestDriver D>
void testUniformsOfARefusedProgram(CDriverIT<D> &)
{
	CTestDriver &shared = *CDriverIT<D>::s_Driver;
	if (!shared.driver()->supportVertexProgram(IProgram::nelvp))
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no NeL vertex programs";
	if (D == TestDriverDirect3d)
		std::cout << "  (the Direct3D driver has no debug output: the log alone is read)" << std::endl;
	const char *displays[2] = { "the display of the suite", "a display without separable programs" };
	for (uint display = 0; display < 2; ++display)
	{
		SCOPED_TRACE(displays[display]);
		CTestDriver own;
		CTestDriver *d = &shared;
		if (display == 1)
		{
			if (D != TestDriverOpenGl3)
				continue;
			std::string skip, error;
			if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | IDriver::DiagnosticNoSeparablePrograms))
			{
				if (skip.empty())
					ADD_FAILURE() << error;
				else
					std::cout << "  " << displays[display] << ": not checked, " << skip << std::endl;
				continue;
			}
			d = &own;
		}
		CSmartPtr<CVertexProgram> program = new CVertexProgram();
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::nelvp;
		source->DisplayName = "test/uniforms of a refused program/unparsed nelvp";
		source->setSource(s_UnparsedNelVP);
		program->addSource(source);
		std::vector<std::string> messages;
		const uint count = debugMessagesOfRefusedDraws(*d, program, messages);
		std::cout << "  " << testDriverName(D) << ", " << displays[display] << ": " << count << " debug messages in the draws" << std::endl;
		EXPECT_EQ(count, 0u) << "the context says something of the parameters set after the refusal";
		for (size_t i = 0; i < messages.size() && i < 4; ++i)
			ADD_FAILURE() << "debug message: " << messages[i];
	}
}

// ***************************************************************************
// A program with no source of a profile the display takes is refused with one warning, which names the program by its
// sources and the profiles the display takes, once for the display: not at each draw, and again by the display of the
// next driver object.

/// The lines of the refusal of a program: one warning that names its source and a profile the display takes
void checkNoSourceTakenLine(const std::vector<CLogCapture::CLine> &lines, const std::string &source, const char *const *taken, uint takenCount,
    const char *what)
{
	ASSERT_EQ(lines.size(), 1u) << what << ": not one line: " << formatLog(lines);
	EXPECT_EQ(lines[0].Type, CLog::LOG_WARNING) << what << ": " << formatLog(lines);
	EXPECT_NE(lines[0].Text.find(source), std::string::npos) << what << ": the line does not name the program as " << source << ": " << lines[0].Text;
	bool named = false;
	for (uint i = 0; i < takenCount; ++i)
		named = named || lines[0].Text.find(taken[i]) != std::string::npos;
	EXPECT_TRUE(named) << what << ": the line names none of the profiles the display takes: " << lines[0].Text;
}

template <TTestDriver D>
void testProgramWithoutTakenSource(CDriverIT<D> &)
{
	// profiles of no driver
	CSmartPtr<CVertexProgram> vp = new CVertexProgram();
	CSmartPtr<CPixelProgram> pp = new CPixelProgram();
	{
		IProgram::CSource *vs = new IProgram::CSource();
		vs->Profile = IProgram::vp40;
		vs->DisplayName = "test/no source taken/vertex";
		vs->setSource("!!ARBvp1.0\nOPTION NV_vertex_program3;\nMOV result.position, vertex.position;\nEND\n");
		vp->addSource(vs);
		IProgram::CSource *ps = new IProgram::CSource();
		ps->Profile = IProgram::gp5fp;
		ps->DisplayName = "test/no source taken/pixel";
		ps->setSource("!!NVfp5.0\nMOV result.color, {1, 1, 1, 1};\nEND\n");
		pp->addSource(ps);
	}
	// the display of a driver object, then of the next one
	for (uint display = 0; display < 2; ++display)
	{
		CTestDriver own;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		IDriver *drv = own.driver();
		// a profile of each stage that the display takes, by the names of the driver report
		const char *const vertexTaken[] = { "nelvp" };
		const IProgram::TProfile pixelProfiles[] = { IProgram::arbfp1, IProgram::ps_2_0, IProgram::glsl300esf, IProgram::glsl330f };
		const char *const pixelNames[] = { "arbfp1", "ps_2_0", "glsl300esf", "glsl330f" };
		std::vector<const char *> pixelTaken;
		for (uint i = 0; i < 4; ++i)
		{
			if (drv->supportPixelProgram(pixelProfiles[i]))
				pixelTaken.push_back(pixelNames[i]);
		}
		ASSERT_TRUE(drv->supportVertexProgram(IProgram::nelvp)) << "the driver has no NeL vertex programs";
		ASSERT_FALSE(pixelTaken.empty()) << "the driver has no pixel programs";
		for (uint attempt = 0; attempt < 2; ++attempt)
		{
			const std::string what = toString("%s display, %s draw", display ? "second" : "first", attempt ? "second" : "first");
			size_t logSize = own.log().size();
			EXPECT_FALSE(drv->activeVertexProgram(vp)) << what << ": the vertex program is built";
			drv->activeVertexProgram(nullptr);
			std::vector<CLogCapture::CLine> lines = own.log().lines(logSize);
			if (attempt == 0)
				checkNoSourceTakenLine(lines, "'test/no source taken/vertex' (vp40)", vertexTaken, 1, (what + ", vertex program").c_str());
			else
				EXPECT_TRUE(lines.empty()) << what << ": the vertex program is tried again: " << formatLog(lines);
			logSize = own.log().size();
			EXPECT_FALSE(drv->activePixelProgram(pp)) << what << ": the pixel program is built";
			drv->activePixelProgram(nullptr);
			lines = own.log().lines(logSize);
			if (attempt == 0)
				checkNoSourceTakenLine(lines, "'test/no source taken/pixel' (gp5fp)", pixelTaken.data(), (uint)pixelTaken.size(), (what + ", pixel program").c_str());
			else
				EXPECT_TRUE(lines.empty()) << what << ": the pixel program is tried again: " << formatLog(lines);
		}
	}
}

// ***************************************************************************
// The profiles a display says it takes (supportVertexProgram and supportPixelProgram, of which the driver report makes
// its lists) are those its builds take: a program with a source of a profile it does not say it takes is refused as a
// program without a source it takes, and one of a profile it says it takes is tried (here with a text that is no
// program, which does not build).

struct CProfileCase
{
	IProgram::TProfile Profile;
	const char *Name;
};

// clang-format off
const CProfileCase s_VertexProfileCases[] = {
	{ IProgram::nelvp, "nelvp" }, { IProgram::vs_1_1, "vs_1_1" }, { IProgram::vs_2_0, "vs_2_0" },
	{ IProgram::arbvp1, "arbvp1" }, { IProgram::vp30, "vp30" }, { IProgram::vp40, "vp40" }, { IProgram::gp4vp, "gp4vp" }, { IProgram::gp5vp, "gp5vp" },
	{ IProgram::glsl330v, "glsl330v" }, { IProgram::glsl300esv, "glsl300esv" }, { IProgram::glsl3vi, "glsl3vi" }
};
const CProfileCase s_PixelProfileCases[] = {
	{ IProgram::ps_1_1, "ps_1_1" }, { IProgram::ps_1_2, "ps_1_2" }, { IProgram::ps_1_3, "ps_1_3" }, { IProgram::ps_1_4, "ps_1_4" }, { IProgram::ps_2_0, "ps_2_0" },
	{ IProgram::arbfp1, "arbfp1" }, { IProgram::fp40, "fp40" }, { IProgram::gp4fp, "gp4fp" }, { IProgram::gp5fp, "gp5fp" },
	{ IProgram::glsl330f, "glsl330f" }, { IProgram::glsl300esf, "glsl300esf" }
};
// clang-format on

/// For each profile, the display says it takes it if and only if it does not refuse a source of it as one it does not take
void checkProfilesTaken(CTestDriver &d, const char *display)
{
	IDriver *drv = d.driver();
	for (uint stage = 0; stage < 2; ++stage)
	{
		const bool vertex = stage == 0;
		const CProfileCase *cases = vertex ? s_VertexProfileCases : s_PixelProfileCases;
		const uint count = vertex ? sizeof(s_VertexProfileCases) / sizeof(s_VertexProfileCases[0]) : sizeof(s_PixelProfileCases) / sizeof(s_PixelProfileCases[0]);
		for (uint i = 0; i < count; ++i)
		{
			const bool said = vertex ? drv->supportVertexProgram(cases[i].Profile) : drv->supportPixelProgram(cases[i].Profile);
			CSmartPtr<CVertexProgram> vp;
			CSmartPtr<CPixelProgram> pp;
			IProgram::CSource *source = new IProgram::CSource();
			source->Profile = cases[i].Profile;
			source->DisplayName = toString("test/profile taken/%s", cases[i].Name);
			source->setSource("not a program\n");
			if (vertex)
			{
				vp = new CVertexProgram();
				vp->addSource(source);
			}
			else
			{
				pp = new CPixelProgram();
				pp->addSource(source);
			}
			const size_t logStart = d.log().size();
			if (vertex)
			{
				drv->activeVertexProgram(vp);
				drv->activeVertexProgram(nullptr);
			}
			else
			{
				drv->activePixelProgram(pp);
				drv->activePixelProgram(nullptr);
			}
			const std::vector<CLogCapture::CLine> lines = d.log().lines(logStart);
			bool refused = false;
			for (size_t l = 0; l < lines.size(); ++l)
				refused = refused || lines[l].Text.find("it has no source of a profile this display takes") != std::string::npos;
			EXPECT_EQ(refused, !said) << display << ", " << (vertex ? "vertex" : "pixel") << " profile " << cases[i].Name << ": the display says it "
			                          << (said ? "takes" : "does not take") << " the profile, and " << (refused ? "refuses" : "tries")
			                          << " a source of it: " << formatLog(lines);
		}
	}
}

template <TTestDriver D>
void testProfilesTaken(CDriverIT<D> &)
{
	// the display the driver has, then those of the diagnostics that take fewer programs
	struct CDisplay
	{
		const char *Name;
		uint32 Diagnostics;
		bool NoVertexPrograms;
	};
	std::vector<CDisplay> displays;
	displays.push_back({ "the display", 0, false });
	if (D == TestDriverOpenGl3)
		displays.push_back({ "a display without separable programs", IDriver::DiagnosticNoSeparablePrograms, false });
	if (D == TestDriverDirect3d)
		displays.push_back({ "a display without pixel shaders", IDriver::DiagnosticNoPixelShaders, false });
	if (D == TestDriverOpenGl || D == TestDriverDirect3d)
		displays.push_back({ "a display with its vertex programs disabled", 0, true });
	for (const CDisplay &display : displays)
	{
		CTestDriver own;
		own.DisableVertexPrograms = display.NoVertexPrograms;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | display.Diagnostics))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		if ((own.diagnostics() & display.Diagnostics) != display.Diagnostics)
		{
			std::cout << "  " << display.Name << ": not checked, the driver has not its diagnostic" << std::endl;
			continue;
		}
		checkProfilesTaken(own, display.Name);
	}
}

// ***************************************************************************
// The line of a program refused for having no source of a profile the display takes lists the profiles of its stage
// that the display says it takes, every one and those alone ("none" for none): on the display of each driver, on
// OpenGL 3 also one without separable programs, on Direct3D also one with its vertex programs disabled, as the client
// disables them with DisableVtxProgram.

/// The profiles in the parentheses at the end of a line, by their names; "none" for a line that lists none
std::set<std::string> listedProfiles(const std::string &line)
{
	std::set<std::string> listed;
	const std::string::size_type open = line.rfind('(');
	const std::string::size_type close = line.rfind(')');
	if (open == std::string::npos || close == std::string::npos || close < open)
		return listed;
	std::string name;
	for (std::string::size_type i = open + 1; i <= close; ++i)
	{
		if (i == close || line[i] == ' ')
		{
			if (!name.empty())
				listed.insert(name);
			name.clear();
		}
		else
			name += line[i];
	}
	return listed;
}

std::string joinNames(const std::set<std::string> &names)
{
	std::string joined;
	for (std::set<std::string>::const_iterator it = names.begin(); it != names.end(); ++it)
		joined += (joined.empty() ? "" : " ") + *it;
	return joined;
}

template <TTestDriver D>
void testNoSourceTakenProfiles(CDriverIT<D> &)
{
	struct CDisplay
	{
		const char *Name;
		uint32 Diagnostics;
		bool NoVertexPrograms;
	};
	std::vector<CDisplay> displays;
	displays.push_back({ "the display", 0, false });
	if (D == TestDriverOpenGl3)
		displays.push_back({ "a display without separable programs", IDriver::DiagnosticNoSeparablePrograms, false });
	if (D == TestDriverDirect3d)
		displays.push_back({ "a display with its vertex programs disabled", 0, true });
	for (const CDisplay &display : displays)
	{
		SCOPED_TRACE(display.Name);
		CTestDriver own;
		own.DisableVertexPrograms = display.NoVertexPrograms;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | display.Diagnostics))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		if ((own.diagnostics() & display.Diagnostics) != display.Diagnostics)
		{
			std::cout << "  " << display.Name << ": not checked, the driver has not its diagnostic" << std::endl;
			continue;
		}
		IDriver *drv = own.driver();
		for (uint stage = 0; stage < 2; ++stage)
		{
			const bool vertex = stage == 0;
			const CProfileCase *cases = vertex ? s_VertexProfileCases : s_PixelProfileCases;
			const uint count = vertex ? sizeof(s_VertexProfileCases) / sizeof(s_VertexProfileCases[0]) : sizeof(s_PixelProfileCases) / sizeof(s_PixelProfileCases[0]);
			std::set<std::string> taken;
			for (uint i = 0; i < count; ++i)
			{
				if (vertex ? drv->supportVertexProgram(cases[i].Profile) : drv->supportPixelProgram(cases[i].Profile))
					taken.insert(cases[i].Name);
			}
			if (taken.empty())
				taken.insert("none");
			// a source of a profile of no driver here
			const IProgram::TProfile profile = vertex ? IProgram::vp40 : IProgram::gp5fp;
			if (vertex ? drv->supportVertexProgram(profile) : drv->supportPixelProgram(profile))
			{
				std::cout << "  " << display.Name << ": " << (vertex ? "vp40" : "gp5fp") << " is taken, not checked" << std::endl;
				continue;
			}
			IProgram::CSource *source = new IProgram::CSource();
			source->Profile = profile;
			source->DisplayName = toString("test/profiles listed/%s", vertex ? "vertex" : "pixel");
			source->setSource("not a program\n");
			CSmartPtr<CVertexProgram> vp;
			CSmartPtr<CPixelProgram> pp;
			const size_t logStart = own.log().size();
			if (vertex)
			{
				vp = new CVertexProgram();
				vp->addSource(source);
				EXPECT_FALSE(drv->compileVertexProgram(vp)) << "the vertex program is built";
			}
			else
			{
				pp = new CPixelProgram();
				pp->addSource(source);
				EXPECT_FALSE(drv->compilePixelProgram(pp)) << "the pixel program is built";
			}
			const std::vector<CLogCapture::CLine> lines = own.log().lines(logStart);
			ASSERT_EQ(lines.size(), 1u) << (vertex ? "vertex" : "pixel") << " program, not one line: " << formatLog(lines);
			EXPECT_NE(lines[0].Text.find("it has no source of a profile this display takes"), std::string::npos) << lines[0].Text;
			const std::set<std::string> listed = listedProfiles(lines[0].Text);
			std::cout << "  " << testDriverName(D) << ", " << display.Name << ", " << (vertex ? "vertex" : "pixel") << " profiles said taken: "
			          << joinNames(taken) << "; listed: " << joinNames(listed) << std::endl;
			EXPECT_TRUE(listed == taken) << (vertex ? "vertex" : "pixel") << " program: the line lists " << joinNames(listed)
			                             << ", the display says it takes " << joinNames(taken) << ": " << lines[0].Text;
		}
	}
}

// ***************************************************************************
// Materials and states drawn by every driver, compared with the legacy OpenGL driver

struct CMaterialCase
{
	const char *Name;
	uint Format; // TTestVertexFormat
	bool Sphere;
	CMaterial::TShader Shader;
	int Lights; // 0 none, 1 directional, 2 point, 3 spot, 4 all three, 5 spot with a cutoff of a half turn, 6 spot of exponent 0,
	            // 7 spot of exponent 0 with a cutoff between a quarter and a half turn, turned away from the sphere
	bool Specular;
	bool VertexColorLighted;
	int Textures; // 2D textures on the first stages
	int TexEnv; // 0 default modulate, 1 add on stage 1, 2 interpolate constant, 3 add signed, 4 mad, 5 replace diffuse alpha
	int TexGen; // -1 none, else CMaterial::TTexCoordGenMode on stage 0
	bool UserTexMat;
	int Cube; // 0 none, 1 stage 1 (specular shader), 2 stage 0 with reflection texgen, 3 stage 1 with reflection texgen
	int Fog; // -1 none, else IDriver::TFogMode
	bool AlphaTest;
	bool Blend;
	int LightMaps;
	bool LightMapX2;
	int TableLights; // light table mode with this many lights, all per pixel when TablePerPixel
	bool TablePerPixel;
	int Opacity; // of a lit material: the alpha of its diffuse, which the lit vertices take (the vertex colour's with vcl)
};

// clang-format off
const CMaterialCase s_MaterialCases[] = {
	//  name                      format                                            sphere shader                 lights spec   vcl    tex env gen uTM    cube fog  aTest  blend  lm x2     table ppl opa
	{ "unlit_color",              0,                                                true,  CMaterial::Normal,     0,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "unlit_vertex_color",       TestVertexColor,                                  true,  CMaterial::Normal,     0,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_directional",          TestVertexNormal,                                 true,  CMaterial::Normal,     1,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_point",                TestVertexNormal,                                 true,  CMaterial::Normal,     2,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_spot",                 TestVertexNormal,                                 true,  CMaterial::Normal,     3,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_spot_half_turn",       TestVertexNormal,                                 true,  CMaterial::Normal,     5,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_spot_exponent_0",      TestVertexNormal,                                 true,  CMaterial::Normal,     6,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_spot_wide_cutoff",     TestVertexNormal,                                 true,  CMaterial::Normal,     7,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_all_specular",         TestVertexNormal,                                 true,  CMaterial::Normal,     4,     true,  false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_vertex_color",         TestVertexNormal | TestVertexColor,               true,  CMaterial::Normal,     1,     false, true,  0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lit_no_normal",            0,                                                true,  CMaterial::Normal,     1,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "secondary_color",          TestVertexSecondaryColor | TestVertexColor,       true,  CMaterial::Normal,     0,     false, false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex_modulate",             TestVertexUV0 | TestVertexColor,                  true,  CMaterial::Normal,     0,     false, false, 1,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex_lit",                  TestVertexUV0 | TestVertexNormal,                 true,  CMaterial::Normal,     1,     false, false, 1,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex2_add",                 TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::Normal,     0,     false, false, 2,  1,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex2_interpolate_const",   TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::Normal,     0,     false, false, 2,  2,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex2_add_signed",          TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::Normal,     0,     false, false, 2,  3,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex2_mad",                 TestVertexUV0 | TestVertexUV1 | TestVertexColor,  true,  CMaterial::Normal,     0,     false, false, 2,  4,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex4_stages",              TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::Normal,     0,     false, false, 4,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex_one_uv_two_stages",    TestVertexUV0,                                    true,  CMaterial::Normal,     0,     false, false, 2,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "tex_alpha_test",           TestVertexUV0,                                    true,  CMaterial::Normal,     0,     false, false, 1,  5,  -1, false, 0,   -1,  true,  false, 0, false, 0,    false, 255 },
	{ "tex_blend",                TestVertexUV0,                                    true,  CMaterial::Normal,     0,     false, false, 1,  5,  -1, false, 0,   -1,  false, true,  0, false, 0,    false, 255 },
	{ "texgen_sphere",            TestVertexNormal,                                 true,  CMaterial::Normal,     0,     false, false, 1,  0,  CMaterial::TexCoordGenReflect, false, 0, -1, false, false, 0, false, 0, false, 255 },
	{ "texgen_object",            0,                                                true,  CMaterial::Normal,     0,     false, false, 1,  0,  CMaterial::TexCoordGenObjectSpace, false, 0, -1, false, false, 0, false, 0, false, 255 },
	{ "texgen_eye",               0,                                                true,  CMaterial::Normal,     0,     false, false, 1,  0,  CMaterial::TexCoordGenEyeSpace, false, 0, -1, false, false, 0, false, 0, false, 255 },
	{ "user_tex_matrix",          TestVertexUV0,                                    true,  CMaterial::Normal,     0,     false, false, 1,  0,  -1, true,  0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "cube_reflect_stage0",      TestVertexNormal,                                 true,  CMaterial::Normal,     0,     false, false, 0,  0,  CMaterial::TexCoordGenReflect, false, 2, -1, false, false, 0, false, 0, false, 255 },
	{ "cube_reflect_user_matrix", TestVertexNormal,                                 true,  CMaterial::Normal,     0,     false, false, 0,  0,  CMaterial::TexCoordGenReflect, true,  2, -1, false, false, 0, false, 0, false, 255 },
	{ "cube_reflect_stage1",      TestVertexNormal | TestVertexUV0,                 true,  CMaterial::Normal,     0,     false, false, 1,  0,  -1, false, 3,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "specular_shader",          TestVertexNormal | TestVertexUV0,                 true,  CMaterial::Specular,   1,     false, false, 1,  0,  -1, false, 1,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "user_color",               TestVertexUV0,                                    true,  CMaterial::UserColor,  0,     false, false, 1,  0,  -1, false, 0,   -1,  false, false, 0, false, 0,    false, 255 },
	{ "lightmap_1",               TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::LightMap,   0,     false, false, 1,  0,  -1, false, 0,   -1,  false, false, 1, false, 0,    false, 255 },
	{ "lightmap_3_x2",            TestVertexUV0 | TestVertexUV1,                    true,  CMaterial::LightMap,   0,     false, false, 1,  0,  -1, false, 0,   -1,  false, false, 3, true,  0,    false, 255 },
	{ "fog_linear",               TestVertexNormal,                                 true,  CMaterial::Normal,     1,     false, false, 0,  0,  -1, false, 0,   IDriver::FogLinear, false, false, 0, false, 0, false, 255 },
	{ "fog_exp",                  TestVertexNormal,                                 true,  CMaterial::Normal,     1,     false, false, 0,  0,  -1, false, 0,   IDriver::FogExp, false, false, 0, false, 0, false, 255 },
	{ "fog_exp2_textured",        TestVertexNormal | TestVertexUV0,                 true,  CMaterial::Normal,     1,     false, false, 1,  0,  -1, false, 0,   IDriver::FogExp2, false, false, 0, false, 0, false, 255 },
	{ "table_lights_vertex",      TestVertexNormal,                                 true,  CMaterial::Normal,     0,     true,  false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 4,    false, 255 },
	{ "table_lights_pixel",       TestVertexNormal,                                 true,  CMaterial::Normal,     0,     true,  false, 0,  0,  -1, false, 0,   -1,  false, false, 0, false, 4,    true,  255 },
	{ "table_lights_pixel_vcl",   TestVertexNormal | TestVertexColor,               true,  CMaterial::Normal,     0,     false, true,  0,  0,  -1, false, 0,   -1,  false, false, 0, false, 4,    true,  255 },
	{ "lit_translucent",          TestVertexNormal,                                 true,  CMaterial::Normal,     1,     false, false, 0,  0,  -1, false, 0,   -1,  false, true,  0, false, 0,    false, 150 },
	{ "lit_spec_translucent",     TestVertexNormal,                                 true,  CMaterial::Normal,     4,     true,  false, 0,  0,  -1, false, 0,   -1,  false, true,  0, false, 0,    false, 150 },
	{ "tex_lit_translucent",      TestVertexUV0 | TestVertexNormal,                 true,  CMaterial::Normal,     1,     false, false, 1,  0,  -1, false, 0,   -1,  false, true,  0, false, 0,    false, 150 },
	{ "lit_vcl_translucent",      TestVertexNormal | TestVertexColor | TestVertexColorAlpha, true, CMaterial::Normal, 1, false, true,  0,  0,  -1, false, 0,   -1,  false, true,  0, false, 0,    false, 150 },
	{ "table_pixel_translucent",  TestVertexNormal,                                 true,  CMaterial::Normal,     0,     true,  false, 0,  0,  -1, false, 0,   -1,  false, true,  0, false, 4,    true,  150 },
};
// clang-format on

void setupCaseLights(IDriver *drv, const CMaterialCase &mc)
{
	for (uint i = 0; i < 8; ++i)
		drv->enableLight((uint8)i, false);
	drv->setAmbientColor(CRGBA(30, 30, 30));
	if (mc.Lights == 1 || mc.Lights == 4)
	{
		CLight light;
		light.setupDirectional(CRGBA(20, 20, 20), CRGBA(230, 220, 200), CRGBA(255, 255, 255), CVector(1.f, 1.f, -1.f).normed());
		drv->setLight(0, light);
		drv->enableLight(0, true);
	}
	if (mc.Lights == 2 || mc.Lights == 4)
	{
		CLight light;
		light.setupPointLight(CRGBA::Black, CRGBA(60, 200, 255), CRGBA(255, 255, 255), CVector(-1.5f, -2.f, 1.5f), CVector::Null);
		light.setupAttenuation(1.f, 6.f);
		drv->setLight(1, light);
		drv->enableLight(1, true);
	}
	if (mc.Lights == 3 || mc.Lights == 4)
	{
		CLight light;
		const CVector pos(1.5f, -2.5f, 1.f);
		light.setupSpotLight(CRGBA::Black, CRGBA(255, 120, 60), CRGBA(255, 255, 255), pos, (CVector::Null - pos).normed(), 1.f, 0.6f);
		light.setupAttenuation(2.f, 8.f);
		light.setupSpotExponent(0.3f);
		drv->setLight(2, light);
		drv->enableLight(2, true);
	}
	if (mc.Lights == 5 || mc.Lights == 6)
	{
		// a cutoff of a half turn is no cone (legacy OpenGL takes it as 180 degrees: a point light, its exponent left
		// out); an exponent of 0 is no falloff in the cone
		CLight light;
		const CVector pos(1.5f, -2.5f, 1.f);
		if (mc.Lights == 5)
			light.setupSpotLight(CRGBA::Black, CRGBA(255, 120, 60), CRGBA(255, 255, 255), pos, (CVector::Null - pos).normed(), 2.f, (float)NLMISC::Pi);
		else
			light.setupSpotLight(CRGBA::Black, CRGBA(255, 120, 60), CRGBA(255, 255, 255), pos, (CVector::Null - pos).normed(), 0.f, 0.6f);
		light.setupAttenuation(2.f, 8.f);
		drv->setLight(2, light);
		drv->enableLight(2, true);
	}
	if (mc.Lights == 7)
	{
		// a cutoff between a quarter and a half turn, which legacy OpenGL does not take (GL_SPOT_CUTOFF is [0, 90] or
		// 180 degrees): a half space in every driver. The axis of the spot is 95 degrees from the centre of the
		// sphere, which is seen within 20 degrees of it: a cutoff of 126 degrees would light all of it, the half space
		// lights the side nearest to its axis
		CLight light;
		const CVector pos(1.5f, -2.5f, 1.f);
		const CVector toSphere = (CVector::Null - pos).normed();
		const CVector side = (CVector::K ^ toSphere).normed(); // towards the viewer
		const float away = (float)NLMISC::Pi * 95.f / 180.f;
		const CVector axis = (toSphere * cosf(away) + side * sinf(away)).normed();
		light.setupSpotLight(CRGBA::Black, CRGBA(255, 120, 60), CRGBA(255, 255, 255), pos, axis, 0.f, (float)NLMISC::Pi * 0.7f);
		light.setupAttenuation(2.f, 8.f);
		drv->setLight(2, light);
		drv->enableLight(2, true);
	}
	if (mc.TableLights > 0)
	{
		drv->enableLightTableMode(true);
		drv->setLightTableSize((uint)mc.TableLights);
		sint16 indices[8];
		uint8 factors[8];
		for (int i = 0; i < mc.TableLights; ++i)
		{
			CLight light;
			if (i == 0)
				light.setupDirectional(CRGBA::Black, CRGBA(120, 120, 140), CRGBA(200, 200, 200), CVector(0.3f, 1.f, -0.5f).normed());
			else
			{
				const float angle = (float)i * 2.1f;
				light.setupPointLight(CRGBA::Black, CRGBA((uint8)(80 * i), 200, (uint8)(255 - 60 * i)), CRGBA(255, 255, 255),
				    CVector(cosf(angle) * 1.6f, -1.6f, sinf(angle) * 1.6f), CVector::Null);
				light.setupAttenuation(1.f, 4.f);
			}
			drv->setLightTableEntry((uint)i, light);
			indices[i] = (sint16)i;
			factors[i] = 255;
		}
		// the lights keep the attenuation of their entry: the factors hold none
		drv->setLights(indices, factors, (uint)mc.TableLights, mc.TablePerPixel ? (uint)mc.TableLights : 0, CRGBA(30, 30, 30), false);
	}
}

void setupCaseMaterial(CMaterial &mat, const CMaterialCase &mc, std::vector<CSmartPtr<ITexture>> &keep)
{
	const bool lighting = mc.Lights > 0 || mc.TableLights > 0;
	if (lighting)
	{
		mat.initLighted();
		mat.setDiffuse(CRGBA(255, 255, 255));
		mat.setAmbient(CRGBA(60, 60, 60));
		mat.setEmissive(CRGBA(10, 0, 20));
		mat.setSpecular(mc.Specular ? CRGBA(255, 255, 255) : CRGBA::Black);
		mat.setShininess(20.f);
		mat.setLightedVertexColor(mc.VertexColorLighted);
		mat.setOpacity((uint8)mc.Opacity);
	}
	else
	{
		mat.initUnlit();
		mat.setColor(CRGBA(200, 180, 120));
	}
	mat.setShader(mc.Shader);
	const CRGBA checkA[4] = { CRGBA(250, 60, 40), CRGBA(40, 250, 60), CRGBA(40, 60, 250), CRGBA(250, 250, 40) };
	const CRGBA checkB[4] = { CRGBA(240, 240, 240), CRGBA(20, 20, 20), CRGBA(128, 128, 128), CRGBA(60, 20, 90) };
	for (int t = 0; t < mc.Textures; ++t)
	{
		CSmartPtr<ITexture> tex = makeChecker(checkA[t], checkB[t], 2 + t * 2);
		keep.push_back(tex);
		mat.setTexture((uint8)t, tex);
	}
	if (mc.Cube == 1)
	{
		CSmartPtr<ITexture> cube = makeCube();
		keep.push_back(cube);
		mat.setTexture(1, cube);
	}
	else if (mc.Cube == 2)
	{
		CSmartPtr<ITexture> cube = makeCube();
		keep.push_back(cube);
		mat.setTexture(0, cube);
	}
	else if (mc.Cube == 3)
	{
		CSmartPtr<ITexture> cube = makeCube();
		keep.push_back(cube);
		mat.setTexture(1, cube);
		mat.setTexCoordGen(1, true);
		mat.setTexCoordGenMode(1, CMaterial::TexCoordGenReflect);
	}
	switch (mc.TexEnv)
	{
	case 1:
		mat.texEnvOpRGB(1, CMaterial::Add);
		break;
	case 2:
		mat.texEnvOpRGB(1, CMaterial::InterpolateConstant);
		mat.texConstantColor(1, CRGBA(255, 255, 255, 96));
		break;
	case 3:
		mat.texEnvOpRGB(1, CMaterial::AddSigned);
		break;
	case 4:
		mat.texEnvOpRGB(1, CMaterial::Mad);
		mat.texEnvArg2RGB(1, CMaterial::Diffuse, CMaterial::SrcColor);
		break;
	case 5:
		mat.texEnvOpAlpha(0, CMaterial::Replace);
		mat.texEnvArg0Alpha(0, CMaterial::Texture, CMaterial::SrcAlpha);
		break;
	default:
		break;
	}
	if (mc.TexGen >= 0)
	{
		mat.setTexCoordGen(0, true);
		mat.setTexCoordGenMode(0, (CMaterial::TTexCoordGenMode)mc.TexGen);
	}
	if (mc.UserTexMat)
	{
		CMatrix m;
		m.identity();
		m.rotateZ(0.5f);
		m.scale(CVector(2.f, 1.5f, 1.f));
		mat.enableUserTexMat(0, true);
		mat.setUserTexMat(0, m);
	}
	if (mc.AlphaTest)
	{
		mat.setAlphaTest(true);
		mat.setAlphaTestThreshold(0.5f);
	}
	if (mc.Blend)
	{
		mat.setBlend(true);
		mat.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);
		mat.setZWrite(false);
	}
	if (mc.Shader == CMaterial::UserColor)
		mat.setUserColor(CRGBA(60, 160, 255));
	for (int l = 0; l < mc.LightMaps; ++l)
	{
		const CRGBA lm[3] = { CRGBA(200, 100, 50), CRGBA(40, 150, 40), CRGBA(30, 30, 160) };
		CSmartPtr<ITexture> tex = makeChecker(lm[l], CRGBA(80, 80, 80), 2);
		keep.push_back(tex);
		mat.setLightMap((uint)l, tex);
		mat.setLightMapFactor((uint)l, CRGBA(255, 255, 255));
	}
	if (mc.LightMapX2)
		mat.setLightMapMulx2(true);
}

/** Why a driver draws a material case otherwise than legacy OpenGL, or null when it draws it the same: within a
 * mean difference of 2 and 3 % of the pixels that differ by more than 24 (rasterisation, precision, and the edges of
 * the faces of cube maps, which OpenGL ES always filters seamlessly) */
const char *legacyDifference(TTestDriver d, const std::string &name)
{
	if (name == "lit_no_normal")
		return "lit vertices without normals: legacy OpenGL lights them with its current normal (0, 0, 1), the others with none (the drivers but legacy OpenGL are compared with OpenGL 3)";
	(void)d; // the difference left is the one of every driver
	return nullptr;
}

/// Draws a case and reads it back; without the sphere, the floor of the case alone
void renderMaterialCase(IDriver *drv, const CMaterialCase &mc, CBitmap &picture, bool extendedView = false, bool sphere = true)
{
	CVertexBuffer vb;
	CIndexBuffer ib;
	if (mc.Sphere)
		buildSphere(vb, ib, 1.4f, 32, 16, mc.Format);
	std::vector<CSmartPtr<ITexture>> keep;
	CMaterial mat;
	setupCaseMaterial(mat, mc, keep);

	CVertexBuffer floorVb;
	CIndexBuffer floorIb;
	CMaterial floorMat;
	floorMat.initUnlit();
	floorMat.setDoubleSided(true);
	floorMat.setColor(CRGBA(90, 90, 90));
	buildRect(floorVb, floorIb, -3.f, -3.f, 3.f, 3.f, 1.6f, 1, 0);

	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupPerspectiveView(drv, s_Size, s_Size, extendedView);
		if (mc.Fog >= 0)
		{
			drv->enableFog(true);
			drv->setupFog(4.0f, 7.5f, CRGBA(100, 120, 140));
			drv->setupFogMode((IDriver::TFogMode)mc.Fog, 0.25f);
		}
		setupCaseLights(drv, mc);
		CMatrix model;
		model.identity();
		drv->setupModelMatrix(model);
		drv->activeVertexBuffer(floorVb);
		drv->activeIndexBuffer(floorIb);
		drv->renderTriangles(floorMat, 0, floorIb.getNumIndexes() / 3);
		if (sphere)
		{
			drv->setupModelMatrix(model);
			drv->activeVertexBuffer(vb);
			drv->activeIndexBuffer(ib);
			drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
		}
		if (mc.TableLights > 0)
			drv->enableLightTableMode(false);
		drv->enableFog(false);
		endFrame(drv, picture);
	}
}

const uint s_NumMaterialCases = sizeof(s_MaterialCases) / sizeof(s_MaterialCases[0]);

/// The pictures of the material cases, by driver and case: drawn by the test of the driver, or by a driver of its own
/// when a test compares with a driver whose test does not run in the process
std::map<std::string, CBitmap> s_CasePictures[TestDriverCount];
/// The floor of the cases alone, by driver
CBitmap s_FloorPicture[TestDriverCount];

void renderCasePictures(IDriver *drv, TTestDriver d)
{
	for (uint c = 0; c < s_NumMaterialCases; ++c)
		renderMaterialCase(drv, s_MaterialCases[c], s_CasePictures[d][s_MaterialCases[c].Name]);
	renderMaterialCase(drv, s_MaterialCases[0], s_FloorPicture[d], false, false);
}

/** The pictures of a driver to compare with: the ones its test drew, or drawn now by a driver of its own. False with
 * the reason when the build has no such driver or the driver cannot draw here. */
bool casePictures(TTestDriver d, std::string &reason)
{
	if (s_CasePictures[d].size() == s_NumMaterialCases)
		return true;
	if (!testDriverBuilt(d))
	{
		reason = toString("this build has no %s driver to compare with", testDriverName(d));
		return false;
	}
	CTestDriver own;
	std::string skip, error;
	if (!own.open(d, s_Size, s_Size, skip, error))
	{
		reason = toString("the %s driver, to compare with, cannot draw here: %s", testDriverName(d), (skip.empty() ? error : skip).c_str());
		return false;
	}
	renderCasePictures(own.driver(), d);
	return true;
}

/** How far a driver may draw a case from the picture it is compared with: a mean difference of the channels, and a
 * largest difference of a channel that at most a share of the pixels exceed (rasterisation and precision differ
 * between drivers at the edges of the faces and in the gradients). */
struct CCaseBound
{
	double Mean;
	int Difference;
	double Share;
};

/** The bound of a case for a driver compared with legacy OpenGL (or legacy OpenGL with Direct3D), by class of case: the
 * differences that the class has between the drivers, for the reason given with it. At most 0.5 % of the pixels may
 * exceed the difference: those are the pixels at the edges of the faces, which drivers rasterise and filter otherwise
 * (OpenGL ES filters across the faces of cube maps, its texels at the edge of the sphere differ by up to the whole
 * range). */
CCaseBound caseBound(TTestDriver d, const CMaterialCase &mc)
{
	const std::string name = mc.Name;
	CCaseBound bound;
	bound.Share = 0.005;
	// the same colours: rounding
	bound.Mean = 0.25;
	bound.Difference = 2;
	if (mc.Specular && (mc.Lights > 0 || mc.TableLights > 0))
	{
		// a specular light: legacy OpenGL lights the specular for a viewer at infinity (it leaves
		// GL_LIGHT_MODEL_LOCAL_VIEWER false), the others for the viewer where it is; the OpenGL 3 programs light
		// the per-pixel lights per pixel
		bound.Mean = 1.0;
		bound.Difference = 32;
	}
	else if (mc.TablePerPixel)
	{
		// lights lit per pixel by the OpenGL 3 programs, per vertex by the others
		bound.Mean = 0.2;
		bound.Difference = 8;
	}
	if (d == TestDriverDirect3d)
	{
		if (mc.Fog >= 0)
		{
			// Direct3D computes the fog per vertex (D3DRS_FOGVERTEXMODE) and interpolates it
			bound.Mean = 1.0;
			bound.Difference = 12;
		}
		else if (name == "lit_spot")
		{
			// a spot cone narrower than a half space: Direct3D falls off linearly from an inner cone (CDriverD3D::setLightInternal)
			bound.Mean = 0.5;
			bound.Difference = 28;
		}
	}
	return bound;
}

/// The colours that a case has at known pixels in every driver: the background, the floor, and the colour of an unlit
/// sphere at its middle
void checkKnownPixels(const CMaterialCase &mc, const CBitmap &picture, const char *driver)
{
	EXPECT_TRUE(nearColor(pixelAt(picture, s_Size - 4, s_Size - 4), s_Background, 1))
	    << driver << " " << mc.Name << ": the background is " << pixelAt(picture, s_Size - 4, s_Size - 4).toString();
	if (mc.Fog < 0)
	{
		EXPECT_TRUE(nearColor(pixelAt(picture, 12, 12), CRGBA(90, 90, 90), 1))
		    << driver << " " << mc.Name << ": the floor is " << pixelAt(picture, 12, 12).toString();
	}
	if (std::string(mc.Name) == "unlit_color")
	{
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(200, 180, 120), 1))
		    << driver << " " << mc.Name << ": the middle of the sphere is " << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
	}
}

/// Compares the pictures of a case, reports it, and checks it against its bound
void compareCase(TTestDriver d, const CMaterialCase &mc, const CBitmap &picture, const CBitmap &reference, const char *with, std::stringstream &report,
    const CCaseBound *boundOf = nullptr)
{
	double mean, share;
	compareBitmaps(picture, reference, 24, mean, share);
	const CCaseBound bound = boundOf ? *boundOf : caseBound(d, mc);
	const int largest = differenceOverShare(picture, reference, 0.0);
	const int overShare = differenceOverShare(picture, reference, bound.Share);
	const int over1 = differenceOverShare(picture, reference, 0.01);
	const int over01 = differenceOverShare(picture, reference, 0.001);
	report << toString("  %-26s with %s: mean %6.2f, largest %3d, over 1 %% %3d, over 0.1 %% %3d, over %.1f %% %3d (bound %3d)", mc.Name, with, mean,
	    largest, over1, over01, bound.Share * 100.0, overShare, bound.Difference)
	       << "\n";
	EXPECT_LE(mean, bound.Mean) << mc.Name << " is drawn otherwise than by " << with;
	EXPECT_LE(overShare, bound.Difference) << mc.Name << " is drawn otherwise than by " << with << ": more than " << bound.Share * 100.0
	                                       << " % of the pixels differ by more than " << bound.Difference;
}

template <TTestDriver D>
void testMaterialCases(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	std::stringstream report;
	s_CasePictures[D].clear();
	for (uint c = 0; c < s_NumMaterialCases; ++c)
	{
		const CMaterialCase &mc = s_MaterialCases[c];
		const size_t logStart = CDriverIT<D>::s_Driver->log().size();
		CBitmap &picture = s_CasePictures[D][mc.Name];
		renderMaterialCase(drv, mc, picture);
		savePicture(picture, toString("%s_case_%s.tga", testDriverName(D), mc.Name));
		std::vector<std::string> problems = problemLines(CDriverIT<D>::s_Driver->log().lines(logStart));
		for (size_t i = 0; i < problems.size(); ++i)
			report << "  " << mc.Name << " log: " << problems[i] << "\n";
	}
	renderMaterialCase(drv, s_MaterialCases[0], s_FloorPicture[D], false, false);

	// every case draws its sphere in front of the floor, with the colours the case gives some of its pixels
	for (uint c = 0; c < s_NumMaterialCases; ++c)
	{
		const CMaterialCase &mc = s_MaterialCases[c];
		const CBitmap &picture = s_CasePictures[D][mc.Name];
		EXPECT_GT(countDiffering(picture, s_FloorPicture[D], 8), 300u) << mc.Name << ": the sphere is not drawn";
		checkKnownPixels(mc, picture, testDriverName(D));
	}

	// legacy OpenGL is the reference of the others, and Direct3D its second witness; a driver whose test does not run
	// in the process draws the pictures to compare with now
	const TTestDriver with = D == TestDriverOpenGl ? TestDriverDirect3d : TestDriverOpenGl;
	std::string reason;
	const bool compared = casePictures(with, reason);
	drv->activate();
	if (compared)
	{
		for (uint c = 0; c < s_NumMaterialCases; ++c)
		{
			const CMaterialCase &mc = s_MaterialCases[c];
			const char *difference = legacyDifference(D == TestDriverOpenGl ? with : D, mc.Name);
			if (difference)
			{
				report << "  " << mc.Name << ": not compared with " << testDriverName(with) << " (" << difference << ")\n";
				continue;
			}
			compareCase(D == TestDriverOpenGl ? with : D, mc, s_CasePictures[D][mc.Name], s_CasePictures[with][mc.Name], testDriverName(with), report);
		}
	}

	// lit vertices without normals: the drivers but legacy OpenGL agree, with OpenGL 3 as the reference
	if (D != TestDriverOpenGl && D != TestDriverOpenGl3)
	{
		std::string reasonGl3;
		const bool gl3 = casePictures(TestDriverOpenGl3, reasonGl3);
		drv->activate();
		for (uint c = 0; gl3 && c < s_NumMaterialCases; ++c)
		{
			const CMaterialCase &mc = s_MaterialCases[c];
			if (std::string(mc.Name) == "lit_no_normal")
				compareCase(D, mc, s_CasePictures[D][mc.Name], s_CasePictures[TestDriverOpenGl3][mc.Name], testDriverName(TestDriverOpenGl3), report);
		}
		if (!gl3)
			report << "  lit_no_normal: not compared (" << reasonGl3 << ")\n";
	}
	std::cout << report.str();
	saveText(report.str(), toString("%s_cases.txt", testDriverName(D)));
	if (!compared)
		GTEST_SKIP() << "the cases are not compared: " << reason;
}

// ***************************************************************************
// The generated texture coordinates with the view set up as the scene does it (setupViewMatrixEx, with the camera
// position): the same picture as with setupViewMatrix. Direct3D reflected otherwise with setupViewMatrix.

template <TTestDriver D>
void testViewSetup(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const char *names[] = { "specular_shader", "cube_reflect_stage0", "cube_reflect_user_matrix", "cube_reflect_stage1", "texgen_sphere", "texgen_eye" };
	for (uint n = 0; n < sizeof(names) / sizeof(names[0]); ++n)
		for (uint c = 0; c < sizeof(s_MaterialCases) / sizeof(s_MaterialCases[0]); ++c)
		{
			const CMaterialCase &mc = s_MaterialCases[c];
			if (strcmp(mc.Name, names[n]) != 0)
				continue;
			CBitmap plain, extended;
			renderMaterialCase(drv, mc, plain);
			renderMaterialCase(drv, mc, extended, true);
			savePicture(extended, toString("%s_view_ex_%s.tga", testDriverName(D), mc.Name));
			double mean, share;
			compareBitmaps(extended, plain, 24, mean, share);
			std::cout << toString("  %-26s with setupViewMatrixEx: mean difference %6.2f, %5.1f %%", mc.Name, mean, share * 100.0) << std::endl;
			EXPECT_LE(mean, 2.0) << mc.Name << " is drawn otherwise with setupViewMatrixEx";
			EXPECT_LE(share, 0.03) << mc.Name << " is drawn otherwise with setupViewMatrixEx";
		}
}

// ***************************************************************************
// The cost of drawing many objects with many materials: what the combined programs are for

template <TTestDriver D>
void testDrawCost(CDriverIT<D> &)
{
	// a driver of its own, without the diagnostics of the others (a debug context checks more)
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error, -1, 0))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	IDriver::CProgramStats statsBefore;
	drv->getProgramStats(statsBefore);
	// 32 x 16 small spheres, each with a material of its own; a quarter of them textured, half lit, some with a second
	// stage, some with alpha test: the material changes on every draw
	const uint columns = 32;
	const uint rows = 16;
	const uint count = columns * rows;
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildSphere(vb, ib, 0.06f, 8, 6, TestVertexNormal | TestVertexUV0 | TestVertexUV1);
	std::vector<CSmartPtr<ITexture>> textures;
	for (uint t = 0; t < 4; ++t)
		textures.push_back(makeChecker(CRGBA((uint8)(60 * t), 200, (uint8)(255 - 60 * t)), CRGBA::White, 2 + t));
	std::vector<CMaterial> materials(count);
	for (uint i = 0; i < count; ++i)
	{
		CMaterial &mat = materials[i];
		if (i % 2)
		{
			mat.initLighted();
			mat.setDiffuse(CRGBA((uint8)(i * 7), (uint8)(i * 13), (uint8)(i * 29)));
			mat.setSpecular((i % 3) ? CRGBA::White : CRGBA::Black);
			mat.setShininess(8.f + (float)(i % 5) * 4.f);
		}
		else
		{
			mat.initUnlit();
			mat.setColor(CRGBA((uint8)(i * 11), (uint8)(i * 5), (uint8)(i * 3)));
		}
		if (i % 4 == 0)
			mat.setTexture(0, textures[(i / 4) % 4]);
		if (i % 8 == 0)
		{
			mat.setTexture(1, textures[(i / 8 + 1) % 4]);
			mat.texEnvOpRGB(1, (i % 16) ? CMaterial::Add : CMaterial::Modulate);
		}
		if (i % 12 == 0)
		{
			mat.setAlphaTest(true);
			mat.setAlphaTestThreshold(0.3f);
		}
	}

	CBitmap picture;
	const uint warmup = 20;
	const uint frames = (D == TestDriverOpenGlEs3) ? 60 : 200;
	std::string text;
	// first all the draws with one material, then each with its own
	for (uint scenario = 0; scenario < 2; ++scenario)
	{
		std::vector<double> times, submits;
		for (uint frame = 0; frame < warmup + frames; ++frame)
		{
			TTicks start = CTime::getPerformanceTime();
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			for (uint l = 0; l < 8; ++l)
				drv->enableLight((uint8)l, false);
			CLight light;
			light.setupDirectional(CRGBA(30, 30, 30), CRGBA(230, 230, 230), CRGBA::White, CVector(0.5f, 1.f, -0.5f).normed());
			drv->setLight(0, light);
			drv->enableLight(0, true);
			drv->activeVertexBuffer(vb);
			drv->activeIndexBuffer(ib);
			for (uint i = 0; i < count; ++i)
			{
				CMatrix model;
				model.identity();
				model.setPos(CVector(-0.95f + 1.9f * (float)(i % columns) / (float)(columns - 1), 0.f, -0.9f + 1.8f * (float)(i / columns) / (float)(rows - 1)));
				drv->setupModelMatrix(model);
				drv->renderTriangles(materials[scenario == 0 ? 1 : i], 0, ib.getNumIndexes() / 3);
			}
			double submitted = CTime::ticksToSecond(CTime::getPerformanceTime() - start);
			drv->finish();
			double seconds = CTime::ticksToSecond(CTime::getPerformanceTime() - start);
			if (frame == warmup + frames - 1)
				drv->getBuffer(picture);
			drv->swapBuffers();
			if (frame >= warmup)
			{
				times.push_back(seconds * 1000.0);
				submits.push_back(submitted * 1000.0);
			}
		}
		savePicture(picture, toString("%s_draw_cost_%u.tga", testDriverName(D), scenario));
		std::sort(times.begin(), times.end());
		std::sort(submits.begin(), submits.end());
		double sum = 0.0;
		for (size_t i = 0; i < times.size(); ++i)
			sum += times[i];
		const double median = times[times.size() / 2];
		const double mean = sum / (double)times.size();
		const double submitMedian = submits[submits.size() / 2];
		const std::string line = toString("%s: %u draws with %s, %u frames: submitted in %.3f ms (median, %.2f us per draw), finished in %.3f ms (median; mean %.3f, min %.3f, max %.3f)",
		    testDriverName(D), count, scenario == 0 ? "one material" : "a material each", frames, submitMedian, submitMedian * 1000.0 / (double)count,
		    median, mean, times.front(), times.back());
		std::cout << "  " << line << std::endl;
		text += line + "\n";
	}
	IDriver::CProgramStats stats;
	std::string programs;
	if (drv->getProgramStats(stats))
		programs = "  programs: " + formatProgramStats(stats);
	std::cout << programs << std::endl;
	saveText(text + programs + "\n", toString("%s_draw_cost.txt", testDriverName(D)));
	EXPECT_FALSE(isUniform(picture));
	checkProgramStats(drv, statsBefore, "drawCost");
}

// ***************************************************************************
// Occlusion queries: what the lens flares use

/// The visible count of a query once its result is there (a few frames at most)
bool waitQuery(IDriver *drv, IOcclusionQuery *query, uint &visible)
{
	for (uint i = 0; i < 1000; ++i)
	{
		IOcclusionQuery::TOcclusionType type = query->getOcclusionType();
		if (type != IOcclusionQuery::NotAvailable)
		{
			visible = query->getVisibleCount();
			return true;
		}
		drv->flush();
		nlSleep(1);
	}
	return false;
}

template <TTestDriver D>
void testOcclusionQuery(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	if (!drv->supportOcclusionQuery())
		GTEST_SKIP() << "the driver has no occlusion queries";
	// an occluder in front, a small rectangle behind it and one beside it
	CVertexBuffer occluderVb, hiddenVb, shownVb;
	CIndexBuffer occluderIb, hiddenIb, shownIb;
	buildRect(occluderVb, occluderIb, -0.6f, -0.6f, 0.6f, 0.6f, -1.f, 1, 0);
	buildRect(hiddenVb, hiddenIb, -0.2f, -0.2f, 0.2f, 0.2f, 1.f, 1, 0);
	buildRect(shownVb, shownIb, 0.7f, 0.7f, 0.9f, 0.9f, 1.f, 1, 0);
	CMaterial occluder, probe;
	occluder.initUnlit();
	occluder.setDoubleSided(true);
	occluder.setColor(CRGBA(100, 100, 100));
	// a probe as the flares draw it: no colour, no depth written, depth tested
	probe.initUnlit();
	probe.setDoubleSided(true);
	probe.setColor(CRGBA::White);
	probe.setZWrite(false);
	IOcclusionQuery *hidden = drv->createOcclusionQuery();
	IOcclusionQuery *shown = drv->createOcclusionQuery();
	ASSERT_TRUE(hidden != nullptr && shown != nullptr);
	for (uint frame = 0; frame < 3; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, occluderVb, occluderIb, occluder);
		drv->setColorMask(false, false, false, false);
		hidden->begin();
		drawMesh(drv, hiddenVb, hiddenIb, probe);
		hidden->end();
		shown->begin();
		drawMesh(drv, shownVb, shownIb, probe);
		shown->end();
		drv->setColorMask(true, true, true, true);
		CBitmap picture;
		endFrame(drv, picture);
		uint hiddenCount = 0, shownCount = 0;
		ASSERT_TRUE(waitQuery(drv, hidden, hiddenCount)) << "no result of the query of the hidden rectangle";
		ASSERT_TRUE(waitQuery(drv, shown, shownCount)) << "no result of the query of the visible rectangle";
		EXPECT_EQ(hidden->getOcclusionType(), IOcclusionQuery::Occluded) << "frame " << frame;
		EXPECT_EQ(hiddenCount, 0u) << "frame " << frame;
		EXPECT_EQ(shown->getOcclusionType(), IOcclusionQuery::NotOccluded) << "frame " << frame;
		// 0.1 x 0.1 of a 2 x 2 view of 128 x 128: about 164 samples (a query of "any sample" says 1)
		EXPECT_GT(shownCount, 0u) << "frame " << frame;
		if (frame == 0)
			std::cout << "  visible samples: hidden " << hiddenCount << ", shown " << shownCount << std::endl;
	}
	drv->deleteOcclusionQuery(hidden);
	drv->deleteOcclusionQuery(shown);
}

// ***************************************************************************
// A texture as render target, then drawn

/// Draws into a texture target, then the target full screen; name says what came before, for the pictures
void checkRenderTarget(IDriver *drv, TTestDriver d, const char *name)
{
	// a frame buffer object target, as the render target manager of the engine makes them
	CSmartPtr<CTextureOffscreen> target = new CTextureOffscreen();
	target->setRenderTarget(true);
	target->setReleasable(false);
	target->resize(64, 64);
	target->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	target->setWrapS(ITexture::Clamp);
	target->setWrapT(ITexture::Clamp);
	EXPECT_TRUE(drv->setupTexture(*target));

	CVertexBuffer upperVb, quadVb;
	CIndexBuffer upperIb, quadIb;
	buildRect(upperVb, upperIb, -1.f, 0.f, 1.f, 1.f, 0.f, 1, 0);
	buildRect(quadVb, quadIb, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexUV0);
	CMaterial colour, textured;
	colour.initUnlit();
	colour.setDoubleSided(true);
	colour.setColor(CRGBA(40, 200, 90));
	textured.initUnlit();
	textured.setDoubleSided(true);
	textured.setTexture(0, target);

	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		const bool set = drv->setRenderTarget(target, 0, 0, 64, 64);
		EXPECT_TRUE(set) << "no render target";
		if (!set)
			return;
		drv->clear2D(CRGBA(200, 30, 160));
		drv->clearZBuffer();
		setupFrontView(drv, 64, 64);
		drawMesh(drv, upperVb, upperIb, colour);
		CBitmap targetPicture;
		drv->getBuffer(targetPicture);
		if (frame == 1)
			savePicture(targetPicture, toString("%s_%s_itself.tga", testDriverName(d), name));
		drv->setRenderTarget(nullptr);
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, quadVb, quadIb, textured);
		endFrame(drv, picture);
	}
	savePicture(picture, toString("%s_%s.tga", testDriverName(d), name));
	// the target was drawn with its upper half green and lower half magenta, then shown full screen: which half
	// comes on top depends on where the driver has the first row of a render target (textureCoordinateAlternativeMode)
	const CRGBA upper = pixelAt(picture, s_Size / 2, s_Size / 4);
	const CRGBA lower = pixelAt(picture, s_Size / 2, (s_Size * 3) / 4);
	const CRGBA green(40, 200, 90), magenta(200, 30, 160);
	const bool upright = nearColor(upper, green, 4) && nearColor(lower, magenta, 4);
	const bool flipped = nearColor(upper, magenta, 4) && nearColor(lower, green, 4);
	std::cout << "  the render target shows " << (upright ? "upright" : (flipped ? "upside down" : "neither way")) << " through texture coordinates from the top, alternative mode "
	          << (drv->textureCoordinateAlternativeMode() ? "on" : "off") << std::endl;
	EXPECT_TRUE(upright || flipped) << "upper " << upper.toString() << ", lower " << lower.toString();
}

template <TTestDriver D>
void testRenderTarget(CDriverIT<D> &)
{
	checkRenderTarget(CDriverIT<D>::s_Driver->driver(), D, "render_target");
}

// ***************************************************************************
// Render targets made, drawn into and released: the frame buffer objects and the depth and stencil render buffers
// made for them go with them. The legacy OpenGL driver kept the frame buffer object of every target it released

#ifdef NL_OS_WINDOWS
typedef unsigned char(APIENTRY *TGlIsName)(unsigned name);

/// glIsFramebuffer and glIsRenderbuffer of the context of a driver; false when it has none
bool glNameQueries(TTestDriver d, TGlIsName &isFramebuffer, TGlIsName &isRenderbuffer)
{
	isFramebuffer = nullptr;
	isRenderbuffer = nullptr;
	if (d == TestDriverOpenGlEs3)
	{
		HMODULE gles = GetModuleHandleA("libGLESv2.dll");
		if (gles)
		{
			isFramebuffer = (TGlIsName)GetProcAddress(gles, "glIsFramebuffer");
			isRenderbuffer = (TGlIsName)GetProcAddress(gles, "glIsRenderbuffer");
		}
	}
	else if (d == TestDriverOpenGl || d == TestDriverOpenGl3)
	{
		typedef PROC(WINAPI * TWglGetProcAddress)(LPCSTR name);
		HMODULE gl = GetModuleHandleA("opengl32.dll");
		TWglGetProcAddress getProc = gl ? (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress") : nullptr;
		if (getProc)
		{
			// (the legacy driver makes them through EXT_framebuffer_object)
			isFramebuffer = (TGlIsName)getProc("glIsFramebuffer");
			if (!isFramebuffer)
				isFramebuffer = (TGlIsName)getProc("glIsFramebufferEXT");
			isRenderbuffer = (TGlIsName)getProc("glIsRenderbuffer");
			if (!isRenderbuffer)
				isRenderbuffer = (TGlIsName)getProc("glIsRenderbufferEXT");
		}
	}
	return isFramebuffer && isRenderbuffer;
}

/// How many of the names below 4096 are objects of the kind the query asks for, in the current context
uint countGlNames(TGlIsName is)
{
	uint count = 0;
	for (unsigned name = 1; name < 4096; ++name)
	{
		if (is(name))
			++count;
	}
	return count;
}
#endif

template <TTestDriver D>
void testRenderTargetsReleased(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the names of the GL objects are asked through the functions of opengl32 or libGLESv2 (Windows only)";
#else
	if (D == TestDriverDirect3d)
		GTEST_SKIP() << "the Direct3D driver draws into a render target without frame buffer objects";
	TGlIsName isFramebuffer, isRenderbuffer;
	if (!glNameQueries(D, isFramebuffer, isRenderbuffer))
		GTEST_SKIP() << "the context has no glIsFramebuffer or no glIsRenderbuffer";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	drv->activate();
	const uint framebuffers = countGlNames(isFramebuffer);
	const uint renderbuffers = countGlNames(isRenderbuffer);

	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, 0.f, 1.f, 1.f, 0.f, 1, 0);
	CMaterial colour;
	colour.initUnlit();
	colour.setDoubleSided(true);
	colour.setColor(CRGBA(40, 200, 90));
	// targets of three sizes, each size with depth and stencil render buffers of its own while a target of it lives
	for (uint k = 0; k < 9; ++k)
	{
		const uint32 size = 32 + 16 * (k % 3);
		CSmartPtr<CTextureOffscreen> target = new CTextureOffscreen();
		target->setRenderTarget(true);
		target->setReleasable(false);
		target->resize(size, size);
		target->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
		target->setWrapS(ITexture::Clamp);
		target->setWrapT(ITexture::Clamp);
		ASSERT_TRUE(drv->setupTexture(*target));
		ASSERT_TRUE(drv->setRenderTarget(target, 0, 0, size, size)) << "no render target of " << size << " pixels";
		drv->clear2D(CRGBA(200, 30, 160));
		drv->clearZBuffer();
		setupFrontView(drv, size, size);
		drawMesh(drv, vb, ib, colour);
		drv->setRenderTarget(nullptr);
		if (k == 0)
		{
			// while it lives, the target has a frame buffer object and depth and stencil render buffers
			EXPECT_EQ(framebuffers + 1, countGlNames(isFramebuffer)) << "the target drew without a frame buffer object of its own";
			EXPECT_LT(renderbuffers, countGlNames(isRenderbuffer)) << "the target drew without depth and stencil render buffers";
		}
	}
	std::cout << "  frame buffer objects " << framebuffers << " before the targets, " << countGlNames(isFramebuffer) << " after; render buffers "
	          << renderbuffers << " before, " << countGlNames(isRenderbuffer) << " after" << std::endl;
	EXPECT_EQ(framebuffers, countGlNames(isFramebuffer)) << "the frame buffer objects of released render targets stay";
	EXPECT_EQ(renderbuffers, countGlNames(isRenderbuffer)) << "the render buffers of released render targets stay";
#endif
}

// ***************************************************************************
// A program of the user that an OpenGL driver refuses leaves no object of the context behind: in the OpenGL 3 driver the
// separable program of a source that does not compile, and the shader of a source of a linked profile that has uniforms
// outside blocks; in the legacy driver the program of an assembly source with an error

template <TTestDriver D>
void testRefusedProgramObjects(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the names of the GL objects are asked through the functions of opengl32 (Windows only)";
#else
	if (D != TestDriverOpenGl && D != TestDriverOpenGl3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no objects of a context of opengl32";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	drv->activate();
	typedef PROC(WINAPI * TWglGetProcAddress)(LPCSTR name);
	HMODULE gl = GetModuleHandleA("opengl32.dll");
	TWglGetProcAddress getProc = gl ? (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress") : nullptr;
	TGlIsName isProgram = getProc ? (TGlIsName)getProc(D == TestDriverOpenGl ? "glIsProgramARB" : "glIsProgram") : nullptr;
	TGlIsName isShader = getProc ? (TGlIsName)getProc("glIsShader") : nullptr;
	ASSERT_TRUE(isProgram && isShader) << "the context has no glIsProgram or no glIsShader";
	if (D == TestDriverOpenGl)
	{
		// a name the source does not declare, in a vertex and in a pixel program
		if (!drv->supportVertexProgram(IProgram::arbvp1) || !drv->supportPixelProgram(IProgram::arbfp1))
			GTEST_SKIP() << "the display does not take arbvp1 and arbfp1";
		const uint programs = countGlNames(isProgram);
		CSmartPtr<CVertexProgram> vp = new CVertexProgram();
		IProgram::CSource *vs = new IProgram::CSource();
		vs->Profile = IProgram::arbvp1;
		vs->DisplayName = "test/refused program objects/arbvp1";
		vs->setSource("!!ARBvp1.0\nMOV result.position, place;\nEND\n");
		vp->addSource(vs);
		EXPECT_FALSE(drv->compileVertexProgram(vp)) << "the vertex program is built";
		EXPECT_EQ(countGlNames(isProgram), programs) << "the program object of the refused vertex program stays";
		CSmartPtr<CPixelProgram> pp = new CPixelProgram();
		IProgram::CSource *ps = new IProgram::CSource();
		ps->Profile = IProgram::arbfp1;
		ps->DisplayName = "test/refused program objects/arbfp1";
		ps->setSource("!!ARBfp1.0\nMOV result.color, colour;\nEND\n");
		pp->addSource(ps);
		EXPECT_FALSE(drv->compilePixelProgram(pp)) << "the pixel program is built";
		EXPECT_EQ(countGlNames(isProgram), programs) << "the program object of the refused pixel program stays";
		return;
	}
	IDriver::CProgramStats stats;
	ASSERT_TRUE(drv->getProgramStats(stats));
	if (!stats.LinkedPrograms)
		GTEST_SKIP() << "the display has no linked programs";

	struct CCase
	{
		const char *Name;
		IProgram::TProfile Profile;
		const char *Source;
	};
	const CCase cases[] = {
		// separable: a name the program does not declare
		{ "separable source that does not compile", IProgram::glsl330f,
		    "#version 330\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = colour;\n}\n" },
		// linked: a uniform outside a block, which the linked programs do not set
		{ "linked source with a uniform outside a block", IProgram::glsl300esf,
		    "#version 300 es\nprecision highp float;\nuniform vec4 colour;\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = colour;\n}\n" },
	};
	for (const CCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		CSmartPtr<CPixelProgram> program = new CPixelProgram();
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = c.Profile;
		source->DisplayName = toString("test/refused program objects/%s", c.Name);
		source->setSource(c.Source);
		program->addSource(source);
		const uint programs = countGlNames(isProgram);
		const uint shaders = countGlNames(isShader);
		EXPECT_FALSE(drv->compilePixelProgram(program)) << "the program is built";
		EXPECT_EQ(countGlNames(isProgram), programs) << "program objects of the refused program stay";
		EXPECT_EQ(countGlNames(isShader), shaders) << "shader objects of the refused program stay";
	}
#endif
}

// ***************************************************************************
// A vertex program insert of which no variant compiles is refused as any program whose source does not: compiled and
// activated it says no, once with a line that names it, it leaves no driver info and no object of the context behind,
// and a draw after the refusal is drawn as without a program. On the display of the suite, on one without separable
// programs and on one with the programs of each material.

/// The insert drawn as an engine caller would, on the display of a driver object of the OpenGL 3 driver
void checkInsertRefused(CTestDriver &d)
{
	IDriver *drv = d.driver();
	ASSERT_TRUE(drv->supportVertexProgram(IProgram::glsl3vi));
	CSmartPtr<CVertexProgram> insert = new CVertexProgram();
	{
		// a name it does not declare
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl3vi;
		source->DisplayName = "test/refused insert";
		source->setSource("void nlPreTransform(inout vec4 pos, inout vec3 norm, inout vec4 tc0, inout vec4 tangent)\n{\n\tpos.x += offset;\n}\n");
		insert->addSource(source);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	for (uint attempt = 0; attempt < 2; ++attempt)
	{
		SCOPED_TRACE(attempt ? "again" : "at first");
		const size_t logStart = d.log().size();
		EXPECT_FALSE(drv->compileVertexProgram(insert)) << "the insert is built";
		EXPECT_TRUE((IProgramDrvInfos *)insert->m_DrvInfo == nullptr) << "the insert has a driver info";
		uint named = 0;
		const std::vector<CLogCapture::CLine> refusal = d.log().lines(logStart);
		for (size_t i = 0; i < refusal.size(); ++i)
			named += refusal[i].Text.find("'test/refused insert' is not built") != std::string::npos ? 1 : 0;
		EXPECT_EQ(named, attempt ? 0u : 1u) << "lines that say the insert is not built: " << formatLog(refusal);
		if (attempt)
			EXPECT_TRUE(refusal.empty()) << "the insert is tried again: " << formatLog(refusal);
		// drawn without looking at the refusal: as without a program, without a word
		const size_t drawStart = d.log().size();
		CBitmap picture;
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_FALSE(drv->activeVertexProgram(insert)) << "the insert is active";
		drawMesh(drv, vb, ib, mat);
		drv->activeVertexProgram(nullptr);
		endFrame(drv, picture);
		const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
		EXPECT_TRUE(nearColor(middle, CRGBA(220, 40, 30), 3)) << "drawn " << middle.toString();
		const std::vector<std::string> problems = problemLines(d.log().lines(drawStart));
		for (size_t i = 0; i < problems.size(); ++i)
			ADD_FAILURE() << "log of the draw: " << problems[i];
	}
}

template <TTestDriver D>
void testInsertRefused(CDriverIT<D> &)
{
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	if (!d.driver()->supportVertexProgram(IProgram::glsl3vi))
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no vertex program inserts";
	const uint32 displays[] = { 0, IDriver::DiagnosticNoSeparablePrograms, IDriver::DiagnosticPerMaterialPrograms };
	for (const uint32 display : displays)
	{
		SCOPED_TRACE(toString("diagnostics 0x%x", display));
		CTestDriver own;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | display))
		{
			ADD_FAILURE() << (skip.empty() ? error : skip);
			continue;
		}
		if ((own.diagnostics() & display) != display)
		{
			std::cout << "  not checked, the driver has not the diagnostic 0x" << std::hex << display << std::dec << std::endl;
			continue;
		}
		checkInsertRefused(own);
	}
}

// ***************************************************************************
// One face texture in several places: the cube shows the same picture there as with a texture of its own in each place,
// for the pixel formats that OpenGL uploads from the pixels of the face and from ones made of them. In every place of a
// cube, in the places the cube fills with it because they are not set, in the places of two cubes, in a cube that is
// given to the driver a second time, and drawn by itself after it.

/// A face of four quarters of four colours: which way round it is shows
CSmartPtr<ITexture> makeQuarteredFace(CBitmap::TType type, const std::string &shareName)
{
	const CRGBA quarters[4] = { CRGBA(255, 0, 0), CRGBA(0, 255, 0), CRGBA(0, 0, 255), CRGBA(255, 255, 255) };
	const uint size = 8;
	std::vector<uint8> data;
	if (type == CBitmap::RGBA)
	{
		for (uint y = 0; y < size; ++y)
		{
			for (uint x = 0; x < size; ++x)
			{
				const CRGBA &c = quarters[(y / 4) * 2 + x / 4];
				const uint8 rgba[4] = { c.R, c.G, c.B, 255 };
				data.insert(data.end(), rgba, rgba + 4);
			}
		}
	}
	else
	{
		// a block for each quarter, both ends the colour, every index 0
		for (uint b = 0; b < 4; ++b)
		{
			const uint16 c565 = (uint16)(((quarters[b].R >> 3) << 11) | ((quarters[b].G >> 2) << 5) | (quarters[b].B >> 3));
			const uint8 block[8] = { (uint8)(c565 & 0xff), (uint8)(c565 >> 8), (uint8)(c565 & 0xff), (uint8)(c565 >> 8), 0, 0, 0, 0 };
			data.insert(data.end(), block, block + 8);
		}
	}
	uint8 *pixels = new uint8[data.size()];
	memcpy(pixels, &data[0], data.size());
	CTextureMem *texture = new CTextureMem(pixels, (uint32)data.size(), true, false, size, size, type);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	texture->setShareName(shareName);
	return texture;
}

CBitmap s_QuarteredCubes[2]; // the picture of a cube with a texture in each place, by the first driver that draws it

// ***************************************************************************
// A display set again on a driver object that has drawn: nothing it kept of the display before is taken for the new one's.
// A textured rectangle, a lit sphere and one with a cube texture, whose materials, textures and buffers outlive the
// display, are drawn as on the first display.

template <TTestDriver D>
void testDrawOnDisplayAgain(CDriverIT<D> &)
{
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	const size_t logStart = own.log().size();
	CVertexBuffer rectVb, sphereVb;
	CIndexBuffer rectIb, sphereIb;
	buildRect(rectVb, rectIb, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexUV0);
	buildSphere(sphereVb, sphereIb, 0.8f, 32, 16, TestVertexNormal | TestVertexUV0);
	CSmartPtr<ITexture> texture = makeQuarteredFace(CBitmap::RGBA, toString("nl_3d_driver_it_display_again_%s", testDriverName(D)));
	// (the materials outlive the display, as the textures and the buffers)
	CMaterial textured, lit, reflecting;
	textured.initUnlit();
	textured.setDoubleSided(true);
	textured.setTexture(0, texture);
	lit.initLighted();
	lit.setLighting(true, CRGBA::Black, CRGBA(90, 90, 90), CRGBA(200, 180, 120), CRGBA(120, 120, 120), 20.f);
	lit.setTexture(0, texture);
	reflecting.initUnlit();
	reflecting.setTexture(0, makeCube());
	reflecting.setTexCoordGen(0, true);
	reflecting.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
	const char *const names[3] = { "the texture", "the lit sphere", "the sphere with a cube" };
	CBitmap pictures[3][3];
	for (uint display = 0; display < 3; ++display)
	{
		SCOPED_TRACE(toString("display %u", display));
		if (display)
			ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput, error)) << error;
		IDriver *drv = own.driver();
		CLight light;
		light.setupDirectional(CRGBA(40, 40, 40), CRGBA::White, CRGBA::White, CVector(-0.4f, 1.f, -0.6f).normed());
		for (uint what = 0; what < 3; ++what)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			drv->setLight(0, light);
			drv->enableLight(0, what == 1);
			if (what)
				drawMesh(drv, sphereVb, sphereIb, what == 1 ? lit : reflecting);
			else
				drawMesh(drv, rectVb, rectIb, textured);
			endFrame(drv, pictures[display][what]);
			savePicture(pictures[display][what], toString("%s_display_again_%u_%u.tga", testDriverName(D), display, what));
			EXPECT_FALSE(isUniform(pictures[display][what]));
			EXPECT_EQ(countDiffering(pictures[display][what], pictures[0][what], 3), 0u) << names[what] << " is drawn otherwise than on the first display";
		}
	}
	const std::vector<std::string> problems = problemLines(own.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << "log: " << problems[i];
}

template <TTestDriver D>
void testCubeFaceInPlaces(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CVertexBuffer sphereVb, rectVb;
	CIndexBuffer sphereIb, rectIb;
	buildSphere(sphereVb, sphereIb, 0.8f, 32, 16, TestVertexNormal);
	buildRect(rectVb, rectIb, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexUV0);
	const auto drawCube = [&](CTextureCube *cube, const char *format, const char *name, CBitmap &picture) {
		cube->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
		CMaterial mat;
		mat.initUnlit();
		mat.setTexture(0, cube);
		mat.setTexCoordGen(0, true);
		mat.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, sphereVb, sphereIb, mat);
		endFrame(drv, picture);
		savePicture(picture, toString("%s_cube_places_%s_%s.tga", testDriverName(D), format, name));
	};
	const auto drawFace = [&](ITexture *face, CBitmap &picture) {
		CMaterial mat;
		mat.initUnlit();
		mat.setDoubleSided(true);
		mat.setTexture(0, face);
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, rectVb, rectIb, mat);
		endFrame(drv, picture);
	};
	const CBitmap::TType formats[2] = { CBitmap::RGBA, CBitmap::DXTC1 };
	const char *const formatNames[2] = { "rgba", "dxtc1" };
	for (uint f = 0; f < 2; ++f)
	{
		SCOPED_TRACE(formatNames[f]);
		const auto makeFace = [&](const char *name) {
			return makeQuarteredFace(formats[f], toString("nl_3d_driver_it_quartered_%s_%s_%s", testDriverName(D), formatNames[f], name));
		};
		CBitmap reference, picture;
		{
			CSmartPtr<CTextureCube> cube = new CTextureCube();
			for (uint p = 0; p < 6; ++p)
				cube->setTexture((CTextureCube::TFace)p, makeFace(toString("own_%u", p).c_str()));
			drawCube(cube, formatNames[f], "own", reference);
		}
		// which way round each place shows a face is the same on every driver
		if (s_QuarteredCubes[f].getWidth() == 0)
			s_QuarteredCubes[f] = reference;
		else
			EXPECT_LE(countDiffering(reference, s_QuarteredCubes[f], 24), 200u) << "a cube with a face in each place is drawn otherwise than by the driver before";
		CSmartPtr<ITexture> alone = makeFace("alone");
		CBitmap alonePicture;
		drawFace(alone, alonePicture);
		{
			CSmartPtr<ITexture> face = makeFace("every");
			CSmartPtr<CTextureCube> cube = new CTextureCube();
			for (uint p = 0; p < 6; ++p)
				cube->setTexture((CTextureCube::TFace)p, face);
			drawCube(cube, formatNames[f], "every", picture);
			EXPECT_EQ(countDiffering(picture, reference, 3), 0u) << "one texture in every place";
		}
		{
			CSmartPtr<CTextureCube> cube = new CTextureCube();
			cube->setTexture(CTextureCube::negative_x, makeFace("filled"));
			drawCube(cube, formatNames[f], "filled", picture);
			EXPECT_EQ(countDiffering(picture, reference, 3), 0u) << "one place set, the others filled with it";
		}
		{
			// (kept after the upload, as its user asks, so that the next cube takes it as this one left it)
			CSmartPtr<ITexture> face = makeFace("two_cubes");
			for (uint k = 0; k < 2; ++k)
			{
				CSmartPtr<CTextureCube> cube = new CTextureCube();
				cube->setReleasable(false);
				for (uint p = 0; p < 6; ++p)
					cube->setTexture((CTextureCube::TFace)p, p == 1 + k ? (ITexture *)face : (ITexture *)makeFace(toString("two_cubes_%u_%u", k, p).c_str()));
				drawCube(cube, formatNames[f], k ? "second_cube" : "first_cube", picture);
				EXPECT_EQ(countDiffering(picture, reference, 3), 0u) << "one texture in two cubes, the " << (k ? "second" : "first");
			}
			drawFace(face, picture);
			EXPECT_EQ(countDiffering(picture, alonePicture, 3), 0u) << "the texture drawn by itself after the cubes";
		}
		{
			CSmartPtr<CTextureCube> cube = new CTextureCube();
			cube->setReleasable(false);
			for (uint p = 0; p < 6; ++p)
				cube->setTexture((CTextureCube::TFace)p, makeFace(toString("again_%u", p).c_str()));
			drawCube(cube, formatNames[f], "at_first", picture);
			// (without its driver side, the driver takes the pixels its faces kept anew)
			cube->releaseDriverSetup();
			cube->touch();
			drawCube(cube, formatNames[f], "again", picture);
			EXPECT_EQ(countDiffering(picture, reference, 3), 0u) << "a cube given to the driver a second time";
		}
	}
}

// ***************************************************************************
// Textures of one or two channels are drawn as the same picture in RGBA, plain ones and cubes, whose faces the OpenGL
// drivers turn round for their place in the cube. The luminance and the alpha are drawn, with a material that blends: a
// texture without alpha is opaque.

/// Four quarters of four values, as they are or as RGBA
CSmartPtr<ITexture> makeGrayTexture(CBitmap::TType type, bool rgba, const std::string &shareName)
{
	const uint size = 8;
	std::vector<uint8> data;
	for (uint y = 0; y < size; ++y)
	{
		for (uint x = 0; x < size; ++x)
		{
			const uint quarter = (y / 4) * 2 + x / 4;
			const uint8 luminance = type == CBitmap::Alpha ? 255 : (uint8)(255 - 70 * quarter);
			const uint8 alpha = type == CBitmap::Luminance ? 255 : (uint8)(75 + 60 * quarter);
			if (rgba)
				data.insert(data.end(), 3, luminance);
			else if (type != CBitmap::Alpha)
				data.push_back(luminance);
			if (rgba || type != CBitmap::Luminance)
				data.push_back(alpha);
		}
	}
	uint8 *pixels = new uint8[data.size()];
	memcpy(pixels, &data[0], data.size());
	CTextureMem *texture = new CTextureMem(pixels, (uint32)data.size(), true, false, size, size, rgba ? CBitmap::RGBA : type);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	texture->setShareName(shareName);
	return texture;
}

template <TTestDriver D>
void testGrayTextures(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CVertexBuffer sphereVb, rectVb;
	CIndexBuffer sphereIb, rectIb;
	buildSphere(sphereVb, sphereIb, 0.8f, 32, 16, TestVertexNormal);
	buildRect(rectVb, rectIb, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, TestVertexUV0);
	const CBitmap::TType types[3] = { CBitmap::Luminance, CBitmap::Alpha, CBitmap::AlphaLuminance };
	const char *const names[3] = { "luminance", "alpha", "alpha_luminance" };
	for (uint t = 0; t < 3; ++t)
	{
		for (uint cube = 0; cube < 2; ++cube)
		{
			SCOPED_TRACE(toString("%s, %s", names[t], cube ? "cube" : "plain"));
			CBitmap pictures[2];
			for (uint k = 0; k < 2; ++k)
			{
				const auto makeFace = [&](uint p) {
					return makeGrayTexture(types[t], k == 1, toString("nl_3d_driver_it_gray_%s_%s_%u_%u_%u", testDriverName(D), names[t], cube, k, p));
				};
				CSmartPtr<ITexture> texture;
				if (cube)
				{
					CTextureCube *textureCube = new CTextureCube();
					texture = textureCube;
					for (uint p = 0; p < 6; ++p)
						textureCube->setTexture((CTextureCube::TFace)p, makeFace(p));
					textureCube->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
				}
				else
				{
					texture = makeFace(0);
				}
				CMaterial mat;
				mat.initUnlit();
				mat.setDoubleSided(true);
				mat.setBlend(true);
				mat.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);
				mat.setTexture(0, texture);
				if (cube)
				{
					mat.setTexCoordGen(0, true);
					mat.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
				}
				if (types[t] == CBitmap::Alpha)
				{
					// (as the fonts are drawn: the colour of a texture that has none is another matter)
					mat.texEnvOpRGB(0, CMaterial::Replace);
					mat.texEnvArg0RGB(0, CMaterial::Diffuse, CMaterial::SrcColor);
				}
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				if (cube)
					drawMesh(drv, sphereVb, sphereIb, mat);
				else
					drawMesh(drv, rectVb, rectIb, mat);
				endFrame(drv, pictures[k]);
				savePicture(pictures[k], toString("%s_gray_%s_%s_%s.tga", testDriverName(D), names[t], cube ? "cube" : "plain", k ? "rgba" : "own"));
			}
			EXPECT_FALSE(nearColor(pixelAt(pictures[1], s_Size / 2, s_Size / 2), pixelAt(pictures[1], 1, 1), 24)) << "nothing is drawn";
			EXPECT_LE(countDiffering(pictures[0], pictures[1], 3), 0u) << "drawn otherwise than the same picture in RGBA";
		}
	}
}

// ***************************************************************************
// Faces with other counts of mipmaps: a cube has one count of levels, and CTextureCube::doGenerate gives a face the ones
// it does not have, from its picture, with a warning that names the face and the first one. Without mipmaps drawn the
// counts do not matter. The filters of the faces are not those the cube is drawn with. Every driver draws the picture of
// each face, small enough for the last levels to be drawn.

/// A texture of one colour of 16 x 16 pixels, RGBA or DXTC1, with a count of mipmaps, its picture among them
class CTestMipMapTexture : public ITexture
{
public:
	CTestMipMapTexture(CBitmap::TType type, uint levels, CRGBA color, const std::string &shareName)
	    : m_Type(type)
	    , m_Levels(levels)
	    , m_Color(color)
	    , m_ShareName(shareName)
	{
	}
	bool supportSharing() const NL_OVERRIDE { return true; }
	std::string getShareName() const NL_OVERRIDE { return m_ShareName; }
	bool allowDegradation() const NL_OVERRIDE { return true; }
	std::string getClassName() NL_OVERRIDE { return "CTestMipMapTexture"; }
	void serial(NLMISC::IStream &f) NL_OVERRIDE { ITexture::serial(f); }

protected:
	void doGenerate(bool /* async */) NL_OVERRIDE
	{
		resize(16, 16, m_Type);
		for (uint level = 0; level < m_Levels; ++level)
		{
			resizeMipMap(level, 16 >> level, 16 >> level);
			CObjectVector<uint8> &pixels = getPixels(level);
			const uint16 c565 = (uint16)(((m_Color.R >> 3) << 11) | ((m_Color.G >> 2) << 5) | (m_Color.B >> 3));
			const uint8 block[8] = { (uint8)(c565 & 0xff), (uint8)(c565 >> 8), (uint8)(c565 & 0xff), (uint8)(c565 >> 8), 0, 0, 0, 0 };
			const uint8 rgba[4] = { m_Color.R, m_Color.G, m_Color.B, 255 };
			for (uint i = 0; i < pixels.size(); ++i)
				pixels[i] = m_Type == CBitmap::DXTC1 ? block[i % 8] : rgba[i % 4];
		}
		setMipMapCount(m_Levels);
	}

private:
	CBitmap::TType m_Type;
	uint m_Levels;
	CRGBA m_Color;
	std::string m_ShareName;
};

struct CMipMapCase
{
	const char *Name;
	CBitmap::TType Type;
	uint Levels[6];
	uint Warnings; // the lines that name a face, with mipmaps drawn
};

const CMipMapCase s_MipMapCases[] = {
	{ "rgba_all", CBitmap::RGBA, { 5, 5, 5, 5, 5, 5 }, 0 },
	{ "rgba_none", CBitmap::RGBA, { 1, 1, 1, 1, 1, 1 }, 0 },
	{ "rgba_first_none", CBitmap::RGBA, { 1, 5, 5, 5, 5, 5 }, 0 }, // (the driver makes them, as for every face without)
	{ "rgba_one_fewer", CBitmap::RGBA, { 5, 5, 3, 5, 5, 5 }, 1 },
	{ "rgba_some", CBitmap::RGBA, { 3, 3, 3, 3, 3, 3 }, 0 },
	{ "dxtc1_all", CBitmap::DXTC1, { 5, 5, 5, 5, 5, 5 }, 0 },
	{ "dxtc1_none", CBitmap::DXTC1, { 1, 1, 1, 1, 1, 1 }, 0 },
	{ "dxtc1_first_none", CBitmap::DXTC1, { 1, 5, 5, 5, 5, 5 }, 5 },
	{ "dxtc1_last_none", CBitmap::DXTC1, { 5, 5, 5, 5, 5, 1 }, 1 },
	{ "dxtc1_one_fewer", CBitmap::DXTC1, { 5, 5, 3, 5, 5, 5 }, 1 },
	{ "dxtc1_some", CBitmap::DXTC1, { 3, 3, 3, 3, 3, 3 }, 0 },
};

// A texture with some of the mipmaps its size takes, as a file can have: it is drawn with those it has by every driver, also
// under a forced resize of the textures, which starts a compressed one at a later level

template <TTestDriver D>
void testTextureMipMaps(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const CRGBA color(255, 0, 255);
	// a rectangle of 4 x 4 pixels, on which the texture of 16 x 16 is drawn at its third level or at a later one
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -2.f / 64.f, -2.f / 64.f, 2.f / 64.f, 2.f / 64.f, 0.f, 1, TestVertexUV0);
	const CBitmap::TType types[2] = { CBitmap::RGBA, CBitmap::DXTC1 };
	for (uint t = 0; t < 2; ++t)
	{
		for (uint levels = 1; levels <= 5; ++levels)
		{
			for (uint resize = 1; resize <= 8; resize *= 2)
			{
				SCOPED_TRACE(toString("%s, %u levels, resize %u", t ? "DXTC1" : "RGBA", levels, resize));
				CSmartPtr<ITexture> texture = new CTestMipMapTexture(types[t], levels, color, toString("nl_3d_driver_it_texture_mipmaps_%u_%u_%u", t, levels, resize));
				texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapNearest);
				CMaterial mat;
				mat.initUnlit();
				mat.setDoubleSided(true);
				mat.setTexture(0, texture);
				drv->forceTextureResize(resize);
				CBitmap picture;
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				drawMesh(drv, vb, ib, mat);
				endFrame(drv, picture);
				drv->forceTextureResize(1);
				const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
				EXPECT_TRUE(nearColor(middle, color, 8)) << "drawn " << middle.toString();
			}
		}
	}
}

template <TTestDriver D>
void testCubeMipMaps(CDriverIT<D> &)
{
#ifdef NL_OS_WINDOWS
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "cubeMipMaps");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	IDriver *drv = d.driver();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildSphere(vb, ib, 0.2f, 32, 16, TestVertexNormal);
	CBitmap reference;
	for (uint mipMaps = 0; mipMaps < 2; ++mipMaps)
	{
		// the filters of the faces: without mipmaps, with, and one then the other
		for (uint faceFilters = 0; faceFilters < 3; ++faceFilters)
		{
			for (const CMipMapCase &c : s_MipMapCases)
			{
				SCOPED_TRACE(toString("%s, mipmaps %s, filters of the faces %u", c.Name, mipMaps ? "on" : "off", faceFilters));
				CSmartPtr<CTextureCube> cube = new CTextureCube();
				for (uint p = 0; p < 6; ++p)
				{
					CSmartPtr<ITexture> face = new CTestMipMapTexture(c.Type, c.Levels[p], s_CubeFaceColors[p],
					    toString("nl_3d_driver_it_mipmaps_%s_%u_%u_face_%u", c.Name, mipMaps, faceFilters, p));
					const bool filtered = faceFilters == 1 || (faceFilters == 2 && p % 2);
					face->setFilterMode(ITexture::Nearest, filtered ? ITexture::NearestMipMapNearest : ITexture::NearestMipMapOff);
					cube->setTexture((CTextureCube::TFace)p, face);
				}
				cube->setFilterMode(ITexture::Nearest, mipMaps ? ITexture::NearestMipMapNearest : ITexture::NearestMipMapOff);
				CMaterial mat;
				mat.initUnlit();
				mat.setTexture(0, cube);
				mat.setTexCoordGen(0, true);
				mat.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
				const size_t logStart = d.log().size();
				CBitmap picture;
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				drawMesh(drv, vb, ib, mat);
				endFrame(drv, picture);
				if (reference.getWidth() == 0)
					reference = picture;
				EXPECT_EQ(countDiffering(picture, reference, 8), 0u) << "drawn otherwise than with every mipmap in each face";
				uint warned = 0;
				const std::vector<CLogCapture::CLine> lines = d.log().lines(logStart);
				for (size_t i = 0; i < lines.size(); ++i)
					warned += lines[i].Text.find("Bad TextureCube: different mipmap count: nl_3d_driver_it_mipmaps_") != std::string::npos ? 1 : 0;
				EXPECT_EQ(warned, mipMaps ? c.Warnings : 0u) << formatLog(lines);
			}
		}
	}
	// the faces are there at that size
	uint drawn = 0;
	for (uint f = 0; f < 6; ++f)
	{
		uint pixels = 0;
		for (uint y = 0; y < s_Size; ++y)
		{
			for (uint x = 0; x < s_Size; ++x)
				pixels += nearColor(pixelAt(reference, x, y), s_CubeFaceColors[f], 8) ? 1 : 0;
		}
		drawn += pixels ? 1 : 0;
	}
	EXPECT_GE(drawn, 5u) << "faces seen on the sphere";
}

// ***************************************************************************
// Two driver objects of an OpenGL driver, each with objects of every kind the driver makes in its context. What goes
// while the other driver is current goes in the context of its own driver: every object of it, and none of the other's,
// which have the same names; and the other driver is current as before.

#ifdef NL_OS_WINDOWS
/// The kinds of objects of a context whose names can be asked for
struct CGlKind
{
	const char *Name;
	const char *Query; // the function that says whether a name is an object of the kind
	const char *AlsoQuery; // the name of the function before it was in the core
	TGlIsName Is;
};

/// The objects of the current context by kind
std::vector<uint> countGlObjects(const std::vector<CGlKind> &kinds)
{
	std::vector<uint> counts;
	for (const CGlKind &kind : kinds)
		counts.push_back(countGlNames(kind.Is));
	return counts;
}

/// The objects of the engine a driver makes objects of its context for, made and given to it: what each gives lets go of
/// what it made
typedef std::function<void()> TRelease;

TRelease makeTextureObjects(IDriver *drv)
{
	CSmartPtr<ITexture> texture = makeSolid(CRGBA(40, 200, 90));
	EXPECT_TRUE(drv->setupTexture(*texture));
	return [texture]() mutable { texture = nullptr; };
}

TRelease makeRenderTargetObjects(IDriver *drv)
{
	CSmartPtr<CTextureOffscreen> target = new CTextureOffscreen();
	target->setRenderTarget(true);
	target->setReleasable(false);
	target->resize(48, 48);
	target->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	EXPECT_TRUE(drv->setupTexture(*target));
	EXPECT_TRUE(drv->setRenderTarget(target, 0, 0, 48, 48));
	drv->clear2D(CRGBA(200, 30, 160));
	drv->clearZBuffer();
	drv->setRenderTarget(nullptr);
	return [target]() mutable { target = nullptr; };
}

/// Vertices of two usages: each driver keeps those of one at least in a buffer of the context
TRelease makeMeshObjects(IDriver *drv)
{
	struct CMeshObjects
	{
		CVertexBuffer Vertices, RewrittenVertices;
		CIndexBuffer Indices, RewrittenIndices;
		CMaterial Material;
		CSmartPtr<CUniformBuffer> Uniforms;
	};
	std::shared_ptr<CMeshObjects> mesh = std::make_shared<CMeshObjects>();
	buildRect(mesh->Vertices, mesh->Indices, -1.f, -1.f, 1.f, 1.f, 0.f, 4, 0);
	buildRect(mesh->RewrittenVertices, mesh->RewrittenIndices, -1.f, -1.f, 1.f, 1.f, 0.f, 4, 0, CRGBA::White, CRGBA::White, CVertexBuffer::FullRewrite);
	mesh->Material.initUnlit();
	mesh->Material.setDoubleSided(true);
	mesh->Uniforms = new CUniformBuffer();
	mesh->Uniforms->Format.Name = "NlTestObjects";
	mesh->Uniforms->Format.push("c", CUniformBufferFormat::FloatVec4, 4);
	memset(mesh->Uniforms->lock(), 0, 4 * 16);
	mesh->Uniforms->unlock();
	drv->bindUniformBuffer(UBBindingVertexProgram, mesh->Uniforms);
	setupFrontView(drv, s_Size, s_Size);
	drawMesh(drv, mesh->Vertices, mesh->Indices, mesh->Material);
	drawMesh(drv, mesh->RewrittenVertices, mesh->RewrittenIndices, mesh->Material);
	drv->bindUniformBuffer(UBBindingVertexProgram, nullptr);
	return [mesh]() mutable { mesh.reset(); };
}

TRelease makeQueryObjects(IDriver *drv)
{
	IOcclusionQuery *query = drv->supportOcclusionQuery() ? drv->createOcclusionQuery() : nullptr;
	EXPECT_TRUE(query != nullptr);
	if (!query)
		return []() { };
	// (a name is an object once a query was made with it)
	query->begin();
	query->end();
	return [drv, query]() { drv->deleteOcclusionQuery(query); };
}

template <TTestDriver D>
TRelease makeProgramObjects(IDriver *drv)
{
	CSmartPtr<CVertexProgram> vp;
	CSmartPtr<CPixelProgram> pp;
	makeOwnPrograms(D, vp, pp);
	EXPECT_TRUE(drv->compileVertexProgram(vp));
	EXPECT_TRUE(drv->compilePixelProgram(pp));
	return [vp, pp]() mutable {
		vp = nullptr;
		pp = nullptr;
	};
}
#endif

template <TTestDriver D>
void testObjectsReleasedInTheirContext(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the names of the GL objects are asked through the functions of opengl32 (Windows only)";
#else
	if (D == TestDriverDirect3d || D == TestDriverOpenGlEs3)
		GTEST_SKIP() << "the objects counted are those of the contexts of opengl32";
	CTestDriver own[2];
	for (CTestDriver &d : own)
	{
		std::string skip, error;
		if (!d.open(D, s_Size, s_Size, skip, error))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
	}
	HMODULE gl = GetModuleHandleA("opengl32.dll");
	ASSERT_TRUE(gl != nullptr);
	typedef PROC(WINAPI * TWglGetProcAddress)(LPCSTR name);
	typedef HGLRC(WINAPI * TWglGetCurrentContext)();
	TWglGetProcAddress getProc = (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress");
	TWglGetCurrentContext getCurrent = (TWglGetCurrentContext)GetProcAddress(gl, "wglGetCurrentContext");
	ASSERT_TRUE(getProc && getCurrent);
	std::vector<CGlKind> kinds = {
		{ "textures", "glIsTexture", nullptr, nullptr },
		{ "buffers", "glIsBuffer", "glIsBufferARB", nullptr },
		{ "frame buffers", "glIsFramebuffer", "glIsFramebufferEXT", nullptr },
		{ "render buffers", "glIsRenderbuffer", "glIsRenderbufferEXT", nullptr },
		{ "queries", "glIsQuery", "glIsQueryARB", nullptr },
		{ "programs", "glIsProgram", nullptr, nullptr },
		{ "shaders", "glIsShader", nullptr, nullptr },
	};
	if (D == TestDriverOpenGl)
		kinds.push_back({ "assembly programs", "glIsProgramARB", nullptr, nullptr });
	for (CGlKind &kind : kinds)
	{
		kind.Is = (TGlIsName)getProc(kind.Query);
		if (!kind.Is && kind.AlsoQuery)
			kind.Is = (TGlIsName)getProc(kind.AlsoQuery);
		if (!kind.Is)
			kind.Is = (TGlIsName)GetProcAddress(gl, kind.Query);
		ASSERT_TRUE(kind.Is != nullptr) << "the context has no " << kind.Query;
	}

	struct CObjectCase
	{
		const char *Name;
		TRelease (*Make)(IDriver *);
	};
	std::vector<CObjectCase> cases = {
		{ "texture", makeTextureObjects },
		{ "render target", makeRenderTargetObjects },
		{ "mesh with its material and a uniform buffer", makeMeshObjects },
		{ "occlusion query", makeQueryObjects },
		{ "programs", makeProgramObjects<D> },
	};
	const size_t logStart[2] = { own[0].log().size(), own[1].log().size() };
	for (const CObjectCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		std::vector<uint> before[2], made[2];
		TRelease release[2];
		for (uint i = 0; i < 2; ++i)
		{
			IDriver *drv = own[i].driver();
			drv->activate();
			// (once before, for what the driver makes at the first of a kind and keeps)
			c.Make(drv)();
			before[i] = countGlObjects(kinds);
			release[i] = c.Make(drv);
			made[i] = countGlObjects(kinds);
			EXPECT_NE(before[i], made[i]) << "the driver made no object of its context for it";
		}
		// each goes with the other driver current: first that of the first driver, then that of the second
		for (uint i = 0; i < 2; ++i)
		{
			const uint other = 1 - i;
			own[other].driver()->activate();
			const HGLRC current = getCurrent();
			release[i]();
			EXPECT_TRUE(getCurrent() == current) << "another context is current after the object went";
			own[other].driver()->activate();
			const std::vector<uint> ofOther = countGlObjects(kinds);
			own[i].driver()->activate();
			const std::vector<uint> ofOwn = countGlObjects(kinds);
			const std::vector<uint> &otherHad = i == 0 ? made[other] : before[other];
			for (size_t k = 0; k < kinds.size(); ++k)
			{
				EXPECT_EQ(ofOther[k], otherHad[k]) << kinds[k].Name << " of the other driver went with it";
				EXPECT_EQ(ofOwn[k], before[i][k]) << kinds[k].Name << " of it stay in the context of its driver";
			}
		}
		std::cout << "  " << c.Name << ":";
		for (size_t k = 0; k < kinds.size(); ++k)
		{
			if (made[0][k] != before[0][k])
				std::cout << " " << made[0][k] - before[0][k] << " " << kinds[k].Name;
		}
		std::cout << std::endl;
	}
	// where no context was current, none is after an object went
	own[0].driver()->activate();
	const std::vector<uint> before = countGlObjects(kinds);
	const TRelease release = cases[0].Make(own[0].driver());
	typedef BOOL(WINAPI * TWglMakeCurrent)(HDC dc, HGLRC context);
	TWglMakeCurrent makeCurrent = (TWglMakeCurrent)GetProcAddress(gl, "wglMakeCurrent");
	ASSERT_TRUE(makeCurrent && makeCurrent(nullptr, nullptr));
	release();
	EXPECT_TRUE(getCurrent() == nullptr) << "a context is current after a texture went where none was";
	own[0].driver()->activate();
	EXPECT_EQ(countGlObjects(kinds), before) << "a texture that went where no context was current stays";
	for (uint i = 0; i < 2; ++i)
	{
		const std::vector<std::string> problems = problemLines(own[i].log().lines(logStart[i]));
		for (size_t l = 0; l < problems.size(); ++l)
			ADD_FAILURE() << "log: " << problems[l];
	}
#endif
}

// ***************************************************************************
// The objects of the context that the OpenGL 3 driver makes for a program go with its driver info: when the program
// goes, the program object of a separable source, the program and shader objects of a source of a linked profile, and
// the program linked from a pair drawn together; and when the display is released, in its context, with the program
// alive, which the display set again builds anew. On a driver object of the test's own.

template <TTestDriver D>
void testProgramObjectsReleased(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the names of the GL objects are asked through the functions of opengl32 (Windows only)";
#else
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the program objects counted are those of the OpenGL 3 driver";
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	drv->activate();
	typedef PROC(WINAPI * TWglGetProcAddress)(LPCSTR name);
	HMODULE gl = GetModuleHandleA("opengl32.dll");
	TWglGetProcAddress getProc = gl ? (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress") : nullptr;
	TGlIsName isProgram = getProc ? (TGlIsName)getProc("glIsProgram") : nullptr;
	TGlIsName isShader = getProc ? (TGlIsName)getProc("glIsShader") : nullptr;
	ASSERT_TRUE(isProgram && isShader) << "the context has no glIsProgram or no glIsShader";
	const size_t logStart = own.log().size();

	struct CCase
	{
		const char *Name;
		IProgram::TProfile Profile;
		const char *Source;
		uint Shaders; // the shader objects the program keeps
	};
	const CCase cases[] = {
		{ "separable source", IProgram::glsl330f, "#version 330\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.2, 0.6, 0.9, 1.0);\n}\n", 0 },
		{ "source of a linked profile", IProgram::glsl300esf,
		    "#version 300 es\nprecision highp float;\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.2, 0.6, 0.9, 1.0);\n}\n", 1 },
	};
	uint built = 0;
	for (const CCase &c : cases)
	{
		SCOPED_TRACE(c.Name);
		if (!drv->supportPixelProgram(c.Profile))
		{
			std::cout << "  " << c.Name << ": not checked, the display does not take its profile" << std::endl;
			continue;
		}
		const uint programs = countGlNames(isProgram);
		const uint shaders = countGlNames(isShader);
		CSmartPtr<CPixelProgram> program = new CPixelProgram();
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = c.Profile;
		source->DisplayName = toString("test/program objects/%s", c.Name);
		source->Features.NoUniforms = true;
		source->setSource(c.Source);
		program->addSource(source);
		ASSERT_TRUE(drv->compilePixelProgram(program)) << "the program is not built";
		EXPECT_EQ(countGlNames(isProgram), programs + 1) << "the program object of the program";
		EXPECT_EQ(countGlNames(isShader), shaders + c.Shaders) << "the shader objects of the program";
		program = nullptr;
		EXPECT_EQ(countGlNames(isProgram), programs) << "the program object of a program that went stays";
		EXPECT_EQ(countGlNames(isShader), shaders) << "the shader objects of a program that went stay";
		++built;
	}

	// a pair of a linked profile drawn together, and the program linked from it
	CSmartPtr<CVertexProgram> vp;
	CSmartPtr<CPixelProgram> pp;
	makeOwnPrograms(D, vp, pp);
	if (drv->supportVertexProgram(vp->getSource(0)->Profile) && drv->supportPixelProgram(pp->getSource(0)->Profile))
	{
		SCOPED_TRACE("pair drawn together");
		const uint programs = countGlNames(isProgram);
		const uint shaders = countGlNames(isShader);
		checkOwnPrograms(own, vp, pp, "the pair");
		IDriver::CProgramStats stats;
		const bool linked = drv->getProgramStats(stats) && stats.LinkedPrograms;
		std::cout << "  the pair drawn: " << countGlNames(isProgram) - programs << " program objects, " << countGlNames(isShader) - shaders
		          << " shader objects" << std::endl;
		if (linked)
			EXPECT_EQ(countGlNames(isProgram), programs + 3) << "the program objects of the stages and of the program linked from them";
		pp = nullptr;
		vp = nullptr;
		EXPECT_EQ(countGlNames(isProgram), programs) << "the program objects of a pair that went stay";
		EXPECT_EQ(countGlNames(isShader), shaders) << "the shader objects of a pair that went stay";
		++built;
	}
	if (!built)
		GTEST_SKIP() << "the display takes none of the profiles of the programs";

	// the display released with a program alive: its objects go with the context of the display, in it, and the
	// display set again builds the program anew
	CSmartPtr<CPixelProgram> kept = new CPixelProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		const bool separable = drv->supportPixelProgram(IProgram::glsl330f);
		source->Profile = separable ? IProgram::glsl330f : IProgram::glsl300esf;
		source->DisplayName = "test/program objects/kept across the display";
		source->Features.NoUniforms = true;
		source->setSource(separable ? cases[0].Source : cases[1].Source);
		kept->addSource(source);
	}
	ASSERT_TRUE(drv->compilePixelProgram(kept)) << "the kept program is not built";
	ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput, error)) << error;
	drv = own.driver();
	EXPECT_TRUE((IProgramDrvInfos *)kept->m_DrvInfo == nullptr) << "the kept program has a driver info of the display that went";
	const uint programs = countGlNames(isProgram);
	const uint shaders = countGlNames(isShader);
	ASSERT_TRUE(drv->compilePixelProgram(kept)) << "the display set again does not build the kept program";
	EXPECT_EQ(countGlNames(isProgram), programs + 1) << "the program object of the kept program, built again";
	kept = nullptr;
	EXPECT_EQ(countGlNames(isProgram), programs) << "the program object of the kept program stays after it went";
	EXPECT_EQ(countGlNames(isShader), shaders) << "the shader objects of the kept program stay after it went";
	// nothing the driver or the context says is wrong, the release of the display among it
	const std::vector<std::string> problems = problemLines(own.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << "log: " << problems[i];
#endif
}

// ***************************************************************************
// Drawing after a specular material and then a material of one lightmap. The Direct3D driver drew wrong after this
// sequence (unlit colours far too dark and with another alpha, nothing at all into a render target), until other
// materials had been drawn: the lightmap effect, validated over the state the specular material left, had no technique
// and no state manager, and set the device behind the state cache (cube_reflect_stage0 before lightmap_1 did the same).
// The material cases run this sequence too, before the tests after them.

template <TTestDriver D>
void testStateAfterLightmap(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const char *sequence[] = { "specular_shader", "lightmap_1" };
	for (uint s = 0; s < 2; ++s)
		for (uint c = 0; c < sizeof(s_MaterialCases) / sizeof(s_MaterialCases[0]); ++c)
			if (strcmp(s_MaterialCases[c].Name, sequence[s]) == 0)
			{
				CBitmap before;
				renderMaterialCase(drv, s_MaterialCases[c], before);
			}
	// an unlit rectangle of one colour
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.5f, -0.5f, 0.5f, 0.5f, 0.f, 1, 0);
	CMaterial colour;
	colour.initUnlit();
	colour.setDoubleSided(true);
	colour.setColor(CRGBA(220, 20, 20));
	beginFrame(drv);
	setupFrontView(drv, s_Size, s_Size);
	drawMesh(drv, vb, ib, colour);
	CBitmap picture;
	endFrame(drv, picture);
	savePicture(picture, toString("%s_after_lightmap.tga", testDriverName(D)));
	const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
	std::cout << "  an unlit rectangle after a specular and a lightmap material: " << middle.toString() << std::endl;
	EXPECT_TRUE(nearColor(middle, CRGBA(220, 20, 20), 3)) << middle.toString();
	// and into a render target
	checkRenderTarget(drv, D, "render_target_after_lightmap");
}

// The lights that setLights gives to be lit per pixel are lights of the light table mode: the user lights that are set
// up after it, with the mode left, are lit as they were before it
template <TTestDriver D>
void testStateAfterLightTable(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const CMaterialCase *lit = nullptr, *table = nullptr;
	for (uint c = 0; c < s_NumMaterialCases; ++c)
	{
		if (strcmp(s_MaterialCases[c].Name, "lit_all_specular") == 0)
			lit = &s_MaterialCases[c];
		if (strcmp(s_MaterialCases[c].Name, "table_lights_pixel") == 0)
			table = &s_MaterialCases[c];
	}
	ASSERT_TRUE(lit && table);
	CBitmap before, between, after;
	renderMaterialCase(drv, *lit, before);
	renderMaterialCase(drv, *table, between);
	renderMaterialCase(drv, *lit, after);
	savePicture(after, toString("%s_lit_after_light_table.tga", testDriverName(D)));
	const int difference = differenceOverShare(before, after, 0.0);
	std::cout << "  " << lit->Name << " after " << table->Name << " differs from it before by " << difference << std::endl;
	EXPECT_EQ(difference, 0) << lit->Name << " is lit otherwise after the lights of a light table were lit per pixel";
}

// ***************************************************************************
// Compressed textures (DXTC): a block of one colour each

/// A 4x4 texture of one block of the given compressed format, of the colour c (RGB 565) and alpha a
CSmartPtr<ITexture> makeCompressed(CBitmap::TType type, uint16 c565, uint8 alpha)
{
	std::vector<uint8> block;
	if (type == CBitmap::DXTC3)
	{
		// explicit alpha, 4 bits per pixel
		const uint8 a4 = (uint8)((alpha >> 4) | (alpha & 0xf0));
		for (uint i = 0; i < 8; ++i)
			block.push_back(a4);
	}
	else if (type == CBitmap::DXTC5)
	{
		// interpolated alpha: both ends the alpha, every index 0
		block.push_back(alpha);
		block.push_back(alpha);
		for (uint i = 0; i < 6; ++i)
			block.push_back(0);
	}
	// colour block: both ends the colour, every index 0
	block.push_back((uint8)(c565 & 0xff));
	block.push_back((uint8)(c565 >> 8));
	block.push_back((uint8)(c565 & 0xff));
	block.push_back((uint8)(c565 >> 8));
	for (uint i = 0; i < 4; ++i)
		block.push_back(0);
	uint8 *data = new uint8[block.size()];
	memcpy(data, &block[0], block.size());
	CTextureMem *texture = new CTextureMem(data, (uint32)block.size(), true, false, 4, 4, type);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	return texture;
}

template <TTestDriver D>
void testCompressedTextures(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	struct CCase
	{
		const char *Name;
		CBitmap::TType Type;
	};
	const CCase cases[3] = { { "DXTC1", CBitmap::DXTC1 }, { "DXTC3", CBitmap::DXTC3 }, { "DXTC5", CBitmap::DXTC5 } };
	// RGB 565 of (255, 130, 0): 0xfc00 | (32 << 5) = 0xfc00 | 0x0400
	const uint16 orange565 = (31 << 11) | (32 << 5) | 0;
	const CRGBA orange(255, 130, 0);
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexUV0);
	for (uint c = 0; c < 3; ++c)
	{
		CMaterial mat;
		mat.initUnlit();
		mat.setDoubleSided(true);
		CSmartPtr<ITexture> texture = makeCompressed(cases[c].Type, orange565, 255);
		mat.setTexture(0, texture);
		CBitmap picture;
		for (uint frame = 0; frame < 2; ++frame)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			drawMesh(drv, vb, ib, mat);
			endFrame(drv, picture);
		}
		const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
		EXPECT_TRUE(nearColor(middle, orange, 8)) << cases[c].Name << ": " << middle.toString();
	}
}

// ***************************************************************************
// A cube texture whose faces are not all there, or not alike: the cube of a texmap with a missing map. Each is drawn on a
// sphere that reflects it, with the faces of makeCube. In a process of its own: a fault ends it, and fails the test.

/// A face of the cube cases: size x size pixels of the colour, in RGBA or in luminance (of its red)
CSmartPtr<ITexture> makeCubeFace(CRGBA c, uint size, bool luminance, const std::string &shareName)
{
	const uint pixelSize = luminance ? 1 : 4;
	uint8 *pixels = new uint8[size * size * pixelSize];
	for (uint i = 0; i < size * size; ++i)
	{
		const uint8 rgba[4] = { c.R, c.G, c.B, c.A };
		memcpy(pixels + i * pixelSize, rgba, pixelSize);
	}
	CTextureMem *texture = new CTextureMem(pixels, size * size * pixelSize, true, false, size, size, luminance ? CBitmap::Luminance : CBitmap::RGBA);
	texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	texture->setShareName(shareName);
	return texture;
}

struct CCubeCase
{
	const char *Name;
	int Unset; // the face that is not set, 6 for none, -1 for every face set
	bool OtherSize; // the second face of 8 x 8 pixels, the others of 4 x 4
	bool OtherFormat; // the third face in luminance (of the red of its colour: 0)
	bool UploadFormat; // every face uploaded as RGBA8888 (else as its pixels are)
	int Changed; // the face drawn otherwise than in the cube of every face, -1 none, 6 every face
	int DrawnAs; // the face drawn in its place, -1 black
	const char *Warning; // the warning the cube gives of its faces, if any
	bool ForcedDXTC; // drawn with the DXTC compression forced (IDriver::forceDXTCCompression)
	uint Resize; // the divisor of the texture size forced while it is drawn (IDriver::forceTextureResize), 1 for none
	uint8 Degradation; // the faces that allow a degradation, a bit per face (bit 0 the first face)
};

// What CTextureCube::doGenerate makes of a cube for every driver: a face that is not set is the first face that is; a
// face of another size is resampled (RGBA); a face of another pixel format is the first face where the upload format
// follows the pixels, and is drawn from its own pixels where the faces share an upload format; a cube without faces is
// drawn as a stage without a texture, with a warning. Faces of which some allow a degradation and others not, with the
// DXTC compression forced, are drawn as every face (their solid colours are the same in DXTC). Under a forced resize of
// the textures, the faces of a cube keep their size in every driver, those that allow a degradation as the others, and a
// face that fills several places of the cube as a face of its own
const CCubeCase s_CubeCases[] = {
	{ "every_face", -1, false, false, false, -1, -1, nullptr, false, 1, 0 },
	{ "one_face_unset", 5, false, false, false, 5, 0, nullptr, false, 1, 0 },
	{ "face_of_other_size", -1, true, false, false, -1, -1, nullptr, false, 1, 0 },
	{ "face_of_other_format", -1, false, true, false, 2, 0, "Bad TextureCube: different Pixel format", false, 1, 0 },
	{ "face_of_other_format_one_upload_format", -1, false, true, true, 2, -1, nullptr, false, 1, 0 },
	{ "no_face", 6, false, false, false, 6, -1, "a cube texture without faces is drawn as a stage without a texture", false, 1, 0 },
	{ "faces_of_other_degradation_forced_dxtc", -1, false, false, false, -1, -1, nullptr, true, 1, 0x07 },
	{ "every_face_resized", -1, false, false, false, -1, -1, nullptr, false, 2, 0x3f },
	{ "faces_of_other_degradation_resized", -1, false, false, false, -1, -1, nullptr, false, 2, 0x07 },
	{ "last_faces_of_other_degradation_resized", -1, false, false, false, -1, -1, nullptr, false, 2, 0x38 },
	{ "one_face_unset_resized", 5, false, false, false, 5, 0, nullptr, false, 2, 0x3f },
};

const CRGBA s_CubeFaceColors[6] = { CRGBA(255, 0, 0), CRGBA(0, 255, 0), CRGBA(0, 0, 255), CRGBA(255, 255, 0), CRGBA(255, 0, 255), CRGBA(0, 255, 255) };
const CRGBA s_CubeMaterialColor(200, 180, 120);

/// A face as the unlit material of the cube cases draws it: its colour modulated by the material's
CRGBA cubeFaceDrawn(int face)
{
	if (face < 0)
		return CRGBA::Black;
	const CRGBA &f = s_CubeFaceColors[face];
	const CRGBA &m = s_CubeMaterialColor;
	return CRGBA((uint8)(f.R * m.R / 255), (uint8)(f.G * m.G / 255), (uint8)(f.B * m.B / 255));
}

CSmartPtr<CTextureCube> makeCubeCase(const CCubeCase &cc)
{
	CSmartPtr<CTextureCube> cube = new CTextureCube();
	const CRGBA *colors = s_CubeFaceColors;
	for (uint f = 0; f < 6; ++f)
	{
		if (cc.Unset == 6 || cc.Unset == (int)f)
			continue;
		// a cube is shared by the names of its faces: the faces of each case have their own
		CSmartPtr<ITexture> face = makeCubeFace(colors[f], (cc.OtherSize && f == 1) ? 8 : 4, cc.OtherFormat && f == 2,
		    toString("nl_3d_driver_it_cube_%s_face_%u", cc.Name, f));
		if (cc.UploadFormat)
			face->setUploadFormat(ITexture::RGBA8888);
		static_cast<CTextureMem *>((ITexture *)face)->setAllowDegradation((cc.Degradation & (1 << f)) != 0);
		cube->setTexture((CTextureCube::TFace)f, face);
	}
	cube->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapOff);
	// under a forced resize the faces keep their pixels after the upload, for their size to be read
	if (cc.Resize > 1)
		cube->setReleasable(false);
	return cube;
}

template <TTestDriver D>
void testCubeFaces(CDriverIT<D> &)
{
#ifdef NL_OS_WINDOWS
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "cubeFaces");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	IDriver *drv = d.driver();
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildSphere(vb, ib, 0.8f, 32, 16, TestVertexNormal);
	CBitmap reference;
	uint32 referenceMemory = 0;
	for (uint c = 0; c < sizeof(s_CubeCases) / sizeof(s_CubeCases[0]); ++c)
	{
		const CCubeCase &cc = s_CubeCases[c];
		SCOPED_TRACE(cc.Name);
		CSmartPtr<CTextureCube> cube = makeCubeCase(cc);
		CMaterial mat;
		mat.initUnlit();
		mat.setColor(s_CubeMaterialColor);
		mat.setTexture(0, cube);
		mat.setTexCoordGen(0, true);
		mat.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
		const size_t logStart = d.log().size();
		CBitmap picture;
		drv->forceDXTCCompression(cc.ForcedDXTC);
		drv->forceTextureResize(cc.Resize);
		// the texture memory the cube takes, made at its first draw
		const uint32 memoryBefore = drv->profileAllocatedTextureMemory();
		uint32 memory = 0;
		for (uint frame = 0; frame < 2; ++frame)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			drawMesh(drv, vb, ib, mat);
			endFrame(drv, picture);
			if (frame == 0)
				memory = drv->profileAllocatedTextureMemory() - memoryBefore;
		}
		drv->forceTextureResize(1);
		drv->forceDXTCCompression(false);
		savePicture(picture, toString("%s_cube_%s.tga", testDriverName(D), cc.Name));
		if (c == 0)
		{
			reference = picture;
			referenceMemory = memory;
		}
		if (cc.Resize > 1)
		{
			// the faces keep their size, and the cube takes the memory of the cube of every face drawn without the
			// resize: the cube's texture is made at the size of its faces
			for (uint f = 0; f < 6; ++f)
			{
				ITexture *face = cube->getTexture((CTextureCube::TFace)f);
				ASSERT_TRUE(face != nullptr) << "face " << f;
				EXPECT_TRUE(face->getWidth() == 4 && face->getHeight() == 4)
				    << "face " << f << " is " << face->getWidth() << " x " << face->getHeight() << " pixels after the upload, 4 x 4 before";
			}
			EXPECT_EQ(memory, referenceMemory) << "the texture memory of the cube under a forced resize of " << cc.Resize
			                                   << ", the memory of the cube of every face without it";
		}
		// the pixels of the changed face (the sphere for every face) as drawn in its place, the others as with every face
		uint changed = 0, wrong = 0, otherwise = 0;
		CRGBA uniform = CRGBA::Black, first = CRGBA::Black;
		for (uint y = 0; y < s_Size; ++y)
		{
			for (uint x = 0; x < s_Size; ++x)
			{
				const CRGBA was = pixelAt(reference, x, y);
				const CRGBA is = pixelAt(picture, x, y);
				const bool sphere = !nearColor(was, s_Background, 3);
				const bool face = cc.Changed == 6 ? sphere : (cc.Changed >= 0 && nearColor(was, cubeFaceDrawn(cc.Changed), 6));
				if (!face)
				{
					otherwise += nearColor(is, was, 6) ? 0 : 1;
					continue;
				}
				if (changed++ == 0)
					first = is;
				if (cc.Changed == 6)
					wrong += nearColor(is, first, 6) ? 0 : 1;
				else
					wrong += nearColor(is, cubeFaceDrawn(cc.DrawnAs), 6) ? 0 : 1;
				uniform = is;
			}
		}
		EXPECT_EQ(otherwise, 0u) << "pixels drawn otherwise than with every face";
		if (cc.Changed >= 0)
			EXPECT_GT(changed, 0u) << "the face is not seen on the sphere";
		if (cc.Changed == 6)
		{
			// no face: the sphere as the driver draws it without the texture, the stage without a texture, which is the
			// colour of the material on every driver
			EXPECT_EQ(wrong, 0u) << "the sphere of a cube without faces is not of one colour";
			std::cout << "  " << testDriverName(D) << ", cube without faces: the sphere drawn in " << uniform.toString() << std::endl;
			EXPECT_TRUE(nearColor(uniform, s_CubeMaterialColor, 3)) << "the sphere of a cube without faces is drawn in " << uniform.toString()
			                                                        << ", not in the colour of the material " << s_CubeMaterialColor.toString();
			CMaterial without;
			without.initUnlit();
			without.setColor(s_CubeMaterialColor);
			CBitmap plain;
			for (uint frame = 0; frame < 2; ++frame)
			{
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				drawMesh(drv, vb, ib, without);
				endFrame(drv, plain);
			}
			EXPECT_EQ(countDiffering(picture, plain, 3), 0u) << "the sphere of a cube without faces is drawn otherwise than without the texture";
		}
		else if (cc.Changed >= 0)
			EXPECT_EQ(wrong, 0u) << "the face is not drawn as " << cubeFaceDrawn(cc.DrawnAs).toString() << " (" << first.toString() << ")";
		// the warning of the case, once, and no other of the cube
		uint warned = 0, other = 0;
		const std::vector<CLogCapture::CLine> lines = d.log().lines(logStart);
		for (size_t i = 0; i < lines.size(); ++i)
		{
			if (lines[i].Type != CLog::LOG_WARNING || lines[i].Text.find("Bad TextureCube") == std::string::npos)
				continue;
			if (cc.Warning && lines[i].Text.find(cc.Warning) != std::string::npos)
				++warned;
			else
				++other;
		}
		EXPECT_EQ(warned, cc.Warning ? 1u : 0u) << (cc.Warning ? cc.Warning : "no warning") << ": " << formatLog(lines);
		EXPECT_EQ(other, 0u) << formatLog(lines);
	}
}

// ***************************************************************************
// A program whose source does not build is refused at the next draw as at the first, with one warning that names it and
// says what is wrong, and the driver keeps nothing of it: the rectangle is drawn as without the program. In a process of
// its own: an assertion or a fault of a driver ends it, and fails the test.

/// The program of the stage, profile and text is refused at two draws, at the first with one warning that has each of
/// the texts said, at the second without a word
void checkProgramRefused(CTestDriver &d, IDriver::TProgram stage, IProgram::TProfile profile, const char *text, const char *name,
    const char *const *said, uint saidCount)
{
	SCOPED_TRACE(name);
	IDriver *drv = d.driver();
	const bool vertex = stage == IDriver::VertexProgram;
	CSmartPtr<IProgram> program;
	if (vertex)
		program = new CVertexProgram();
	else
		program = new CPixelProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = profile;
		source->DisplayName = toString("test/refused %s program/%s", vertex ? "vertex" : "pixel", name);
		source->setSource(text);
		program->addSource(source);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(220, 40, 30));
	mat.setDoubleSided(true);
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
	}
	const CRGBA alone = pixelAt(picture, s_Size / 2, s_Size / 2);
	size_t logSize = d.log().size();
	for (uint attempt = 0; attempt < 2; ++attempt)
	{
		const char *what = attempt ? "at the second draw" : "at the first draw";
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		if (vertex)
			EXPECT_FALSE(drv->activeVertexProgram(static_cast<CVertexProgram *>((IProgram *)program))) << what << ": the program is built";
		else
			EXPECT_FALSE(drv->activePixelProgram(static_cast<CPixelProgram *>((IProgram *)program))) << what << ": the program is built";
		EXPECT_TRUE((IProgramDrvInfos *)program->m_DrvInfo == nullptr) << what << ": the driver keeps a driver info on the program it refused";
		drawMesh(drv, vb, ib, mat);
		if (vertex)
			drv->activeVertexProgram(nullptr);
		else
			drv->activePixelProgram(nullptr);
		endFrame(drv, picture);
		const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
		EXPECT_TRUE(nearColor(middle, alone, 3)) << what << ": drawn " << middle.toString() << ", drawn without a program " << alone.toString();
		const std::vector<CLogCapture::CLine> lines = d.log().lines(logSize);
		if (attempt == 0)
		{
			ASSERT_EQ(lines.size(), 1u) << what << ": not one line: " << formatLog(lines);
			EXPECT_EQ(lines[0].Type, CLog::LOG_WARNING) << what << ": " << formatLog(lines);
			for (uint i = 0; i < saidCount; ++i)
				EXPECT_NE(lines[0].Text.find(said[i]), std::string::npos) << what << ": the line does not say " << said[i] << ": " << lines[0].Text;
			const std::string folder = currentFolder();
			if (!folder.empty())
				EXPECT_EQ(lines[0].Text.find(folder), std::string::npos) << what << ": the line carries the current folder of the process: " << lines[0].Text;
		}
		else
			EXPECT_TRUE(lines.empty()) << what << ": the program is tried again: " << formatLog(lines);
		logSize = d.log().size();
	}
}

template <TTestDriver D>
void testPixelProgramRefused(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl && D != TestDriverDirect3d)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver says more than one line of a source that does not build";
#ifdef NL_OS_WINDOWS
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "pixelProgramRefused");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	if (D == TestDriverOpenGl)
	{
		if (!d.driver()->supportPixelProgram(IProgram::arbfp1))
			GTEST_SKIP() << "the context has no ARB_fragment_program";
		// a name the third line reads that the program does not declare
		const char *const said[] = { "'test/refused pixel program/syntax error' (arbfp1)", "line 3" };
		checkProgramRefused(d, IDriver::PixelProgram, IProgram::arbfp1, "!!ARBfp1.0\nPARAM color = { 0.2, 0.6, 0.9, 1.0 };\nMOV result.color, colour;\nEND\n",
		    "syntax error", said, 2);
	}
	else
	{
		if (!d.driver()->supportPixelProgram(IProgram::ps_2_0))
			GTEST_SKIP() << "the device has no pixel shaders 2.0";
		// a name the third line reads that the program does not define
		const char *const syntax[] = { "'test/refused pixel program/syntax error' (ps_2_0)", "does not assemble" };
		checkProgramRefused(d, IDriver::PixelProgram, IProgram::ps_2_0, "ps_2_0\ndef c0, 0.2, 0.6, 0.9, 1.0\nmov oC0, colour\n", "syntax error", syntax, 2);
		// a vertex shader, which assembles and which the device does not take as a pixel shader
		const char *const device[] = { "'test/refused pixel program/vertex shader' (ps_2_0)", "CreatePixelShader" };
		checkProgramRefused(d, IDriver::PixelProgram, IProgram::ps_2_0, "vs_2_0\ndcl_position v0\nmov oPos, v0\n", "vertex shader", device, 2);
	}
}

template <TTestDriver D>
void testVertexProgramRefused(CDriverIT<D> &)
{
	if (D != TestDriverDirect3d)
		GTEST_SKIP() << "the vertex programs of the " << testDriverName(D) << " driver that do not build are in nelvpRefusedAgain";
#ifdef NL_OS_WINDOWS
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "vertexProgramRefused");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	CTestDriver &d = *CDriverIT<D>::s_Driver;
	if (!d.driver()->supportVertexProgram(IProgram::vs_2_0))
		GTEST_SKIP() << "the device has no vertex shaders 2.0";
	// a name the third line reads that the program does not define
	const char *const syntax[] = { "'test/refused vertex program/syntax error' (vs_2_0)", "does not assemble", "no nelvp source" };
	checkProgramRefused(d, IDriver::VertexProgram, IProgram::vs_2_0, "vs_2_0\ndcl_position v0\nmov oPos, position\n", "syntax error", syntax, 3);
	// a pixel shader, which assembles and which the device does not take as a vertex shader
	const char *const device[] = { "'test/refused vertex program/pixel shader' (vs_2_0)", "CreateVertexShader", "no nelvp source" };
	checkProgramRefused(d, IDriver::VertexProgram, IProgram::vs_2_0, "ps_2_0\ndef c0, 0.2, 0.6, 0.9, 1.0\nmov oC0, c0\n", "pixel shader", device, 3);
}

// ***************************************************************************
// Depth read back, scissor, stencil and depth bias

template <TTestDriver D>
void testStates(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CVertexBuffer fullVb, smallVb;
	CIndexBuffer fullIb, smallIb;
	buildRect(fullVb, fullIb, -1.f, -1.f, 1.f, 1.f, 0.f, 1, 0);
	buildRect(smallVb, smallIb, -0.5f, -0.5f, 0.5f, 0.5f, 0.f, 1, 0);
	CMaterial red, blue;
	red.initUnlit();
	red.setDoubleSided(true);
	red.setColor(CRGBA(220, 20, 20));
	blue.initUnlit();
	blue.setDoubleSided(true);
	blue.setColor(CRGBA(20, 20, 220));

	// depth: the rectangle at y = 0 is half way from the near plane (1) to the far one (10)... in a depth
	// buffer, about 4/9 of the way; the background at 1
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, smallVb, smallIb, red);
		std::vector<float> depth;
		drv->getZBuffer(depth);
		CBitmap picture;
		endFrame(drv, picture);
		if ((D == TestDriverOpenGlEs3 || D == TestDriverDirect3d) && depth.empty())
		{
			// OpenGL ES 3.0 has no glReadPixels of the depth buffer, the Direct3D driver reads none back
			std::cout << "  the driver reads back no depth buffer" << std::endl;
		}
		else
		{
			ASSERT_EQ(depth.size(), (size_t)s_Size * s_Size);
			const float middle = depth[(s_Size / 2) * s_Size + s_Size / 2];
			const float corner = depth[2 * s_Size + 2];
			EXPECT_NEAR(middle, 4.f / 9.f, 0.02f);
			EXPECT_NEAR(corner, 1.f, 0.001f);
		}
	}

	// scissor: only the middle quarter of the full rectangle is drawn
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		CScissor scissor;
		scissor.init(0.25f, 0.25f, 0.5f, 0.5f);
		drv->setupScissor(scissor);
		drawMesh(drv, fullVb, fullIb, red);
		scissor.initFullScreen();
		drv->setupScissor(scissor);
		CBitmap picture;
		endFrame(drv, picture);
		savePicture(picture, toString("%s_scissor.tga", testDriverName(D)));
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(220, 20, 20), 3));
		EXPECT_TRUE(nearColor(pixelAt(picture, 4, 4), s_Background, 3));
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, 4), s_Background, 3));
	}

	// stencil: the small rectangle writes 1, the full one is drawn where the stencil is 1
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drv->enableStencilTest(true);
		drv->stencilFunc(IDriver::always, 1, 0xff);
		drv->stencilOp(IDriver::keep, IDriver::keep, IDriver::replace);
		drv->stencilMask(0xff);
		drv->setColorMask(false, false, false, false);
		drawMesh(drv, smallVb, smallIb, red);
		drv->setColorMask(true, true, true, true);
		drv->stencilFunc(IDriver::equal, 1, 0xff);
		drv->stencilOp(IDriver::keep, IDriver::keep, IDriver::keep);
		blue.setZFunc(CMaterial::always);
		drawMesh(drv, fullVb, fullIb, blue);
		blue.setZFunc(CMaterial::lessequal);
		drv->enableStencilTest(false);
		CBitmap picture;
		endFrame(drv, picture);
		savePicture(picture, toString("%s_stencil.tga", testDriverName(D)));
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(20, 20, 220), 3));
		EXPECT_TRUE(nearColor(pixelAt(picture, 4, 4), s_Background, 3));
	}

	// depth bias: two rectangles in one plane, the second drawn with a bias towards the eye wins, then the
	// first wins over a second drawn with a bias away
	for (uint pass = 0; pass < 2; ++pass)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, fullVb, fullIb, red);
		blue.setZBias(pass == 0 ? -0.05f : 0.05f);
		drawMesh(drv, smallVb, smallIb, blue);
		blue.setZBias(0.f);
		CBitmap picture;
		endFrame(drv, picture);
		const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
		if (pass == 0)
			EXPECT_TRUE(nearColor(middle, CRGBA(20, 20, 220), 3)) << "bias towards the eye: " << middle.toString();
		else
			EXPECT_TRUE(nearColor(middle, CRGBA(220, 20, 20), 3)) << "bias away from the eye: " << middle.toString();
	}
}

// ***************************************************************************
// Vertex buffers written every frame, in each usage

template <TTestDriver D>
void testStreamedVertices(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const CVertexBuffer::TBufferUsage usages[5] = { CVertexBuffer::SmallStream, CVertexBuffer::FullStream, CVertexBuffer::FullRewrite,
		CVertexBuffer::PartialWrite, CVertexBuffer::UnsynchronizedWrite };
	const char *names[5] = { "SmallStream", "FullStream", "FullRewrite", "PartialWrite", "UnsynchronizedWrite" };
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	for (uint u = 0; u < 5; ++u)
	{
		// each frame 64 rectangles, each with new vertices and a colour of the frame
		CBitmap picture;
		for (uint frame = 0; frame < 6; ++frame)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			const CRGBA colour((uint8)(40 * frame), (uint8)(250 - 30 * frame), 120);
			std::vector<CVertexBuffer> vbs(8);
			std::vector<CIndexBuffer> ibs(8);
			for (uint i = 0; i < 8; ++i)
			{
				const float x0 = -1.f + 0.25f * (float)i;
				buildRect(vbs[i], ibs[i], x0, -1.f, x0 + 0.25f, 1.f, 0.f, 2, TestVertexColor, colour, colour, usages[u]);
				drawMesh(drv, vbs[i], ibs[i], mat);
			}
			endFrame(drv, picture);
			for (uint i = 0; i < 8; ++i)
			{
				const CRGBA p = pixelAt(picture, (uint)((float)s_Size * (0.0625f + 0.125f * (float)i)), s_Size / 2);
				EXPECT_TRUE(nearColor(p, colour, 3)) << names[u] << ", frame " << frame << ", rectangle " << i << ": " << p.toString();
			}
		}
	}
}

// ***************************************************************************
// A vertex buffer that is written while another driver is the current one is written in its own driver, and the other
// driver, which has buffers of its own of the same names, keeps them and stays the current one

template <TTestDriver D>
void testBufferWrittenInItsContext(CDriverIT<D> &)
{
	CTestDriver own[2];
	for (CTestDriver &d : own)
	{
		std::string skip, error;
		if (!d.open(D, s_Size, s_Size, skip, error))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
	}
#ifdef NL_OS_WINDOWS
	typedef HGLRC(WINAPI * TWglGetCurrentContext)();
	HMODULE gl = D == TestDriverOpenGl || D == TestDriverOpenGl3 ? GetModuleHandleA("opengl32.dll") : nullptr;
	TWglGetCurrentContext getCurrent = gl ? (TWglGetCurrentContext)GetProcAddress(gl, "wglGetCurrentContext") : nullptr;
#endif
	CMaterial mat[2];
	for (CMaterial &m : mat)
	{
		m.initUnlit();
		m.setDoubleSided(true);
	}
	const char *const usageNames[CVertexBuffer::UsageCount] = { "Immutable", "SmallStream", "FullStream", "FullRewrite", "PartialWrite", "CpuReadWrite", "UnsynchronizedWrite" };
	const size_t logStart[2] = { own[0].log().size(), own[1].log().size() };
	for (uint usage = 0; usage < CVertexBuffer::UsageCount; ++usage)
	{
		SCOPED_TRACE(usageNames[usage]);
		CVertexBuffer vb[2];
		CIndexBuffer ib[2];
		// (the content of a buffer of the streams is that of its frame: it is written before each draw)
		const bool stream = usage == CVertexBuffer::SmallStream || usage == CVertexBuffer::FullStream;
		const auto write = [&](uint i, CRGBA color) {
			CVertexBufferReadWrite vba;
			vb[i].lock(vba);
			const float edge = 0.8f;
			vba.setVertexCoord(0, CVector(-edge, 0.f, -edge));
			vba.setVertexCoord(1, CVector(edge, 0.f, -edge));
			vba.setVertexCoord(2, CVector(edge, 0.f, edge));
			vba.setVertexCoord(3, CVector(-edge, 0.f, edge));
			for (uint v = 0; v < 4; ++v)
				vba.setColor(v, color);
		};
		const auto drawn = [&](uint i) {
			IDriver *drv = own[i].driver();
			drv->activate();
			CBitmap picture;
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			drv->activeVertexBuffer(vb[i]);
			drv->activeIndexBuffer(ib[i]);
			drv->renderTriangles(mat[i], 0, 2);
			endFrame(drv, picture);
			return pixelAt(picture, s_Size / 2, s_Size / 2);
		};
		const CRGBA colors[2] = { CRGBA(200, 60, 20), CRGBA(30, 90, 220) };
		for (uint i = 0; i < 2; ++i)
		{
			vb[i].setVertexFormat(CVertexBuffer::PositionFlag | CVertexBuffer::PrimaryColorFlag);
			vb[i].setBufferUsage((CVertexBuffer::TBufferUsage)usage, false);
			vb[i].setNumVertices(4);
			ib[i].setNumIndexes(6);
			CIndexBufferReadWrite iba;
			ib[i].lock(iba);
			iba.setTri(0, 0, 1, 2);
			iba.setTri(3, 0, 2, 3);
			iba.unlock();
			write(i, colors[i]);
			const CRGBA first = drawn(i);
			EXPECT_TRUE(nearColor(first, colors[i], 3)) << "drawn " << first.toString() << " at first";
		}
		// the first driver's buffer, the second driver being the current one
		const CRGBA again(40, 200, 90);
		own[1].driver()->activate();
#ifdef NL_OS_WINDOWS
		const HGLRC current = getCurrent ? getCurrent() : nullptr;
#endif
		write(0, again);
#ifdef NL_OS_WINDOWS
		EXPECT_TRUE(!getCurrent || getCurrent() == current) << "another driver is current after the buffer was written";
#endif
		if (!stream)
		{
			const CRGBA other = drawn(1);
			EXPECT_TRUE(nearColor(other, colors[1], 3)) << "the buffer of the other driver is drawn " << other.toString();
		}
		const CRGBA second = drawn(0);
		EXPECT_TRUE(nearColor(second, again, 3)) << "the buffer is drawn " << second.toString() << " after it was written again";
	}
	for (uint i = 0; i < 2; ++i)
	{
		const std::vector<std::string> problems = problemLines(own[i].log().lines(logStart[i]));
		for (size_t l = 0; l < problems.size(); ++l)
			ADD_FAILURE() << "log: " << problems[l];
	}
}

// ***************************************************************************
// The vertices of a mesh that does not change are in a buffer object of the driver, as those of a buffer that is written
// again are: they are not sent again for each draw

template <TTestDriver D>
void testStaticVerticesInBuffer(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the names of the GL objects are asked through the functions of opengl32 (Windows only)";
#else
	if (D != TestDriverOpenGl && D != TestDriverOpenGl3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no objects of a context of opengl32";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	if (!drv->supportVertexBufferHard())
		GTEST_SKIP() << "the display has no vertex buffer objects";
	typedef PROC(WINAPI * TWglGetProcAddress)(LPCSTR name);
	HMODULE gl = GetModuleHandleA("opengl32.dll");
	TWglGetProcAddress getProc = gl ? (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress") : nullptr;
	TGlIsName isBuffer = getProc ? (TGlIsName)getProc("glIsBuffer") : nullptr;
	if (!isBuffer && getProc)
		isBuffer = (TGlIsName)getProc("glIsBufferARB");
	ASSERT_TRUE(isBuffer != nullptr) << "the context has no glIsBuffer";
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(60, 180, 240));
	mat.setDoubleSided(true);
	const CVertexBuffer::TBufferUsage usages[2] = { CVertexBuffer::FullRewrite, CVertexBuffer::Immutable };
	const char *const names[2] = { "FullRewrite", "Immutable" };
	for (uint u = 0; u < 2; ++u)
	{
		SCOPED_TRACE(names[u]);
		CVertexBuffer vb;
		CIndexBuffer ib;
		buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 1, 0);
		vb.setBufferUsage(usages[u], false);
		const uint before = countGlNames(isBuffer);
		drv->activeVertexBuffer(vb);
		EXPECT_EQ(countGlNames(isBuffer), before + 1) << "buffer objects of the context with the vertices in it";
		CBitmap picture;
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(60, 180, 240), 3)) << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
	}
#endif
}

// ***************************************************************************
// The raw draws from a start that is not 0: the start is the first vertex the call draws from

/// Eight cells side by side, each with the primitives of one kind in a colour of its own; two of them are drawn, from
/// the vertex of a cell that is not the first, and these two and no other must show. The cells are placed so that a
/// driver that took the start for a number of primitives would draw two other cells of the same buffer.
void checkRawStart(IDriver *drv, const char *driver)
{
	struct CKind
	{
		const char *Name;
		uint Vertices;
		uint First;
	};
	const CKind kinds[4] = { { "points", 1, 2 }, { "lines", 2, 2 }, { "triangles", 3, 2 }, { "quads", 4, 1 } };
	const CVertexBuffer::TBufferUsage usages[3] = { CVertexBuffer::Immutable, CVertexBuffer::SmallStream, CVertexBuffer::FullStream };
	const char *usageNames[3] = { "Immutable", "SmallStream", "FullStream" };
	const uint cells = 8, cellPixels = s_Size / cells, drawn = 2;
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	for (uint u = 0; u < 3; ++u)
	{
		for (uint k = 0; k < 4; ++k)
		{
			const CKind &kind = kinds[k];
			CVertexBuffer vb;
			vb.setVertexFormat(CVertexBuffer::PositionFlag | CVertexBuffer::PrimaryColorFlag);
			vb.setBufferUsage(usages[u], false);
			vb.setNumVertices(cells * kind.Vertices);
			std::vector<CRGBA> colours;
			{
				CVertexBufferReadWrite vba;
				vb.lock(vba);
				for (uint cell = 0; cell < cells; ++cell)
				{
					const CRGBA colour((uint8)(60 + 25 * cell), (uint8)(250 - 25 * cell), (cell & 1) ? 220 : 90);
					colours.push_back(colour);
					// the cell in the view, which shows x and z from -1 to 1: its edges two pixels inside, and the centre
					// of its middle pixel
					const float pixel = 2.f / (float)s_Size;
					const float x0 = -1.f + pixel * (float)(cell * cellPixels + 2), x1 = -1.f + pixel * (float)((cell + 1) * cellPixels - 2);
					const float xm = -1.f + pixel * ((float)(cell * cellPixels + cellPixels / 2) + 0.5f);
					const float zm = 1.f - pixel * ((float)(s_Size / 2) + 0.5f);
					CVector v[4];
					switch (k)
					{
					case 0:
						v[0].set(xm, 0.f, zm);
						break;
					case 1:
						v[0].set(xm, 0.f, -0.5f);
						v[1].set(xm, 0.f, 0.5f);
						break;
					case 2:
						v[0].set(x0, 0.f, -0.5f);
						v[1].set(x1, 0.f, -0.5f);
						v[2].set(xm, 0.f, 0.5f);
						break;
					default:
						v[0].set(x0, 0.f, -0.5f);
						v[1].set(x1, 0.f, -0.5f);
						v[2].set(x1, 0.f, 0.5f);
						v[3].set(x0, 0.f, 0.5f);
						break;
					}
					for (uint i = 0; i < kind.Vertices; ++i)
					{
						vba.setVertexCoord(cell * kind.Vertices + i, v[i]);
						vba.setColor(cell * kind.Vertices + i, colour);
					}
				}
			}
			CBitmap picture;
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			drv->activeVertexBuffer(vb);
			const uint32 start = kind.First * kind.Vertices;
			CPrimitiveProfile before, beforeOut, after, afterOut;
			drv->profileRenderedPrimitives(before, beforeOut);
			bool rendered = false;
			switch (k)
			{
			case 0:
				rendered = drv->renderRawPoints(mat, start, drawn);
				break;
			case 1:
				rendered = drv->renderRawLines(mat, start, drawn);
				break;
			case 2:
				rendered = drv->renderRawTriangles(mat, start, drawn);
				break;
			default:
				rendered = drv->renderRawQuads(mat, start, drawn);
				break;
			}
			EXPECT_TRUE(rendered) << driver << ", " << usageNames[u] << ", " << kind.Name;
			// the profile of the driver counts what a raw draw is given (the quads are counted as quads by the OpenGL
			// drivers and as two triangles each by the Direct3D driver: not compared)
			drv->profileRenderedPrimitives(after, afterOut);
			const uint counted[3] = { after.NPoints - before.NPoints, after.NLines - before.NLines, after.NTriangles - before.NTriangles };
			for (uint c = 0; c < 3 && k < 3; ++c)
				EXPECT_EQ(c == k ? drawn : 0u, counted[c])
				    << driver << ", " << usageNames[u] << ": the profile counts " << counted[c] << " " << kinds[c].Name << " for a draw of " << drawn << " "
				    << kind.Name;
			endFrame(drv, picture);
			savePicture(picture, toString("%s_raw_start_%s_%s.tga", driver, kind.Name, usageNames[u]));
			for (uint cell = 0; cell < cells; ++cell)
			{
				// the colour of the cell around its middle (a line and a point are one pixel wide: the pixels beside it too)
				bool found = false;
				const uint column = cell * cellPixels + cellPixels / 2;
				// (a triangle is looked at in its lower half, where it is wide)
				const uint row = k == 2 ? s_Size / 2 + s_Size / 8 : s_Size / 2;
				for (uint y = row - 1; y <= row + 1; ++y)
					for (uint x = column - 1; x <= column + 1; ++x)
						found = found || nearColor(pixelAt(picture, x, y), colours[cell], 4);
				const bool expected = cell >= kind.First && cell < kind.First + drawn;
				EXPECT_EQ(expected, found) << driver << ", " << usageNames[u] << ", " << kind.Name << " from vertex " << start << ": cell " << cell
				                           << (expected ? " is not drawn" : " is drawn") << " (" << pixelAt(picture, column, row).toString() << ")";
			}
		}
	}
}

template <TTestDriver D>
void testRawStart(CDriverIT<D> &)
{
	// On the driver the tests share: the Direct3D driver keeps the index buffer of its quads until it is released, and
	// the tests after this one open and release drivers of their own meanwhile, each of which checks at its release
	// that none of its own buffers is left
	checkRawStart(CDriverIT<D>::s_Driver->driver(), testDriverName(D));
}

// ***************************************************************************
// A mesh with the wind tree vertex program, in a scene (the user interface of the drivers)

UDriver::TDriver userDriverType(TTestDriver driver)
{
	switch (driver)
	{
	case TestDriverOpenGl3:
		return UDriver::OpenGl3;
	case TestDriverDirect3d:
		return UDriver::Direct3d;
	case TestDriverOpenGlEs3:
		return UDriver::OpenGlEs3;
	default:
		return UDriver::OpenGl;
	}
}

/// A fan of quads around the trunk, the vertex colours weigh the three levels of the wind
CMesh *buildWindTreeMesh()
{
	CMesh::CMeshBuild build;
	// the format of the meshes the wind tree program draws (CMeshGeom::render asserts it where the model is drawn alone, as a
	// blended one is)
	build.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag | CVertexBuffer::TexCoord0Flag | CVertexBuffer::PrimaryColorFlag;
	for (uint stage = 0; stage < CVertexBuffer::MaxStage; ++stage)
		build.UVRouting[stage] = (uint8)stage;
	const uint leaves = 8;
	for (uint l = 0; l < leaves; ++l)
	{
		const float angle = 2.f * (float)Pi * (float)l / (float)leaves;
		const CVector out(cosf(angle), sinf(angle), 0.f);
		const CVector side(-sinf(angle), cosf(angle), 0.f);
		const uint32 base = (uint32)build.Vertices.size();
		build.Vertices.push_back(CVector(0.f, 0.f, 0.2f) - side * 0.1f);
		build.Vertices.push_back(CVector(0.f, 0.f, 0.2f) + side * 0.1f);
		build.Vertices.push_back(out * 0.9f + CVector(0.f, 0.f, 0.9f) + side * 0.3f);
		build.Vertices.push_back(out * 0.9f + CVector(0.f, 0.f, 0.9f) - side * 0.3f);
		const uint32 quad[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
		for (uint t = 0; t < 2; ++t)
		{
			CMesh::CFace face;
			face.MaterialId = 0;
			face.SmoothGroup = 0;
			for (uint k = 0; k < 3; ++k)
			{
				const uint32 v = quad[t][k];
				face.Corner[k].Vertex = (sint32)(base + v);
				face.Corner[k].Normal = CVector(0.f, -1.f, 0.3f).normed();
				face.Corner[k].Uvws[0] = CUVW((float)(v & 1), (float)(v >> 1), 0.f);
				// the outer vertices move with the second and the third level
				face.Corner[k].Color = v < 2 ? CRGBA(0, 0, 0, 255) : CRGBA(255, 255, 255, 255);
			}
			build.Faces.push_back(face);
		}
	}
	CMaterial mat;
	mat.initLighted();
	mat.setDoubleSided(true);
	mat.setDiffuse(CRGBA(60, 200, 60));
	mat.setAmbient(CRGBA(30, 80, 30));
	CMeshBase::CMeshBaseBuild base;
	base.Materials.push_back(mat);
	CMeshVPWindTree *wind = new CMeshVPWindTree();
	for (uint level = 0; level < CMeshVPWindTree::HrcDepth; ++level)
	{
		wind->Frequency[level] = 0.5f + 0.5f * (float)level;
		wind->FrequencyWindFactor[level] = 0.f;
		wind->PowerXY[level] = 0.1f * (float)level;
		wind->PowerZ[level] = 0.05f * (float)level;
		wind->Bias[level] = 0.f;
	}
	build.MeshVertexProgram = wind;
	CMesh *mesh = new CMesh();
	mesh->build(base, build);
	return mesh;
}

template <TTestDriver D>
void testWindTree(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "windTree");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	CLogCapture log;
	log.attach();
	CHiddenWindow window((int)s_Size, (int)s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	UDriver *drv = nullptr;
	try
	{
		drv = UDriver::createDriver(0, userDriverType(D));
	}
	catch (const Exception &e)
	{
		GTEST_SKIP() << "the " << testDriverName(D) << " driver cannot be loaded: " << e.what();
	}
	if (!drv)
		GTEST_SKIP() << "this build has no " << testDriverName(D) << " driver";
	if (!drv->setDisplay(window.child(), UDriver::CMode((uint16)s_Size, (uint16)s_Size, 32, true), false, false))
	{
		delete drv;
		FAIL() << "the " << testDriverName(D) << " driver has no display in the hidden window";
	}
	IDriver *idrv = static_cast<CDriverUser *>(drv)->getDriver();
	{
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)idrv->getWindowProc();
		if (proc)
			proc(idrv, (HWND)window.child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(s_Size, s_Size));
	}
	const size_t logStart = log.size();
	UScene *scene = drv->createScene(false);
	scene->getCam().setPerspective(float(Pi / 3.0), 1.f, 0.1f, 50.f);
	scene->getCam().lookAt(CVector(0.f, -3.f, 0.8f), CVector(0.f, 0.f, 0.6f));
	scene->enableLightingSystem(true);
	scene->setSunAmbient(CRGBA(60, 60, 60));
	scene->setSunDiffuse(CRGBA(255, 255, 255));
	scene->setSunDirection(CVector(0.3f, 1.f, -1.f).normed());
	CShapeBank *bank = static_cast<CSceneUser *>(scene)->getScene().getShapeBank();
	bank->add("nl_3d_driver_it_wind_tree.shape", buildWindTreeMesh());
	UInstance tree = scene->createInstance("nl_3d_driver_it_wind_tree.shape");
	ASSERT_FALSE(tree.empty());
	CBitmap first, last;
	for (uint frame = 0; frame < 30; ++frame)
	{
		drv->clearBuffers(s_Background);
		scene->animate((TGlobalAnimationTime)frame * 0.1);
		scene->render();
		if (frame == 1)
			drv->getBuffer(first);
		if (frame == 29)
			drv->getBuffer(last);
		drv->swapBuffers();
	}
	const std::vector<CLogCapture::CLine> lines = log.lines(logStart);
	const std::vector<std::string> problems = problemLines(lines);
	saveText(formatLog(lines), toString("%s_wind_tree.txt", testDriverName(D)));
	savePicture(first, toString("%s_wind_tree_first.tga", testDriverName(D)));
	savePicture(last, toString("%s_wind_tree_last.tga", testDriverName(D)));
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " wind tree] " << problems[i] << std::endl;
	EXPECT_TRUE(problems.empty());
	// the tree is drawn, lit green, and moves in the wind
	uint green = 0;
	for (uint y = 0; y < s_Size; ++y)
		for (uint x = 0; x < s_Size; ++x)
			green += nearColor(pixelAt(last, x, y), s_Background, 3) ? 0 : 1;
	double mean, share;
	compareBitmaps(first, last, 8, mean, share);
	std::cout << "  " << green << " pixels of the tree, " << share * 100.0 << " % of the pixels changed between frames 1 and 29, the colour of the middle "
	          << pixelAt(last, s_Size / 2, s_Size / 2).toString() << std::endl;
	EXPECT_GT(green, 200u) << "the wind tree is not drawn";
	EXPECT_GT(share, 0.001) << "the wind tree does not move";
	IDriver::CProgramStats stats;
	if (idrv->getProgramStats(stats))
	{
		std::cout << "  programs: " << formatProgramStats(stats) << std::endl;
		EXPECT_TRUE(stats.CombinedPrograms);
		EXPECT_EQ(stats.FailedDraws, 0u);
		EXPECT_EQ(stats.UnlinkedDraws, 0u);
	}

	// the tree blended with an opacity of 128 (as the client makes a model transparent): the program gives its lit
	// vertices the opacity of the material, so the background is seen through the leaves at the same time of the wind
	{
		// (after the last frame: the time of a scene does not go back)
		const TGlobalAnimationTime time = 3.0;
		CBitmap opaque, translucent;
		drv->clearBuffers(s_Background);
		scene->animate(time);
		scene->render();
		drv->getBuffer(opaque);
		drv->swapBuffers();
		UInstanceMaterial material = tree.getMaterial(0);
		material.setBlend(true);
		material.setBlendFunc(UInstanceMaterial::srcalpha, UInstanceMaterial::invsrcalpha);
		material.setOpacity(128);
		tree.setOpacity(false);
		tree.setTransparency(true);
		drv->clearBuffers(s_Background);
		scene->animate(time);
		scene->render();
		drv->getBuffer(translucent);
		drv->swapBuffers();
		savePicture(translucent, toString("%s_wind_tree_translucent.tga", testDriverName(D)));
		// the pixels of the leaves away from the background: blended, each nearer to the background than opaque (by a
		// part of the way only where several leaves cover it, which are blended over one another)
		uint leaves = 0, blended = 0;
		for (uint y = 0; y < s_Size; ++y)
		{
			for (uint x = 0; x < s_Size; ++x)
			{
				const CRGBA o = pixelAt(opaque, x, y), t = pixelAt(translucent, x, y);
				const int away = std::max(std::abs((int)o.R - (int)s_Background.R), std::max(std::abs((int)o.G - (int)s_Background.G), std::abs((int)o.B - (int)s_Background.B)));
				if (away < 40)
					continue;
				++leaves;
				const int change = std::max(std::abs((int)o.R - (int)t.R), std::max(std::abs((int)o.G - (int)t.G), std::abs((int)o.B - (int)t.B)));
				blended += change >= 8 ? 1 : 0;
			}
		}
		std::cout << "  blended with an opacity of 128: " << blended << " of " << leaves << " pixels of the leaves show the background" << std::endl;
		EXPECT_GT(leaves, 200u);
		EXPECT_GE(blended * 10, leaves * 9) << "the wind tree blended with an opacity of 128 is drawn opaque";
	}

	// the same scene with the bloom of the client: its blur vertex program with the driver's pixel programs
	if (idrv->supportBloomEffect())
	{
		const size_t bloomLogStart = log.size();
		CBloomEffect::getInstance().setDriver(drv);
		CBloomEffect::getInstance().setScene(scene);
		CBloomEffect::getInstance().init();
		CBitmap bloomed;
		for (uint frame = 0; frame < 4; ++frame)
		{
			const bool target = drv->beginDefaultRenderTarget();
			ASSERT_TRUE(target) << "no render target for the bloom";
			drv->clearBuffers(s_Background);
			scene->animate((TGlobalAnimationTime)frame * 0.1);
			scene->render();
			CBloomEffect::getInstance().applyBloom();
			drv->endDefaultRenderTarget(scene);
			drv->getBuffer(bloomed);
			drv->swapBuffers();
		}
		savePicture(bloomed, toString("%s_wind_tree_bloom.tga", testDriverName(D)));
		const std::vector<std::string> bloomProblems = problemLines(log.lines(bloomLogStart));
		for (size_t i = 0; i < bloomProblems.size(); ++i)
			std::cout << "  [" << testDriverName(D) << " bloom] " << bloomProblems[i] << std::endl;
		EXPECT_TRUE(bloomProblems.empty());
		uint drawn = 0;
		for (uint y = 0; y < s_Size; ++y)
			for (uint x = 0; x < s_Size; ++x)
				drawn += nearColor(pixelAt(bloomed, x, y), s_Background, 3) ? 0 : 1;
		std::cout << "  with bloom: " << drawn << " pixels besides the background" << std::endl;
		EXPECT_GT(drawn, 200u) << "nothing drawn with the bloom";
		if (idrv->getProgramStats(stats))
		{
			std::cout << "  programs: " << formatProgramStats(stats) << std::endl;
			EXPECT_EQ(stats.FailedDraws, 0u);
			EXPECT_EQ(stats.UnlinkedDraws, 0u);
			EXPECT_EQ(stats.PerMaterialDraws, 0u);
		}
	}
	scene->deleteInstance(tree);
	drv->deleteScene(scene);
	drv->release();
	delete drv;
	log.detach();
#endif
}

// ***************************************************************************
// A flare in a scene: it fades in with the time of the flares (UScene::AnimateFlares) whatever else animate() leaves
// out, once per flare context and frame however many renders of the frame see it

/// How a frame of the flare test renders the scene, in the left and the right half of the window
enum TFlareFrame
{
	FlareOneView, // one render, in flare context 0
	FlareTwoEyes, // the left eye in flare context 0, the right eye in context 2, as the client renders a stereo frame
	FlareOneContextTwice, // two renders in flare context 0 (the water reflection passes of an eye share its context)
};

/// A flare of a white square at the origin, which fades in over a second: its level in a frame is its intensity
CFlareShape *buildTestFlare()
{
	CFlareShape *flare = new CFlareShape();
	const uint side = 8;
	uint8 *pixels = new uint8[side * side * 4];
	memset(pixels, 255, side * side * 4);
	flare->setTexture(0, new CTextureMem(pixels, side * side * 4, true, false, side, side));
	flare->setSize(0, 0.5f);
	flare->setPersistence(1.f);
	flare->setMaxViewDist(100.f);
	return flare;
}

/// One render of the scene in two parts into a half of the window, in a flare context, as the client renders an eye
void renderFlareView(UDriver *drv, UScene *scene, uint view, uint flareContext, bool doTrav, bool keepTrav)
{
	CViewport viewport;
	viewport.init(0.5f * (float)view, 0.f, 0.5f, 1.f);
	drv->setViewport(viewport);
	scene->setViewport(viewport);
	scene->setFlareContext(flareContext);
	scene->beginPartRender();
	scene->renderPart(UScene::RenderOpaque, true, doTrav, keepTrav);
	scene->renderPart((UScene::TRenderPart)(UScene::RenderTransparent | UScene::RenderFlare), true, doTrav, keepTrav);
	scene->endPartRender(!keepTrav, true, keepTrav);
}

std::string flareLevels(const std::vector<uint> &levels)
{
	std::string text;
	for (size_t i = 0; i < levels.size(); ++i)
		text += toString(i ? " %u" : "%u", levels[i]);
	return text;
}

/// A driver of the user interface and its scene, released with the test whichever way it ends
struct CUserDriverScope
{
	UDriver *Driver = nullptr;
	UScene *Scene = nullptr;
	~CUserDriverScope()
	{
		if (!Driver)
			return;
		if (Scene)
			Driver->deleteScene(Scene);
		Driver->release();
		delete Driver;
	}
};

template <TTestDriver D>
void testFlareFade(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	// the flares draw with a vertex buffer and materials of their own, static ones, which hold the driver infos of the driver
	// object that draws a flare first, for as long as its display lives (see runInOwnProcess)
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "flareFade");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	CLogCapture log;
	log.attach();
	CHiddenWindow window((int)(2 * s_Size), (int)s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CUserDriverScope scope;
	try
	{
		scope.Driver = UDriver::createDriver(0, userDriverType(D));
	}
	catch (const Exception &e)
	{
		GTEST_SKIP() << "the " << testDriverName(D) << " driver cannot be loaded: " << e.what();
	}
	UDriver *drv = scope.Driver;
	if (!drv)
		GTEST_SKIP() << "this build has no " << testDriverName(D) << " driver";
	ASSERT_TRUE(drv->setDisplay(window.child(), UDriver::CMode((uint16)(2 * s_Size), (uint16)s_Size, 32, true), false, false))
	    << "the " << testDriverName(D) << " driver has no display in the hidden window";
	IDriver *idrv = static_cast<CDriverUser *>(drv)->getDriver();
	{
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)idrv->getWindowProc();
		if (proc)
			proc(idrv, (HWND)window.child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(2 * s_Size, s_Size));
	}
	if (!idrv->supportOcclusionQuery())
		GTEST_SKIP() << "the driver has no occlusion queries, without which a flare is not drawn";
	const size_t logStart = log.size();
	scope.Scene = drv->createScene(false);
	UScene *scene = scope.Scene;
	scene->getCam().setPerspective(float(Pi / 3.0), 1.f, 0.1f, 50.f);
	scene->getCam().lookAt(CVector(0.f, -5.f, 0.f), CVector(0.f, 0.f, 0.f));
	CShapeBank *bank = static_cast<CSceneUser *>(scene)->getScene().getShapeBank();
	bank->add("nl_3d_driver_it_flare.shape", buildTestFlare());

	struct CRun
	{
		const char *Name;
		TFlareFrame Frames;
		bool DefaultCall;
		uint32 Flags;
		// the frames at the start that leave the flares out
		uint LeftOut;
	};
	const uint32 notFlares = UScene::AnimateAll & ~(uint32)UScene::AnimateFlares;
	const CRun runs[] = {
		{ "animate(time), one view", FlareOneView, true, UScene::AnimateAll, 0 },
		{ "the flares alone, one view", FlareOneView, false, UScene::AnimateFlares, 0 },
		{ "the flares alone, two eyes", FlareTwoEyes, false, UScene::AnimateFlares, 0 },
		{ "the flares alone, two renders of one context", FlareOneContextTwice, false, UScene::AnimateFlares, 0 },
		{ "everything but the flares", FlareOneView, false, notFlares, 0 },
		{ "the flares left out for 8 frames, then alone", FlareOneView, false, UScene::AnimateFlares, 8 },
	};
	const uint numRuns = sizeof(runs) / sizeof(runs[0]);
	const uint numFrames = 26;
	const double step = 0.1;
	double time = 1.0;
	std::vector<uint> levels[numRuns][2];
	// a flare of its own for each run, shown in its run only: it starts out of view in every context
	UInstance flares[numRuns];
	for (uint r = 0; r < numRuns; ++r)
	{
		flares[r] = scene->createInstance("nl_3d_driver_it_flare.shape");
		ASSERT_FALSE(flares[r].empty());
		flares[r].hide();
	}
	CBitmap picture;
	for (uint r = 0; r < numRuns; ++r)
	{
		const CRun &run = runs[r];
		flares[r].show();
		for (uint f = 0; f < numFrames; ++f)
		{
			time += step;
			if (run.DefaultCall)
				scene->animate(time);
			else
				scene->animate(time, f < run.LeftOut ? notFlares : run.Flags);
			drv->setViewport(CViewport());
			drv->clearBuffers(CRGBA::Black);
			switch (run.Frames)
			{
			case FlareTwoEyes:
				renderFlareView(drv, scene, 0, 0, true, true);
				renderFlareView(drv, scene, 1, 2, false, false);
				break;
			case FlareOneContextTwice:
				renderFlareView(drv, scene, 0, 0, true, true);
				renderFlareView(drv, scene, 1, 0, false, false);
				break;
			default:
				renderFlareView(drv, scene, 0, 0, true, false);
				break;
			}
			drv->getBuffer(picture);
			for (uint v = 0; v < 2; ++v)
				levels[r][v].push_back(pixelAt(picture, v * s_Size + s_Size / 2, s_Size / 2).R);
			if (r == 0 && f + 1 == numFrames)
				savePicture(picture, toString("%s_flare.tga", testDriverName(D)));
			drv->swapBuffers();
		}
		flares[r].hide();
		std::cout << "  " << run.Name << ": " << flareLevels(levels[r][0]);
		if (run.Frames != FlareOneView)
			std::cout << " | " << flareLevels(levels[r][1]);
		std::cout << std::endl;
	}

	// The call of before: no level while the first occlusion query waits for its result (two frames), then a tenth of
	// the full level more each frame, to the full level
	const std::vector<uint> &reference = levels[0][0];
	const uint full = reference.back();
	EXPECT_GT(full, 200u) << "the flare is not drawn at full intensity: " << flareLevels(reference);
	uint firstLit = numFrames;
	for (uint f = 0; f < numFrames && firstLit == numFrames; ++f)
		firstLit = reference[f] ? f : numFrames;
	EXPECT_EQ(firstLit, (uint)CFlareModel::OcclusionTestFrameDelay) << flareLevels(reference);
	for (uint f = 1; f < numFrames; ++f)
	{
		EXPECT_GE(reference[f], reference[f - 1]) << "frame " << f << ": " << flareLevels(reference);
		// at most the time since the first result: a fade that integrates more than once a frame goes beyond it
		const double bound = (double)full * std::min(1.0, (double)(f + 1 - CFlareModel::OcclusionTestFrameDelay) * step) + 2.0;
		EXPECT_LE((double)reference[f], bound) << "frame " << f << ": " << flareLevels(reference);
	}
	ASSERT_LT(firstLit + 10, numFrames) << "the flare is lit too late to fade in within the frames: " << flareLevels(reference);
	EXPECT_EQ(reference[firstLit + 10], full) << "a fade of a second over frames of a tenth: " << flareLevels(reference);
	// With the flares alone the flare fades in as with every kind, in every context: the frames of the two eyes and the
	// two renders of one context each integrate the fade once
	for (uint r = 1; r <= 3; ++r)
	{
		EXPECT_EQ(flareLevels(levels[r][0]), flareLevels(reference)) << runs[r].Name;
		if (runs[r].Frames != FlareOneView)
			EXPECT_EQ(flareLevels(levels[r][1]), flareLevels(reference)) << runs[r].Name << ", the second render";
	}
	// Without the flares it stays out of view
	for (uint f = 0; f < numFrames; ++f)
		EXPECT_EQ(levels[4][0][f], 0u) << runs[4].Name << ", frame " << f << ": " << flareLevels(levels[4][0]);
	// Left out, it stands still at nothing; named again it fades in from there, one frame's time at a time
	const std::vector<uint> &late = levels[5][0];
	for (uint f = 0; f < numFrames; ++f)
	{
		const uint leftOut = runs[5].LeftOut;
		const uint expected = f < leftOut ? 0u : reference[std::min(numFrames - 1, f - leftOut + firstLit)];
		EXPECT_EQ(late[f], expected) << runs[5].Name << ", frame " << f << ": " << flareLevels(late);
	}

	const std::vector<CLogCapture::CLine> lines = log.lines(logStart);
	const std::vector<std::string> problems = problemLines(lines);
	saveText(formatLog(lines), toString("%s_flare.txt", testDriverName(D)));
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " flare] " << problems[i] << std::endl;
	EXPECT_TRUE(problems.empty());
	for (uint r = 0; r < numRuns; ++r)
		scene->deleteInstance(flares[r]);
	log.detach();
#endif
}

// ***************************************************************************
// A flare whose occlusion results come frames late (IDriver::DiagnosticLateOcclusionQueries, as from a device that draws
// frames behind the program): it fades in with the time of the flares as one whose results come in time. Each result
// moves the fade by the time since the result before, the frames that waited for it included: the level holds while a
// result is late, and is on the time line of the fade when it comes

template <TTestDriver D>
void testFlareFadeLateResults(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	// the static material and vertex buffer of the flares, as testFlareFade
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "flareFadeLateResults");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	CLogCapture log;
	log.attach();
	CHiddenWindow window((int)s_Size, (int)s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CUserDriverScope scope;
	try
	{
		scope.Driver = UDriver::createDriver(0, userDriverType(D));
	}
	catch (const Exception &e)
	{
		GTEST_SKIP() << "the " << testDriverName(D) << " driver cannot be loaded: " << e.what();
	}
	UDriver *drv = scope.Driver;
	if (!drv)
		GTEST_SKIP() << "this build has no " << testDriverName(D) << " driver";
	IDriver *idrv = static_cast<CDriverUser *>(drv)->getDriver();
	if ((idrv->setDiagnostics(IDriver::DiagnosticLateOcclusionQueries) & IDriver::DiagnosticLateOcclusionQueries) == 0)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no occlusion results made late for tests";
	ASSERT_TRUE(drv->setDisplay(window.child(), UDriver::CMode((uint16)s_Size, (uint16)s_Size, 32, true), false, false))
	    << "the " << testDriverName(D) << " driver has no display in the hidden window";
	{
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)idrv->getWindowProc();
		if (proc)
			proc(idrv, (HWND)window.child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(s_Size, s_Size));
	}
	if (!idrv->supportOcclusionQuery())
		GTEST_SKIP() << "the driver has no occlusion queries, without which a flare is not drawn";
	const size_t logStart = log.size();
	scope.Scene = drv->createScene(false);
	UScene *scene = scope.Scene;
	scene->getCam().setPerspective(float(Pi / 3.0), 1.f, 0.1f, 50.f);
	scene->getCam().lookAt(CVector(0.f, -5.f, 0.f), CVector(0.f, 0.f, 0.f));
	CShapeBank *bank = static_cast<CSceneUser *>(scene)->getScene().getShapeBank();
	bank->add("nl_3d_driver_it_flare.shape", buildTestFlare());
	UInstance flare = scene->createInstance("nl_3d_driver_it_flare.shape");
	ASSERT_FALSE(flare.empty());

	// frames of a tenth of a second, the fade of the flare a second
	const uint numFrames = 32;
	const double step = 0.1;
	double time = 1.0;
	std::vector<uint> levels;
	CBitmap picture;
	for (uint f = 0; f < numFrames; ++f)
	{
		time += step;
		scene->animate(time);
		drv->clearBuffers(CRGBA::Black);
		scene->render();
		drv->getBuffer(picture);
		levels.push_back(pixelAt(picture, s_Size / 2, s_Size / 2).R);
		drv->swapBuffers();
	}
	std::cout << "  results " << (uint)IDriver::DiagnosticLateOcclusionFrames << " frames after their query: " << flareLevels(levels) << std::endl;

	const uint delay = CFlareModel::OcclusionTestFrameDelay;
	const uint full = levels.back();
	EXPECT_GT(full, 200u) << "the flare is not drawn at full intensity: " << flareLevels(levels);
	uint firstLit = numFrames;
	for (uint f = 0; f < numFrames && firstLit == numFrames; ++f)
		firstLit = levels[f] ? f : numFrames;
	// the results are late: the first comes after the frame the flare first reads one in
	EXPECT_GT(firstLit, delay) << "the results are not late: " << flareLevels(levels);
	for (uint f = 1; f < numFrames; ++f)
	{
		// the time of the fade at this frame, from the first frame a result could have come in
		const double onTimeLine = (double)full * std::min(1.0, (double)(f + 1 - std::min(f + 1, delay)) * step);
		EXPECT_GE(levels[f], levels[f - 1]) << "frame " << f << ": " << flareLevels(levels);
		EXPECT_LE((double)levels[f], onTimeLine + 2.0) << "frame " << f << ", beyond the time of the fade: " << flareLevels(levels);
		if (levels[f] != levels[f - 1])
			EXPECT_GE((double)levels[f], onTimeLine - 3.0) << "frame " << f << ", a result that moved the fade by less than the time since the result before: " << flareLevels(levels);
	}
	// full at the first result after a second of fade
	const uint fullBy = delay - 1 + (uint)(1.0 / step + 0.5) + (uint)IDriver::DiagnosticLateOcclusionFrames;
	ASSERT_LT(fullBy, numFrames);
	EXPECT_EQ(levels[fullBy], full) << "a fade of a second, with results " << (uint)IDriver::DiagnosticLateOcclusionFrames << " frames late: " << flareLevels(levels);

	const std::vector<std::string> problems = problemLines(log.lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " flare] " << problems[i] << std::endl;
	EXPECT_TRUE(problems.empty());
	scene->deleteInstance(flare);
	log.detach();
#endif
}

// ***************************************************************************
// The other vertex programs of the engine that the driver links with its pixel programs: the landscape and the
// vegetables (NeL vertex programs, translated by the driver) and the inserts of the GPU skinning (spliced into the
// driver's vertex program). The per-pixel lighting of the meshes is a NeL vertex program too, which the OpenGL 3
// driver does not take (supportPerPixelLighting); the water's programs come with pixel programs of their own. Their
// uniforms are left as they are: this is about compiling, linking and drawing, not about the picture.

} // namespace

namespace NL3D {
// the parts of the vegetable programs (vegetable_manager.cpp)
extern const char *NL3D_FastBendProgram;
extern const char *NL3D_BendProgramP0;
extern const char *NL3D_BendProgramP1;
extern const char *NL3D_LightedStartVegetableProgram;
extern const char *NL3D_UnlitVegetableProgram;
extern const char *NL3D_UnlitAlphaBlendVegetableProgram;
extern const char *NL3D_CommonEndVegetableProgram;
extern const char *NL3D_VegetableProgramFog;
}

namespace {

// The program of CVegetableManager, which keeps its class to itself: the same text and the same parameter indices as
// CVertexProgramVeget
class CTestVegetableProgram : public CVertexProgram
{
public:
	CTestVegetableProgram(uint vpType, bool fogEnabled)
	{
		CSource *source = new CSource();
		source->Profile = nelvp;
		source->DisplayName = "nelvp/Veget";
		std::string text;
		const bool lighted = vpType == NL3D_VEGETABLE_RDRPASS_LIGHTED || vpType == NL3D_VEGETABLE_RDRPASS_LIGHTED_2SIDED;
		if (lighted)
		{
			source->DisplayName += "/Bend";
			text = std::string(NL3D_BendProgramP0) + NL3D_BendProgramP1;
		}
		else
		{
			source->DisplayName += "/FastBend";
			text = NL3D_FastBendProgram;
		}
		switch (vpType)
		{
		case NL3D_VEGETABLE_RDRPASS_LIGHTED:
		case NL3D_VEGETABLE_RDRPASS_LIGHTED_2SIDED:
			source->DisplayName += "/Lighted";
			text += NL3D_LightedStartVegetableProgram;
			break;
		case NL3D_VEGETABLE_RDRPASS_UNLIT:
		case NL3D_VEGETABLE_RDRPASS_UNLIT_2SIDED:
			source->DisplayName += "/Unlit";
			text += NL3D_UnlitVegetableProgram;
			break;
		case NL3D_VEGETABLE_RDRPASS_UNLIT_2SIDED_ZSORT:
			source->DisplayName += "/UnlitAlphaBlend";
			text += NL3D_UnlitAlphaBlendVegetableProgram;
			break;
		}
		text += NL3D_CommonEndVegetableProgram;
		if (fogEnabled)
		{
			source->DisplayName += "/Fog";
			text += NL3D_VegetableProgramFog;
		}
		text += "\nEND\n";
		source->setSource(text);
		source->ParamIndices["modelViewProjection"] = 0;
		source->ParamIndices["fog"] = 6;
		source->ParamIndices["programConstants0"] = 8;
		source->ParamIndices["directionalLight"] = 9;
		source->ParamIndices["viewCenter"] = 10;
		source->ParamIndices["negInvTransDist"] = 11;
		source->ParamIndices["angleAxis"] = 16;
		source->ParamIndices["wind"] = 17;
		source->ParamIndices["cosCoeff0"] = 18;
		source->ParamIndices["cosCoeff1"] = 19;
		source->ParamIndices["cosCoeff2"] = 20;
		source->ParamIndices["quatConstants"] = 21;
		source->ParamIndices["piConstants"] = 22;
		source->ParamIndices["lutSize"] = 23;
		for (uint i = 0; i < NL3D_VEGETABLE_VP_LUT_SIZE; ++i)
			source->ParamIndices[toString("lut[%i]", i)] = 32 + i;
		addSource(source);
	}
};

/// A vertex program of the engine, for the driver test
struct CEngineProgram
{
	const char *Name;
	CSmartPtr<CVertexProgram> Program;
	bool Insert;
	CSmartPtr<CUniformBuffer> Bones; // the skeleton block of an insert
	CSmartPtr<CUniformBuffer> Morph; // the morph block of an insert that has one
};

/// A copy of a program of the engine: the same sources, compiled by the driver object that draws it
CVertexProgram *copyProgram(const CVertexProgram *program)
{
	CVertexProgram *copy = new CVertexProgram();
	for (size_t i = 0; i < program->getSourceNb(); ++i)
		copy->addSource(program->getSource(i));
	return copy;
}

/// The skeleton block of the skinning inserts with every bone the identity
CUniformBuffer *makeIdentityBones()
{
	CUniformBuffer *bones = new CUniformBuffer();
	bones->Format.Name = "NlSkeleton";
	bones->Format.push("bones", CUniformBufferFormat::FloatVec4, NL3D_GPU_SKIN_MAX_BONES * 3);
	bones->UsageHint = CUniformBuffer::StreamDraw;
	bones->lock();
	for (uint bone = 0; bone < NL3D_GPU_SKIN_MAX_BONES; ++bone)
	{
		bones->set(bones->Format.offset(0, bone * 3), 1.f, 0.f, 0.f, 0.f);
		bones->set(bones->Format.offset(0, bone * 3 + 1), 0.f, 1.f, 0.f, 0.f);
		bones->set(bones->Format.offset(0, bone * 3 + 2), 0.f, 0.f, 1.f, 0.f);
	}
	bones->unlock();
	return bones;
}

/// The morph block of the skinning insert of MRM meshes: no vertex morphs, the skeleton skins, the values are floats
/// (scales of 1)
CUniformBuffer *makeNoMorph()
{
	CUniformBuffer *morph = new CUniformBuffer();
	morph->Format.Name = "NlMorph";
	morph->Format.push("morphThreshold", CUniformBufferFormat::SInt, 1);
	morph->Format.push("morphAlpha", CUniformBufferFormat::Float, 1);
	morph->Format.push("useSkeleton", CUniformBufferFormat::SInt, 1);
	morph->Format.push("positionScale", CUniformBufferFormat::Float, 1);
	morph->Format.push("uvScale", CUniformBufferFormat::Float, 1);
	morph->Format.push("morphNormalScale", CUniformBufferFormat::Float, 1);
	morph->Format.push("morphWeightScale", CUniformBufferFormat::Float, 1);
	morph->UsageHint = CUniformBuffer::StreamDraw;
	morph->lock();
	morph->setSInt(morph->Format.offset(0), 0x7fffffff);
	morph->set(morph->Format.offset(1), 1.f);
	morph->setSInt(morph->Format.offset(2), 1);
	for (uint i = 3; i < 7; ++i)
		morph->set(morph->Format.offset(i), 1.f);
	morph->unlock();
	return morph;
}

/// Which skinning inserts makeEngineVertexPrograms gives
enum TEngineInserts
{
	NoInserts,
	EngineInserts, // the static programs and bone block of the engine, which one driver object at a time compiles (see runInOwnProcess)
	CopiedInserts // copies of them with blocks of their own (identity bones, no morph), which any driver object compiles
};

/** The vertex programs of the engine that a driver has: landscape and vegetables (NeL vertex programs), and the
 * skinning inserts as inserts says */
std::vector<CEngineProgram> makeEngineVertexPrograms(IDriver *drv, TEngineInserts inserts)
{
	std::vector<CEngineProgram> programs;
	if (drv->supportVertexProgram(IProgram::nelvp))
	{
		CEngineProgram p;
		p.Insert = false;
		p.Name = "landscape far 0";
		p.Program = new CVertexProgramLandscape(CLandscapeVBAllocator::Far0);
		programs.push_back(p);
		p.Name = "landscape far 1";
		p.Program = new CVertexProgramLandscape(CLandscapeVBAllocator::Far1);
		programs.push_back(p);
		p.Name = "landscape tile";
		p.Program = new CVertexProgramLandscape(CLandscapeVBAllocator::Tile);
		programs.push_back(p);
		p.Name = "landscape tile with lightmap";
		p.Program = new CVertexProgramLandscape(CLandscapeVBAllocator::Tile, true);
		programs.push_back(p);
		p.Name = "vegetable, lighted";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_LIGHTED, false);
		programs.push_back(p);
		p.Name = "vegetable, lighted, fog";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_LIGHTED, true);
		programs.push_back(p);
		p.Name = "vegetable, unlit";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_UNLIT, false);
		programs.push_back(p);
		p.Name = "vegetable, unlit, fog";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_UNLIT, true);
		programs.push_back(p);
		p.Name = "vegetable, unlit, blended";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_UNLIT_2SIDED_ZSORT, false);
		programs.push_back(p);
		p.Name = "vegetable, unlit, blended, fog";
		p.Program = new CTestVegetableProgram(NL3D_VEGETABLE_RDRPASS_UNLIT_2SIDED_ZSORT, true);
		programs.push_back(p);
	}
	if (inserts != NoInserts && drv->supportVertexProgram(IProgram::glsl3vi))
	{
		const bool copies = inserts == CopiedInserts;
		CEngineProgram p;
		p.Insert = true;
		p.Name = "GPU skinning insert";
		p.Program = copies ? copyProgram(getGPUSkinInsertVP()) : getGPUSkinInsertVP();
		p.Bones = copies ? makeIdentityBones() : getGPUSkinBoneUBO();
		if (copies)
			p.Morph = makeNoMorph();
		programs.push_back(p);
		p.Name = "GPU skinning insert, simple";
		p.Program = copies ? copyProgram(getGPUSkinSimpleInsertVP()) : getGPUSkinSimpleInsertVP();
		p.Morph = nullptr;
		programs.push_back(p);
	}
	return programs;
}

/** Draws each program with and without fog, with and without a clip plane, and checks that the driver says nothing
 * and draws each with the programs it is to draw with (its combined ones, or those of each material when perMaterial);
 * the pictures by program and pass in pictures when it is given */
void drawEngineVertexPrograms(IDriver *drv, CTestDriver *d, const std::string &driverName, const std::vector<CEngineProgram> &programs,
    bool perMaterial, std::map<std::string, CBitmap> *pictures)
{
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.8f, -0.8f, 0.8f, 0.8f, 0.f, 2, TestVertexNormal | TestVertexColor | TestVertexUV0 | TestVertexUV1);
	CSmartPtr<ITexture> texture = makeChecker(CRGBA(200, 120, 40), CRGBA::White);
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	mat.setTexture(0, texture);
	for (size_t i = 0; i < programs.size(); ++i)
	{
		const size_t logStart = d->log().size();
		IDriver::CProgramStats before;
		drv->getProgramStats(before);
		// with and without fog, with and without a clip plane: the variants the driver links them into
		for (uint pass = 0; pass < 4; ++pass)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			// a fog of its own, which the tests before did not set (the rectangle is 5 away, the fog a little more than half)
			drv->setupFog(2.f, 9.f, CRGBA(60, 90, 140));
			drv->setupFogMode(IDriver::FogLinear);
			drv->enableFog((pass & 1) != 0);
			if (pass & 2)
			{
				CPlane plane;
				plane.make(CVector::K, CVector::Null);
				drv->setClipPlane(0, plane);
				drv->enableClipPlane(0, true);
			}
			if (programs[i].Insert)
			{
				drv->bindUniformBuffer(UBBindingSkeleton, programs[i].Bones);
				if (programs[i].Morph)
					drv->bindUniformBuffer(UBBindingVertexProgram, programs[i].Morph);
			}
			EXPECT_TRUE(drv->activeVertexProgram(programs[i].Program)) << programs[i].Name;
			drawMesh(drv, vb, ib, mat);
			drv->activeVertexProgram(nullptr);
			if (programs[i].Morph)
				drv->bindUniformBuffer(UBBindingVertexProgram, nullptr);
			drv->enableClipPlane(0, false);
			drv->enableFog(false);
			CBitmap picture;
			endFrame(drv, picture);
			if (pictures)
			{
				(*pictures)[toString("%s_%u", programs[i].Name, pass)] = picture;
				std::string file = toString("%s_engine_%s_%u.tga", driverName.c_str(), programs[i].Name, pass);
				for (size_t k = 0; k < file.size(); ++k)
					if (file[k] == ' ' || file[k] == ',')
						file[k] = '_';
				savePicture(picture, file);
			}
		}
		const std::vector<std::string> problems = problemLines(d->log().lines(logStart));
		for (size_t k = 0; k < problems.size(); ++k)
			std::cout << "  [" << driverName << " " << programs[i].Name << "] " << problems[k] << std::endl;
		EXPECT_TRUE(problems.empty()) << programs[i].Name;
		IDriver::CProgramStats stats;
		if (drv->getProgramStats(stats))
		{
			EXPECT_EQ(stats.FailedDraws, before.FailedDraws) << programs[i].Name << ": " << formatProgramStats(stats);
			EXPECT_EQ(stats.UnlinkedDraws, before.UnlinkedDraws) << programs[i].Name << ": " << formatProgramStats(stats);
			if (perMaterial)
				EXPECT_EQ(stats.LinkedDraws, before.LinkedDraws) << programs[i].Name << ": " << formatProgramStats(stats);
			else
				EXPECT_EQ(stats.PerMaterialDraws, before.PerMaterialDraws) << programs[i].Name << ": " << formatProgramStats(stats);
			std::cout << "  " << programs[i].Name << ": " << (stats.LinkedDraws - before.LinkedDraws) << " linked draws, "
			          << (stats.SeparableDraws - before.SeparableDraws) << " separable, " << (stats.PerMaterialDraws - before.PerMaterialDraws)
			          << " per material" << std::endl;
		}
		else
		{
			std::cout << "  " << programs[i].Name << ": drawn" << std::endl;
		}
	}
}

template <TTestDriver D>
void testEngineVertexPrograms(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	// the skinning inserts are static programs of the engine (see runInOwnProcess)
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "engineVertexPrograms");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const std::vector<CEngineProgram> programs = makeEngineVertexPrograms(drv, EngineInserts);
	if (programs.empty())
		GTEST_SKIP() << "the driver has neither NeL vertex programs nor vertex program inserts";
	drawEngineVertexPrograms(drv, CDriverIT<D>::s_Driver, testDriverName(D), programs, false, nullptr);
#endif
}

// ***************************************************************************
// Multisampling

template <TTestDriver D>
void testAntiAlias(CDriverIT<D> &)
{
	if (D != TestDriverDirect3d)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver ignores GfxMode::AntiAlias: it makes no multisampled display";
	CTestDriver own;
	std::string skip, error;
	if (!own.open(D, s_Size, s_Size, skip, error, 4, 0))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << "a display with 4 samples: " << error;
	}
	IDriver *drv = own.driver();
	// a triangle with a slanted edge: with samples, its edge has pixels between the two colours
	CVertexBuffer vb;
	vb.setVertexFormat(CVertexBuffer::PositionFlag);
	vb.setBufferUsage(CVertexBuffer::Immutable, false);
	vb.setNumVertices(3);
	{
		CVertexBufferReadWrite vba;
		vb.lock(vba);
		vba.setVertexCoord(0, CVector(-0.9f, 0.f, -0.9f));
		vba.setVertexCoord(1, CVector(0.9f, 0.f, -0.7f));
		vba.setVertexCoord(2, CVector(-0.9f, 0.f, 0.9f));
	}
	CIndexBuffer ib;
	ib.setFormat(NL_DEFAULT_INDEX_BUFFER_FORMAT);
	ib.setBufferUsage(CIndexBuffer::Immutable, false);
	ib.setNumIndexes(3);
	{
		CIndexBufferReadWrite iba;
		ib.lock(iba);
		iba.setTri(0, 0, 1, 2);
	}
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	mat.setColor(CRGBA::White);
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		drv->clear2D(CRGBA::Black);
		drv->clearZBuffer();
		setupFrontView(drv, s_Size, s_Size);
		drawMesh(drv, vb, ib, mat);
		drv->getBuffer(picture);
		drv->swapBuffers();
	}
	savePicture(picture, toString("%s_antialias.tga", testDriverName(D)));
	uint between = 0;
	for (uint y = 0; y < s_Size; ++y)
	{
		for (uint x = 0; x < s_Size; ++x)
		{
			const CRGBA p = pixelAt(picture, x, y);
			if (p.R > 30 && p.R < 225)
				++between;
		}
	}
	uint white = 0;
	for (uint y = 0; y < s_Size; ++y)
		for (uint x = 0; x < s_Size; ++x)
			white += pixelAt(picture, x, y).R >= 225 ? 1 : 0;
	std::cout << "  " << between << " pixels between black and white on the edges, " << white << " white" << std::endl;
	// getBuffer locks the back buffer, which Direct3D 9 does not allow for a multisampled one (it is resolved by the
	// present): what comes back is up to the implementation (black on AMD, the samples of one pixel on NVIDIA)
	if (between == 0)
		GTEST_SKIP() << "a multisampled display opens, its frame cannot be read back with getBuffer to see its edges";
}

// ***************************************************************************
// The programs that the OpenGL 3 driver generates for each material: a reference of the same definition as its
// combined programs (IDriver::DiagnosticPerMaterialPrograms selects them for a display). The cases are drawn with them
// and compared with the combined programs and with legacy OpenGL, under the bounds of the combined programs: a change
// of the combined programs that is not made in the programs of each material fails here. What the programs of each
// material cannot draw as the combined ones do is a stated limit of the reference (perMaterialLimit), not compared.

/** Why the programs of each material cannot draw a case as the combined programs do, or null when they can. The
 *  programs of each material are those of the OpenGL 3 driver on a desktop context with separable programs: OpenGL
 *  ES has none (they are separable GLSL 3.30 programs), and a context without separable programs draws with the
 *  combined ones whatever the diagnostics ask. */
const char *perMaterialLimit(const std::string &name)
{
	if (name.compare(0, 19, "GPU skinning insert") == 0)
		return "a vertex program insert is a function spliced into the combined vertex program, and no vertex program "
		       "of each material has it: the display draws it with that vertex program and the pixel program of each "
		       "material, which is what is compared";
	return nullptr;
}

/// A driver of its own that draws with the programs of each material
bool openPerMaterial(CTestDriver &own, std::string &skip, std::string &error)
{
	return own.open(TestDriverOpenGl3, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | IDriver::DiagnosticPerMaterialPrograms);
}

/// The program statistics of a driver that draws with the programs of each material: none of its draws failed
void checkPerMaterialStats(IDriver *drv)
{
	IDriver::CProgramStats stats;
	ASSERT_TRUE(drv->getProgramStats(stats));
	EXPECT_FALSE(stats.CombinedPrograms) << formatProgramStats(stats);
	EXPECT_GT(stats.PerMaterialDraws, 0u) << formatProgramStats(stats);
	EXPECT_EQ(stats.LinkedDraws, 0u) << formatProgramStats(stats);
	EXPECT_EQ(stats.FailedDraws, 0u) << formatProgramStats(stats);
}

template <TTestDriver D>
void testPerMaterialCases(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the programs of each material are the OpenGL 3 driver's (OpenGL ES has none: they are separable GLSL 3.30 programs)";
	std::string legacyReason, combinedReason;
	const bool legacy = casePictures(TestDriverOpenGl, legacyReason);
	const bool combined = casePictures(TestDriverOpenGl3, combinedReason);
	ASSERT_TRUE(combined) << combinedReason;
	if (!legacy)
		std::cout << "  not compared with legacy OpenGL: " << legacyReason << std::endl;
	CTestDriver own;
	std::string skip, error;
	if (!openPerMaterial(own, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = own.driver();
	std::stringstream report;
	CBitmap floor;
	renderMaterialCase(drv, s_MaterialCases[0], floor, false, false);
	for (uint c = 0; c < s_NumMaterialCases; ++c)
	{
		const CMaterialCase &mc = s_MaterialCases[c];
		const size_t logStart = own.log().size();
		CBitmap picture;
		renderMaterialCase(drv, mc, picture);
		savePicture(picture, toString("%s_per_material_case_%s.tga", testDriverName(D), mc.Name));
		const std::vector<std::string> problems = problemLines(own.log().lines(logStart));
		for (size_t i = 0; i < problems.size(); ++i)
			report << "  " << mc.Name << " log: " << problems[i] << "\n";
		EXPECT_TRUE(problems.empty()) << mc.Name;
		EXPECT_GT(countDiffering(picture, floor, 8), 300u) << mc.Name << ": the sphere is not drawn";
		checkKnownPixels(mc, picture, "OpenGL3 per material");
		const char *limit = perMaterialLimit(mc.Name);
		if (limit)
		{
			report << "  " << mc.Name << ": a limit of the programs of each material, not compared (" << limit << ")\n";
			continue;
		}
		compareCase(TestDriverOpenGl3, mc, picture, s_CasePictures[TestDriverOpenGl3][mc.Name], "the combined programs", report);
		const char *difference = legacyDifference(TestDriverOpenGl3, mc.Name);
		if (legacy && !difference)
			compareCase(TestDriverOpenGl3, mc, picture, s_CasePictures[TestDriverOpenGl][mc.Name], testDriverName(TestDriverOpenGl), report);
	}
	std::cout << report.str();
	saveText(report.str(), toString("%s_per_material_cases.txt", testDriverName(D)));
	checkPerMaterialStats(drv);
}

template <TTestDriver D>
void testPerMaterialRawStart(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the programs of each material are the OpenGL 3 driver's";
	CTestDriver own;
	std::string skip, error;
	if (!openPerMaterial(own, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	checkRawStart(own.driver(), "OpenGL3_per_material");
	checkPerMaterialStats(own.driver());
}

template <TTestDriver D>
void testPerMaterialClip(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the programs of each material are the OpenGL 3 driver's";
	std::map<std::string, CBitmap> combined, perMaterial;
	drawClipCases(CDriverIT<D>::s_Driver->driver(), testDriverName(D), &combined);
	CTestDriver own;
	std::string skip, error;
	if (!openPerMaterial(own, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	drawClipCases(own.driver(), "OpenGL3_per_material", &perMaterial);
	for (std::map<std::string, CBitmap>::const_iterator it = combined.begin(); it != combined.end(); ++it)
	{
		SCOPED_TRACE(it->first);
		ASSERT_TRUE(perMaterial.count(it->first) != 0);
		const int difference = differenceOverShare(it->second, perMaterial[it->first], 0.005);
		std::cout << "  clip " << it->first << ": the programs of each material differ from the combined ones by " << difference
		          << " (0.5 %), " << differenceOverShare(it->second, perMaterial[it->first], 0.0) << " at most" << std::endl;
		EXPECT_LE(difference, 2);
	}
	checkPerMaterialStats(own.driver());
	CDriverIT<D>::s_Driver->driver()->activate();
}

template <TTestDriver D>
void testPerMaterialEngineVertexPrograms(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the programs of each material are the OpenGL 3 driver's";
	// each driver object compiles programs of its own, the skinning inserts as copies of the engine's. A limit of the
	// reference: an insert is a function spliced into the combined vertex program, which has no program of each
	// material; a display that draws with the programs of each material draws it with that vertex program and the
	// pixel program of each material (perMaterialLimit)
	IDriver *shared = CDriverIT<D>::s_Driver->driver();
	std::map<std::string, CBitmap> combined, perMaterial;
	drawEngineVertexPrograms(shared, CDriverIT<D>::s_Driver, testDriverName(D), makeEngineVertexPrograms(shared, CopiedInserts), false, &combined);
	CTestDriver own;
	std::string skip, error;
	if (!openPerMaterial(own, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	drawEngineVertexPrograms(own.driver(), &own, "OpenGL3 per material", makeEngineVertexPrograms(own.driver(), CopiedInserts), true, &perMaterial);
	std::cout << "  GPU skinning inserts: " << perMaterialLimit("GPU skinning insert") << std::endl;
	for (std::map<std::string, CBitmap>::const_iterator it = combined.begin(); it != combined.end(); ++it)
	{
		SCOPED_TRACE(it->first);
		ASSERT_TRUE(perMaterial.count(it->first) != 0);
		const int difference = differenceOverShare(it->second, perMaterial[it->first], 0.005);
		std::cout << "  " << it->first << ": the programs of each material differ from the combined ones by " << difference << " (0.5 %), "
		          << differenceOverShare(it->second, perMaterial[it->first], 0.0) << " at most" << std::endl;
		EXPECT_LE(difference, 2);
	}
	shared->activate();
}

// ***************************************************************************
// The lightmap factors of a material that stays the same object: the scene changes them for the light groups that it
// switches (CMeshBaseInstance::traverseAnimDetail), and the next draw of the material is lit by the factors it has then,
// with nothing else drawn in between. The material is drawn alone a few frames before (Direct3D records the states of
// the effect of a material that is drawn with the same parameters a few times). A LightMap material without a texture
// at stage 0 is drawn as with a white one.

struct CLightmapFactorCase
{
	const char *Name;
	int LightMaps;
	bool X2;
	bool Texture; // a texture at stage 0
};

const CLightmapFactorCase s_LightmapFactorCases[] = {
	{ "lightmaps_1", 1, false, true },
	{ "lightmaps_1_x2", 1, true, true },
	{ "lightmaps_2", 2, false, true },
	{ "lightmaps_2_x2", 2, true, true },
	{ "lightmaps_3", 3, false, true },
	{ "lightmaps_3_x2", 3, true, true },
	{ "lightmaps_4", 4, false, true },
	{ "lightmaps_4_x2", 4, true, true },
	{ "lightmaps_1_no_texture", 1, false, false },
	{ "lightmaps_2_x2_no_texture", 2, true, false },
};

/** The steps of a case, the factors of its lightmaps: all white; the last black; all white; the first black; the first
 * half and the last black (the one lightmap half); all white */
const uint s_NumLightmapFactorSteps = 6;

CRGBA lightmapStepFactor(uint step, int lightmap, int count)
{
	const CRGBA white(255, 255, 255), half(128, 110, 90);
	switch (step)
	{
	case 1: return lightmap == count - 1 ? CRGBA::Black : white;
	case 3: return lightmap == 0 ? CRGBA::Black : white;
	case 4:
		if (lightmap == 0)
			return half;
		return lightmap == count - 1 ? CRGBA::Black : white;
	default: return white;
	}
}

/// The factors of a step, a letter for each lightmap from the first: white, half or black
std::string lightmapStepName(uint step, int count)
{
	std::string name;
	for (int l = 0; l < count; ++l)
	{
		const CRGBA f = lightmapStepFactor(step, l, count);
		name += f == CRGBA::Black ? 'b' : (f == CRGBA(255, 255, 255) ? 'w' : 'h');
	}
	return name;
}

/// The material case of a lightmap factor case, for its bound against legacy OpenGL (caseBound)
CMaterialCase lightmapFactorMaterialCase(const CLightmapFactorCase &lc)
{
	const CMaterialCase mc = { lc.Name, TestVertexUV0 | TestVertexUV1, true, CMaterial::LightMap, 0, false, false, lc.Texture ? 1 : 0, 0, -1, false, 0, -1,
		false, false, lc.LightMaps, lc.X2, 0, false, 255 };
	return mc;
}

/// The pictures of every step of every case (by "<case>_<step>"), one material object for each case
void drawLightmapFactorCases(IDriver *drv, const std::string &driverName, std::map<std::string, CBitmap> &pictures)
{
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildSphere(vb, ib, 1.4f, 32, 16, TestVertexUV0 | TestVertexUV1);
	const CRGBA lightmapColors[4] = { CRGBA(200, 100, 50), CRGBA(40, 150, 40), CRGBA(30, 30, 160), CRGBA(90, 60, 20) };
	for (uint c = 0; c < sizeof(s_LightmapFactorCases) / sizeof(s_LightmapFactorCases[0]); ++c)
	{
		const CLightmapFactorCase &lc = s_LightmapFactorCases[c];
		std::vector<CSmartPtr<ITexture>> keep;
		CMaterial mat;
		mat.initUnlit();
		mat.setShader(CMaterial::LightMap);
		if (lc.Texture)
		{
			keep.push_back(makeChecker(CRGBA(250, 200, 150), CRGBA(120, 160, 220), 4));
			mat.setTexture(0, keep.back());
		}
		for (int l = 0; l < lc.LightMaps; ++l)
		{
			keep.push_back(makeChecker(lightmapColors[l], CRGBA(80, 80, 80), 2));
			mat.setLightMap((uint)l, keep.back());
		}
		mat.setLightMapMulx2(lc.X2);
		for (uint step = 0; step < s_NumLightmapFactorSteps; ++step)
		{
			for (int l = 0; l < lc.LightMaps; ++l)
				mat.setLightMapFactor((uint)l, lightmapStepFactor(step, l, lc.LightMaps));
			CBitmap picture;
			for (uint frame = 0; frame < (step == 0 ? 6u : 1u); ++frame)
			{
				beginFrame(drv);
				setupPerspectiveView(drv, s_Size, s_Size);
				for (uint i = 0; i < 8; ++i)
					drv->enableLight((uint8)i, false);
				drv->setLightMapDynamicLight(false, CLight());
				CMatrix model;
				model.identity();
				drv->setupModelMatrix(model);
				drv->activeVertexBuffer(vb);
				drv->activeIndexBuffer(ib);
				drv->renderTriangles(mat, 0, ib.getNumIndexes() / 3);
				endFrame(drv, picture);
			}
			pictures[toString("%s_%u", lc.Name, step)] = picture;
			savePicture(picture, toString("%s_%s_%u.tga", driverName.c_str(), lc.Name, step));
		}
	}
}

/// The pictures of the lightmap factor cases by a driver of its own, kept for the tests of the other drivers
std::map<std::string, CBitmap> s_LightmapFactorPictures[TestDriverCount];

bool lightmapFactorPictures(TTestDriver d, std::string &reason, uint32 diagnostics = IDriver::DiagnosticDebugOutput)
{
	if (!s_LightmapFactorPictures[d].empty())
		return true;
	if (!testDriverBuilt(d))
	{
		reason = toString("this build has no %s driver to compare with", testDriverName(d));
		return false;
	}
	CTestDriver own;
	std::string skip, error;
	if (!own.open(d, s_Size, s_Size, skip, error, -1, diagnostics))
	{
		reason = toString("the %s driver, to compare with, cannot draw here: %s", testDriverName(d), (skip.empty() ? error : skip).c_str());
		return false;
	}
	drawLightmapFactorCases(own.driver(), testDriverName(d), s_LightmapFactorPictures[d]);
	return true;
}

/** Checks the pictures of the lightmap factor cases of a driver: a step with the factors of the first is drawn as the
 * first, a step with other factors otherwise; and each step as by the reference, under the bound of the case */
void checkLightmapFactorPictures(TTestDriver d, std::map<std::string, CBitmap> &pictures, std::map<std::string, CBitmap> *reference,
    const char *with, std::stringstream &report)
{
	for (uint c = 0; c < sizeof(s_LightmapFactorCases) / sizeof(s_LightmapFactorCases[0]); ++c)
	{
		const CLightmapFactorCase &lc = s_LightmapFactorCases[c];
		const CBitmap &first = pictures[toString("%s_0", lc.Name)];
		for (uint step = 0; step < s_NumLightmapFactorSteps; ++step)
		{
			const std::string name = toString("%s_%u", lc.Name, step);
			SCOPED_TRACE(name);
			const CBitmap &picture = pictures[name];
			bool sameFactors = true;
			for (int l = 0; l < lc.LightMaps; ++l)
				sameFactors = sameFactors && lightmapStepFactor(step, l, lc.LightMaps) == lightmapStepFactor(0, l, lc.LightMaps);
			const int fromFirst = differenceOverShare(picture, first, 0.0);
			report << toString("  %-26s step %u (%-3s): from the first step %3d", lc.Name, step, lightmapStepName(step, lc.LightMaps).c_str(), fromFirst);
			if (sameFactors)
				EXPECT_EQ(fromFirst, 0) << "the factors of the first step are drawn otherwise";
			else
				EXPECT_GT(countDiffering(picture, first, 8), 100u) << "other factors are drawn as the factors of the first step";
			if (reference)
			{
				double mean, share;
				compareBitmaps(picture, (*reference)[name], 24, mean, share);
				const CMaterialCase mc = lightmapFactorMaterialCase(lc);
				const CCaseBound bound = caseBound(d, mc);
				const int overShare = differenceOverShare(picture, (*reference)[name], bound.Share);
				report << toString(", with %s: mean %5.2f, largest %3d, over %.1f %% %3d (bound %3d)", with, mean,
				    differenceOverShare(picture, (*reference)[name], 0.0), bound.Share * 100.0, overShare, bound.Difference);
				EXPECT_LE(mean, bound.Mean) << "drawn otherwise than by " << with;
				EXPECT_LE(overShare, bound.Difference) << "drawn otherwise than by " << with;
			}
			report << "\n";
		}
	}
}

template <TTestDriver D>
void testLightmapFactors(CDriverIT<D> &)
{
	std::stringstream report;
	std::map<std::string, CBitmap> pictures;
	const size_t logStart = CDriverIT<D>::s_Driver->log().size();
	drawLightmapFactorCases(CDriverIT<D>::s_Driver->driver(), testDriverName(D), pictures);
	const std::vector<std::string> problems = problemLines(CDriverIT<D>::s_Driver->log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		report << "  log: " << problems[i] << "\n";
	EXPECT_TRUE(problems.empty());
	std::string reason;
	const bool legacy = D != TestDriverOpenGl && lightmapFactorPictures(TestDriverOpenGl, reason);
	if (D != TestDriverOpenGl && !legacy)
		report << "  not compared with legacy OpenGL: " << reason << "\n";
	checkLightmapFactorPictures(D, pictures, legacy ? &s_LightmapFactorPictures[TestDriverOpenGl] : nullptr, testDriverName(TestDriverOpenGl), report);
	if (D == TestDriverOpenGl3)
	{
		// the programs of each material, against the combined programs and legacy OpenGL
		std::map<std::string, CBitmap> perMaterial;
		CTestDriver own;
		std::string skip, error;
		if (openPerMaterial(own, skip, error))
		{
			drawLightmapFactorCases(own.driver(), "OpenGL3_per_material", perMaterial);
			report << " the programs of each material:\n";
			checkLightmapFactorPictures(D, perMaterial, &pictures, "the combined programs", report);
			if (legacy)
				checkLightmapFactorPictures(D, perMaterial, &s_LightmapFactorPictures[TestDriverOpenGl], testDriverName(TestDriverOpenGl), report);
			checkPerMaterialStats(own.driver());
			CDriverIT<D>::s_Driver->driver()->activate();
		}
		else
			ADD_FAILURE() << (skip.empty() ? error : skip);
	}
	std::cout << report.str();
	saveText(report.str(), toString("%s_lightmap_factors.txt", testDriverName(D)));
}

// ***************************************************************************
// Two driver objects of OpenGL drivers in a process: the release of one deletes the objects of its display in its own
// context, and leaves the context that was current before it, the other's, current again. The other draws on without
// making its context current itself, and says nothing.

/// The release of a driver of type first while a driver of type second is current; second draws without activate()
void checkReleaseKeepsContext(TTestDriver first, TTestDriver second)
{
	SCOPED_TRACE(toString("%s released while %s is current", testDriverName(first), testDriverName(second)));
	CTestDriver a, b;
	std::string skip, error;
	if (!a.open(first, s_Size, s_Size, skip, error) || !b.open(second, s_Size, s_Size, skip, error))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	IDriver *drv = b.driver();
	ASSERT_TRUE(drv->activate());
	const size_t logStart = b.log().size();
	const size_t debugStart = b.debugMessageCount();
	a.close();

	// an unlit rectangle of one colour in the middle, drawn without drv->activate()
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -0.5f, -0.5f, 0.5f, 0.5f, 0.f, 1, 0);
	CMaterial colour;
	colour.initUnlit();
	colour.setDoubleSided(true);
	colour.setColor(CRGBA(220, 20, 20));
	CBitmap picture;
	beginFrame(drv);
	setupFrontView(drv, s_Size, s_Size);
	drawMesh(drv, vb, ib, colour);
	endFrame(drv, picture);
	ASSERT_EQ(picture.getWidth(), s_Size);
	const CRGBA middle = pixelAt(picture, s_Size / 2, s_Size / 2);
	const CRGBA corner = pixelAt(picture, 4, 4);
	EXPECT_TRUE(nearColor(middle, CRGBA(220, 20, 20), 3)) << "the middle is " << middle.toString();
	EXPECT_TRUE(nearColor(corner, s_Background, 3)) << "the corner is " << corner.toString();
	const std::vector<std::string> problems = problemLines(b.log().lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		ADD_FAILURE() << "log: " << problems[i];
	const std::vector<CGlDebugMessage> messages = b.debugMessages(debugStart);
	for (size_t i = 0; i < messages.size(); ++i)
		ADD_FAILURE() << "GL debug: " << messages[i].Text;
}

template <TTestDriver D>
void testReleaseKeepsContext(CDriverIT<D> &)
{
	if (D == TestDriverDirect3d)
		GTEST_SKIP() << "the Direct3D driver has no context current on a thread";
	checkReleaseKeepsContext(D, D);
	// one of each: legacy OpenGL and OpenGL 3, both ways
	if (D == TestDriverOpenGl3)
	{
		checkReleaseKeepsContext(TestDriverOpenGl, TestDriverOpenGl3);
		checkReleaseKeepsContext(TestDriverOpenGl3, TestDriverOpenGl);
	}
}

// ***************************************************************************
// The paths of a lesser context, simulated through the diagnostics of the driver: where the context still has a way
// to draw, the driver says once that it takes it and draws; where it has none, the display is refused with one warning.

/** The lines of a log of a type that hold a text; without a text, the lines of the type but the extensions the drivers
 * look for and do without (see problemLines) */
uint countLines(const std::vector<CLogCapture::CLine> &lines, CLog::TLogType type, const char *text)
{
	uint count = 0;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].Type != type)
			continue;
		if (text)
			count += lines[i].Text.find(text) != std::string::npos ? 1 : 0;
		else
			count += problemLines(std::vector<CLogCapture::CLine>(1, lines[i])).empty() ? 0 : 1;
	}
	return count;
}

template <TTestDriver D>
void testLesserContexts(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no programs of its own";
	struct CLesser
	{
		const char *Name;
		uint32 Diagnostics;
		bool Refused; // the context has nothing to draw with
		const char *Warning; // the one warning that says what the driver draws with instead
	};
	const bool es = D == TestDriverOpenGlEs3;
	const CLesser cases[] = {
		{ "a combined vertex program fails", IDriver::DiagnosticFailCombinedVertexProgram, es, es ? nullptr : "programs it generates for each material instead" },
		{ "a linked pair fails", IDriver::DiagnosticFailLinkedProgram, es, es ? nullptr : "separable combined programs instead" },
		{ "no separable programs", IDriver::DiagnosticNoSeparablePrograms, false, nullptr },
		{ "no separable programs, a combined vertex program fails", IDriver::DiagnosticNoSeparablePrograms | IDriver::DiagnosticFailCombinedVertexProgram, true, nullptr },
		{ "no separable programs, a linked pair fails", IDriver::DiagnosticNoSeparablePrograms | IDriver::DiagnosticFailLinkedProgram, true, nullptr },
	};
	// The programs that a lesser context draws with are held to the pictures of legacy OpenGL, as the combined ones
	// are (materialCases): a lit vertex colour, a lightmap and a texture
	const char *compared[3] = { "lit_vertex_color", "lightmap_1", "tex_modulate" };
	std::string referenceReason;
	const bool reference = casePictures(TestDriverOpenGl, referenceReason);
	if (!reference)
		std::cout << "  the cases are not compared with legacy OpenGL: " << referenceReason << std::endl;
	for (uint c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
	{
		const CLesser &lesser = cases[c];
		SCOPED_TRACE(lesser.Name);
		CTestDriver own;
		std::string skip, error;
		const bool opened = own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | lesser.Diagnostics);
		if (!skip.empty())
			GTEST_SKIP() << skip;
		const std::vector<CLogCapture::CLine> &startup = own.startupLog();
		std::cout << "  " << lesser.Name << ": display " << (opened ? "set" : "refused") << std::endl;
		EXPECT_EQ(countLines(startup, CLog::LOG_ASSERT, nullptr), 0u);
		EXPECT_EQ(countLines(startup, CLog::LOG_ERROR, nullptr), 0u);
		if (lesser.Refused)
		{
			EXPECT_FALSE(opened) << "the context has nothing to draw with, the display is to be refused";
			EXPECT_EQ(countLines(startup, CLog::LOG_WARNING, nullptr), 1u) << "one warning says why the display is refused:\n"
			                                                               << formatLog(startup);
			EXPECT_EQ(countLines(startup, CLog::LOG_WARNING, "The display is refused"), 1u);
			// and the report of the driver has it, with what the driver chose before it gave up
			CDriverReport refused;
			own.driver()->getDriverReport(refused);
			EXPECT_EQ(refused.DisplayState, CDriverReport::DisplayRefused);
			EXPECT_NE(refused.DisplayFailure.find("The display is refused"), std::string::npos) << refused.DisplayFailure;
			EXPECT_EQ(refused.DisplayFailure.find('\n'), std::string::npos) << "the one warning is the reason: " << refused.DisplayFailure;
			EXPECT_FALSE(refused.getValue("driver").empty());
			EXPECT_EQ(refused.find("bloom"), nullptr) << "a display that is refused gives nothing";
			// (an OpenGL ES context has no separable programs to begin with, and says "no" itself)
			if (lesser.Diagnostics & IDriver::DiagnosticNoSeparablePrograms)
				EXPECT_EQ(refused.getValue("separable_programs"), D == TestDriverOpenGlEs3 ? "no" : "not used");
			continue;
		}
		ASSERT_TRUE(opened) << error;
		{
			CDriverReport lesserReport;
			own.driver()->getDriverReport(lesserReport);
			EXPECT_EQ(lesserReport.DisplayState, CDriverReport::DisplayStarted);
			if (lesser.Diagnostics & IDriver::DiagnosticNoSeparablePrograms)
				EXPECT_EQ(lesserReport.getValue("separable_programs"), D == TestDriverOpenGlEs3 ? "no" : "not used");
			if (lesser.Diagnostics & IDriver::DiagnosticFailCombinedVertexProgram)
				EXPECT_EQ(lesserReport.getValue("material_programs"), "generated for each material");
			else
				EXPECT_EQ(lesserReport.getValue("material_programs"), "combined");
			if (lesser.Diagnostics & IDriver::DiagnosticFailLinkedProgram)
			{
				EXPECT_EQ(lesserReport.getValue("combined_program_linking"), "separable programs in a pipeline");
				// the warning is the reason of the choice
				ASSERT_NE(lesserReport.find("combined_program_linking"), nullptr);
				EXPECT_NE(lesserReport.find("combined_program_linking")->Reason.find(lesser.Warning), std::string::npos);
			}
		}
		EXPECT_EQ(countLines(startup, CLog::LOG_WARNING, nullptr), lesser.Warning ? 1u : 0u) << formatLog(startup);
		if (lesser.Warning)
			EXPECT_EQ(countLines(startup, CLog::LOG_WARNING, lesser.Warning), 1u) << "one warning says what the driver draws with";
		IDriver *drv = own.driver();
		const size_t drawStart = own.log().size();
		// a lit sphere in front of the floor, and the floor alone
		const CMaterialCase &lit = s_MaterialCases[2];
		EXPECT_STREQ(lit.Name, "lit_directional");
		CBitmap picture, floor;
		renderMaterialCase(drv, lit, picture);
		renderMaterialCase(drv, lit, floor, false, false);
		const std::vector<CLogCapture::CLine> drawn = own.log().lines(drawStart);
		EXPECT_EQ(countLines(drawn, CLog::LOG_WARNING, nullptr) + countLines(drawn, CLog::LOG_ERROR, nullptr), 0u) << "the draws say nothing";
		EXPECT_GT(countDiffering(picture, floor, 8), 300u) << "the sphere is not drawn";
		for (uint k = 0; reference && k < 3; ++k)
		{
			const CMaterialCase *mc = nullptr;
			for (uint m = 0; m < s_NumMaterialCases; ++m)
				if (std::string(s_MaterialCases[m].Name) == compared[k])
					mc = &s_MaterialCases[m];
			ASSERT_TRUE(mc != nullptr) << compared[k];
			CBitmap casePicture;
			renderMaterialCase(drv, *mc, casePicture);
			savePicture(casePicture, toString("%s_lesser_%u_%s.tga", testDriverName(D), c, mc->Name));
			std::stringstream report;
			compareCase(D, *mc, casePicture, s_CasePictures[TestDriverOpenGl][mc->Name], testDriverName(TestDriverOpenGl), report);
			std::cout << report.str();
		}
		IDriver::CProgramStats stats;
		ASSERT_TRUE(drv->getProgramStats(stats));
		EXPECT_EQ(stats.FailedDraws, 0u);
	}
}

// A display set again on the same driver object after a lesser or a refused one: what the first display chose for
// itself (no separable programs, no combined programs) is not the second one's, which draws with the combined programs.
/// The programs that a driver holds for its display after it drew a lit case (IDriver::CProgramStats::HeldPrograms)
uint32 drawnHeldPrograms(IDriver *drv)
{
	CBitmap picture;
	renderMaterialCase(drv, s_MaterialCases[2], picture);
	IDriver::CProgramStats stats;
	EXPECT_TRUE(drv->getProgramStats(stats));
	EXPECT_EQ(stats.FailedDraws, 0u) << formatProgramStats(stats);
	return stats.HeldPrograms;
}

template <TTestDriver D>
void testDisplayAgain(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no programs of its own";
	const uint32 firsts[2] = { IDriver::DiagnosticFailCombinedVertexProgram,
		IDriver::DiagnosticNoSeparablePrograms | IDriver::DiagnosticFailLinkedProgram };
	const char *names[2] = { "after a display without combined programs (refused on OpenGL ES)", "after a refused display" };
	for (uint c = 0; c < 2; ++c)
	{
		SCOPED_TRACE(names[c]);
		CTestDriver own;
		std::string skip, error;
		own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticDebugOutput | firsts[c]);
		if (!skip.empty())
			GTEST_SKIP() << skip;
		ASSERT_TRUE(own.driver() != nullptr) << error;
		ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput, error)) << error;
		IDriver *drv = own.driver();
		IDriver::CProgramStats stats;
		ASSERT_TRUE(drv->getProgramStats(stats));
		EXPECT_TRUE(stats.CombinedPrograms);
		EXPECT_TRUE(stats.LinkedPrograms);
		const CMaterialCase &lit = s_MaterialCases[2];
		CBitmap picture, floor;
		renderMaterialCase(drv, lit, picture);
		renderMaterialCase(drv, lit, floor, false, false);
		EXPECT_GT(countDiffering(picture, floor, 8), 300u) << "the sphere is not drawn";
		ASSERT_TRUE(drv->getProgramStats(stats));
		EXPECT_EQ(stats.FailedDraws, 0u);
		EXPECT_EQ(stats.PerMaterialDraws, 0u);
		EXPECT_GT(stats.LinkedDraws, 0u);
		if (D == TestDriverOpenGl3)
		{
			// the desktop context has its separable programs again: a vertex program with a GLSL 3.30 source only
			NLMISC::CSmartPtr<CVertexProgram> separable = new CVertexProgram();
			IProgram::CSource *source = new IProgram::CSource();
			source->Profile = IProgram::glsl330v;
			source->DisplayName = "test vertex program with a separable source only";
			source->Features.NoUniforms = true;
			source->setSource("#version 330\nlayout(location = 0) in vec4 vposition;\nout gl_PerVertex\n{\n\tvec4 gl_Position;\n};\n"
			                  "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
			separable->addSource(source);
			EXPECT_TRUE(drv->activeVertexProgram(separable)) << "the display has no separable programs";
			drv->activeVertexProgram(nullptr);
		}
	}

	// The programs of a display go with it: after a display with every variant of the combined programs, and on
	// OpenGL 3 one with the programs of each material, the display of the first holds the programs it held, as many
	// each time it is set again
	CTestDriver own;
	std::string skip, error;
	own.open(D, s_Size, s_Size, skip, error);
	if (!skip.empty())
		GTEST_SKIP() << skip;
	ASSERT_TRUE(own.driver() != nullptr) << error;
	const uint32 held = drawnHeldPrograms(own.driver());
	std::cout << "  the display holds " << held << " programs" << std::endl;
	EXPECT_GT(held, 0u);
	ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput | IDriver::DiagnosticAllPrograms, error)) << error;
	const uint32 all = drawnHeldPrograms(own.driver());
	std::cout << "  with every variant of the combined programs: " << all << std::endl;
	// an OpenGL ES context has linked programs only: where it clips in its pixel programs, it uses all of them
	IDriver::CProgramStats stats;
	ASSERT_TRUE(own.driver()->getProgramStats(stats));
	if (D == TestDriverOpenGl3 || !stats.PixelClipPlanes)
		EXPECT_GT(all, held) << "every variant of the combined programs, more than the display uses";
	else
		EXPECT_EQ(all, held) << "every variant of the combined programs of an OpenGL ES context that clips in its pixel programs, all of which it uses";
	if (D == TestDriverOpenGl3)
	{
		ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput | IDriver::DiagnosticPerMaterialPrograms, error)) << error;
		const uint32 perMaterial = drawnHeldPrograms(own.driver());
		std::cout << "  with the programs of each material: " << perMaterial << std::endl;
		EXPECT_LT(perMaterial, held) << "the display with the programs of each material holds combined programs";
	}
	for (uint again = 0; again < 2; ++again)
	{
		ASSERT_TRUE(own.displayAgain(IDriver::DiagnosticDebugOutput, error)) << error;
		const uint32 heldAgain = drawnHeldPrograms(own.driver());
		std::cout << "  the first display again: " << heldAgain << std::endl;
		EXPECT_EQ(heldAgain, held) << "the display holds programs of the displays before it";
	}
}

// A pair of programs of the user that cannot be linked, one of them of a linked profile, which has no separable form:
// it is not drawn (the pipeline would draw with the stage the draw before left there), the driver counts the draws
// as failed and says once why
template <TTestDriver D>
void testUnlinkablePair(CDriverIT<D> &fixture)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no programs of its own";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	NLMISC::CSmartPtr<CVertexProgram> vp = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esv;
		source->DisplayName = "test vertex program of a linked profile";
		source->Features.NoUniforms = true;
		source->setSource("#version 300 es\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\n"
		                  "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp->addSource(source);
	}
	NLMISC::CSmartPtr<CPixelProgram> pp = new CPixelProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Features.NoUniforms = true;
		if (D == TestDriverOpenGlEs3)
		{
			// the pixel program reads a varying that the vertex program does not write: the linker of OpenGL ES
			// refuses the pair (the desktop linkers of some drivers take it)
			source->Profile = IProgram::glsl300esf;
			source->DisplayName = "test pixel program that reads what the vertex program does not write";
			source->setSource("#version 300 es\nprecision highp float;\nin vec4 vMissing;\nout vec4 fragColor;\n"
			                  "void main()\n{\n\tfragColor = vMissing;\n}\n");
		}
		else
		{
			// a pixel program without an OpenGL ES 3.00 source: the pair has nothing to link
			source->Profile = IProgram::glsl330f;
			source->DisplayName = "test pixel program without a source to link";
			source->setSource("#version 330\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(1.0, 0.0, 0.0, 1.0);\n}\n");
		}
		pp->addSource(source);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	mat.setColor(CRGBA(0, 255, 0));
	IDriver::CProgramStats before, after;
	drv->getProgramStats(before);
	const size_t logStart = CDriverIT<D>::s_Driver->log().size();
	CBitmap cleared, picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		endFrame(drv, cleared);
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_TRUE(drv->activeVertexProgram(vp));
		EXPECT_TRUE(drv->activePixelProgram(pp));
		drawMesh(drv, vb, ib, mat);
		drv->activeVertexProgram(nullptr);
		drv->activePixelProgram(nullptr);
		endFrame(drv, picture);
	}
	drv->getProgramStats(after);
	const std::vector<CLogCapture::CLine> lines = CDriverIT<D>::s_Driver->log().lines(logStart);
	EXPECT_EQ(after.FailedDraws - before.FailedDraws, 2u) << "the two draws of the pair are not counted as failed";
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "are not drawn"), 1u) << "one warning says why the pair is not drawn";
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "drawn as separable"), 0u);
	if (D == TestDriverOpenGlEs3)
		EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "Linked program link failed"), 1u) << "the pair is linked again for each draw";
	EXPECT_EQ(countDiffering(picture, cleared, 0), 0u) << "something was drawn with the stages of the pipeline";
	// the failed draws are the ones the test made: the checks of the fixture count from after them
	fixture.m_StatsBefore.FailedDraws = after.FailedDraws;
}

// A pair of programs of the user with a linked and a separable source each, whose linked sources do not link (a uniform
// block of the same name has other members in each: std140 blocks are active whether they are read or not, and some
// linkers take varyings that do not match): on a context with separable programs the pair is drawn with its separable sources, with one
// warning that says so; the draws are counted as separable because not linkable.
template <TTestDriver D>
void testSeparableFallback(CDriverIT<D> &fixture)
{
	if (D != TestDriverOpenGl3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no separable programs to draw a pair with";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	NLMISC::CSmartPtr<CVertexProgram> vp = new CVertexProgram();
	{
		IProgram::CSource *linked = new IProgram::CSource();
		linked->Profile = IProgram::glsl300esv;
		linked->DisplayName = "test vertex program with both sources (linked)";
		linked->Features.NoUniforms = true;
		linked->setSource("#version 300 es\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\n"
		                  "layout(std140) uniform TestShape\n{\n\tvec4 testA;\n};\n"
		                  "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp->addSource(linked);
		IProgram::CSource *separable = new IProgram::CSource();
		separable->Profile = IProgram::glsl330v;
		separable->DisplayName = "test vertex program with both sources (separable)";
		separable->Features.NoUniforms = true;
		separable->setSource("#version 330\nlayout(location = 0) in vec4 vposition;\nout gl_PerVertex\n{\n\tvec4 gl_Position;\n};\n"
		                     "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp->addSource(separable);
	}
	NLMISC::CSmartPtr<CPixelProgram> pp = new CPixelProgram();
	{
		IProgram::CSource *linked = new IProgram::CSource();
		linked->Profile = IProgram::glsl300esf;
		linked->DisplayName = "test pixel program with both sources (linked, a uniform block of other members)";
		linked->Features.NoUniforms = true;
		linked->setSource("#version 300 es\nprecision highp float;\nlayout(std140) uniform TestShape\n{\n\tvec4 testA;\n\tvec4 testB;\n};\n"
		                  "out vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.0, 1.0, 0.0, 1.0);\n}\n");
		pp->addSource(linked);
		IProgram::CSource *separable = new IProgram::CSource();
		separable->Profile = IProgram::glsl330f;
		separable->DisplayName = "test pixel program with both sources (separable)";
		separable->Features.NoUniforms = true;
		separable->setSource("#version 330\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.0, 1.0, 0.0, 1.0);\n}\n");
		pp->addSource(separable);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	IDriver::CProgramStats before, after;
	drv->getProgramStats(before);
	const size_t logStart = CDriverIT<D>::s_Driver->log().size();
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		EXPECT_TRUE(drv->activeVertexProgram(vp));
		EXPECT_TRUE(drv->activePixelProgram(pp));
		drawMesh(drv, vb, ib, mat);
		drv->activeVertexProgram(nullptr);
		drv->activePixelProgram(nullptr);
		endFrame(drv, picture);
	}
	drv->getProgramStats(after);
	const std::vector<CLogCapture::CLine> lines = CDriverIT<D>::s_Driver->log().lines(logStart);
	EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(0, 255, 0), 3)) << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
	EXPECT_EQ(after.UnlinkedDraws - before.UnlinkedDraws, 2u) << "the draws of the pair are not drawn as separable programs";
	EXPECT_EQ(after.FailedDraws, before.FailedDraws);
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "drawn as separable programs"), 1u) << formatLog(lines);
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "are not drawn"), 0u) << formatLog(lines);
	// the draws as separable programs are the ones the test made: the checks of the fixture count from after them
	fixture.m_StatsBefore.UnlinkedDraws = after.UnlinkedDraws;
}

// A driver released while programs of the user that it linked are alive: the infos of the programs and of the linked
// programs go with the driver, the programs after it.
template <TTestDriver D>
void testReleaseWithLinkedPrograms(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no programs of its own";
	NLMISC::CSmartPtr<CVertexProgram> vp = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esv;
		source->DisplayName = "test vertex program linked with a pixel program of the user";
		source->Features.NoUniforms = true;
		source->setSource("#version 300 es\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\n"
		                  "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp->addSource(source);
	}
	NLMISC::CSmartPtr<CPixelProgram> pp = new CPixelProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esf;
		source->DisplayName = "test pixel program linked with a vertex program of the user and the combined one";
		source->Features.NoUniforms = true;
		source->setSource("#version 300 es\nprecision highp float;\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.0, 1.0, 0.0, 1.0);\n}\n");
		pp->addSource(source);
	}
	{
		CTestDriver own;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		IDriver *drv = own.driver();
		CVertexBuffer vb;
		CIndexBuffer ib;
		buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, 0);
		CMaterial mat;
		mat.initUnlit();
		// the pair (held by the info of the vertex program), then the pixel program with the combined vertex program
		// (held by the info of the pixel program)
		for (uint pass = 0; pass < 2; ++pass)
		{
			CBitmap picture;
			for (uint frame = 0; frame < 2; ++frame)
			{
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				if (pass == 0)
					EXPECT_TRUE(drv->activeVertexProgram(vp));
				EXPECT_TRUE(drv->activePixelProgram(pp));
				drawMesh(drv, vb, ib, mat);
				drv->activeVertexProgram(nullptr);
				drv->activePixelProgram(nullptr);
				endFrame(drv, picture);
			}
			EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(0, 255, 0), 3)) << "pass " << pass << ": "
			                                                                                      << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
		}
		IDriver::CProgramStats stats;
		ASSERT_TRUE(drv->getProgramStats(stats));
		EXPECT_EQ(stats.FailedDraws, 0u);
		// the driver goes while the programs are alive
		own.close();
	}
	vp = nullptr;
	pp = nullptr;
}

// The Direct3D driver without pixel shaders (a build with NL_DISABLE_HARDWARE_PIXEL_SHADER, simulated through the
// diagnostics of the driver): the lightmaps are drawn with the techniques of the effects that have no pixel shader, the
// texture environments with the fixed function stages, and are held to the pictures of legacy OpenGL; a cloud
// material, whose effect has a pixel shader, fails its draw with one warning. And the setting of the client that
// disables the texture shaders (DisableTextureShdr) leaves what the driver draws as it is.
template <TTestDriver D>
void testNoPixelShaders(CDriverIT<D> &)
{
	if (D != TestDriverDirect3d)
		GTEST_SKIP() << "the pixel shaders of the " << testDriverName(D) << " driver are not switched off";
	std::string referenceReason;
	const bool reference = casePictures(TestDriverOpenGl, referenceReason);
	if (!reference)
		GTEST_SKIP() << referenceReason;
	const char *compared[] = { "lightmap_1", "lightmap_3_x2", "tex_modulate", "tex2_add", "tex2_mad", "lit_directional", "user_color" };
	const uint comparedCount = sizeof(compared) / sizeof(compared[0]);
	for (uint pass = 0; pass < 2; ++pass)
	{
		const bool noPixelShaders = pass == 0;
		SCOPED_TRACE(noPixelShaders ? "without pixel shaders" : "with the texture shaders of the client disabled");
		CTestDriver own;
		own.DisableTextureShaders = !noPixelShaders;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error, -1, noPixelShaders ? IDriver::DiagnosticNoPixelShaders : 0))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		IDriver *drv = own.driver();
		EXPECT_EQ(countLines(own.startupLog(), CLog::LOG_WARNING, nullptr), 0u) << formatLog(own.startupLog());
		EXPECT_EQ(drv->supportCloudRenderSinglePass(), !noPixelShaders);
		EXPECT_EQ(drv->supportWaterShader(), !noPixelShaders);
		std::stringstream report;
		for (uint k = 0; k < comparedCount; ++k)
		{
			const CMaterialCase *mc = nullptr;
			for (uint m = 0; m < s_NumMaterialCases; ++m)
				if (std::string(s_MaterialCases[m].Name) == compared[k])
					mc = &s_MaterialCases[m];
			ASSERT_TRUE(mc != nullptr) << compared[k];
			CBitmap picture;
			renderMaterialCase(drv, *mc, picture);
			savePicture(picture, toString("%s_%s_%s.tga", testDriverName(D), noPixelShaders ? "no_ps" : "no_tex_shdr", mc->Name));
			// The techniques without a pixel shader light one lightmap a pass with the fixed function stages, which
			// have one texture factor, and add the passes: the sum of each pass is clamped to white apart, where
			// legacy OpenGL clamps the sum of the three lightmaps of its pass
			CCaseBound onePerPass = caseBound(D, *mc);
			onePerPass.Mean = 0.2;
			onePerPass.Difference = 12;
			compareCase(D, *mc, picture, s_CasePictures[TestDriverOpenGl][mc->Name], testDriverName(TestDriverOpenGl), report,
			    noPixelShaders && mc->LightMaps > 1 ? &onePerPass : nullptr);
			// the setting of the client changes nothing: the pictures are those of the driver of the test
			if (!noPixelShaders && s_CasePictures[D].count(mc->Name))
				EXPECT_EQ(countDiffering(picture, s_CasePictures[D][mc->Name], 0), 0u) << mc->Name << ": the setting of the client changed the picture";
		}
		std::cout << report.str();
		if (noPixelShaders)
		{
			// a cloud material: its effect is not there, the draw fails before it is asked for
			CVertexBuffer vb;
			CIndexBuffer ib;
			buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexUV0 | TestVertexUV1);
			CMaterial cloud;
			cloud.initUnlit();
			cloud.setShader(CMaterial::Cloud);
			cloud.setTexture(0, makeSolid(CRGBA::White));
			cloud.setTexture(1, makeSolid(CRGBA::White));
			const size_t logStart = own.log().size();
			CBitmap picture;
			for (uint frame = 0; frame < 2; ++frame)
			{
				beginFrame(drv);
				setupFrontView(drv, s_Size, s_Size);
				drawMesh(drv, vb, ib, cloud);
				endFrame(drv, picture);
			}
			const std::vector<CLogCapture::CLine> lines = own.log().lines(logStart);
			EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, nullptr), 1u) << formatLog(lines);
			EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "cloud shader"), 1u) << formatLog(lines);
		}
	}
}

// The lights of the device. A device that lights fewer lights at a time than the driver has slots (simulated through
// the diagnostics of the driver) has the slots after them neither enabled nor left enabled; a device that is reset
// is given the settings of its lights again, as it lost them.

/// Two frames of a lit rectangle that faces the lights, with what the frame sets up before the draw; the colour in
/// the middle of the second
template <typename TSetup>
CRGBA drawLitRect(IDriver *drv, CVertexBuffer &vb, CIndexBuffer &ib, CMaterial &mat, const TSetup &setup)
{
	CBitmap picture;
	for (uint frame = 0; frame < 2; ++frame)
	{
		beginFrame(drv);
		setupFrontView(drv, s_Size, s_Size);
		drv->setAmbientColor(CRGBA::Black);
		setup(drv);
		drawMesh(drv, vb, ib, mat);
		endFrame(drv, picture);
	}
	return pixelAt(picture, picture.getWidth() / 2, picture.getHeight() / 2);
}

struct CSetupTableLights
{
	uint Count;
	void operator()(IDriver *drv) const
	{
		const sint16 indices[5] = { 0, 1, 2, 3, 4 };
		const uint8 factors[5] = { 255, 255, 255, 255, 255 };
		drv->setLights(indices, factors, Count, 0, CRGBA::Black, false);
	}
};

struct CSetupNothing
{
	void operator()(IDriver *) const { }
};

template <TTestDriver D>
void testDeviceLights(CDriverIT<D> &)
{
	if (D != TestDriverDirect3d)
		GTEST_SKIP() << "the lights of the " << testDriverName(D) << " driver are the ones of its context, the test is of the device of the Direct3D driver";
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, TestVertexNormal);
	CMaterial mat;
	mat.initLighted();
	mat.setDiffuse(CRGBA::White);
	mat.setAmbient(CRGBA::Black);
	mat.setEmissive(CRGBA::Black);
	mat.setSpecular(CRGBA::Black);

	// five lights of the table on a device that lights three
	{
		CTestDriver own;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error, -1, IDriver::DiagnosticFewerLights))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		ASSERT_TRUE((own.diagnostics() & IDriver::DiagnosticFewerLights) != 0);
		IDriver *drv = own.driver();
		ASSERT_EQ(drv->getMaxLight(), 3u);
		drv->enableLightTableMode(true);
		drv->setLightTableSize(5);
		const uint8 step = 40;
		for (uint i = 0; i < 5; ++i)
		{
			CLight light;
			light.setupDirectional(CRGBA::Black, CRGBA(step, step, step), CRGBA::Black, CVector(0.f, 1.f, 0.f));
			drv->setLightTableEntry(i, light);
		}
		// five, then two: the slots of the device only, and none left enabled after them
		const uint counts[3] = { 5, 2, 5 };
		for (uint c = 0; c < 3; ++c)
		{
			CSetupTableLights setup;
			setup.Count = counts[c];
			const CRGBA middle = drawLitRect(drv, vb, ib, mat, setup);
			const uint8 lit = (uint8)(step * std::min(counts[c], 3u));
			EXPECT_TRUE(nearColor(middle, CRGBA(lit, lit, lit), 3)) << counts[c] << " lights: " << middle.toString() << ", the lights of the device give " << (uint)lit;
		}
		drv->enableLightTableMode(false);
	}

#ifdef NL_OS_WINDOWS
	// a light set up once, then the device reset to another size of its window
	{
		CTestDriver own;
		std::string skip, error;
		if (!own.open(D, s_Size, s_Size, skip, error))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			FAIL() << error;
		}
		IDriver *drv = own.driver();
		const HWND child = (HWND)own.window();
		ASSERT_TRUE(child != nullptr);
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)drv->getWindowProc();
		ASSERT_TRUE(proc != nullptr);
		const CRGBA colour(200, 120, 60);
		CLight light;
		light.setupDirectional(CRGBA::Black, colour, CRGBA::Black, CVector(0.f, 1.f, 0.f));
		drv->setLight(0, light);
		drv->enableLight(0, true);
		for (uint i = 1; i < 8; ++i)
			drv->enableLight((uint8)i, false);
		const CRGBA before = drawLitRect(drv, vb, ib, mat, CSetupNothing());
		EXPECT_TRUE(nearColor(before, colour, 3)) << before.toString();
		// the window of the test is never shown, its parent is hidden
		const int size = (int)s_Size + 32;
		ASSERT_TRUE(SetWindowPos(child, nullptr, 0, 0, size, size, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE);
		proc(drv, child, WM_SIZE, SIZE_RESTORED, MAKELPARAM(size, size));
		const CRGBA after = drawLitRect(drv, vb, ib, mat, CSetupNothing());
		EXPECT_TRUE(nearColor(after, before, 3)) << "after the reset of the device " << after.toString() << ", before it " << before.toString();
	}
#endif
}

// The #version line of a source of a linked profile, as the preprocessor allows it: spaces and tabs between the
// words, a comment after them that ends on the line. A desktop context that compiles the linked programs as GLSL 3.30
// takes each of these as OpenGL ES 3.00, and refuses a source whose #version line is another, with a warning.
template <TTestDriver D>
void testLinkedVersionLines(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no programs of its own";
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	const char *const versionLines[] = {
		"#version 300 es",
		"#version 300 es   ",
		"#version 300 es // a comment",
		"  #  version\t300\tes /* a comment */",
	};
	NLMISC::CSmartPtr<CPixelProgram> pp = new CPixelProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esf;
		source->DisplayName = "test pixel program in green";
		source->Features.NoUniforms = true;
		source->setSource("#version 300 es\nprecision highp float;\nout vec4 fragColor;\nvoid main()\n{\n\tfragColor = vec4(0.0, 1.0, 0.0, 1.0);\n}\n");
		pp->addSource(source);
	}
	CVertexBuffer vb;
	CIndexBuffer ib;
	buildRect(vb, ib, -1.f, -1.f, 1.f, 1.f, 0.f, 1, 0);
	CMaterial mat;
	mat.initUnlit();
	for (uint v = 0; v < sizeof(versionLines) / sizeof(versionLines[0]); ++v)
	{
		SCOPED_TRACE(versionLines[v]);
		NLMISC::CSmartPtr<CVertexProgram> vp = new CVertexProgram();
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esv;
		source->DisplayName = toString("test vertex program with the version line %u", v);
		source->Features.NoUniforms = true;
		source->setSource(std::string(versionLines[v]) + "\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\n"
		    + "void main()\n{\n\tgl_Position = vec4(vposition.xz * 0.5, 0.0, 1.0);\n}\n");
		vp->addSource(source);
		const size_t logStart = CDriverIT<D>::s_Driver->log().size();
		CBitmap picture;
		for (uint frame = 0; frame < 2; ++frame)
		{
			beginFrame(drv);
			setupFrontView(drv, s_Size, s_Size);
			EXPECT_TRUE(drv->activeVertexProgram(vp));
			EXPECT_TRUE(drv->activePixelProgram(pp));
			drawMesh(drv, vb, ib, mat);
			drv->activeVertexProgram(nullptr);
			drv->activePixelProgram(nullptr);
			endFrame(drv, picture);
		}
		EXPECT_TRUE(nearColor(pixelAt(picture, s_Size / 2, s_Size / 2), CRGBA(0, 255, 0), 3)) << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
		EXPECT_EQ(countLines(CDriverIT<D>::s_Driver->log().lines(logStart), CLog::LOG_WARNING, nullptr), 0u);
	}

	// another #version line: refused where the driver compiles the linked programs as GLSL 3.30
	CDriverReport driverReport;
	drv->getDriverReport(driverReport);
	const bool desktopGlsl = driverReport.getValue("linked_program_language") == "GLSL 3.30";
	if (!desktopGlsl)
	{
		std::cout << "  this context compiles the linked programs in its OpenGL ES shading language: the refusal of another #version line is not checked" << std::endl;
		return;
	}
	NLMISC::CSmartPtr<CVertexProgram> other = new CVertexProgram();
	{
		IProgram::CSource *source = new IProgram::CSource();
		source->Profile = IProgram::glsl300esv;
		source->DisplayName = "test vertex program of OpenGL ES 3.10";
		source->Features.NoUniforms = true;
		source->setSource("#version 310 es\nprecision highp float;\nlayout(location = 0) in vec4 vposition;\nvoid main()\n{\n\tgl_Position = vposition;\n}\n");
		other->addSource(source);
	}
	const size_t logStart = CDriverIT<D>::s_Driver->log().size();
	EXPECT_FALSE(drv->activeVertexProgram(other));
	drv->activeVertexProgram(nullptr);
	const std::vector<CLogCapture::CLine> lines = CDriverIT<D>::s_Driver->log().lines(logStart);
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, nullptr), 1u) << formatLog(lines);
	EXPECT_EQ(countLines(lines, CLog::LOG_WARNING, "has no '#version 300 es' line"), 1u) << formatLog(lines);
}

// ***************************************************************************
// Every variant of the driver's own programs compiles and links, without a warning

/** What the compilers of the drivers say of a shader they compiled that is not a warning, and is allowed in the
 * logs: nothing so far (AMD and NVIDIA say nothing of the programs that compile, ANGLE neither). */
bool allowedCompilerMessage(const std::string &line)
{
	(void)line;
	return false;
}

template <TTestDriver D>
void testProgramVariants(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver generates no programs of its own";
	CTestDriver own;
	std::string skip, error;
	const uint32 diagnostics = IDriver::DiagnosticDebugOutput | IDriver::DiagnosticAllPrograms | IDriver::DiagnosticProgramSources;
	if (!own.open(D, s_Size, s_Size, skip, error, -1, diagnostics))
	{
		if (!skip.empty())
			GTEST_SKIP() << skip;
		FAIL() << error;
	}
	ASSERT_EQ(own.diagnostics() & diagnostics, diagnostics) << "the driver does not build all its program variants on request";

	// the sources, one file each, for a reference compiler (glslangValidator) to check them as well
	const std::vector<CLogCapture::CLine> &lines = own.startupLog();
	std::string sourceName, sourceText, compileMessages, list;
	uint sources = 0;
	for (size_t i = 0; i <= lines.size(); ++i)
	{
		const std::string text = i < lines.size() ? lines[i].Text : std::string();
		const bool header = text.compare(0, 15, "GL3: source of ") == 0;
		size_t colon = std::string::npos;
		const bool sourceLine = !header && text.compare(0, 5, "GL3: ") == 0 && (colon = text.find(": ", 5)) != std::string::npos
		    && colon > 5 && text.find_first_not_of("0123456789", 5) == colon;
		if (!sourceName.empty() && (header || !sourceLine))
		{
			// the end of a source: a file named by its stage and its number, the list says which program it is
			const bool vertex = sourceName.compare(0, 2, "VP") == 0;
			const bool es = sourceText.find("#version 300 es") != std::string::npos;
			const std::string file = toString("%s_program_%03u.%s.%s", testDriverName(D), sources, es ? "es" : "gl", vertex ? "vert" : "frag");
			saveText(sourceText, file);
			list += file + "\t" + sourceName + "\n";
			++sources;
			sourceName.clear();
			sourceText.clear();
		}
		if (header)
		{
			sourceName = text.substr(15);
			continue;
		}
		if (!sourceName.empty() && sourceLine)
		{
			sourceText += text.substr(colon + 2) + "\n";
			continue;
		}
		if (i == lines.size())
			break;
		// what the compilers and linkers said of the programs that compiled
		if (lines[i].Type == CLog::LOG_INFO && text.compare(0, 7, "GL3:   ") == 0 && !allowedCompilerMessage(text))
			compileMessages += text + "\n";
	}
	saveText(list, toString("%s_programs.txt", testDriverName(D)));
	const std::vector<std::string> problems = problemLines(lines);
	std::cout << "  " << sources << " programs compiled, their sources are listed in " << testDriverName(D) << "_programs.txt" << std::endl;
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " variants] " << problems[i] << std::endl;
	EXPECT_GT(sources, 0u);
	EXPECT_TRUE(problems.empty()) << problems.size() << " lines of the log say that a program variant failed or fell back";
	EXPECT_TRUE(compileMessages.empty()) << "the compiler or the linker said this of programs that compiled:\n"
	                                     << compileMessages;
	IDriver::CProgramStats stats;
	if (own.driver()->getProgramStats(stats))
	{
		std::cout << "  programs: " << formatProgramStats(stats) << std::endl;
		EXPECT_TRUE(stats.CombinedPrograms);
	}
}

// ***************************************************************************
// IDriver::DiagnosticUniqueProgramSources: every shader text a driver compiles is the text it compiles without the
// option and a declaration after it that no other text has, of the same driver or of another one of the process, and
// the driver draws with them what it draws without the option. And the line of the log about what a display compiled
// and linked until its first buffer swap: once, with what was counted.

/// A shader text that a driver logged (IDriver::DiagnosticProgramSources)
struct CLoggedSource
{
	/// The stage and the name: VP 'name'
	std::string Name;
	/// Its lines, without the empty ones at its end
	std::vector<std::string> Lines;
};

/// The shader texts in the lines of a log, in the order they were compiled in
std::vector<CLoggedSource> loggedSources(const std::vector<CLogCapture::CLine> &lines)
{
	std::vector<CLoggedSource> sources;
	bool inSource = false;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		const std::string &text = lines[i].Text;
		if (text.compare(0, 15, "GL3: source of ") == 0)
		{
			// "GL3: source of VP 'name', 12 lines:"
			sources.push_back(CLoggedSource());
			const size_t end = text.rfind("', ");
			sources.back().Name = text.substr(15, end == std::string::npos ? std::string::npos : end + 1 - 15);
			inSource = true;
			continue;
		}
		// a line of the text: "GL3: 12: line"; the log leaves a space at the end of a line out
		size_t colon = std::string::npos;
		const bool sourceLine = inSource && text.compare(0, 5, "GL3: ") == 0 && (colon = text.find(':', 5)) != std::string::npos && colon > 5
		    && text.find_first_not_of("0123456789", 5) == colon;
		if (sourceLine)
			sources.back().Lines.push_back(colon + 2 <= text.size() ? text.substr(colon + 2) : std::string());
		else
			inSource = false;
	}
	for (size_t i = 0; i < sources.size(); ++i)
	{
		while (!sources[i].Lines.empty() && sources[i].Lines.back().empty())
			sources[i].Lines.pop_back();
	}
	return sources;
}

/// The lines of a shader text as one text, without its last line when asked
std::string joinSource(const CLoggedSource &source, bool withoutLast)
{
	std::string text;
	const size_t count = source.Lines.size() - (withoutLast && !source.Lines.empty() ? 1 : 0);
	for (size_t i = 0; i < count; ++i)
		text += source.Lines[i] + "\n";
	return text;
}

/// Whether a line is the declaration of the option: a constant integer whose name is made of hexadecimal numbers
bool isUniqueDeclaration(const std::string &line)
{
	const std::string start = "const int nlUniqueSource_";
	const std::string end = " = 0;";
	if (line.size() <= start.size() + end.size() || line.compare(0, start.size(), start) != 0
	    || line.compare(line.size() - end.size(), end.size(), end) != 0)
		return false;
	const std::string name = line.substr(start.size(), line.size() - start.size() - end.size());
	// (two underscores in a row are reserved in the shading languages)
	return name.find_first_not_of("0123456789abcdef_") == std::string::npos && name.find("__") == std::string::npos;
}

/// The number that stands before a text in a line ("33 shader texts"), -1 when the line has no number there
double numberBefore(const std::string &line, const char *text)
{
	const size_t at = line.find(text);
	if (at == std::string::npos)
		return -1.0;
	size_t start = at;
	while (start > 0 && ((line[start - 1] >= '0' && line[start - 1] <= '9') || line[start - 1] == '.'))
		--start;
	if (start == at)
		return -1.0;
	return atof(line.substr(start, at - start).c_str());
}

/// Opens a driver of a test for its shader texts; false when the test is to end (skipped or failed)
bool openForSources(CTestDriver &own, TTestDriver d, uint32 diagnostics, std::string &skip)
{
	std::string error;
	if (own.open(d, s_Size, s_Size, skip, error, -1, diagnostics))
		return true;
	if (skip.empty())
		ADD_FAILURE() << error;
	return false;
}

/// The test of IDriver::DiagnosticUniqueProgramSources runs only when this environment variable is 1. With the option the
/// graphics driver is handed shader texts it has never seen, which it compiles and keeps: each run of the test grows the
/// on-disk shader caches of the graphics drivers of the machine, which a run of the tests that nobody asked that of must
/// not do. The test of the Material Editor that starts the editor with --unique-program-sources reads the same variable.
const char *const s_UniqueProgramSourcesVariable = "NEL_TEST_UNIQUE_PROGRAM_SOURCES";

template <TTestDriver D>
void testUniqueProgramSources(CDriverIT<D> &)
{
	if (D != TestDriverOpenGl3 && D != TestDriverOpenGlEs3)
		GTEST_SKIP() << "the " << testDriverName(D) << " driver gives no shader texts to a compiler";
	const char *const asked = getenv(s_UniqueProgramSourcesVariable);
	if (!asked || strcmp(asked, "1") != 0)
		GTEST_SKIP() << s_UniqueProgramSourcesVariable << " is not 1: this test has the graphics driver compile shader texts it has never seen, "
		             << "and each run of it grows the on-disk shader caches of the graphics drivers of this machine. Set "
		             << s_UniqueProgramSourcesVariable << "=1 to run it";
	const uint32 sourcesOnly = IDriver::DiagnosticDebugOutput | IDriver::DiagnosticProgramSources;
	const uint32 unique = sourcesOnly | IDriver::DiagnosticUniqueProgramSources;
	const char *const summary = "GL3: Programs until the first buffer swap of the display";
	std::string skip;

	// the texts of a display without the option, and of the displays of two drivers with it, one after the other
	std::vector<CLoggedSource> plain, other;
	{
		CTestDriver own;
		if (!openForSources(own, D, sourcesOnly, skip))
		{
			if (!skip.empty())
				GTEST_SKIP() << skip;
			return;
		}
		plain = loggedSources(own.startupLog());
	}
	{
		CTestDriver own;
		ASSERT_TRUE(openForSources(own, D, unique, skip)) << skip;
		ASSERT_EQ(own.diagnostics() & unique, unique) << "the driver does not have the option";
		other = loggedSources(own.startupLog());
	}
	CTestDriver own;
	ASSERT_TRUE(openForSources(own, D, unique, skip)) << skip;
	const std::vector<CLoggedSource> sources = loggedSources(own.startupLog());
	ASSERT_GT(plain.size(), 0u) << "the driver logged no shader text";
	ASSERT_EQ(sources.size(), plain.size());
	ASSERT_EQ(other.size(), plain.size());
	std::set<std::string> declarations;
	for (size_t i = 0; i < plain.size(); ++i)
	{
		SCOPED_TRACE(plain[i].Name);
		ASSERT_EQ(sources[i].Name, plain[i].Name);
		ASSERT_EQ(other[i].Name, plain[i].Name);
		ASSERT_FALSE(sources[i].Lines.empty());
		ASSERT_FALSE(other[i].Lines.empty());
		// the text without the option, and one line after it
		EXPECT_EQ(joinSource(sources[i], true), joinSource(plain[i], false));
		EXPECT_EQ(joinSource(other[i], true), joinSource(plain[i], false));
		// which declares what no other text declares: the texts of the two drivers, equal without the option, differ
		EXPECT_TRUE(isUniqueDeclaration(sources[i].Lines.back())) << sources[i].Lines.back();
		EXPECT_TRUE(isUniqueDeclaration(other[i].Lines.back())) << other[i].Lines.back();
		EXPECT_TRUE(declarations.insert(sources[i].Lines.back()).second) << "declared twice: " << sources[i].Lines.back();
		EXPECT_TRUE(declarations.insert(other[i].Lines.back()).second) << "declared twice: " << other[i].Lines.back();
		EXPECT_NE(joinSource(sources[i], false), joinSource(other[i], false));
	}
	std::cout << "  " << plain.size() << " shader texts, the declaration of the first: " << sources[0].Lines.back() << std::endl;

	// the display draws the material cases as a display without the option does, and says nothing of them
	EXPECT_EQ(countLines(own.startupLog(), CLog::LOG_INFO, summary), 0u) << "the line about the programs comes with the first buffer swap";
	std::string reason;
	const bool compared = casePictures(D, reason);
	own.driver()->activate();
	const size_t logStart = own.log().size();
	// (the same programs on the same context: rounding at most)
	CCaseBound same;
	same.Mean = 0.25;
	same.Difference = 2;
	same.Share = 0.005;
	std::stringstream report;
	CBitmap floor;
	renderMaterialCase(own.driver(), s_MaterialCases[0], floor, false, false);
	for (uint c = 0; c < s_NumMaterialCases; ++c)
	{
		const CMaterialCase &mc = s_MaterialCases[c];
		CBitmap picture;
		renderMaterialCase(own.driver(), mc, picture);
		EXPECT_GT(countDiffering(picture, floor, 8), 300u) << mc.Name << ": the sphere is not drawn";
		checkKnownPixels(mc, picture, "with unique shader texts");
		if (compared)
			compareCase(D, mc, picture, s_CasePictures[D][mc.Name], "the display without the option", report, &same);
	}
	const std::vector<CLogCapture::CLine> drawn = own.log().lines(logStart);
	const std::vector<std::string> problems = problemLines(drawn);
	for (size_t i = 0; i < problems.size(); ++i)
		report << "  log: " << problems[i] << "\n";
	EXPECT_TRUE(problems.empty()) << problems.size() << " lines of the log say that something went wrong";
	saveText(report.str(), toString("%s_unique_sources_cases.txt", testDriverName(D)));
	if (!compared)
		std::cout << "  not compared with a display without the option: " << reason << std::endl;

	// one line about the programs of the display, at its first buffer swap of the many
	ASSERT_EQ(countLines(drawn, CLog::LOG_INFO, summary), 1u) << formatLog(drawn);
	std::string line;
	for (size_t i = 0; i < drawn.size(); ++i)
	{
		if (drawn[i].Text.find(summary) != std::string::npos)
			line = drawn[i].Text;
	}
	std::cout << "  " << line << std::endl;
	// every shader text of the display is a compile, and so is the shader a desktop context compiles to learn what
	// its OpenGL ES shaders have; the display links its combined programs or compiles them as separable ones
	const double compiled = numberBefore(line, " shader texts compiled in ");
	EXPECT_GE(compiled, (double)sources.size()) << line;
	EXPECT_LE(compiled, (double)sources.size() + 1.0) << line;
	const double stageLinks = numberBefore(line, " stages linked by themselves in ");
	const double pairLinks = numberBefore(line, " pairs linked in ");
	EXPECT_GE(stageLinks, 0.0) << line;
	EXPECT_GE(pairLinks, 0.0) << line;
	IDriver::CProgramStats stats;
	ASSERT_TRUE(own.driver()->getProgramStats(stats));
	if (stats.LinkedPrograms)
		EXPECT_GT(pairLinks, 0.0) << line;
	EXPECT_GT(numberBefore(line, " ms of the "), 0.0) << "the compiles and links took no time: " << line;
	EXPECT_GE(numberBefore(line, " ms since the setup of the display began"), numberBefore(line, " ms of the ")) << line;
	EXPECT_NE(line.find("the slowest was the "), std::string::npos) << line;
	EXPECT_NE(line.find("IDriver::DiagnosticUniqueProgramSources"), std::string::npos) << "the line does not say that the texts were unique: " << line;
}

// ***************************************************************************
// A multi LOD mesh in a scene: the level an instance draws and the passes it is drawn in

/// A quad of a metre centred at (x, 0, 0), facing the camera on the -y axis, made of as many triangles as asked (the
/// same two again and again): the levels of a test shape have the triangle counts a case needs, and side by side they
/// tell in the picture which level is drawn
CMeshGeom *lodQuadGeom(uint triangles, float x)
{
	CMesh::CMeshBuild build;
	build.VertexFlags = CVertexBuffer::PositionFlag;
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, 0.5f));
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, 0.5f));
	build.Faces.resize(triangles);
	const sint32 corners[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (uint f = 0; f < triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
			build.Faces[f].Corner[k].Vertex = corners[f % 2][k];
	}
	CMeshGeom *geom = new CMeshGeom();
	geom->build(build, 1);
	return geom;
}

/// A level of a test shape
struct SLodLevel
{
	uint Triangles;
	float DistMax;
	float BlendLength;
	uint8 Flags;
	/// Where its quad is: the first level on the left of the picture and the second on the right, or both in the middle
	float X;
};

const uint8 s_LodOpaque = CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::IsOpaque;
const uint8 s_LodBlendIn = CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn;
const uint8 s_LodBlendOut = CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;

/// A multi LOD mesh of these levels, with one unlit material seen from both sides
CMeshMultiLod *lodShape(const SLodLevel *levels, uint count)
{
	CMeshMultiLod::CMeshMultiLodBuild build;
	build.BaseMesh.Materials.resize(1);
	build.BaseMesh.Materials[0].initUnlit();
	build.BaseMesh.Materials[0].setColor(CRGBA(220, 120, 40));
	build.BaseMesh.Materials[0].setDoubleSided(true);
	build.LodMeshes.resize(count);
	for (uint l = 0; l < count; ++l)
	{
		build.LodMeshes[l].MeshGeom = lodQuadGeom(levels[l].Triangles, levels[l].X);
		build.LodMeshes[l].DistMax = levels[l].DistMax;
		build.LodMeshes[l].BlendLength = levels[l].BlendLength;
		build.LodMeshes[l].Flags = levels[l].Flags;
	}
	CMeshMultiLod *mesh = new CMeshMultiLod();
	mesh->build(build);
	return mesh;
}

/// A scene drawn by the driver of a test, with one instance of a multi LOD shape at the origin and the camera on the -y
/// axis looking at it, balanced as the main scene of the client is (the default group of the instance has no budget).
/// A failed assertion during its renders is a line of the log the test reads, not a report and the end of the program.
class CLodScene
{
public:
	CLodScene(IDriver *drv, CMeshMultiLod *shape)
	    : Instance(nullptr)
	    , m_Driver(drv)
	{
		CScene::registerBasics();
		m_Scene = new CScene(false);
		m_Scene->initDefaultRoots();
		m_Scene->setDriver(drv);
		m_Scene->setViewport(CViewport());
		m_Scene->initQuadGridClipManager();
		m_Scene->setShapeBank(&m_Bank);
		m_Scene->setPolygonBalancingMode(CScene::PolygonBalancingClamp);
		m_Camera = static_cast<CCamera *>(m_Scene->createModel(CameraId));
		m_Camera->setPerspective(float(Pi / 3.0), 1.f, 0.1f, 1000.f);
		m_Camera->setTransformMode(ITransformable::DirectMatrix);
		m_Scene->setCam(m_Camera);
		m_Bank.add("nl_3d_driver_it_lod.shape", shape);
		Instance = dynamic_cast<CMeshMultiLodInstance *>(m_Scene->createInstance("nl_3d_driver_it_lod.shape"));
		m_MsgBox = DefaultMsgBoxDisplayer;
		if (m_MsgBox)
			AssertLog->removeDisplayer(m_MsgBox);
		m_NoAssert = INelContext::getInstance().getNoAssert();
		INelContext::getInstance().setNoAssert(true);
	}
	~CLodScene()
	{
		INelContext::getInstance().setNoAssert(m_NoAssert);
		if (m_MsgBox)
			AssertLog->addDisplayer(m_MsgBox);
		if (Instance)
			m_Scene->deleteInstance(Instance);
		m_Scene->release();
		m_Scene->setDriver(nullptr);
		m_Scene->setCam(nullptr);
		delete m_Scene;
	}

	CScene &scene() { return *m_Scene; }

	/// The vertical field of view of the camera, in radians (a third of pi by default)
	void setFieldOfView(float radians) { m_Camera->setPerspective(radians, 1.f, 0.1f, 1000.f); }

	/// A frame with the camera at this distance from the instance, its picture read back when asked, and the number of
	/// triangles the render of the scene gave the driver when asked
	void frame(float distance, CBitmap *picture = nullptr, uint *triangles = nullptr)
	{
		CMatrix camera;
		camera.identity();
		camera.setPos(CVector(0.f, -distance, 0.f));
		m_Camera->setMatrix(camera);
		beginFrame(m_Driver);
		m_Scene->animate(m_Time);
		m_Time += 0.1;
		CPrimitiveProfile before, beforeOut;
		m_Driver->profileRenderedPrimitives(before, beforeOut);
		m_Scene->render();
		if (triangles)
		{
			CPrimitiveProfile after, afterOut;
			m_Driver->profileRenderedPrimitives(after, afterOut);
			*triangles = after.NTriangles - before.NTriangles;
		}
		if (picture)
			m_Driver->getBuffer(*picture);
		m_Driver->swapBuffers();
	}

	CMeshMultiLodInstance *Instance;

private:
	CShapeBank m_Bank;
	CScene *m_Scene;
	CCamera *m_Camera;
	IDriver *m_Driver;
	CMsgBoxDisplayer *m_MsgBox;
	bool m_NoAssert;
	double m_Time = 1.0;
};

/// The failed assertions among the lines of the log from this one on
uint assertionsSince(CLogCapture &log, size_t first)
{
	const std::vector<CLogCapture::CLine> lines = log.lines(first);
	uint count = 0;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].Type == CLog::LOG_ASSERT)
			++count;
	}
	return count;
}

/// The pixels of a picture besides the background, in its left and its right half
void countDrawn(const CBitmap &picture, uint &left, uint &right)
{
	left = right = 0;
	for (uint y = 0; y < s_Size; ++y)
	{
		for (uint x = 0; x < s_Size; ++x)
		{
			if (!nearColor(pixelAt(picture, x, y), s_Background, 3))
				(x < s_Size / 2 ? left : right) += 1;
		}
	}
}

/// An instance faded as makeInstanceTransparent of the client fades one with an opacity below 255: the transparent pass
/// alone, kept with the bypass of the LOD flags, and every material blending at that opacity (the diffuse alpha of a
/// lit material, the alpha of the color of an unlit one)
void fadeAsTheClient(CMeshMultiLodInstance *instance, uint8 opacity)
{
	instance->setOpacity(false);
	instance->setTransparency(true);
	instance->setBypassLODOpacityFlag(true);
	for (uint m = 0; m < instance->Materials.size(); ++m)
	{
		CMaterial &material = instance->Materials[m];
		material.setBlend(true);
		material.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);
		if (material.isLighted())
		{
			material.setOpacity(opacity);
		}
		else
		{
			CRGBA color = material.getColor();
			color.A = opacity;
			material.setColor(color);
		}
	}
}

// An instance whose opacity and transparency the user keeps (the bypass of the LOD flags) keeps them in every blend
// zone of a multi LOD mesh: faded as the client fades an instance, through the blend zone of a level that does not
// blend out and then that of a level that does, it stays out of the opaque pass and is drawn in each zone
template <TTestDriver D>
void testMultiLodKeptPasses(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	// the blend zone of the first level is 5 to 10 m, that of the second 15 to 20 m
	const SLodLevel levels[2] = {
		{ 4, 10.f, 5.f, (uint8)(s_LodBlendIn | s_LodOpaque), 0.f },
		{ 2, 20.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), 0.f },
	};
	struct SRun
	{
		const char *Name;
		float Distances[3];
		uint Count;
	};
	const SRun runs[] = {
		{ "the first level's blend zone, then the second's", { 8.f, 18.f }, 2 },
		{ "the first level's blend zone, none, then the second's", { 8.f, 12.f, 18.f }, 3 },
		{ "the second level's blend zone alone", { 18.f }, 1 },
		{ "no blend zone, then the second's", { 2.f, 18.f }, 2 },
	};
	for (const SRun &run : runs)
	{
		CLodScene scene(drv, lodShape(levels, 2));
		ASSERT_TRUE(scene.Instance != nullptr);
		fadeAsTheClient(scene.Instance, 160);
		for (uint i = 0; i < run.Count; ++i)
		{
			const float distance = run.Distances[i];
			const size_t first = log.size();
			CBitmap picture;
			scene.frame(distance, &picture);
			uint left, right;
			countDrawn(picture, left, right);
			std::cout << "  " << run.Name << ", camera at " << distance << " m: opaque " << (scene.Instance->isOpaque() ? 1 : 0) << ", transparent "
			          << (scene.Instance->isTransparent() ? 1 : 0) << ", " << left + right << " pixels drawn" << std::endl;
			EXPECT_FALSE(scene.Instance->isOpaque()) << run.Name << ", camera at " << distance << " m: a level put the instance in the opaque pass";
			EXPECT_TRUE(scene.Instance->isTransparent()) << run.Name << ", camera at " << distance << " m";
			EXPECT_EQ(assertionsSince(log, first), 0u) << run.Name << ", camera at " << distance << " m";
			// (the quad of a metre covers about 36 pixels at 18 m)
			EXPECT_GT(left + right, 20u) << run.Name << ", camera at " << distance << " m: the instance is not drawn";
		}
	}
}

/// A quad as lodQuadGeom, whose texture coordinates are on a white texel of the texture the coarse mesh manager has
/// without the file of a build (so that its alpha test keeps the pixels): a level drawn as a coarse mesh
CMeshGeom *lodCoarseQuadGeom(uint triangles, float x)
{
	CMesh::CMeshBuild build;
	build.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::TexCoord0Flag;
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, 0.5f));
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, 0.5f));
	build.Faces.resize(triangles);
	const sint32 corners[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	for (uint f = 0; f < triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
		{
			build.Faces[f].Corner[k].Vertex = corners[f % 2][k];
			build.Faces[f].Corner[k].Uvws[0] = CUVW(7.5f / 32.f, 3.5f / 32.f, 0.f);
		}
	}
	CMeshGeom *geom = new CMeshGeom();
	geom->build(build, 1);
	return geom;
}

// A faded instance whose far level is a coarse mesh (the coarse mesh manager draws one in the opaque pass alone, with
// its own material): the levels of a lamppost, a first level to 35 m that does not blend out, then a coarse level to
// 300 m that blends in and out over 15 m. Faded, the instance shows the coarse level in its blend zones alone, at the
// blend factor, and nothing of it between them, wherever the camera came from; not faded, it shows the coarse level
// over its whole range
template <TTestDriver D>
void testMultiLodFadedCoarseLevel(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	struct SStep
	{
		float Distance;
		bool First;
		bool CoarseFaded;
		bool CoarseNotFaded;
	};
	// the cross-fade of the two levels is 20 to 35 m, the blend out of the coarse level 285 to 300 m
	const SStep steps[] = {
		{ 10.f, true, false, false },
		{ 25.f, true, true, true },
		{ 34.f, true, true, true },
		{ 36.f, false, false, true },
		{ 100.f, false, false, true },
		{ 284.f, false, false, true },
		{ 286.f, false, true, true },
		{ 292.f, false, true, true },
		{ 299.f, false, true, true },
	};
	for (uint faded = 0; faded < 2; ++faded)
	{
		CMeshMultiLod::CMeshMultiLodBuild build;
		build.BaseMesh.Materials.resize(1);
		build.BaseMesh.Materials[0].initUnlit();
		build.BaseMesh.Materials[0].setColor(CRGBA(220, 120, 40));
		build.BaseMesh.Materials[0].setDoubleSided(true);
		build.LodMeshes.resize(2);
		build.LodMeshes[0].MeshGeom = lodQuadGeom(4, -0.7f);
		build.LodMeshes[0].DistMax = 35.f;
		build.LodMeshes[0].BlendLength = 0.f;
		build.LodMeshes[0].Flags = s_LodOpaque;
		build.LodMeshes[1].MeshGeom = lodCoarseQuadGeom(2, 0.7f);
		build.LodMeshes[1].DistMax = 300.f;
		build.LodMeshes[1].BlendLength = 15.f;
		build.LodMeshes[1].Flags = (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque | CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh);
		CMeshMultiLod *mesh = new CMeshMultiLod();
		mesh->build(build);
		CLodScene scene(drv, mesh);
		ASSERT_TRUE(scene.Instance != nullptr);
		if (faded)
			fadeAsTheClient(scene.Instance, 160);
		const char *name = faded ? "faded" : "not faded";
		// away from the instance and back again: what is drawn does not depend on where the camera came from
		for (uint way = 0; way < 2; ++way)
		{
			for (uint s = 0; s < sizeof(steps) / sizeof(steps[0]); ++s)
			{
				const SStep &step = steps[way == 0 ? s : sizeof(steps) / sizeof(steps[0]) - 1 - s];
				// the view is 6 m high at every distance
				scene.setFieldOfView(2.f * atanf(3.f / step.Distance));
				const size_t first = log.size();
				CBitmap picture;
				scene.frame(step.Distance);
				scene.frame(step.Distance, &picture);
				uint left, right;
				countDrawn(picture, left, right);
				std::cout << "  " << name << ", " << (way == 0 ? "away" : "back") << ", camera at " << step.Distance << " m: first level " << left
				          << " pixels, coarse level " << right << " pixels" << std::endl;
				EXPECT_EQ(assertionsSince(log, first), 0u) << name << ", camera at " << step.Distance << " m";
				EXPECT_EQ(left > 20u, step.First) << name << ", camera at " << step.Distance << " m: the first level, " << left << " pixels";
				const bool coarse = faded ? step.CoarseFaded : step.CoarseNotFaded;
				EXPECT_EQ(right > 20u, coarse) << name << ", camera at " << step.Distance << " m: the coarse level, " << right << " pixels";
			}
		}
	}
}

// A level that blends is drawn in the transparent pass alone. An instance kept in both passes (the bypass of the LOD
// flags), in the blend zone of its first level, is drawn as the same instance whose passes the LOD code sets: the
// opaque pass draws nothing of the blending level, also with the profile of the render. Kept in the opaque pass
// alone, it shows nothing of the level while it blends; outside the blend zone the opaque pass draws the level.
template <TTestDriver D>
void testMultiLodBlendingLevelPass(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	// the first level on the left, the second on the right; the blend zone of the first level is 5 to 10 m
	const SLodLevel levels[2] = {
		{ 4, 10.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), -0.7f },
		{ 2, 20.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), 0.7f },
	};
	enum TPasses
	{
		ByTheLodCode,
		KeptBoth,
		KeptBothProfiled,
		KeptOpaqueAlone
	};
	const char *names[] = { "passes set by the LOD code", "both passes kept", "both passes kept, the render profiled", "the opaque pass kept alone" };
	const float distances[] = { 7.5f, 2.f };
	for (float distance : distances)
	{
		CBitmap pictures[4];
		for (uint p = ByTheLodCode; p <= KeptOpaqueAlone; ++p)
		{
			CLodScene scene(drv, lodShape(levels, 2));
			ASSERT_TRUE(scene.Instance != nullptr);
			if (p != ByTheLodCode)
			{
				scene.Instance->setBypassLODOpacityFlag(true);
				scene.Instance->setOpacity(true);
				scene.Instance->setTransparency(p != KeptOpaqueAlone);
			}
			// (a first frame counts the faces of the instance)
			scene.frame(distance);
			if (p == KeptBothProfiled)
				scene.scene().profileNextRender();
			const size_t first = log.size();
			scene.frame(distance, &pictures[p]);
			uint left, right;
			countDrawn(pictures[p], left, right);
			std::cout << "  camera at " << distance << " m, " << names[p] << ": first level " << left << " pixels, second level " << right << " pixels" << std::endl;
			EXPECT_EQ(assertionsSince(log, first), 0u) << "camera at " << distance << " m, " << names[p];
			if (distance > 5.f)
			{
				// in the blend zone: both levels blend, in the transparent pass
				if (p == KeptOpaqueAlone)
				{
					EXPECT_EQ(left + right, 0u) << names[p] << ": something of a blending level is drawn in the opaque pass";
				}
				else
				{
					EXPECT_GT(left, 50u) << names[p] << ": the first level is not drawn";
					EXPECT_GT(right, 50u) << names[p] << ": the second level is not drawn";
				}
			}
			else
			{
				// the first level alone, which does not blend
				EXPECT_GT(left, 50u) << names[p] << ": the first level is not drawn";
				EXPECT_EQ(right, 0u) << names[p];
			}
		}
		EXPECT_EQ(countDiffering(pictures[KeptBoth], pictures[ByTheLodCode], 2), 0u) << "camera at " << distance << " m";
		EXPECT_EQ(countDiffering(pictures[KeptBothProfiled], pictures[ByTheLodCode], 2), 0u) << "camera at " << distance << " m";
		savePicture(pictures[KeptBoth], toString("%s_multi_lod_kept_both_%g.tga", testDriverName(D), distance));
	}
}

// A level whose triangle count does not fall with the distance (the next level has as many triangles or more) is
// drawn alone, without a blend, when the polygon count the load balancing gives it is at least what it asks: an
// instance scaled 2 as an instance group places one (it is given more faces), and an instance in a group whose budget
// no model reaches. With the budget of the game at scale 1, equal levels are drawn as before: the first in its range
// and its blend zone, the second beyond; and a first level with fewer triangles than the second is passed over: the
// second level is drawn over its range, near the camera blending out on its own line.
template <TTestDriver D>
void testMultiLodFlatCount(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	const uint8 blend = (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque);
	// the first level on the left, the second on the right; the blend zone of the first level is 5 to 10 m
	const SLodLevel equal[2] = { { 2, 10.f, 5.f, blend, -0.7f }, { 2, 20.f, 5.f, blend, 0.7f } };
	const SLodLevel rising[2] = { { 2, 10.f, 5.f, blend, -0.7f }, { 4, 20.f, 5.f, blend, 0.7f } };
	struct SCase
	{
		const char *Name;
		const SLodLevel *Levels;
		float Scale;
		bool Unbounded;
		float Distance;
		bool First;
		bool Blends;
	};
	const SCase cases[] = {
		{ "equal levels, scaled 2", equal, 2.f, false, 8.f, true, false },
		{ "equal levels, scaled 2", equal, 2.f, false, 16.f, true, false },
		{ "equal levels, a budget no model reaches", equal, 1.f, true, 4.f, true, false },
		{ "equal levels, a budget no model reaches", equal, 1.f, true, 15.f, true, false },
		{ "the second level with more triangles, a budget no model reaches", rising, 1.f, true, 4.f, true, false },
		{ "equal levels, scale 1", equal, 1.f, false, 4.f, true, false },
		{ "equal levels, scale 1", equal, 1.f, false, 8.f, true, false },
		{ "equal levels, scale 1", equal, 1.f, false, 12.f, false, false },
		{ "the second level with more triangles, scale 1", rising, 1.f, false, 4.f, false, true },
		{ "the second level with more triangles, scale 1", rising, 1.f, false, 8.f, false, false },
	};
	for (const SCase &c : cases)
	{
		CLodScene scene(drv, lodShape(c.Levels, 2));
		ASSERT_TRUE(scene.Instance != nullptr);
		if (c.Scale != 1.f)
			scene.Instance->setScale(CVector(c.Scale, c.Scale, c.Scale));
		if (c.Unbounded)
		{
			scene.scene().setPolygonBalancingMode(CScene::PolygonBalancingOn);
			scene.scene().setGroupLoadMaxPolygon("nl_3d_driver_it_lod_unbounded", 0x7fffffff);
			scene.Instance->setLoadBalancingGroup("nl_3d_driver_it_lod_unbounded");
		}
		const size_t first = log.size();
		CBitmap picture;
		scene.frame(c.Distance);
		scene.frame(c.Distance, &picture);
		uint left, right;
		countDrawn(picture, left, right);
		std::cout << "  " << c.Name << ", camera at " << c.Distance << " m: first level " << left << " pixels, second level " << right << " pixels, opaque "
		          << (scene.Instance->isOpaque() ? 1 : 0) << ", transparent " << (scene.Instance->isTransparent() ? 1 : 0) << std::endl;
		EXPECT_EQ(assertionsSince(log, first), 0u) << c.Name << ", camera at " << c.Distance << " m";
		if (c.First)
		{
			EXPECT_GT(left, 20u) << c.Name << ", camera at " << c.Distance << " m: the first level is not drawn";
			EXPECT_EQ(right, 0u) << c.Name << ", camera at " << c.Distance << " m: the second level is drawn";
		}
		else
		{
			EXPECT_EQ(left, 0u) << c.Name << ", camera at " << c.Distance << " m: the first level is drawn";
			EXPECT_GT(right, 20u) << c.Name << ", camera at " << c.Distance << " m: the second level is not drawn";
		}
		EXPECT_EQ(scene.Instance->isTransparent() != 0, c.Blends) << c.Name << ", camera at " << c.Distance << " m: a level blends, or none";
	}
}

// The triangle count a multi LOD shape asks for is never below zero. Its last level's count falls on past the end of
// its range and reaches zero further: an instance kept beyond that distance (no maximum distance of its own), alone in
// a group of the load balancing whose budget no model reaches, asks for no faces, whatever the budget, and is at its
// last level past the end of that level's blend zone, at a blend factor of 0. A last level that does not blend out is
// drawn there, alone; one that blends out is in the transparent pass at an alpha of 0, and is not drawn: the driver is
// given none of its triangles, and the profile of the render counts none. A count below zero made the group's total
// and ratio negative, and the first level was drawn.
template <TTestDriver D>
void testMultiLodCountBeyondLastLevel(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	// the first level on the left, the second on the right; the count of the second falls from 2 at 10 m to 1 at 20 m
	// (CMeshMultiLod::build halves the count of a last level whose mesh has as many triangles at both ends), and would
	// reach zero at 30 m
	const SLodLevel stays[2] = {
		{ 4, 10.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), -0.7f },
		{ 2, 20.f, 5.f, (uint8)(s_LodBlendIn | s_LodOpaque), 0.7f },
	};
	const SLodLevel fades[2] = {
		{ 4, 10.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), -0.7f },
		{ 2, 20.f, 5.f, (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque), 0.7f },
	};
	const float distances[] = { 40.f, 100.f };
	for (float distance : distances)
	{
		CLodScene scene(drv, lodShape(stays, 2));
		ASSERT_TRUE(scene.Instance != nullptr);
		EXPECT_GE(scene.Instance->getNumTriangles(distance), 0.f) << "camera at " << distance << " m";
		scene.setFieldOfView(0.1f);
		scene.scene().setPolygonBalancingMode(CScene::PolygonBalancingOn);
		scene.scene().setGroupLoadMaxPolygon("nl_3d_driver_it_lod_beyond", 0x7fffffff);
		scene.Instance->setLoadBalancingGroup("nl_3d_driver_it_lod_beyond");
		scene.Instance->setDistMax(-1.f);
		const size_t first = log.size();
		CBitmap picture;
		scene.frame(distance);
		scene.frame(distance, &picture);
		uint left, right;
		countDrawn(picture, left, right);
		const float asked = scene.scene().getGroupNbFaceAsked("nl_3d_driver_it_lod_beyond");
		std::cout << "  last level without blend out, camera at " << distance << " m: the group asks for " << asked << " faces; first level " << left
		          << " pixels, second level " << right << " pixels" << std::endl;
		EXPECT_EQ(asked, 0.f) << "camera at " << distance << " m";
		EXPECT_EQ(assertionsSince(log, first), 0u) << "camera at " << distance << " m";
		EXPECT_EQ(left, 0u) << "camera at " << distance << " m: the first level is drawn";
		EXPECT_GT(right, 20u) << "camera at " << distance << " m: the last level is not drawn";
		EXPECT_TRUE(scene.Instance->isOpaque()) << "camera at " << distance << " m";
		EXPECT_FALSE(scene.Instance->isTransparent()) << "camera at " << distance << " m: the last level blends";
	}
	for (float distance : distances)
	{
		CLodScene scene(drv, lodShape(fades, 2));
		ASSERT_TRUE(scene.Instance != nullptr);
		scene.setFieldOfView(0.1f);
		scene.scene().setPolygonBalancingMode(CScene::PolygonBalancingOn);
		scene.scene().setGroupLoadMaxPolygon("nl_3d_driver_it_lod_beyond", 0x7fffffff);
		scene.Instance->setLoadBalancingGroup("nl_3d_driver_it_lod_beyond");
		scene.Instance->setDistMax(-1.f);
		const size_t first = log.size();
		CBitmap picture;
		scene.frame(distance);
		scene.scene().profileNextRender();
		uint triangles = 0;
		scene.frame(distance, &picture, &triangles);
		uint left, right;
		countDrawn(picture, left, right);
		const float asked = scene.scene().getGroupNbFaceAsked("nl_3d_driver_it_lod_beyond");
		const uint profiled = scene.scene().BenchRes.NumMeshTriRdrNormal + scene.scene().BenchRes.NumMeshTriRdrBlock
		    + scene.scene().BenchRes.NumMeshTriRdrBlockWithVBHeap;
		std::cout << "  last level blending out, camera at " << distance << " m: the group asks for " << asked << " faces; first level " << left
		          << " pixels, second level " << right << " pixels; " << triangles << " triangles given to the driver, " << profiled << " in the profile"
		          << std::endl;
		EXPECT_EQ(asked, 0.f) << "camera at " << distance << " m";
		EXPECT_EQ(assertionsSince(log, first), 0u) << "camera at " << distance << " m";
		EXPECT_EQ(left, 0u) << "camera at " << distance << " m: the first level is drawn";
		// the last level blends at a factor of 0, in the transparent pass alone, and is not drawn
		EXPECT_FALSE(scene.Instance->isOpaque()) << "camera at " << distance << " m";
		EXPECT_TRUE(scene.Instance->isTransparent()) << "camera at " << distance << " m";
		EXPECT_EQ(right, 0u) << "camera at " << distance << " m: the last level shows at a blend factor of 0";
		EXPECT_EQ(triangles, 0u) << "camera at " << distance << " m: the last level is drawn at a blend factor of 0";
		EXPECT_EQ(profiled, 0u) << "camera at " << distance << " m: the profile counts the last level at a blend factor of 0";
	}
}

/// A multi LOD mesh of these levels whose level `slot` has no mesh, as a file can hold one (CMeshMultiLod::build gives
/// every level a mesh): the shape written, then read back with no mesh in place of the one of that level. In the file
/// the mesh of a level is followed by the 21 bytes of its numbers, then by every later level whole: its version, its
/// mesh and its numbers (CMeshSlot::serial). The bytes replaced are checked to be the mesh of the level, as written alone.
CMeshMultiLod *lodShapeWithoutMesh(const SLodLevel *levels, uint count, uint slot, std::string &error)
{
	// (the classes a shape file names)
	registerSerial3d();
	CMeshMultiLod *built = lodShape(levels, count);
	CMemStream shapeBytes(false);
	{
		CShapeStream stream(built);
		stream.serial(shapeBytes);
	}
	// each mesh as a pointer of its own takes as many bytes as in the shape (every id is a uint64)
	const uint32 numbers = 5 * sizeof(float) + sizeof(uint8);
	std::vector<uint32> meshLength(count);
	std::vector<uint8> meshBytes;
	for (uint l = 0; l < count; ++l)
	{
		bool coarse;
		IMeshGeom *geom = built->getSlotMesh(l, coarse);
		CMemStream alone(false);
		alone.serialPolyPtr(geom);
		meshLength[l] = alone.length();
		if (l == slot)
			meshBytes.assign(alone.buffer(), alone.buffer() + alone.length());
	}
	delete built;
	uint32 after = numbers;
	for (uint l = slot + 1; l < count; ++l)
		after += 1 + meshLength[l] + numbers;
	const uint32 total = shapeBytes.length();
	if (total < after + meshLength[slot] || meshLength[slot] <= sizeof(uint64))
	{
		error = "the shape is shorter than its levels";
		return nullptr;
	}
	const uint32 at = total - after - meshLength[slot];
	const uint8 *bytes = shapeBytes.buffer();
	// past the id: the class name and the mesh itself
	if (memcmp(bytes + at + sizeof(uint64), &meshBytes[sizeof(uint64)], meshLength[slot] - sizeof(uint64)) != 0)
	{
		error = "the bytes to replace are not the mesh of the level";
		return nullptr;
	}
	IMeshGeom *none = nullptr;
	CMemStream nothing(false);
	nothing.serialPolyPtr(none);
	std::vector<uint8> damaged(bytes, bytes + at);
	damaged.insert(damaged.end(), nothing.buffer(), nothing.buffer() + nothing.length());
	damaged.insert(damaged.end(), bytes + total - after, bytes + total);
	CMemStream in(true);
	in.fill(&damaged[0], (uint32)damaged.size());
	CShapeStream read;
	try
	{
		read.serial(in);
	}
	catch (const Exception &e)
	{
		error = std::string("the shape does not read back: ") + e.what();
		return nullptr;
	}
	CMeshMultiLod *mesh = dynamic_cast<CMeshMultiLod *>(read.getShapePointer());
	if (!mesh)
	{
		delete read.getShapePointer();
		error = "the shape read back is no multi LOD mesh";
	}
	return mesh;
}

// A level without a mesh draws nothing. A file can hold a multi LOD mesh one of whose levels has none: an instance draws
// nothing of that level when it is told to draw it with both passes kept (the bypass of the LOD flags), when it is
// faded and the load balancing chooses that level for the distance, and when a short budget chooses that level in its
// blend zone while the next level blends in, which is then drawn alone. The render of the first and the last case is
// also profiled. In a process of its own.
template <TTestDriver D>
void testMultiLodSlotWithoutMesh(CDriverIT<D> &)
{
#ifdef NL_OS_WINDOWS
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "multiLodSlotWithoutMesh");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	// a fault ends this process, and fails the test, without a dialog
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	const uint8 blend = (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque);
	std::string error;
	bool coarse;
	CBitmap picture;
	uint left, right;

	// two levels, the second without a mesh; the first on the left
	{
		const SLodLevel levels[2] = { { 4, 10.f, 5.f, blend, -0.7f }, { 2, 20.f, 5.f, blend, 0.7f } };
		CMeshMultiLod *mesh = lodShapeWithoutMesh(levels, 2, 1, error);
		ASSERT_TRUE(mesh != nullptr) << error;
		ASSERT_EQ(mesh->getNumSlotMesh(), 2u);
		ASSERT_TRUE(mesh->getSlotMesh(0, coarse) != nullptr);
		ASSERT_TRUE(mesh->getSlotMesh(1, coarse) == nullptr);
		CLodScene scene(drv, mesh);
		ASSERT_TRUE(scene.Instance != nullptr);
		scene.Instance->setBypassLODOpacityFlag(true);
		scene.Instance->setOpacity(true);
		scene.Instance->setTransparency(true);

		// told to draw the level without a mesh
		scene.Instance->setForcedLod(1);
		size_t first = log.size();
		scene.frame(5.f);
		scene.scene().profileNextRender();
		scene.frame(5.f, &picture);
		countDrawn(picture, left, right);
		std::cout << "  told to draw the level without a mesh, the render profiled: " << left + right << " pixels" << std::endl;
		EXPECT_EQ(scene.Instance->getLod0(), 0xffffffffu);
		EXPECT_EQ(left + right, 0u) << "something is drawn of a level without a mesh";
		EXPECT_EQ(assertionsSince(log, first), 0u);

		// told to draw the first level
		scene.Instance->setForcedLod(0);
		scene.frame(5.f, &picture);
		countDrawn(picture, left, right);
		EXPECT_GT(left, 50u) << "the first level is not drawn";

		// faded, at 15 m: the level without a mesh asks for no triangles, and the load balancing chooses it
		scene.Instance->setForcedLod(-1);
		fadeAsTheClient(scene.Instance, 160);
		first = log.size();
		scene.frame(15.f);
		scene.frame(15.f, &picture);
		countDrawn(picture, left, right);
		std::cout << "  faded, the level without a mesh chosen at 15 m: " << left + right << " pixels" << std::endl;
		EXPECT_EQ(scene.Instance->getLod0(), 0xffffffffu);
		EXPECT_EQ(left + right, 0u) << "something is drawn of a level without a mesh";
		EXPECT_EQ(assertionsSince(log, first), 0u);
	}

	// three levels, the second without a mesh; the first on the left, the third on the right. At 5 m the instance asks
	// for 12 triangles (those of the first level there) and its group gives it 5: the second level, at 17.5 m in its
	// range, in its blend zone with the third (15 to 20 m), which blends in at half
	{
		const SLodLevel levels[3] = { { 16, 10.f, 5.f, blend, -0.7f }, { 8, 20.f, 5.f, blend, 0.f }, { 4, 30.f, 5.f, blend, 0.7f } };
		CMeshMultiLod *mesh = lodShapeWithoutMesh(levels, 3, 1, error);
		ASSERT_TRUE(mesh != nullptr) << error;
		ASSERT_TRUE(mesh->getSlotMesh(1, coarse) == nullptr);
		CLodScene scene(drv, mesh);
		ASSERT_TRUE(scene.Instance != nullptr);
		scene.scene().setGroupLoadMaxPolygon("nl_3d_driver_it_lod_short", 5);
		scene.Instance->setLoadBalancingGroup("nl_3d_driver_it_lod_short");
		const size_t first = log.size();
		scene.frame(5.f);
		scene.scene().profileNextRender();
		scene.frame(5.f, &picture);
		countDrawn(picture, left, right);
		std::cout << "  a short budget, the level without a mesh in its blend zone, the render profiled: first level " << left
		          << " pixels, third level " << right << " pixels" << std::endl;
		EXPECT_EQ(left, 0u) << "the first level is drawn in place of the level that blends in";
		EXPECT_GT(right, 20u) << "the third level, which blends in, is not drawn";
		EXPECT_EQ(assertionsSince(log, first), 0u);
	}
}

/// A quad of a metre centred at (x, 0, 0) as lodQuadGeom, of 2 triangles, or of 4 around its centre: no pixel is drawn
/// twice, so that a level that blends shows its alpha once. With normals towards the camera and texture coordinates,
/// and at its corners a color when one is given: the vertices of a level drawn lit, textured or with the colors of its
/// vertices
CMeshGeom *lodQuadGeomFor(bool fourTriangles, float x, const CRGBA *vertexColor)
{
	CMesh::CMeshBuild build;
	build.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag | CVertexBuffer::TexCoord0Flag;
	if (vertexColor)
		build.VertexFlags |= CVertexBuffer::PrimaryColorFlag;
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, -0.5f));
	build.Vertices.push_back(CVector(x + 0.5f, 0.f, 0.5f));
	build.Vertices.push_back(CVector(x - 0.5f, 0.f, 0.5f));
	build.Vertices.push_back(CVector(x, 0.f, 0.f));
	const sint32 twoCorners[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	const sint32 fourCorners[4][3] = { { 0, 1, 4 }, { 1, 2, 4 }, { 2, 3, 4 }, { 3, 0, 4 } };
	const uint triangles = fourTriangles ? 4 : 2;
	build.Faces.resize(triangles);
	for (uint f = 0; f < triangles; ++f)
	{
		build.Faces[f].MaterialId = 0;
		for (uint k = 0; k < 3; ++k)
		{
			CMesh::CCorner &corner = build.Faces[f].Corner[k];
			corner.Vertex = fourTriangles ? fourCorners[f][k] : twoCorners[f][k];
			corner.Normal = CVector(0.f, -1.f, 0.f);
			corner.Uvws[0] = CUVW(0.5f, 0.5f, 0.f);
			if (vertexColor)
				corner.Color = *vertexColor;
		}
	}
	CMeshGeom *geom = new CMeshGeom();
	geom->build(build, 1);
	return geom;
}

// A level that blends is drawn at its blend factor whatever its material: lit or unlit, its color from the material or
// from its vertices, with a texture whose alpha the material does not blend with. At 7.5 m, in the blend zone of the
// first level (5 to 10 m), the first level blends out and the second blends in, each at a half: each quad is halfway
// between the background and the color of the material, as the quads of a lit material without a texture are. (A
// driver without a constant alpha to blend with has the alpha of the level in the opacity of the material, the diffuse
// alpha of a lit one: an unlit material is drawn opaque, and the alpha of a texture or of the vertices weighs in.)
template <TTestDriver D>
void testMultiLodBlendingMaterials(CDriverIT<D> &)
{
	IDriver *drv = CDriverIT<D>::s_Driver->driver();
	CLogCapture &log = CDriverIT<D>::s_Driver->log();
	const CRGBA color(220, 120, 40);
	const CRGBA white(255, 255, 255);
	// a texture white in its colors, with an alpha of a quarter
	const CSmartPtr<ITexture> quarterAlpha = makeSolid(CRGBA(255, 255, 255, 64));
	enum TKind
	{
		Lit,
		Unlit,
		UnlitVertexColor,
		LitTextured,
		UnlitTextured,
		KindCount
	};
	const char *names[KindCount] = { "lit, its emissive color", "unlit, its color", "unlit, the color of its vertices",
		"lit, a texture whose alpha it does not blend with", "unlit, a texture whose alpha it does not blend with" };
	// every driver of the tests has it on a device of today
	EXPECT_TRUE(drv->supportBlendConstantAlpha()) << "the driver has no constant alpha to blend a level with";
	const float distance = 7.5f;
	// the view is 3 m high: a point of each quad, inside one of its triangles (0.2 m right and 0.1 m up of its centre,
	// 0.7 m from the middle), in the picture
	const float metre = (float)s_Size / 3.f;
	const uint leftX = (uint)(s_Size / 2 + (-0.7f + 0.2f) * metre);
	const uint rightX = (uint)(s_Size / 2 + (0.7f + 0.2f) * metre);
	const uint pointY = (uint)(s_Size / 2 + 0.1f * metre);
	CRGBA drawn[KindCount][2];
	for (uint k = 0; k < KindCount; ++k)
	{
		CMeshMultiLod::CMeshMultiLodBuild build;
		build.BaseMesh.Materials.resize(1);
		CMaterial &material = build.BaseMesh.Materials[0];
		const bool lit = k == Lit || k == LitTextured;
		if (lit)
		{
			material.initLighted();
			material.setLighting(true, color, CRGBA::Black, CRGBA(0, 0, 0, 255), CRGBA::Black);
		}
		else
		{
			material.initUnlit();
			material.setColor(k == UnlitVertexColor ? white : color);
		}
		if (k == LitTextured || k == UnlitTextured)
			material.setTexture(0, quarterAlpha);
		material.setDoubleSided(true);
		const uint8 blend = (uint8)(s_LodBlendIn | s_LodBlendOut | s_LodOpaque);
		// the first level of 4 triangles on the left, the second of 2 on the right
		const float x[2] = { -0.7f, 0.7f };
		const float distMax[2] = { 10.f, 20.f };
		build.LodMeshes.resize(2);
		for (uint l = 0; l < 2; ++l)
		{
			build.LodMeshes[l].MeshGeom = lodQuadGeomFor(l == 0, x[l], k == UnlitVertexColor ? &color : nullptr);
			build.LodMeshes[l].DistMax = distMax[l];
			build.LodMeshes[l].BlendLength = 5.f;
			build.LodMeshes[l].Flags = blend;
		}
		CMeshMultiLod *mesh = new CMeshMultiLod();
		mesh->build(build);
		CLodScene scene(drv, mesh);
		ASSERT_TRUE(scene.Instance != nullptr);
		scene.setFieldOfView(2.f * atanf(1.5f / distance));
		const size_t first = log.size();
		CBitmap picture;
		scene.frame(distance);
		scene.frame(distance, &picture);
		EXPECT_EQ(assertionsSince(log, first), 0u) << names[k];
		EXPECT_TRUE(scene.Instance->isTransparent()) << names[k] << ": the levels do not blend";
		drawn[k][0] = pixelAt(picture, leftX, pointY);
		drawn[k][1] = pixelAt(picture, rightX, pointY);
		savePicture(picture, toString("%s_multi_lod_blending_material_%u.tga", testDriverName(D), k));
		for (uint side = 0; side < 2; ++side)
		{
			const CRGBA &p = drawn[k][side];
			// the share of the color of the material in the pixel, in its red and in its green
			const float red = ((float)p.R - s_Background.R) / ((float)color.R - s_Background.R);
			const float green = ((float)p.G - s_Background.G) / ((float)color.G - s_Background.G);
			std::cout << "  " << names[k] << ", the " << (side == 0 ? "first" : "second") << " level: " << (uint)p.R << " " << (uint)p.G << " "
			          << (uint)p.B << ", the color of the material at " << red << " in red, " << green << " in green" << std::endl;
			EXPECT_NEAR(red, 0.5f, 0.05f) << names[k] << ", the " << (side == 0 ? "first" : "second") << " level";
			EXPECT_NEAR(green, 0.5f, 0.05f) << names[k] << ", the " << (side == 0 ? "first" : "second") << " level";
			if (k != Lit)
				EXPECT_TRUE(nearColor(p, drawn[Lit][side], 3)) << names[k] << ", the " << (side == 0 ? "first" : "second") << " level: " << (uint)p.R
				                                               << " " << (uint)p.G << " " << (uint)p.B << ", the lit material without a texture "
				                                               << (uint)drawn[Lit][side].R << " " << (uint)drawn[Lit][side].G << " "
				                                               << (uint)drawn[Lit][side].B;
		}
	}
}

// ***************************************************************************
// The GPU geomorph of the skins of MRM shapes (the skinning insert of the OpenGL 3 driver) against the CPU path

/// A skeleton of a root and an arm, both at the origin
CSkeletonShape *geomorphSkeleton()
{
	std::vector<CBoneBase> bones(2);
	bones[0].Name = "root";
	bones[0].FatherId = -1;
	bones[1].Name = "arm";
	bones[1].FatherId = 0;
	CSkeletonShape *skeleton = new CSkeletonShape();
	skeleton->build(bones);
	return skeleton;
}

/// The MRM shape of these levels, of the class of skinned MRMs or of the general class, with one lit material of a
/// checker texture seen from both sides
IShape *geomorphShape(const NLUT3D::CMRMTestLevels &levels, bool skinnedClass)
{
	CMeshBase::CMeshBaseBuild base;
	base.Materials.resize(1);
	CMaterial &material = base.Materials[0];
	material.initLighted();
	material.setLighting(true, CRGBA::Black, CRGBA(255, 255, 255), CRGBA(220, 220, 220), CRGBA::Black);
	material.setTexture(0, makeChecker(CRGBA(230, 200, 60), CRGBA(40, 90, 200), 8));
	material.setDoubleSided(true);
	if (skinnedClass)
	{
		CMeshMRMSkinnedGeom geom;
		levels.read(geom);
		CMeshMRMSkinned *shape = new CMeshMRMSkinned();
		shape->build(base, geom);
		return shape;
	}
	CMeshMRMGeom geom;
	levels.read(geom);
	CMeshMRM *shape = new CMeshMRM();
	shape->build(base, geom);
	return shape;
}

/// Whether the geometry of the shape of an instance has its GPU skinning buffers
bool geomorphBuiltForTheGpu(UInstance instance)
{
	CTransformShape *model = dynamic_cast<CTransformShape *>(instance.getObjectPtr());
	IShape *shape = model ? (IShape *)model->Shape : nullptr;
	if (CMeshMRMSkinned *skinned = dynamic_cast<CMeshMRMSkinned *>(shape))
		return skinned->getMeshGeom().supportGPUSkinning();
	if (CMeshMRM *mrm = dynamic_cast<CMeshMRM *>(shape))
		return mrm->getMeshGeom().supportGPUSkinning();
	return false;
}

/// The largest difference of a channel in the square of the pixels at most radius away from (x, y)
int windowDifference(const CBitmap &a, const CBitmap &b, int x, int y, int radius)
{
	int largest = 0;
	for (int py = std::max(0, y - radius); py <= std::min((int)s_Size - 1, y + radius); ++py)
	{
		for (int px = std::max(0, x - radius); px <= std::min((int)s_Size - 1, x + radius); ++px)
		{
			const CRGBA pa = pixelAt(a, (uint)px, (uint)py), pb = pixelAt(b, (uint)px, (uint)py);
			largest = std::max(largest, std::max(std::abs((int)pa.R - (int)pb.R), std::max(std::abs((int)pa.G - (int)pb.G), std::abs((int)pa.B - (int)pb.B))));
		}
	}
	return largest;
}

// An MRM skin is drawn by the GPU skinning of the driver as the CPU draws it, at every stored level and halfway
// through the geomorph of every level, and does not change at a level switch: the MRMs of gpuGeomorphLevels() with a
// checker texture, the one of levels 0 and 1, whose level 1 has a Start with two Ends (the corners of M go to the two
// wedges of A), the one whose level 2 has that Start again, below the wedge count of level 1, and the same with M on
// the arm and the square on the root, so that the Start and the End of the geomorphs of M are skinned by different
// bones. Of each class (the class of skinned MRMs, the general class), on a skeleton whose arm is turned (the skin is
// on the arm, or M is) and drawn alone after it was bound (the geomorph without the skeleton).
template <TTestDriver D>
void testGPUGeomorph(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	// the skinning insert is a static program of the engine (see runInOwnProcess)
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "gpuGeomorph");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	CLogCapture log;
	log.attach();
	CHiddenWindow window((int)s_Size, (int)s_Size);
	ASSERT_TRUE(window.isValid()) << window.error();
	CUserDriverScope scope;
	try
	{
		scope.Driver = UDriver::createDriver(0, userDriverType(D));
	}
	catch (const Exception &e)
	{
		GTEST_SKIP() << "the " << testDriverName(D) << " driver cannot be loaded: " << e.what();
	}
	if (!scope.Driver)
		GTEST_SKIP() << "this build has no " << testDriverName(D) << " driver";
	UDriver *drv = scope.Driver;
	ASSERT_TRUE(drv->setDisplay(window.child(), UDriver::CMode((uint16)s_Size, (uint16)s_Size, 32, true), false, false))
	    << "the " << testDriverName(D) << " driver has no display in the hidden window";
	IDriver *idrv = static_cast<CDriverUser *>(drv)->getDriver();
	{
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)idrv->getWindowProc();
		if (proc)
			proc(idrv, (HWND)window.child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(s_Size, s_Size));
	}
	if (!drv->supportGPUSkinning())
		GTEST_SKIP() << "the " << testDriverName(D) << " driver has no GPU skinning";
	const size_t logStart = log.size();
	scope.Scene = drv->createScene(false);
	UScene *scene = scope.Scene;
	scene->enableLightingSystem(true);
	scene->setAmbientGlobal(CRGBA::Black);
	scene->setSunAmbient(CRGBA(70, 70, 70));
	scene->setSunDiffuse(CRGBA(255, 255, 255));
	scene->setSunDirection(CVector(-0.4f, 1.f, -0.6f).normed());
	// the view is 3 m high at the skeleton, 5 m in front of it
	const float distance = 5.f;
	scene->getCam().setTransformMode(UTransformable::DirectMatrix);
	scene->getCam().setPerspective(2.f * atanf(1.5f / distance), 1.f, 1.f, 20.f);
	scene->getCam().lookAt(CVector(0.f, -distance, 0.f), CVector::Null);
	CShapeBank *bank = static_cast<CSceneUser *>(scene)->getScene().getShapeBank();
	// where a picture shows a point of the skin, x from the left, y from the top
	const auto pixelOf = [&](const CVector &world, int &x, int &y) {
		CMatrix view = scene->getCam().getMatrix();
		view.invert();
		const CVector p = scene->getCam().getFrustum().project(view * world);
		x = (int)(p.x * (float)s_Size);
		y = (int)((1.f - p.y) * (float)s_Size);
	};
	struct SMRM
	{
		const char *Name;
		bool Flap;
		bool TwoBones;
	};
	const SMRM mrms[] = {
		{ "M with two Ends", false, false },
		{ "M with two Ends and a Start of level 2", true, false },
		{ "M on the arm, the square on the root", true, true },
	};
	struct SCase
	{
		const char *Name;
		bool SkinnedClass;
		bool Bound;
	};
	const SCase cases[] = {
		{ "the class of skinned MRMs, on the skeleton", true, true },
		{ "the class of skinned MRMs, alone", true, false },
		{ "the general class, on the skeleton", false, true },
		{ "the general class, alone", false, false },
	};
	for (uint k = 0; k < sizeof(mrms) / sizeof(mrms[0]); ++k)
	{
		const NLUT3D::CMRMTestLevels levels = NLUT3D::gpuGeomorphLevels(mrms[k].Flap, mrms[k].TwoBones);
		// the bone of the skeleton that skins the square (M and the flap are on the arm, bone 1)
		const uint squareBone = mrms[k].TwoBones ? 0 : 1;
		const float n = (float)(levels.Levels.size() - 1);
		for (uint c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
		{
			const SCase &run = cases[c];
			const std::string name = std::string(mrms[k].Name) + ", " + run.Name;
			// (the bank lets a shape go with its last instance)
			const std::string shapeName = toString("nl_3d_driver_it_gpu_geomorph_%u_%u.shape", k, c);
			const std::string skeletonName = toString("nl_3d_driver_it_gpu_geomorph_%u_%u.skel", k, c);
			bank->add(shapeName, geomorphShape(levels, run.SkinnedClass));
			bank->add(skeletonName, geomorphSkeleton());
			UInstance instance = scene->createInstance(shapeName);
			ASSERT_FALSE(instance.empty()) << name;
			USkeleton skeleton = scene->createSkeleton(skeletonName);
			ASSERT_FALSE(skeleton.empty()) << name;
			ASSERT_TRUE(skeleton.bindSkin(instance)) << name;
			// the arm turned in the plane of the picture
			skeleton.getBone(1).setRotQuat(CQuat(CAngleAxis(CVector::J, 0.4f)));
			// the GPU skinning buffers are made by the first draw that uses them: none by the bind, nor by a frame
			// without GPU skinning
			double time = 0.0;
			EXPECT_FALSE(geomorphBuiltForTheGpu(instance)) << name << ": the bind makes the GPU skinning buffers";
			scene->enableGPUSkinning(false);
			drv->clearBuffers(s_Background);
			scene->animate(time);
			scene->render();
			drv->swapBuffers();
			EXPECT_FALSE(geomorphBuiltForTheGpu(instance)) << name << ": a frame without GPU skinning makes the GPU skinning buffers";
			scene->enableGPUSkinning(true);
			time += 0.01;
			drv->clearBuffers(s_Background);
			scene->animate(time);
			scene->render();
			drv->swapBuffers();
			EXPECT_TRUE(geomorphBuiltForTheGpu(instance)) << name << ": the geometry has no GPU skinning buffers";
			if (!run.Bound)
				skeleton.detachSkeletonSon(instance);
			CSkeletonModel *skeletonModel = dynamic_cast<CSkeletonModel *>(skeleton.getObjectPtr());
			// a point of the skin as drawn, from its place in the bind pose and its bone
			const auto skinned = [&](const CVector &bind, uint bone) { return run.Bound ? skeletonModel->getActiveBoneSkinMatrix(bone) * bind : bind; };
			// a frame at the level detail alpha (0 the coarsest level, 1 the finest), the GPU skinning on or off: the
			// distance setup gives that level detail at the distance of the camera (the middle halfway, a linear one)
			const auto draw = [&](float alpha, bool gpu, CBitmap &picture) {
				const float finest = distance * alpha, coarsest = distance * (1.f + alpha);
				if (run.Bound)
					skeleton.changeMRMDistanceSetup(finest, 0.5f * (finest + coarsest), coarsest);
				else
					instance.changeMRMDistanceSetup(finest, 0.5f * (finest + coarsest), coarsest);
				scene->enableGPUSkinning(gpu);
				time += 0.01;
				drv->clearBuffers(s_Background);
				scene->animate(time);
				scene->render();
				drv->getBuffer(picture);
				drv->swapBuffers();
			};
			// every stored level (its geomorph a hair from its end) and halfway through the geomorph of each level above
			// 0, where the vertex that moves is at the place the CPU draws it: M halfway to A, or the corner of the flap
			// at M halfway to E
			struct SPicture
			{
				float Alpha;
				const char *What;
				CVector Start, End;
				uint EndBone;
			};
			const CVector m(0.f, 0.f, 0.f), a(-1.f, 0.f, -1.f), e(0.7f, -0.3f, -0.5f);
			std::vector<SPicture> pictures;
			for (uint l = 0; l < levels.Levels.size(); ++l)
			{
				if (l == 1)
					pictures.push_back({ 0.5f / n, "level 1 halfway", m, a, squareBone });
				if (l == 2)
					pictures.push_back({ 1.5f / n, "level 2 halfway", m, e, 1 });
				pictures.push_back({ l ? ((float)l - 0.0005f) / n : 0.f, l == 0 ? "level 0" : (l == 1 ? "level 1" : "level 2"), m, m, 1 });
			}
			for (const SPicture &p : pictures)
			{
				CBitmap gpu, cpu;
				draw(p.Alpha, true, gpu);
				draw(p.Alpha, false, cpu);
				const uint differing = countDiffering(gpu, cpu, 24);
				const int over = differenceOverShare(gpu, cpu, 0.005);
				int x, y;
				pixelOf((skinned(p.Start, 1) + skinned(p.End, p.EndBone)) * 0.5f, x, y);
				const int atMoving = windowDifference(gpu, cpu, x, y, 4);
				std::cout << "  " << name << ", " << p.What << ": " << differing << " pixels differ by more than 24, the largest difference of 0.5 % of the pixels "
				          << over << ", the largest around the vertex that moves (" << x << ", " << y << ") " << atMoving << std::endl;
				EXPECT_LE(differing, 40u) << name << ", " << p.What << ": the GPU draws the skin otherwise than the CPU";
				EXPECT_LE(over, 24) << name << ", " << p.What;
				const std::string file = toString("%s_gpu_geomorph_%u_%u_%.4f", testDriverName(D), k, c, p.Alpha);
				savePicture(gpu, file + "_gpu.tga");
				savePicture(cpu, file + "_cpu.tga");
			}
			// at each level switch, the level above at the start of its geomorph and the level below at its end are the
			// same skin: the GPU pictures of both sides (and the CPU ones)
			for (uint s = 0; s + 1 < levels.Levels.size(); ++s)
			{
				const float above = ((float)s + 0.0005f) / n, below = s ? ((float)s - 0.0005f) / n : 0.f;
				CBitmap gpuAbove, gpuBelow, cpuAbove, cpuBelow;
				draw(above, true, gpuAbove);
				draw(below, true, gpuBelow);
				draw(above, false, cpuAbove);
				draw(below, false, cpuBelow);
				const uint gpuPop = countDiffering(gpuAbove, gpuBelow, 24), cpuPop = countDiffering(cpuAbove, cpuBelow, 24);
				std::cout << "  " << name << ", from level " << s + 1 << " to " << s << ": " << gpuPop << " pixels change by more than 24 on the GPU, "
				          << cpuPop << " on the CPU" << std::endl;
				EXPECT_LE(gpuPop, 40u) << name << ", from level " << s + 1 << " to " << s << ": the GPU skin pops";
				savePicture(gpuAbove, toString("%s_gpu_geomorph_%u_%u_switch%u_gpu_above.tga", testDriverName(D), k, c, s));
				savePicture(gpuBelow, toString("%s_gpu_geomorph_%u_%u_switch%u_gpu_below.tga", testDriverName(D), k, c, s));
			}
			if (run.Bound)
				skeleton.detachSkeletonSon(instance);
			scene->deleteSkeleton(skeleton);
			scene->deleteInstance(instance);
		}
	}
	scene->enableGPUSkinning(true);
	const std::vector<std::string> problems = problemLines(log.lines(logStart));
	for (size_t i = 0; i < problems.size(); ++i)
		std::cout << "  [" << testDriverName(D) << " GPU geomorph] " << problems[i] << std::endl;
	EXPECT_TRUE(problems.empty());
	log.detach();
#endif
}

// ***************************************************************************
// The engine on a display that takes the profiles of its vertex programs and refuses each program
// (IDriver::DiagnosticRefuseVertexPrograms), as a compiler that builds none of them does: it draws as on a display
// without vertex programs, with nothing left of a program that is not active, and without a word of the driver.

#ifdef NL_OS_WINDOWS
/// A sphere of a diameter of 1 around the origin, with a texture and a tangent space along x in its second coordinates
void buildSphereMesh(CMesh::CMeshBuild &build)
{
	build.VertexFlags = CVertexBuffer::PositionFlag | CVertexBuffer::NormalFlag | CVertexBuffer::TexCoord0Flag | CVertexBuffer::TexCoord1Flag;
	for (uint stage = 0; stage < CVertexBuffer::MaxStage; ++stage)
		build.UVRouting[stage] = (uint8)stage;
	build.NumCoords[1] = 3;
	const uint slices = 16, stacks = 8;
	for (uint j = 0; j <= stacks; ++j)
	{
		const float v = (float)Pi * ((float)j / (float)stacks - 0.5f);
		for (uint i = 0; i <= slices; ++i)
		{
			const float u = 2.f * (float)Pi * (float)i / (float)slices;
			build.Vertices.push_back(CVector(cosf(v) * cosf(u), cosf(v) * sinf(u), sinf(v)) * 0.5f);
		}
	}
	for (uint j = 0; j < stacks; ++j)
	{
		for (uint i = 0; i < slices; ++i)
		{
			const uint32 a = j * (slices + 1) + i, b = a + slices + 1;
			const uint32 corners[2][3] = { { a, a + 1, b + 1 }, { a, b + 1, b } };
			for (uint t = 0; t < 2; ++t)
			{
				CMesh::CFace face;
				face.MaterialId = 0;
				face.SmoothGroup = 0;
				for (uint k = 0; k < 3; ++k)
				{
					const uint32 vertex = corners[t][k];
					face.Corner[k].Vertex = (sint32)vertex;
					face.Corner[k].Normal = build.Vertices[vertex].normed();
					face.Corner[k].Uvws[0] = CUVW((float)(vertex % (slices + 1)) / (float)slices, (float)(vertex / (slices + 1)) / (float)stacks, 0.f);
					// (the tangent, along the parallels)
					const float u = 2.f * (float)Pi * (float)(vertex % (slices + 1)) / (float)slices;
					face.Corner[k].Uvws[1] = CUVW(-sinf(u), cosf(u), 0.f);
				}
				build.Faces.push_back(face);
			}
		}
	}
}

void buildLitMesh(CMesh *mesh, CMeshBase::CMeshBaseBuild &base, CMesh::CMeshBuild &build, std::vector<CMesh::CMeshBuild *> &)
{
	mesh->build(base, build);
}

void buildLitMesh(CMeshMRM *mesh, CMeshBase::CMeshBaseBuild &base, CMesh::CMeshBuild &build, std::vector<CMesh::CMeshBuild *> &blendShapes)
{
	mesh->build(base, build, blendShapes);
}

/// The sphere lit per pixel, a CMesh or a CMeshMRM
template <class TMesh>
TMesh *buildPerPixelLitMesh()
{
	CMesh::CMeshBuild build;
	buildSphereMesh(build);
	CMaterial mat;
	mat.setShader(CMaterial::PerPixelLighting);
	mat.setLighting(true, CRGBA::Black, CRGBA(255, 255, 255), CRGBA(200, 200, 200), CRGBA(255, 255, 255), 20.f);
	mat.setTexture(0, makeSolid(CRGBA(128, 128, 255)));
	mat.setTexture(1, makeSolid(CRGBA(220, 160, 60)));
	mat.setDoubleSided(true);
	CMeshBase::CMeshBaseBuild base;
	base.Materials.push_back(mat);
	build.MeshVertexProgram = new CMeshVPPerPixelLight();
	std::vector<CMesh::CMeshBuild *> blendShapes;
	TMesh *mesh = new TMesh();
	buildLitMesh(mesh, base, build, blendShapes);
	return mesh;
}

/// A water surface of 40 m around the origin that reflects four quarters of four colours (makeQuarteredFace)
CWaterShape *buildWaterShape()
{
	CWaterShape *shape = new CWaterShape();
	CPolygon2D poly;
	poly.Vertices.push_back(CVector2f(-20.f, -20.f));
	poly.Vertices.push_back(CVector2f(20.f, -20.f));
	poly.Vertices.push_back(CVector2f(20.f, 20.f));
	poly.Vertices.push_back(CVector2f(-20.f, 20.f));
	shape->setShape(poly);
	// (the bump map made of a height map is shared by the name of the height map)
	CSmartPtr<ITexture> height = makeSolid(CRGBA(128, 128, 128));
	static_cast<CTextureMem *>((ITexture *)height)->setShareName("nl_3d_driver_it_water_height");
	for (uint k = 0; k < 2; ++k)
	{
		shape->setEnvMap(k, makeQuarteredFace(CBitmap::RGBA, "nl_3d_driver_it_water_env"));
		shape->setHeightMap(k, height);
		shape->setHeightMapScale(k, CVector2f(0.1f, 0.1f));
	}
	shape->setColorMap(makeSolid(CRGBA::White));
	return shape;
}

/// A display of the user driver in a hidden window
struct CSceneDisplay
{
	CHiddenWindow Window;
	CUserDriverScope Scope;
	IDriver *Internal = nullptr;
	std::string Skip, Error;

	CSceneDisplay()
	    : Window((int)s_Size, (int)s_Size)
	{
	}

	bool open(TTestDriver d, uint32 diagnostics, bool noVertexPrograms)
	{
		if (!Window.isValid())
		{
			Error = Window.error();
			return false;
		}
		try
		{
			Scope.Driver = UDriver::createDriver(0, userDriverType(d));
		}
		catch (const Exception &e)
		{
			Skip = toString("the %s driver cannot be loaded: %s", testDriverName(d), e.what());
			return false;
		}
		if (!Scope.Driver)
		{
			Skip = toString("this build has no %s driver", testDriverName(d));
			return false;
		}
		Internal = static_cast<CDriverUser *>(Scope.Driver)->getDriver();
		if ((Internal->setDiagnostics(diagnostics) & diagnostics) != diagnostics)
		{
			Error = toString("the %s driver has not the diagnostics 0x%x", testDriverName(d), diagnostics);
			return false;
		}
		if (noVertexPrograms)
			Internal->disableHardwareVertexProgram();
		if (!Scope.Driver->setDisplay(Window.child(), UDriver::CMode((uint16)s_Size, (uint16)s_Size, 32, true), false, false))
		{
			Error = toString("the %s driver has no display in the hidden window", testDriverName(d));
			return false;
		}
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)Internal->getWindowProc();
		if (proc)
			proc(Internal, (HWND)Window.child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(s_Size, s_Size));
		Scope.Scene = Scope.Driver->createScene(false);
		UScene *scene = Scope.Scene;
		scene->enableLightingSystem(true);
		scene->setAmbientGlobal(CRGBA::Black);
		scene->setSunAmbient(CRGBA(70, 70, 70));
		scene->setSunDiffuse(CRGBA(255, 255, 255));
		scene->setSunDirection(CVector(-0.4f, 1.f, -0.6f).normed());
		scene->getCam().setTransformMode(UTransformable::DirectMatrix);
		scene->getCam().setPerspective(float(Pi / 3.0), 1.f, 0.1f, 50.f);
		scene->getCam().lookAt(CVector(0.f, -4.f, 1.f), CVector(0.f, 0.f, 0.6f));
		return true;
	}

	/// A frame at a time, bloomed or not, into picture
	void draw(double time, bool target, bool bloom, CBitmap &picture)
	{
		UDriver *drv = Scope.Driver;
		if (target)
			ASSERT_TRUE(drv->beginDefaultRenderTarget());
		drv->clearBuffers(s_Background);
		Scope.Scene->animate(time);
		Scope.Scene->render();
		if (bloom)
			CBloomEffect::getInstance().applyBloom();
		if (target)
			drv->endDefaultRenderTarget(Scope.Scene);
		drv->getBuffer(picture);
		drv->swapBuffers();
	}

	UInstance add(IShape *shape, const char *name)
	{
		const std::string file = toString("nl_3d_driver_it_refused_%s.shape", name);
		static_cast<CSceneUser *>(Scope.Scene)->getScene().getShapeBank()->add(file, shape);
		return Scope.Scene->createInstance(file);
	}
};

/** The scenes drawn on a display, by name: the third frame of each, and the second, the first in which the scene draws
 * water. Their times are the same on each display. */
void drawScenesOfPrograms(CSceneDisplay &display, const std::string &driverName, const char *displayName, std::map<std::string, CBitmap> &pictures)
{
	UScene *scene = display.Scope.Scene;
	double time = 0.0;
	const auto frames = [&](const char *name) {
		for (uint frame = 0; frame < 3; ++frame)
		{
			time += 0.1;
			CBitmap &picture = pictures[frame == 1 ? toString("%s, second frame", name) : std::string(name)];
			display.draw(time, false, false, picture);
			savePicture(picture, toString("%s_refused_%s_%s_%u.tga", driverName.c_str(), displayName, name, frame));
		}
	};
	{
		UInstance water = display.add(buildWaterShape(), "water");
		ASSERT_FALSE(water.empty());
		frames("water");
		scene->deleteInstance(water);
	}
	{
		UInstance tree = display.add(buildWindTreeMesh(), "wind_tree");
		ASSERT_FALSE(tree.empty());
		frames("wind_tree");
		// blended: drawn by itself, not with the mesh blocks of the scene
		UInstanceMaterial material = tree.getMaterial(0);
		material.setBlend(true);
		material.setBlendFunc(UInstanceMaterial::srcalpha, UInstanceMaterial::invsrcalpha);
		material.setOpacity(128);
		tree.setOpacity(false);
		tree.setTransparency(true);
		frames("wind_tree_blended");
		scene->deleteInstance(tree);
	}
	{
		// lit per pixel on the left, the same mesh without a light in the middle, and a mesh without a program after them
		UInstance lit = display.add(buildPerPixelLitMesh<CMeshMRM>(), "per_pixel_lit");
		UInstance unlit = scene->createInstance("nl_3d_driver_it_refused_per_pixel_lit.shape");
		ASSERT_FALSE(lit.empty() || unlit.empty());
		lit.setTransformMode(UTransformable::RotQuat);
		unlit.setTransformMode(UTransformable::RotQuat);
		lit.setPos(CVector(-1.1f, 0.f, 0.6f));
		unlit.setPos(CVector(0.f, 0.f, 0.6f));
		unlit.setUserLightable(false);
		frames("per_pixel_lit");
		scene->deleteInstance(lit);
		scene->deleteInstance(unlit);
	}
}

/// The scenes and the rest of what the engine draws with vertex programs, on a display that refuses each
template <TTestDriver D>
void checkRefusedVertexPrograms(uint32 diagnostics, const char *displayName, std::map<std::string, CBitmap> &refused)
{
	SCOPED_TRACE(displayName);
	CSceneDisplay display;
	ASSERT_TRUE(display.open(D, IDriver::DiagnosticRefuseVertexPrograms | diagnostics, false)) << display.Skip << display.Error;
	UScene *scene = display.Scope.Scene;
	drawScenesOfPrograms(display, testDriverName(D), displayName, refused);

	// the water: left out of the frame in which its program is refused, then drawn by the simple render, which
	// reflects the environment: the blue quarter on one side of the view, the white one on the other
	{
		uint refusedFrame = 0, drawn = 0, blue = 0, white = 0;
		for (uint y = 0; y < s_Size; ++y)
		{
			for (uint x = 0; x < s_Size; ++x)
			{
				refusedFrame += nearColor(pixelAt(refused["water, second frame"], x, y), s_Background, 3) ? 0 : 1;
				const CRGBA c = pixelAt(refused["water"], x, y);
				drawn += nearColor(c, s_Background, 3) ? 0 : 1;
				blue += nearColor(c, CRGBA(0, 0, 255), 6) ? 1 : 0;
				white += nearColor(c, CRGBA::White, 6) ? 1 : 0;
			}
		}
		std::cout << "  " << testDriverName(D) << ", water: " << drawn << " pixels, " << blue << " blue, " << white << " white" << std::endl;
		EXPECT_EQ(refusedFrame, 0u) << "pixels of the water drawn with the program that was refused";
		EXPECT_GT(drawn, s_Size * s_Size / 4) << "the water is not drawn";
		EXPECT_GT(blue, 2000u) << "the water does not reflect its environment";
		EXPECT_GT(white, 2000u) << "the water does not reflect its environment";
	}

	// the bloom: none, the scene is as drawn into the render target (its materials are those of the first display that
	// draws it in the process)
	if (!diagnostics && display.Internal->supportBloomEffect())
	{
		UInstance tree = display.add(buildWindTreeMesh(), "bloom_tree");
		CBloomEffect::getInstance().setDriver(display.Scope.Driver);
		CBloomEffect::getInstance().setScene(scene);
		CBloomEffect::getInstance().init();
		CBitmap plain, bloomed;
		for (uint frame = 0; frame < 2; ++frame)
		{
			display.draw(10.0, true, false, plain);
			display.draw(10.0, true, true, bloomed);
		}
		savePicture(bloomed, toString("%s_refused_bloom.tga", testDriverName(D)));
		EXPECT_EQ(countDiffering(plain, bloomed, 0), 0u) << "the bloom draws without its program";
		scene->deleteInstance(tree);
	}

	// the skins and the geomorphs of the GPU: as those of the CPU
	if (display.Scope.Driver->supportGPUSkinning())
	{
		const NLUT3D::CMRMTestLevels levels = NLUT3D::gpuGeomorphLevels(true, true);
		CShapeBank *bank = static_cast<CSceneUser *>(scene)->getScene().getShapeBank();
		for (uint c = 0; c < 4; ++c)
		{
			const bool skinnedClass = (c & 1) != 0, bound = (c & 2) != 0;
			SCOPED_TRACE(toString("%s class, %s", skinnedClass ? "skinned" : "general", bound ? "on the skeleton" : "alone"));
			const std::string skeletonName = toString("nl_3d_driver_it_refused_%u.skel", c);
			bank->add(skeletonName, geomorphSkeleton());
			UInstance instance = display.add(geomorphShape(levels, skinnedClass), toString("skin_%u", c).c_str());
			USkeleton skeleton = scene->createSkeleton(skeletonName);
			ASSERT_FALSE(instance.empty() || skeleton.empty());
			ASSERT_TRUE(skeleton.bindSkin(instance));
			skeleton.getBone(1).setRotQuat(CQuat(CAngleAxis(CVector::J, 0.4f)));
			CBitmap cpu, gpu;
			for (uint frame = 0; frame < 2; ++frame)
			{
				if (frame == 1 && !bound)
					skeleton.detachSkeletonSon(instance);
				scene->enableGPUSkinning(false);
				display.draw(11.0 + c, false, false, cpu);
				scene->enableGPUSkinning(true);
				display.draw(11.0 + c, false, false, gpu);
			}
			savePicture(gpu, toString("%s_refused_%s_skin_%u.tga", testDriverName(D), displayName, c));
			uint drawn = 0;
			for (uint y = 0; y < s_Size; ++y)
				for (uint x = 0; x < s_Size; ++x)
					drawn += nearColor(pixelAt(cpu, x, y), s_Background, 3) ? 0 : 1;
			EXPECT_GT(drawn, 100u) << "the skin is not in the picture";
			EXPECT_EQ(countDiffering(cpu, gpu, 0), 0u) << "drawn otherwise than by the CPU";
			if (bound)
				skeleton.detachSkeletonSon(instance);
			scene->deleteSkeleton(skeleton);
			scene->deleteInstance(instance);
		}
	}

	// the landscape: its vertices are those of a driver without vertex programs
	if (display.Internal->supportVertexProgram(IProgram::nelvp))
	{
		CLandscapeVBAllocator allocator(CLandscapeVBAllocator::Tile, "refused");
		allocator.updateDriver(display.Internal);
		EXPECT_TRUE(allocator.vertexProgramRefused());
		allocator.dropVertexProgram();
		EXPECT_TRUE(allocator.getVP(0) == nullptr && allocator.getVP(1) == nullptr);
		EXPECT_EQ(allocator.getVertexBuffer().getVertexFormat(),
		    CVertexBuffer::PositionFlag | CVertexBuffer::TexCoord0Flag | CVertexBuffer::TexCoord1Flag | CVertexBuffer::TexCoord2Flag);
		CLandscape landscape;
		landscape.init();
		landscape.setDriver(display.Internal);
		landscape.lockBuffers();
		EXPECT_FALSE(CLandscapeGlobals::VertexProgramEnabled) << "the vertices of the landscape are made for programs the driver refused";
		EXPECT_FALSE(landscape.isVegetableActive());
		landscape.unlockBuffers();
	}

	IDriver::CProgramStats stats;
	if (display.Internal->getProgramStats(stats))
		EXPECT_EQ(stats.FailedDraws, 0u) << formatProgramStats(stats);
}
#endif

// ***************************************************************************
// A mesh lit per pixel, whose vertex program takes the tangent space of the mesh from its vertices, is drawn as the same
// mesh with progressive levels, whose render had no say in the vertices of the program

template <TTestDriver D>
void testPerPixelLitMesh(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	CSceneDisplay display;
	if (!display.open(D, 0, false))
	{
		if (!display.Skip.empty())
			GTEST_SKIP() << display.Skip;
		FAIL() << display.Error;
	}
	CBitmap pictures[2];
	for (uint k = 0; k < 2; ++k)
	{
		UInstance sphere = k ? display.add(buildPerPixelLitMesh<CMeshMRM>(), "lit_mrm") : display.add(buildPerPixelLitMesh<CMesh>(), "lit_mesh");
		ASSERT_FALSE(sphere.empty());
		sphere.setTransformMode(UTransformable::RotQuat);
		sphere.setPos(CVector(0.f, 0.f, 0.6f));
		for (uint frame = 0; frame < 3; ++frame)
			display.draw(0.1 * (3 * k + frame + 1), false, false, pictures[k]);
		savePicture(pictures[k], toString("%s_per_pixel_lit_%s.tga", testDriverName(D), k ? "mrm" : "mesh"));
		display.Scope.Scene->deleteInstance(sphere);
	}
	EXPECT_FALSE(nearColor(pixelAt(pictures[1], s_Size / 2, s_Size / 2), s_Background, 24)) << "nothing is drawn";
	EXPECT_LE(countDiffering(pictures[0], pictures[1], 3), 0u) << "the mesh is drawn otherwise than the one with progressive levels";
#endif
}

// ***************************************************************************
// Two instances of a mesh lit per pixel, one by the sun and the other by a point light, are each drawn as when it is
// alone: the vertex program of an instance is the one for its own light, not for the light of the one drawn before it

template <TTestDriver D>
void testPerPixelLitInstances(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	CSceneDisplay display;
	if (!display.open(D, 0, false))
	{
		if (!display.Skip.empty())
			GTEST_SKIP() << display.Skip;
		FAIL() << display.Error;
	}
	UScene *scene = display.Scope.Scene;
	scene->setSunDiffuse(CRGBA(90, 90, 90));
	scene->setSunSpecular(CRGBA(90, 90, 90));
	UPointLight point = scene->createPointLight();
	point.setAmbient(CRGBA::Black);
	point.setColor(CRGBA(255, 255, 255));
	point.setupAttenuation(1.6f, 1.7f);
	point.setPos(CVector(1.1f, -1.f, 1.2f));
	UInstance instances[2] = { display.add(buildPerPixelLitMesh<CMesh>(), "lit_instances"), UInstance() };
	instances[1] = scene->createInstance("nl_3d_driver_it_refused_lit_instances.shape");
	for (uint i = 0; i < 2; ++i)
	{
		ASSERT_FALSE(instances[i].empty());
		instances[i].setTransformMode(UTransformable::RotQuat);
		instances[i].setPos(CVector(i ? 1.1f : -1.1f, 0.f, 0.6f));
	}
	// each alone, and both
	CBitmap pictures[3];
	double time = 0.0;
	for (uint k = 0; k < 3; ++k)
	{
		for (uint i = 0; i < 2; ++i)
		{
			if (k == 2 || k == i)
				instances[i].show();
			else
				instances[i].hide();
		}
		for (uint frame = 0; frame < 3; ++frame)
			display.draw(time += 0.1, false, false, pictures[k]);
		savePicture(pictures[k], toString("%s_per_pixel_lit_instances_%u.tga", testDriverName(D), k));
	}
	uint others[2] = { 0, 0 }, drawn[2] = { 0, 0 };
	for (uint y = 0; y < s_Size; ++y)
	{
		for (uint x = 0; x < s_Size; ++x)
		{
			const uint i = x < s_Size / 2 ? 0 : 1;
			others[i] += nearColor(pixelAt(pictures[2], x, y), pixelAt(pictures[i], x, y), 3) ? 0 : 1;
			drawn[i] += nearColor(pixelAt(pictures[i], x, y), s_Background, 3) ? 0 : 1;
		}
	}
	EXPECT_GT(drawn[0], 400u) << "nothing is drawn";
	EXPECT_GT(drawn[1], 400u) << "nothing is drawn";
	EXPECT_EQ(others[0], 0u) << "pixels of the instance lit by the sun drawn otherwise than when it is alone";
	EXPECT_EQ(others[1], 0u) << "pixels of the instance lit by the point light drawn otherwise than when it is alone";
#endif
}

// ***************************************************************************
// A lit mesh that its user made not lightable (UInstance::setUserLightable) has no light: it is drawn in its emissive
// colour and the ambient one of the scene, whether a lit mesh is drawn with it or was in the frame before

template <TTestDriver D>
void testUnlightableMesh(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	for (uint variant = 0; variant < (D == TestDriverOpenGl3 ? 4u : 2u); ++variant)
	{
		const bool perPixel = (variant & 1) != 0, perMaterial = (variant & 2) != 0;
		SCOPED_TRACE(toString("%s%s", perPixel ? "a material lit per pixel" : "a material", perMaterial ? ", per material" : ""));
		CSceneDisplay display;
		if (!display.open(D, perMaterial ? IDriver::DiagnosticPerMaterialPrograms : 0, false))
		{
			if (!display.Skip.empty())
				GTEST_SKIP() << display.Skip;
			FAIL() << display.Error;
		}
		UScene *scene = display.Scope.Scene;
		scene->setAmbientGlobal(CRGBA(40, 40, 40));
		CMesh::CMeshBuild build;
		buildSphereMesh(build);
		CMaterial mat;
		mat.initLighted();
		if (perPixel)
			mat.setShader(CMaterial::PerPixelLighting);
		mat.setLighting(true, CRGBA(20, 60, 100), CRGBA(255, 255, 255), CRGBA(200, 120, 60), CRGBA(255, 255, 255), 20.f);
		CMeshBase::CMeshBaseBuild base;
		base.Materials.push_back(mat);
		// (with progressive levels: a CMesh is drawn with the mesh blocks, in an order of theirs)
		std::vector<CMesh::CMeshBuild *> blendShapes;
		CMeshMRM *mesh = new CMeshMRM();
		mesh->build(base, build, blendShapes);
		UInstance lit = display.add(mesh, "unlightable");
		UInstance unlit = scene->createInstance("nl_3d_driver_it_refused_unlightable.shape");
		ASSERT_FALSE(lit.empty() || unlit.empty());
		lit.setTransformMode(UTransformable::RotQuat);
		unlit.setTransformMode(UTransformable::RotQuat);
		// (the near one is drawn first: the lit one is the last of each frame)
		lit.setPos(CVector(-1.3f, 0.f, 0.6f));
		unlit.setPos(CVector(0.f, 0.f, 0.6f));
		unlit.setUserLightable(false);
		const CRGBA color(60, 100, 140);
		double time = 0.0;
		for (uint alone = 0; alone < 2; ++alone)
		{
			if (alone)
				lit.hide();
			for (uint frame = 0; frame < 3; ++frame)
			{
				CBitmap picture;
				display.draw(time += 0.1, false, false, picture);
				savePicture(picture, toString("%s_unlightable_%u_%u_%u.tga", testDriverName(D), variant, alone, frame));
				uint drawn = 0, others = 0;
				for (uint y = 0; y < s_Size; ++y)
				{
					for (uint x = s_Size * 3 / 8; x < s_Size; ++x)
					{
						const CRGBA c = pixelAt(picture, x, y);
						if (nearColor(c, s_Background, 3))
							continue;
						++drawn;
						others += nearColor(c, color, 3) ? 0 : 1;
					}
				}
				EXPECT_GT(drawn, 400u);
				EXPECT_EQ(others, 0u) << "pixels lit, " << (alone ? "alone" : "with a lit mesh") << ", frame " << frame << ", the middle "
				                      << pixelAt(picture, s_Size / 2, s_Size / 2).toString();
			}
		}
	}
#endif
}

// ***************************************************************************
// A shape loaded without waiting for it (UScene::createInstanceAsync), whose textures the shape bank gives to the driver
// a part in a frame (CShapeBank::processWaitingShapes): a sphere with a plain texture, and one that reflects a cube of six
// textures, are drawn as when they are loaded at once.

#ifdef NL_OS_WINDOWS
/// Writes the shape and its textures, of files of their own by name, and gives the name of the shape file
std::string writeStreamedShape(const char *name, bool cube)
{
	const std::string folder = testOutputDir() + "streamed_shapes/";
	CFile::createDirectoryTree(folder);
	const auto writeFace = [&](uint f) -> ITexture * {
		// four quarters of four colours, of which one is the face's
		CBitmap face;
		face.resize(32, 32, CBitmap::RGBA);
		const CRGBA quarters[4] = { s_CubeFaceColors[f], CRGBA(255, 255, 255), CRGBA(128, 128, 128), CRGBA(30, 60, 90) };
		for (uint y = 0; y < 32; ++y)
			for (uint x = 0; x < 32; ++x)
				face.setPixelColor(x, y, quarters[(y / 16) * 2 + x / 16]);
		const std::string file = toString("nl_3d_driver_it_%s_%u.tga", name, f);
		COFile out;
		EXPECT_TRUE(out.open(folder + file) && face.writeTGA(out, 32)) << file;
		CTextureFile *texture = new CTextureFile(file);
		texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapNearest);
		return texture;
	};
	CMaterial mat;
	mat.initUnlit();
	mat.setDoubleSided(true);
	if (cube)
	{
		CTextureCube *texture = new CTextureCube();
		for (uint f = 0; f < 6; ++f)
			texture->setTexture((CTextureCube::TFace)f, writeFace(f));
		texture->setFilterMode(ITexture::Nearest, ITexture::NearestMipMapNearest);
		mat.setTexture(0, texture);
		mat.setTexCoordGen(0, true);
		mat.setTexCoordGenMode(0, CMaterial::TexCoordGenReflect);
	}
	else
		mat.setTexture(0, writeFace(0));
	CMeshBase::CMeshBaseBuild base;
	base.Materials.push_back(mat);
	CMesh::CMeshBuild build;
	buildSphereMesh(build);
	CSmartPtr<CMesh> mesh = new CMesh();
	mesh->build(base, build);
	const std::string shape = toString("nl_3d_driver_it_%s.shape", name);
	COFile out;
	EXPECT_TRUE(out.open(folder + shape)) << shape;
	CShapeStream stream(mesh);
	stream.serial(out);
	CPath::addSearchPath(folder, false, false);
	return shape;
}
#endif

template <TTestDriver D>
void testStreamedShapes(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	CSceneDisplay display;
	if (!display.open(D, 0, false))
	{
		if (!display.Skip.empty())
			GTEST_SKIP() << display.Skip;
		FAIL() << display.Error;
	}
	UScene *scene = display.Scope.Scene;
	double time = 0.0;
	for (uint cube = 0; cube < 2; ++cube)
	{
		SCOPED_TRACE(cube ? "cube" : "texture");
		CBitmap atOnce, streamed;
		{
			UInstance instance = scene->createInstance(writeStreamedShape(toString("at_once_%u", cube).c_str(), cube != 0));
			ASSERT_FALSE(instance.empty());
			for (uint frame = 0; frame < 2; ++frame)
				display.draw(time += 0.1, false, false, atOnce);
			scene->deleteInstance(instance);
		}
		{
			UInstance instance;
			scene->createInstanceAsync(writeStreamedShape(toString("streamed_%u", cube).c_str(), cube != 0), &instance, CVector::Null, 0);
			uint frames = 0;
			for (; frames < 500 && instance.empty(); ++frames)
			{
				display.draw(time += 0.1, false, false, streamed);
				nlSleep(5);
			}
			ASSERT_FALSE(instance.empty()) << "the shape is not loaded after " << frames << " frames";
			for (uint frame = 0; frame < 2; ++frame)
				display.draw(time += 0.1, false, false, streamed);
			scene->deleteInstance(instance);
			std::cout << "  " << testDriverName(D) << (cube ? ", cube" : ", texture") << ": loaded after " << frames << " frames" << std::endl;
		}
		savePicture(atOnce, toString("%s_at_once_%u.tga", testDriverName(D), cube));
		savePicture(streamed, toString("%s_streamed_%u.tga", testDriverName(D), cube));
		uint drawn = 0;
		for (uint y = 0; y < s_Size; ++y)
			for (uint x = 0; x < s_Size; ++x)
				drawn += nearColor(pixelAt(atOnce, x, y), s_Background, 3) ? 0 : 1;
		EXPECT_GT(drawn, 500u) << "the sphere is not drawn";
		EXPECT_EQ(countDiffering(streamed, atOnce, 3), 0u) << "drawn otherwise than when it is loaded at once";
	}
#endif
}

template <TTestDriver D>
void testRefusedVertexPrograms(CDriverIT<D> &)
{
#ifndef NL_OS_WINDOWS
	GTEST_SKIP() << "the hidden window of the driver tests is made on Windows only";
#else
	// the programs are static objects of the engine (see runInOwnProcess)
	const TOwnProcess own = runInOwnProcess(testing::UnitTest::GetInstance()->current_test_info()->test_suite_name(), "refusedVertexPrograms");
	if (own == SkippedElsewhere)
		GTEST_SKIP() << "skipped in its own process";
	if (own == RanElsewhere)
		return;
	CLogCapture log;
	log.attach();
	std::map<std::string, CBitmap> with, without, refused;
	// with the programs: the mesh that no light reaches, whose program is not begun (CMeshVPPerPixelLight::begin), is
	// drawn as without vertex programs, not with what the mesh before it set
	{
		CSceneDisplay display;
		if (!display.open(D, 0, false))
		{
			if (!display.Skip.empty())
				GTEST_SKIP() << display.Skip;
			FAIL() << display.Error;
		}
		drawScenesOfPrograms(display, testDriverName(D), "with", with);
		const std::vector<std::string> problems = problemLines(log.lines());
		for (size_t i = 0; i < problems.size(); ++i)
			ADD_FAILURE() << "log of the display with the programs: " << problems[i];
	}
	// the reference: a display whose vertex programs are disabled (OpenGL 3 has none such)
	const bool hasReference = D == TestDriverOpenGl || D == TestDriverDirect3d;
	if (hasReference)
	{
		CSceneDisplay display;
		if (!display.open(D, 0, true))
		{
			if (!display.Skip.empty())
				GTEST_SKIP() << display.Skip;
			FAIL() << display.Error;
		}
		drawScenesOfPrograms(display, testDriverName(D), "without", without);
	}
	const size_t logStart = log.size();
	checkRefusedVertexPrograms<D>(0, "refused", refused);
	if (D == TestDriverOpenGl3)
	{
		std::map<std::string, CBitmap> perMaterial;
		checkRefusedVertexPrograms<D>(IDriver::DiagnosticPerMaterialPrograms, "refused_per_material", perMaterial);
	}
	// (the wind tree says once that it draws its mesh blocks without a program)
	const std::vector<std::string> problems = problemLines(log.lines(logStart));
	uint windTree = 0;
	for (size_t i = 0; i < problems.size(); ++i)
	{
		if (problems[i].find("WindTree: compileVertexProgram failed") != std::string::npos)
			++windTree;
		else
			ADD_FAILURE() << "log: " << problems[i];
	}
	EXPECT_LE(windTree, D == TestDriverOpenGl3 ? 2u : 1u) << "lines of the wind tree, one for each display";
	if (hasReference)
	{
		uint differing = 0;
		for (uint y = 0; y < s_Size; ++y)
			for (uint x = s_Size * 7 / 16; x < s_Size; ++x)
				differing += nearColor(pixelAt(with["per_pixel_lit"], x, y), pixelAt(without["per_pixel_lit"], x, y), 3) ? 0 : 1;
		EXPECT_EQ(differing, 0u) << "the mesh that no light reaches is drawn otherwise than without vertex programs";
	}
	for (const std::pair<const std::string, CBitmap> &picture : without)
	{
		// (left out of the second frame above; Direct3D learns of its disabled programs there)
		if (picture.first == "water, second frame")
			continue;
		EXPECT_EQ(countDiffering(picture.second, refused[picture.first], 3), 0u) << picture.first << ": drawn otherwise than without vertex programs";
	}
	log.detach();
#endif
}

} // namespace

// ***************************************************************************

// One test for each driver: the tests of a driver run together, the legacy OpenGL driver first
#define NL_DRIVER_TEST(name, function)                   \
	TEST_F(CUTDriverOpenGl, name) { function(*this); }   \
	TEST_F(CUTDriverOpenGl3, name) { function(*this); }  \
	TEST_F(CUTDriverDirect3d, name) { function(*this); } \
	TEST_F(CUTDriverOpenGlEs3, name) { function(*this); }

NL_DRIVER_TEST(startup, testStartup)
NL_DRIVER_TEST(driverReport, testDriverReport)
NL_DRIVER_TEST(programVariants, testProgramVariants)
NL_DRIVER_TEST(uniqueProgramSources, testUniqueProgramSources)
NL_DRIVER_TEST(lesserContexts, testLesserContexts)
NL_DRIVER_TEST(displayAgain, testDisplayAgain)
NL_DRIVER_TEST(releaseKeepsContext, testReleaseKeepsContext)
NL_DRIVER_TEST(unlinkablePair, testUnlinkablePair)
NL_DRIVER_TEST(separableFallback, testSeparableFallback)
NL_DRIVER_TEST(releaseWithLinkedPrograms, testReleaseWithLinkedPrograms)
NL_DRIVER_TEST(linkedVersionLines, testLinkedVersionLines)
NL_DRIVER_TEST(deviceLights, testDeviceLights)
NL_DRIVER_TEST(noPixelShaders, testNoPixelShaders)
NL_DRIVER_TEST(readBack, testReadBack)
NL_DRIVER_TEST(clipPlane, testClipPlane)
NL_DRIVER_TEST(materialCases, testMaterialCases)
NL_DRIVER_TEST(perMaterialCases, testPerMaterialCases)
NL_DRIVER_TEST(perMaterialClip, testPerMaterialClip)
NL_DRIVER_TEST(perMaterialEngineVertexPrograms, testPerMaterialEngineVertexPrograms)
NL_DRIVER_TEST(occlusionQuery, testOcclusionQuery)
NL_DRIVER_TEST(renderTarget, testRenderTarget)
NL_DRIVER_TEST(renderTargetsReleased, testRenderTargetsReleased)
NL_DRIVER_TEST(refusedProgramObjects, testRefusedProgramObjects)
NL_DRIVER_TEST(refusedOverActive, testRefusedOverActive)
NL_DRIVER_TEST(programObjectsReleased, testProgramObjectsReleased)
NL_DRIVER_TEST(objectsReleasedInTheirContext, testObjectsReleasedInTheirContext)
NL_DRIVER_TEST(bufferWrittenInItsContext, testBufferWrittenInItsContext)
NL_DRIVER_TEST(staticVerticesInBuffer, testStaticVerticesInBuffer)
NL_DRIVER_TEST(compressedTextures, testCompressedTextures)
NL_DRIVER_TEST(cubeFaces, testCubeFaces)
NL_DRIVER_TEST(drawOnDisplayAgain, testDrawOnDisplayAgain)
NL_DRIVER_TEST(cubeFaceInPlaces, testCubeFaceInPlaces)
NL_DRIVER_TEST(grayTextures, testGrayTextures)
NL_DRIVER_TEST(cubeMipMaps, testCubeMipMaps)
NL_DRIVER_TEST(cubesOfOtherPrograms, testCubesOfOtherPrograms)
NL_DRIVER_TEST(textureMipMaps, testTextureMipMaps)
NL_DRIVER_TEST(states, testStates)
NL_DRIVER_TEST(streamedVertices, testStreamedVertices)
NL_DRIVER_TEST(rawStart, testRawStart)
NL_DRIVER_TEST(perMaterialRawStart, testPerMaterialRawStart)
NL_DRIVER_TEST(antiAlias, testAntiAlias)
NL_DRIVER_TEST(stateAfterLightmap, testStateAfterLightmap)
NL_DRIVER_TEST(stateAfterLightTable, testStateAfterLightTable)
NL_DRIVER_TEST(lightmapFactors, testLightmapFactors)
NL_DRIVER_TEST(viewSetup, testViewSetup)
NL_DRIVER_TEST(windTree, testWindTree)
NL_DRIVER_TEST(flareFade, testFlareFade)
NL_DRIVER_TEST(flareFadeLateResults, testFlareFadeLateResults)
NL_DRIVER_TEST(engineVertexPrograms, testEngineVertexPrograms)
NL_DRIVER_TEST(programOfAReleasedDriver, testProgramOfAReleasedDriver)
NL_DRIVER_TEST(programRefusedByAReleasedDriver, testProgramRefusedByAReleasedDriver)
NL_DRIVER_TEST(programRefusedByTheDisplayBefore, testProgramRefusedByTheDisplayBefore)
NL_DRIVER_TEST(nelvpRefusedAgain, testNelVPRefusedAgain)
NL_DRIVER_TEST(insertRefused, testInsertRefused)
NL_DRIVER_TEST(nelvpBuiltOnce, testNelVPBuiltOnce)
NL_DRIVER_TEST(nelvpBesideUntakenSource, testNelVPBesideUntakenSource)
NL_DRIVER_TEST(uniformsOfARefusedProgram, testUniformsOfARefusedProgram)
NL_DRIVER_TEST(programWithoutTakenSource, testProgramWithoutTakenSource)
NL_DRIVER_TEST(profilesTaken, testProfilesTaken)
NL_DRIVER_TEST(noSourceTakenProfiles, testNoSourceTakenProfiles)
NL_DRIVER_TEST(pixelProgramRefused, testPixelProgramRefused)
NL_DRIVER_TEST(vertexProgramRefused, testVertexProgramRefused)
NL_DRIVER_TEST(perPixelLitMesh, testPerPixelLitMesh)
NL_DRIVER_TEST(perPixelLitInstances, testPerPixelLitInstances)
NL_DRIVER_TEST(unlightableMesh, testUnlightableMesh)
NL_DRIVER_TEST(refusedVertexPrograms, testRefusedVertexPrograms)
NL_DRIVER_TEST(streamedShapes, testStreamedShapes)
NL_DRIVER_TEST(drawCost, testDrawCost)
NL_DRIVER_TEST(multiLodKeptPasses, testMultiLodKeptPasses)
NL_DRIVER_TEST(multiLodFadedCoarseLevel, testMultiLodFadedCoarseLevel)
NL_DRIVER_TEST(multiLodBlendingLevelPass, testMultiLodBlendingLevelPass)
NL_DRIVER_TEST(multiLodFlatCount, testMultiLodFlatCount)
NL_DRIVER_TEST(multiLodCountBeyondLastLevel, testMultiLodCountBeyondLastLevel)
NL_DRIVER_TEST(multiLodSlotWithoutMesh, testMultiLodSlotWithoutMesh)
NL_DRIVER_TEST(multiLodBlendingMaterials, testMultiLodBlendingMaterials)
NL_DRIVER_TEST(gpuGeomorph, testGPUGeomorph)
