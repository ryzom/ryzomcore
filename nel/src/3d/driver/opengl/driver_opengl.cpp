// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010-2020  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2010  Robert TIMM (rti) <mail@rtti.de>
// Copyright (C) 2013-2023  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl.h"
#include "driver_opengl.h"
#include "driver_opengl_extension.h"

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
#include "driver_opengl_vertex_buffer_hard.h"


using namespace std;
using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif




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

#ifdef USE_OPENGLES

class CDriverGLEsNelLibrary : public INelLibrary {
	void onLibraryLoaded(bool firstTime) { }
	void onLibraryUnloaded(bool lastTime) { }
};
NLMISC_DECL_PURE_LIB(CDriverGLEsNelLibrary)

#else

class CDriverGLNelLibrary : public INelLibrary {
	void onLibraryLoaded(bool firstTime) { }
	void onLibraryUnloaded(bool lastTime) { }
};
NLMISC_DECL_PURE_LIB(CDriverGLNelLibrary)

#endif

#endif /* #ifndef NL_STATIC */

namespace NL3D {

#ifdef NL_STATIC

#ifdef USE_OPENGLES

IDriver* createGlEsDriverInstance ()
{
	return new NLDRIVERGLES::CDriverGL;
}

#else

IDriver* createGlDriverInstance ()
{
	return new NLDRIVERGL::CDriverGL;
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
	return new CDriverGL;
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
		return new CDriverGL;
	}

	uint32 NL3D_interfaceVersion ()
	{
		return IDriver::InterfaceVersion;
	}
}

#endif // NL_OS_WINDOWS

#endif // NL_STATIC

#ifdef NL_STATIC
#ifdef USE_OPENGLES
namespace NLDRIVERGLES {
#else
namespace NLDRIVERGL {
#endif
#endif

CMaterial::CTexEnv CDriverGL::_TexEnvReplace;


#ifdef NL_OS_WINDOWS
uint CDriverGL::_Registered=0;
#endif // NL_OS_WINDOWS

// Version of the driver. Not the interface version!! Increment when implementation of the driver change.
const uint32 CDriverGL::ReleaseVersion = 0x11;

// Number of register to allocate for the EXTVertexShader extension
const uint CDriverGL::_EVSNumConstant = 97;

GLenum CDriverGL::NLCubeFaceToGLCubeFace[6] =
{
	GL_TEXTURE_CUBE_MAP_POSITIVE_X_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_X_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_Z_ARB,
	GL_TEXTURE_CUBE_MAP_POSITIVE_Z_ARB,
	GL_TEXTURE_CUBE_MAP_POSITIVE_Y_ARB,
	GL_TEXTURE_CUBE_MAP_NEGATIVE_Y_ARB
};

// ***************************************************************************
CDriverGL::CDriverGL()
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

#ifdef USE_OPENGLES

	_EglDisplay = 0;
	_EglContext = 0;
	_EglSurface = 0;

#elif defined(NL_OS_WINDOWS)

	_PBuffer = NULL;
	_hRC = NULL;
	_hDC = NULL;

#elif defined(NL_OS_MAC)

	_ctx                = nil;
	_glView             = nil;
	m_WindowDelegate    = nil;
	_backBufferHeight   = 0;
	_backBufferWidth    = 0;
	m_FullscreenWindow  = false;
	m_WindowedStyleMask = 0;
	m_WindowedFrame     = NSZeroRect;
	m_WindowedPresentationOptions = 0;

#elif defined (NL_OS_UNIX)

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
	m_MinimizedPictureUnsupportedReported = false;
#endif // NL_OS_WINDOWS

	m_WindowFrameBuffer = 0;

	_ColorDepth = ColorDepth32;

	_DefaultCursor = EmptyCursor;
	_BlankCursor = EmptyCursor;

	_AlphaBlendedCursorSupported = false;
	_AlphaBlendedCursorSupportRetrieved = false;
	_CurrCol = CRGBA::White;
	_CurrRot = 0;
	_CurrHotSpotX = 0;
	_CurrHotSpotY = 0;
	_CursorScale = 1.f;
	_MouseCaptured = false;

	_NeedToRestoreGammaRamp = false;
	m_GammaRampWritten = false;

	_win = EmptyWindow;
	_WindowX = 0;
	_WindowY = 0;
	_WindowFocus = true;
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

	_LightSetupDirty= false;
	_ModelViewMatrixDirty= false;
	_RenderSetupDirty= false;
	// All lights default pos.
	uint i;
	for(i=0;i<MaxLight;i++)
		_LightDirty[i]= false;

	_CurrentGlNormalize= false;
	_ForceNormalize= false;

	_AGPVertexArrayRange = nullptr;
	_VRAMVertexArrayRange = nullptr;
	_CurrentVertexArrayRange = nullptr;
	_CurrentVertexBufferHard = nullptr;
	_NVCurrentVARPtr = nullptr;
	_NVCurrentVARSize= 0;
	_SupportVBHard= false;
	_SlowUnlockVBHard= false;
	_MaxVerticesByVBHard= 0;

	_AllocatedTextureMemory= 0;

	_ForceDXTCCompression= false;
	_ForceTextureResizePower= 0;
	_ForceNativeFragmentPrograms = true;

	_SumTextureMemoryUsed = false;

	_NVTextureShaderEnabled = false;

	_UserClipPlaneEnableMask = 0;

	_AnisotropicFilter = 0.f;

	// Compute the Flag which say if one texture has been changed in CMaterial.
	// Also include TEXMAT — legacy driver polls tex matrices every frame, so ignore the touch flag.
	_MaterialAllTextureTouchedFlag= IDRV_TOUCHED_TEXMAT;
	for(i = 0; i < IDRV_MAT_MAXTEXTURES; i++)
	{
		_MaterialAllTextureTouchedFlag |= IDRV_TOUCHED_TEX[i];
	}

	_UserTexMatEnabled = 0;

	// Ligtmap preca.
	_LastVertexSetupIsLightMap= false;
	for(i=0; i < IDRV_MAT_MAXTEXTURES; i++)
		_LightMapUVMap[i]= -1;
	// reserve enough space to never reallocate, nor test for reallocation.
	_LightMapLUT.resize(NL3D_DRV_MAX_LIGHTMAP);
	// must set replace for alpha part.
	_LightMapLastStageEnv.Env.OpAlpha= CMaterial::Replace;
	_LightMapLastStageEnv.Env.SrcArg0Alpha= CMaterial::Texture;
	_LightMapLastStageEnv.Env.OpArg0Alpha= CMaterial::SrcAlpha;

	_ProjMatDirty = true;

	std::fill(_StageSupportEMBM, _StageSupportEMBM + IDRV_MAT_MAXTEXTURES, false);

	ATIWaterShaderHandleNoDiffuseMap = 0;
	ATIWaterShaderHandle = 0;
	ATICloudShaderHandle = 0;

	_ATIDriverVersion = 0;
	_ATIFogRangeFixed = true;

	std::fill(ARBWaterShader, ARBWaterShader + 8, 0);
	_CurWaterPassIsARB = false;

///	buildCausticCubeMapTex();

	_SpecularBatchOn= false;

	_PolygonSmooth= false;
	m_Diagnostics = 0;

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

	_LightMapDynamicLightEnabled = false;
	_LightMapDynamicLightDirty= false;
	_LightTableMode= false;
	m_NbSetupLightCall = 0;

	_CurrentMaterialSupportedShader= CMaterial::Normal;

	// to avoid any problem if light0 never setted up, and ligthmap rendered
	_UserLight0.setupDirectional(CRGBA::Black, CRGBA::White, CRGBA::White, CVector::K);

	_TextureTargetCubeFace = 0;
	_TextureTargetUpload = false;
	m_ZeroAreaRenderTargetReported = false;
}

// ***************************************************************************
CDriverGL::~CDriverGL()
{
	H_AUTO_OGL(CDriverGL_CDriverGLDtor)
	release();
}

// --------------------------------------------------
void CDriverGL::recordContextForReport()
{
	const char *vendor = (const char *)glGetString(GL_VENDOR);
	const char *renderer = (const char *)glGetString(GL_RENDERER);
	const char *version = (const char *)glGetString(GL_VERSION);
	recordReportEntry(CDriverReportEntry::Identity, "vendor", "Vendor", vendor ? vendor : "");
	recordReportEntry(CDriverReportEntry::Identity, "renderer", "Renderer", renderer ? renderer : "");
	recordReportEntry(CDriverReportEntry::Identity, "version", "Version", version ? version : "");

	GLint maxTextureSize = 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
	recordReportEntry(CDriverReportEntry::Limit, "texture_size", "Largest texture", NLMISC::toString("%dx%d", (sint)maxTextureSize, (sint)maxTextureSize));

	// the extensions of the context, and those of its window system
	std::vector<std::string> lists;
	const char *extensions = (const char *)glGetString(GL_EXTENSIONS);
	if (extensions)
		lists.push_back(extensions);
#ifdef USE_OPENGLES
	const char *windowSystem = nullptr;
#elif defined(NL_OS_WINDOWS)
	const char *windowSystem = nwglGetExtensionsStringARB ? nwglGetExtensionsStringARB(_hDC) : nullptr;
#elif defined(NL_OS_UNIX) && !defined(NL_OS_MAC)
	const char *windowSystem = glXQueryExtensionsString(_dpy, DefaultScreen(_dpy));
#else
	const char *windowSystem = nullptr;
#endif
	if (windowSystem)
		lists.push_back(windowSystem);
	recordExtensions(lists);
}

// --------------------------------------------------
void CDriverGL::fillDriverReport(CDriverReport &report) const
{
	// what the context has for the features, each with what the engine does without it
	report.addYesNo(CDriverReportEntry::Capability, "texture_compression_s3tc", "S3TC texture compression (DXTC)", _Extensions.EXTTextureCompressionS3TC,
	    _Extensions.EXTTextureCompressionS3TC ? "" : "the compressed textures of the game are decompressed when they are loaded, and take more memory");
	report.addYesNo(CDriverReportEntry::Capability, "render_to_texture", "Drawing into textures", supportFrameBufferObject(),
	    supportFrameBufferObject() ? "GL_EXT_framebuffer_object" : "the context has no GL_EXT_framebuffer_object: what is drawn into a texture is copied from the window");
	report.addYesNo(CDriverReportEntry::Capability, "packed_depth_stencil", "Depth and stencil in one buffer", supportPackedDepthStencil());
	report.addYesNo(CDriverReportEntry::Capability, "texture_rectangle", "Rectangle textures", supportTextureRectangle());
	report.addYesNo(CDriverReportEntry::Capability, "cube_map_textures", "Cube map textures", _Extensions.ARBTextureCubeMap);
	report.addYesNo(CDriverReportEntry::Capability, "multisample", "Multisample antialiasing", _Extensions.ARBMultisample);

	// the bloom, and the antialiasing filter with it (supportBloomEffect)
	if (!supportBloomEffect())
	{
		std::string missing;
		if (!supportVertexProgram(CVertexProgram::nelvp))
			missing += "vertex programs";
		if (!supportFrameBufferObject())
			missing += std::string(missing.empty() ? "" : ", ") + "GL_EXT_framebuffer_object";
		if (!supportPackedDepthStencil())
			missing += std::string(missing.empty() ? "" : ", ") + "GL_EXT_packed_depth_stencil";
		if (!supportTextureRectangle())
			missing += std::string(missing.empty() ? "" : ", ") + "rectangle textures";
		report.setReason("bloom", "the context lacks: " + missing);
	}
	// the water of the engine (supportWaterShader)
	if (!supportWaterShader())
		report.setReason("water_shader", "the water is drawn flat, with its environment map as a texture: the context has no vertex programs, or none of GL_ARB_fragment_program, GL_ATI_fragment_shader and GL_NV_texture_shader");
	else if (const char *clipMissing = vertexProgramClipPlanesMissing())
		report.setReason("water_scene_reflections", std::string("the water reflects its environment map: ") + clipMissing);
	// checkForPerPixelLightingSupport
	if (!report.isYes("per_pixel_lighting"))
	{
		const CDriverReportEntry *lighting = report.find("per_pixel_lighting");
		report.setReason("per_pixel_lighting", (lighting ? lighting->Reason : std::string()) + ": it needs vertex programs that the device runs itself, cube map textures, GL_NV_texture_env_combine4 or GL_ATI_texture_env_combine3, and two texture stages with specular, three without");
	}
}

// --------------------------------------------------
bool CDriverGL::setupDisplay()
{
	H_AUTO_OGL(CDriverGL_setupDisplay)

	// Driver caps.
	//=============
	// Retrieve the extensions for the current context.
	if (!registerGlExtensions(_Extensions))
		return false;

	vector<string> lines;
	explode(_Extensions.toString(), string("\n"), lines);
	for(uint i = 0; i < lines.size(); i++)
		nlinfo("3D: %s", lines[i].c_str());

#ifdef USE_OPENGLES
	registerEGlExtensions(_Extensions, _EglDisplay);
#elif defined(NL_OS_WINDOWS)
	registerWGlExtensions(_Extensions, _hDC);
#elif defined(NL_OS_MAC)
#elif defined(NL_OS_UNIX)
	registerGlXExtensions(_Extensions, _dpy, DefaultScreen(_dpy));
#endif // NL_OS_WINDOWS

	recordContextForReport();

	// Check required extensions!!
	// ARBMultiTexture is a OpenGL 1.2 required extension.
	if(!_Extensions.ARBMultiTexture)
	{
		nlwarning("Missing Required GL extension: GL_ARB_multitexture. Update your driver");
		throw EBadDisplay("Missing Required GL extension: GL_ARB_multitexture. Update your driver");
	}

	if(!_Extensions.EXTTextureEnvCombine)
	{
		recordDecision("texture_environments", "Texture environments", "all set to modulate",
		    "missing important GL extension: GL_EXT_texture_env_combine, the materials do not combine their textures as they are made to", true);
	}

	// Get num of light for this driver
	int numLight;
	glGetIntegerv (GL_MAX_LIGHTS, &numLight);
	_MaxDriverLight=(uint)numLight;
	if (_MaxDriverLight>MaxLight)
		_MaxDriverLight=MaxLight;

	// All User Light are disabled by Default
	uint i;
	for(i=0;i<MaxLight;i++)
		_UserLightEnable[i]= false;
	// and no slot holds a light of the table
	forgetLightTableSlots();

	// init _DriverGLStates
	_DriverGLStates.init(_Extensions.ARBTextureCubeMap, (_Extensions.NVTextureRectangle || _Extensions.EXTTextureRectangle || _Extensions.ARBTextureRectangle), _MaxDriverLight);

	// Init OpenGL/Driver defaults.
	//=============================
	glViewport(0,0,_CurrentMode.Width,_CurrentMode.Height);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0,_CurrentMode.Width,_CurrentMode.Height,0,-1.0f,1.0f);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
#ifndef USE_OPENGLES
	glDisable(GL_AUTO_NORMAL);
#endif
	glDisable(GL_COLOR_MATERIAL);
#ifndef USE_OPENGLES
	glEnable(GL_DITHER);
#endif
	glDisable(GL_FOG);
	glDisable(GL_LINE_SMOOTH);
#ifndef USE_OPENGLES
	glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
#endif
	glEnable(GL_DEPTH_TEST);
	glDisable(GL_NORMALIZE);
#ifndef USE_OPENGLES
	glDisable(GL_COLOR_SUM_EXT);
#endif

