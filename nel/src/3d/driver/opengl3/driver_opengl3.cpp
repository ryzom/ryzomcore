// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2014-2015  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl3.h"
#include "driver_opengl3.h"
#include "driver_opengl3_extension.h"

// by default, we disable the windows menu keys (F10, ALT and ALT+SPACE key doesn't freeze or open the menu)
#define NL_DISABLE_MENU

#include "nel/3d/viewport.h"
#include "nel/3d/scissor.h"
#include "nel/3d/u_driver.h"
#include "nel/3d/vertex_buffer.h"
#include "nel/3d/light.h"
#include "nel/3d/index_buffer.h"
#include "nel/misc/rect.h"
#include "nel/misc/hierarchical_timer.h"
#include "nel/misc/dynloadlib.h"
#include "driver_opengl3_vertex_buffer.h"
#include "driver_opengl3_uniform_buffer.h"

#if NL3D_GL3_STREAM_STATS
#include <typeinfo>
#endif


using namespace std;
using namespace NLMISC;


#define NL3D_GL3_FRAME_IN_FLIGHT_DEBUG 0


// ***************************************************************************
// try to allocate 16Mo by default of AGP Ram.
#define	NL3D_DRV_VERTEXARRAY_AGP_INIT_SIZE		(16384*1024)



// ***************************************************************************
#ifndef NL_STATIC

#ifdef NL_OS_WINDOWS
// dllmain::
BOOL WINAPI DllMain(HINSTANCE hinstDLL,ULONG fdwReason,LPVOID lpvReserved)
{
	if (fdwReason == DLL_PROCESS_ATTACH)
	{
		// Yoyo: Vianney change: don't need to call initDebug() anymore.
		// initDebug();
	}
	return true;
}

#endif /* NL_OS_WINDOWS */

class CDriverGLNelLibrary : public INelLibrary {
	void onLibraryLoaded(bool firstTime) { }
	void onLibraryUnloaded(bool lastTime) { }
};
NLMISC_DECL_PURE_LIB(CDriverGLNelLibrary)

#endif /* #ifndef NL_STATIC */

namespace NL3D {

#ifdef NL_STATIC

#ifdef USE_OPENGLES3
IDriver* createGlEs3DriverInstance ()
{
	return new NLDRIVERGL3::CDriverGL3;
}
#else
IDriver* createGl3DriverInstance ()
{
	return new NLDRIVERGL3::CDriverGL3;
}
#endif

#else

#ifdef NL_OS_WINDOWS

#ifdef NL_COMP_MINGW
extern "C"
{
#endif

__declspec(dllexport) IDriver* NL3D_createIDriverInstance ()
{
	return new NLDRIVERGL3::CDriverGL3;
}

__declspec(dllexport) uint32 NL3D_interfaceVersion ()
{
	return IDriver::InterfaceVersion;
}

#ifdef NL_COMP_MINGW
}
#endif

#elif defined (NL_OS_UNIX)

extern "C"
{
	IDriver* NL3D_createIDriverInstance ()
	{
		return new NLDRIVERGL3::CDriverGL3;
	}

	uint32 NL3D_interfaceVersion ()
	{
		return IDriver::InterfaceVersion;
	}
}

#endif // NL_OS_WINDOWS

#endif // NL_STATIC

namespace NLDRIVERGL3 {

CMaterial::CTexEnv CDriverGL3::_TexEnvReplace;


#ifdef NL_OS_WINDOWS
uint CDriverGL3::_Registered=0;
#endif // NL_OS_WINDOWS

// Version of the driver. Not the interface version!! Increment when implementation of the driver change.
const uint32 CDriverGL3::ReleaseVersion = 0x11;

GLenum CDriverGL3::NLCubeFaceToGLCubeFace[6] =
{
	GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_X_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB,
	GL_TEXTURE_CUBE_MAP_POSITIVE_Z_ARB,
	GL_TEXTURE_CUBE_MAP_POSITIVE_Y_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_Y_ARB
};

// ***************************************************************************
CDriverGL3::CDriverGL3()
{
	H_AUTO_OGL(CDriverGL3_CDriverGL)

#if NL3D_GL3_UNIFORM_BUFFER_DEBUG
	// Test UniformBufferFormat
	{
		CUniformBufferFormat ubf;
		testUniformBufferFormat(ubf);
		std::stringstream ss;
		generateUniformBufferGLSL(ss, ubf, NL_BUILTIN_MATERIAL_BINDING);
		nlinfo("%s", ss.str().c_str());
	}
#endif

#if NL3D_GL3_EGL

	m_EglDisplay = EGL_NO_DISPLAY;
	m_EglConfig = nullptr;
	m_EglSurface = EGL_NO_SURFACE;
	m_EglContext = EGL_NO_CONTEXT;
	m_EglSwapError = EGL_SUCCESS;

#elif defined(NL_OS_WINDOWS)

	_PBuffer = NULL;
	_hRC = NULL;
	_hDC = NULL;

#elif defined(NL_OS_MAC)

	_ctx                = nil;
	_glView             = nil;
	m_WindowDelegate    = nil;
	_WindowFocus        = true;
	_backBufferHeight   = 0;
	_backBufferWidth    = 0;
	m_FullscreenWindow  = false;
	m_WindowedStyleMask = 0;
	m_WindowedFrame     = NSZeroRect;
	m_WindowedPresentationOptions = 0;

	// autorelease pool for memory management
	_autoreleasePool = [[NSAutoreleasePool alloc] init];

	// init the application object (its menu is set up where the driver makes a window of its own: a view in the
	// window of an application keeps the menu of that application)
	[NSApplication sharedApplication];

#elif defined (NL_OS_UNIX) && !defined(__EMSCRIPTEN__)

	_dpy = nullptr;
	_WindowMinimized = false;
	_visual_info = nullptr;

#	ifdef XF86VIDMODE
	// zero the old screen mode
	memset(&_OldScreenMode, 0, sizeof(_OldScreenMode));
#	endif //XF86VIDMODE

#endif // NL_OS_UNIX

#ifdef NL_OS_WINDOWS
	m_MinimizedPictureMode = false;
	m_MinimizedPictureWidth = 0;
	m_MinimizedPictureHeight = 0;
	m_MinimizedPictureColorBuffer = 0;
	m_MinimizedPictureDepthStencilBuffer = 0;
#endif // NL_OS_WINDOWS

	m_WindowFrameBuffer = 0;

	_ColorDepth = ColorDepth32;

	_DefaultCursor = EmptyCursor;
	_BlankCursor = EmptyCursor;

	// Create change basis matrix matrix
	{
		CVector I(1, 0, 0);
		CVector J(0, 0, -1);
		CVector K(0, 1, 0);
		_ChangeBasis.identity();
		_ChangeBasis.setRot(I, J, K, true);
	}

	_AlphaBlendedCursorSupported = false;
	_AlphaBlendedCursorSupportRetrieved = false;
	_CurrCol = CRGBA::White;
	_CurrRot = 0;
	_CurrHotSpotX = 0;
	_CurrHotSpotY = 0;
	_CursorScale = 1.f;
	_MouseCaptured = false;

	_win = EmptyWindow;
	_WindowX = 0;
	_WindowY = 0;
	_WindowVisible = true;
	_DestroyWindow = false;
	_Maximized = false;

	_CurrentMode.Width = 0;
	_CurrentMode.Height = 0;
	_CurrentMode.Depth = 0;
	_CurrentMode.OffScreen = false;
	_CurrentMode.Windowed = true;
	_CurrentMode.AntiAlias = -1;

	_Interval = 1;
	_Resizable = false;

	_DecorationWidth = 0;
	_DecorationHeight = 0;

	_CurrentMaterial = nullptr;
	_Initialized = false;

	_FogEnabled= false;
	_FogEnd = _FogStart = 0.f;
	_FogMode = FogLinear;
	_FogDensity = 1.f;
	_CurrentFogColor[0]= 0;
	_CurrentFogColor[1]= 0;
	_CurrentFogColor[2]= 0;
	_CurrentFogColor[3]= 0;
	_FogColorOverrideBlack = false;

	_RenderTargetFBO = nullptr;
	m_ZeroAreaRenderTargetReported = false;
	m_MegaCubeStageReported = false;

	uint i;

	_ForceNormalize= false;

	/*_AGPVertexArrayRange= NULL;
	_VRAMVertexArrayRange= NULL;
	_CurrentVertexArrayRange= NULL;*/
	_CurrentVertexBufferGL = nullptr;
	/*_NVCurrentVARPtr= NULL;
	_NVCurrentVARSize= 0;*/

	_AllocatedTextureMemory= 0;

	_ForceDXTCCompression= false;
	_ForceTextureResizePower= 0;

	_SumTextureMemoryUsed = false;

	_AnisotropicFilter = 0.f;

	// Compute the Flag which say if one texture has been changed in CMaterial.
	_MaterialAllTextureTouchedFlag= 0;
	for (i=0; i < IDRV_MAT_MAXTEXTURES; i++)
	{
		_MaterialAllTextureTouchedFlag|= IDRV_TOUCHED_TEX[i];
	}

	// _UserTexMat removed — texture matrices read directly from material

	// reserve enough space to never reallocate, nor test for reallocation.
	_LightMapLUT.resize(NL3D_DRV_MAX_LIGHTMAP);

	_PolygonSmooth= false;

	_VBHardProfiling= false;
	_CurVBHardLockCount= 0;
	_NumVBHardProfileFrame= 0;

	_TexEnvReplace.setDefault();
	_TexEnvReplace.Env.OpAlpha = CMaterial::Previous;
	_TexEnvReplace.Env.OpRGB = CMaterial::Previous;

	_WndActive = false;
	//
	_CurrentOcclusionQuery = nullptr;
	_SwapBufferCounter = 0;
	_SwapBufferInFlight = 0;
	for (size_t i = 0; i < NL3D_GL3_FRAME_QUEUE_MAX; ++i)
		_SwapBufferSync[i] = nullptr;
	_PixelUploadPBO = 0;
	_StreamMode = false;
	_VertexStorageFailureWarned = false;

	_LightMapDynamicLightEnabled = false;
	_LightMapDynamicLightDirty= false;
	memset(&_LightMapDynUBOEntry, 0, sizeof(_LightMapDynUBOEntry));
	memset(&_LightMapDynUBOWritten, 0, sizeof(_LightMapDynUBOWritten));
	_LightMapDynUBODirty = false;
	_UseLightMapDynUBO = false;
	_LightTableMode= false;
	_LightTableDirty = false;
	_LightTableUBOWrittenCount = 0;
	_UserLightUBOWrittenCount = 0;
	_UserLightUBODirty = true;
	m_NbSetupLightCall = 0;
	_MaxLightTableSize = NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY;
	_CameraUBODirty = true;
	_CameraUBOUploadDirty = false;
	_LightTableObjCount = 0;
	_NumPerPixelLights = 0;
	m_LightTableAttenuationInFactors = false;
	for (uint i = 0; i < MaxLight; ++i)
	{
		_LightTableObjIndices[i] = -1;
		_LightTableObjFactors[i] = 0.0f;
	}

	_CurrentMaterialSupportedShader= CMaterial::Normal;

	// to avoid any problem if light0 never setted up, and ligthmap rendered
	_UserLight0.setupDirectional(CRGBA::Black, CRGBA::White, CRGBA::White, CVector::K);

	_TextureTargetCubeFace = 0;
	_TextureTargetUpload = false;

	m_UserVertexProgram = nullptr;
	m_UserGeometryProgram = nullptr;
	m_UserPixelProgram = nullptr;
	m_DriverVertexProgram = nullptr;
	m_DriverGeometryProgram = nullptr;
	m_DriverPixelProgram = nullptr;

	m_VPBuiltinTouched = true;
	
	initDisplayChoices();
	// m_SupportNonUBOs = false; // testing strict mode, linked-only always implies ubo-only // TODO

	m_Diagnostics = 0;
	resetProgramBuilds();
	m_UseMegaLightTableUBO = true;  // implied by m_UseMegaObjectUBO
	m_UseMegaCameraUBO = true;      // implied by m_UseMegaObjectUBO
	m_UseMegaObjectUBO = true;
	m_UseMegaMaterialUBO = true;
	m_PPOBound = true; // PPO is bound after initProgramPipeline()
	m_VPSpecularOutput = true;
	m_VPNormalOutput = false;
	m_VPWorldSpacePositionOutput = false;
	memset(m_ProgramNoUniforms, 0, sizeof(m_ProgramNoUniforms));
	memset(m_ProgramNoBuiltinUniforms, 0, sizeof(m_ProgramNoBuiltinUniforms));
	memset(m_ProgramOnlyUBOs, 0, sizeof(m_ProgramOnlyUBOs));
	memset(m_ProgramUsesLightTableUBO, 0, sizeof(m_ProgramUsesLightTableUBO));
	memset(m_ProgramUsesCameraUBO, 0, sizeof(m_ProgramUsesCameraUBO));
	memset(m_ProgramUsesObjectUBO, 0, sizeof(m_ProgramUsesObjectUBO));
	memset(m_ProgramUsesMaterialUBO, 0, sizeof(m_ProgramUsesMaterialUBO));
	m_NelvpActiveUB = nullptr;
	memset(&_ObjectUBOWritten, 0, sizeof(_ObjectUBOWritten));
	// _OverrideMaterialUBOId = 0; // Replaced by per-material UBO slots
	for (sint i = 0; i < UBBindingCount; ++i)
		_BoundUserUB[i] = nullptr;
	memset(&_LightMapUBOOverride, 0, sizeof(_LightMapUBOOverride));
#if NL3D_GL3_STREAM_STATS
	memset(&_StreamStats, 0, sizeof(_StreamStats));
#endif
}

// ***************************************************************************
CDriverGL3::~CDriverGL3()
{
	H_AUTO_OGL(CDriverGL3_CDriverGLDtor)

	release();

#if defined(NL_OS_MAC)
	[_autoreleasePool release];
#endif
}

// --------------------------------------------------
// The text of the compiler of a shader that setupDisplay compiles to learn what the context has, on one line: the
// end of the reason of what the driver chose from it
static std::string probeTextReason(const std::string &text)
{
	std::string reason;
	std::vector<std::string> lines;
	explode(text, std::string("\n"), lines, true);
	for (size_t i = 0; i < lines.size(); ++i)
	{
		std::string line = lines[i];
		while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' '))
			line.resize(line.size() - 1);
		if (line.empty())
			continue;
		reason += reason.empty() ? ", the compiler says: " : " / ";
		reason += line;
	}
	return reason.empty() ? std::string(", the compiler gives no text") : reason;
}

