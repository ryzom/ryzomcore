/**
 * \file ut_3d_driver_support.h
 * \brief What the driver tests share: the drivers in a window that is never shown, their log, the GL debug
 * messages, simple geometry and pictures.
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

#ifndef NL_UT_3D_DRIVER_SUPPORT_H
#define NL_UT_3D_DRIVER_SUPPORT_H

#include <nel/misc/types_nl.h>
#include <nel/misc/bitmap.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/matrix.h>
#include <nel/misc/mutex.h>
#include <nel/misc/rgba.h>
#include <nel/misc/vector.h>

#include <nel/3d/driver.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/vertex_buffer.h>

#include <string>
#include <vector>

/// The drivers the tests run, in the order they run: the legacy OpenGL driver first, its pictures are
/// the reference of the others.
enum TTestDriver
{
	TestDriverOpenGl,
	TestDriverOpenGl3,
	TestDriverDirect3d,
	TestDriverOpenGlEs3,
	TestDriverCount
};

const char *testDriverName(TTestDriver driver);

/// Where the tests write their logs and pictures: nel_3d_driver_it in the working directory.
std::string testOutputDir();

/// A top level window that is never shown, with a child window a driver draws into (Windows only).
class CHiddenWindow
{
public:
	CHiddenWindow(int width, int height);
	~CHiddenWindow();
	bool isValid() const;
	const std::string &error() const { return m_Error; }
	nlWindow child() const { return m_Child; }

private:
	nlWindow m_TopLevel;
	nlWindow m_Child;
	std::string m_Error;
};

/// Every line of the NeL logs (debug, info, warning, error, assert) while it is attached.
class CLogCapture : public NLMISC::IDisplayer
{
public:
	struct CLine
	{
		NLMISC::CLog::TLogType Type;
		std::string Text;
	};

	CLogCapture();
	~CLogCapture() NL_OVERRIDE;
	void attach();
	void detach();
	size_t size() const;
	/// The lines from index first on
	std::vector<CLine> lines(size_t first = 0) const;

protected:
	void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) NL_OVERRIDE;

private:
	mutable NLMISC::CMutex m_Mutex;
	std::vector<CLine> m_Lines;
	bool m_Attached;
};

/// One message of the GL debug output (KHR_debug)
struct CGlDebugMessage
{
	uint32 Source;
	uint32 Type;
	uint32 Id;
	uint32 Severity;
	std::string Text;
};

/// A driver in a hidden window (or off-screen for the OpenGL ES 3.0 driver), with its log.
class CTestDriver
{
public:
	CTestDriver();
	~CTestDriver();

	/** Creates the driver and sets its display. Returns false with skipReason set when this machine or build has no
	 * such driver (the DLL is not there, or the driver cannot make a context here), false with error set when the
	 * driver is there and fails. */
	bool open(TTestDriver type, uint32 width, uint32 height, std::string &skipReason, std::string &error, sint8 antiAlias = -1,
	    uint32 diagnostics = NL3D::IDriver::DiagnosticDebugOutput);
	void close();
	/// IDriver::disableHardwareTextureShader() before the display is set, as the client does with DisableTextureShdr
	bool DisableTextureShaders;
	/// IDriver::disableHardwareVertexProgram() before the display is set, as the client does with DisableVtxProgram
	bool DisableVertexPrograms;
	/** Releases the display of the driver and sets one again on the same driver object and window, with other
	 * diagnostic options; false with error set when it is refused. */
	bool displayAgain(uint32 diagnostics, std::string &error);

	TTestDriver type() const { return m_Type; }
	NL3D::IDriver *driver() const { return m_Driver; }
	/// The window the driver draws into, when the test made it (Windows), else EmptyWindow
	nlWindow window() const { return m_Window ? m_Window->child() : EmptyWindow; }
	uint32 width() const { return m_Width; }
	uint32 height() const { return m_Height; }
	/// The log, attached from before the driver was created to its release
	CLogCapture &log() { return m_Log; }
	/// The lines the driver logged while it was created and its display set
	const std::vector<CLogCapture::CLine> &startupLog() const { return m_StartupLog; }
	/// GL debug messages so far (OpenGL drivers only, from the end of setDisplay on)
	std::vector<CGlDebugMessage> debugMessages(size_t first = 0) const;
	size_t debugMessageCount() const;
	/// Whether the GL debug output of the context is caught by the tests (for a driver that has no debug output
	/// of its own: the messages of the others are in their log, see IDriver::DiagnosticDebugOutput)
	bool debugOutputEnabled() const { return m_DebugOutput; }
	/// The diagnostic options the driver has (IDriver::setDiagnostics)
	uint32 diagnostics() const { return m_Diagnostics; }
	/// GL_VENDOR, GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION (OpenGL drivers)
	const std::string &glStrings() const { return m_GlStrings; }

	void addDebugMessage(const CGlDebugMessage &message);