	_CurrViewport.init(0.f, 0.f, 1.f, 1.f);
	_CurrScissor.initFullScreen();
	_CurrentGlNormalize= false;
	_ForceNormalize= false;
	// Setup defaults for blend, lighting ...
	_DriverGLStates.forceDefaults(inlGetNumTextStages());
	// Default delta camera pos.
	_PZBCameraPos= CVector::Null;

	if (_NVTextureShaderEnabled)
	{
		enableNVTextureShader(false);
	}

	// Be always in EXTSeparateSpecularColor.
	if(_Extensions.EXTSeparateSpecularColor)
	{
#ifndef USE_OPENGLES
		glLightModeli((GLenum)GL_LIGHT_MODEL_COLOR_CONTROL_EXT, GL_SEPARATE_SPECULAR_COLOR_EXT);
#endif
	}

	if (_Extensions.ARBFragmentShader)
	{
		_ForceNativeFragmentPrograms = false;
	}

	_VertexProgramEnabled= false;
	_PixelProgramEnabled= false;
	_LastSetupGLArrayVertexProgram= false;

	// Init VertexArrayRange according to supported extenstion.
	_SupportVBHard= false;
	_SlowUnlockVBHard= false;
	_MaxVerticesByVBHard= 0;

	// Try with ARB ext first.
	if (_Extensions.ARBVertexBufferObject)
	{
		_AGPVertexArrayRange= new CVertexArrayRangeARB(this);
		_VRAMVertexArrayRange= new CVertexArrayRangeARB(this);
		_SupportVBHard= true;
		_MaxVerticesByVBHard = std::numeric_limits<uint32>::max(); // cant' know the value..
	}
#ifndef USE_OPENGLES
	// Next with NVidia ext
	else if(_Extensions.NVVertexArrayRange)
	{
		_AGPVertexArrayRange= new CVertexArrayRangeNVidia(this);
		_VRAMVertexArrayRange= new CVertexArrayRangeNVidia(this);
		_SupportVBHard= true;
		_MaxVerticesByVBHard= _Extensions.NVVertexArrayRangeMaxVertex;
	}
	else if(_Extensions.ATITextureEnvCombine3 && _Extensions.ATIVertexArrayObject)
	{
		// NB
		// on Radeon 9200 and below : ATI_vertex_array_object is better (no direct access to AGP with ARB_vertex_buffer_object -> slow unlock)
		// on Radeon 9500 and above : ARB_vertex_buffer_object is better
		if (!_Extensions.ATIMapObjectBuffer)
		{
			_AGPVertexArrayRange= new CVertexArrayRangeATI(this);
			_VRAMVertexArrayRange= new CVertexArrayRangeATI(this);
			// BAD ATI extension scheme.
			_SlowUnlockVBHard= true;
		}
		else
		{
			_AGPVertexArrayRange= new CVertexArrayRangeMapObjectATI(this);
			_VRAMVertexArrayRange= new CVertexArrayRangeMapObjectATI(this);
		}
		_SupportVBHard= true;
		// _MaxVerticesByVBHard= 65535; // should always work with recent drivers.
		// tmp fix for ati
		_MaxVerticesByVBHard= 16777216;
	}
#endif

	// Reset VertexArrayRange.
	_CurrentVertexArrayRange = nullptr;
	_CurrentVertexBufferHard = nullptr;
	_NVCurrentVARPtr = nullptr;
	_NVCurrentVARSize= 0;

	// what the vertex buffers are made with, for the report
	const char *vertexBuffers = "the memory of the program";
	const char *vertexBuffersReason = "the context has no extension for vertex buffers in the memory of the device; the vertices are sent again for each draw";
	if (_Extensions.DisableHardwareVertexArrayAGP)
		vertexBuffersReason = "the vertex buffers of the device are switched off by the application (disableHardwareVertexArrayAGP); the vertices are sent again for each draw";
	else if (_Extensions.VertexBuffersOffForThreeStages)
		vertexBuffersReason = "the vertex buffers of a device with three texture stages are not used (a fault of the Radeon 7200); the vertices are sent again for each draw";
	if (_SupportVBHard)
	{
		vertexBuffersReason = "";
		if (_Extensions.ARBVertexBufferObject)
			vertexBuffers = "GL_ARB_vertex_buffer_object";
#ifndef USE_OPENGLES
		else if (_Extensions.NVVertexArrayRange)
			vertexBuffers = "GL_NV_vertex_array_range";
		else if (_SlowUnlockVBHard)
		{
			vertexBuffers = "GL_ATI_vertex_array_object";
			vertexBuffersReason = "the device has no GL_ATI_map_object_buffer: a vertex buffer is copied to the device each time it is unlocked";
		}
		else
			vertexBuffers = "GL_ATI_vertex_array_object with GL_ATI_map_object_buffer";
#endif
	}

	if (_SupportVBHard)
	{
		// try to allocate 16Mo by default of AGP Ram.
		initVertexBufferHard(NL3D_DRV_VERTEXARRAY_AGP_INIT_SIZE, 0);

		// If not success to allocate at least a minimum space in AGP, then disable completely VBHard feature
		if( _AGPVertexArrayRange->sizeAllocated()==0 )
		{
			vertexBuffers = "the memory of the program";
			vertexBuffersReason = "the device gave no memory for vertex buffers; the vertices are sent again for each draw";
			// reset any allocated VRAM space.
			resetVertexArrayRange();

			// delete containers
			delete _AGPVertexArrayRange;
			delete _VRAMVertexArrayRange;
			_AGPVertexArrayRange = nullptr;
			_VRAMVertexArrayRange = nullptr;

			// disable.
			_SupportVBHard= false;
			_SlowUnlockVBHard= false;
			_MaxVerticesByVBHard= 0;
		}
	}

	recordDecision("vertex_buffers", "Vertex buffers", vertexBuffers, vertexBuffersReason);

	// Init embm if present
	//===========================================================
	initEMBM();

	// Init fragment shaders if present
	//===========================================================
	initFragmentShaders();
#ifndef USE_OPENGLES
	// What draws the water, as setupWaterPass picks it: the texture shader first where there is one, the fragment
	// programs for the water whose reflectivity is calculated, and where there is no texture shader
	if (!supportWaterShader())
	{
		const bool forWater = _Extensions.NVTextureShader || _Extensions.ARBFragmentProgram || _Extensions.ATIFragmentShader;
		recordDecision("water_programs", "Programs of the water", "none",
		    forWater ? "the context has no vertex programs to draw the water with" : "the context has none of GL_ARB_fragment_program, GL_ATI_fragment_shader and GL_NV_texture_shader");
	}
	else if (_Extensions.NVTextureShader)
	{
		if (ARBWaterShader[4] != 0)
			recordDecision("water_programs", "Programs of the water", "GL_NV_texture_shader", "and GL_ARB_fragment_program for the water whose reflectivity is calculated");
		else if (ARBWaterShader[0] != 0)
			recordDecision("water_programs", "Programs of the water", "GL_NV_texture_shader", "the fragment programs that are loaded are not used: those of the calculated reflectivity did not load");
		else if (_Extensions.ARBFragmentProgram)
			recordDecision("water_programs", "Programs of the water", "GL_NV_texture_shader", "the GL_ARB_fragment_program programs of the water did not load");
		else if (_Extensions.ATIFragmentShader)
			recordDecision("water_programs", "Programs of the water", "GL_NV_texture_shader", "GL_ATI_fragment_shader is not used where the texture shader is");
		else
			recordDecision("water_programs", "Programs of the water", "GL_NV_texture_shader", "the context has no fragment programs for the water");
	}
	else if (ARBWaterShader[0] != 0)
	{
		recordDecision("water_programs", "Programs of the water", "GL_ARB_fragment_program");
	}
	else if (ATIWaterShaderHandleNoDiffuseMap != 0)
	{
		recordDecision("water_programs", "Programs of the water", "GL_ATI_fragment_shader", "the context has no GL_ARB_fragment_program that loads them");
	}
	else
	{
		recordDecision("water_programs", "Programs of the water", "none", "the fragment programs of the water did not load (see the warnings before)", true);
	}
#endif

	// Activate the default texture environnments for all stages.
	//===========================================================
	for(uint stage=0;stage<inlGetNumTextStages(); stage++)
	{
		// init no texture.
		_CurrentTexture[stage] = nullptr;
		_CurrentTextureInfoGL[stage] = nullptr;
		// texture are disabled in DriverGLStates.forceDefaults().

		// init default env.
		CMaterial::CTexEnv	env;	// envmode init to default.
		env.ConstantColor.set(255,255,255,255);
		forceActivateTexEnvMode(stage, env);
		forceActivateTexEnvColor(stage, env);

		// Not special TexEnv.
		_CurrentTexEnvSpecial[stage]= TexEnvSpecialDisabled;

		// set All TexGen by default to identity matrix (prefer use the textureMatrix scheme)
		_DriverGLStates.activeTextureARB(stage);
#ifndef USE_OPENGLES
		GLfloat		params[4];
		params[0]=1; params[1]=0; params[2]=0; params[3]=0;
		glTexGenfv(GL_S, GL_OBJECT_PLANE, params);
		glTexGenfv(GL_S, GL_EYE_PLANE, params);
		params[0]=0; params[1]=1; params[2]=0; params[3]=0;
		glTexGenfv(GL_T, GL_OBJECT_PLANE, params);
		glTexGenfv(GL_T, GL_EYE_PLANE, params);
		params[0]=0; params[1]=0; params[2]=1; params[3]=0;
		glTexGenfv(GL_R, GL_OBJECT_PLANE, params);
		glTexGenfv(GL_R, GL_EYE_PLANE, params);
		params[0]=0; params[1]=0; params[2]=0; params[3]=1;
		glTexGenfv(GL_Q, GL_OBJECT_PLANE, params);
		glTexGenfv(GL_Q, GL_EYE_PLANE, params);
#endif
	}

	resetTextureShaders();

	_PPLExponent = 1.f;
	_PPLightDiffuseColor = NLMISC::CRGBA::White;
	_PPLightSpecularColor = NLMISC::CRGBA::White;

	// Backward compatibility: default lighting is Light0 default openGL
	// meaning that light direction is always (0,1,0) in eye-space
	// use enableLighting(0....), to get normal behaviour
	_DriverGLStates.enableLight(0, true);
	_LightMode[0] = CLight::DirectionalLight;
	_WorldLightDirection[0] = CVector::Null;

	_Initialized = true;

	_ForceDXTCCompression= false;
	_ForceTextureResizePower= 0;

	// Reset profiling.
	_AllocatedTextureMemory= 0;
	_TextureUsed.clear();
	_PrimitiveProfileIn.reset();
	_PrimitiveProfileOut.reset();
	_NbSetupMaterialCall= 0;
	_NbSetupModelMatrixCall= 0;
	m_NbSetupLightCall = 0;

	// check whether per pixel lighting shader is supported
	checkForPerPixelLightingSupport();

	// the vertex programs were given up below, and the report has why
	bool vertexShaderLost = false;
#ifndef USE_OPENGLES
	// if EXTVertexShader is used, bind the standard GL arrays, and allocate constant
	if (!_Extensions.NVVertexProgram && !_Extensions.ARBVertexProgram && _Extensions.EXTVertexShader)
	{
		_EVSPositionHandle	= nglBindParameterEXT(GL_CURRENT_VERTEX_EXT);
		_EVSNormalHandle	= nglBindParameterEXT(GL_CURRENT_NORMAL);
		_EVSColorHandle		= nglBindParameterEXT(GL_CURRENT_COLOR);

		if (!_EVSPositionHandle || !_EVSNormalHandle || !_EVSColorHandle)
		{
			recordDecision("vertex_programs", "Vertex programs", "none", "unable to bind input parameters for use with EXT_vertex_shader, vertex program support is disabled", true);
			_Extensions.EXTVertexShader = false;
			vertexShaderLost = true;
		}
		else
		{
			// bind texture units
			for(uint k = 0; k < 8; ++k)
			{
				_EVSTexHandle[k] = nglBindTextureUnitParameterEXT(GL_TEXTURE0_ARB + k, GL_CURRENT_TEXTURE_COORDS);
			}
			// Other attributes are managed using variant pointers :
			// Secondary color
			// Fog Coords
			// Skin Weight
			// Skin palette
			// This mean that they must have 4 components

			// Allocate invariants. One assitionnal variant is needed for fog coordinate if fog bug is not fixed in driver version
			_EVSConstantHandle = nglGenSymbolsEXT(GL_VECTOR_EXT, GL_INVARIANT_EXT, GL_FULL_RANGE_EXT, _EVSNumConstant + (_ATIFogRangeFixed ? 0 : 1));

			if (_EVSConstantHandle == 0)
			{
				recordDecision("vertex_programs", "Vertex programs", "none", "unable to allocate constants for EXT_vertex_shader, vertex program support is disabled", true);
				_Extensions.EXTVertexShader = false;
				vertexShaderLost = true;
			}
		}
	}
#endif

	// The extension the vertex programs of the engine are run with (see preferARBVertexProgram and the dispatch of
	// compileVertexProgram)
	if (_Extensions.NVVertexProgram || _Extensions.ARBVertexProgram || _Extensions.EXTVertexShader)
	{
		if (preferARBVertexProgram())
			recordDecision("vertex_programs", "Vertex programs", "GL_ARB_vertex_program", "with GL_NV_vertex_program2_option, for the programs that clip");
		else if (_Extensions.NVVertexProgram)
			recordDecision("vertex_programs", "Vertex programs", _Extensions.NVVertexProgramEmulated ? "GL_NV_vertex_program, run on the processor" : "GL_NV_vertex_program",
			    _Extensions.NVVertexProgramEmulated ? "the device has no GL_NV_texture_shader, which is taken as the sign that it does not run the programs itself" : "");
		else if (_Extensions.ARBVertexProgram)
			recordDecision("vertex_programs", "Vertex programs", "GL_ARB_vertex_program");
		else
			recordDecision("vertex_programs", "Vertex programs", "GL_EXT_vertex_shader");
	}
	else if (_Extensions.DisableHardwareVertexProgram)
	{
		recordDecision("vertex_programs", "Vertex programs", "none", "switched off by the application (disableHardwareVertexProgram)");
	}
	else if (!vertexShaderLost)
	{
		recordDecision("vertex_programs", "Vertex programs", "none", "the context has none of GL_NV_vertex_program, GL_ARB_vertex_program and GL_EXT_vertex_shader");
	}