// --------------------------------------------------
void CDriverGL3::initDisplayChoices()
{
	// What a display chooses for itself, from what its context has, the diagnostics and what failed: each display
	// starts from here, also a display set again on the same driver after a refused or a lesser one
#ifdef USE_OPENGLES3
	m_PPClipPlanes = true; // GL ES 3.0: PP-based clip plane discard, unless setupDisplay finds gl_ClipDistance
	m_LinkedMegaShaders = true; // GL ES 3.0: always use linked VP+PP programs, SSO not available
	m_LinkedDesktopGLSL = false; // GL ES 3.0: the linked programs are in the shading language of the context
	m_SupportSSO = false; // GL ES 3.0: SSO not available (no GL_ARB_separate_shader_objects)
#else
	m_PPClipPlanes = false; // GL 3.3: use native gl_ClipDistance (in GLSL 3.30 where ES shaders lack it)
	m_LinkedMegaShaders = true; // GL 3.3: also useful, set true for both
	m_LinkedDesktopGLSL = false; // GL 3.3: chosen by setupDisplay
	m_SupportSSO = true; // GL 3.3: separable shader objects supported
#endif
	_DriverGLStates.setPPClipPlanes(m_PPClipPlanes);
	// every variant of the mega programs is built for IDriver::DiagnosticAllPrograms, see setupDisplay
	m_BuildUnusedPrograms = false;
	m_UseMegaShaders = true;
	// the release of the display before let its combined programs go: a display set again without it keeps none
	// of them, which would stand for variants that this one did not build
	releaseCombinedPrograms();
}

// --------------------------------------------------
void CDriverGL3::releaseCombinedPrograms()
{
	for (size_t i = 0; i < sizeof(m_MegaVP) / sizeof(m_MegaVP[0][0][0][0][0][0][0]); ++i)
		(&m_MegaVP[0][0][0][0][0][0][0])[i] = nullptr;
	for (size_t i = 0; i < sizeof(m_MegaPP) / sizeof(m_MegaPP[0][0][0][0][0][0][0][0][0]); ++i)
		(&m_MegaPP[0][0][0][0][0][0][0][0][0])[i] = nullptr;
	for (size_t i = 0; i < sizeof(m_MegaLinked) / sizeof(m_MegaLinked[0][0][0][0][0]); ++i)
		(&m_MegaLinked[0][0][0][0][0])[i] = nullptr;
}

// --------------------------------------------------
uint32 CDriverGL3::countCombinedPrograms() const
{
	uint32 count = 0;
	for (size_t i = 0; i < sizeof(m_MegaVP) / sizeof(m_MegaVP[0][0][0][0][0][0][0]); ++i)
		if ((&m_MegaVP[0][0][0][0][0][0][0])[i])
			++count;
	for (size_t i = 0; i < sizeof(m_MegaPP) / sizeof(m_MegaPP[0][0][0][0][0][0][0][0][0]); ++i)
		if ((&m_MegaPP[0][0][0][0][0][0][0][0][0])[i])
			++count;
	for (size_t i = 0; i < sizeof(m_MegaLinked) / sizeof(m_MegaLinked[0][0][0][0][0]); ++i)
		if ((&m_MegaLinked[0][0][0][0][0])[i])
			++count;
	return count;
}

// --------------------------------------------------
std::string CDriverGL3::describeCombinedProgramError(const char *kind, const char *consequence)
{
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
	return NLMISC::toString("The combined %s program %s that this context needs cannot be built: %s. Renderer %s, version %s. %s. "
	                        "Update the graphics driver; if the warning stays, report it with this log and the name of the graphics card",
	    kind, m_CombinedProgramName.empty() ? "(unnamed)" : ("'" + m_CombinedProgramName + "'").c_str(),
	    m_CombinedProgramError.empty() ? "no compiler text (see the log above)" : m_CombinedProgramError.c_str(),
	    renderer ? renderer : "unknown", version ? version : "unknown", consequence);
}

// --------------------------------------------------
void CDriverGL3::warnMissingMegaProgram(const std::string &variant)
{
	if (!m_MissingMegaWarned.insert(variant).second)
		return;
	nlwarning("3D: The combined program '%s' that a draw selects is not there and the draws that select it fail: "
	          "setupDisplay did not build it for this context", variant.c_str());
}

// --------------------------------------------------
void CDriverGL3::refuseDisplayForCombinedProgram(const char *kind)
{
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
#ifdef USE_OPENGLES3
	const char *without = "an OpenGL ES context has no separable programs";
#else
	const char *without = "this context has no separable programs (GL_ARB_separate_shader_objects)";
#endif
	nlwarning("3D: The display is refused: the combined %s program %s cannot be built, and %s to draw with instead. "
	          "Compiler: %s. Renderer %s, version %s. Update the graphics driver, or use another 3D driver; if the display "
	          "stays refused, report it with this log and the name of the graphics card",
	    kind, m_CombinedProgramName.empty() ? "(unnamed)" : ("'" + m_CombinedProgramName + "'").c_str(), without,
	    m_CombinedProgramError.empty() ? "no compiler text (see the log above)" : m_CombinedProgramError.c_str(),
	    renderer ? renderer : "unknown", version ? version : "unknown");
	// what the display made so far goes with it, as when a display is released
	_Initialized = true;
	release();
}

// --------------------------------------------------
void CDriverGL3::refuseDisplayForContext()
{
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
#ifdef USE_OPENGLES3
	const char *needs = "a context of OpenGL ES 3.0";
#else
	const char *needs = "a context of OpenGL 3.3 or later that has the functions of its core profile";
#endif
	nlwarning("3D: The display is refused: the OpenGL 3 driver needs %s, and the context of this display is not one: "
	          "renderer %s, version %s. Update the graphics driver, or use another 3D driver",
	    needs, renderer ? renderer : "unknown", version ? version : "none (there is no context)");
	// What the display made so far goes with it: its window and its context. Not as a display that was set up is
	// released: nothing of the driver is in this context yet, and it may not have the functions that release calls.
	release();
}

// --------------------------------------------------
void CDriverGL3::recordContextForReport()
{
	// (the display is refused when the context is not the one the driver requires, also when there is none: the
	// report then has what there is to tell)
	const char *vendor = (const char *)glGetString(GL_VENDOR);
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
	recordReportEntry(CDriverReportEntry::Identity, "vendor", "Vendor", vendor ? vendor : "");
	recordReportEntry(CDriverReportEntry::Identity, "renderer", "Renderer", renderer ? renderer : "");
	recordReportEntry(CDriverReportEntry::Identity, "version", "Version", version ? version : "");
	const char *language = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
	recordReportEntry(CDriverReportEntry::Identity, "shading_language_version", "Shading language version", language ? language : "");

	GLint maxTextureSize = 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
	recordReportEntry(CDriverReportEntry::Limit, "texture_size", "Largest texture", NLMISC::toString("%dx%d", (sint)maxTextureSize, (sint)maxTextureSize));
	recordReportEntry(CDriverReportEntry::Limit, "pixel_program_textures", "Textures of a pixel program", NLMISC::toString("%d", (sint)_Extensions.MaxFragmentTextureImageUnits));
	recordReportEntry(CDriverReportEntry::Capability, "texture_compression_s3tc", "S3TC texture compression (DXTC)", _Extensions.EXTTextureCompressionS3TC ? "yes" : "no",
	    _Extensions.EXTTextureCompressionS3TC ? "" : "the compressed textures of the game are decompressed when they are loaded, and take more memory");
	recordReportEntry(CDriverReportEntry::Capability, "buffer_storage", "Buffer storage that stays mapped", _Extensions.ARBBufferStorage ? "yes" : "no");

	// the extensions of the context, and those of its window system. A context that is not the one the driver
	// requires (the display is about to be refused) may not have the function that lists them.
	std::vector<std::string> lists;
	GLint numExt = 0;
	if (_Extensions.GLCore)
		glGetIntegerv(GL_NUM_EXTENSIONS, &numExt);
	for (GLint i = 0; i < numExt; ++i)
	{
		const char *name = (const char *)nglGetStringi(GL_EXTENSIONS, i);
		if (name)
			lists.push_back(name);
	}
#if NL3D_GL3_EGL
	const char *windowSystem = eglQueryString(m_EglDisplay, EGL_EXTENSIONS);
#elif defined(NL_OS_WINDOWS)
	const char *windowSystem = nwglGetExtensionsStringARB ? nwglGetExtensionsStringARB(_hDC) : nullptr;
#elif defined(NL_OS_UNIX) && !defined(NL_OS_MAC) && !defined(__EMSCRIPTEN__)
	const char *windowSystem = glXQueryExtensionsString(_dpy, DefaultScreen(_dpy));
#else
	const char *windowSystem = nullptr;
#endif
	if (windowSystem)
		lists.push_back(windowSystem);
	recordExtensions(lists);
}