private:
	void enableGlDebugOutput();

	TTestDriver m_Type;
	NL3D::IDriver *m_Driver;
	CHiddenWindow *m_Window;
	uint32 m_Width;
	uint32 m_Height;
	CLogCapture m_Log;
	std::vector<CLogCapture::CLine> m_StartupLog;
	mutable NLMISC::CMutex m_DebugMutex;
	std::vector<CGlDebugMessage> m_DebugMessages;
	bool m_DebugOutput;
	uint32 m_Diagnostics;
	std::string m_GlStrings;
};

/// A view of the square x and z from -1 to 1 at y = 0, seen from y < 0, x to the right, z up (orthographic)
void setupFrontView(NL3D::IDriver *drv, uint32 width, uint32 height);
/// A perspective view of the origin from the front, above and to the left; extended: set up as the scene does, with
/// setupViewMatrixEx and the camera position
void setupPerspectiveView(NL3D::IDriver *drv, uint32 width, uint32 height, bool extended = false);

/// Vertex format bits for the geometry builders
enum TTestVertexFormat
{
	TestVertexNormal = 1,
	TestVertexColor = 2,
	TestVertexUV0 = 4,
	TestVertexUV1 = 8,
	TestVertexSecondaryColor = 16,
	// with TestVertexColor, the colours of a sphere have an alpha from 255 at its top to 40 at its bottom (else 255)
	TestVertexColorAlpha = 32
};

/// A rectangle in the plane y = depth, from (x0, z0) to (x1, z1), facing -y, as a grid of cells x cells
void buildRect(NL3D::CVertexBuffer &vb, NL3D::CIndexBuffer &ib, float x0, float z0, float x1, float z1, float depth, uint cells, uint format,
    NLMISC::CRGBA color0 = NLMISC::CRGBA::White, NLMISC::CRGBA color1 = NLMISC::CRGBA::White,
    NL3D::CVertexBuffer::TBufferUsage usage = NL3D::CVertexBuffer::Immutable);
/// A sphere around the origin
void buildSphere(NL3D::CVertexBuffer &vb, NL3D::CIndexBuffer &ib, float radius, uint slices, uint stacks, uint format);

/// A colour as RGBA from a bitmap, x from the left, y from the top
NLMISC::CRGBA pixelAt(const NLMISC::CBitmap &bitmap, uint x, uint y);
bool nearColor(const NLMISC::CRGBA &a, const NLMISC::CRGBA &b, int tolerance);
/// Mean absolute difference per channel (RGB) over the picture, and the share of pixels that differ by more than tolerance
void compareBitmaps(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b, int tolerance, double &meanDifference, double &differingShare);
/** The largest difference of a channel that more than share of the pixels have: with 0, the largest difference of
 * all the pixels; with 0.005, the difference that at most 0.5 % of the pixels exceed. 255 for pictures of other sizes. */
int differenceOverShare(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b, double share);
/// The pixels of which a channel differs by more than tolerance
uint countDiffering(const NLMISC::CBitmap &a, const NLMISC::CBitmap &b, int tolerance);
bool isUniform(const NLMISC::CBitmap &bitmap);
/// Whether this build makes the module of the driver (the test is built with it): a module it makes must load
bool testDriverBuilt(TTestDriver driver);
/// Saves a picture as TGA in the output directory
void savePicture(const NLMISC::CBitmap &bitmap, const std::string &name);
/// Writes text into a file of the output directory
void saveText(const std::string &text, const std::string &name);

#endif // NL_UT_3D_DRIVER_SUPPORT_H