	// The planar reflections of the water need vertex programs that clip (CWaterReflectionManager asks
	// supportVertexProgramClipPlanes): said once, for the context
	// (as the report tells the water that reflects the scene: with the water of the engine, and planes that clip)
	const bool vertexPrograms = _Extensions.NVVertexProgram || _Extensions.ARBVertexProgram || _Extensions.EXTVertexShader;
	if (!supportWaterShader())
		recordDecision("water_reflection", "Reflection in the water", "the environment map", "the water is drawn flat, with its environment map as a texture");
	else if (const char *clipMissing = vertexProgramClipPlanesMissing())
		recordDecision("water_reflection", "Reflection in the water", "the environment map", std::string("not the scene on this context: ") + clipMissing);
	else
		recordDecision("water_reflection", "Reflection in the water", "the scene, where the application asks for it",
		    vertexPrograms ? "the vertex programs of this context clip" : "the context draws without vertex programs, and clips as it always did");

	// Get initial VBL interval
	_Interval = getSwapVBLInterval();

	return true;
}

// ***************************************************************************
bool CDriverGL::stretchRect(ITexture * /* srcText */, NLMISC::CRect &/* srcRect */, ITexture * /* destText */, NLMISC::CRect &/* destRect */)
{
	H_AUTO_OGL(CDriverGL_stretchRect)

	return false;
}

// ***************************************************************************
bool CDriverGL::supportBloomEffect() const
{
	return (supportVertexProgram(CVertexProgram::nelvp) && supportFrameBufferObject() && supportPackedDepthStencil() && supportTextureRectangle());
}

// ***************************************************************************
bool CDriverGL::supportNonPowerOfTwoTextures() const
{
	return _Extensions.ARBTextureNonPowerOfTwo;
}

// ***************************************************************************
bool CDriverGL::isTextureRectangle(ITexture * tex) const
{
	return (!supportNonPowerOfTwoTextures() && supportTextureRectangle() && tex->isOffscreenTexture() && tex->mipMapOff()
			&& (!isPowerOf2(tex->getWidth()) || !isPowerOf2(tex->getHeight())));
}

// ***************************************************************************
bool CDriverGL::activeFrameBufferObject(ITexture * tex)
{
	if(supportFrameBufferObject()/* && supportPackedDepthStencil()*/)
	{
		// No texture stays bound across a switch of the frame buffer, either way: every stage is left with no
		// texture bound or enabled, and the cache of the stages knows it, so the materials drawn after the switch
		// bind their textures again. A texture that a drawing into a target read and that stays bound into the
		// drawing into the window after it is read as all zeros there by some drivers (NVIDIA 582.05), until it is
		// bound again. The activation of a target also unbinds the texture of the active stage itself, so that the
		// target is not read while it is drawn into.
		unbindTextureStages();
		if(tex)
		{
			CTextureDrvInfosGL*	gltext = (CTextureDrvInfosGL*)(ITextureDrvInfos*)(tex->TextureDrvShare->DrvTexture);
			return gltext->activeFrameBufferObject(tex);
		}
		else
		{
			// the frame buffer of the window, or what stands for it (see getWindowFrameBuffer)
			nglBindFramebufferEXT(GL_FRAMEBUFFER_EXT, m_WindowFrameBuffer);
			return true;
		}
	}

	return false;
}

// ***************************************************************************
void CDriverGL::unbindTextureStages()
{
	for (uint stage = 0; stage < inlGetNumTextStages(); ++stage)
	{
		_DriverGLStates.activeTextureARB(stage);
		_DriverGLStates.setTextureMode(CDriverGLStates::TextureDisabled);
		glBindTexture(GL_TEXTURE_2D, 0);
		if (_Extensions.ARBTextureCubeMap)
			glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, 0);
#ifndef USE_OPENGLES
		if (supportTextureRectangle())
			glBindTexture(GL_TEXTURE_RECTANGLE_NV, 0);
#endif
		_CurrentTexture[stage] = nullptr;
		_CurrentTextureInfoGL[stage] = nullptr;
	}
}

// --------------------------------------------------
void CDriverGL::disableHardwareVertexProgram()
{
	H_AUTO_OGL(CDriverGL_disableHardwareVertexProgram)
	_Extensions.DisableHardwareVertexProgram= true;
}

void CDriverGL::disableHardwarePixelProgram()
{
	H_AUTO_OGL(CDriverGL_disableHardwarePixelProgram)
	_Extensions.DisableHardwarePixelProgram= true;
}

// ***************************************************************************
void CDriverGL::disableHardwareVertexArrayAGP()
{
	H_AUTO_OGL(CDriverGL_disableHardwareVertexArrayAGP)
	_Extensions.DisableHardwareVertexArrayAGP= true;
}

// ***************************************************************************
void CDriverGL::disableHardwareTextureShader()
{
	H_AUTO_OGL(CDriverGL_disableHardwareTextureShader)
	_Extensions.DisableHardwareTextureShader= true;
}

// --------------------------------------------------
void CDriverGL::resetTextureShaders()
{
	H_AUTO_OGL(CDriverGL_resetTextureShaders);

#ifndef USE_OPENGLES
	if (_Extensions.NVTextureShader)
	{
		glEnable(GL_TEXTURE_SHADER_NV);

		for (uint stage = 0; stage < inlGetNumTextStages(); ++stage)
		{
			_DriverGLStates.activeTextureARB(stage);
			if (stage != 0)
			{
				glTexEnvi(GL_TEXTURE_SHADER_NV, GL_PREVIOUS_TEXTURE_INPUT_NV, GL_TEXTURE0_ARB + stage - 1);
			}

			glTexEnvi(GL_TEXTURE_SHADER_NV, GL_SHADER_OPERATION_NV, GL_NONE);

			_CurrentTexAddrMode[stage] = GL_NONE;
		}

		glDisable(GL_TEXTURE_SHADER_NV);

		_NVTextureShaderEnabled = false;
	}
#endif
}

// --------------------------------------------------
bool CDriverGL::isTextureExist(const ITexture&tex)
{
	H_AUTO_OGL(CDriverGL_isTextureExist)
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
bool CDriverGL::clear2D(CRGBA rgba)
{
	H_AUTO_OGL(CDriverGL_clear2D)
	glClearColor((float)rgba.R/255.0f,(float)rgba.G/255.0f,(float)rgba.B/255.0f,(float)rgba.A/255.0f);

	glClear(GL_COLOR_BUFFER_BIT);

	return true;
}

// --------------------------------------------------
bool CDriverGL::clearZBuffer(float zval)
{
	H_AUTO_OGL(CDriverGL_clearZBuffer);

#ifdef USE_OPENGLES
	glClearDepthf(zval);
#else
	glClearDepth(zval);
#endif

	_DriverGLStates.enableZWrite(true);
	glClear(GL_DEPTH_BUFFER_BIT);

	return true;
}

// --------------------------------------------------
bool CDriverGL::clearStencilBuffer(sint stencilval)
{
	H_AUTO_OGL(CDriverGL_clearStencilBuffer)
	glClearStencil(stencilval);

	glClear(GL_STENCIL_BUFFER_BIT);

	return true;
}

// --------------------------------------------------
void CDriverGL::setColorMask (bool bRed, bool bGreen, bool bBlue, bool bAlpha)
{
	H_AUTO_OGL(CDriverGL_setColorMask )
	glColorMask (bRed, bGreen, bBlue, bAlpha);
}

// --------------------------------------------------
bool CDriverGL::swapBuffers()
{
	H_AUTO_OGL(CDriverGL_swapBuffers)

	++ _SwapBufferCounter;
	// Reset texture shaders
	//resetTextureShaders();
	activeVertexProgram(nullptr);
	activePixelProgram(nullptr);

#ifndef USE_OPENGLES
	/* Yoyo: must do this (GeForce bug ??) else weird results if end render with a VBHard.
		Setup a std vertex buffer to ensure NVidia synchronisation.
	*/
	if (!_Extensions.ARBVertexBufferObject && _Extensions.NVVertexArrayRange)
	{
		static	CVertexBuffer	dummyVB; // STATIC GPU RESOURCE: Blocks multiple driver instances
		static	bool			dummyVBinit= false;
		if(!dummyVBinit)
		{
			dummyVBinit= true;
			// setup a full feature VB (maybe not useful ... :( ).
			dummyVB.setVertexFormat(CVertexBuffer::PositionFlag|CVertexBuffer::NormalFlag|
				CVertexBuffer::PrimaryColorFlag|CVertexBuffer::SecondaryColorFlag|
				CVertexBuffer::TexCoord0Flag|CVertexBuffer::TexCoord1Flag|
				CVertexBuffer::TexCoord2Flag|CVertexBuffer::TexCoord3Flag
				);
			// some vertices.
			dummyVB.setNumVertices(10);
		}
		// activate each frame to close VBHard rendering.
		//	NVidia: This also force a SetFence on if last VB was a VBHard, "closing" it before swap.
		//
		activeVertexBuffer(dummyVB);
		nlassert(_CurrentVertexBufferHard==NULL);
	}

	/* PATCH For Possible NVidia Synchronisation.
	/*/
	// Because of Bug with GeForce, must finishFence() for all VBHard.
	/*set<IVertexBufferHardGL*>::iterator		itVBHard= _VertexBufferHardSet.Set.begin();
	while(itVBHard != _VertexBufferHardSet.Set.end() )
	{
		// Need only to do it for NVidia VB ones.
		if((*itVBHard)->NVidiaVertexBufferHard)
		{
			CVertexBufferHardGLNVidia	*vbHardNV= static_cast<CVertexBufferHardGLNVidia*>(*itVBHard);
			// If needed, "flush" these VB.
			vbHardNV->finishFence();
		}
		itVBHard++;
	}*/
	/* Need to Do this code only if Synchronisation PATCH before not done!
		AS NV_Fence GeForce Implementation says. Test each frame the NVFence, until completion.
		NB: finish is not required here. Just test. This is like a "non block synchronisation"
	 */
	if (!_Extensions.ARBVertexBufferObject && _Extensions.NVVertexArrayRange)
	{
		set<IVertexBufferHardGL*>::iterator		itVBHard= _VertexBufferHardSet.Set.begin();
		while(itVBHard != _VertexBufferHardSet.Set.end() )
		{
			if((*itVBHard)->VBType == IVertexBufferHardGL::NVidiaVB)
			{
				CVertexBufferHardGLNVidia	*vbHardNV= static_cast<CVertexBufferHardGLNVidia*>(*itVBHard);
				if(vbHardNV->isFenceSet())
				{
					// update Fence Cache.
					vbHardNV->testFence();
				}
			}
			itVBHard++;
		}
	}
#endif

	if (!_WndActive)
	{
		if (_AGPVertexArrayRange) _AGPVertexArrayRange->updateLostBuffers();
		if (_VRAMVertexArrayRange) _VRAMVertexArrayRange->updateLostBuffers();
	}

#ifdef NL_OS_WINDOWS
	// In the picture mode of a minimized window the frame that ends was drawn into the frame buffer object
	// that stands for the window: it is the picture of the window, when the desktop compositor waits for one
	if (m_MinimizedPictureMode)
		endMinimizedPictureFrame();
#endif // NL_OS_WINDOWS

#ifdef USE_OPENGLES

	eglSwapBuffers (_EglDisplay, _EglSurface);

#elif defined(NL_OS_WINDOWS)

	SwapBuffers(_hDC);

#elif defined(NL_OS_MAC)

	[_ctx flushBuffer];

#elif defined (NL_OS_UNIX)

	glXSwapBuffers(_dpy, _win);

#endif // NL_OS_WINDOWS

#ifdef NL_OS_WINDOWS
	// Between two frames: picture mode is entered or left, for the frame to come
	if (m_MinimizedPictureMode || m_MinimizedPicture.isSupplied())
		updateMinimizedPictureMode();
#endif // NL_OS_WINDOWS

#ifndef USE_OPENGLES
	// Activate the default texture environnments for all stages.
	//===========================================================
	// This is not a requirement, but it ensure a more stable state each frame.
	// (well, maybe the good reason is "it hides much more the bugs"  :o) ).
	for(uint stage=0;stage<inlGetNumTextStages(); stage++)
	{
		// init no texture.
		_CurrentTexture[stage] = nullptr;
		_CurrentTextureInfoGL[stage] = nullptr;
		// texture are disabled in DriverGLStates.forceDefaults().

		// init default env.
		CMaterial::CTexEnv	env;	// envmode init to default.
		env.ConstantColor.set(255,255,255,255);
		forceActivateTexEnvMode(stage, env);
		forceActivateTexEnvColor(stage, env);
	}

	// Activate the default material.
	//===========================================================
	// Same reasoning as textures :)
	_DriverGLStates.forceDefaults(inlGetNumTextStages());
	if (_NVTextureShaderEnabled)
	{
		glDisable(GL_TEXTURE_SHADER_NV);
		_NVTextureShaderEnabled = false;
	}
#endif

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
	if(_VBHardProfiling)
	{
		_CurVBHardLockCount= 0;
		_NumVBHardProfileFrame++;
	}
	// on ati, if the window is inactive, check all vertex buffer to see which one are lost
	if (_AGPVertexArrayRange) _AGPVertexArrayRange->updateLostBuffers();
	if (_VRAMVertexArrayRange) _VRAMVertexArrayRange->updateLostBuffers();
	return true;
}

// --------------------------------------------------
bool CDriverGL::release()
{
	H_AUTO_OGL(CDriverGL_release)

	// release only if the driver was initialized
	if (!_Initialized)
	{
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC) && !defined(USE_OPENGLES)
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

	// Call IDriver::release() before, to destroy textures, shaders and VBs...
	IDriver::release();

	nlassert(_DepthStencilFBOs.empty());

	_SwapBufferCounter = 0;

	// delete querries
	while (!_OcclusionQueryList.empty())
	{
		deleteOcclusionQuery(_OcclusionQueryList.front());
	}

	deleteFragmentShaders();

	// release caustic cube map
//	_CauticCubeMap = NULL;

	// Reset VertexArrayRange.
	resetVertexArrayRange();

	// delete containers
	delete _AGPVertexArrayRange;
	delete _VRAMVertexArrayRange;
	_AGPVertexArrayRange = nullptr;
	_VRAMVertexArrayRange = nullptr;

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
void CDriverGL::setupViewport (const class CViewport& viewport)
{
	H_AUTO_OGL(CDriverGL_setupViewport )

	if (_win == EmptyWindow) return;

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
		if(clientWidth)
			factorX = (float)_TextureTarget->getWidth() / (float)clientWidth;
		if(clientHeight)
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
	glViewport (ix, iy, iwidth, iheight);
}

// --------------------------------------------------
void CDriverGL::getViewport(CViewport &viewport)
{
	H_AUTO_OGL(CDriverGL_getViewport)
	viewport = _CurrViewport;
}

// --------------------------------------------------
void CDriverGL::setupScissor (const class CScissor& scissor)
{
	H_AUTO_OGL(CDriverGL_setupScissor )

	if (_win == EmptyWindow) return;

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
		if(clientWidth)
			factorX = (float) _TextureTarget->getWidth() / (float)clientWidth;
		if(clientHeight)
			factorY = (float) _TextureTarget->getHeight() / (float)clientHeight;
		x *= factorX;
		y *= factorY;
		width *= factorX;
		height *= factorY;
	}

	// enable or disable Scissor, but AFTER textureTarget adjust
	if(x==0.f && y==0.f && width>=1.f && height>=1.f)
	{
		glDisable(GL_SCISSOR_TEST);
	}
	else
	{
		// Setup gl scissor
		sint ix0=(sint)floor((float)clientWidth * x + 0.5f);
		clamp (ix0, 0, (sint)clientWidth);
		sint iy0=(sint)floor((float)clientHeight* y + 0.5f);
		clamp (iy0, 0, (sint)clientHeight);

		sint ix1=(sint)floor((float)clientWidth * (x+width) + 0.5f );
		clamp (ix1, 0, (sint)clientWidth);
		sint iy1=(sint)floor((float)clientHeight* (y+height) + 0.5f );
		clamp (iy1, 0, (sint)clientHeight);

		sint iwidth= ix1 - ix0;
		clamp (iwidth, 0, (sint)clientWidth);
		sint iheight= iy1 - iy0;
		clamp (iheight, 0, (sint)clientHeight);

		glScissor (ix0, iy0, iwidth, iheight);
		glEnable(GL_SCISSOR_TEST);
	}
}

uint8 CDriverGL::getBitPerPixel ()
{
	H_AUTO_OGL(CDriverGL_getBitPerPixel )
	return _CurrentMode.Depth;
}

const char *CDriverGL::getVideocardInformation ()
{
	H_AUTO_OGL(CDriverGL_getVideocardInformation)
	static char name[1024];

	if (!_Initialized) return "OpenGL isn't initialized";

	const char *vendor = (const char *) glGetString (GL_VENDOR);
	const char *renderer = (const char *) glGetString (GL_RENDERER);
	const char *version = (const char *) glGetString (GL_VERSION);

	smprintf(name, 1024, "OpenGL / %s / %s / %s", vendor, renderer, version);
	return name;
}

sint CDriverGL::getTotalVideoMemory() const
{
	H_AUTO_OGL(CDriverGL_getTotalVideoMemory);

#ifndef USE_OPENGLES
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

#if defined(NL_OS_WINDOWS)
	if (_Extensions.WGLAMDGPUAssociation)
	{
		GLuint uNoOfGPUs = nwglGetGPUIDsAMD(0, 0);
		GLuint *uGPUIDs = new GLuint[uNoOfGPUs];
		nwglGetGPUIDsAMD(uNoOfGPUs, uGPUIDs);

		GLuint memoryInMiB = 0;
		nwglGetGPUInfoAMD(uGPUIDs[0], WGL_GPU_RAM_AMD, GL_UNSIGNED_INT, sizeof(GLuint), &memoryInMiB);

		delete [] uGPUIDs;

		nlinfo("3D: WGL_GPU_RAM_AMD returned %d MiB", memoryInMiB);
		return memoryInMiB * 1024;
	}
#elif defined(NL_OS_MAC)
	GLint rendererID;

	// get current renderer ID
	CGLError error = CGLGetParameter([_ctx CGLContextObj], kCGLCPCurrentRendererID, &rendererID);

	if (error == kCGLNoError)
	{
		GLint nrend = 0;
		CGLRendererInfoObj rend;

		// get renderer info for all renderers
		error = CGLQueryRendererInfo(0xffffffff, &rend, &nrend);

		if (error == kCGLNoError)
		{
			for (GLint i = 0; i < nrend; ++i)
			{
				GLint thisRendererID;
				error = CGLDescribeRenderer(rend, i, kCGLRPRendererID, &thisRendererID);

				if (error == kCGLNoError)
				{
					// see if this is the one we want
					if (thisRendererID == rendererID)
					{
						GLint memoryInMiB = 0;
						CGLError error = CGLDescribeRenderer(rend, i, kCGLRPVideoMemoryMegabytes, &memoryInMiB);

						if (error == kCGLNoError)
						{
							// convert in KiB
							return memoryInMiB * 1024;
						}
						else
						{
							nlwarning("3D: Unable to get video memory (%s)", CGLErrorString(error));
						}
					}
				}
				else
				{
					nlwarning("3D: Unable to get renderer ID (%s)", CGLErrorString(error));
				}
			}
 
			CGLDestroyRendererInfo(rend);
		}
		else
		{
			nlwarning("3D: Unable to get renderers info (%s)", CGLErrorString(error));
		}
	}
	else
	{
		nlerror("3D: Unable to get current renderer ID (%s)", CGLErrorString(error));
	}
#else
	if (_Extensions.GLXMESAQueryRenderer)
	{
		uint32 memoryInMiB = 0;

		if (nglXQueryCurrentRendererIntegerMESA(GLX_RENDERER_VIDEO_MEMORY_MESA, &memoryInMiB))
		{
			nlinfo("3D: GLX_RENDERER_VIDEO_MEMORY_MESA returned %u MiB", memoryInMiB);
			return memoryInMiB * 1024;
		}
	}
#endif

#else
	// TODO: implement for OpenGL ES
#endif

	return -1;
}

bool CDriverGL::clipRect(NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL_clipRect)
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

void CDriverGL::getBufferPart (CBitmap &bitmap, NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL_getBufferPart )
	bitmap.reset();

	if(clipRect(rect))
	{
		bitmap.resize(rect.Width, rect.Height, CBitmap::RGBA);
		glReadPixels (rect.X, rect.Y, rect.Width, rect.Height, GL_RGBA, GL_UNSIGNED_BYTE, bitmap.getPixels ().getPtr());
	}
}