bool CDriverGL3::setupDisplay()
{
	H_AUTO_OGL(CDriverGL3_setupDisplay)

	// what the display before chose for itself is not this one's
	initDisplayChoices();
	// the compiles and links are counted from here to the first buffer swap of the display (logProgramBuildSummary)
	resetProgramBuilds();

	// Driver caps.
	//=============
	// Retrieve the extensions for the current context.
	const bool registered = registerGlExtensions(_Extensions);
	vector<string> lines;
	explode(_Extensions.toString(), string("\n"), lines);
	for (uint i = 0; i < lines.size(); i++)
		nlinfo("3D: %s", lines[i].c_str());

	// A context that is not the one the driver requires, or none: the display is refused before anything is asked
	// of the context, and the report has what there is to tell of it
	if (!registered || !_Extensions.GLCore)
	{
		recordContextForReport();
		refuseDisplayForContext();
		return false;
	}

	// Diagnostics: from here on the debug messages of the context, if asked for, and the draws of this display
	if (m_Diagnostics & DiagnosticDebugOutput)
		enableDebugOutput();
	m_BuildUnusedPrograms = (m_Diagnostics & DiagnosticAllPrograms) != 0;
	m_ProgramStats = CProgramStats();
	// the warnings of the pairs of programs that cannot be linked are said again for this display, and those of
	// the combined programs that are not there
	m_UnlinkedWarned.clear();
	m_MissingMegaWarned.clear();

#if NL3D_GL3_EGL
#elif defined(NL_OS_WINDOWS)
	registerWGlExtensions(_Extensions, _hDC);
#elif defined(NL_OS_MAC)
#elif defined(NL_OS_UNIX) && !defined(__EMSCRIPTEN__)
	registerGlXExtensions(_Extensions, _dpy, DefaultScreen(_dpy));
#endif // NL_OS_WINDOWS

	// The light table has its full size, and with it the other large arrays in uniform blocks are
	// on (the bones of the skeletons, see supportLargeUBOArrays). ANGLE on Direct3D takes them
	// since the shaders read the lights of the table member by member
	// (NL3D_GL3_REWRITE_BLOCK_STRUCT_READS): a program that reads a light as a whole struct took it
	// about a minute to link, with the skinning in it or not.
	_MaxLightTableSize = NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY;
#if !NL3D_GL3_REWRITE_BLOCK_STRUCT_READS
	if (_Extensions.IsANGLE) // only if ANGLE is detected via GL_RENDERER
		_MaxLightTableSize = NL_OPENGL3_REDUCED_LIGHT_TABLE;
#endif
	recordDecision("light_table", "Light table", NLMISC::toString("%u lights", (uint)_MaxLightTableSize),
	    NLMISC::toString("%s; ANGLE: %s, Windows: %s, Android: %s",
	        _MaxLightTableSize == NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY ? "the whole table" : "a smaller table, as ANGLE links the programs that read the whole one too slowly",
	        _Extensions.IsANGLE ? "yes" : "no",
	        _Extensions.IsWindowsPlatform ? "yes" : "no",
	        _Extensions.IsAndroidPlatform ? "yes" : "no"));

	// Check required extensions!!
	recordContextForReport();
	if (m_SupportSSO)
	{
		if (_Extensions.ARBSeparateShaderObjects && (m_Diagnostics & DiagnosticNoSeparablePrograms))
		{
			m_SupportSSO = false;
			recordDecision("separable_programs", "Separable programs", "not used", "the driver does as on a context without them, as its diagnostics ask");
		}
		else if (!_Extensions.ARBSeparateShaderObjects)
		{
			m_SupportSSO = false;
			if (!m_UseMegaShaders || !m_LinkedMegaShaders)
			{
				nlwarning("Missing required GL extension: GL_ARB_separate_shader_objects. Update your driver");
				throw EBadDisplay("Missing required GL extension: GL_ARB_separate_shader_objects. Update your driver");
			}
			else
			{
				recordDecision("separable_programs", "Separable programs", "no",
				    "missing recommended GL extension: GL_ARB_separate_shader_objects, the driver draws with its linked programs only. Update your driver", true);
			}
		}
		else
		{
			recordDecision("separable_programs", "Separable programs", "yes", "GL_ARB_separate_shader_objects");
		}
	}
	else
	{
		recordDecision("separable_programs", "Separable programs", "no", "an OpenGL ES context has none");
	}
#ifndef USE_OPENGLES3
	// The shading language of the linked programs. Their text is OpenGL ES 3.00, the language of the
	// OpenGL ES and WebGL builds of this driver, and their clip variants write gl_ClipDistance, which
	// ES 3.00 has only from GL_EXT_clip_cull_distance, an OpenGL ES extension. Whether a desktop
	// context gives it to the ES shaders it compiles is up to the implementation:
	// GL_ARB_ES3_compatibility says nothing of the ES extensions, and AMD lists the extension for its
	// desktop context while its ES compiler refuses it (with "enable" that is only a warning, and
	// gl_ClipDistance is then undeclared). There, and where the context has no ES 3.00 at all
	// (OpenGL 4.1 on macOS), the linked programs are compiled as GLSL 3.30, whose gl_ClipDistance is
	// core: the ES 3.00 text of every linked stage, the driver's and the engine's, is a 3.30 shader
	// once its #version line says so (see compileProgram). The choice is one for the context: an ES
	// stage cannot be linked with a desktop one (GLSL 4.60, section 3.3). The clip distances are
	// the vertex programs' on a desktop context either way; only OpenGL ES clips in the pixel programs.
	m_LinkedMegaShaders = true;
	m_PPClipPlanes = false;
	_DriverGLStates.setPPClipPlanes(m_PPClipPlanes);
	{
		std::string esLog;
		if (!_Extensions.ARBES3Compatibility)
		{
			m_LinkedDesktopGLSL = true;
			recordDecision("linked_program_language", "Shading language of the linked programs", "GLSL 3.30",
			    "the context has no OpenGL ES 3.00 shading language (OpenGL 4.3 or GL_ARB_ES3_compatibility)");
		}
		else if (!supportESShaderClipDistance(esLog))
		{
			m_LinkedDesktopGLSL = true;
			recordDecision("linked_program_language", "Shading language of the linked programs", "GLSL 3.30",
			    "the OpenGL ES 3.00 shaders of this context have no gl_ClipDistance (GL_EXT_clip_cull_distance): a shader that requires it does not compile" + probeTextReason(esLog));
		}
		else
		{
			m_LinkedDesktopGLSL = false;
			recordDecision("linked_program_language", "Shading language of the linked programs", "OpenGL ES 3.00", "with gl_ClipDistance from GL_EXT_clip_cull_distance");
		}
		recordDecision("clip_planes", "Clip planes", "in the vertex programs", "gl_ClipDistance");
	}
#else
	// An OpenGL ES context: the vertex programs write the clip distances where the ES shaders have
	// them (GL_EXT_clip_cull_distance), the pixel programs discard what is behind the planes elsewhere
	// (WebGL names its extension otherwise, and ANGLE on Direct3D has none)
	{
		std::string esLog;
		m_PPClipPlanes = !supportESShaderClipDistance(esLog);
		_DriverGLStates.setPPClipPlanes(m_PPClipPlanes);
		recordDecision("linked_program_language", "Shading language of the linked programs", "OpenGL ES 3.00", "the shading language of the context");
		if (m_PPClipPlanes)
		{
			recordDecision("clip_planes", "Clip planes", "in the pixel programs",
			    "the shaders of this context have no gl_ClipDistance (GL_EXT_clip_cull_distance): a shader that requires it does not compile" + probeTextReason(esLog));
		}
		else
			recordDecision("clip_planes", "Clip planes", "in the vertex programs", "gl_ClipDistance from GL_EXT_clip_cull_distance");
	}
#endif

	// All User Light are disabled by Default
	for (uint i = 0; i < MaxLight; ++i)
	{
		_UserLightEnable[i] = false;
		_LightEnable[i] = false;
		touchLightVP(i);
	}

	// Default global ambient matches OpenGL default (0.2, 0.2, 0.2)
	_AmbientGlobal = NLMISC::CRGBA(51, 51, 51);

	// All clip planes disabled by default
	for (uint i = 0; i < MaxClipPlanes; ++i)
	{
		_ClipPlaneEnabled[i] = false;
		_ClipPlaneEye[i][0] = 0.f;
		_ClipPlaneEye[i][1] = 0.f;
		_ClipPlaneEye[i][2] = 0.f;
		_ClipPlaneEye[i][3] = 0.f;
	}

	// Init OpenGL/Driver defaults.
	//=============================
	_DriverGLStates.init();
	_DriverGLStates.viewport(0, 0, _CurrentMode.Width, _CurrentMode.Height);
	glEnable(GL_DITHER);
	glEnable(GL_DEPTH_TEST);
	_DriverGLStates.polygonMode(GL_FILL);
	//glDisable(GL_NORMALIZE);
	//glDisable(GL_COLOR_SUM_EXT); // FIXME GL3

	_CurrViewport.init(0.f, 0.f, 1.f, 1.f);
	_CurrScissor.initFullScreen();
	_ForceNormalize = false;
	// Setup defaults for blend, lighting ...
	_DriverGLStates.forceDefaults();
	// Default delta camera pos.
	_PZBCameraPos = CVector::Null;

	// Init VertexArrayRange according to supported extenstion.
	/*_AGPVertexArrayRange = new CVertexArrayRange(this);
	_VRAMVertexArrayRange = new CVertexArrayRange(this);

	// Reset VertexArrayRange.
	_CurrentVertexArrayRange = NULL;
	_CurrentVertexBufferGL = NULL;
	_NVCurrentVARPtr = NULL;
	_NVCurrentVARSize = 0;*/

	initVertexBufferHard(NL3D_DRV_VERTEXARRAY_AGP_INIT_SIZE, 0);

	// Init embm if present
	//===========================================================
	initEMBM();

	// Activate the default texture environnments for all stages.
	//===========================================================
	for (uint stage = 0; stage < IDRV_PROGRAM_MAXSAMPLERS; ++stage)
	{
		// init no texture.
		_CurrentTexture[stage] = nullptr;
		_CurrentTextureInfoGL[stage] = nullptr;
		// init no texture.
	}
	for (uint stage = 0; stage < IDRV_MAT_MAXTEXTURES; ++stage)
	{
		// init default env.
		CMaterial::CTexEnv env;	// envmode init to default.
		env.ConstantColor.set(255,255,255,255);

		// set All TexGen by default to identity matrix (prefer use the textureMatrix scheme)
		setTexGenModeVP(stage, TexGenDisabled);
	}

	if (!initProgramPipeline())
		nlerror("Failed to create Pipeline Object");

	// Stream mode or per-buffer mode (see _StreamMode), for as long as the display lasts.
	// Stream mode needs buffer storage with a persistent mapping: a write into a stream
	// buffer is then a memory copy. Without it, every owner of data keeps a GL buffer.
	// In both modes a uniform block is bound with its full declared size, also when only
	// a part of it has data (see useUniformBlock): WebGL 2.0 requires what is bound to
	// be at least as large as the corresponding uniform block in the shader.
	_StreamMode = false;
	_VertexStorageFailureWarned = false;
	{
		const char *reason;
#if defined(USE_OPENGLES3)
		reason = "OpenGL ES 3.0 has no buffer storage";
#elif defined(NL3D_GL3_STREAM_FORCE_PER_BUFFER)
		reason = "NL3D_GL3_STREAM_FORCE_PER_BUFFER is defined";
#else
		if (!_Extensions.ARBBufferStorage)
		{
			reason = "the context has no buffer storage (OpenGL 4.4 or GL_ARB_buffer_storage)";
		}
		else
		{
			// The offset of a range bound to a uniform block is a multiple of this
			GLint uniformAlignment = 0;
			glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &uniformAlignment);
			if (uniformAlignment < 1)
			{
				nlwarning("3D: GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT is %d, 256 is used, the largest value an implementation may ask for", (int)uniformAlignment);
				uniformAlignment = 256;
			}
			// The mode is one for all the data: a stream that cannot be created has logged
			// why, and the ones that were created are given up
			_StreamMode = _UniformStream.init(&_DriverGLStates, "uniform", GL_UNIFORM_BUFFER,
			                  NL3D_GL3_UNIFORM_STREAM_CHUNK_SIZE, (uint32)uniformAlignment,
			                  NL3D_GL3_UNIFORM_STREAM_MIN_CHUNKS, NL3D_GL3_UNIFORM_STREAM_MAX_CHUNKS,
			                  _SwapBufferCounter, _SwapBufferInFlight)
			    && _IndexStream.init(&_DriverGLStates, "index", GL_ELEMENT_ARRAY_BUFFER,
			        NL3D_GL3_INDEX_STREAM_CHUNK_SIZE, NL3D_GL3_INDEX_STREAM_ALIGNMENT,
			        NL3D_GL3_INDEX_STREAM_MIN_CHUNKS, NL3D_GL3_INDEX_STREAM_MAX_CHUNKS,
			        _SwapBufferCounter, _SwapBufferInFlight)
			    && _VertexStream.init(&_DriverGLStates, "vertex", GL_ARRAY_BUFFER,
			        NL3D_GL3_VERTEX_STREAM_CHUNK_SIZE, NL3D_GL3_VERTEX_STREAM_ALIGNMENT,
			        NL3D_GL3_VERTEX_STREAM_MIN_CHUNKS, NL3D_GL3_VERTEX_STREAM_MAX_CHUNKS,
			        _SwapBufferCounter, _SwapBufferInFlight)
#if NL3D_GL3_TEXTURE_UPLOAD_STREAM
			    && _PixelStream.init(&_DriverGLStates, "pixel", GL_PIXEL_UNPACK_BUFFER,
			        NL3D_GL3_PIXEL_STREAM_CHUNK_SIZE, NL3D_GL3_PIXEL_STREAM_ALIGNMENT,
			        NL3D_GL3_PIXEL_STREAM_MIN_CHUNKS, NL3D_GL3_PIXEL_STREAM_MAX_CHUNKS,
			        _SwapBufferCounter, _SwapBufferInFlight)
#endif
			    ;
			if (!_StreamMode)
			{
				_UniformStream.release();
				_IndexStream.release();
				_VertexStream.release();
				_PixelStream.release();
			}
			// The first chunk of the pixel stream is bound where GL takes the pixels of
			// uploads from: nothing stays bound there
			_DriverGLStates.bindPixelUnpackBuffer(0);
			reason = "a stream buffer could not be created";
		}
#endif
		if (_StreamMode)
			recordDecision("buffer_mode", "Buffer mode", "stream",
			    "the uniform blocks, the indices of the draws and the vertices of the stream vertex buffers are written into stream buffers");
		else
			recordDecision("buffer_mode", "Buffer mode", "per-buffer",
			    std::string("the uniform blocks, the indices of the draws and the stream vertex buffers have GL buffers of their own: ") + reason);
	}

	// The uniform buffer ranges that change for a draw go out in one call where the context
	// has the command for it (see CDriverGLStates3::flushUniformBufferBindings)
#if NL3D_GL3_MULTI_BIND && !defined(USE_OPENGLES3)
	_DriverGLStates.enableMultiBind(_Extensions.ARBMultiBind);
	// (ranges are only bound in stream mode)
	if (_StreamMode)
		recordDecision("uniform_range_binding", "Uniform buffer ranges", _Extensions.ARBMultiBind ? "bound several in one call" : "bound one per call",
		    _Extensions.ARBMultiBind ? "glBindBuffersRange" : "the context has no glBindBuffersRange (OpenGL 4.4 or GL_ARB_multi_bind)");
#else
	_DriverGLStates.enableMultiBind(false);
#ifndef USE_OPENGLES3
	if (_StreamMode)
		recordDecision("uniform_range_binding", "Uniform buffer ranges", "bound one per call", "NL3D_GL3_MULTI_BIND is 0");
#endif
#endif

	// The vertex buffers that are written where they are drawn from (see CVertexBufferGL3)
#ifndef USE_OPENGLES3
	if (_StreamMode)
	{
#if NL3D_GL3_PERSISTENT_VERTEX_BUFFERS
		recordDecision("rewritten_vertex_buffers", "Vertex buffers that are rewritten", "storage that stays mapped", "the vertex buffers of the FullRewrite and UnsynchronizedWrite usages");
#else
		recordDecision("rewritten_vertex_buffers", "Vertex buffers that are rewritten", "mapped for every lock",
		    "the vertex buffers of the FullRewrite and UnsynchronizedWrite usages, NL3D_GL3_PERSISTENT_VERTEX_BUFFERS is 0");
#endif
	}
#endif

	// The rectangles of the textures that are updated in part (see setupTextureEx)
#ifndef USE_OPENGLES3
	if (_StreamMode)
	{
#if NL3D_GL3_TEXTURE_UPLOAD_STREAM
		recordDecision("partial_texture_updates", "Textures that are updated in part", "through a stream buffer", "the pixels of the rectangles are written into a stream buffer");
#else
		recordDecision("partial_texture_updates", "Textures that are updated in part", "through a buffer mapped for each",
		    "the pixels of the rectangles go through a buffer that is mapped for each, NL3D_GL3_TEXTURE_UPLOAD_STREAM is 0");
#endif
	}
