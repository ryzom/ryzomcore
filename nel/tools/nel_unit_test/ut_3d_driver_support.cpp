/**
 * \file ut_3d_driver_support.cpp
 * \brief See ut_3d_driver_support.h.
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

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include <nel/3d/dru.h>
#include <nel/3d/frustum.h>
#include <nel/3d/scissor.h>
#include <nel/3d/viewport.h>

#include <cmath>
#include <cstdlib>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace NLMISC;
using namespace NL3D;

const char *testDriverName(TTestDriver driver)
{
	switch (driver)
	{
	case TestDriverOpenGl:
		return "OpenGL";
	case TestDriverOpenGl3:
		return "OpenGL3";
	case TestDriverDirect3d:
		return "Direct3D";
	case TestDriverOpenGlEs3:
		return "OpenGLES3";
	default:
		return "?";
	}
}

std::string testOutputDir()
{
	static std::string s_Dir;
	if (s_Dir.empty())
	{
		s_Dir = CPath::standardizePath(CPath::getCurrentPath()) + "nel_3d_driver_it/";
		CFile::createDirectoryTree(s_Dir);
	}
	return s_Dir;
}

// ***************************************************************************

CHiddenWindow::CHiddenWindow(int width, int height)
    : m_TopLevel(EmptyWindow)
    , m_Child(EmptyWindow)
{
#ifdef NL_OS_WINDOWS
	WNDCLASSEXW windowClass;
	memset(&windowClass, 0, sizeof(windowClass));
	windowClass.cbSize = sizeof(windowClass);
	windowClass.style = CS_DBLCLKS;
	windowClass.lpfnWndProc = DefWindowProcW;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = L"nl_3d_driver_test_hidden_window";
	RegisterClassExW(&windowClass);
	// no WS_VISIBLE on the top level window, and nothing ever shows it
	HWND topLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
	    nullptr, nullptr, windowClass.hInstance, nullptr);
	m_TopLevel = topLevel;
	if (topLevel)
		m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width, height,
		    topLevel, nullptr, windowClass.hInstance, nullptr);
	if (!m_Child)
		m_Error = toString("The hidden window could not be made (error %u)", (uint)GetLastError());
#else
	(void)width;
	(void)height;
	m_Error = "The hidden window of the driver tests is made on Windows only";
#endif
}

CHiddenWindow::~CHiddenWindow()
{
#ifdef NL_OS_WINDOWS
	if (m_TopLevel)
		DestroyWindow((HWND)m_TopLevel);
#endif
}

bool CHiddenWindow::isValid() const
{
#ifdef NL_OS_WINDOWS
	return m_Child != EmptyWindow && !IsWindowVisible((HWND)m_TopLevel);
#else
	return false;
#endif
}

// ***************************************************************************

CLogCapture::CLogCapture()
    : IDisplayer("nl_3d_driver_test_capture")
    , m_Mutex("CLogCapture")
    , m_Attached(false)
{
}

CLogCapture::~CLogCapture()
{
	detach();
}

void CLogCapture::attach()
{
	if (m_Attached)
		return;
	createDebug();
	DebugLog->addDisplayer(this, true);
	InfoLog->addDisplayer(this, true);
	WarningLog->addDisplayer(this, true);
	ErrorLog->addDisplayer(this, true);
	AssertLog->addDisplayer(this, true);
	m_Attached = true;
}

void CLogCapture::detach()
{
	if (!m_Attached)
		return;
	DebugLog->removeDisplayer(this);
	InfoLog->removeDisplayer(this);
	WarningLog->removeDisplayer(this);
	ErrorLog->removeDisplayer(this);
	AssertLog->removeDisplayer(this);
	m_Attached = false;
}

size_t CLogCapture::size() const
{
	CAutoMutex<CMutex> lock(m_Mutex);
	return m_Lines.size();
}

std::vector<CLogCapture::CLine> CLogCapture::lines(size_t first) const
{
	CAutoMutex<CMutex> lock(m_Mutex);
	if (first >= m_Lines.size())
		return std::vector<CLine>();
	return std::vector<CLine>(m_Lines.begin() + first, m_Lines.end());
}

void CLogCapture::doDisplay(const CLog::TDisplayInfo &args, const char *message)
{
	CLine line;
	line.Type = args.LogType;
	line.Text = message ? message : "";
	while (!line.Text.empty() && (line.Text[line.Text.size() - 1] == '\n' || line.Text[line.Text.size() - 1] == '\r'))
		line.Text.resize(line.Text.size() - 1);
	CAutoMutex<CMutex> lock(m_Mutex);
	m_Lines.push_back(line);
}

// ***************************************************************************

#ifdef NL_OS_WINDOWS
namespace {

#define NL_UT_GL_VENDOR 0x1F00
#define NL_UT_GL_RENDERER 0x1F01
#define NL_UT_GL_VERSION 0x1F02
#define NL_UT_GL_SHADING_LANGUAGE_VERSION 0x8B8C
#define NL_UT_GL_DEBUG_OUTPUT 0x92E0
#define NL_UT_GL_DEBUG_OUTPUT_SYNCHRONOUS 0x8242
#define NL_UT_GL_DONT_CARE 0x1100

typedef void(APIENTRY *TGlDebugProc)(unsigned source, unsigned type, unsigned id, unsigned severity, int length, const char *message, const void *userParam);
typedef void(APIENTRY *TGlDebugMessageCallback)(TGlDebugProc callback, const void *userParam);
typedef void(APIENTRY *TGlDebugMessageControl)(unsigned source, unsigned type, unsigned severity, int count, const unsigned *ids, unsigned char enabled);
typedef void(APIENTRY *TGlEnable)(unsigned cap);
typedef const unsigned char *(APIENTRY *TGlGetString)(unsigned name);
typedef PROC(WINAPI *TWglGetProcAddress)(LPCSTR name);
typedef void *(APIENTRY *TEglGetProcAddress)(const char *name);

void APIENTRY testDebugCallback(unsigned source, unsigned type, unsigned id, unsigned severity, int length, const char *message, const void *userParam)
{
	CTestDriver *driver = (CTestDriver *)userParam;
	CGlDebugMessage m;
	m.Source = source;
	m.Type = type;
	m.Id = id;
	m.Severity = severity;
	if (message)
		m.Text = (length >= 0) ? std::string(message, (size_t)length) : std::string(message);
	driver->addDebugMessage(m);
}

} // namespace
#endif

CTestDriver::CTestDriver()
    : DisableTextureShaders(false)
    , DisableVertexPrograms(false)
    , m_Type(TestDriverCount)
    , m_Driver(nullptr)
    , m_Window(nullptr)
    , m_Width(0)
    , m_Height(0)
    , m_DebugMutex("CTestDriver")
    , m_DebugOutput(false)
    , m_Diagnostics(0)
{
}

CTestDriver::~CTestDriver()
{
	close();
}

bool CTestDriver::open(TTestDriver type, uint32 width, uint32 height, std::string &skipReason, std::string &error, sint8 antiAlias,
    uint32 diagnostics)
{
	close();
	m_Type = type;
	m_Width = width;
	m_Height = height;
	m_Log.attach();
	size_t logStart = m_Log.size();

#ifndef NL_OS_WINDOWS
	skipReason = "the driver tests make their hidden window on Windows only";
	return false;
#else
	if (type == TestDriverDirect3d || type == TestDriverOpenGl || type == TestDriverOpenGl3)
	{
		m_Window = new CHiddenWindow((int)width, (int)height);
		if (!m_Window->isValid())
		{
			error = m_Window->error();
			return false;
		}
	}

	try
	{
		switch (type)
		{
		case TestDriverOpenGl:
			m_Driver = CDRU::createGlDriver();
			break;
		case TestDriverOpenGl3:
			m_Driver = CDRU::createGl3Driver();
			break;
		case TestDriverDirect3d:
			m_Driver = CDRU::createD3DDriver();
			break;
		case TestDriverOpenGlEs3:
			m_Driver = CDRU::createGlEs3Driver();
			break;
		default:
			break;
		}
	}
	catch (const Exception &e)
	{
		// a module that this build makes must load: one that is not there is a fault of the build or of its setup
		if (testDriverBuilt(type))
			error = toString("the %s driver, which this build makes, cannot be loaded: %s", testDriverName(type), e.what());
		else
			skipReason = toString("this build has no %s driver: %s", testDriverName(type), e.what());
		return false;
	}
	if (!m_Driver)
	{
		if (testDriverBuilt(type))
			error = toString("the %s driver, which this build makes, gives no driver", testDriverName(type));
		else
			skipReason = toString("this build has no %s driver", testDriverName(type));
		return false;
	}
	if (!m_Driver->init())
	{
		error = toString("the %s driver refused to start", testDriverName(type));
		return false;
	}

	if (DisableTextureShaders)
		m_Driver->disableHardwareTextureShader();
	if (DisableVertexPrograms)
		m_Driver->disableHardwareVertexProgram();
	m_Diagnostics = m_Driver->setDiagnostics(diagnostics);
	GfxMode mode((uint16)width, (uint16)height, 32, true, type == TestDriverOpenGlEs3, 0, antiAlias);
	bool displayed = false;
	try
	{
		displayed = m_Driver->setDisplay(m_Window ? m_Window->child() : EmptyWindow, mode, false, false);
	}
	catch (const Exception &e)
	{
		error = toString("setDisplay of the %s driver threw: %s", testDriverName(type), e.what());
	}
	if (!displayed)
	{
		if (error.empty())
			error = toString("the %s driver has no display of %ux%u here (see its log)", testDriverName(type), width, height);
		m_StartupLog = m_Log.lines(logStart);
		return false;
	}
	m_Driver->activate();
	if (m_Window)
	{
		// The driver learns the size of a window it did not create from WM_SIZE, which reaches it only through
		// its window procedure: the owner of the window hands it over (as the material editor does)
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)m_Driver->getWindowProc();
		if (proc)
			proc(m_Driver, (HWND)m_Window->child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(width, height));
	}
	m_StartupLog = m_Log.lines(logStart);

	// the drivers with a debug output of their own put its messages in their log
	if (type != TestDriverDirect3d && !(m_Diagnostics & IDriver::DiagnosticDebugOutput))
		enableGlDebugOutput();
	return true;
#endif
}

bool CTestDriver::displayAgain(uint32 diagnostics, std::string &error)
{
#ifndef NL_OS_WINDOWS
	error = "the driver tests make their hidden window on Windows only";
	return false;
#else
	if (!m_Driver)
	{
		error = "no driver to set a display again";
		return false;
	}
	const size_t logStart = m_Log.size();
	m_Driver->release();
	if (!m_Driver->init())
	{
		error = toString("the %s driver refused to start again", testDriverName(m_Type));
		return false;
	}
	m_Diagnostics = m_Driver->setDiagnostics(diagnostics);
	GfxMode mode((uint16)m_Width, (uint16)m_Height, 32, true, m_Type == TestDriverOpenGlEs3, 0, -1);
	bool displayed = false;
	try
	{
		displayed = m_Driver->setDisplay(m_Window ? m_Window->child() : EmptyWindow, mode, false, false);
	}
	catch (const Exception &e)
	{
		error = toString("setDisplay of the %s driver threw: %s", testDriverName(m_Type), e.what());
	}
	m_StartupLog = m_Log.lines(logStart);
	if (!displayed)
	{
		if (error.empty())
			error = toString("the %s driver has no display of %ux%u here (see its log)", testDriverName(m_Type), m_Width, m_Height);
		return false;
	}
	m_Driver->activate();
	if (m_Window)
	{
		typedef void (*TWindowProc)(IDriver *, HWND, UINT, WPARAM, LPARAM);
		TWindowProc proc = (TWindowProc)m_Driver->getWindowProc();
		if (proc)
			proc(m_Driver, (HWND)m_Window->child(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(m_Width, m_Height));
	}
	return true;
#endif
}

void CTestDriver::enableGlDebugOutput()
{
#ifdef NL_OS_WINDOWS
	TGlEnable glEnableProc = nullptr;
	TGlGetString glGetStringProc = nullptr;
	TGlDebugMessageCallback callback = nullptr;
	TGlDebugMessageControl control = nullptr;
	if (m_Type == TestDriverOpenGlEs3)
	{
		HMODULE egl = GetModuleHandleA("libEGL.dll");
		HMODULE gles = GetModuleHandleA("libGLESv2.dll");
		if (!egl || !gles)
			return;
		TEglGetProcAddress getProc = (TEglGetProcAddress)GetProcAddress(egl, "eglGetProcAddress");
		glEnableProc = (TGlEnable)GetProcAddress(gles, "glEnable");
		glGetStringProc = (TGlGetString)GetProcAddress(gles, "glGetString");
		if (getProc)
		{
			callback = (TGlDebugMessageCallback)getProc("glDebugMessageCallbackKHR");
			control = (TGlDebugMessageControl)getProc("glDebugMessageControlKHR");
		}
	}
	else
	{
		HMODULE gl = GetModuleHandleA("opengl32.dll");
		if (!gl)
			return;
		TWglGetProcAddress getProc = (TWglGetProcAddress)GetProcAddress(gl, "wglGetProcAddress");
		glEnableProc = (TGlEnable)GetProcAddress(gl, "glEnable");
		glGetStringProc = (TGlGetString)GetProcAddress(gl, "glGetString");
		if (getProc)
		{
			callback = (TGlDebugMessageCallback)getProc("glDebugMessageCallback");
			control = (TGlDebugMessageControl)getProc("glDebugMessageControl");
			if (!callback)
			{
				callback = (TGlDebugMessageCallback)getProc("glDebugMessageCallbackARB");
				control = (TGlDebugMessageControl)getProc("glDebugMessageControlARB");
			}
		}
	}
	if (glGetStringProc)
	{
		const unsigned names[4] = { NL_UT_GL_VENDOR, NL_UT_GL_RENDERER, NL_UT_GL_VERSION, NL_UT_GL_SHADING_LANGUAGE_VERSION };
		const char *labels[4] = { "GL_VENDOR", "GL_RENDERER", "GL_VERSION", "GL_SHADING_LANGUAGE_VERSION" };
		for (uint i = 0; i < 4; ++i)
		{
			const unsigned char *s = glGetStringProc(names[i]);
			m_GlStrings += toString("%s: %s\n", labels[i], s ? (const char *)s : "(null)");
		}
	}
	if (callback && glEnableProc)
	{
		glEnableProc(NL_UT_GL_DEBUG_OUTPUT);
		glEnableProc(NL_UT_GL_DEBUG_OUTPUT_SYNCHRONOUS);
		if (control)
			control(NL_UT_GL_DONT_CARE, NL_UT_GL_DONT_CARE, NL_UT_GL_DONT_CARE, 0, nullptr, 1);
		callback(testDebugCallback, this);
		m_DebugOutput = true;
	}
#endif
}

void CTestDriver::addDebugMessage(const CGlDebugMessage &message)
{
	CAutoMutex<CMutex> lock(m_DebugMutex);
	m_DebugMessages.push_back(message);
}

std::vector<CGlDebugMessage> CTestDriver::debugMessages(size_t first) const
{
	CAutoMutex<CMutex> lock(m_DebugMutex);
	if (first >= m_DebugMessages.size())
		return std::vector<CGlDebugMessage>();
	return std::vector<CGlDebugMessage>(m_DebugMessages.begin() + first, m_DebugMessages.end());
}

size_t CTestDriver::debugMessageCount() const
{
	CAutoMutex<CMutex> lock(m_DebugMutex);
	return m_DebugMessages.size();
}

void CTestDriver::close()
{
	if (m_Driver)
	{
		// (the debug callback of the tests goes with the context)
		m_Driver->release();
		delete m_Driver;
		m_Driver = nullptr;
	}
	delete m_Window;
	m_Window = nullptr;
	m_DebugOutput = false;
	m_Log.detach();
}

// ***************************************************************************

namespace {

CMatrix lookAt(const CVector &eye, const CVector &target, const CVector &up)
{
	CVector jj = (target - eye).normed();
	CVector ii = (jj ^ up).normed();
	CVector kk = ii ^ jj;
	CMatrix camWorld;
	camWorld.setRot(ii, jj, kk, true);
	camWorld.setPos(eye);
	CMatrix viewMatrix = camWorld;
	viewMatrix.invert();
	return viewMatrix;
}

void fullViewport(IDriver *drv)
{
	CScissor scissor;
	scissor.initFullScreen();
	drv->setupScissor(scissor);
	CViewport viewport;
	viewport.initFullScreen();
	drv->setupViewport(viewport);
}

} // namespace

void setupFrontView(IDriver *drv, uint32 width, uint32 height)
{
	(void)width;
	(void)height;
	fullViewport(drv);
	drv->setFrustum(-1.f, 1.f, -1.f, 1.f, 1.f, 10.f, false);
	drv->setupViewMatrix(lookAt(CVector(0.f, -5.f, 0.f), CVector::Null, CVector::K));
	CMatrix model;
	model.identity();
	drv->setupModelMatrix(model);
}

void setupPerspectiveView(IDriver *drv, uint32 width, uint32 height, bool extended)
{
	fullViewport(drv);
	CFrustum frustum;
	frustum.initPerspective(float(Pi / 3.0), float(width) / float(height), 0.5f, 50.f);
	drv->setFrustum(frustum.Left, frustum.Right, frustum.Bottom, frustum.Top, frustum.Near, frustum.Far, frustum.Perspective);
	const CVector eye(-3.f, -4.f, 2.5f);
	if (extended)
		drv->setupViewMatrixEx(lookAt(eye, CVector::Null, CVector::K), eye);
	else
		drv->setupViewMatrix(lookAt(eye, CVector::Null, CVector::K));
	CMatrix model;
	model.identity();
	drv->setupModelMatrix(model);
}

namespace {

uint16 vertexFlags(uint format)
{
	uint16 flags = CVertexBuffer::PositionFlag;
	if (format & TestVertexNormal)
		flags |= CVertexBuffer::NormalFlag;
	if (format & TestVertexColor)
		flags |= CVertexBuffer::PrimaryColorFlag;
	if (format & TestVertexSecondaryColor)
		flags |= CVertexBuffer::SecondaryColorFlag;
	if (format & TestVertexUV0)
		flags |= CVertexBuffer::TexCoord0Flag;
	if (format & TestVertexUV1)
		flags |= CVertexBuffer::TexCoord1Flag;
	return flags;
}

CRGBA lerpColor(CRGBA a, CRGBA b, float t)
{
	CRGBA c;
	c.blendFromui(a, b, (uint)(t * 256.f));
	return c;
}

} // namespace

void buildRect(CVertexBuffer &vb, CIndexBuffer &ib, float x0, float z0, float x1, float z1, float depth, uint cells, uint format, CRGBA color0, CRGBA color1,
    CVertexBuffer::TBufferUsage usage)
{
	vb.setVertexFormat(vertexFlags(format));
	vb.setBufferUsage(usage, false);
	vb.setNumVertices((cells + 1) * (cells + 1));
	ib.setFormat(NL_DEFAULT_INDEX_BUFFER_FORMAT);
	ib.setBufferUsage(CIndexBuffer::Immutable, false);
	ib.setNumIndexes(cells * cells * 6);
	{
		CVertexBufferReadWrite vba;
		vb.lock(vba);
		for (uint j = 0; j <= cells; ++j)
		{
			float v = (float)j / (float)cells;
			for (uint i = 0; i <= cells; ++i)
			{
				float u = (float)i / (float)cells;
				uint idx = j * (cells + 1) + i;
				vba.setVertexCoord(idx, CVector(x0 + (x1 - x0) * u, depth, z0 + (z1 - z0) * v));
				if (format & TestVertexNormal)
					vba.setNormalCoord(idx, CVector(0.f, -1.f, 0.f));
				if (format & TestVertexColor)
					vba.setColor(idx, lerpColor(color0, color1, v));
				if (format & TestVertexSecondaryColor)
					vba.setSpecular(idx, lerpColor(color1, color0, u));
				if (format & TestVertexUV0)
					vba.setTexCoord(idx, 0, u, 1.f - v);
				if (format & TestVertexUV1)
					vba.setTexCoord(idx, 1, v, u);
			}
		}
	}
	{
		CIndexBufferReadWrite iba;
		ib.lock(iba);
		uint tri = 0;
		for (uint j = 0; j < cells; ++j)
		{
			for (uint i = 0; i < cells; ++i)
			{
				uint a = j * (cells + 1) + i;
				uint b = a + cells + 1;
				iba.setTri(tri * 3, a, a + 1, b);
				++tri;
				iba.setTri(tri * 3, a + 1, b + 1, b);
				++tri;
			}
		}
	}
}

void buildSphere(CVertexBuffer &vb, CIndexBuffer &ib, float radius, uint slices, uint stacks, uint format)
{
	vb.setVertexFormat(vertexFlags(format));
	vb.setBufferUsage(CVertexBuffer::Immutable, false);
	vb.setNumVertices((stacks + 1) * (slices + 1));
	ib.setFormat(NL_DEFAULT_INDEX_BUFFER_FORMAT);
	ib.setBufferUsage(CIndexBuffer::Immutable, false);
	ib.setNumIndexes(stacks * slices * 6);
	{
		CVertexBufferReadWrite vba;
		vb.lock(vba);
		for (uint j = 0; j <= stacks; ++j)
		{
			float phi = (float)Pi * (float)j / (float)stacks;
			for (uint i = 0; i <= slices; ++i)
			{
				float theta = 2.f * (float)Pi * (float)i / (float)slices;
				CVector n(sinf(phi) * cosf(theta), sinf(phi) * sinf(theta), cosf(phi));
				uint idx = j * (slices + 1) + i;
				vba.setVertexCoord(idx, n * radius);
				if (format & TestVertexNormal)
					vba.setNormalCoord(idx, n);
				if (format & TestVertexColor)
				{
					const uint8 alpha = (format & TestVertexColorAlpha) ? (uint8)(147.5f + 107.5f * n.z) : 255;
					vba.setColor(idx, CRGBA((uint8)(128 + 127 * n.x), (uint8)(128 + 127 * n.y), (uint8)(128 + 127 * n.z), alpha));
				}
				if (format & TestVertexSecondaryColor)
					vba.setSpecular(idx, CRGBA(64, 32, 0, 255));
				if (format & TestVertexUV0)
					vba.setTexCoord(idx, 0, (float)i / (float)slices * 4.f, (float)j / (float)stacks * 2.f);
				if (format & TestVertexUV1)
					vba.setTexCoord(idx, 1, (float)j / (float)stacks, (float)i / (float)slices);
			}
		}
	}
	{
		CIndexBufferReadWrite iba;
		ib.lock(iba);
		uint tri = 0;
		for (uint j = 0; j < stacks; ++j)
		{
			for (uint i = 0; i < slices; ++i)
			{
				uint a = j * (slices + 1) + i;
				uint b = a + slices + 1;
				iba.setTri(tri * 3, a, b, a + 1);
				++tri;
				iba.setTri(tri * 3, a + 1, b, b + 1);
				++tri;
			}
		}
	}
}

// ***************************************************************************

CRGBA pixelAt(const CBitmap &bitmap, uint x, uint y)
{
	return bitmap.getPixelColor((sint)x, (sint)y);
}

bool nearColor(const CRGBA &a, const CRGBA &b, int tolerance)
{
	return std::abs((int)a.R - (int)b.R) <= tolerance && std::abs((int)a.G - (int)b.G) <= tolerance && std::abs((int)a.B - (int)b.B) <= tolerance;
}

void compareBitmaps(const CBitmap &a, const CBitmap &b, int tolerance, double &meanDifference, double &differingShare)
{
	meanDifference = 255.0;
	differingShare = 1.0;
	if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight() || a.getWidth() == 0)
		return;
	double sum = 0.0;
	uint differing = 0;
	for (uint y = 0; y < a.getHeight(); ++y)
	{
		for (uint x = 0; x < a.getWidth(); ++x)
		{
			CRGBA pa = pixelAt(a, x, y);
			CRGBA pb = pixelAt(b, x, y);
			int dr = std::abs((int)pa.R - (int)pb.R);
			int dg = std::abs((int)pa.G - (int)pb.G);
			int db = std::abs((int)pa.B - (int)pb.B);
			sum += (double)(dr + dg + db) / 3.0;
			if (dr > tolerance || dg > tolerance || db > tolerance)
				++differing;
		}
	}
	double count = (double)a.getWidth() * (double)a.getHeight();
	meanDifference = sum / count;
	differingShare = (double)differing / count;
}

int differenceOverShare(const CBitmap &a, const CBitmap &b, double share)
{
	if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight() || a.getWidth() == 0)
		return 255;
	// the pixels by the largest difference of their channels
	uint histogram[256] = { 0 };
	for (uint y = 0; y < a.getHeight(); ++y)
	{
		for (uint x = 0; x < a.getWidth(); ++x)
		{
			CRGBA pa = pixelAt(a, x, y);
			CRGBA pb = pixelAt(b, x, y);
			int d = std::max(std::abs((int)pa.R - (int)pb.R), std::max(std::abs((int)pa.G - (int)pb.G), std::abs((int)pa.B - (int)pb.B)));
			++histogram[d];
		}
	}
	const double allowed = share * (double)a.getWidth() * (double)a.getHeight();
	uint above = 0;
	for (int d = 255; d > 0; --d)
	{
		above += histogram[d];
		if ((double)above > allowed)
			return d;
	}
	return 0;
}

uint countDiffering(const CBitmap &a, const CBitmap &b, int tolerance)
{
	if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight())
		return a.getWidth() * a.getHeight();
	uint count = 0;
	for (uint y = 0; y < a.getHeight(); ++y)
	{
		for (uint x = 0; x < a.getWidth(); ++x)
		{
			if (!nearColor(pixelAt(a, x, y), pixelAt(b, x, y), tolerance))
				++count;
		}
	}
	return count;
}

bool testDriverBuilt(TTestDriver driver)
{
	switch (driver)
	{
	case TestDriverOpenGl:
#ifdef NL_UT_DRIVER_OPENGL
		return true;
#else
		return false;
#endif
	case TestDriverOpenGl3:
#ifdef NL_UT_DRIVER_OPENGL3
		return true;
#else
		return false;
#endif
	case TestDriverDirect3d:
#ifdef NL_UT_DRIVER_DIRECT3D
		return true;
#else
		return false;
#endif
	case TestDriverOpenGlEs3:
#ifdef NL_UT_DRIVER_OPENGLES3
		return true;
#else
		return false;
#endif
	default:
		return false;
	}
}

bool isUniform(const CBitmap &bitmap)
{
	if (bitmap.getWidth() == 0)
		return true;
	CRGBA first = pixelAt(bitmap, 0, 0);
	for (uint y = 0; y < bitmap.getHeight(); ++y)
	{
		for (uint x = 0; x < bitmap.getWidth(); ++x)
		{
			if (!nearColor(pixelAt(bitmap, x, y), first, 2))
				return false;
		}
	}
	return true;
}

void savePicture(const CBitmap &bitmap, const std::string &name)
{
	if (bitmap.getWidth() == 0)
		return;
	CBitmap copy = bitmap;
	COFile file;
	if (file.open(testOutputDir() + name))
		copy.writeTGA(file, 24);
}

void saveText(const std::string &text, const std::string &name)
{
	COFile file;
	if (file.open(testOutputDir() + name, false, true))
		file.serialBuffer((uint8 *)text.data(), (uint)text.size());
}