void CDriverGL::getZBufferPart (std::vector<float>  &zbuffer, NLMISC::CRect &rect)
{
	H_AUTO_OGL(CDriverGL_getZBufferPart )
	zbuffer.clear();

	if(clipRect(rect))
	{
		zbuffer.resize(rect.Width*rect.Height);

#ifdef USE_OPENGLES
		glReadPixels (rect.X, rect.Y, rect.Width, rect.Height, GL_DEPTH_COMPONENT16_OES, GL_FLOAT, &(zbuffer[0]));
#else
		glPixelTransferf(GL_DEPTH_SCALE, 1.0f);
		glPixelTransferf(GL_DEPTH_BIAS, 0.f);
		glReadPixels(rect.X, rect.Y, rect.Width, rect.Height, GL_DEPTH_COMPONENT , GL_FLOAT, &(zbuffer[0]));
#endif
	}
}

void CDriverGL::getZBuffer (std::vector<float>  &zbuffer)
{
	H_AUTO_OGL(CDriverGL_getZBuffer )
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

void CDriverGL::getBuffer (CBitmap &bitmap)
{
	H_AUTO_OGL(CDriverGL_getBuffer )
	CRect	rect(0,0);
	getWindowSize(rect.Width, rect.Height);
	getBufferPart(bitmap, rect);
	bitmap.flipV();
}

bool CDriverGL::fillBuffer (CBitmap &bitmap)
{
	H_AUTO_OGL(CDriverGL_fillBuffer )
	CRect	rect(0,0);
	getWindowSize(rect.Width, rect.Height);
	if( rect.Width!=bitmap.getWidth() || rect.Height!=bitmap.getHeight() || bitmap.getPixelFormat()!=CBitmap::RGBA )
		return false;

#ifdef USE_OPENGLES
	GLuint textureId;
	glGenTextures(1, &textureId);
	glBindTexture(GL_TEXTURE_2D, textureId);
	glPixelStorei(GL_UNPACK_ALIGNMENT,1);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rect.Width, rect.Height, 0, GL_RGBA, GL_UNSIGNED_BYTE, &(bitmap.getPixels()[0]));
//	glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_CROP_RECT_OES, smBackgroundCrop,0);
	nglDrawTexfOES(0.f, 0.f, 0.f, 1.f, 1.f);
#else
	glPixelStorei(GL_UNPACK_ALIGNMENT,1);
	glDrawPixels (rect.Width, rect.Height, GL_RGBA, GL_UNSIGNED_BYTE, &(bitmap.getPixels()[0]) );
#endif

	return true;
}

// ***************************************************************************
void CDriverGL::copyFrameBufferToTexture(ITexture *tex,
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
	H_AUTO_OGL(CDriverGL_copyFrameBufferToTexture)
	bool compressed = false;
	getGlTextureFormat(*tex, compressed);
	nlassert(!compressed);
	// first, mark the texture as valid, and make sure there is a corresponding texture in the device memory
	setupTexture(*tex);
	CTextureDrvInfosGL*	gltext = (CTextureDrvInfosGL*)(ITextureDrvInfos*)(tex->TextureDrvShare->DrvTexture);
	//if (_RenderTargetFBO)
	//	gltext->activeFrameBufferObject(NULL);
	_DriverGLStates.activeTextureARB(0);
	// setup texture mode, after activeTextureARB()
	CDriverGLStates::TTextureMode textureMode= CDriverGLStates::Texture2D;

#ifndef USE_OPENGLES
	if(gltext->TextureMode == GL_TEXTURE_RECTANGLE_NV)
		textureMode = CDriverGLStates::TextureRect;
#endif

	_DriverGLStates.setTextureMode(textureMode);
	if (tex->isTextureCube())
	{
		if(_Extensions.ARBTextureCubeMap)
		{
			glBindTexture(GL_TEXTURE_CUBE_MAP_ARB, gltext->ID);
			glCopyTexSubImage2D(NLCubeFaceToGLCubeFace[cubeFace], level, offsetx, offsety, x, y, width, height);
		}
	}
	else
	{
		glBindTexture(gltext->TextureMode, gltext->ID);
		glCopyTexSubImage2D(gltext->TextureMode, level, offsetx, offsety, x, y, width, height);
	}
	// disable texturing.
	_DriverGLStates.setTextureMode(CDriverGLStates::TextureDisabled);
	_CurrentTexture[0] = nullptr;
	_CurrentTextureInfoGL[0] = nullptr;
	//if (_RenderTargetFBO)
	//	gltext->activeFrameBufferObject(tex);
}

// ***************************************************************************
void CDriverGL::setPolygonMode (TPolygonMode mode)
{
	H_AUTO_OGL(CDriverGL_setPolygonMode )
	IDriver::setPolygonMode (mode);

#ifndef USE_OPENGLES
	// Set the polygon mode
	switch (_PolygonMode)
	{
	case Filled:
		glPolygonMode (GL_FRONT_AND_BACK, GL_FILL);
		break;
	case Line:
		glPolygonMode (GL_FRONT_AND_BACK, GL_LINE);
		break;
	case Point:
		glPolygonMode (GL_FRONT_AND_BACK, GL_POINT);
		break;
	}
#endif
}

// ***************************************************************************
bool CDriverGL::fogEnabled()
{
	H_AUTO_OGL(CDriverGL_fogEnabled)
	return _FogEnabled;
}

// ***************************************************************************
void CDriverGL::enableFog(bool enable)
{
	H_AUTO_OGL(CDriverGL_enableFog)
	_DriverGLStates.enableFog(enable);
	_FogEnabled= enable;
}

// ***************************************************************************
void CDriverGL::setupFog(float start, float end, CRGBA color)
{
	H_AUTO_OGL(CDriverGL_setupFog)
	GLenum glMode;
	switch (_FogMode)
	{
	case FogExp:  glMode = GL_EXP; break;
	case FogExp2: glMode = GL_EXP2; break;
	default:      glMode = GL_LINEAR; break;
	}
	glFogi(GL_FOG_MODE, glMode);
	glFogf(GL_FOG_DENSITY, _FogDensity);
	glFogf(GL_FOG_START, start);
	glFogf(GL_FOG_END, end);

	_CurrentFogColor[0]= color.R/255.0f;
	_CurrentFogColor[1]= color.G/255.0f;
	_CurrentFogColor[2]= color.B/255.0f;
	_CurrentFogColor[3]= color.A/255.0f;

	glFogfv(GL_FOG_COLOR, _CurrentFogColor);

#ifndef USE_OPENGLES
	/** Special : with vertex program, using the extension EXT_vertex_shader, fog is emulated using 1 more constant to scale result to [0, 1]
	  */
	if (_Extensions.EXTVertexShader && !_Extensions.NVVertexProgram && !_Extensions.ARBVertexProgram)
	{
		if (!_ATIFogRangeFixed)
		{
			// last constant is used to store fog information (fog must be rescaled to [0, 1], because of a driver bug)
			if (start != end)
			{
				float datas[] = { 1.f / (start - end), - end / (start - end), 0, 0 };
				nglSetInvariantEXT(_EVSConstantHandle + _EVSNumConstant, GL_FLOAT, datas);
			}
			else
			{
				float datas[] = { 0.f, 0, 0, 0 };
				nglSetInvariantEXT(_EVSConstantHandle + _EVSNumConstant, GL_FLOAT, datas);
			}
		}
	}
#endif

	_FogStart = start;
	_FogEnd = end;
}

// ***************************************************************************
float CDriverGL::getFogStart() const
{
	H_AUTO_OGL(CDriverGL_getFogStart)
	return _FogStart;
}

// ***************************************************************************
float CDriverGL::getFogEnd() const
{
	H_AUTO_OGL(CDriverGL_getFogEnd)
	return _FogEnd;
}

// ***************************************************************************
CRGBA CDriverGL::getFogColor() const
{
	H_AUTO_OGL(CDriverGL_getFogColor)
	CRGBA	ret;
	ret.R= (uint8)(_CurrentFogColor[0]*255);
	ret.G= (uint8)(_CurrentFogColor[1]*255);
	ret.B= (uint8)(_CurrentFogColor[2]*255);
	ret.A= (uint8)(_CurrentFogColor[3]*255);
	return ret;
}