#endif

	nglGenBuffers(1, &_PixelUploadPBO);

	// The combined programs. Where one that the context needs cannot be built, a context with separable programs
	// still draws: with the programs generated for each material instead of the combined ones, with the separable
	// combined programs instead of the linked ones. A context without them (OpenGL ES, a desktop context without
	// GL_ARB_separate_shader_objects) has nothing else to draw with: the display is refused.
	m_CombinedProgramError.clear();
	m_CombinedProgramName.clear();
	// IDriver::DiagnosticPerMaterialPrograms: the display draws with the programs generated for each material, as a
	// reference of what the combined ones draw; nothing failed, so nothing is said but that
	const char *combinedReason = "the programs of the driver, each for many materials";
	// (the diagnostics that are not followed: the reason of the choice when the combined programs are built, and
	// said by itself when the display is refused before that)
	const char *diagnosticsNotFollowed = nullptr;
	if (m_Diagnostics & DiagnosticPerMaterialPrograms)
	{
		if (m_SupportSSO)
		{
			m_UseMegaShaders = false;
			recordDecision("material_programs", "Programs of the materials", "generated for each material", "as the diagnostics of the driver ask");
		}
		else
		{
			diagnosticsNotFollowed = "the diagnostics of the driver ask for the programs generated for each material, which need separable programs";
			combinedReason = diagnosticsNotFollowed;
		}
	}
	if (m_UseMegaShaders)
	{
		const char *failed = nullptr;
		if (!initMegaVertexPrograms())
			failed = "vertex";
		else if (!initMegaPixelPrograms())
			failed = "pixel";
		if (failed)
		{
			if (!m_SupportSSO)
			{
				if (diagnosticsNotFollowed)
					nlinfo("3D: Programs of the materials: combined (%s)", diagnosticsNotFollowed);
				refuseDisplayForCombinedProgram(failed);
				return false;
			}
			recordDecision("material_programs", "Programs of the materials", "generated for each material",
			    describeCombinedProgramError(failed, "The driver draws with the programs it generates for each material instead, which are slower"), true);
			m_UseMegaShaders = false;
		}
		else
			recordDecision("material_programs", "Programs of the materials", "combined", combinedReason);
	}
	// Without the combined programs nothing is linked (a program of the user is linked with a combined one, or with a
	// program of the user, by setupUserLinkedPrograms, which the draws of the programs generated for each material do
	// not go through): the programs of the user are compiled from their separable sources, which are stages of the
	// pipeline the programs of each material draw with
	if (!m_UseMegaShaders)
		m_LinkedMegaShaders = false;

	if (m_LinkedMegaShaders && m_UseMegaShaders)
	{
		if (!initMegaLinkedPrograms())
		{
			if (!m_SupportSSO)
			{
				if (diagnosticsNotFollowed)
					nlinfo("3D: Programs of the materials: combined (%s)", diagnosticsNotFollowed);
				refuseDisplayForCombinedProgram("linked");
				return false;
			}
			recordDecision("combined_program_linking", "Combined programs", "separable programs in a pipeline",
			    describeCombinedProgramError("linked", "The driver draws with the separable combined programs instead"), true);
			m_LinkedMegaShaders = false;
		}
		else
			recordDecision("combined_program_linking", "Combined programs", "linked programs", "the vertex and the pixel program of a draw are one linked program");
	}

	_PPLExponent = 1.f;
	_PPLightDiffuseColor = NLMISC::CRGBA::White;
	_PPLightSpecularColor = NLMISC::CRGBA::White;

	// Backward compatibility: default lighting is Light0 default openGL
	// meaning that light direction is always (0,1,0) in eye-space
	// use enableLighting(0....), to get normal behaviour
	// _DriverGLStates.enableLight(0, true); // FIXME GL3 VERTEX PROGRAM
	_LightMode[0] = CLight::DirectionalLight;
	_WorldLightDirection[0] = CVector::Null;

	_Initialized = true;

	_ForceDXTCCompression = false;
	_ForceTextureResizePower = 0;

	// Reset profiling.
	_AllocatedTextureMemory = 0;
	_TextureUsed.clear();
	_PrimitiveProfileIn.reset();
	_PrimitiveProfileOut.reset();
	_NbSetupMaterialCall = 0;
	_NbSetupModelMatrixCall = 0;
	m_NbSetupLightCall = 0;

	// Reset the vbl interval
	setSwapVBLInterval(_Interval);

	return true;
}

// ***************************************************************************
// Hardware-accelerated texture blit with scaling (used by bloom to downscale
// the scene into the blur texture). Returning false is fine: CDriverUser
// falls back to rendering a quad into the destination render target, which
// achieves the same result. The old GL driver also returns false here;
// only D3D has a native implementation via IDirect3DDevice9::StretchRect.
bool CDriverGL3::stretchRect(ITexture * /* srcText */, NLMISC::CRect &/* srcRect */, ITexture * /* destText */, NLMISC::CRect &/* destRect */)
{
	H_AUTO_OGL(CDriverGL3_stretchRect)

	return false;
}

// ***************************************************************************
bool CDriverGL3::supportBloomEffect() const
{
	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::supportNonPowerOfTwoTextures() const
{
	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::isTextureRectangle(ITexture * tex) const
{
	return (supportTextureRectangle() && tex->isOffscreenTexture() && tex->mipMapOff()
			&& (!isPowerOf2(tex->getWidth()) || !isPowerOf2(tex->getHeight())));
}

// ***************************************************************************
bool CDriverGL3::activeFrameBufferObject(ITexture * tex)
{
	if (supportFrameBufferObject())
	{
		if (tex)
		{
			// Ensure the texture is set up in the driver before accessing its driver info
			if (!tex->TextureDrvShare || !tex->TextureDrvShare->DrvTexture)
				setupTexture(*tex);
			CTextureDrvInfosGL3*	gltext = (CTextureDrvInfosGL3*)(ITextureDrvInfos*)(tex->TextureDrvShare->DrvTexture);
			return gltext->activeFrameBufferObject(tex);
		}
		else
		{
			// the frame buffer of the window, or what stands for it (see getWindowFrameBuffer)
			_DriverGLStates.forceBindFramebuffer(m_WindowFrameBuffer);
			return true;
		}
	}

	return false;
}

// --------------------------------------------------
bool CDriverGL3::isTextureExist(const ITexture&tex)
{
	H_AUTO_OGL(CDriverGL3_isTextureExist)
	bool result;

	// Create the shared Name.
	std::string	name;
	getTextureShareName (tex, name);

	{
		CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
		TTexDrvInfoPtrMap &rTexDrvInfos = access.value();
		result = (rTexDrvInfos.find(name) != rTexDrvInfos.end());
	}
	return result;
}

// --------------------------------------------------
bool CDriverGL3::clear2D(CRGBA rgba)
{
	H_AUTO_OGL(CDriverGL3_clear2D)

	NLMISC::CRGBAF rgbaf(rgba);
	GLfloat fv[] = { rgbaf.R, rgbaf.G, rgbaf.B, rgbaf.A };
	nglClearBufferfv(GL_COLOR, 0, fv);

	return true;
}

// --------------------------------------------------
bool CDriverGL3::clearZBuffer(float zval)
{
	H_AUTO_OGL(CDriverGL3_clearZBuffer);

	_DriverGLStates.enableZWrite(true);
	nglClearBufferfv(GL_DEPTH, 0, &zval);

	return true;
}

// --------------------------------------------------
bool CDriverGL3::clearStencilBuffer(sint stencilval)
{
	H_AUTO_OGL(CDriverGL3_clearStencilBuffer)

	nglClearBufferiv(GL_STENCIL, 0, &stencilval);

	return true;
}

// --------------------------------------------------
void CDriverGL3::setColorMask (bool bRed, bool bGreen, bool bBlue, bool bAlpha)
{
	H_AUTO_OGL(CDriverGL3_setColorMask)
	_DriverGLStates.colorMask(bRed, bGreen, bBlue, bAlpha);
}

// --------------------------------------------------
bool CDriverGL3::isFrameReady()
{
	size_t syncI = _SwapBufferCounter % NL3D_GL3_FRAME_QUEUE_MAX;
	if (_SwapBufferSync[syncI])
	{
		// Non-blocking check: is the oldest fence signaled?
		GLint status = GL_UNSIGNALED;
		GLsizei len = 0;
		nglGetSynciv(_SwapBufferSync[syncI], GL_SYNC_STATUS, 1, &len, &status);
		if (len == 0 || status != GL_SIGNALED)
			return false; // GPU still processing or query failed, skip this frame
	}
	return true;
}

// --------------------------------------------------
bool CDriverGL3::swapBuffers()
{
	H_AUTO_OGL(CDriverGL3_swapBuffers);

	// The first frame of the display ends: what was compiled and linked for it
	if (!m_ProgramBuildSummaryLogged)
		logProgramBuildSummary();

	// Set fence
	size_t syncI = _SwapBufferCounter % NL3D_GL3_FRAME_QUEUE_MAX;
	if (_SwapBufferSync[syncI]) // Wait for oldest fence, if this is still in flight
	{
#if NL3D_GL3_FRAME_IN_FLIGHT_DEBUG
		nldebug("Wait for oldest fence");
#endif
#ifdef __EMSCRIPTEN__
		// On Emscripten, we cannot block. Callers should check isFrameReady() first.
		// If the sync is still unsignaled (caller didn't check), log a warning.
		{
			GLint status = GL_UNSIGNALED;
			GLsizei len = 0;
			nglGetSynciv(_SwapBufferSync[syncI], GL_SYNC_STATUS, 1, &len, &status);
			if (status != GL_SIGNALED)
				nldebug("GL3: swapBuffers called while GPU sync not yet signaled (caller should check isFrameReady())");
		}
#else
		GLenum syncR = nglClientWaitSync(_SwapBufferSync[syncI], 0, 1000000000ULL);
		switch (syncR)
		{
		case GL_ALREADY_SIGNALED:
		case GL_CONDITION_SATISFIED:
			break;
		case GL_TIMEOUT_EXPIRED:
			nlwarning("Timeout expired for glClientWaitSync");
			break;
		case GL_WAIT_FAILED:
			nlwarning("Wait failed for glClientWaitSync");
			break;
		default:
			nlwarning("Unknown glClientWaitSync result");
		}
#endif
		nglDeleteSync(_SwapBufferSync[syncI]);
		++_SwapBufferInFlight;
	}
	// Fence occurs before the frame swap, because it only is relevant for user supplied buffers. The framebuffer is not our concern
	_SwapBufferSync[syncI] = nglFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
	nlassert(_SwapBufferSync[syncI]);

	++_SwapBufferCounter;

	if (!_WndActive)
	{
		updateLostBuffers();
	}

#if defined(NL_OS_WINDOWS)

	// In the picture mode of a minimized window the frame that ends was drawn into the frame buffer object
	// that stands for the window: it is the picture of the window, when the desktop compositor waits for one
	if (m_MinimizedPictureMode)
		endMinimizedPictureFrame();

#if NL3D_GL3_EGL
	// a swap that fails (a lost Direct3D device, a surface that is gone) is said once per error
	if (_CurrentMode.OffScreen)
	{
		// an off-screen surface has no swap: the commands of the frame are sent, the fence of
		// the frame among them
		glFlush();
	}
	else if (eglSwapBuffers(m_EglDisplay, m_EglSurface))
	{
		m_EglSwapError = EGL_SUCCESS;
	}
	else
	{
		EGLint swapError = eglGetError();
		if (swapError != m_EglSwapError)
			nlwarning("3D: eglSwapBuffers failed (0x%x), the frames are not shown", (uint)swapError);
		m_EglSwapError = swapError;
	}
#else
	SwapBuffers(_hDC);
#endif

	// Between two frames: picture mode is entered or left, for the frame to come
	if (m_MinimizedPictureMode || m_MinimizedPicture.isSupplied())
		updateMinimizedPictureMode();

#elif defined(NL_OS_MAC)

	// TODO: maybe do this somewhere else?
	if (_DestroyWindow)
	{
		[_autoreleasePool release];
		_autoreleasePool = [[NSAutoreleasePool alloc] init];
	}

	[_ctx flushBuffer];

#elif defined (NL_OS_UNIX)

#ifndef __EMSCRIPTEN__
	glXSwapBuffers(_dpy, _win);
#endif

#endif // NL_OS_WINDOWS

	// Activate the default texture environnments for all stages.
	//===========================================================
	// This is not a requirement, but it ensure a more stable state each frame.
	// (well, maybe the good reason is "it hides much more the bugs"  :o)).
	for (uint stage = 0; stage < IDRV_MAT_MAXTEXTURES; ++stage)
	{
		// init no texture.
		_CurrentTexture[stage] = nullptr;
		_CurrentTextureInfoGL[stage] = nullptr;
		// init no texture.
		setTexGenModeVP(stage, TexGenDisabled);
	}

#ifdef NL3D_GLSTATE_CHECK_BINDINGS
	// With NL3D_GL3_STATE_CHECKS: the bindings that the state cache carries from frame to
	// frame, and that nothing issues again on its own, are compared with those of GL
	_DriverGLStates.checkBindings();
#endif

	// Activate the default material.
	//===========================================================
	// Same reasoning as textures :)
	_DriverGLStates.forceDefaults();

	_CurrentMaterial = nullptr;

	// Reset the profiling counter.
	_PrimitiveProfileIn.reset();
	_PrimitiveProfileOut.reset();
	_NbSetupMaterialCall= 0;
	_NbSetupModelMatrixCall= 0;
	m_NbSetupLightCall = 0;

	// Reset the texture set
	_TextureUsed.clear();

	// Reset Profile VBHardLock
	if (_VBHardProfiling)
	{
		_CurVBHardLockCount= 0;
		_NumVBHardProfileFrame++;
	}

	// Check all vertex buffer to see which one are lost
	updateLostBuffers();

#if NL3D_GL3_SYNC_IMMEDIATE
	// Sync on the current buffer
	nlassert(_SwapBufferSync[syncI]);
	nglClientWaitSync(_SwapBufferSync[syncI], 0, 1000000000ULL);
#endif
	
	// Check in flight buffers, also checks the current one
	for (size_t i = 0; i < NL3D_GL3_FRAME_QUEUE_MAX; ++i)
	{
		size_t syncJ = (syncI + 1 + i) % NL3D_GL3_FRAME_QUEUE_MAX;
		if (_SwapBufferSync[syncJ]) // If there's a frame in flight
		{
			GLint status = 0;
			nglGetSynciv(_SwapBufferSync[syncJ], GL_SYNC_STATUS, 1, nullptr, &status);
			if (status == GL_SIGNALED)
			{
				// Frame is no longer in flight
				nglDeleteSync(_SwapBufferSync[syncJ]);
				_SwapBufferSync[syncJ] = nullptr;
#if NL3D_GL3_FRAME_IN_FLIGHT_DEBUG
				nldebug("Frame %u no longer in flight", (unsigned int)_SwapBufferInFlight);
#endif
				++_SwapBufferInFlight;
				nlassert(_SwapBufferInFlight <= _SwapBufferCounter);
			}
			else
			{
				// Following frames are still in flight
				break;
			}
		}
	}

	nlassert(_SwapBufferInFlight <= _SwapBufferCounter);
#if NL3D_GL3_FRAME_IN_FLIGHT_DEBUG
	nldebug("Swap buffer: %u, in flight: %u", (unsigned int)_SwapBufferCounter, (unsigned int)_SwapBufferInFlight);
#endif

	// The streams go on to the new frame, and learn which frames the GPU has finished:
	// their chunks can be written again. Nothing to do for a stream that is not in use.
	_UniformStream.frameSwapped(_SwapBufferCounter, _SwapBufferInFlight);
	_IndexStream.frameSwapped(_SwapBufferCounter, _SwapBufferInFlight);
	_VertexStream.frameSwapped(_SwapBufferCounter, _SwapBufferInFlight);
	_PixelStream.frameSwapped(_SwapBufferCounter, _SwapBufferInFlight);
#if NL3D_GL3_STREAM_STATS
	displayStreamStats();
#endif

	return true;
}

#if NL3D_GL3_STREAM_STATS
// --------------------------------------------------
static void displayOneStreamStats(const char *name, CStreamBufferGL3 &stream, float perFrame, bool copies)
{
	CStreamBufferGL3::CStats stats = stream.fetchStats();
	if (copies)
	{
		nlinfo("3D: %s stream, per frame: %.1f writes, %.0f bytes copied, %.0f bytes reserved; "
		       "%u chunks, %u written again in place, %u freed of kept handles, %u discarded",
		    name, (float)stats.Writes * perFrame, (float)stats.Bytes * perFrame, (float)stats.Reserved * perFrame,
		    stream.getChunkCount(), stats.Reuses, stats.Evacuations, stats.Discards);
	}
	else
	{
		// The ranges are written by their owners through lock(): the stream knows what it reserved for them, not what they wrote
		nlinfo("3D: %s stream, per frame: %.1f reservations, %.0f bytes reserved; "
		       "%u chunks, %u written again in place, %u freed of kept handles, %u discarded",
		    name, (float)stats.Writes * perFrame, (float)stats.Reserved * perFrame,
		    stream.getChunkCount(), stats.Reuses, stats.Evacuations, stats.Discards);
	}
}

// --------------------------------------------------
// Orders the names of textures by their uploads, most first; names with as many by name
static bool textureUploadStatsMore(const std::pair<uint32, const std::string *> &a, const std::pair<uint32, const std::string *> &b)
{
	if (a.first != b.first)
		return a.first > b.first;
	return *a.second < *b.second;
}

// --------------------------------------------------
void CDriverGL3::displayStreamStats()
{
	++_StreamStats.Frames;
	NLMISC::TTime now = NLMISC::CTime::getLocalTime();
	if (now - _StreamStats.LastTime < 1000)
		return;

	// Per frame, over the frames since the last lines
	float perFrame = 1.0f / (float)_StreamStats.Frames;
	nlinfo("3D: stream stats over %u frames, per frame: object blocks %.1f written, %.1f skipped; material blocks %.1f written",
	    _StreamStats.Frames,
	    (float)_StreamStats.ObjectWritten * perFrame, (float)_StreamStats.ObjectSkipped * perFrame,
	    (float)_StreamStats.MaterialWritten * perFrame);
	if (_StreamMode)
	{
		displayOneStreamStats("uniform", _UniformStream, perFrame, true);
		nlinfo("3D: uniform stream by kind of block, per frame, writes / bytes reserved: camera %.1f / %.0f, light table %.1f / %.0f, "
		       "user lights %.1f / %.0f, lightmap light %.1f / %.0f, object %.1f / %.0f, material %.1f / %.0f, user %.1f / %.0f; "
		       "light table entries added in place: %.1f times, %.0f bytes",
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockCamera] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockCamera] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockLightTable] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockLightTable] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockUserLights] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockUserLights] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockLightMapLight] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockLightMapLight] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockObject] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockObject] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockMaterial] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockMaterial] * perFrame,
		    (float)_StreamStats.BlockWrites[CStreamStats::BlockUser] * perFrame, (float)_StreamStats.BlockReserved[CStreamStats::BlockUser] * perFrame,
		    (float)_StreamStats.LightTableAppends * perFrame, (float)_StreamStats.LightTableAppendBytes * perFrame);
		displayOneStreamStats("index", _IndexStream, perFrame, true);
		displayOneStreamStats("vertex", _VertexStream, perFrame, false);
		if (_PixelStream.isInitialized())
			displayOneStreamStats("pixel", _PixelStream, perFrame, false);
	}
	else
	{
		nlinfo("3D: uniform blocks in GL buffers, per frame: %.1f writes, %.0f bytes; indices in a GL buffer, per frame: %.1f writes, %.0f bytes",
		    (float)_StreamStats.BufferWrites * perFrame, (float)_StreamStats.BufferBytes * perFrame,
		    (float)_StreamStats.IndexBufferWrites * perFrame, (float)_StreamStats.IndexBufferBytes * perFrame);
	}

	// Both modes: where the indices of the render calls with an index buffer came from
	nlinfo("3D: index buffers, per frame: %.1f render calls drawn from the GL buffer of their index buffer, "
	       "%.1f with their indices written for them (%.0f bytes); %.1f times an index buffer gave its GL buffer its indices (%.0f bytes); "
	       "vertex buffers with a shadow copy, per frame: %.1f uploads (%.0f bytes)",
	    (float)_StreamStats.IndexObjectDraws * perFrame,
	    (float)_StreamStats.IndexStreamDraws * perFrame, (float)_StreamStats.IndexStreamDrawBytes * perFrame,
	    (float)_StreamStats.IndexObjectUploads * perFrame, (float)_StreamStats.IndexObjectUploadBytes * perFrame,
	    (float)_StreamStats.ShadowUploads * perFrame, (float)_StreamStats.ShadowUploadBytes * perFrame);

	// Both modes: what the locks of the vertex buffers without a shadow copy cost. (The
	// SmallStream and FullStream ones have a GL buffer of their own in per-buffer mode only.)
	nlinfo("3D: vertex buffer locks, per frame: %.1f of storage that stays mapped, without a GL call; with a map of the GL buffer: "
	       "%.1f Immutable, %.1f FullRewrite, %.1f UnsynchronizedWrite, %.1f SmallStream and FullStream; "
	       "rings of FullRewrite vertex buffers with storage that stays mapped: %u buffers added, %u given new storage at the limit of the ring",
	    (float)_StreamStats.VertexLocksPersistent * perFrame,
	    (float)_StreamStats.VertexLocksMapped[CVertexBuffer::Immutable] * perFrame,
	    (float)_StreamStats.VertexLocksMapped[CVertexBuffer::FullRewrite] * perFrame,
	    (float)_StreamStats.VertexLocksMapped[CVertexBuffer::UnsynchronizedWrite] * perFrame,
	    (float)(_StreamStats.VertexLocksMapped[CVertexBuffer::SmallStream] + _StreamStats.VertexLocksMapped[CVertexBuffer::FullStream]) * perFrame,
	    _StreamStats.VertexRingAdds, _StreamStats.VertexRingDiscards);

	// Both modes: the pixels of textures that were given to GL, by the three ways they get there
	nlinfo("3D: texture uploads, per frame: %.1f whole textures in setupTextureEx (%.0f bytes); "
	       "%.1f textures in part, in %.1f rectangles of a mipmap (%.0f bytes), of which %.1f read from the pixel stream "
	       "and %.1f that it did not take (more bytes than a chunk, or no storage); %.1f calls of uploadTexture (%.0f bytes)",
	    (float)_StreamStats.TextureWholeUploads * perFrame, (float)_StreamStats.TextureWholeBytes * perFrame,
	    (float)_StreamStats.TexturePartUploads * perFrame, (float)_StreamStats.TexturePartRects * perFrame, (float)_StreamStats.TexturePartBytes * perFrame,
	    (float)_StreamStats.TexturePartStreamRects * perFrame, (float)_StreamStats.TexturePartRefusedRects * perFrame,
	    (float)_StreamStats.TextureDirectUploads * perFrame, (float)_StreamStats.TextureDirectBytes * perFrame);
	if (!_TextureUploadStats.empty())
	{
		// The names with the most uploads since the last lines
		std::vector<std::pair<uint32, const std::string *> > most;
		most.reserve(_TextureUploadStats.size());
		for (std::map<std::string, CTextureUploadStats>::const_iterator it = _TextureUploadStats.begin(); it != _TextureUploadStats.end(); ++it)
			most.push_back(std::make_pair(it->second.Uploads, &it->first));
		std::sort(most.begin(), most.end(), textureUploadStatsMore);
		std::string line;
		for (size_t i = 0; i < most.size() && i < 6; ++i)
		{
			const CTextureUploadStats &stats = _TextureUploadStats[*most[i].second];
			if (i)
				line += "; ";
			line += NLMISC::toString("'%s' %u uploads, %" NL_I64 "u bytes, %u textures",
			    most[i].second->c_str(), stats.Uploads, stats.Bytes, (uint)stats.Textures.size());
		}
		nlinfo("3D: textures uploaded most often over these %u frames, of %u names: %s",
		    _StreamStats.Frames, (uint)_TextureUploadStats.size(), line.c_str());
		_TextureUploadStats.clear();
	}

	memset(&_StreamStats, 0, sizeof(_StreamStats));
	_StreamStats.LastTime = now;
}

// --------------------------------------------------
void CDriverGL3::countTextureUpload(ITexture &tex, uint64 bytes)
{
	// A texture that is shared has a name of its own. One that is not is named by its
	// class, which says who fills it, and its size.
	std::string name;
	if (tex.supportSharing())
		name = tex.getShareName();
	else
		name = NLMISC::toString("%s %ux%u", typeid(tex).name(), (uint)tex.getWidth(), (uint)tex.getHeight());

	CTextureUploadStats &stats = _TextureUploadStats[name];
	++stats.Uploads;
	stats.Bytes += bytes;
	stats.Textures.insert(&tex);
}
#endif

// --------------------------------------------------
bool CDriverGL3::release()
{
	H_AUTO_OGL(CDriverGL3_release)

	// release only if the driver was initialized
	if (!_Initialized)
	{
#if NL3D_GL3_EGL
		// a display that was refused after its context was made
		releaseEglContext();
#endif
#if defined(NL_OS_WINDOWS)
		// a display that was refused after its window was made: the window would outlive the driver its messages
		// go to
		if (_win != EmptyWindow)
			destroyWindow();
#endif
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC) && !defined(__EMSCRIPTEN__)
		// a display that was refused, or never set up, still has the X connection and the error
		// handler of init(), and what setDisplay did before it stopped
		if (_dpy)
		{
			destroyWindow();
			unInit();
		}
#endif
		return true;
	}

	// The objects of the display are deleted in its own context: the current one can be another driver's, whose
	// objects of the same names would go instead. That one, another driver's or the application's, is current again
	// once the display is released (makeCurrentAgain)
	CCurrentContext previous;
	getCurrentContext(previous);
	activate();
	m_WhiteTexture = nullptr;

	// hide window
	showWindow(false);

	m_DriverVertexProgram = nullptr;
	m_DriverGeometryProgram = nullptr;
	m_DriverPixelProgram = nullptr;

	m_UserVertexProgram = nullptr;
	m_UserGeometryProgram = nullptr;
	m_UserPixelProgram = nullptr;

	// Delete all cached programs
	for (CHashSet<CVPBuiltin, CVPBuiltinHashTraits>::iterator it(m_VPBuiltinCache.begin()), end(m_VPBuiltinCache.end()); it != end; ++it)
		delete it->VertexProgram;
	m_VPBuiltinCache.clear();
	for (CHashSet<CPPBuiltin, CPPBuiltinHashTraits>::iterator it(m_PPBuiltinCache.begin()), end(m_PPBuiltinCache.end()); it != end; ++it)
		delete it->PixelProgram;
	m_PPBuiltinCache.clear();
	releaseCombinedPrograms();

	// Delete the buffers of the uniform blocks and of the indices: the ones of the
	// driver itself in per-buffer mode, the streams in stream mode. The handles into
	// a stream go stale with it. The blocks of the materials and of the uniform
	// buffers go with their owners.
	releaseUniformBlock(_CameraUBOBlock);
	releaseUniformBlock(_LightTableUBOBlock);
	releaseUniformBlock(_UserLightUBOBlock);
	releaseUniformBlock(_LightMapDynUBOBlock);
	releaseUniformBlock(_ObjectUBOBlock);
	releaseIndexBlock(_ScratchIndices);
	releaseIndexBlock(_QuadIndices);
	_UniformStream.release();
	_IndexStream.release();
	// The vertex buffers that have their vertices in the vertex stream are destroyed
	// below. Their ranges go stale here, and they have nothing of their own to delete.
	_VertexStream.release();
	_PixelStream.release();
	// Replaced by per-material UBO slots
	// if (_OverrideMaterialUBOId)
	// {
	// 	nglDeleteBuffers(1, &_OverrideMaterialUBOId);
	// 	_OverrideMaterialUBOId = 0;
	// }
	if (_PixelUploadPBO)
	{
		nglDeleteBuffers(1, &_PixelUploadPBO);
		_PixelUploadPBO = 0;
	}

	// Call IDriver::release() before, to destroy textures, shaders and VBs...
	IDriver::release();

	nlassert(_DepthStencilFBOs.empty());

	_SwapBufferCounter = 0;
	_SwapBufferInFlight = 0;
	for (size_t i = 0; i < NL3D_GL3_FRAME_QUEUE_MAX; ++i)
	{
		if (_SwapBufferSync[i])
		{
			nglDeleteSync(_SwapBufferSync[i]);
			_SwapBufferSync[i] = nullptr;
		}
	}

	// delete querries
	while (!_OcclusionQueryList.empty())
	{
		deleteOcclusionQuery(_OcclusionQueryList.front());
	}

	// release caustic cube map