// ***************************************************************************
void CDriverGL::setupFogMode(TFogMode mode, float density)
{
	H_AUTO_OGL(CDriverGL_setupFogMode)
	_FogMode = mode;
	_FogDensity = density;
	// Re-apply fog settings with the new mode
	GLenum glMode;
	switch (_FogMode)
	{
	case FogExp:  glMode = GL_EXP; break;
	case FogExp2: glMode = GL_EXP2; break;
	default:      glMode = GL_LINEAR; break;
	}
	glFogi(GL_FOG_MODE, glMode);
	glFogf(GL_FOG_DENSITY, _FogDensity);
}

// ***************************************************************************
IDriver::TFogMode CDriverGL::getFogMode() const
{
	return _FogMode;
}

// ***************************************************************************
float CDriverGL::getFogDensity() const
{
	return _FogDensity;
}


// ***************************************************************************
void			CDriverGL::profileRenderedPrimitives(CPrimitiveProfile &pIn, CPrimitiveProfile &pOut)
{
	H_AUTO_OGL(CDriverGL_profileRenderedPrimitives)
	pIn= _PrimitiveProfileIn;
	pOut= _PrimitiveProfileOut;
}


// ***************************************************************************
uint32			CDriverGL::profileAllocatedTextureMemory()
{
	H_AUTO_OGL(CDriverGL_profileAllocatedTextureMemory)
	return _AllocatedTextureMemory;
}


// ***************************************************************************
uint32			CDriverGL::profileSetupedMaterials() const
{
	H_AUTO_OGL(CDriverGL_profileSetupedMaterials)
	return _NbSetupMaterialCall;
}


// ***************************************************************************
uint32			CDriverGL::profileSetupedModelMatrix() const
{
	H_AUTO_OGL(CDriverGL_profileSetupedModelMatrix)

	return _NbSetupModelMatrixCall;
}


// ***************************************************************************
void			CDriverGL::enableUsedTextureMemorySum (bool enable)
{
	H_AUTO_OGL(CDriverGL_enableUsedTextureMemorySum )

	if (enable)
	{
		nlinfo ("3D: PERFORMANCE INFO: enableUsedTextureMemorySum has been set to true in CDriverGL");
		_TextureUsed.reserve(512);
	}
	_SumTextureMemoryUsed=enable;
}


// ***************************************************************************
uint32			CDriverGL::getUsedTextureMemory() const
{
	H_AUTO_OGL(CDriverGL_getUsedTextureMemory)

	// Sum memory used
	uint32 memory=0;

	// For each texture used
	std::vector<CTextureDrvInfosGL *>::const_iterator ite = _TextureUsed.begin();
	while (ite!=_TextureUsed.end())
	{
		// Get the gl texture
		CTextureDrvInfosGL*	gltext;
		gltext= (*ite);

		// Sum the memory used by this texture
		if (gltext)
			memory+=gltext->TextureMemory;

		// Next texture
		ite++;
	}

	// Return the count
	return memory;
}


// ***************************************************************************
bool CDriverGL::supportTextureShaders() const
{
	H_AUTO_OGL(CDriverGL_supportTextureShaders)

	// fully supported by NV_TEXTURE_SHADER
	return _Extensions.NVTextureShader;
}

// ***************************************************************************
uint32 CDriverGL::setDiagnostics(uint32 options)
{
	const uint32 supported = DiagnosticRefuseVertexPrograms;
	m_Diagnostics = options & supported;
	return supported;
}

// --------------------------------------------------
bool CDriverGL::supportWaterShader() const
{
	H_AUTO_OGL(CDriverGL_supportWaterShader);

	if(_Extensions.ARBFragmentProgram && ARBWaterShader[0] != 0) return true;

	if (!_Extensions.EXTVertexShader && !_Extensions.NVVertexProgram && !_Extensions.ARBVertexProgram) return false; // should support vertex programs
	if (!_Extensions.NVTextureShader && !_Extensions.ATIFragmentShader && !_Extensions.ARBFragmentProgram) return false;
	return true;
}

// ***************************************************************************
bool CDriverGL::supportTextureAddrMode(CMaterial::TTexAddressingMode /* mode */) const
{
	H_AUTO_OGL(CDriverGL_supportTextureAddrMode)

	if (_Extensions.NVTextureShader)
	{
		// all the given addessing mode are supported with this extension
		return true;
	}
	else
	{
		return false;
	}
}

// ***************************************************************************
void CDriverGL::setMatrix2DForTextureOffsetAddrMode(const uint stage, const float mat[4])
{
	H_AUTO_OGL(CDriverGL_setMatrix2DForTextureOffsetAddrMode)

	if (!supportTextureShaders()) return;
	//nlassert(supportTextureShaders());
	nlassert(stage < inlGetNumTextStages() );
	_DriverGLStates.activeTextureARB(stage);

#ifndef USE_OPENGLES
	glTexEnvfv(GL_TEXTURE_SHADER_NV, GL_OFFSET_TEXTURE_MATRIX_NV, mat);
#endif
}


// ***************************************************************************
void CDriverGL::enableNVTextureShader(bool enabled)
{
	H_AUTO_OGL(CDriverGL_enableNVTextureShader)

	if (enabled != _NVTextureShaderEnabled)
	{
#ifndef USE_OPENGLES
		if (enabled)
		{
			glEnable(GL_TEXTURE_SHADER_NV);
		}
		else
		{
			glDisable(GL_TEXTURE_SHADER_NV);
		}
#endif
		_NVTextureShaderEnabled = enabled;
	}
}

// ***************************************************************************
void CDriverGL::checkForPerPixelLightingSupport()
{
	H_AUTO_OGL(CDriverGL_checkForPerPixelLightingSupport)

	// we need at least 3 texture stages and cube map support + EnvCombine4 or 3 support
	// TODO : support for EnvCombine3
	// TODO : support for less than 3 stages

	_SupportPerPixelShaderNoSpec = (_Extensions.NVTextureEnvCombine4 || _Extensions.ATITextureEnvCombine3)
								   && _Extensions.ARBTextureCubeMap
								   && _Extensions.NbTextureStages >= 3
								   && (_Extensions.NVVertexProgram || _Extensions.ARBVertexProgram || _Extensions.EXTVertexShader);

	_SupportPerPixelShader = (_Extensions.NVTextureEnvCombine4 || _Extensions.ATITextureEnvCombine3)
							 && _Extensions.ARBTextureCubeMap
							 && _Extensions.NbTextureStages >= 2
							 && (_Extensions.NVVertexProgram || _Extensions.ARBVertexProgram || _Extensions.EXTVertexShader);
}

// ***************************************************************************
bool CDriverGL::supportPerPixelLighting(bool specular) const
{
	H_AUTO_OGL(CDriverGL_supportPerPixelLighting)

	return specular ? _SupportPerPixelShader : _SupportPerPixelShaderNoSpec;
}

// ***************************************************************************
void CDriverGL::setPerPixelLightingLight(CRGBA diffuse, CRGBA specular, float shininess)
{
	H_AUTO_OGL(CDriverGL_setPerPixelLightingLight)

	_PPLExponent = shininess;
	_PPLightDiffuseColor = diffuse;
	_PPLightSpecularColor = specular;
}

// ***************************************************************************
bool CDriverGL::supportBlendConstantColor() const
{
	H_AUTO_OGL(CDriverGL_supportBlendConstantColor)
	return _Extensions.EXTBlendColor;
}

// ***************************************************************************
void CDriverGL::setBlendConstantColor(NLMISC::CRGBA col)
{
	H_AUTO_OGL(CDriverGL_setBlendConstantColor)

	// bkup
	_CurrentBlendConstantColor= col;

	// update GL
	if(!_Extensions.EXTBlendColor)
		return;

#ifndef USE_OPENGLES
	static const	float	OO255= 1.0f/255;
	nglBlendColorEXT(col.R*OO255, col.G*OO255, col.B*OO255, col.A*OO255);
#endif
}

// ***************************************************************************
NLMISC::CRGBA CDriverGL::getBlendConstantColor() const
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

	return	_CurrentBlendConstantColor;
}

// ***************************************************************************
uint			CDriverGL::getNbTextureStages() const
{
	H_AUTO_OGL(CDriverGL_getNbTextureStages)
	return inlGetNumTextStages();
}

// ***************************************************************************
void CDriverGL::refreshProjMatrixFromGL()
{
	H_AUTO_OGL(CDriverGL_refreshProjMatrixFromGL)

	if (!_ProjMatDirty) return;
	float mat[16];
	glGetFloatv(GL_PROJECTION_MATRIX, mat);
	_GLProjMat.set(mat);
	_ProjMatDirty = false;
}

// ***************************************************************************
bool CDriverGL::supportEMBM() const
{
	H_AUTO_OGL(CDriverGL_supportEMBM);

	// For now, supported via ATI extension
	return _Extensions.ATIEnvMapBumpMap;
}

// ***************************************************************************
bool CDriverGL::isEMBMSupportedAtStage(uint stage) const
{
	H_AUTO_OGL(CDriverGL_isEMBMSupportedAtStage)

	nlassert(supportEMBM());
	nlassert(stage < IDRV_MAT_MAXTEXTURES);
	return _StageSupportEMBM[stage];
}

// ***************************************************************************
void CDriverGL::setEMBMMatrix(const uint stage,const float mat[4])
{
	H_AUTO_OGL(CDriverGL_setEMBMMatrix)

#ifndef USE_OPENGLES
	nlassert(supportEMBM());
	nlassert(stage < IDRV_MAT_MAXTEXTURES);
	//
	if (_Extensions.ATIEnvMapBumpMap)
	{
		_DriverGLStates.activeTextureARB(stage);
		nglTexBumpParameterfvATI(GL_BUMP_ROT_MATRIX_ATI, const_cast<float *>(mat));
	}
#endif
}

// ***************************************************************************
void CDriverGL::initEMBM()
{
	H_AUTO_OGL(CDriverGL_initEMBM);

#ifndef USE_OPENGLES
	if (supportEMBM())
	{
		std::fill(_StageSupportEMBM, _StageSupportEMBM + IDRV_MAT_MAXTEXTURES, false);
		if (_Extensions.ATIEnvMapBumpMap)
		{
			// Test which stage support EMBM
			GLint numEMBMUnits;

			nglGetTexBumpParameterivATI(GL_BUMP_NUM_TEX_UNITS_ATI, &numEMBMUnits);

			std::vector<GLint> EMBMUnits(numEMBMUnits);

			// get array of units that supports EMBM
			nglGetTexBumpParameterivATI(GL_BUMP_TEX_UNITS_ATI, &EMBMUnits[0]);

			numEMBMUnits = std::min(numEMBMUnits, (GLint) _Extensions.NbTextureStages);

			EMBMUnits.resize(numEMBMUnits);

			uint k;
			for(k = 0; k < EMBMUnits.size(); ++k)
			{
				uint stage = EMBMUnits[k] - GL_TEXTURE0_ARB;
				if (stage < (IDRV_MAT_MAXTEXTURES - 1))
				{
					_StageSupportEMBM[stage] = true;
				}
			}
			// setup each stage to apply the bump map to the next stage (or previous if there's an unit at the last stage)
			for(k = 0; k < (uint) _Extensions.NbTextureStages; ++k)
			{
				if (_StageSupportEMBM[k])
				{
					// setup each stage so that it apply EMBM on the next stage
					_DriverGLStates.activeTextureARB(k);
					glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE_EXT);
					if (k != (uint) (_Extensions.NbTextureStages - 1))
					{
						glTexEnvi(GL_TEXTURE_ENV, GL_BUMP_TARGET_ATI, GL_TEXTURE0_ARB + k + 1);
					}
					else
					{
						glTexEnvi(GL_TEXTURE_ENV, GL_BUMP_TARGET_ATI, GL_TEXTURE0_ARB);
					}
				}
			}
			_DriverGLStates.activeTextureARB(0);
		}
	}
#endif
}

// ***************************************************************************
// Water fragment programs compiled from shaders/water_fp.cg
// Post-processing applied to cgc output:
//   1. Replace "program.local" with "program.env" (driver uses nglProgramEnvParameter4fARB)
//   2. For fog variants: replace fogColor uniform (c[3]) with "state.fog.color"
//   3. Change ARB_precision_hint_fastest to ARB_precision_hint_nicest

// No diffuse, no fog (7 instructions, 1 R-reg)
static const char *WaterCodeNoDiffuseForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[2] = { program.env[0..1] };\n"
"TEMP R0;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX result.color, R0, texture[2], 2D;\n"
"END\n";

// No diffuse, with fog (10 instructions, 2 R-regs)
static const char *WaterCodeNoDiffuseWithFogForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[3] = { program.env[0..2] };\n"
"PARAM fogColor = state.fog.color;\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0, R0, texture[2], 2D;\n"
"ADD R0, R0, -fogColor;\n"
"MAD_SAT R1.x, fragment.fogcoord, c[2], c[2].y;\n"
"MAD result.color, R1.x, R0, fogColor;\n"
"END\n";

// With diffuse, no fog (9 instructions, 2 R-regs)
static const char *WaterCodeForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[2] = { program.env[0..1] };\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R1, fragment.texcoord[3], texture[3], 2D;\n"
"TEX R0, R0, texture[2], 2D;\n"
"MUL result.color, R0, R1;\n"
"END\n";

// Calculated reflectivity variants: texture 2 is a reflection (realtime
// planar RT or artist envmap, alpha channel ignored); the
// blend alpha is the per-vertex reflectivity base (fragment.texcoord[2].z,
// the shape's stylized fresnel) boosted by the square of the reflection's
// gamma-space luma (see CWaterVertexWriter).

// Calculated reflectivity, no diffuse, no fog
static const char *WaterCodeCalcNoDiffuseForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[3] = { program.env[0..1], { 0.2126, 0.7152, 0.0722, 1 } };\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0.xyz, R0, texture[2], 2D;\n"
"ADD R1.x, -fragment.texcoord[2].z, c[2].w;\n"
"DP3 R0.w, R0, c[2];\n"
"MUL R0.w, R0, R0;\n"
"MAD R0.w, R0, R1.x, fragment.texcoord[2].z;\n"
"MOV result.color, R0;\n"
"END\n";

// Calculated reflectivity, no diffuse, with fog
static const char *WaterCodeCalcNoDiffuseWithFogForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[5] = { program.env[0..2], state.fog.color, { 0.2126, 0.7152, 0.0722, 1 } };\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0.xyz, R0, texture[2], 2D;\n"
"ADD R1.x, -fragment.texcoord[2].z, c[4].w;\n"
"DP3 R0.w, R0, c[4];\n"
"MUL R0.w, R0, R0;\n"
"MAD R0.w, R0, R1.x, fragment.texcoord[2].z;\n"
"ADD R0, R0, -c[3];\n"
"MAD_SAT R1.x, fragment.fogcoord, c[2], c[2].y;\n"
"MAD result.color, R1.x, R0, c[3];\n"
"END\n";

// Calculated reflectivity, with diffuse, no fog
static const char *WaterCodeCalcForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[3] = { program.env[0..1], { 0.2126, 0.7152, 0.0722, 1 } };\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEMP R2;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0.xyz, R0, texture[2], 2D;\n"
"TEX R1, fragment.texcoord[3], texture[3], 2D;\n"
"ADD R2.x, -fragment.texcoord[2].z, c[2].w;\n"
"DP3 R0.w, R0, c[2];\n"
"MUL R0.w, R0, R0;\n"
"MAD R0.w, R0, R2.x, fragment.texcoord[2].z;\n"
"MUL result.color, R0, R1;\n"
"END\n";

// Calculated reflectivity, with diffuse, with fog
static const char *WaterCodeCalcWithFogForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[5] = { program.env[0..2], state.fog.color, { 0.2126, 0.7152, 0.0722, 1 } };\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEMP R2;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0.xyz, R0, texture[2], 2D;\n"
"DP3 R0.w, R0, c[4];\n"
"MUL R0.w, R0, R0;\n"
"ADD R2.x, -fragment.texcoord[2].z, c[4].w;\n"
"TEX R1, fragment.texcoord[3], texture[3], 2D;\n"
"MAD R0.w, R0, R2.x, fragment.texcoord[2].z;\n"
"MAD R1, R0, R1, -c[3];\n"
"MAD_SAT R0.x, fragment.fogcoord, c[2], c[2].y;\n"
"MAD result.color, R0.x, R1, c[3];\n"
"END\n";

// With diffuse, with fog (11 instructions, 2 R-regs)
static const char *WaterCodeWithFogForARBFragmentProgram =
"!!ARBfp1.0\n"
"OPTION ARB_precision_hint_nicest;\n"
"PARAM c[3] = { program.env[0..2] };\n"
"PARAM fogColor = state.fog.color;\n"
"TEMP R0;\n"
"TEMP R1;\n"
"TEX R0.xy, fragment.texcoord[0], texture[0], 2D;\n"
"MAD R0.xy, R0, c[0].x, c[0].y;\n"
"ADD R0.xy, R0, fragment.texcoord[1];\n"
"TEX R0.xy, R0, texture[1], 2D;\n"
"MAD R0.xy, R0, c[1].x, c[1].y;\n"
"ADD R0.xy, R0, fragment.texcoord[2];\n"
"TEX R0, R0, texture[2], 2D;\n"
"TEX R1, fragment.texcoord[3], texture[3], 2D;\n"
"MAD R1, R0, R1, -fogColor;\n"
"MAD_SAT R0.x, fragment.fogcoord, c[2], c[2].y;\n"
"MAD result.color, R0.x, R1, fogColor;\n"
"END\n";

// ***************************************************************************
/** Load a ARB_fragment_program_code, and ensure it is loaded natively
  */
uint loadARBFragmentProgramStringNative(const char *prog, bool forceNativePrograms)
{
	H_AUTO_OGL(loadARBFragmentProgramStringNative);
	if (!prog)
	{
		nlwarning("The param 'prog' is null, cannot load");
		return 0;
	}

#ifndef USE_OPENGLES
	GLuint progID;
	nglGenProgramsARB(1, &progID);
	if (!progID)
	{
		nlwarning("glGenProgramsARB returns a progID NULL");
		return 0;
	}
	nglBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, progID);
	GLint errorPos, isNative;
	nglProgramStringARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_FORMAT_ASCII_ARB, (GLsizei)strlen(prog), prog);
	nglBindProgramARB(GL_FRAGMENT_PROGRAM_ARB, 0);
	glGetIntegerv(GL_PROGRAM_ERROR_POSITION_ARB, &errorPos);
	nglGetProgramivARB(GL_FRAGMENT_PROGRAM_ARB, GL_PROGRAM_UNDER_NATIVE_LIMITS_ARB, &isNative);
	if (errorPos == -1)
	{
		if (!isNative && forceNativePrograms)
		{
			nlwarning("Fragment program isn't supported natively; purging program");
			nglDeleteProgramsARB(1, &progID);
			return 0;
		}
		return progID;
	}
	else
	{
		nlwarning("init fragment program failed: errorPos: %d isNative: %d: %s", errorPos, isNative, (const char*)glGetString(GL_PROGRAM_ERROR_STRING_ARB));
	}
#endif

	return 0;
}

// ***************************************************************************
/** R200 Fragment Shader :
  * Send fragment shader to fetch a perturbed envmap from the addition of 2 bumpmap
  * The result is in R2 after the 2nd pass
  */
static void fetchPerturbedEnvMapR200()
{
	H_AUTO_OGL(CDriverGL_fetchPerturbedEnvMapR200);

#ifndef USE_OPENGLES
	////////////
	// PASS 1 //
	////////////
	nglSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI); // sample bump map 0
	nglSampleMapATI(GL_REG_1_ATI, GL_TEXTURE1_ARB, GL_SWIZZLE_STR_ATI); // sample bump map 1
	nglPassTexCoordATI(GL_REG_2_ATI, GL_TEXTURE2_ARB, GL_SWIZZLE_STR_ATI);	// get texcoord for envmap

	nglColorFragmentOp3ATI(GL_MAD_ATI, GL_REG_2_ATI, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_BIAS_BIT_ATI|GL_2X_BIT_ATI, GL_CON_0_ATI, GL_NONE, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE); // scale bumpmap 1 & add envmap coords
	nglColorFragmentOp3ATI(GL_MAD_ATI, GL_REG_2_ATI, GL_NONE, GL_NONE, GL_REG_1_ATI, GL_NONE, GL_BIAS_BIT_ATI|GL_2X_BIT_ATI, GL_CON_1_ATI, GL_NONE, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE); // scale bumpmap 2 & add to bump map 1

	////////////
	// PASS 2 //
	////////////
	nglSampleMapATI(GL_REG_2_ATI, GL_REG_2_ATI, GL_SWIZZLE_STR_ATI); // fetch envmap at perturbed texcoords
#endif
}

// ***************************************************************************
void CDriverGL::initFragmentShaders()
{
	H_AUTO_OGL(CDriverGL_initFragmentShaders);

#ifndef USE_OPENGLES
	///////////////////
	// WATER SHADERS //
	///////////////////

	// the ARB_fragment_program is prioritary over other extensions when present
	if (_Extensions.ARBFragmentProgram)
	{
		ARBWaterShader[0] = loadARBFragmentProgramStringNative(WaterCodeNoDiffuseForARBFragmentProgram, _ForceNativeFragmentPrograms);
		ARBWaterShader[1] = loadARBFragmentProgramStringNative(WaterCodeNoDiffuseWithFogForARBFragmentProgram, _ForceNativeFragmentPrograms);
		ARBWaterShader[2] = loadARBFragmentProgramStringNative(WaterCodeForARBFragmentProgram, _ForceNativeFragmentPrograms);
		ARBWaterShader[3] = loadARBFragmentProgramStringNative(WaterCodeWithFogForARBFragmentProgram, _ForceNativeFragmentPrograms);
		bool ok = true;
		for(uint k = 0; k < 4; ++k)
		{
			if (!ARBWaterShader[k])
			{
				ok = false;
				deleteARBFragmentPrograms();
				nlwarning("WATER: fragment %d is not loaded, not using ARB_fragment_program at all", k);
				break;
			}
		}
		if (ok)
		{
			// Calculated reflectivity variants (optional: such draws fall
			// back to the flat reflection alpha if unavailable)
			ARBWaterShader[4] = loadARBFragmentProgramStringNative(WaterCodeCalcNoDiffuseForARBFragmentProgram, _ForceNativeFragmentPrograms);
			ARBWaterShader[5] = loadARBFragmentProgramStringNative(WaterCodeCalcNoDiffuseWithFogForARBFragmentProgram, _ForceNativeFragmentPrograms);
			ARBWaterShader[6] = loadARBFragmentProgramStringNative(WaterCodeCalcForARBFragmentProgram, _ForceNativeFragmentPrograms);
			ARBWaterShader[7] = loadARBFragmentProgramStringNative(WaterCodeCalcWithFogForARBFragmentProgram, _ForceNativeFragmentPrograms);
			for (uint k = 4; k < 8; ++k)
			{
				if (!ARBWaterShader[k])
				{
					recordDecision("water_reflectivity", "Reflectivity of the water", "the same everywhere",
					    NLMISC::toString("the fragment program %u that calculates it is not loaded", k), true);
					for (uint l = 4; l < 8; ++l)
					{
						if (ARBWaterShader[l])
						{
							GLuint progId = ARBWaterShader[l];
							nglDeleteProgramsARB(1, &progId);
							ARBWaterShader[l] = 0;
						}
					}
					break;
				}
			}
			return;
		}
	}

	if (_Extensions.ATIFragmentShader)
	{
		///////////
		// WATER //
		///////////
		ATIWaterShaderHandleNoDiffuseMap = nglGenFragmentShadersATI(1);

		ATIWaterShaderHandle = nglGenFragmentShadersATI(1);

		if (!ATIWaterShaderHandle || !ATIWaterShaderHandleNoDiffuseMap)
		{
			ATIWaterShaderHandleNoDiffuseMap = ATIWaterShaderHandle = 0;
			nlwarning("Couldn't generate water shader using ATI_fragment_shader !");
		}
		else
		{
			glGetError();
			// Water shader for R200 : we just add the 2 bump map contributions (du, dv). We then use this contribution to perturbate the envmap
			nglBindFragmentShaderATI(ATIWaterShaderHandleNoDiffuseMap);
			nglBeginFragmentShaderATI();
			//
			fetchPerturbedEnvMapR200();
			nglColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE);
			nglAlphaFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE);
			//
			nglEndFragmentShaderATI();
			GLenum error = glGetError();
			nlassert(error == GL_NONE);

			// The same but with a diffuse map added
			nglBindFragmentShaderATI(ATIWaterShaderHandle);
			nglBeginFragmentShaderATI();
			//
			fetchPerturbedEnvMapR200();

			nglSampleMapATI(GL_REG_3_ATI, GL_TEXTURE3_ARB, GL_SWIZZLE_STR_ATI); // fetch envmap at perturbed texcoords
			nglColorFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_3_ATI, GL_NONE, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE); // scale bumpmap 1 & add envmap coords
			nglAlphaFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_REG_3_ATI, GL_NONE, GL_NONE, GL_REG_2_ATI, GL_NONE, GL_NONE);

			nglEndFragmentShaderATI();
			error = glGetError();
			nlassert(error == GL_NONE);
			nglBindFragmentShaderATI(0);
		}

		////////////
		// CLOUDS //
		////////////
		ATICloudShaderHandle = nglGenFragmentShadersATI(1);

		if (!ATICloudShaderHandle)
		{
			nlwarning("Couldn't generate cloud shader using ATI_fragment_shader !");
		}
		else
		{
			glGetError();
			nglBindFragmentShaderATI(ATICloudShaderHandle);
			nglBeginFragmentShaderATI();
			//
			nglSampleMapATI(GL_REG_0_ATI, GL_TEXTURE0_ARB, GL_SWIZZLE_STR_ATI); // sample texture 0
			nglSampleMapATI(GL_REG_1_ATI, GL_TEXTURE1_ARB, GL_SWIZZLE_STR_ATI); // sample texture 1
			// lerp between tex 0 & tex 1 using diffuse alpha
			nglAlphaFragmentOp3ATI(GL_LERP_ATI, GL_REG_0_ATI, GL_NONE, GL_PRIMARY_COLOR_ARB, GL_NONE, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_REG_1_ATI, GL_NONE, GL_NONE);
			//nglAlphaFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE);
			// output 0 as RGB
			//nglColorFragmentOp1ATI(GL_MOV_ATI, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_ZERO, GL_NONE, GL_NONE);
			// output alpha multiplied by constant 0
			nglAlphaFragmentOp2ATI(GL_MUL_ATI, GL_REG_0_ATI, GL_NONE, GL_REG_0_ATI, GL_NONE, GL_NONE, GL_CON_0_ATI, GL_NONE, GL_NONE);
			nglEndFragmentShaderATI();
			GLenum error = glGetError();
			nlassert(error == GL_NONE);
			nglBindFragmentShaderATI(0);
		}
	}

	// if none of the previous programs worked, fallback on NV_texture_shader, or (todo) simpler shader
#endif
}

// ***************************************************************************
void CDriverGL::deleteARBFragmentPrograms()
{
	H_AUTO_OGL(CDriverGL_deleteARBFragmentPrograms);

#ifndef USE_OPENGLES
	for(uint k = 0; k < 8; ++k)
	{
		if (ARBWaterShader[k])
		{
			GLuint progId = (GLuint) ARBWaterShader[k];
			nglDeleteProgramsARB(1, &progId);
			ARBWaterShader[k] = 0;
		}
	}
#endif
}

// ***************************************************************************
void CDriverGL::deleteFragmentShaders()
{
	H_AUTO_OGL(CDriverGL_deleteFragmentShaders)

#ifndef USE_OPENGLES
	deleteARBFragmentPrograms();

	if (ATIWaterShaderHandleNoDiffuseMap)
	{
		nglDeleteFragmentShaderATI((GLuint) ATIWaterShaderHandleNoDiffuseMap);
		ATIWaterShaderHandleNoDiffuseMap = 0;
	}
	if (ATIWaterShaderHandle)
	{
		nglDeleteFragmentShaderATI((GLuint) ATIWaterShaderHandle);
		ATIWaterShaderHandle = 0;
	}
	if (ATICloudShaderHandle)
	{
		nglDeleteFragmentShaderATI((GLuint) ATICloudShaderHandle);
		ATICloudShaderHandle = 0;
	}
#endif
}

// ***************************************************************************
void CDriverGL::finish()
{
	H_AUTO_OGL(CDriverGL_finish)
	glFinish();
}

// ***************************************************************************
void CDriverGL::flush()
{
	H_AUTO_OGL(CDriverGL_flush)
	glFlush();
}