//	_CauticCubeMap = NULL;

	// Make sure vertex buffers are really all gone
	// FIXME VERTEXBUFFER

	// Delete default VAO
	_DriverGLStates.release();

	// destroy window and associated ressources
	destroyWindow();

	// the context that was current before the release, when it was not the one that is gone (before unInit, which
	// closes the connection of the driver to its display)
	makeCurrentAgain(previous);

	// other uninitializations
	unInit();

	// released
	_Initialized= false;

	return true;
}

// --------------------------------------------------
void CDriverGL3::setupViewport (const class CViewport& viewport)
{
	H_AUTO_OGL(CDriverGL3_setupViewport)

	if (!hasDrawable()) return;

	// Setup gl viewport
	uint32 clientWidth, clientHeight;
	getRenderTargetSize(clientWidth, clientHeight);

	// Backup the viewport
	_CurrViewport = viewport;

	// Get viewport
	float x;
	float y;
	float width;
	float height;
	viewport.getValues (x, y, width, height);

	// Render to texture : adjuste the viewport
	if (_TextureTarget)
	{
		float factorX = 1;
		float factorY = 1;
		if (clientWidth)
			factorX = (float)_TextureTarget->getWidth() / (float)clientWidth;
		if (clientHeight)
			factorY = (float)_TextureTarget->getHeight() / (float)clientHeight;
		x *= factorX;
		y *= factorY;
		width *= factorX;
		height *= factorY;
	}

	// Setup gl viewport
	sint ix=(sint)((float)clientWidth*x+0.5f);
	clamp (ix, 0, (sint)clientWidth);
	sint iy=(sint)((float)clientHeight*y+0.5f);
	clamp (iy, 0, (sint)clientHeight);
	sint iwidth=(sint)((float)clientWidth*width+0.5f);
	clamp (iwidth, 0, (sint)clientWidth-ix);
	sint iheight=(sint)((float)clientHeight*height+0.5f);
	clamp (iheight, 0, (sint)clientHeight-iy);
	_DriverGLStates.viewport(ix, iy, iwidth, iheight);
}

// --------------------------------------------------
void CDriverGL3::getViewport(CViewport &viewport)
{
	H_AUTO_OGL(CDriverGL3_getViewport)
	viewport = _CurrViewport;
}

// --------------------------------------------------
void CDriverGL3::setupScissor (const class CScissor& scissor)
{
	H_AUTO_OGL(CDriverGL3_setupScissor)

	if (!hasDrawable()) return;

	// Setup gl viewport
	uint32 clientWidth, clientHeight;
	getRenderTargetSize(clientWidth, clientHeight);

	// Backup the scissor
	_CurrScissor= scissor;

	// Get scissor
	float x= scissor.X;
	float y= scissor.Y;
	float width= scissor.Width;
	float height= scissor.Height;

	// Render to texture : adjuste the scissor
	if (_TextureTarget)
	{
		float factorX = 1;
		float factorY = 1;
		if (clientWidth)
			factorX = (float) _TextureTarget->getWidth() / (float)clientWidth;
		if (clientHeight)
			factorY = (float) _TextureTarget->getHeight() / (float)clientHeight;
		x *= factorX;
		y *= factorY;
		width *= factorX;
		height *= factorY;
	}

	// enable or disable Scissor, but AFTER textureTarget adjust
	if (x==0.f && y==0.f && width>=1.f && height>=1.f)
	{
		_DriverGLStates.enableScissorTest(false);
	}
	else
	{
		// Setup gl scissor
		sint ix0=(sint)floor((float)clientWidth * x + 0.5f);
		clamp (ix0, 0, (sint)clientWidth);
		sint iy0=(sint)floor((float)clientHeight* y + 0.5f);
		clamp (iy0, 0, (sint)clientHeight);

		sint ix1=(sint)floor((float)clientWidth * (x+width) + 0.5f);
		clamp (ix1, 0, (sint)clientWidth);
		sint iy1=(sint)floor((float)clientHeight* (y+height) + 0.5f);
		clamp (iy1, 0, (sint)clientHeight);

		sint iwidth= ix1 - ix0;
		clamp (iwidth, 0, (sint)clientWidth);
		sint iheight= iy1 - iy0;
		clamp (iheight, 0, (sint)clientHeight);

		_DriverGLStates.scissor(ix0, iy0, iwidth, iheight);
		_DriverGLStates.enableScissorTest(true);
	}
}

uint8 CDriverGL3::getBitPerPixel ()
{
	H_AUTO_OGL(CDriverGL3_getBitPerPixel)
	return _CurrentMode.Depth;
}

const char *CDriverGL3::getVideocardInformation ()
{
	H_AUTO_OGL(CDriverGL3_getVideocardInformation)
	static char name[1024];

	if (!_Initialized) return "OpenGL isn't initialized";

	const char *vendor = (const char *) glGetString (GL_VENDOR);
	const char *renderer = (const char *) glGetString (GL_RENDERER);
	const char *version = (const char *) glGetString (GL_VERSION);

	smprintf(name, 1024, "OpenGL / %s / %s / %s", vendor, renderer, version);
	return name;
}

bool CDriverGL3::clipRect(NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL3_clipRect)
	// Clip the wanted rectangle with window.
	uint32 width, height;
	getWindowSize(width, height);

	sint32	xr=rect.right() ,yr=rect.bottom();

	clamp((sint32&)rect.X, (sint32)0, (sint32)width);
	clamp((sint32&)rect.Y, (sint32)0, (sint32)height);
	clamp((sint32&)xr, (sint32)rect.X, (sint32)width);
	clamp((sint32&)yr, (sint32)rect.Y, (sint32)height);
	rect.Width= xr-rect.X;
	rect.Height= yr-rect.Y;

	return rect.Width>0 && rect.Height>0;
}

void CDriverGL3::getBufferPart (CBitmap &bitmap, NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL3_getBufferPart)
	bitmap.reset();

	if (clipRect(rect))
	{
		bitmap.resize(rect.Width, rect.Height, CBitmap::RGBA);
		glReadPixels (rect.X, rect.Y, rect.Width, rect.Height, GL_RGBA, GL_UNSIGNED_BYTE, bitmap.getPixels ().getPtr());
	}
}

void CDriverGL3::getZBufferPart (std::vector<float>  &zbuffer, NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL3_getZBufferPart)
	zbuffer.clear();

#ifdef USE_OPENGLES3
	// glReadPixels of OpenGL ES 3.0 reads the colour buffer only (OpenGL ES 3.0, section 4.3.2):
	// GL_DEPTH_COMPONENT is a GL error there (ANGLE: "Invalid format and type combination") and
	// returns nothing
	static bool s_Warned = false;
	if (!s_Warned)
	{
		nlwarning("3D: The depth buffer cannot be read back under OpenGL ES 3.0, getZBuffer returns no values");
		s_Warned = true;
	}
	(void)rect;
#else
	if (clipRect(rect))
	{
		zbuffer.resize(rect.Width*rect.Height);

		// glPixelTransferf(GL_DEPTH_SCALE/GL_DEPTH_BIAS) removed: does not exist
		// in GL 3.3 core profile. Depth readback returns raw values without transfer.
		glReadPixels (rect.X, rect.Y, rect.Width, rect.Height, GL_DEPTH_COMPONENT , GL_FLOAT, &(zbuffer[0]));
	}
#endif
}

void CDriverGL3::getZBuffer (std::vector<float>  &zbuffer)
{
	H_AUTO_OGL(CDriverGL3_getZBuffer)
	CRect	rect(0,0);
	getWindowSize(rect.Width, rect.Height);
	getZBufferPart(zbuffer, rect);

	// OpenGL reads the rows from the bottom of the window: the first row is the top one, as in getBuffer
	if (zbuffer.size() == (size_t)rect.Width * rect.Height)
	{
		for (uint32 y = 0; y < rect.Height / 2; ++y)
		{
			std::swap_ranges(zbuffer.begin() + (size_t)y * rect.Width, zbuffer.begin() + (size_t)(y + 1) * rect.Width,
			    zbuffer.begin() + (size_t)(rect.Height - 1 - y) * rect.Width);
		}
	}
}

void CDriverGL3::getBuffer (CBitmap &bitmap)
{
	H_AUTO_OGL(CDriverGL3_getBuffer)
	CRect	rect(0,0);
	getWindowSize(rect.Width, rect.Height);
	getBufferPart(bitmap, rect);
	bitmap.flipV();
}

bool CDriverGL3::fillBuffer (CBitmap &bitmap)
{
	H_AUTO_OGL(CDriverGL3_fillBuffer)
	// fillBuffer is deprecated (movie shooter). glDrawPixels does not exist in GL 3.3 Core.
	return false;
}

// ***************************************************************************
void CDriverGL3::copyFrameBufferToTexture(ITexture *tex,
										 uint32 level,
										 uint32 offsetx,
										 uint32 offsety,
										 uint32 x,
										 uint32 y,
										 uint32 width,
										 uint32 height,
										 uint cubeFace /*= 0*/
										)
{
	H_AUTO_OGL(CDriverGL3_copyFrameBufferToTexture)
	bool compressed = false;
	getGlTextureFormat(*tex, compressed);
	nlassert(!compressed);
	// first, mark the texture as valid, and make sure there is a corresponding texture in the device memory
	setupTexture(*tex);
	CTextureDrvInfosGL3*	gltext = (CTextureDrvInfosGL3*)(ITextureDrvInfos*)(tex->TextureDrvShare->DrvTexture);
	//if (_RenderTargetFBO)
	//	gltext->activeFrameBufferObject(NULL);
	_DriverGLStates.activeTexture(0);
	// setup texture mode, after activeTexture()
	// FIXME GL3 TEXTUREMODE CDriverGLStates3::TTextureMode textureMode= CDriverGLStates3::Texture2D;

	// FIXME GL3 TEXTUREMODE if (gltext->TextureMode == GL_TEXTURE_RECTANGLE)
	// FIXME GL3 TEXTUREMODE 	textureMode = CDriverGLStates3::TextureRect;

	// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(textureMode);
	if (tex->isTextureCube())
	{
		_DriverGLStates.forceBindTexture(GL_TEXTURE_CUBE_MAP, gltext->ID);
		glCopyTexSubImage2D(NLCubeFaceToGLCubeFace[cubeFace], level, offsetx, offsety, x, y, width, height);
	}
	else
	{
		_DriverGLStates.forceBindTexture(gltext->TextureMode, gltext->ID);
		glCopyTexSubImage2D(gltext->TextureMode, level, offsetx, offsety, x, y, width, height);
	}
	// disable texturing.
	// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureDisabled);
	_CurrentTexture[0] = nullptr;
	_CurrentTextureInfoGL[0] = nullptr;
	//if (_RenderTargetFBO)
	//	gltext->activeFrameBufferObject(tex);
}

// ***************************************************************************
void			CDriverGL3::profileRenderedPrimitives(CPrimitiveProfile &pIn, CPrimitiveProfile &pOut)
{
	H_AUTO_OGL(CDriverGL3_profileRenderedPrimitives)
	pIn= _PrimitiveProfileIn;
	pOut= _PrimitiveProfileOut;
}


// ***************************************************************************
uint32			CDriverGL3::profileAllocatedTextureMemory()
{
	H_AUTO_OGL(CDriverGL3_profileAllocatedTextureMemory)
	return _AllocatedTextureMemory;
}


// ***************************************************************************
uint32			CDriverGL3::profileSetupedMaterials() const
{
	H_AUTO_OGL(CDriverGL3_profileSetupedMaterials)
	return _NbSetupMaterialCall;
}


// ***************************************************************************
uint32			CDriverGL3::profileSetupedModelMatrix() const
{
	H_AUTO_OGL(CDriverGL3_profileSetupedModelMatrix)

	return _NbSetupModelMatrixCall;
}

// ***************************************************************************
uint32 CDriverGL3::profileSetupedLights() const
{
	return m_NbSetupLightCall;
}

// ***************************************************************************
void			CDriverGL3::enableUsedTextureMemorySum (bool enable)
{
	H_AUTO_OGL(CDriverGL3_enableUsedTextureMemorySum)

	if (enable)
		nlinfo ("3D: PERFORMANCE INFO: enableUsedTextureMemorySum has been set to true in CDriverGL3");
	_SumTextureMemoryUsed=enable;
}


// ***************************************************************************
uint32			CDriverGL3::getUsedTextureMemory() const
{
	H_AUTO_OGL(CDriverGL3_getUsedTextureMemory)

	// Sum memory used
	uint32 memory=0;

	// For each texture used
	set<CTextureDrvInfosGL3*>::const_iterator ite=_TextureUsed.begin();
	while (ite!=_TextureUsed.end())
	{
		// Get the gl texture
		CTextureDrvInfosGL3*	gltext;
		gltext= (*ite);

		// Sum the memory used by this texture
		memory+=gltext->TextureMemory;

		// Next texture
		ite++;
	}

	// Return the count
	return memory;
}


// ***************************************************************************
void CDriverGL3::setMatrix2DForTextureOffsetAddrMode(const uint stage, const float mat[4])
{
	H_AUTO_OGL(CDriverGL3_setMatrix2DForTextureOffsetAddrMode)

	if (!supportTextureShaders()) return;
	//nlassert(supportTextureShaders());
	nlassert(stage < IDRV_MAT_MAXTEXTURES);
	_DriverGLStates.activeTexture(stage);

	//glTexEnvfv(GL_TEXTURE_SHADER_NV, GL_OFFSET_TEXTURE_MATRIX_NV, mat);
}

// ***************************************************************************
bool CDriverGL3::supportPerPixelLighting(bool specular) const
{
	H_AUTO_OGL(CDriverGL3_supportPerPixelLighting)

	// Per-pixel lighting is deprecated. The replacement is supportWorldSpacePPL().
	return false;
}