// ***************************************************************************
void	CDriverGL::setSwapVBLInterval(uint interval)
{
	H_AUTO_OGL(CDriverGL_setSwapVBLInterval);

	if (!_Initialized)
	{
		nlwarning("OpenGL driver not initialized when calling setSwapVBLInterval");
		return;
	}

	bool res = true;

	// don't try to change VBL if interval didn't change
	if (_Interval == interval) return;

#ifdef USE_OPENGLES
	res = eglSwapInterval(_EglDisplay, interval) == EGL_TRUE;
#elif defined(NL_OS_WINDOWS)
	if(_Extensions.WGLEXTSwapControl)
	{
		res = nwglSwapIntervalEXT(interval) == TRUE;
	}
#elif defined(NL_OS_MAC)
	[_ctx setValues:(GLint*)&interval forParameter:NSOpenGLCPSwapInterval];
#elif defined(NL_OS_UNIX)
	if (_win && _Extensions.GLXEXTSwapControl)
	{
		nglXSwapIntervalEXT(_dpy, _win, interval);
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
uint	CDriverGL::getSwapVBLInterval()
{
	H_AUTO_OGL(CDriverGL_getSwapVBLInterval)

#ifdef USE_OPENGLES
#elif defined(NL_OS_WINDOWS)
	if(_Extensions.WGLEXTSwapControl)
	{
		return nwglGetSwapIntervalEXT();
	}
#elif defined(NL_OS_MAC)
#elif defined(NL_OS_UNIX)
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
void	CDriverGL::enablePolygonSmoothing(bool smooth)
{
	H_AUTO_OGL(CDriverGL_enablePolygonSmoothing);

	if (_PolygonSmooth == smooth) return;

#ifndef USE_OPENGLES
	if(smooth)
		glEnable(GL_POLYGON_SMOOTH);
	else
		glDisable(GL_POLYGON_SMOOTH);
#endif

	_PolygonSmooth= smooth;
}

// ***************************************************************************
bool	CDriverGL::isPolygonSmoothingEnabled() const
{
	H_AUTO_OGL(CDriverGL_isPolygonSmoothingEnabled)

	return _PolygonSmooth;
}

// ***************************************************************************
void	CDriverGL::startProfileVBHardLock()
{
	if(_VBHardProfiling)
		return;

	// start
	_VBHardProfiles.clear();
	_VBHardProfiles.reserve(50);
	_VBHardProfiling= true;
	_CurVBHardLockCount= 0;
	_NumVBHardProfileFrame= 0;
}

// ***************************************************************************
void	CDriverGL::endProfileVBHardLock(vector<std::string> &result)
{
	if(!_VBHardProfiling)
		return;

	// Fill infos.
	result.clear();
	result.resize(_VBHardProfiles.size() + 1);
	float	total= 0;
	for(uint i=0;i<_VBHardProfiles.size();i++)
	{
		const	uint tmpSize= 256;
		char	tmp[tmpSize];
		CVBHardProfile	&vbProf= _VBHardProfiles[i];
		const char	*vbName;
		if(vbProf.VBHard && !vbProf.VBHard->getName().empty())
		{
			vbName= vbProf.VBHard->getName().c_str();
		}
		else
		{
			vbName= "????";
		}
		// Display in ms.
		float	timeLock= (float)CTime::ticksToSecond(vbProf.AccumTime)*1000 / max(_NumVBHardProfileFrame,1U);
		smprintf(tmp, tmpSize, "%16s%c: %2.3f ms", vbName, vbProf.Change?'*':' ', timeLock );
		total+= timeLock;

		result[i]= tmp;
	}
	result[_VBHardProfiles.size()]= toString("Total: %2.3f", total);

	// clear.
	_VBHardProfiling= false;
	contReset(_VBHardProfiles);
}

// ***************************************************************************
void	CDriverGL::appendVBHardLockProfile(NLMISC::TTicks time, CVertexBuffer *vb)
{
	// must allocate a new place?
	if(_CurVBHardLockCount>=_VBHardProfiles.size())
	{
		_VBHardProfiles.resize(_VBHardProfiles.size()+1);
		// set the original VBHard
		_VBHardProfiles[_CurVBHardLockCount].VBHard= vb;
	}

	// Accumulate.
	_VBHardProfiles[_CurVBHardLockCount].AccumTime+= time;
	// if change of VBHard for this chrono place
	if(_VBHardProfiles[_CurVBHardLockCount].VBHard != vb)
	{
		// flag, and set new
		_VBHardProfiles[_CurVBHardLockCount].VBHard= vb;
		_VBHardProfiles[_CurVBHardLockCount].Change= true;
	}

	// next!
	_CurVBHardLockCount++;
}

// ***************************************************************************
void CDriverGL::startProfileIBLock()
{
	// not implemented
}

// ***************************************************************************
void CDriverGL::endProfileIBLock(std::vector<std::string> &/* result */)
{
	// not implemented
}

// ***************************************************************************
void CDriverGL::profileIBAllocation(std::vector<std::string> &/* result */)
{
	// not implemented
}

// ***************************************************************************
void	CDriverGL::profileVBHardAllocation(std::vector<std::string> &result)
{
	result.clear();
	result.reserve(1000);
	result.push_back(toString("Memory Allocated: %4d Ko in AGP / %4d Ko in VRAM",
		getAvailableVertexAGPMemory()/1000, getAvailableVertexVRAMMemory()/1000 ));
	result.push_back(toString("Num VBHard: %d", _VertexBufferHardSet.Set.size()));

	uint	totalMemUsed= 0;
	set<IVertexBufferHardGL*>::iterator	it;
	for(it= _VertexBufferHardSet.Set.begin(); it!=_VertexBufferHardSet.Set.end(); it++)
	{
		IVertexBufferHardGL	*vbHard= *it;
		if(vbHard)
		{
			uint	vSize= vbHard->VB->getVertexSize();
			uint	numVerts= vbHard->VB->getNumVertices();
			totalMemUsed+= vSize*numVerts;
		}
	}
	result.push_back(toString("Mem Used: %4d Ko", totalMemUsed/1000) );

	for(it= _VertexBufferHardSet.Set.begin(); it!=_VertexBufferHardSet.Set.end(); it++)
	{
		IVertexBufferHardGL	*vbHard= *it;
		if(vbHard)
		{
			uint	vSize= vbHard->VB->getVertexSize();
			uint	numVerts= vbHard->VB->getNumVertices();
			result.push_back(toString("  %16s: %4d ko (format: %d / numVerts: %d)",
				vbHard->VB->getName().c_str(), vSize*numVerts/1000, vSize, numVerts ));
		}
	}
}

// ***************************************************************************
bool CDriverGL::supportCloudRenderSinglePass() const
{
	H_AUTO_OGL(CDriverGL_supportCloudRenderSinglePass)

	 //return _Extensions.NVTextureEnvCombine4 || (_Extensions.ATIXTextureEnvRoute && _Extensions.EXTTextureEnvCombine);
	// there are slowdown for now with ati fragment shader... don't know why
	return _Extensions.NVTextureEnvCombine4 || _Extensions.ATIFragmentShader;
}

// ***************************************************************************
void CDriverGL::retrieveATIDriverVersion()
{
	H_AUTO_OGL(CDriverGL_retrieveATIDriverVersion)
	_ATIDriverVersion = 0;
	// we may need this driver version to fix flaws of previous ati drivers version (fog issue with V.P)
#ifdef NL_OS_WINDOWS
	// get from the registry
	HKEY parentKey;
	// open key about current video card
	LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Class\\{4D36E968-E325-11CE-BFC1-08002BE10318}", 0, KEY_READ, &parentKey);
	if (result == ERROR_SUCCESS)
	{
		// find last config
		DWORD keyIndex = 0;
		uint latestConfigVersion = 0;
		char subKeyName[256];
		char latestSubKeyName[256] = "";
		DWORD nameBufferSize = sizeof(subKeyName) / sizeof(subKeyName[0]);
		FILETIME lastWriteTime;
		bool configFound = false;
		for(;;)
		{
			nameBufferSize = sizeof(subKeyName) / sizeof(subKeyName[0]);
			result = RegEnumKeyExA(parentKey, keyIndex, subKeyName, &nameBufferSize, NULL, NULL, NULL, &lastWriteTime);
			if (result == ERROR_NO_MORE_ITEMS) break;
			if (result == ERROR_SUCCESS)
			{
				// see if the name is numerical.
				bool isNumerical = true;
				for(uint k = 0; k < nameBufferSize; ++k)
				{
					if (!isdigit(subKeyName[k]))
					{
						isNumerical = false;
						break;
					}
				}
				if (isNumerical)
				{
					uint configVersion;
					fromString((const char*)subKeyName, configVersion);
					if (configVersion >= latestConfigVersion)
					{
						configFound = true;
						latestConfigVersion = configVersion;
						strcpy(latestSubKeyName, subKeyName);
					}
				}
				++ keyIndex;
			}
			else
			{
				RegCloseKey(parentKey);
				return;
			}
		}
		if (configFound)
		{
			HKEY subKey;
			result = RegOpenKeyExA(parentKey, latestSubKeyName, 0, KEY_READ, &subKey);
			if (result == ERROR_SUCCESS)
			{
				// see if it is a radeon card
				DWORD valueType;
				char driverDesc[256];
				DWORD driverDescBufSize = sizeof(driverDesc) / sizeof(driverDesc[0]);
				result = RegQueryValueExA(subKey, "DriverDesc", NULL, &valueType, (unsigned char *) driverDesc, &driverDescBufSize);
				if (result == ERROR_SUCCESS && valueType == REG_SZ)
				{
					toLowerAscii(driverDesc);
					if (strstr(driverDesc, "radeon")) // is it a radeon card ?
					{
						char driverVersion[256];
						DWORD driverVersionBufSize = sizeof(driverVersion) / sizeof(driverVersion[0]);
						result = RegQueryValueExA(subKey, "DriverVersion", NULL, &valueType, (unsigned char *) driverVersion, &driverVersionBufSize);
						if (result == ERROR_SUCCESS && valueType == REG_SZ)
						{
							int subVersionNumber[4];
							if (sscanf(driverVersion, "%d.%d.%d.%d", &subVersionNumber[0], &subVersionNumber[1], &subVersionNumber[2], &subVersionNumber[3]) == 4)
							{
								_ATIDriverVersion = (uint) subVersionNumber[3];
								/** see if fog range for V.P is bad in that driver version (is so, do a fix during vertex program conversion to EXT_vertex_shader
								  * In earlier versions of the driver, fog coordinates had to be output in the [0, 1] range
								  * From the 6.14.10.6343 driver, fog output must be in world units
								  */
								if (_ATIDriverVersion < 6343)
								{
									_ATIFogRangeFixed = false;
								}
							}
						}
					}
				}
			}
			RegCloseKey(subKey);
		}
		RegCloseKey(parentKey);
	}
#elif defined(NL_OS_MAC)
	// TODO: Missing Mac Implementation for ATI version retrieval
#elif defined (NL_OS_UNIX)
	// TODO for Linux: implement retrieveATIDriverVersion... assuming versions under linux are probably different
#endif
}

// ***************************************************************************
bool CDriverGL::supportMADOperator() const
{
	H_AUTO_OGL(CDriverGL_supportMADOperator)

	return _Extensions.NVTextureEnvCombine4 || _Extensions.ATITextureEnvCombine3;
}

// ***************************************************************************
uint CDriverGL::getNumAdapter() const
{
	H_AUTO_OGL(CDriverGL_getNumAdapter)

	return 1;
}

// ***************************************************************************
bool CDriverGL::getAdapter(uint adapter, CAdapter &desc) const
{
	H_AUTO_OGL(CDriverGL_getAdapter)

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
		desc.VideoMemory = getTotalVideoMemory();
		return true;
	}
	return false;
}

// ***************************************************************************
bool CDriverGL::setAdapter(uint adapter)
{
	H_AUTO_OGL(CDriverGL_setAdapter)

	return adapter == 0;
}

// ***************************************************************************
CVertexBuffer::TVertexColorType CDriverGL::getVertexColorFormat() const
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

	return CVertexBuffer::TRGBA;
}

// ***************************************************************************
void CDriverGL::startBench (bool wantStandardDeviation, bool quick, bool reset)
{
	CHTimer::startBench (wantStandardDeviation, quick, reset);
}

// ***************************************************************************
void CDriverGL::endBench ()
{
	CHTimer::endBench ();
}

// ***************************************************************************
void CDriverGL::displayBench (class NLMISC::CLog *log)
{
	// diplay
	CHTimer::displayHierarchicalByExecutionPathSorted(log, CHTimer::TotalTime, true, 48, 2);
	CHTimer::displayHierarchical(log, true, 48, 2);
	CHTimer::displayByExecutionPath(log, CHTimer::TotalTime);
	CHTimer::display(log, CHTimer::TotalTime);
	CHTimer::display(log, CHTimer::TotalTimeWithoutSons);
}

#ifdef NL_DEBUG
void CDriverGL::dumpMappedBuffers()
{
	_AGPVertexArrayRange->dumpMappedBuffers();
}
#endif

// ***************************************************************************
void CDriverGL::checkTextureOn() const
{
	H_AUTO_OGL(CDriverGL_checkTextureOn)
	// tmp for debug
	CDriverGLStates &dgs = const_cast<CDriverGLStates &>(_DriverGLStates);
	uint currTexStage = dgs.getActiveTextureARB();
	for(uint k = 0; k < this->getNbTextureStages(); ++k)
	{
		dgs.activeTextureARB(k);
		GLboolean flag2D;
		GLboolean flagCM;
		GLboolean flagTR;
		glGetBooleanv(GL_TEXTURE_2D, &flag2D);
		glGetBooleanv(GL_TEXTURE_CUBE_MAP_ARB, &flagCM);
#ifdef USE_OPENGLES
		flagTR = true; // always true in OpenGL ES
#else
		glGetBooleanv(GL_TEXTURE_RECTANGLE_NV, &flagTR);
#endif
		switch(dgs.getTextureMode())
		{
			case CDriverGLStates::TextureDisabled:
				nlassert(!flag2D);
				nlassert(!flagCM);
			break;
			case CDriverGLStates::Texture2D:
				nlassert(flag2D);
				nlassert(!flagCM);
			break;
			case CDriverGLStates::TextureRect:
				nlassert(flagTR);
				nlassert(!flagCM);
			break;
			case CDriverGLStates::TextureCubeMap:
				nlassert(!flag2D);
				nlassert(flagCM);
			break;
			default:
			break;
		}
	}
	dgs.activeTextureARB(currTexStage);
}

// ***************************************************************************
bool CDriverGL::supportOcclusionQuery() const
{
	H_AUTO_OGL(CDriverGL_supportOcclusionQuery)
	return _Extensions.NVOcclusionQuery || _Extensions.ARBOcclusionQuery;
}

// ***************************************************************************
bool CDriverGL::supportTextureRectangle() const
{
	H_AUTO_OGL(CDriverGL_supportTextureRectangle);

	return (_Extensions.NVTextureRectangle || _Extensions.EXTTextureRectangle || _Extensions.ARBTextureRectangle);
}

// ***************************************************************************
bool CDriverGL::supportPackedDepthStencil() const
{
	H_AUTO_OGL(CDriverGL_supportPackedDepthStencil);

	return _Extensions.PackedDepthStencil;
}

// ***************************************************************************
bool CDriverGL::supportFrameBufferObject() const
{
	H_AUTO_OGL(CDriverGL_supportFrameBufferObject);

	return _Extensions.FrameBufferObject;
}

// ***************************************************************************
IOcclusionQuery *CDriverGL::createOcclusionQuery()
{
	H_AUTO_OGL(CDriverGL_createOcclusionQuery)
	nlassert(_Extensions.NVOcclusionQuery || _Extensions.ARBOcclusionQuery);

#ifndef USE_OPENGLES
	GLuint id;
	if (_Extensions.NVOcclusionQuery)
		nglGenOcclusionQueriesNV(1, &id);
	else
		nglGenQueriesARB(1, &id);
	if (id == 0) return nullptr;
	COcclusionQueryGL *oqgl = new COcclusionQueryGL;
	oqgl->Driver = this;
	oqgl->ID = id;
	oqgl->OcclusionType = IOcclusionQuery::NotAvailable;
	_OcclusionQueryList.push_front(oqgl);
	oqgl->Iterator = _OcclusionQueryList.begin();
	oqgl->VisibleCount = 0;
	return oqgl;
#else
	return NULL;
#endif
}

// ***************************************************************************
void CDriverGL::deleteOcclusionQuery(IOcclusionQuery *oq)
{
	H_AUTO_OGL(CDriverGL_deleteOcclusionQuery);

#ifndef USE_OPENGLES
	if (!oq) return;
	COcclusionQueryGL *oqgl = NLMISC::safe_cast<COcclusionQueryGL *>(oq);
	nlassert((CDriverGL *) oqgl->Driver == this); // should come from the same driver
	oqgl->Driver = nullptr;
	nlassert(oqgl->ID != 0);
	// (a flare lets go of its queries where it goes, not where the driver draws)
	CContextScope scope(*this);
	GLuint id = oqgl->ID;
	if (_Extensions.NVOcclusionQuery)
		nglDeleteOcclusionQueriesNV(1, &id);
	else
		nglDeleteQueriesARB(1, &id);
	_OcclusionQueryList.erase(oqgl->Iterator);
	if (oqgl == _CurrentOcclusionQuery)
	{
		_CurrentOcclusionQuery = nullptr;
	}
	delete oqgl;
#endif
}

// ***************************************************************************
void COcclusionQueryGL::begin()
{
	H_AUTO_OGL(COcclusionQueryGL_begin);

#ifndef USE_OPENGLES
	nlassert(Driver);
	nlassert(Driver->_CurrentOcclusionQuery == NULL); // only one query at a time
	nlassert(ID);
	if (Driver->_Extensions.NVOcclusionQuery)
		nglBeginOcclusionQueryNV(ID);
	else
		nglBeginQueryARB(GL_SAMPLES_PASSED, ID);
	Driver->_CurrentOcclusionQuery = this;
	OcclusionType = NotAvailable;
	VisibleCount = 0;
#endif
}

// ***************************************************************************
void COcclusionQueryGL::end()
{
	H_AUTO_OGL(COcclusionQueryGL_end);

#ifndef USE_OPENGLES
	nlassert(Driver);
	nlassert(Driver->_CurrentOcclusionQuery == this); // only one query at a time
	nlassert(ID);
	if (Driver->_Extensions.NVOcclusionQuery)
		nglEndOcclusionQueryNV();
	else
		nglEndQueryARB(GL_SAMPLES_PASSED);
	Driver->_CurrentOcclusionQuery = nullptr;
#endif
}

// ***************************************************************************
IOcclusionQuery::TOcclusionType COcclusionQueryGL::getOcclusionType()
{
	H_AUTO_OGL(COcclusionQueryGL_getOcclusionType);

#ifndef USE_OPENGLES
	nlassert(Driver);
	nlassert(ID);
	nlassert(Driver->_CurrentOcclusionQuery != this); // can't query result between a begin/end pair!
	if (OcclusionType == NotAvailable)
	{
		if (Driver->_Extensions.NVOcclusionQuery)
		{
			GLuint result;
			// retrieve result
			nglGetOcclusionQueryuivNV(ID, GL_PIXEL_COUNT_AVAILABLE_NV, &result);
			if (result != GL_FALSE)
			{
				nglGetOcclusionQueryuivNV(ID, GL_PIXEL_COUNT_NV, &result);
				OcclusionType = result != 0 ? NotOccluded : Occluded;
				VisibleCount = (uint) result;
				// Note : we could return the exact number of pixels that passed the z-test, but this value is not supported by all implementation (Direct3D ...)
			}
		}
		else
		{
			GLuint result;
			nglGetQueryObjectuivARB(ID, GL_QUERY_RESULT_AVAILABLE, &result);
			if (result != GL_FALSE)
			{
				nglGetQueryObjectuivARB(ID, GL_QUERY_RESULT, &result);
				OcclusionType = result != 0 ? NotOccluded : Occluded;
				VisibleCount = (uint) result;
			}
		}
	}
#endif
	return OcclusionType;
}

// ***************************************************************************
uint COcclusionQueryGL::getVisibleCount()
{
	H_AUTO_OGL(COcclusionQueryGL_getVisibleCount)
	nlassert(Driver);
	nlassert(ID);
	nlassert(Driver->_CurrentOcclusionQuery != this); // can't query result between a begin/end pair!
	if (getOcclusionType() == NotAvailable) return 0;
	return VisibleCount;
}

// ***************************************************************************
void CDriverGL::setDepthRange(float znear, float zfar)
{
	H_AUTO_OGL(CDriverGL_setDepthRange)
	_DriverGLStates.setDepthRange(znear, zfar);
}

// ***************************************************************************
void CDriverGL::getDepthRange(float &znear, float &zfar) const
{
	H_AUTO_OGL(CDriverGL_getDepthRange)
	_DriverGLStates.getDepthRange(znear, zfar);
}

// ***************************************************************************
void CDriverGL::setCullMode(TCullMode cullMode)
{
	H_AUTO_OGL(CDriverGL_setCullMode)
	_DriverGLStates.setCullMode((CDriverGLStates::TCullMode) cullMode);
}

// ***************************************************************************
CDriverGL::TCullMode CDriverGL::getCullMode() const
{
	H_AUTO_OGL(CDriverGL_CDriverGL)
	return (CDriverGL::TCullMode) _DriverGLStates.getCullMode();
}

// ***************************************************************************
void CDriverGL::enableStencilTest(bool enable)
{
	H_AUTO_OGL(CDriverGL_CDriverGL)
	_DriverGLStates.enableStencilTest(enable);
}

// ***************************************************************************
bool CDriverGL::isStencilTestEnabled() const
{
	H_AUTO_OGL(CDriverGL_CDriverGL)
	return _DriverGLStates.isStencilTestEnabled();
}

// ***************************************************************************
void CDriverGL::stencilFunc(TStencilFunc stencilFunc, int ref, uint mask)
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

	GLenum glstencilFunc = 0;

	switch(stencilFunc)
	{
		case IDriver::never:		glstencilFunc=GL_NEVER; break;
		case IDriver::less:			glstencilFunc=GL_LESS; break;
		case IDriver::lessequal:	glstencilFunc=GL_LEQUAL; break;
		case IDriver::equal:		glstencilFunc=GL_EQUAL; break;
		case IDriver::notequal:		glstencilFunc=GL_NOTEQUAL; break;
		case IDriver::greaterequal:	glstencilFunc=GL_GEQUAL; break;
		case IDriver::greater:		glstencilFunc=GL_GREATER; break;
		case IDriver::always:		glstencilFunc=GL_ALWAYS; break;
		default: nlstop;
	}

	_DriverGLStates.stencilFunc(glstencilFunc, (GLint)ref, (GLuint)mask);
}