// ***************************************************************************
void CDriverGL3::setPerPixelLightingLight(CRGBA diffuse, CRGBA specular, float shininess)
{
	H_AUTO_OGL(CDriverGL3_setPerPixelLightingLight)

	_PPLExponent = shininess;
	_PPLightDiffuseColor = diffuse;
	_PPLightSpecularColor = specular;
}

// ***************************************************************************
bool CDriverGL3::supportWorldSpacePPL() const
{
	return true;
}

// ***************************************************************************
uint			CDriverGL3::getNbTextureStages() const
{
	H_AUTO_OGL(CDriverGL3_getNbTextureStages)

	return IDRV_MAT_MAXTEXTURES; // Must return this for compatibility
}

// ***************************************************************************
bool CDriverGL3::supportEMBM() const
{
	H_AUTO_OGL(CDriverGL3_supportEMBM);

	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::isEMBMSupportedAtStage(uint stage) const
{
	H_AUTO_OGL(CDriverGL3_isEMBMSupportedAtStage)

	nlassert(stage < IDRV_MAT_MAXTEXTURES);
	return true;
}

// ***************************************************************************
void CDriverGL3::setEMBMMatrix(const uint stage,const float mat[4])
{
	H_AUTO_OGL(CDriverGL3_setEMBMMatrix)

	nlassert(stage < IDRV_MAT_MAXTEXTURES);
	memcpy(_EMBMMatrix[stage], mat, sizeof(float) * 4);
}

// ***************************************************************************
void CDriverGL3::initEMBM()
{
	H_AUTO_OGL(CDriverGL3_initEMBM);

	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; ++i)
	{
		_EMBMMatrix[i][0] = 0.0f;
		_EMBMMatrix[i][1] = 0.0f;
		_EMBMMatrix[i][2] = 0.0f;
		_EMBMMatrix[i][3] = 0.0f;
	}
}

// ***************************************************************************
void CDriverGL3::forceNativeFragmentPrograms(bool nativeOnly)
{
}

// ***************************************************************************
void CDriverGL3::finish()
{
	H_AUTO_OGL(CDriverGL3_finish)
	glFinish();
}

// ***************************************************************************
void CDriverGL3::flush()
{
	H_AUTO_OGL(CDriverGL3_flush)
	glFlush();
}

// ***************************************************************************
void	CDriverGL3::setSwapVBLInterval(uint interval)
{
	H_AUTO_OGL(CDriverGL3_setSwapVBLInterval)

	if (!_Initialized)
		return;

	bool res = true;

#if NL3D_GL3_EGL
	res = eglSwapInterval(m_EglDisplay, (EGLint)interval) == EGL_TRUE;
#elif defined(NL_OS_WINDOWS)
	if (_Extensions.WGLEXTSwapControl)
	{
		res = nwglSwapIntervalEXT(interval) == TRUE;
	}
#elif defined(NL_OS_MAC)
	[_ctx setValues:(GLint*)&interval forParameter:NSOpenGLCPSwapInterval];
#elif defined(NL_OS_UNIX) && !defined(__EMSCRIPTEN__)
	if (_win && _Extensions.GLXEXTSwapControl)
	{
		res = nglXSwapIntervalEXT(_dpy, _win, interval) == 0;
	}
	else if (_Extensions.GLXSGISwapControl)
	{
		res = nglXSwapIntervalSGI(interval) == 0;
	}
	else if (_Extensions.GLXMESASwapControl)
	{
		res = nglXSwapIntervalMESA(interval) == 0;
	}
#endif

	if (res)
	{
		_Interval = interval;
	}
	else
	{
		nlwarning("Could not set swap interval");
	}
}

// ***************************************************************************
uint	CDriverGL3::getSwapVBLInterval()
{
	H_AUTO_OGL(CDriverGL3_getSwapVBLInterval)

#if NL3D_GL3_EGL
	// EGL has no query: the interval is the last one that was set
#elif defined(NL_OS_WINDOWS)
	if (_Extensions.WGLEXTSwapControl)
	{
		return nwglGetSwapIntervalEXT();
	}
#elif defined(NL_OS_MAC)
#elif defined(NL_OS_UNIX) && !defined(__EMSCRIPTEN__)
	if (_win && _Extensions.GLXEXTSwapControl)
	{
		uint swap, maxSwap;
		glXQueryDrawable(_dpy, _win, GLX_SWAP_INTERVAL_EXT, &swap);
		glXQueryDrawable(_dpy, _win, GLX_MAX_SWAP_INTERVAL_EXT, &maxSwap);
		nlwarning("The swap interval is %u and the max swap interval is %u", swap, maxSwap);
		return swap;
	}
	else if (_Extensions.GLXMESASwapControl)
	{
		return nglXGetSwapIntervalMESA();
	}
#endif

	return _Interval;
}

// ***************************************************************************
void	CDriverGL3::startProfileVBHardLock()
{
	if (_VBHardProfiling)
		return;

	// start
	_VBHardProfiles.clear();
	_VBHardProfiles.reserve(50);
	_VBHardProfiling= true;
	_CurVBHardLockCount= 0;
	_NumVBHardProfileFrame= 0;
}

// ***************************************************************************
void	CDriverGL3::endProfileVBHardLock(vector<std::string> &result)
{
	if (!_VBHardProfiling)
		return;

	// Fill infos.
	result.clear();
	result.resize(_VBHardProfiles.size() + 1);
	float	total= 0;
	for (uint i=0;i<_VBHardProfiles.size();i++)
	{
		const	uint tmpSize= 256;
		char	tmp[tmpSize];
		CVBHardProfile	&vbProf= _VBHardProfiles[i];
		const char	*vbName;
		if (vbProf.VBHard && !vbProf.VBHard->getName().empty())
		{
			vbName= vbProf.VBHard->getName().c_str();
		}
		else
		{
			vbName= "????";
		}
		// Display in ms.
		float	timeLock= (float)CTime::ticksToSecond(vbProf.AccumTime)*1000 / max(_NumVBHardProfileFrame,1U);
		smprintf(tmp, tmpSize, "%16s%c: %2.3f ms", vbName, vbProf.Change?'*':' ', timeLock);
		total+= timeLock;

		result[i]= tmp;
	}
	result[_VBHardProfiles.size()]= toString("Total: %2.3f", total);

	// clear.
	_VBHardProfiling= false;
	_VBHardProfiles.clear();
	std::vector<CVBHardProfile>().swap(_VBHardProfiles);
}

// ***************************************************************************
void	CDriverGL3::appendVBHardLockProfile(NLMISC::TTicks time, CVertexBuffer *vb)
{
	// must allocate a new place?
	if (_CurVBHardLockCount>=_VBHardProfiles.size())
	{
		_VBHardProfiles.resize(_VBHardProfiles.size()+1);
		// set the original VBHard
		_VBHardProfiles[_CurVBHardLockCount].VBHard= vb;
	}

	// Accumulate.
	_VBHardProfiles[_CurVBHardLockCount].AccumTime+= time;
	// if change of VBHard for this chrono place
	if (_VBHardProfiles[_CurVBHardLockCount].VBHard != vb)
	{
		// flag, and set new
		_VBHardProfiles[_CurVBHardLockCount].VBHard= vb;
		_VBHardProfiles[_CurVBHardLockCount].Change= true;
	}

	// next!
	_CurVBHardLockCount++;
}

// ***************************************************************************
void CDriverGL3::startProfileIBLock()
{
	// not implemented
}

// ***************************************************************************
void CDriverGL3::endProfileIBLock(std::vector<std::string> &/* result */)
{
	// not implemented
}

// ***************************************************************************
void CDriverGL3::profileIBAllocation(std::vector<std::string> &/* result */)
{
	// not implemented
}

// ***************************************************************************
void	CDriverGL3::profileVBHardAllocation(std::vector<std::string> &result)
{
	result.clear();
	result.reserve(1000);
	result.push_back(toString("Memory Allocated: %4d Ko in AGP / %4d Ko in VRAM",
		getAvailableVertexAGPMemory()/1000, getAvailableVertexVRAMMemory()/1000));
	result.push_back(toString("Num VBHard: %d", _VertexBufferGLSet.Set.size()));

	uint	totalMemUsed= 0;
	set<IVertexBufferGL3*>::iterator	it;
	for (it= _VertexBufferGLSet.Set.begin(); it!=_VertexBufferGLSet.Set.end(); it++)
	{
		IVertexBufferGL3	*vbHard= *it;
		if (vbHard)
		{
			uint	vSize= vbHard->VB->getVertexSize();
			uint	numVerts= vbHard->VB->getNumVertices();
			totalMemUsed+= vSize*numVerts;
		}
	}
	result.push_back(toString("Mem Used: %4d Ko", totalMemUsed/1000));

	for (it= _VertexBufferGLSet.Set.begin(); it!=_VertexBufferGLSet.Set.end(); it++)
	{
		IVertexBufferGL3	*vbHard= *it;
		if (vbHard)
		{
			uint	vSize= vbHard->VB->getVertexSize();
			uint	numVerts= vbHard->VB->getNumVertices();
			result.push_back(toString("  %16s: %4d ko (format: %d / numVerts: %d)",
				vbHard->VB->getName().c_str(), vSize*numVerts/1000, vSize, numVerts));
		}
	}
}

// ***************************************************************************
// GL_NVX_gpu_memory_info constants (not in all glext.h versions)
#ifndef GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX
#define GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX 0x9047
#endif

sint CDriverGL3::getTotalVideoMemory() const
{
	H_AUTO_OGL(CDriverGL3_getTotalVideoMemory);

	if (_Extensions.NVXGPUMemoryInfo)
	{
		GLint memoryInKiB = 0;
		glGetIntegerv(GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX, &memoryInKiB);

		nlinfo("3D: GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX returned %d KiB", memoryInKiB);
		return memoryInKiB;
	}

	if (_Extensions.ATIMeminfo)
	{
		GLint params[4];
		glGetIntegerv(GL_TEXTURE_FREE_MEMORY_ATI, params);

		nlinfo("3D: GL_TEXTURE_FREE_MEMORY_ATI returned %d KiB", params[0]);
		return params[0];
	}

	return -1;
}

// ***************************************************************************
bool CDriverGL3::supportCloudRenderSinglePass() const
{
	H_AUTO_OGL(CDriverGL3_supportCloudRenderSinglePass)

	// Cloud shader (CCloud) is deprecated and will not be supported in the GL3 driver.
	// It was only used in the Snowballs demo and was removed from Ryzom.
	return false;
}