// ***************************************************************************
void CDriverGL::stencilOp(TStencilOp fail, TStencilOp zfail, TStencilOp zpass)
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

	GLenum glFail = 0, glZFail = 0, glZPass = 0;

	switch(fail)
	{
		case IDriver::keep:		glFail=GL_KEEP; break;
		case IDriver::zero:		glFail=GL_ZERO; break;
		case IDriver::replace:	glFail=GL_REPLACE; break;
		case IDriver::incr:		glFail=GL_INCR; break;
		case IDriver::decr:		glFail=GL_DECR; break;
		case IDriver::invert:	glFail=GL_INVERT; break;
		default: nlstop;
	}

	switch(zfail)
	{
		case IDriver::keep:		glZFail=GL_KEEP; break;
		case IDriver::zero:		glZFail=GL_ZERO; break;
		case IDriver::replace:	glZFail=GL_REPLACE; break;
		case IDriver::incr:		glZFail=GL_INCR; break;
		case IDriver::decr:		glZFail=GL_DECR; break;
		case IDriver::invert:	glZFail=GL_INVERT; break;
		default: nlstop;
	}

	switch(zpass)
	{
		case IDriver::keep:		glZPass=GL_KEEP; break;
		case IDriver::zero:		glZPass=GL_ZERO; break;
		case IDriver::replace:	glZPass=GL_REPLACE; break;
		case IDriver::incr:		glZPass=GL_INCR; break;
		case IDriver::decr:		glZPass=GL_DECR; break;
		case IDriver::invert:	glZPass=GL_INVERT; break;
		default: nlstop;
	}

	_DriverGLStates.stencilOp(glFail, glZFail, glZPass);
}

// ***************************************************************************
void CDriverGL::stencilMask(uint mask)
{
	H_AUTO_OGL(CDriverGL_CDriverGL)

	_DriverGLStates.stencilMask((GLuint)mask);
}

// ***************************************************************************
void CDriverGL::enableClipPlane(uint index, bool enable)
{
	H_AUTO_OGL(CDriverGL_enableClipPlane)

	nlassert(index < CDriverGLStates::MaxClipPlanes);

	// Mirror the enable mask: activeARBVertexProgram binds the clip variant
	// of vertex programs while any user clip plane is enabled.
	if (enable)
		_UserClipPlaneEnableMask |= (1 << index);
	else
		_UserClipPlaneEnableMask &= ~(1u << index);

	_DriverGLStates.enableClipPlane(index, enable);
}

// ***************************************************************************
void CDriverGL::setClipPlane(uint index, const NLMISC::CPlane &plane)
{
	H_AUTO_OGL(CDriverGL_setClipPlane)

#ifndef USE_OPENGLES
	// Plane is in NeL world space. _ViewMtx = changeBasis * userViewMatrix
	// already transforms from NeL world to GL eye space, so no basis
	// conversion is needed on the plane - glClipPlane will handle it
	// via the inverse of the modelview we load.
	// Adjust d for _PZBCameraPos precision optimization.
	double equation[4];
	equation[0] = plane.a;
	equation[1] = plane.b;
	equation[2] = plane.c;
	equation[3] = plane.d + plane.a * _PZBCameraPos.x
	                      + plane.b * _PZBCameraPos.y
	                      + plane.c * _PZBCameraPos.z;

	// glClipPlane transforms the plane by the inverse of the current
	// modelview matrix. By loading _ViewMtx (NeL world -> GL eye),
	// GL correctly converts the NeL-world-space plane to eye space.
	glMatrixMode(GL_MODELVIEW);
	glPushMatrix();
	glLoadMatrixf((const GLfloat *)_ViewMtx.get());
	glClipPlane(GL_CLIP_PLANE0 + index, equation);
	glPopMatrix();

	// When vertex programs run through the ARB path with
	// NV_vertex_program2_option (see preferARBVertexProgram), their clip
	// variant computes the clip distances itself, from the CLIP-SPACE plane
	// equation stored at program.env[96+index] (the equation applies to the
	// program's output position): p_clip = transpose(inverse(Proj*View)) * p_world.
	// Same snapshot-at-set-time semantics as glClipPlane above; the
	// projection and view matrices are set before the plane for each pass.
	if (preferARBVertexProgram())
	{
		refreshProjMatrixFromGL();
		CMatrix invViewProj = _GLProjMat * _ViewMtx;
		invViewProj.invert();
		const float *m = invViewProj.get();	// column major
		float pc[4];
		for (uint r = 0; r < 4; ++r)
		{
			// row r of the transpose = column r of the inverse
			pc[r] = (float)(m[4*r+0] * equation[0] + m[4*r+1] * equation[1]
			              + m[4*r+2] * equation[2] + m[4*r+3] * equation[3]);
		}
		nglProgramEnvParameter4fvARB(GL_VERTEX_PROGRAM_ARB, 96 + index, pc);
	}
#endif
}

// ***************************************************************************
bool CDriverGL::supportVertexProgramClipPlanes() const
{
	H_AUTO_OGL(CDriverGL_supportVertexProgramClipPlanes)
	return vertexProgramClipPlanesMissing() == NULL;
}

// ***************************************************************************
const char *CDriverGL::vertexProgramClipPlanesMissing() const
{
#ifdef USE_OPENGLES
	// no user clip plane support at all in this driver
	return "this driver has no user clip planes";
#else
	// The NV_vertex_program (VP1.0) path ignores user clip planes by spec,
	// and without NV_vertex_program2_option there is no clip variant either
	// (see preferARBVertexProgram). EXT_vertex_shader clip behaviour is
	// unspecified; that R200-era hardware gets the envmap fallback too.
	// The ARB path clips through the clip variant with NV_vertex_program2_option,
	// and without any vertex program support the fixed function pipeline clips
	// everything through glClipPlane.
	if (_Extensions.NVVertexProgram)
		return preferARBVertexProgram() ? NULL : "its NV_vertex_program programs ignore the user clip planes, and it has no NV_vertex_program2_option for programs that clip";
	if (_Extensions.EXTVertexShader && !_Extensions.ARBVertexProgram)
		return "how its EXT_vertex_shader programs clip is not specified";
	// ARB_vertex_program does not clip either: "User clipping is not supported in vertex
	// program mode if the current program is not position-invariant. In this case,
	// client-defined clip planes are always treated as disabled." (ARB_vertex_program,
	// section 2.11, issue 20). AMD follows it, NVIDIA clips anyway; the clip variant of
	// the ARB path needs NV_vertex_program2_option.
	if (_Extensions.ARBVertexProgram)
		return preferARBVertexProgram() ? NULL : "its ARB_vertex_program programs treat the user clip planes as disabled (ARB_vertex_program, issue 20), "
		                                         "and it has no NV_vertex_program2_option for programs that clip";
	return NULL;
#endif
}

// ***************************************************************************
void CDriverGL::getNumPerStageConstant(uint &lightedMaterial, uint &unlightedMaterial) const
{
	lightedMaterial = inlGetNumTextStages();
	unlightedMaterial = inlGetNumTextStages();
}

// ***************************************************************************
void CDriverGL::beginDialogMode()
{
}

// ***************************************************************************
void CDriverGL::endDialogMode()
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

#ifdef NL_STATIC
} // NLDRIVERGL/ES
#endif

} // NL3D