// ***************************************************************************
bool CDriverGL3::supportMADOperator() const
{
	H_AUTO_OGL(CDriverGL3_supportMADOperator)

	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::supportLargeUBOArrays() const
{
	return _MaxLightTableSize >= NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY;
}

// ***************************************************************************
uint CDriverGL3::getNumAdapter() const
{
	H_AUTO_OGL(CDriverGL3_getNumAdapter)

	return 1;
}

// ***************************************************************************
bool CDriverGL3::getAdapter(uint adapter, CAdapter &desc) const
{
	H_AUTO_OGL(CDriverGL3_getAdapter)

	if (adapter == 0)
	{
		desc.DeviceName = (const char *) glGetString (GL_RENDERER);
		desc.Driver = (const char *) glGetString (GL_VERSION);
		desc.Vendor= (const char *) glGetString (GL_VENDOR);

		desc.Description = "Default OpenGL adapter";
		desc.DeviceId = 0;
		desc.DriverVersion = 0;
		desc.Revision = 0;
		desc.SubSysId = 0;
		desc.VendorId = 0;
		return true;
	}
	return false;
}

// ***************************************************************************
bool CDriverGL3::setAdapter(uint adapter)
{
	H_AUTO_OGL(CDriverGL3_setAdapter)

	return adapter == 0;
}

// ***************************************************************************
CVertexBuffer::TVertexColorType CDriverGL3::getVertexColorFormat() const
{
	H_AUTO_OGL(CDriverGL3_CDriverGL)

	return CVertexBuffer::TRGBA;
}

// ***************************************************************************
void CDriverGL3::startBench (bool wantStandardDeviation, bool quick, bool reset)
{
	CHTimer::startBench (wantStandardDeviation, quick, reset);
}

// ***************************************************************************
void CDriverGL3::endBench ()
{
	CHTimer::endBench ();
}

// ***************************************************************************
void CDriverGL3::displayBench (class NLMISC::CLog *log)
{
	// diplay
	CHTimer::displayHierarchicalByExecutionPathSorted(log, CHTimer::TotalTime, true, 48, 2);
	CHTimer::displayHierarchical(log, true, 48, 2);
	CHTimer::displayByExecutionPath(log, CHTimer::TotalTime);
	CHTimer::display(log, CHTimer::TotalTime);
	CHTimer::display(log, CHTimer::TotalTimeWithoutSons);
}

// ***************************************************************************
uint32 CDriverGL3::setDiagnostics(uint32 options)
{
	uint32 supported = DiagnosticDebugOutput | DiagnosticAllPrograms | DiagnosticProgramSources | DiagnosticNoSeparablePrograms
	    | DiagnosticFailCombinedVertexProgram | DiagnosticFailLinkedProgram | DiagnosticUniqueProgramSources | DiagnosticLateOcclusionQueries
	    | DiagnosticRefuseVertexPrograms;
#ifndef USE_OPENGLES3
	// the programs generated for each material are separable GLSL 3.30 programs, which OpenGL ES has not
	supported |= DiagnosticPerMaterialPrograms;
#endif
	m_Diagnostics = options & supported;
	return supported;
}

// ***************************************************************************
bool CDriverGL3::getProgramStats(CProgramStats &stats) const
{
	stats = m_ProgramStats;
	stats.CombinedPrograms = m_UseMegaShaders;
	stats.LinkedPrograms = m_UseMegaShaders && m_LinkedMegaShaders;
	stats.PixelClipPlanes = m_PPClipPlanes;
	stats.HeldPrograms = countCombinedPrograms() + (uint32)m_VPBuiltinCache.size() + (uint32)m_PPBuiltinCache.size();
	return true;
}

// ***************************************************************************
void CDriverGL3::resetProgramBuilds()
{
	for (uint i = 0; i < ProgramBuildCount; ++i)
	{
		m_ProgramBuilds[i] = 0;
		m_ProgramBuildTicks[i] = 0;
	}
	m_SlowestProgramBuildTicks = 0;
	m_SlowestProgramBuild.clear();
	m_DisplaySetupTicks = NLMISC::CTime::getPerformanceTime();
	m_ProgramBuildSummaryLogged = false;
}

// ***************************************************************************
NLMISC::TTicks CDriverGL3::noteProgramBuild(TProgramBuild build, NLMISC::TTicks start, const char *stageName, const std::string &name, const std::string *partner)
{
	const NLMISC::TTicks ticks = NLMISC::CTime::getPerformanceTime() - start;
	++m_ProgramBuilds[build];
	m_ProgramBuildTicks[build] += ticks;
	// (a text is made for the build that is slower than every one before it only)
	if (ticks <= m_SlowestProgramBuildTicks && !m_SlowestProgramBuild.empty())
		return ticks;
	m_SlowestProgramBuildTicks = ticks;
	if (build == ProgramBuildPairLink)
		m_SlowestProgramBuild = NLMISC::toString("the link of VP '%s' with PP '%s'", name.c_str(), partner ? partner->c_str() : "?");
	else if (build == ProgramBuildStageLink)
		m_SlowestProgramBuild = NLMISC::toString("the link of %s '%s' by itself", stageName, name.c_str());
	else
		m_SlowestProgramBuild = NLMISC::toString("the compile of %s '%s'", stageName, name.c_str());
	return ticks;
}

// ***************************************************************************
void CDriverGL3::logProgramBuildSummary()
{
	m_ProgramBuildSummaryLogged = true;
	const double compileMs = NLMISC::CTime::ticksToSecond(m_ProgramBuildTicks[ProgramBuildCompile]) * 1000.0;
	const double stageLinkMs = NLMISC::CTime::ticksToSecond(m_ProgramBuildTicks[ProgramBuildStageLink]) * 1000.0;
	const double pairLinkMs = NLMISC::CTime::ticksToSecond(m_ProgramBuildTicks[ProgramBuildPairLink]) * 1000.0;
	const double sinceSetupMs = NLMISC::CTime::ticksToSecond(NLMISC::CTime::getPerformanceTime() - m_DisplaySetupTicks) * 1000.0;
	std::string slowest;
	if (!m_SlowestProgramBuild.empty())
		slowest = NLMISC::toString("; the slowest was %s, %.1f ms", m_SlowestProgramBuild.c_str(), NLMISC::CTime::ticksToSecond(m_SlowestProgramBuildTicks) * 1000.0);
	nlinfo("GL3: Programs until the first buffer swap of the display: %u shader texts compiled in %.1f ms, %u stages linked by themselves in %.1f ms, "
	       "%u pairs linked in %.1f ms, together %.1f ms of the %.1f ms since the setup of the display began%s. "
	       "What the display compiles after this swap is not counted here%s",
	    m_ProgramBuilds[ProgramBuildCompile], compileMs, m_ProgramBuilds[ProgramBuildStageLink], stageLinkMs,
	    m_ProgramBuilds[ProgramBuildPairLink], pairLinkMs, compileMs + stageLinkMs + pairLinkMs, sinceSetupMs, slowest.c_str(),
	    (m_Diagnostics & DiagnosticUniqueProgramSources) ? ". Every shader text was made unique to this run (IDriver::DiagnosticUniqueProgramSources)" : "");
}

// ***************************************************************************
namespace {

const char *debugSourceName(GLenum source)
{
	switch (source)
	{
	case NL_GL_DEBUG_SOURCE_API: return "API";
	case NL_GL_DEBUG_SOURCE_WINDOW_SYSTEM: return "window system";
	case NL_GL_DEBUG_SOURCE_SHADER_COMPILER: return "shader compiler";
	case NL_GL_DEBUG_SOURCE_THIRD_PARTY: return "third party";
	case NL_GL_DEBUG_SOURCE_APPLICATION: return "application";
	default: return "other source";
	}
}

const char *debugTypeName(GLenum type)
{
	switch (type)
	{
	case NL_GL_DEBUG_TYPE_ERROR: return "error";
	case NL_GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: return "deprecated behavior";
	case NL_GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: return "undefined behavior";
	case NL_GL_DEBUG_TYPE_PORTABILITY: return "portability";
	case NL_GL_DEBUG_TYPE_PERFORMANCE: return "performance";
	default: return "other";
	}
}

const char *debugSeverityName(GLenum severity)
{
	switch (severity)
	{
	case NL_GL_DEBUG_SEVERITY_HIGH: return "high";
	case NL_GL_DEBUG_SEVERITY_MEDIUM: return "medium";
	case NL_GL_DEBUG_SEVERITY_LOW: return "low";
	case NL_GL_DEBUG_SEVERITY_NOTIFICATION: return "notification";
	default: return "unknown";
	}
}

// Called by the implementation in the thread of the GL call that has the message (synchronous output)
void NL_GL_DEBUG_APIENTRY debugOutputCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar *message, const void * /* userParam */)
{
	std::string text;
	if (message)
		text = (length >= 0) ? std::string(message, (size_t)length) : std::string(message);
	if (type == NL_GL_DEBUG_TYPE_ERROR || type == NL_GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR || severity == NL_GL_DEBUG_SEVERITY_HIGH)
		nlwarning("3D: GL debug, %s from the %s (id %u, severity %s): %s", debugTypeName(type), debugSourceName(source), (uint)id, debugSeverityName(severity), text.c_str());
	else
		nlinfo("3D: GL debug, %s from the %s (id %u, severity %s): %s", debugTypeName(type), debugSourceName(source), (uint)id, debugSeverityName(severity), text.c_str());
}

} // namespace

void CDriverGL3::enableDebugOutput()
{
	bool khrDebug = false;
	if (!setupDebugOutput(khrDebug))
	{
		nlwarning("3D: The debug output is asked for, the context has none (OpenGL 4.3, GL_KHR_debug or GL_ARB_debug_output)");
		return;
	}
	// GL_DEBUG_OUTPUT is the switch of GL_KHR_debug, on by default only in a debug context;
	// GL_ARB_debug_output has no such state
	if (khrDebug)
		glEnable(NL_GL_DEBUG_OUTPUT);
	glEnable(NL_GL_DEBUG_OUTPUT_SYNCHRONOUS);
	nglDebugMessageControl(NL_GL_DONT_CARE, NL_GL_DONT_CARE, NL_GL_DONT_CARE, 0, nullptr, GL_TRUE);
	nglDebugMessageCallback(debugOutputCallback, this);
	nlinfo("3D: The debug messages of the context go into the log, synchronously");
}

#ifdef NL_DEBUG
void CDriverGL3::dumpMappedBuffers()
{
	// Vertex array ranges removed in GL3 driver
}
#endif

// ***************************************************************************
bool CDriverGL3::supportOcclusionQuery() const
{
	H_AUTO_OGL(CDriverGL3_supportOcclusionQuery)

	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::supportTextureRectangle() const
{
	H_AUTO_OGL(CDriverGL3_supportTextureRectangle);

	// This is deprecated in favour of NPOT, 
	// see supportNonPowerOfTwoTextures
	return false;
}

// ***************************************************************************
bool CDriverGL3::supportPackedDepthStencil() const
{
	H_AUTO_OGL(CDriverGL3_supportPackedDepthStencil);

	return _Extensions.GLCore;
}

// ***************************************************************************
bool CDriverGL3::supportFrameBufferObject() const
{
	H_AUTO_OGL(CDriverGL3_supportFrameBufferObject);

	return _Extensions.GLCore;
}

// ***************************************************************************
IOcclusionQuery *CDriverGL3::createOcclusionQuery()
{
	H_AUTO_OGL(CDriverGL3_createOcclusionQuery)

	GLuint id;
	nglGenQueries(1, &id);
	if (id == 0) return nullptr;
	COcclusionQueryGL3 *oqgl = new COcclusionQueryGL3;
	oqgl->Driver = this;
	oqgl->ID = id;
	oqgl->OcclusionType = IOcclusionQuery::NotAvailable;
	_OcclusionQueryList.push_front(oqgl);
	oqgl->Iterator = _OcclusionQueryList.begin();
	oqgl->VisibleCount = 0;
	oqgl->EndFrame = 0;
	return oqgl;

}

// ***************************************************************************
void CDriverGL3::deleteOcclusionQuery(IOcclusionQuery *oq)
{
	H_AUTO_OGL(CDriverGL3_deleteOcclusionQuery);

	if (!oq) return;
	COcclusionQueryGL3 *oqgl = NLMISC::safe_cast<COcclusionQueryGL3 *>(oq);
	nlassert((CDriverGL3 *) oqgl->Driver == this); // should come from the same driver
	oqgl->Driver = nullptr;
	nlassert(oqgl->ID != 0);
	// (a flare lets go of its queries where it goes, not where the driver draws)
	CContextScope scope(*this);
	GLuint id = oqgl->ID;
	nglDeleteQueries(1, &id);
	_OcclusionQueryList.erase(oqgl->Iterator);
	if (oqgl == _CurrentOcclusionQuery)
	{
		_CurrentOcclusionQuery = nullptr;
	}
	delete oqgl;

}

// GLES 3 has no sample-counting query target; the boolean any-samples target
// is sufficient for the flare system (without a draw query the visibility
// test degrades to visible/occluded anyway)
#ifdef USE_OPENGLES3
#define NL_GL3_OCCLUSION_QUERY_TARGET GL_ANY_SAMPLES_PASSED
#else
#define NL_GL3_OCCLUSION_QUERY_TARGET GL_SAMPLES_PASSED
#endif

// ***************************************************************************
void COcclusionQueryGL3::begin()
{
	H_AUTO_OGL(COcclusionQueryGL3_begin);

	nlassert(Driver);
	nlassert(Driver->_CurrentOcclusionQuery == NULL); // only one query at a time
	nlassert(ID);
	nglBeginQuery(NL_GL3_OCCLUSION_QUERY_TARGET, ID);
	Driver->_CurrentOcclusionQuery = this;
	OcclusionType = NotAvailable;
	VisibleCount = 0;

}

// ***************************************************************************
void COcclusionQueryGL3::end()
{
	H_AUTO_OGL(COcclusionQueryGL3_end);

	nlassert(Driver);
	nlassert(Driver->_CurrentOcclusionQuery == this); // only one query at a time
	nlassert(ID);
	nglEndQuery(NL_GL3_OCCLUSION_QUERY_TARGET);
	Driver->_CurrentOcclusionQuery = nullptr;
	EndFrame = Driver->_SwapBufferCounter;
}

// ***************************************************************************
IOcclusionQuery::TOcclusionType COcclusionQueryGL3::getOcclusionType()
{
	H_AUTO_OGL(COcclusionQueryGL3_getOcclusionType);

	nlassert(Driver);
	nlassert(ID);
	nlassert(Driver->_CurrentOcclusionQuery != this); // can't query result between a begin/end pair!

	// IDriver::DiagnosticLateOcclusionQueries: the result comes frames after the query, as from a device that draws behind
	if (OcclusionType == NotAvailable && (Driver->m_Diagnostics & IDriver::DiagnosticLateOcclusionQueries) != 0
	    && Driver->_SwapBufferCounter < EndFrame + IDriver::DiagnosticLateOcclusionFrames)
		return NotAvailable;
	if (OcclusionType == NotAvailable)
	{
		GLuint result;
		nglGetQueryObjectuiv(ID, GL_QUERY_RESULT_AVAILABLE, &result);
		if (result != GL_FALSE)
		{
			nglGetQueryObjectuiv(ID, GL_QUERY_RESULT, &result);
			OcclusionType = result != 0 ? NotOccluded : Occluded;
			VisibleCount = (uint)result;
		}
	}

	return OcclusionType;
}

// ***************************************************************************
uint COcclusionQueryGL3::getVisibleCount()
{
	H_AUTO_OGL(COcclusionQueryGL3_getVisibleCount)
	nlassert(Driver);
	nlassert(ID);
	nlassert(Driver->_CurrentOcclusionQuery != this); // can't query result between a begin/end pair!
	if (getOcclusionType() == NotAvailable) return 0;
	return VisibleCount;
}

// ***************************************************************************
void CDriverGL3::getNumPerStageConstant(uint &lightedMaterial, uint &unlightedMaterial) const
{
	lightedMaterial = IDRV_MAT_MAXTEXTURES;
	unlightedMaterial = IDRV_MAT_MAXTEXTURES;
}

// ***************************************************************************
void CDriverGL3::beginDialogMode()
{
}

// ***************************************************************************
void CDriverGL3::endDialogMode()
{
}

// ***************************************************************************
void displayGLError(GLenum error)
{
	switch(error)
	{
	case GL_NO_ERROR: nlwarning("GL_NO_ERROR"); break;
	case GL_INVALID_ENUM: nlwarning("GL_INVALID_ENUM"); break;
	case GL_INVALID_VALUE: nlwarning("GL_INVALID_VALUE"); break;
	case GL_INVALID_OPERATION: nlwarning("GL_INVALID_OPERATION"); break;
	case GL_STACK_OVERFLOW: nlwarning("GL_STACK_OVERFLOW"); break;
	case GL_STACK_UNDERFLOW: nlwarning("GL_STACK_UNDERFLOW"); break;
	case GL_OUT_OF_MEMORY: nlwarning("GL_OUT_OF_MEMORY"); break;
	default:
		nlwarning("GL_ERROR");
		break;
	}
}

} // NLDRIVERGL3

} // NL3D
