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

#ifndef NL_DRIVER_OPENGL3_H
#define NL_DRIVER_OPENGL3_H

#include "nel/misc/types_nl.h"

//#define NL_PROFILE_DRIVER_OGL
#ifdef NL_PROFILE_DRIVER_OGL
#	define H_AUTO_OGL(label) H_AUTO(label)
#else
#	define H_AUTO_OGL(label)
#endif

#ifdef USE_OPENGLES3
// OpenGL ES 3.0 / Emscripten - no platform-specific windowing headers needed here
#ifdef __EMSCRIPTEN__
#	include <emscripten.h>
#	include <emscripten/html5.h>
#endif
#elif defined(NL_OS_MAC)
#	import  <Cocoa/Cocoa.h>
#	import  "mac/cocoa_opengl3_view.h"
#elif defined (NL_OS_UNIX)
#	ifdef XF86VIDMODE
#		include <X11/extensions/xf86vmode.h>
#	endif //XF86VIDMODE
#endif // NL_OS_UNIX


#include "nel/misc/matrix.h"
#include "nel/misc/smart_ptr.h"
#include "nel/misc/rgba.h"
#include "nel/misc/event_emitter.h"
#include "nel/misc/bit_set.h"
#include "nel/misc/hierarchical_timer.h"
#include "nel/misc/bitmap.h"
#include "nel/misc/common.h"
#include "nel/misc/heap_memory.h"
#include "nel/misc/event_emitter_multi.h"
#include "nel/misc/time_nl.h"

#include "nel/3d/driver.h"
#include "nel/3d/material.h"
#include "nel/3d/vertex_buffer.h"
#include "nel/3d/ptr_set.h"
#include "nel/3d/texture_cube.h"
#include "nel/3d/vertex_program_parse.h"
#include "nel/3d/viewport.h"
#include "nel/3d/scissor.h"
#include "nel/3d/light.h"
#include "nel/3d/occlusion_query.h"

#include "driver_opengl3_states.h"
#include "driver_opengl3_extension.h"
#include "driver_opengl3_program.h"
#include "driver_opengl3_stream_buffer.h"
#include "driver_opengl3_uniform_buffer.h"


#ifdef USE_OPENGLES3
// OpenGL ES 3.0 - event handling via Emscripten or platform-specific code
#	ifndef __EMSCRIPTEN__
#		ifdef NL_OS_WINDOWS
#			include "nel/misc/win_event_emitter.h"
#		elif defined(NL_OS_MAC)
#			include "mac/cocoa_event_emitter.h"
#		elif defined (NL_OS_UNIX)
#			include "unix_event_emitter.h"
#		endif
#	endif
#elif defined(NL_OS_WINDOWS)
#include "nel/misc/win_event_emitter.h"
#elif defined(NL_OS_MAC)
#include "mac/cocoa_event_emitter.h"
#elif defined (NL_OS_UNIX)
#include "unix_event_emitter.h"
#endif // NL_OS_UNIX

#ifdef NL_OS_WINDOWS
#include "nel/misc/win_minimized_picture.h"
#endif // NL_OS_WINDOWS

// For optimisation consideration, allow 256 lightmaps at max.
#define	NL3D_DRV_MAX_LIGHTMAP		256
#define UNSUPPORTED_INDEX_OFFSET_MSG "Unsupported by driver, check IDriver::supportIndexOffset."

using NLMISC::CMatrix;
using NLMISC::CVector;

#define NL3D_GL3_BUFFER_NOT_IN_FLIGHT (std::numeric_limits<uint64>::max())
#define NL3D_GL3_FRAME_QUEUE_MAX (2) // Maximum is three frames processing (2 frames backlog + current frame)
#define NL3D_GL3_BUFFER_QUEUE_MAX (NL3D_GL3_FRAME_QUEUE_MAX + 1) // Additional buffer for current working
#define NL3D_GL3_SYNC_IMMEDIATE 0 // Don't allow frame processing backlog if set to 1. Reduce input lag. Testing only

// 1: the context of the driver comes from EGL. That is the OpenGL ES 3.0 driver on Windows, where
// EGL is ANGLE. In a browser the context is the one of the canvas. On X11 the OpenGL ES 3.0 driver
// has no context code yet: its window would have to take the visual of the EGL config.
#if defined(USE_OPENGLES3) && defined(NL_OS_WINDOWS)
#define NL3D_GL3_EGL 1
#else
#define NL3D_GL3_EGL 0
#endif

// 1: before a shader is compiled, the reads of whole structs out of uniform blocks in its source
// become reads of their members (NL3D::rewriteGlslBlockStructReads). The OpenGL ES 3.0 driver does
// this for every shader: ANGLE on Direct3D, which it cannot tell from another OpenGL ES in a
// browser, takes about a minute to compile a shader that reads a light of the light table as a
// whole struct. The desktop driver has no use for it; set it to 1 there to test the rewrite.
#ifdef USE_OPENGLES3
#define NL3D_GL3_REWRITE_BLOCK_STRUCT_READS 1
#else
#define NL3D_GL3_REWRITE_BLOCK_STRUCT_READS 0
#endif

// The stream that holds the uniform blocks (see CStreamBufferGL3).
// The size of a chunk sets how often the blocks that are kept across frames (materials,
// camera, lights) are written again: each time the head moves on to another chunk, the
// chunks that only such blocks still hold are freed of them, so a kept block is written
// about once per two chunks that the stream fills. A chunk is to take many frames to
// fill, also in a scene with many draws, where the object blocks alone are some hundred
// bytes per draw.
#define NL3D_GL3_UNIFORM_STREAM_CHUNK_SIZE (4 * 1024 * 1024) // Bytes per chunk
#define NL3D_GL3_UNIFORM_STREAM_MIN_CHUNKS (2) // Unused chunks are deleted down to this number
#define NL3D_GL3_UNIFORM_STREAM_MAX_CHUNKS (8) // More chunks are only created when a single draw needs them

// 1: in stream mode, entries that are added to the light table are written behind the ones
// the block has, where it is (CDriverGL3::useLightTableBlock). 0: the whole table is written
// to a new range of the full size of the block whenever it has more entries, for comparison.
#define NL3D_GL3_LIGHT_TABLE_IN_PLACE 1

// The stream that holds the indices of the draws
#define NL3D_GL3_INDEX_STREAM_CHUNK_SIZE (1024 * 1024) // Bytes per chunk
#define NL3D_GL3_INDEX_STREAM_ALIGNMENT (4) // A multiple of both index sizes, so that an index is never split over two words
#define NL3D_GL3_INDEX_STREAM_MIN_CHUNKS (2) // Unused chunks are deleted down to this number
#define NL3D_GL3_INDEX_STREAM_MAX_CHUNKS (32) // More chunks are only created when a single render call needs them

// 1: an index buffer whose indices stay from one frame to the next gets a GL buffer of its
// own, and is drawn from it (CIBDrvInfosGL3). 0: the indices of every render call go through
// the index stream, or in per-buffer mode to the scratch element buffer, for comparison.
#define NL3D_GL3_INDEX_BUFFER_OBJECTS 1

// The stream that holds the vertices of the SmallStream and FullStream vertex buffers
#define NL3D_GL3_VERTEX_STREAM_CHUNK_SIZE (4 * 1024 * 1024) // Bytes per chunk
#define NL3D_GL3_VERTEX_STREAM_ALIGNMENT (16) // The vertices of a vertex buffer start at a multiple of this
#define NL3D_GL3_VERTEX_STREAM_MIN_CHUNKS (2) // Unused chunks are deleted down to this number
#define NL3D_GL3_VERTEX_STREAM_MAX_CHUNKS (32) // More chunks are only created when none can be given up

// 1: in stream mode, the pixels of a rectangle of a texture that is updated in part are
// written into a stream, and GL reads them from there (CDriverGL3::setupTextureEx): no GL
// call returns anything on the way. 0: they go through a GL buffer that gets new storage
// and is mapped and unmapped for every rectangle, as in per-buffer mode, for comparison.
#define NL3D_GL3_TEXTURE_UPLOAD_STREAM 1

// The stream that holds those pixels. A rectangle of more bytes than a chunk goes the
// other way.
#define NL3D_GL3_PIXEL_STREAM_CHUNK_SIZE (1024 * 1024) // Bytes per chunk
#define NL3D_GL3_PIXEL_STREAM_ALIGNMENT (16) // The pixels of a rectangle start at a multiple of this (GL asks for a multiple of the size of a component, which is a byte for every format the driver uploads)
#define NL3D_GL3_PIXEL_STREAM_MIN_CHUNKS (2) // Unused chunks are deleted down to this number
#define NL3D_GL3_PIXEL_STREAM_MAX_CHUNKS (16) // More chunks are only created when none can be given up

// 1: in stream mode, a vertex buffer of the FullRewrite or UnsynchronizedWrite usage has
// buffer storage that stays mapped for as long as it lives, and a lock of it costs no GL
// call (CVertexBufferGL3). 0: its GL buffer is mapped for every lock, as in per-buffer
// mode, for comparison.
#define NL3D_GL3_PERSISTENT_VERTEX_BUFFERS 1
// The most buffers that the ring of a FullRewrite vertex buffer with such storage grows to
#define NL3D_GL3_PERSISTENT_RING_MAX (4 * NL3D_GL3_BUFFER_QUEUE_MAX)

namespace NL3D {
namespace NLDRIVERGL3 {

class	CDriverGL3;
class	IVertexBufferGL3;
class	CVertexBufferGL3;
class   COcclusionQueryGL3;

void displayGLError(GLenum error);

/// The cosine of the cutoff that the programs light a spot with
float spotCutoffCos(const CLight &light);

// The cube split of the mega pixel programs, the stage that samples a cube texture: 0 none, 1 stage 1 (the
// reflection of the specular material), 2 stage 0 (a cube read by a plain material, as the projection pass of
// the water envmap does). See CDriverGL3::getMegaCubeVariant
static const int MegaCubeVariants = 3;

#ifdef USE_OPENGLES3
#ifdef __EMSCRIPTEN__
// Emscripten doesn't need traditional window procedures
typedef void* nlCursor;
#define EmptyCursor (nlCursor)NULL
// The canvas the driver owns. Shared by the window and input paths (the latter needs it to
// drive the CSS cursor); override at build time to target a different element.
#ifndef NL_EMSCRIPTEN_CANVAS
#define NL_EMSCRIPTEN_CANVAS "#canvas"
#endif
#elif defined(NL_OS_WINDOWS)
bool GlWndProc(CDriverGL3 *driver, HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
typedef HCURSOR nlCursor;
#define EmptyCursor (nlCursor)NULL
#elif defined(NL_OS_MAC)
bool GlWndProc(CDriverGL3 *driver, const void* e);
typedef void* nlCursor;
#define EmptyCursor (nlCursor)NULL
#elif defined(NL_OS_UNIX)
bool GlWndProc(CDriverGL3 *driver, XEvent &e);
typedef Cursor nlCursor;
#define EmptyCursor None
#endif
#else // !USE_OPENGLES3

#ifdef NL_OS_WINDOWS

bool GlWndProc(CDriverGL3 *driver, HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
typedef HCURSOR nlCursor;
#define EmptyCursor (nlCursor)NULL

#elif defined (NL_OS_MAC)

bool GlWndProc(CDriverGL3 *driver, const void* e);
typedef void* nlCursor;
#define EmptyCursor (nlCursor)NULL

#elif defined (NL_OS_UNIX)

bool GlWndProc(CDriverGL3 *driver, XEvent &e);
typedef Cursor nlCursor;
#define EmptyCursor None

#endif

#endif // USE_OPENGLES3

typedef std::list<COcclusionQueryGL3 *> TOcclusionQueryList;

// ***************************************************************************
class COcclusionQueryGL3 : public IOcclusionQuery
{
public:
	// clang-format off
	GLuint							ID;				// id of gl object
	NLMISC::CRefPtr<CDriverGL3>		Driver;			// owner driver
	TOcclusionQueryList::iterator   Iterator;		// iterator in owner driver list of queries
	TOcclusionType					OcclusionType;  // current type of occlusion
	uint							VisibleCount;	// number of samples that passed the test
	uint64							EndFrame;		// the swap count when the query ended (IDriver::DiagnosticLateOcclusionQueries)
	// clang-format on
	// From IOcclusionQuery
	virtual void begin() NL_OVERRIDE;
	virtual void end() NL_OVERRIDE;
	virtual TOcclusionType getOcclusionType() NL_OVERRIDE;
	virtual uint getVisibleCount() NL_OVERRIDE;
};

// ***************************************************************************

class CDepthStencilFBO : public NLMISC::CRefCount
{
public:
	CDepthStencilFBO(CDriverGL3 *driver, uint width, uint height);
	~CDepthStencilFBO();

	uint					Width;
	uint					Height;

	GLuint					DepthFBOId;
	GLuint					StencilFBOId;

private:
	CDriverGL3				*m_Driver;
};

// ***************************************************************************
class CTextureDrvInfosGL3 : public ITextureDrvInfos
{
public:
	/*
		ANY DATA ADDED HERE MUST BE SWAPPED IN swapTextureHandle() !!
	*/

	// The GL Id.
	GLuint					ID;
	// Is the internal format of the texture is a compressed one?
	bool					Compressed;
	// Is the internal format of the texture has mipmaps?
	bool					MipMap;

	// This is the computed size of what memory this texture take.
	uint32					TextureMemory;
	// This is the owner driver.
	CDriverGL3				*_Driver;

	// enum to use for this texture (GL_TEXTURE_2D, GL_TEXTURE_RECTANGLE..)
	GLenum					TextureMode;

	// FBO Id
	GLuint					FBOId;

	// depth stencil FBO id
	bool					AttachDepthStencil;
	NLMISC::CSmartPtr<CDepthStencilFBO>	DepthStencilFBO;

	bool					InitFBO;

	// The current wrap modes assigned to the texture.
	ITexture::TWrapMode		WrapS;
	ITexture::TWrapMode		WrapT;
	ITexture::TMagFilter	MagFilter;
	ITexture::TMinFilter	MinFilter;
	// Upload format resolved at upload time, with Auto replaced by the bitmap
	// pixel format. Drives the swizzle of one and two channel textures.
	ITexture::TUploadFormat	SwizzleFormat;

	// The gl id is auto created here.
	CTextureDrvInfosGL3(IDriver *drv, ItTexDrvInfoPtrMap it, CDriverGL3 *drvGl, bool isRectangleTexture);
	// The gl id is auto deleted here.
	~CTextureDrvInfosGL3() NL_OVERRIDE;
	// For Debug info. return the memory cost of this texture
	virtual uint	getTextureMemoryUsed() const NL_OVERRIDE {return TextureMemory;}

	bool					initFrameBufferObject(ITexture * tex);
	bool					activeFrameBufferObject(ITexture * tex);
};


// ***************************************************************************
class CVBDrvInfosGL3 : public IVBDrvInfos
{
public:
	CVBDrvInfosGL3(CDriverGL3 *drv, ItVBDrvInfoPtrList it, CVertexBuffer *vb);

	// Verex buffer hard ?
	IVertexBufferGL3		*_VBHard;
	CDriverGL3			*_DriverGL;
	// The lock that is held was asked for reading only (the engine calls for its outermost lock)
	bool				_ReadOnlyLock;

	// From IVBDrvInfos
	virtual ~CVBDrvInfosGL3() NL_OVERRIDE;
	virtual uint8	*lock (uint first, uint last, bool readOnly) NL_OVERRIDE;
	virtual void	unlock (uint first, uint last) NL_OVERRIDE;
};

// ***************************************************************************
/**
 * The driver side of an index buffer that has a GL buffer of its own: every index
 * buffer of another usage than SmallStream and FullStream, without local memory.
 * (The stream usages are written for every draw and go through the index stream. An
 * index buffer with local memory is copied to the driver by the engine at every
 * activation, changed or not, and is drawn through the index stream as well.)
 *
 * Once an index buffer is resident, the engine frees its own copy of the indices
 * (unless the usage is Immutable) and reads and writes them through lock(). They
 * are in m_Shadow, in main memory: a lock touches no GL memory and costs no GL
 * call. The index buffer is RAM resident for the engine, which is what allows it to
 * read them, and what makes it take them back when this object goes.
 *
 * The GL buffer gets the indices when the index buffer is made active
 * (activeIndexBuffer), with one glBufferData, which gives it new storage:
 * - per-buffer mode: whenever they were written since it got them;
 * - stream mode: when they were written since, and not in the current frame.
 *   Indices that are written in the frame they are drawn in are drawn through
 *   the index stream, which costs a copy of the indices that are drawn and no GL
 *   call. An index buffer that is filled again every frame so never has a GL
 *   buffer; one that stays is given one in the second frame it is drawn in.
 * A render call draws from the GL buffer when it has the indices as they are, and
 * through the index stream when not (useDrawIndices), also when the indices were
 * written between activeIndexBuffer and the render call.
 */
class CIBDrvInfosGL3 : public IIBDrvInfos
{
public:
	CIBDrvInfosGL3(CDriverGL3 *drv, ItIBDrvInfoPtrList it, CIndexBuffer *ib);

	// From IIBDrvInfos
	virtual ~CIBDrvInfosGL3() NL_OVERRIDE;
	/// The indices from the first one on, whatever the range that is asked for
	virtual void *lock(uint first, uint last, bool readOnly) NL_OVERRIDE;
	virtual void unlock(uint first, uint last) NL_OVERRIDE;

	/// To call when the index buffer is made active, with the number of indices it has: gives the GL buffer the indices when it is time to (see above)
	void activate(uint numIndexes);
	/// True when the GL buffer has the first end bytes of the indices as they are
	bool inBuffer(uint32 end) const { return !m_Dirty && end <= m_UploadedBytes; }
	GLuint getBuffer() const { return m_Buffer; }
	/// The indices, for a draw that goes through the index stream
	const void *getIndices() const { return m_Shadow.empty() ? nullptr : &m_Shadow[0]; }

private:
	CDriverGL3 *m_Driver;
	std::vector<uint8> m_Shadow; // The indices: capacity times the size of an index
	GLuint m_Buffer; // 0 until the indices are given to GL for the first time
	uint32 m_UploadedBytes; // How many bytes of m_Shadow the GL buffer was given
	uint32 m_Uploads; // How many times it was given them
	uint64 m_WriteFrame; // The frame in which m_Shadow was last written
	bool m_Dirty; // m_Shadow was written since the GL buffer was given it
	bool m_WriteLock; // The lock that is held is one for writing
};

// ***************************************************************************
// Camera UBO data layout (std140, 352 bytes, matches GLSL NlCamera block)
struct CCameraUBOData
{
	float viewMatrix[16];    // 64
	float fogColor[4];       // 16
	float pzbCameraPos[3];   // 12
	float fogDensity;        //  4
	float fogParams[2];      //  8
	sint32 fogMode;          //  4
	sint32 clipPlaneMask;    //  4
	float clipPlane[6][4];   // 96
	float cameraWorldPos[3]; // 12  (inverse view translation: actual camera world position)
	float _pad0;             //  4
	float specularTexMtx[16]; // 64  (OpenGL eye-space reflection to the world in the OpenGL basis of the cube faces, see updateSpecularTexMtx)
	float inverseProjectionBasis[16]; // 64  inv(Projection * ChangeBasis): clip-space → NeL eye-space for nelvp ecPos
};                           // 352
nlctassert(sizeof(CCameraUBOData) == 352);

// ***************************************************************************
// CPU-side struct matching the std140 NlLightInfo layout (96 bytes)
struct CLightTableUBOEntry
{
	float dirOrPos[3];     // 0
	sint32 mode;           // 12
	float diffuse[4];      // 16
	float specular[4];     // 32
	float constAttn;       // 48
	float linAttn;         // 52
	float quadAttn;        // 56
	float spotExp;         // 60
	float spotDir[3];      // 64
	float spotCutoff;      // 76
	float ambient[4];      // 80
};                         // 96 bytes
nlctassert(sizeof(CLightTableUBOEntry) == 96);

// ***************************************************************************
// Per-Object UBO data layout (std140, 320 bytes, matches GLSL NlModel block)
// clang-format off
struct CObjectUBOData
{
	float modelViewProjection[16]; // 64
	float modelView[16];           // 64
	float normalMatrix[12];        // 48 (3 cols × {x,y,z,pad} for std140 mat3)
	sint32 lightIndices01[4];      // 16
	sint32 lightIndices45[4];      // 16
	float lightFactors01[4];       // 16
	float lightFactors45[4];       // 16
	float selfIllumination[4];     // 16
	sint32 uvRouting[4];           // 16 (VB texcoord routing per stage)
	sint32 texGenMode[4];          // 16
	sint32 lighting;               // 4
	sint32 vertexColorLighted;     // 4
	sint32 vertexFormat;           // 4
	sint32 worldSpaceNormal;       // 4
	sint32 worldSpacePosition;     // 4
	sint32 numPerPixelLights;      // 4
	sint32 fogEnabled;             // 4
	sint32 attenuationInFactors;   // 4 (the point and spot lights are lit as point lights without attenuation)
};                                 // 320
// clang-format on
nlctassert(sizeof(CObjectUBOData) == 320);

// ***************************************************************************
// Per-Material UBO data layout (std140, 496 bytes, matches GLSL NlMaterial block)
// clang-format off
struct CMaterialUBOData
{
	float materialColor[4];        // 16 (from materialSetup)
	float materialDiffuse[4];      // 16 (from materialSetup)
	float materialSpecular[4];     // 16 (from materialSetup)
	float materialShininess;       // 4 (from materialSetup)
	float alphaRef;                // 4 (from materialSetup)
	sint32 nlShader;               // 4 (from materialSetup)
	sint32 nlTextureActive;        // 4 (from materialSetup)
	sint32 nlAlphaTest;            // 4 (from materialSetup)
	float nlLightMapScale;         // 4 (default 1.0f, only used in lightmap material UBO)
	sint32 _pad[2];               // 8
	// TexEnv block (from setupNormalPass / setupLightmapPass)
	uint32 nlTexEnvMode[4];        // 16 (4 separate uint in GLSL, not an array — avoids std140 vec4 padding)
	// constant[0-3]: TexEnv constant colors (Normal/UserColor shaders)
	// constant[4-7]: EMBM matrices (Normal/UserColor) OR lightmap factors (LightMap shader)
	//               — mutually exclusive by shader type, so they share the same slots
	float constant[IDRV_PROGRAM_MAXSAMPLERS][4]; // 128
	float texMatrix[4][16];        // 256 (texture matrices, VP — mat4 stored column-major)
	float materialAmbient[4];      // 16 (from materialSetup; the combined programs light with the ambient of the point and spot lights)
};                                 // 496
// clang-format on
nlctassert(sizeof(CMaterialUBOData) == 496);

// ***************************************************************************
namespace /* anonymous */ {

uint maxTextures(CMaterial::TShader shader)
{
	switch (shader)
	{
	case CMaterial::Specular:
	case CMaterial::UserColor: // UserColor has the same texture set up twice
		return 2;
	default:
		return IDRV_MAT_MAXTEXTURES;
	}
}

uint maxSamplers(CMaterial::TShader shader, CGlExtensions &glext)
{
	switch (shader)
	{
	case CMaterial::LightMap:
		return std::min((GLint)IDRV_PROGRAM_MAXSAMPLERS, glext.MaxFragmentTextureImageUnits);
	default:
		return maxTextures(shader);
	}
}

bool useTexEnv(CMaterial::TShader shader)
{
	return shader == CMaterial::Normal
		|| shader == CMaterial::UserColor;
}

bool useTex(const CPPBuiltin &desc, uint stage)
{
	return (desc.TextureActive & (1 << stage)) != 0;
}

} /* anonymous namespace */

// ***************************************************************************
class CMaterialDrvInfosGL3 : public IMaterialDrvInfos
{
public:
	// Driver state staging area
	GLenum		SrcBlend;
	GLenum		DstBlend;
	GLenum		ZComp;
	
	NLMISC::CRGBAF Emissive;
	NLMISC::CRGBAF Ambient;
	// GLfloat		Emissive[4];
	// GLfloat		Ambient[4];
	// GLfloat		Diffuse[4];
	// GLfloat		Specular[4];
	// // For fast comp.
	// uint32		PackedEmissive;
	// uint32		PackedAmbient;
	// uint32		PackedDiffuse;
	// uint32		PackedSpecular;

	// Forwarded touch flags to other staging functions
	uint32 SetupMaterialTouched; // if anything messed with staging set by setupMaterial and didn't restore it, flag here
	uint32 SetupPass0Touched; // changes forwarded from setupMaterial to setupPass, including CMaterial::touched(), excluding SetupMaterialTouched

	// PP builtin staging area, parameters for shader generation or selection
	// Touched tracking field is only useful for skipping generated shader lookup
	CPPBuiltin	PPBuiltin;

	// Material UBO staging area, with additional entries for multiple passes
	uint                           MaterialUBOCurrent;
	std::vector<CMaterialUBOData>  MaterialUBO;
	std::vector<CUniformBlockGL3>  MaterialUBOBlock;    // Where the driver has the slot; stale = not uploaded
	std::vector<CMaterialUBOData>  MaterialUBOWritten;  // The bytes that the block of the slot has, when it is not stale
	std::vector<bool>	           MaterialUBOTouched;  // The slot may have changed since it was uploaded

	// EMBM: true if any texenv stage uses OpRGB == EMBM. Updated when TEXENV is touched.
	bool HasEMBM;
	bool TexEnvMatDefault;

	CMaterialDrvInfosGL3(IDriver *drv, ItMatDrvInfoPtrList it) : IMaterialDrvInfos(drv, it),
		SrcBlend(GL_SRC_ALPHA), DstBlend(GL_ONE_MINUS_SRC_ALPHA), ZComp(GL_LEQUAL),
		SetupMaterialTouched(0), SetupPass0Touched(0), MaterialUBOCurrent(0), HasEMBM(false), TexEnvMatDefault(false)
	{
		MaterialUBO.resize(1);
		MaterialUBOBlock.resize(1);
		MaterialUBOWritten.resize(1);
		MaterialUBOTouched.resize(1);
		MaterialUBO[0].nlLightMapScale = 1.0f;
	}
	~CMaterialDrvInfosGL3() NL_OVERRIDE;
};

// ***************************************************************************
/// Info for the last VertexBuffer setuped (iether normal or hard).
class	CVertexBufferInfo
{
public:
	uint16					VertexFormat;
	uint16					VertexSize;
	uint32					NumVertices;
	CVertexBuffer::TType	Type[CVertexBuffer::NumValue];
	uint8					UVRouting[CVertexBuffer::MaxStage];

	// NB: ptrs are invalid if VertexFormat does not support the compoennt. must test VertexFormat, not the ptr.
	void					*ValuePtr[CVertexBuffer::NumValue];

	// the handle of ATI or ARB vertex object
	uint					VertexObjectId;

	CVertexBufferInfo()
	{
	}

	void		setupVertexBuffer(CVertexBuffer &vb);
	// void		setupVertexBufferHard(IVertexBufferGL3 &vb);
};



// ***************************************************************************
/// Info for the last IndexBuffer setuped (iether normal or hard).
class	CIndexBufferInfo
{
public:
	const void				*_Values;
	CIndexBuffer::TFormat    _Format;
	// The driver side of the index buffer when it has a GL buffer of its own, else null.
	// _Values is then the copy of the indices that it keeps.
	CIBDrvInfosGL3			*_Info;

	CIndexBufferInfo ();
	void					setupIndexBuffer(CIndexBuffer &vb);
	void					setupIndexBuffer(CIBDrvInfosGL3 *info, CIndexBuffer::TFormat format);
};

class CGLSLShaderGenerator;
class CUsrShaderManager;
class CProgramDrvInfosGL3;

// ***************************************************************************
class CDriverGL3 : public IDriver
{
public:

	// Some constants
	enum					{ MaxLight = NL_OPENGL3_MAX_LIGHT };

							CDriverGL3();
	virtual					~CDriverGL3() NL_OVERRIDE;

	virtual	bool			isLost() const NL_OVERRIDE { return false; } // there's no notion of 'lost device" in OpenGL

	virtual bool			init(uintptr_t windowIcon = 0, emptyProc exitFunc = nullptr) NL_OVERRIDE;

	virtual void			disableHardwareVertexProgram() NL_OVERRIDE {}
	virtual void			disableHardwarePixelProgram() NL_OVERRIDE {}
	virtual void			disableHardwareVertexArrayAGP() NL_OVERRIDE {}
	virtual void			disableHardwareTextureShader() NL_OVERRIDE {}
	
	virtual bool			setDisplay(nlWindow wnd, const GfxMode& mode, bool show, bool resizeable) NL_OVERRIDE;
	virtual bool			setMode(const GfxMode& mode) NL_OVERRIDE;
	virtual bool			getModes(std::vector<GfxMode> &modes) NL_OVERRIDE;
	virtual bool			getCurrentScreenMode(GfxMode &mode) NL_OVERRIDE;
	virtual void			beginDialogMode() NL_OVERRIDE;
	virtual void			endDialogMode() NL_OVERRIDE;

	/// Set title of the NeL window
	virtual void			setWindowTitle(const ucstring &title) NL_OVERRIDE;

	/// Set icon(s) of the NeL window
	virtual void			setWindowIcon(const std::vector<NLMISC::CBitmap> &bitmaps) NL_OVERRIDE;

	/// Set position of the NeL window
	virtual void			setWindowPos(sint32 x, sint32 y) NL_OVERRIDE;

	/// Show or hide the NeL window
	virtual void			showWindow(bool show) NL_OVERRIDE;

	virtual nlWindow		getDisplay() NL_OVERRIDE
	{
		return _win;
	}

	virtual bool			copyTextToClipboard(const std::string &text) NL_OVERRIDE;
	virtual bool			pasteTextFromClipboard(std::string &text) NL_OVERRIDE;

	uint32 getAvailableVertexAGPMemory () NL_OVERRIDE { return uint32(-1); };
	uint32 getAvailableVertexVRAMMemory () NL_OVERRIDE { return uint32(-1); };
	virtual sint			getTotalVideoMemory() const NL_OVERRIDE;

	virtual emptyProc		getWindowProc() NL_OVERRIDE;

	virtual bool			activate() NL_OVERRIDE;

	virtual	uint			getNbTextureStages() const NL_OVERRIDE;

	virtual bool			isTextureExist(const ITexture&tex) NL_OVERRIDE;

	virtual NLMISC::IEventEmitter	*getEventEmitter() NL_OVERRIDE { return&_EventEmitter; };

	virtual bool			clear2D(CRGBA rgba) NL_OVERRIDE;

	virtual bool			clearZBuffer(float zval=1) NL_OVERRIDE;
	virtual bool			clearStencilBuffer(sint stencilval=0) NL_OVERRIDE;
	virtual void			setColorMask (bool bRed, bool bGreen, bool bBlue, bool bAlpha) NL_OVERRIDE;
	virtual void			setDepthRange(float znear, float zfar) NL_OVERRIDE;
	virtual	void			getDepthRange(float &znear, float &zfar) const NL_OVERRIDE;

	virtual bool			setupTexture (ITexture& tex) NL_OVERRIDE;

	virtual bool			setupTextureEx (ITexture& tex, bool bUpload, bool &bAllUploaded, bool bMustRecreateSharedTexture= false) NL_OVERRIDE;
	virtual bool			flushTextureUploads () NL_OVERRIDE;
	virtual bool			uploadTexture (ITexture& tex, NLMISC::CRect& rect, uint8 nNumMipMap) NL_OVERRIDE;
	virtual bool			uploadTextureCube (ITexture& tex, NLMISC::CRect& rect, uint8 nNumMipMap, uint8 nNumFace) NL_OVERRIDE;

	virtual void			forceDXTCCompression(bool dxtcComp) NL_OVERRIDE;
	virtual void			setAnisotropicFilter(sint filter) NL_OVERRIDE;
	virtual uint			getAnisotropicFilter() const NL_OVERRIDE;
	virtual uint			getAnisotropicFilterMaximum() const NL_OVERRIDE;

	virtual void			forceTextureResize(uint divisor) NL_OVERRIDE;

	virtual void			forceNativeFragmentPrograms(bool nativeOnly);

	/// Setup texture env functions. Used by setupMaterial
	void					setTexGenFunction(uint stage, CMaterial& mat);

	// Texture matrices are now read directly from the material in setupNormalPass.
	// void					setupUserTextureMatrix(uint numStages, CMaterial& mat);
	// void					disableUserTextureMatrix();

	virtual bool			setupMaterial(CMaterial& mat) NL_OVERRIDE;
	// void					generateShaderDesc(CShaderDesc &desc, CMaterial &mat);
	bool					setupBuiltinPrograms();
	bool					setupBuiltinVertexProgram(CVertexProgram *effectiveVP, CPixelProgram *effectivePP);
	bool					setupBuiltinPixelProgram(CPixelProgram *effectivePP);
	bool					setupUniforms();
	void					setupUniforms(TProgram program);
	void					setupInitialUniforms(IProgram *program);
#if NL3D_GL3_STATE_CHECKS
	/// Warn once when a program of the draw has a uniform block that setupUniforms() leaves out for this draw
	void					checkUniformBlocksCovered(IProgram *program);
#endif

	void					generateBuiltinVertexProgram();
	void					enableFogVP(bool enable);
	void					enableLightingVP(bool enable);
	void					setVertexColorLightedVP(bool enable);
	void					touchLightVP(int i);
	void					touchVertexFormatVP();
	/// The UV routing the vertex programs apply: the vertex buffer's, except for a lightmapped material (see the .cpp)
	void					getUVRoutingVP(uint8 uvr[IDRV_MAT_MAXTEXTURES]) const;
	void					setTexGenModeVP(uint stage, sint mode);
	void					touchClipPlaneVP(uint index, bool enable);
	void					setWorldSpaceNormalVP(bool enable);
	void					setWorldSpacePositionVP(bool enable);

	void					generateBuiltinPixelProgram(CMaterial &mat);

	// Megashader support
	// clang-format off
	bool					initMegaVertexPrograms();
	bool					initMegaPixelPrograms();
	bool					initMegaLinkedPrograms();
	bool					setupMegaVertexProgram();
	bool					setupMegaPixelProgram();
	bool					setupMegaLinkedPrograms();
	void					setupMegaVPUniforms();
	void					setupMegaPPUniforms();
	int						getMegaCubeVariant(CMaterial::TShader shader, uint64 texSamplerMode);
	/// Whether an OpenGL ES 3.00 vertex shader of this context can write gl_ClipDistance
	/// (GL_EXT_clip_cull_distance): a shader that requires the extension is compiled, the compiler's
	/// log of it goes into log
	bool					supportESShaderClipDistance(std::string &log);
	// clang-format on

	virtual void			startSpecularBatch() NL_OVERRIDE { }
	virtual void			endSpecularBatch() NL_OVERRIDE { }

	virtual void			setFrustum(float left, float right, float bottom, float top, float znear, float zfar, bool perspective = true) NL_OVERRIDE;
	virtual	void			setFrustumMatrix(CMatrix &frust) NL_OVERRIDE;
	virtual	CMatrix			getFrustumMatrix() NL_OVERRIDE;
	virtual float			getClipSpaceZMin() const NL_OVERRIDE { return -1.f; }
	virtual bool			cubemapZPositiveForward() const NL_OVERRIDE { return false; }

	virtual void			enableClipPlane(uint index, bool enable) NL_OVERRIDE;
	virtual void			setClipPlane(uint index, const NLMISC::CPlane &plane) NL_OVERRIDE;
	virtual bool			needVertexProgramClipVariant() const NL_OVERRIDE;

	virtual void			setupViewMatrix(const CMatrix& mtx) NL_OVERRIDE;

	virtual void			setupViewMatrixEx(const CMatrix& mtx, const CVector &cameraPos) NL_OVERRIDE;

	virtual void			setupModelMatrix(const CMatrix& mtx) NL_OVERRIDE;

	virtual CMatrix			getViewMatrix() const NL_OVERRIDE;

	virtual	void			forceNormalize(bool normalize) NL_OVERRIDE
	{
		_ForceNormalize = normalize;
		if (m_VPBuiltinCurrent.Normalize != normalize)
		{
			m_VPBuiltinCurrent.Normalize = normalize;
			m_VPBuiltinTouched = true;
		}
	}

	virtual	bool			isForceNormalize() const NL_OVERRIDE
	{
		return _ForceNormalize;
	}

	virtual void			getNumPerStageConstant(uint &lightedMaterial, uint &unlightedMaterial) const NL_OVERRIDE;

	virtual	bool			supportVertexBufferHard() const NL_OVERRIDE { return true; };

	virtual bool			supportVolatileVertexBuffer() const NL_OVERRIDE;

	virtual	bool			supportCloudRenderSinglePass() const NL_OVERRIDE;

	virtual bool			supportIndexOffset() const NL_OVERRIDE { return false; /* feature only supported in D3D for now */ }


	virtual	bool			slowUnlockVertexBufferHard() const NL_OVERRIDE;

	virtual	uint			getMaxVerticesByVertexBufferHard() const NL_OVERRIDE;

	virtual	bool			initVertexBufferHard(uint agpMem, uint vramMem) NL_OVERRIDE;

	virtual bool			activeVertexBuffer(CVertexBuffer& VB) NL_OVERRIDE;

	virtual bool			activeIndexBuffer(CIndexBuffer& IB) NL_OVERRIDE;

	virtual	void			mapTextureStageToUV(uint stage, uint uv) NL_OVERRIDE;

	virtual bool			renderLines(CMaterial& mat, uint32 firstIndex, uint32 nlines) NL_OVERRIDE;
	virtual bool			renderTriangles(CMaterial& Mat, uint32 firstIndex, uint32 ntris) NL_OVERRIDE;
	virtual bool			renderSimpleTriangles(uint32 firstTri, uint32 ntris) NL_OVERRIDE;
	virtual bool			renderRawPoints(CMaterial& Mat, uint32 startIndex, uint32 numPoints) NL_OVERRIDE;
	virtual bool			renderRawLines(CMaterial& Mat, uint32 startIndex, uint32 numLines) NL_OVERRIDE;
	virtual bool			renderRawTriangles(CMaterial& Mat, uint32 startIndex, uint32 numTris) NL_OVERRIDE;
	virtual bool			renderRawQuads(CMaterial& Mat, uint32 startIndex, uint32 numQuads) NL_OVERRIDE;
	//
	virtual bool			renderLinesWithIndexOffset(CMaterial& /* mat */, uint32 /* firstIndex */, uint32 /* nlines */, uint /* indexOffset */) NL_OVERRIDE { nlassertex(0, (UNSUPPORTED_INDEX_OFFSET_MSG)); return false; }
	virtual bool			renderTrianglesWithIndexOffset(CMaterial& /* mat */, uint32 /* firstIndex */, uint32 /* ntris */, uint /* indexOffset */) NL_OVERRIDE { nlassertex(0, (UNSUPPORTED_INDEX_OFFSET_MSG)); return false; }
	virtual bool			renderSimpleTrianglesWithIndexOffset(uint32 /* firstIndex */, uint32 /* ntris */, uint /* indexOffset */) NL_OVERRIDE { nlassertex(0, (UNSUPPORTED_INDEX_OFFSET_MSG)); return false; }

	virtual bool			swapBuffers() NL_OVERRIDE;

	virtual bool			isFrameReady() NL_OVERRIDE;

	virtual void			setSwapVBLInterval(uint interval) NL_OVERRIDE;

	virtual uint			getSwapVBLInterval() NL_OVERRIDE;

	virtual	void			profileRenderedPrimitives(CPrimitiveProfile &pIn, CPrimitiveProfile &pOut) NL_OVERRIDE;

	virtual	uint32			profileAllocatedTextureMemory() NL_OVERRIDE;

	virtual	uint32			profileSetupedMaterials() const NL_OVERRIDE;

	virtual	uint32			profileSetupedModelMatrix() const NL_OVERRIDE;

	// clang-format off
	// The light entries written to the blocks of lights (the table, the user lights, the lightmap light)
	virtual	uint32			profileSetupedLights() const NL_OVERRIDE;
	// clang-format on

	void					enableUsedTextureMemorySum (bool enable) NL_OVERRIDE;

	uint32					getUsedTextureMemory() const NL_OVERRIDE;

	virtual	void			startProfileVBHardLock() NL_OVERRIDE;

	virtual	void			endProfileVBHardLock(std::vector<std::string> &result) NL_OVERRIDE;

	virtual	void			profileVBHardAllocation(std::vector<std::string> &result) NL_OVERRIDE;

	virtual	void			startProfileIBLock() NL_OVERRIDE;

	virtual	void			endProfileIBLock(std::vector<std::string> &result) NL_OVERRIDE;

	virtual	void			profileIBAllocation(std::vector<std::string> &result) NL_OVERRIDE;

	virtual bool			release() NL_OVERRIDE;

	virtual TMessageBoxId	systemMessageBox (const char* message, const char* title, TMessageBoxType type=okType, TMessageBoxIcon icon=noIcon) NL_OVERRIDE;

	virtual void			setupScissor (const class CScissor& scissor) NL_OVERRIDE;

	virtual void			setupViewport (const class CViewport& viewport) NL_OVERRIDE;

	virtual	void			getViewport(CViewport &viewport) NL_OVERRIDE;


	virtual uint32			getImplementationVersion () const NL_OVERRIDE
	{
		return ReleaseVersion;
	}

	virtual const char*		getDriverInformation () NL_OVERRIDE
	{
#ifdef USE_OPENGLES3
		return "OpenGL ES 3.0 NeL Driver";
#else
		return "OpenGL 3.3 Core NeL Driver";
#endif
	}

	virtual const char*		getVideocardInformation () NL_OVERRIDE;

	virtual bool			isActive () NL_OVERRIDE;

	virtual bool			isWindowMinimized() const NL_OVERRIDE;
	virtual void			restoreWindow() NL_OVERRIDE;

	virtual void			setMinimizedWindowPictureSupplied(bool supplied) NL_OVERRIDE;
	virtual bool			isMinimizedWindowPictureWanted() const NL_OVERRIDE;

	/// The frame buffer that takes what is drawn for the window, bound while no texture is the render target:
	/// the frame buffer of the window (0), or in picture mode the one the driver draws the frames of the
	/// minimized window into (see setMinimizedWindowPictureSupplied)
	GLuint					getWindowFrameBuffer() const { return m_WindowFrameBuffer; }

	virtual uint8			getBitPerPixel () NL_OVERRIDE;

	virtual void			showCursor (bool b) NL_OVERRIDE;

	// between 0.0 and 1.0
	virtual void			setMousePos(float x, float y) NL_OVERRIDE;

	virtual void			setCapture (bool b) NL_OVERRIDE;

	// see if system cursor is currently captured
	virtual bool			isSystemCursorCaptured() NL_OVERRIDE;

	// Add a new cursor (name is case unsensitive)
	virtual void			addCursor(const std::string &name, const NLMISC::CBitmap &bitmap) NL_OVERRIDE;

	// Display a cursor from its name (case unsensitive)
	virtual void			setCursor(const std::string &name, NLMISC::CRGBA col, uint8 rot, sint hotSpotX, sint hotSpotY, bool forceRebuild = false) NL_OVERRIDE;

	// Change default scale for all cursors
	virtual void			setCursorScale(float scale) NL_OVERRIDE;

	virtual void			getWindowSize (uint32 &width, uint32 &height) NL_OVERRIDE;

	virtual void			getWindowPos (sint32 &x, sint32 &y) NL_OVERRIDE;

	virtual void			getBuffer (CBitmap &bitmap) NL_OVERRIDE;

	virtual void			getZBuffer (std::vector<float>  &zbuffer) NL_OVERRIDE;

	virtual void			getBufferPart (CBitmap &bitmap, NLMISC::CRect &rect) NL_OVERRIDE;

	// copy the first texture in a second one of different dimensions
	virtual bool			stretchRect(ITexture * srcText, NLMISC::CRect &srcRect, ITexture * destText, NLMISC::CRect &destRect) NL_OVERRIDE;

	// return true if driver support Bloom effect.
	virtual	bool			supportBloomEffect() const NL_OVERRIDE;

	// return true if driver support non-power of two textures
	virtual	bool			supportNonPowerOfTwoTextures() const NL_OVERRIDE;

	virtual bool			activeFrameBufferObject(ITexture * tex);

	virtual void			getZBufferPart (std::vector<float>  &zbuffer, NLMISC::CRect &rect) NL_OVERRIDE;

	virtual bool			setRenderTarget (ITexture *tex, uint32 x, uint32 y, uint32 width, uint32 height,
												uint32 mipmapLevel, uint32 cubeFace) NL_OVERRIDE;
	virtual ITexture*		getRenderTarget() const NL_OVERRIDE { return _RenderTargetFBO ? _RenderTargetFBO : _TextureTarget; }

	virtual bool			copyTargetToTexture (ITexture *tex, uint32 offsetx, uint32 offsety, uint32 x, uint32 y,
													uint32 width, uint32 height, uint32 mipmapLevel) NL_OVERRIDE;

	virtual bool			textureCoordinateAlternativeMode() const NL_OVERRIDE { return false; };

	virtual bool			getRenderTargetSize (uint32 &width, uint32 &height) NL_OVERRIDE;


	virtual bool			fillBuffer (CBitmap &bitmap) NL_OVERRIDE;

	virtual void			setPolygonMode (TPolygonMode mode) NL_OVERRIDE;

	virtual uint			getMaxLight () const NL_OVERRIDE;

	virtual void			setLight (uint8 num, const CLight& light) NL_OVERRIDE;

	virtual CLight			getLight (uint8 num);

	virtual void			enableLight (uint8 num, bool enable=true) NL_OVERRIDE;

	virtual bool			isLightEnabled (uint8 num);

	virtual void			setPerPixelLightingLight(CRGBA diffuse, CRGBA specular, float shininess) NL_OVERRIDE;

	virtual void			setLightMapDynamicLight (bool enable, const CLight& light) NL_OVERRIDE;

	// clang-format off
	virtual uint			getMaxLightTableSize() const NL_OVERRIDE;
	virtual void			enableLightTableMode(bool enable) NL_OVERRIDE;
	virtual void			setLightTableSize(uint count) NL_OVERRIDE;
	virtual void			setLightTableEntry(uint index, const CLight &light) NL_OVERRIDE;
	virtual void			setLights(
		const sint16 *tableIndices,
		const uint8 *factors,
		uint numLights,
		uint numPerPixelLights,
		NLMISC::CRGBA ambient,
		bool attenuationInFactors) NL_OVERRIDE;
	// clang-format on

	virtual void			setAmbientColor (CRGBA color) NL_OVERRIDE;

	/// \name Fog support.
	// @{
	virtual	bool			fogEnabled() NL_OVERRIDE;
	virtual	void			enableFog(bool enable) NL_OVERRIDE;
	/// setup fog parameters. fog must enabled to see result. start and end are in [0,1] range.
	virtual	void			setupFog(float start, float end, CRGBA color) NL_OVERRIDE;
	virtual	void			setupFogMode(TFogMode mode = FogLinear, float density = 1.f) NL_OVERRIDE;
	virtual	float			getFogStart() const NL_OVERRIDE;
	virtual	float			getFogEnd() const NL_OVERRIDE;
	virtual	CRGBA			getFogColor() const NL_OVERRIDE;
	virtual	TFogMode		getFogMode() const NL_OVERRIDE;
	virtual	float			getFogDensity() const NL_OVERRIDE;
	// @}

	/// \name texture addressing modes
	// @{
	virtual bool			supportTextureShaders() const NL_OVERRIDE { return false; };

	virtual bool			supportWaterShader() const NL_OVERRIDE { return true; }

	virtual bool			supportTextureAddrMode(CMaterial::TTexAddressingMode mode) const NL_OVERRIDE { return false; };

	virtual void			setMatrix2DForTextureOffsetAddrMode(const uint stage, const float mat[4]) NL_OVERRIDE;
	// @}

	/// \name EMBM support
	// @{
		virtual bool		supportEMBM() const NL_OVERRIDE;
		virtual bool		isEMBMSupportedAtStage(uint stage) const NL_OVERRIDE;
		virtual void		setEMBMMatrix(const uint stage, const float mat[4]) NL_OVERRIDE;
	// @}

	virtual bool			supportPerPixelLighting(bool specular) const NL_OVERRIDE;
	virtual bool			supportWorldSpacePPL() const NL_OVERRIDE;


	/// \name Misc
	// @{
	virtual	bool			supportBlendConstantColor() const NL_OVERRIDE;
	virtual	void			setBlendConstantColor(NLMISC::CRGBA col) NL_OVERRIDE;
	virtual	NLMISC::CRGBA	getBlendConstantColor() const NL_OVERRIDE;
	virtual bool			supportMonitorColorProperties () const NL_OVERRIDE;
	virtual bool			setMonitorColorProperties (const CMonitorColorProperties &properties) NL_OVERRIDE;
	virtual	void			finish() NL_OVERRIDE;
	virtual	void			flush() NL_OVERRIDE;
	virtual	void			enablePolygonSmoothing(bool smooth) NL_OVERRIDE;
	virtual	bool			isPolygonSmoothingEnabled() const NL_OVERRIDE;
	// @}


	virtual void			swapTextureHandle(ITexture &tex0, ITexture &tex1) NL_OVERRIDE;

	virtual	uintptr_t		getTextureHandle(const ITexture&tex) NL_OVERRIDE;

	/// \name Material multipass.
	/**	NB: setupMaterial() must be called before thoses methods.
	 *  NB: This is intended to be use with the rendering of simple primitives.
	 *  NB: Other render calls performs the needed setup automatically
	 */
	// @{
	/// init multipass for _CurrentMaterial. return number of pass required to render this material.
	virtual sint			beginMaterialMultiPass() NL_OVERRIDE { 	return beginMultiPass(); }
	/// active the ith pass of this material.
	virtual void			setupMaterialPass(uint pass) NL_OVERRIDE { 	setupPass(pass); }
	/// end multipass for this material.
	virtual void			endMaterialMultiPass() NL_OVERRIDE { 	endMultiPass(); }
	// @}

	/// Adaptor information
	virtual uint			getNumAdapter() const NL_OVERRIDE;
	virtual bool			getAdapter(uint adapter, CAdapter &desc) const NL_OVERRIDE;
	virtual bool			setAdapter(uint adapter) NL_OVERRIDE;

	virtual CVertexBuffer::TVertexColorType getVertexColorFormat() const NL_OVERRIDE;

	// Bench
	virtual void startBench (bool wantStandardDeviation = false, bool quick = false, bool reset = true) NL_OVERRIDE;
	virtual void endBench () NL_OVERRIDE;
	virtual void displayBench (class NLMISC::CLog *log) NL_OVERRIDE;

	// Diagnostics
	// clang-format off
	virtual uint32			setDiagnostics(uint32 options) NL_OVERRIDE;
	virtual bool			getProgramStats(CProgramStats &stats) const NL_OVERRIDE;
	// clang-format on

	virtual bool			supportOcclusionQuery() const NL_OVERRIDE;
	virtual IOcclusionQuery *createOcclusionQuery() NL_OVERRIDE;
	virtual void			deleteOcclusionQuery(IOcclusionQuery *oq) NL_OVERRIDE;

	// Test whether this device supports the frame buffer object mecanism
	virtual bool			supportTextureRectangle() const;
	virtual bool			supportFrameBufferObject() const;
	virtual bool			supportPackedDepthStencil() const;

	virtual uint64			getSwapBufferCounter() const NL_OVERRIDE { return _SwapBufferCounter; }
	virtual uint64			getSwapBufferInFlight() const NL_OVERRIDE { return _SwapBufferInFlight; }
	virtual bool			isTripleBufferPipelined() const NL_OVERRIDE { return NL3D_GL3_FRAME_QUEUE_MAX > 0; }

	virtual void			setCullMode(TCullMode cullMode) NL_OVERRIDE;
	virtual	TCullMode       getCullMode() const NL_OVERRIDE;

	virtual void			enableStencilTest(bool enable) NL_OVERRIDE;
	virtual bool			isStencilTestEnabled() const NL_OVERRIDE;
	virtual void			stencilFunc(TStencilFunc stencilFunc, int ref, uint mask) NL_OVERRIDE;
	virtual void			stencilOp(TStencilOp fail, TStencilOp zfail, TStencilOp zpass) NL_OVERRIDE;
	virtual void			stencilMask(uint mask) NL_OVERRIDE;

	GfxMode						_CurrentMode;
	sint32						_WindowX;
	sint32						_WindowY;

#ifdef NL_OS_MAC
	NLMISC::CCocoaGL3EventEmitter _EventEmitter;

	/// whether the window holding the view is the key window, see updateWindowFocus
	bool						_WindowFocus;

	/// the focus is the key state of the window holding the view, see the definition
	void						updateWindowFocus();

	/// the mouse is relative while the cursor is captured, hidden and in the focused window, see the definition
	void						updateMouseRelative();
#endif

private:
	virtual class IVertexBufferGL3	*createVertexBufferGL(uint size, uint numVertices, CVertexBuffer::TBufferUsage preferred, CVertexBuffer *vb);
	friend class					CTextureDrvInfosGL3;
	friend class					CMaterialDrvInfosGL3;
	friend class					CVertexProgamDrvInfosGL3;
	friend class					CDepthStencilFBO;

private:

	// Version of the driver. Not the interface version!! Increment when implementation of the driver change.
	static const uint32			ReleaseVersion;

	// Windows
	nlWindow					_win;
	bool						_WindowVisible;
	bool						_DestroyWindow;
	bool						_Maximized;
	uint						_Interval;
	bool						_Resizable;

	sint32						_DecorationWidth;
	sint32						_DecorationHeight;

#ifdef NL_OS_WINDOWS
	// The pictures of the minimized window that the driver supplies to the desktop compositor, out of the
	// frames the application draws
	NLMISC::CWinMinimizedPicture	m_MinimizedPicture;
	// Picture mode: the window is minimized and the desktop compositor shows a picture of it. The frames are
	// drawn into a frame buffer object of the driver's own, of the size the window had before it was minimized
	// (m_WindowFrameBuffer is that object, and getWindowSize gives that size), and read back from it at the
	// swap. Entered and left at the end of a frame only (see updateMinimizedPictureMode)
	bool						m_MinimizedPictureMode;
	uint32						m_MinimizedPictureWidth;
	uint32						m_MinimizedPictureHeight;
	// The render buffers of that frame buffer object: the colors, and the depth and stencil in one
	GLuint						m_MinimizedPictureColorBuffer;
	GLuint						m_MinimizedPictureDepthStencilBuffer;
	// At the swap in picture mode: the frame that ends is handed over as a picture when one is due, and is
	// copied to the window when the window was restored while it was drawn
	void						endMinimizedPictureFrame();
	// After the swap: picture mode is entered or left for the next frame
	void						updateMinimizedPictureMode();
	bool						enterMinimizedPictureMode();
	void						leaveMinimizedPictureMode();
#endif // NL_OS_WINDOWS

	// cursors
	enum TColorDepth { ColorDepth16 = 0, ColorDepth32, ColorDepthCount };

	TColorDepth					_ColorDepth;
	std::string					_CurrName;
	NLMISC::CRGBA				_CurrCol;
	uint8						_CurrRot;
	uint						_CurrHotSpotX;
	uint						_CurrHotSpotY;
	float						_CursorScale;
	bool						_MouseCaptured;

	nlCursor					_DefaultCursor;
	nlCursor					_BlankCursor;

	bool						_AlphaBlendedCursorSupported;
	bool						_AlphaBlendedCursorSupportRetrieved;

	class CCursor
	{
	public:
		NLMISC::CBitmap Src;
		TColorDepth		ColorDepth;
		uint			OrigHeight;
		float			HotspotScale;
		uint			HotspotOffsetX;
		uint			HotspotOffsetY;
		sint			HotSpotX;
		sint			HotSpotY;
		nlCursor		Cursor;
		NLMISC::CRGBA	Col;
		uint8			Rot;
#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC) && !defined(__EMSCRIPTEN__)
		Display			*Dpy;
#endif
	public:
		CCursor();
		~CCursor();
		CCursor& operator= (const CCursor& from);

		void reset();
	};

	struct CStrCaseUnsensitiveCmp
	{
		bool operator()(const std::string &lhs, const std::string &rhs) const
		{
			return NLMISC::nlstricmp(lhs, rhs) < 0;
		}
	};

	typedef std::map<std::string, CCursor, CStrCaseUnsensitiveCmp> TCursorMap;

	TCursorMap					_Cursors;

	// clang-format off
#ifdef USE_OPENGLES3
#ifdef __EMSCRIPTEN__
	// Emscripten WebGL context - managed by the HTML5 canvas
	EMSCRIPTEN_WEBGL_CONTEXT_HANDLE	_ctx;
#elif defined(NL_OS_WINDOWS)
	// The context comes from EGL, which on Windows is ANGLE
	EGLDisplay					m_EglDisplay;
	EGLConfig					m_EglConfig;
	EGLSurface					m_EglSurface;
	EGLContext					m_EglContext;
	EGLint						m_EglSwapError; // of the last swap, EGL_SUCCESS when it worked
	bool						createEglContext();
	void						releaseEglContext();
#elif defined(NL_OS_UNIX)
	// EGL context for native GLES 3.0
	void*						_ctx;
#endif

#ifdef __EMSCRIPTEN__
	// Emscripten event handling is done through HTML5 API
	NLMISC::CEventEmitterMulti	_EventEmitter;
#elif defined(NL_OS_WINDOWS)
	bool						convertBitmapToIcon(const NLMISC::CBitmap &bitmap, HICON &icon, uint iconWidth, uint iconHeight, uint iconDepth, const NLMISC::CRGBA &col = NLMISC::CRGBA::White, sint hotSpotX = 0, sint hotSpotY = 0, bool cursor = false);
	friend bool GlWndProc(CDriverGL3 *driver, HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);
	static uint					_Registered;
	DEVMODE						_OldScreenMode;
	NLMISC::CEventEmitterMulti	_EventEmitter;
#elif defined(NL_OS_UNIX)
	NLMISC::CEventEmitterMulti	_EventEmitter;
#endif

#else // !USE_OPENGLES3

#if defined(NL_OS_WINDOWS)
	HGLRC						_hRC;
	HDC							_hDC;
	PIXELFORMATDESCRIPTOR		_pfd;

	// Off-screen rendering in Dib section
	HPBUFFERARB					_PBuffer;
#elif defined(NL_OS_MAC)
	NSOpenGLContext*			_ctx;
#elif defined(NL_OS_UNIX)
	GLXContext					_ctx;
#endif

#ifdef NL_OS_WINDOWS

	bool						convertBitmapToIcon(const NLMISC::CBitmap &bitmap, HICON &icon, uint iconWidth, uint iconHeight, uint iconDepth, const NLMISC::CRGBA &col = NLMISC::CRGBA::White, sint hotSpotX = 0, sint hotSpotY = 0, bool cursor = false);

	friend bool GlWndProc(CDriverGL3 *driver, HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam);

	static uint					_Registered;
	DEVMODE						_OldScreenMode;
	NLMISC::CEventEmitterMulti	_EventEmitter; // this can contains a win emitter and eventually a direct input emitter

#elif defined(NL_OS_MAC)

	friend bool							GlWndProc(CDriverGL3*, const void*);

	CocoaOpenGL3View*          _glView;
	id                         m_WindowDelegate; // CocoaGL3WindowDelegate of the window the driver made
	NSAutoreleasePool*         _autoreleasePool;
	uint16                     _backBufferHeight;
	uint16                     _backBufferWidth;

	// in fullscreen the window covers the screen without a title bar (see setWindowStyle), and the title bar bits of
	// its style mask, its frame and the presentation options it had before are kept
	bool                       m_FullscreenWindow;
	NSUInteger                 m_WindowedStyleMask;
	NSRect                     m_WindowedFrame;
	NSUInteger                 m_WindowedPresentationOptions;

	NSView* containerView() { return (NSView*)_win; }
	void setupApplicationMenu();

#elif defined (NL_OS_UNIX)

	bool						convertBitmapToIcon(const NLMISC::CBitmap &bitmap, std::vector<long> &icon);

	friend bool GlWndProc(CDriverGL3 *driver, XEvent &e);

	Display*					_dpy;
	// the window manager lists the window as hidden in _NET_WM_STATE, which is how it states a minimized window;
	// kept up to date by the changes of that property (see GlWndProc)
	bool						_WindowMinimized;
	NLMISC::CUnixEventEmitter	_EventEmitter;
	XVisualInfo*				_visual_info;
	uint32						_xrandr_version;
	uint32						_xvidmode_version;
	uint32						_xrender_version;

#ifdef HAVE_XRANDR
	sint						_OldSizeID;
#endif // HAVE_XRANDR

#ifdef XF86VIDMODE
	sint						_OldDotClock;   // old dotclock
	XF86VidModeModeLine			_OldScreenMode;	// old modeline
	sint						_OldX, _OldY;   //Viewport settings
#endif //XF86VIDMODE

#endif // NL_OS_UNIX

#endif // USE_OPENGLES3
	// clang-format on

	// The driver has something to draw into: its window, or an off-screen surface of EGL
	/** The context that is current on the thread when the driver releases its display or an object of its context
	 *  (getCurrentContext), made current again after it (makeCurrentAgain): the one of another driver or of the
	 *  application. Own: it is the context of this driver, which goes with the display. */
	struct CCurrentContext
	{
		bool Own;
#if NL3D_GL3_EGL
		EGLDisplay Display;
		EGLSurface Draw;
		EGLSurface Read;
		EGLContext Context;
#elif defined(USE_OPENGLES3)
		// a browser canvas has its one context; the OpenGL ES driver on X11 has no context code yet
#elif defined(NL_OS_WINDOWS)
		HDC DC;
		HGLRC Context;
#elif defined(NL_OS_MAC)
		NSOpenGLContext *Context;
#elif defined(NL_OS_UNIX)
		Display *XDisplay;
		GLXDrawable Draw;
		GLXContext Context;
#endif
	};
	void getCurrentContext(CCurrentContext &context) const;
	void makeCurrentAgain(const CCurrentContext &context) const;

public:
	/** The context of a driver is current while the object lives, and the one that was current before is again after it.
	 *  What releases an object of the context outside of a call of the driver has one: a driver info goes where the last
	 *  reference to its texture, buffer, material or program goes, wherever that is, and the context that is current
	 *  there can be another driver's, whose object of the same name would go instead. */
	class CContextScope
	{
	public:
		CContextScope(CDriverGL3 &driver);
		~CContextScope();

	private:
		CContextScope(const CContextScope &);
		CContextScope &operator=(const CContextScope &);

		CDriverGL3 &m_Driver;
		CCurrentContext m_Previous;
	};

private:
	bool hasDrawable() const
	{
#if NL3D_GL3_EGL
		if (m_EglSurface != EGL_NO_SURFACE)
			return true;
#endif
		return _win != EmptyWindow;
	}

	bool					_Initialized;

	/// \name Driver Caps.
	// @{
	// OpenGL extensions Extensions.
	CGlExtensions			_Extensions;
	// @}


	// The forceNormalize() state.
	bool					_ForceNormalize;

	// Mirror the gl projection matrix when _ProjMatDirty = false
	NLMISC::CMatrix			_GLProjMat;

	// Backup znear and zfar
	float					_OODeltaZ;

	// Current View matrix, in NEL basis. This is the parameter passed in setupViewMatrix*().
	CMatrix					_UserViewMtx;
	// Current (OpenGL basis) View matrix.
	// NB: if setuped with setupViewMatrixEx(), _ViewMtx.Pos()==(0,0,0)
	CMatrix					_ViewMtx;
	// Matrix used for specular: from the OpenGL eye space to the world in the OpenGL basis of the cube maps
	CMatrix					_SpecularTexMtx;
	// Sets _SpecularTexMtx from _ViewMtx
	void updateSpecularTexMtx();
	// Precision ZBuffer: The Current cameraPosition, to remove from each model Position.
	CVector					_PZBCameraPos;

	// Change to OpenGL matrix basis for render output. Transparently applied to projection matrix.
	CMatrix					_ChangeBasis;

	// Current computed (OpenGL basis) ModelView matrix.
	// NB: This matrix have already substracted the _PZBCameraPos
	// Hence this matrix represent the Exact eye-space basis (only _ViewMtx is a bit tricky).
	CMatrix					_ModelViewMatrix;

	// Fog.
	bool					_FogEnabled;
	float					_FogEnd, _FogStart;
	TFogMode				_FogMode;
	float					_FogDensity;
	GLfloat					_CurrentFogColor[4];
	bool					_FogColorOverrideBlack; // Lightmap multi-pass: additive passes use black fog



	// current viewport and scissor
	CViewport				_CurrViewport;
	CScissor				_CurrScissor;

	// viewport before call to setRenderTarget, if BFO extension is supported
	CViewport				_OldViewport;

	// Current FBO render target
	CSmartPtr<ITexture>		_RenderTargetFBO;

	// The frame buffer that is bound while no texture is the render target (see getWindowFrameBuffer): 0, the
	// frame buffer of the window, but in the picture mode of a minimized window
	GLuint					m_WindowFrameBuffer;

	// A render target without area was refused and reported (setRenderTarget reports it once)
	bool					m_ZeroAreaRenderTargetReported;

	// A material with a cube texture the mega shaders cannot sample was reported (getMegaCubeVariant reports it once)
	bool m_MegaCubeStageReported;

	// Share the same backbuffer for FBO render targets with window size
	std::vector<CDepthStencilFBO *>	_DepthStencilFBOs;


	// real mirror of GL state
	uint						_LightMode[MaxLight];				// Light mode.
	CVector						_WorldLightPos[MaxLight];			// World position of the lights.
	CVector						_WorldLightDirection[MaxLight];		// World direction of the lights.

	// For Lightmap Dynamic Lighting
	CLight						_LightMapDynamicLight;
	bool						_LightMapDynamicLightEnabled;
	bool						_LightMapDynamicLightDirty;
	// Dedicated 1-light block for the lightmap dynamic light.
	// During lightmap passes, this is bound to the light table binding point
	// instead of the main light table block, avoiding pollution of _LightTable.
	CUniformBlockGL3			_LightMapDynUBOBlock;  // Where the driver has the block, always _MaxLightTableSize entries
	CLightTableUBOEntry			_LightMapDynUBOEntry;  // Packed light data (staging)
	CLightTableUBOEntry			_LightMapDynUBOWritten; // The light data that _LightMapDynUBOBlock holds
	bool						_LightMapDynUBODirty;  // Staged again, needs re-upload when the data differs
	bool						_UseLightMapDynUBO;    // Bind this instead of main table
	// this is the backup of standard lighting (cause GL states may be modified by Lightmap Dynamic Lighting)
	CLight						_UserLight0;
	CLight						_UserLight[MaxLight];
	bool						_UserLightEnable[MaxLight];
	bool						_LightEnable[MaxLight];
	NLMISC::CRGBA				_AmbientGlobal;

	// Light table
	bool						_LightTableMode;
	std::vector<CLight>			_LightTable;

	// clang-format off
	// Light UBO. The light table mode and the mode without a table each have a block with
	// their lights, and the draw binds the one of its mode: draws of the two modes follow
	// each other within a frame (the scenes against what is drawn outside of them), and
	// neither block is written because the other mode drew.
	CUniformBlockGL3			_LightTableUBOBlock; // Where the driver has the block of the light table, always _MaxLightTableSize entries
	CUniformBlockGL3			_UserLightUBOBlock; // Where it has the block of the mode without a table: the user lights as its first MaxLight entries
	bool						_LightTableDirty; // Light table entries changed
	bool						_UserLightUBODirty; // _UserLight[] or _LightEnable[] changed (for non-table UBO mode)
	sint						_MaxLightTableSize; // Runtime maximum (see NL_OPENGL3_REDUCED_LIGHT_TABLE)
	CLightTableUBOEntry			_LightTableUBOStaging[NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY]; // Persistent staging buffer (avoids per-frame heap alloc)
	CLightTableUBOEntry			_LightTableUBOWritten[NL_OPENGL3_MAX_LIGHT_TABLE_CAPACITY]; // The entries that _LightTableUBOBlock holds, when the driver still has the block
	uint						_LightTableUBOWrittenCount; // How many of them
	CLightTableUBOEntry			_UserLightUBOWritten[MaxLight]; // The entries that _UserLightUBOBlock holds, when the driver still has the block
	uint						_UserLightUBOWrittenCount; // How many of them
	void						uploadLightTableUBO();
	/// Bring a block of lights to the given entries, writing no more than differs (see the function), and bind it.
	/// written and writtenCount are the entries that the block holds: the copy that is kept for this block.
	void						useLightTableBlock(CUniformBlockGL3 &block, CLightTableUBOEntry *written, uint &writtenCount,
								    const CLightTableUBOEntry *entries, uint count, uint32 blockSize);

	// Per-object light table selection (set by setLights, used by setupUniforms)
	sint16						_LightTableObjIndices[MaxLight];
	float						_LightTableObjFactors[MaxLight];
	uint						_LightTableObjCount;
	uint						_NumPerPixelLights; // First N lights evaluated per-pixel in PP (0 = all VP)
	// The factors of the object hold the attenuation of its point and spot lights (setLights)
	bool						m_LightTableAttenuationInFactors;
	/// The entry of the light block bound for the draw and the factor of a light slot of the draw
	void						getDrawLight(uint slot, sint32 &index, float &factor) const;
	/// Whether the programs of the draw light its point and spot lights as point lights without attenuation
	bool						drawLightAttenuationInFactors() const;
	/// The first lights of the draw that the programs light per pixel
	uint						drawNumPerPixelLights() const;
	/// Whether the vertex program of each material attenuates the ambient of the light of a driver slot with the
	/// light (a point or spot light lit per vertex after the first slot, as the combined programs do), which the
	/// self illumination then leaves out
	bool						vpLightAmbient(uint slot) const;
	/// The colours that the programs of each material light the light of a driver slot with
	void						getLightColors(uint slot, NLMISC::CRGBAF &ambient, NLMISC::CRGBAF &diffuse, NLMISC::CRGBAF &specular) const;
	// clang-format on

	// Camera/global state UBO (viewMatrix, fog, clipPlanes, pzbCameraPos)
	CUniformBlockGL3			_CameraUBOBlock;        // Where the driver has the block
	bool						_CameraUBODirty;        // Driver state changed — need to re-stage _CameraUBOData
	bool						_CameraUBOUploadDirty;  // Staged data changed — need to re-upload to GPU
	CCameraUBOData				_CameraUBOData;         // Persistent staging area (single source of truth for fog etc.)
	void						stageCameraUBO();       // Populate _CameraUBOData from driver state
	void						uploadCameraUBO();      // Upload _CameraUBOData to GPU if upload dirty or stale, and bind it

	// Clip planes (in eye space, pre-transformed for shader)
	enum { MaxClipPlanes = 6 };
	bool						_ClipPlaneEnabled[MaxClipPlanes];
	float						_ClipPlaneEye[MaxClipPlanes][4]; // Plane in eye space (for shader upload)

	//\name description of the per pixel light
	// @{
		float						_PPLExponent;
		NLMISC::CRGBA				_PPLightDiffuseColor;
		NLMISC::CRGBA				_PPLightSpecularColor;
	// @}



	/// \name Prec settings, for optimisation.
	// @{

	// Special Texture environnements.
	/*enum	CTexEnvSpecial {
		TexEnvSpecialDisabled= 0,
		TexEnvSpecialLightMap,
		TexEnvSpecialSpecularStage1,
		TexEnvSpecialSpecularStage1NoText,
		TexEnvSpecialPPLStage0,
		TexEnvSpecialPPLStage2,
		TexEnvSpecialCloudStage0,
		TexEnvSpecialCloudStage1
	};*/

	// NB: CRefPtr are not used for mem/spped optimisation. setupMaterial() and setupTexture() reset those states.
	CMaterial*				_CurrentMaterial;
	CMaterial::TShader		_CurrentMaterialSupportedShader;

	/* NB : this pointers handles the caching of glBindTexture() and setTextureMode() calls.
	*/
	ITexture*				_CurrentTexture[IDRV_PROGRAM_MAXSAMPLERS];
	CTextureDrvInfosGL3*		_CurrentTextureInfoGL[IDRV_PROGRAM_MAXSAMPLERS];
	// Anisotropic filtering value
	float					_AnisotropicFilter;

	// Prec settings for material.
	CDriverGLStates3			_DriverGLStates;
	// Optim: To not test change in Materials states if just texture has changed. Very useful for landscape.
	uint32					_MaterialAllTextureTouchedFlag;

	// @}

private:
	bool					createContext();
	bool					setupDisplay();
	bool					unInit();

	bool					createWindow(const GfxMode& mode);
	bool					destroyWindow();

	// Return monitor info and positon in multi monitor setup or false if monitor not found.
	bool					getMonitorByName(const std::string &name, sint32 &x, sint32 &y, uint32 &w, uint32 &h) const;

#if defined(NL_OS_UNIX) && !defined(NL_OS_MAC) && !defined(__EMSCRIPTEN__)
	// The rectangles of the monitors of the X screen, the primary monitor first.
	void					getMonitorRects(std::vector<NLMISC::CRect> &monitors) const;
#endif

	// Brings a position of the window of the driver that is on no monitor back onto the primary monitor
	// (IDriver::keepWindowOnMonitors). Returns true if the position was changed.
	bool					keepWindowPosOnMonitors(sint32 &x, sint32 &y);

	enum EWindowStyle { EWSWindowed, EWSFullscreen };

	void					setWindowSize(uint32 width, uint32 height);

	EWindowStyle			getWindowStyle() const;
	bool					setWindowStyle(EWindowStyle windowStyle);

	// Methods to manage screen resolutions
	bool					restoreScreenMode();
	bool					saveScreenMode();
	bool					setScreenMode(const GfxMode &mode);

	// Test if cursor is in the client area. always true when software cursor is used and window visible
	// (displayed in software when DirectInput is used)
	bool					isSystemCursorInClientArea();

	// Whether the driver may move the system cursor, which is the user's: on Windows only for a window that is
	// activated (setWindowActivation) and in the foreground
	bool					mayMoveSystemCursor();

	// Check if RGBA cursors are supported
	bool					isAlphaBlendedCursorSupported();

	// Update cursor appearance
	void					updateCursor(bool forceRebuild = false);

	// Create default cursors
	void					createCursors();

	// Release all cursors
	void					releaseCursors();

	// Convert a NLMISC::CBitmap to nlCursor
	bool					convertBitmapToCursor(const NLMISC::CBitmap &bitmap, nlCursor &cursor, uint iconWidth, uint iconHeight, uint iconDepth, const NLMISC::CRGBA &col, sint hotSpotX, sint hotSpotY);

	// Return the best cursor size depending on specified width and height
	bool					getBestCursorSize(uint srcWidth, uint srcHeight, uint &dstWidth, uint &dstHeight);

	// build a cursor from src, src should have the same size that the hardware cursor
	// or a assertion is thrown
	nlCursor				buildCursor(const NLMISC::CBitmap &src, NLMISC::CRGBA col, uint8 rot, sint hotSpotX, sint hotSpotY);

	// reset the cursor shape to the system arrow
	void					setSystemArrow();

	bool					setupVertexBuffer(CVertexBuffer& VB);
	// Activate Texture Environnement. Do it with caching.
	bool					activateTexture(uint stage, ITexture *tex);
	// NB: this test _CurrentTexEnv[] and _CurrentTexEnvSpecial[].
	//void					activateTexEnvMode(uint stage, const CMaterial::CTexEnv  &env);
	//void					activateTexEnvColor(uint stage, const CMaterial::CTexEnv  &env);
	// Force Activate Texture Environnement. no caching here. TexEnvSpecial is disabled.
	//void					forceActivateTexEnvMode(uint stage, const CMaterial::CTexEnv  &env);
	//void					activateTexEnvColor(uint stage, NLMISC::CRGBA col);
	
	/*void					forceActivateTexEnvColor(uint stage, NLMISC::CRGBA col)
	{
		static	const float	OO255= 1.0f/255;
		_CurrentTexEnv[stage].ConstantColor= col;
	}*/
/*
	void					forceActivateTexEnvColor(uint stage, const CMaterial::CTexEnv  &env)
	{
		H_AUTO_OGL(CDriverGL3_forceActivateTexEnvColor)
		forceActivateTexEnvColor(stage, env.ConstantColor);
	}*/

	// According to extensions, retrieve GL tex format of the texture.
	GLint					getGlTextureFormat(ITexture& tex, bool &compressed);


	// Clip the wanted rectangle with window. return true if rect is not NULL.
	bool					clipRect(NLMISC::CRect &rect);

	// Copy the frame buffer to a texture
	void					copyFrameBufferToTexture(ITexture *tex,
		                                             uint32 level,
													 uint32 offsetx,
													 uint32 offsety,
													 uint32 x,
													 uint32 y,
													 uint32 width,
													 uint32 height,
													 uint   cubeFace = 0
													);
	// is this texture a rectangle texture ?
	virtual bool			isTextureRectangle(ITexture * tex) const NL_OVERRIDE;

	/// \name Material multipass.
	/**	NB: setupMaterial() must be called before thoses methods.
	 */
	// @{
	/// init multipass for _CurrentMaterial. return number of pass required to render this material.
	 sint			beginMultiPass();
	/// active the ith pass of this material.
	 bool			setupPass(uint pass);
	/// end multipass for this material.
	 void			endMultiPass();
	// @}

	// Sets up a rendering pass from the dynamic material
	bool setupDynMatPass(uint pass);

	/// LastVB for UV setup.
	CVertexBufferInfo		_LastVB;
	CIndexBufferInfo		_LastIB;

	/// \name Indices of the draws
	// A core profile and WebGL 2.0 have no client-side index arrays: glDrawElements reads
	// the indices from a buffer. Every render call gives the indices it draws to the
	// driver's buffers, once for all the passes of its material, and draws from there.
	// @{
	/** Where the driver has a piece of index data.
	 * In stream mode (_StreamMode) it is a range of the index stream, which the stream may
	 * give to other data. In per-buffer mode it is a GL buffer that holds nothing else.
	 * Only useIndices and releaseIndexBlock know which of the two it is.
	 */
	struct CIndexBlock
	{
		CStreamHandleGL3 Handle; // stream mode
		GLuint Buffer; // per-buffer mode; 0 until the first write

		CIndexBlock()
		    : Buffer(0)
		{
		}
	};
	/// What glDrawElements reads the indices of a draw from
	struct CIndexRange
	{
		GLuint Buffer;
		uint32 Offset;

		CIndexRange()
		    : Buffer(0)
		    , Offset(0)
		{
		}
	};
	/// One glDrawElements of a render call that has several
	struct CIndexDraw
	{
		uint32 Offset; // of the indices in the data of the call
		GLsizei Count;
		GLenum Type;
	};
	/// Stream mode: the indices of the draws are written into this stream
	CStreamBufferGL3		_IndexStream;
	/// The indices of the render call that is going on. In per-buffer mode this is the one
	/// buffer that every render call gives new storage with its indices.
	CIndexBlock				_ScratchIndices;
	/// The index table of renderRawQuads, the same for every call: written again only when the driver no longer has it
	CIndexBlock				_QuadIndices;
	/// The quads of a renderRawQuads call that the table does not cover: their indices, and the draws
	std::vector<uint8>		_QuadIndexData;
	std::vector<CIndexDraw>	_QuadDraws;
	/** The one way to get indices to the GPU for the draws of a render call: writes them when
	 * asked to (write) or when the driver no longer has them, and tells where they are.
	 * In stream mode, to call after _IndexStream.nextDraw(), which begins the render call.
	 * \return false when the write failed, which the stream has logged: the render call then draws nothing
	 */
	bool					useIndices(CIndexBlock &block, const void *data, uint32 size, bool write, CIndexRange &range);
	/// Begin a render call that draws count indices of the active index buffer from firstIndex on, and write them
	bool					streamIndices(uint32 firstIndex, uint32 count, CIndexRange &range, GLenum &type);
	/** Where a render call draws count indices of the active index buffer from, firstIndex on:
	 * the GL buffer of the index buffer, when it has one that has the indices as they are,
	 * else a range that they are written to now (streamIndices).
	 * \return false when that write failed: the render call then draws nothing
	 */
	bool					useDrawIndices(uint32 firstIndex, uint32 count, CIndexRange &range, GLenum &type);
	/// glDrawElements with the indices at an offset from a range
	void					drawIndices(GLenum mode, GLsizei count, GLenum type, const CIndexRange &range, uint32 offset = 0);
	/// Delete the GL buffer of a piece of index data, if it has one
	void					releaseIndexBlock(CIndexBlock &block);
	// @}

	/// Sets up the rendering parameters for the normal shader
	void setupNormalMaterial();
	/// Sets up the rendering parameters for the specular shader
	void setupSpecularMaterial();


	/// \name Lightmap.
	// @{
	void			computeLightMapInfos(const CMaterial &mat);
	/// The texture of stage 0 of a LightMap material, or a white one when it has none
	ITexture *lightMapBaseTexture(const CMaterial &mat);
	/// The white texture of lightMapBaseTexture
	NLMISC::CSmartPtr<ITexture> m_WhiteTexture;
	sint			beginLightMapMultiPass();
	void			setupLightMapPass(uint pass);
	void			endLightMapMultiPass();

	/// Temp Variables computed in beginLightMapMultiPass(). Reused in setupLightMapPass().
	uint			_NLightMaps;
	uint			_NLightMapPerPass;
	uint			_NLightMapPass;
	// This array is the LUT from lmapId in [0, _NLightMaps[, to original lightmap id in material.
	std::vector<uint>		_LightMapLUT;

	// @}

	/// \name Water
	// @{
	sint			beginWaterMultiPass();
	void			setupWaterPass(uint pass);
	void			endWaterMultiPass();
	// Water fragment programs: [fog | diffuse<<1 | planar<<2]
	NLMISC::CSmartPtr<CPixelProgram>	_WaterFP[8];
	// Water PP UBO format (bump scale/bias parameters)
	NLMISC::CSmartPtr<CUniformBufferFormat> _WaterUBFormat;
	struct CWaterUBOOffsets {
		sint Bump0ScaleBias;
		sint Bump1ScaleBias;
	} _WaterUBOOffsets;
	NLMISC::CSmartPtr<CUniformBuffer> _WaterUB;
	// @}

	// PPL, PPLNoSpec, Cloud, and Caustics shaders are deprecated and folded to Normal.
	// sint			beginPPLMultiPass();
	// void			setupPPLPass(uint pass);
	// void			endPPLMultiPass();
	// sint			beginPPLNoSpecMultiPass();
	// void			setupPPLNoSpecPass(uint pass);
	// void			endPPLNoSpecMultiPass();
	// void			setupCloudPass();

	typedef NLMISC::CSmartPtr<CTextureCube> TSPTextureCube;
	typedef std::vector<TSPTextureCube> TTexCubeVect;


	/// setup GL arrays, with a vb info.
	void			setupGlArrays(CVertexBufferInfo &vb);

	void			setLightInternal(uint8 num, const CLight& light);
	void			enableLightInternal(uint8 num, bool enable);
	void			setupLightMapDynamicLighting(bool enable);
	void			disableAllLights();


	/// \name Vertex Buffer
	// @{
	CPtrSet<IVertexBufferGL3>		_VertexBufferGLSet;
	friend class					CVertexBufferGL3;
	friend class					CVertexBufferAMDPinned;
	friend class					CVertexBufferStreamGL3;
	friend class					CVBDrvInfosGL3;
	friend class					CIBDrvInfosGL3;

	// Stream mode: the vertices of the SmallStream and FullStream vertex buffers are in ranges of this stream
	CStreamBufferGL3				_VertexStream;

	// The VertexBufferHardGL activated.
	IVertexBufferGL3					*_CurrentVertexBufferGL;
	GLenum							vertexBufferUsageGL3(CVertexBuffer::TBufferUsage usage);

	// Handle lost buffers
	void							updateLostBuffers();
	std::list<CVertexBufferGL3 *>	_LostVBList;
	// @}


	/// \name Profiling
	// @{
	CPrimitiveProfile									_PrimitiveProfileIn;
	CPrimitiveProfile									_PrimitiveProfileOut;
	uint32												_AllocatedTextureMemory;
	uint32												_NbSetupMaterialCall;
	uint32												_NbSetupModelMatrixCall;
	// clang-format off
	uint32												m_NbSetupLightCall;
	// clang-format on
	bool												_SumTextureMemoryUsed;
	std::set<CTextureDrvInfosGL3*>						_TextureUsed;
	uint							computeMipMapMemoryUsage(uint w, uint h, GLint glfmt) const;

	// VBHard Lock Profiling
	struct	CVBHardProfile
	{
		NLMISC::CRefPtr<CVertexBuffer>			VBHard;
		NLMISC::TTicks							AccumTime;
		// true if the VBHard was not always the same for the same chronogical place.
		bool									Change;
		CVBHardProfile()
		{
			AccumTime= 0;
			Change= false;
		}
	};
	// The Profiles in chronogical order.
	bool												_VBHardProfiling;
	std::vector<CVBHardProfile>							_VBHardProfiles;
	uint												_CurVBHardLockCount;
	uint												_NumVBHardProfileFrame;
	void							appendVBHardLockProfile(NLMISC::TTicks time, CVertexBuffer *vb);

	// @}

	public:

	bool			isVertexProgramSupported() const{ return true; }

	bool			isVertexProgramEmulated() const NL_OVERRIDE { return false; }

	bool			supportBuiltinUBO() const NL_OVERRIDE { return true; }

	bool			supportVertexProgram(CVertexProgram::TProfile profile) const NL_OVERRIDE;

	bool			compileVertexProgram(CVertexProgram *program) NL_OVERRIDE;
	bool			compileVertexProgram(CVertexProgram *program, bool driver);
	bool			compileInsertVertexProgram(CVertexProgram *program);
	/// The GLSL of the nelvp source of a program: a source of the driver, not added to the program (see
	/// compileVertexProgram); null when it cannot be made
	IProgram::CSource *convertNelvpToGLSL(const CVertexProgram *program, bool linked, bool clip);
	CUniformBuffer	*getNelvpUB(TProgram program) const;
	void			flushNelvpUserVP();

	bool			activeVertexProgram(CVertexProgram *program) NL_OVERRIDE;
	bool			activeVertexProgram(CVertexProgram *program, bool driver);

	bool			supportPixelProgram(CPixelProgram::TProfile profile) const NL_OVERRIDE;

	bool			compilePixelProgram(CPixelProgram *program) NL_OVERRIDE;

	bool			activePixelProgram(CPixelProgram *program) NL_OVERRIDE;
	bool			activePixelProgram(CPixelProgram *program, bool driver);

	bool			supportGeometryProgram(CGeometryProgram::TProfile profile) const NL_OVERRIDE { return false; }

	bool			compileGeometryProgram(CGeometryProgram *program) NL_OVERRIDE { return false; }

	bool			activeGeometryProgram(CGeometryProgram *program) NL_OVERRIDE { return false; }

	uint32			getProgramId(TProgram program) const;
	IProgram*		getProgram(TProgram program) const;

	int				getUniformLocation(TProgram program, const char *name);
	void			setUniform1f(TProgram program, uint index, float f0) NL_OVERRIDE;
	void			setUniform2f(TProgram program, uint index, float f0, float f1) NL_OVERRIDE;
	void			setUniform3f(TProgram program, uint index, float f0, float f1, float f2) NL_OVERRIDE;
	void			setUniform4f(TProgram program, uint index, float f0, float f1, float f2, float f3) NL_OVERRIDE;
	void			setUniform1i(TProgram program, uint index, sint32 i0) NL_OVERRIDE;
	void			setUniform2i(TProgram program, uint index, sint32 i0, sint32 i1) NL_OVERRIDE;
	void			setUniform3i(TProgram program, uint index, sint32 i0, sint32 i1, sint32 i2) NL_OVERRIDE;
	void			setUniform4i(TProgram program, uint index, sint32 i0, sint32 i1, sint32 i2, sint32 i3) NL_OVERRIDE;
	void			setUniform1ui(TProgram program, uint index, uint32 ui0) NL_OVERRIDE;
	void			setUniform2ui(TProgram program, uint index, uint32 ui0, uint32 ui1) NL_OVERRIDE;
	void			setUniform3ui(TProgram program, uint index, uint32 ui0, uint32 ui1, uint32 ui2) NL_OVERRIDE;
	void			setUniform4ui(TProgram program, uint index, uint32 ui0, uint32 ui1, uint32 ui2, uint32 ui3) NL_OVERRIDE;
	void			setUniform3f(TProgram program, uint index, const NLMISC::CVector& v) NL_OVERRIDE;
	void			setUniform4f(TProgram program, uint index, const NLMISC::CVector& v, float f3) NL_OVERRIDE;
	void			setUniform4f(TProgram program, uint index, const NLMISC::CRGBAF& rgba) NL_OVERRIDE;
	void			setUniform3x3f(TProgram program, uint index, const float *src);
	void			setUniform4x4f(TProgram program, uint index, const NLMISC::CMatrix& m) NL_OVERRIDE;
	void			setUniform4x4f(TProgram program, uint index, const float *src);
	void			setUniform4fv(TProgram program, uint index, size_t num, const float *src) NL_OVERRIDE;
	void			setUniform4iv(TProgram program, uint index, size_t num, const sint32 *src) NL_OVERRIDE;
	void			setUniform4uiv(TProgram program, uint index, size_t num, const uint32 *src) NL_OVERRIDE;

	void			setUniformMatrix(TProgram program, uint index, TMatrix matrix, TTransform transform) NL_OVERRIDE;
	void			setUniformFog(TProgram program, uint index) NL_OVERRIDE;

	bool			isUniformProgramState() NL_OVERRIDE { return true; }

	virtual bool	bindUniformBuffer(TUBBinding binding, CUniformBuffer *ub) NL_OVERRIDE;

	// Double-sided vertex color is not supported. No engine code uses it; D3D never supported it either.
	void			enableVertexProgramDoubleSidedColor(bool doubleSided) NL_OVERRIDE {}
	bool		    supportVertexProgramDoubleSidedColor() const NL_OVERRIDE { return false; }

	virtual	bool			supportMADOperator() const NL_OVERRIDE;
	virtual	bool			supportLargeUBOArrays() const NL_OVERRIDE;


	/// \fallback for material shaders
	// @{
		/// test whether the given shader is supported, and gives back a supported shader
		CMaterial::TShader	getSupportedShader(CMaterial::TShader shader);
	// @}

	bool			isVertexProgramEnabled () const
	{
		return true;
	}

	private:

	bool							_ForceDXTCCompression;
	/// Divisor for textureResize (power).
	uint							_ForceTextureResizePower;

	// user texture matrix
	// Texture matrices are now read directly from the material in setupNormalPass.
	// NLMISC::CMatrix		_UserTexMat[IDRV_MAT_MAXTEXTURES];
	// uint				_UserTexMatEnabled;

	// Static const
	static const uint NumCoordinatesType[CVertexBuffer::NumType];
	static const uint GLType[CVertexBuffer::NumType];
	static const uint GLVertexAttribIndex[CVertexBuffer::NumValue];
	static const bool GLTypeIsIntegral[CVertexBuffer::NumType];
	static const uint GLMatrix[IDriver::NumMatrix];
	static const uint GLTransform[IDriver::NumTransform];

	// Caustics shader is deprecated and will not be supported in the GL3 driver.


private:
	/// Compiles the source of the program of the profile this context takes, or generated: a source the driver made from
	/// one of the program's, which it compiles in its place and which is not one of the program's sources
	bool compileProgram(IProgram *program, GLenum shaderType,
	    IProgram::TProfile linkedProfile, IProgram::TProfile ssoProfile,
	    const char *stageName, IProgram::CSource *generated = nullptr);
	bool initProgramPipeline();

	uint32 ppoId;
	
	NLMISC::CRefPtr<CVertexProgram> m_UserVertexProgram;
	NLMISC::CRefPtr<CGeometryProgram> m_UserGeometryProgram;
	NLMISC::CRefPtr<CPixelProgram> m_UserPixelProgram;

	// Material programs: set by material pass (water, etc.), lower priority than user programs
	NLMISC::CRefPtr<CVertexProgram> m_MaterialVertexProgram;
	NLMISC::CRefPtr<CPixelProgram> m_MaterialPixelProgram;

	NLMISC::CRefPtr<CVertexProgram> m_DriverVertexProgram;
	NLMISC::CRefPtr<CGeometryProgram> m_DriverGeometryProgram;
	NLMISC::CRefPtr<CPixelProgram> m_DriverPixelProgram;
	NLMISC::CRefPtr<CShaderProgram> m_DriverShaderProgram; // Combined linked VP+PP program (non-SSO path)

	friend class CPPBuiltin;
	CHashSet<CPPBuiltin, CPPBuiltinHashTraits> m_PPBuiltinCache;
	CHashSet<CVPBuiltin, CVPBuiltinHashTraits> m_VPBuiltinCache;
	CVPBuiltin m_VPBuiltinCurrent;
	bool m_VPBuiltinTouched;

	// Megashader support:
	// m_MegaVP[linked][fogOrPpl][hwClip][tableUBO][cameraUBO][objectUBO][materialUBO]
	// m_MegaPP[linked][fogOrPpl][cube][specular][ppClip][tableUBO][cameraUBO][objectUBO][materialUBO]
	//   linked: 0=separable SSO programs; 1=single-stage linked programs (for combining into VP+PP pairs)
	//   fogOrPpl: 0=no ecPos/fog/PPL (UI/sky); 1=has ecPos, fog+PPL runtime-gated
	//   ppClip: 0=no PP clip; 1=PP-based clip plane discard (implies fogOrPpl=1)
	//   tableUBO: 0=non-table lights; 1=light table UBO
	//   cube: see MegaCubeVariants
	bool m_BuildUnusedPrograms;
	bool m_PPClipPlanes;            // Use PP-based clip plane discard instead of native gl_ClipDistance
	bool m_LinkedMegaShaders;       // Use linked VP+PP programs instead of SSO for mega path
	// Desktop: the linked programs are compiled as GLSL 3.30, from their OpenGL ES 3.00 text (see setupDisplay)
	bool m_LinkedDesktopGLSL;
	bool m_SupportSSO;              // Support separable shader objects
	// bool m_SupportNonUBOs;          // Support programs with non-ubo uniforms // TODO
	bool m_UseMegaShaders;          // Select mega VP/PP variants (false = per-material compiled shaders)
	bool m_UseMegaLightTableUBO;    // Select mega VP/PP variants with light table UBO
	bool m_UseMegaCameraUBO;        // Select mega VP/PP variants with camera state UBO
	bool m_UseMegaObjectUBO;        // Select mega VP/PP variants with per-object UBO (implies table+camera)
	bool m_UseMegaMaterialUBO;      // Select mega VP/PP variants with per-material UBO
	bool m_PPOBound;                // Track whether PPO is currently bound (vs linked program via glUseProgram)
	// The combined programs of the display, which it releases (releaseCombinedPrograms)
	NLMISC::CSmartPtr<CVertexProgram> m_MegaVP[2][2][2][2][2][2][2];
	NLMISC::CSmartPtr<CPixelProgram> m_MegaPP[2][2][MegaCubeVariants][2][2][2][2][2][2];

	// Linked mega shader programs (combined VP+PP, always UBO-backed)
	// m_MegaLinked[fogOrPpl][hwClip][cube][specular][ppClip]
	NLMISC::CSmartPtr<CShaderProgram> m_MegaLinked[2][2][MegaCubeVariants][2][2];

	// User VP/PP linked program helpers
	CShaderProgram *linkPrograms(
		IProgram *vpProg, const CProgramFeatures &vpFeatures,
		IProgram *ppProg, const CProgramFeatures &ppFeatures);
	bool setupUserLinkedPrograms(CVertexProgram *vpProg, CPixelProgram *ppProg);
	/// Why setupUserLinkedPrograms() could not link the programs of the draw (setupBuiltinPrograms says it)
	std::string m_UnlinkedReason;
	/** Says once, for each pair of programs, that they are not linked and why: drawn as separable programs, or
	 * not drawn, when one of them has no separable form (notSeparable names it) */
	void warnUnlinked(CVertexProgram *vpProg, CPixelProgram *ppProg, const char *notSeparable);
	/// Whether the program can be a stage of the program pipeline
	static bool isSeparableProgram(IProgram *program);
	/** The program made of the separable sources of a program of a linked profile, compiled once, for the draws in
	 * which the program cannot be linked with its partner; null when it has none, or when one of them has
	 * uniforms outside the uniform blocks, which are set on the program of the linked profile (why says it) */
	IProgram *separableVariant(IProgram *program, bool vertex, const char *&why);
	/// Makes the program a stage of the pipeline for the draw, as the driver's own (the program of the user stays)
	void useSeparableStage(IProgram *program, bool vertex);
	/// The pairs of programs that warnUnlinked() spoke of, by their driver infos (or the programs, before they have any)
	typedef std::pair<const void *, const void *> TProgramPair;
	std::set<TProgramPair> m_UnlinkedWarned;

public:
	/** A program is destroyed: its pairs are forgotten, the warnings of warnUnlinked() and the linked programs that
	 * other programs keep for it (a new program may get its address) */
	void forgetProgram(CProgramDrvInfosGL3 *drvInfo);
	/** The objects of the context that the info of a program made go with it: its program object, and the shader that
	 * a single-stage program of a linked profile keeps attached (0 for none). A program in use is used no more, for its
	 * object to go now and the state cache to say what GL has */
	void deleteProgramObjects(GLuint program, GLuint stageShader);

private:
	/** The program the parameters of a stage are set on (getProgramId): false when no program of the stage is active, a
	 * program the driver refused among them, and nothing is set then */
	bool uniformProgramId(TProgram program, uint32 &id) const;
	// Logs the info log of a program that failed to compile or link, and keeps its first lines in m_LastProgramError
	void noteProgramError(const std::string &what, const std::string &infoLog);
	// The compiler's or linker's text of the last program that failed (see noteProgramError)
	std::string m_LastProgramError;
	// What failed in the combined programs this context needs, with the compiler's text (see setupDisplay)
	std::string m_CombinedProgramError;
	// The name of the combined program that failed
	std::string m_CombinedProgramName;
	// What a display chooses for itself is chosen again for each display (setupDisplay)
	void initDisplayChoices();
	// What the context of the display is, for the report of the driver (IDriver::getDriverReport): its names, its
	// limits and its extensions
	void recordContextForReport();
	// The combined programs go with the display that built them (release, initDisplayChoices)
	void releaseCombinedPrograms();
	// The combined programs the display holds (getProgramStats)
	uint32 countCombinedPrograms() const;
	// The warning of setupDisplay when a combined program this context needs cannot be built and the context
	// draws otherwise
	std::string describeCombinedProgramError(const char *kind, const char *consequence);
	// The error of setupDisplay when a combined program this context needs cannot be built and the context has
	// nothing else to draw with
	void refuseDisplayForCombinedProgram(const char *kind);
	// The error of setupDisplay when the context is not one the driver can draw with (below OpenGL 3.3, without
	// functions of its core profile), or when there is none
	void refuseDisplayForContext();
	/// Says once for each variant that a draw selected a separable combined program that is not there, and failed
	void warnMissingMegaProgram(const std::string &variant);
	/// The variants warnMissingMegaProgram() spoke of, for this display
	std::set<std::string> m_MissingMegaWarned;

	// Diagnostics (IDriver::TDiagnostic bits, see setDiagnostics) and what the draws were drawn with
	uint32 m_Diagnostics;
	CProgramStats m_ProgramStats;
	/// The debug messages of the context go into the log (IDriver::DiagnosticDebugOutput)
	void enableDebugOutput();

	/// What the compiler of the graphics API is asked for
	enum TProgramBuild
	{
		/// A shader text is compiled: a stage of a linked profile, a separable program (which the context compiles
		/// and links in one call), or the shader of supportESShaderClipDistance
		ProgramBuildCompile,
		/// A stage of a linked profile is linked by itself: a desktop context reads its uniforms from that
		ProgramBuildStageLink,
		/// A vertex and a pixel stage are linked into one program
		ProgramBuildPairLink,
		ProgramBuildCount
	};
	/** The compiles and links of the display, counted and timed up to the status the graphics API gives of each (a
	 * timer read before and after: always on), and the slowest of them. A line of the log gives them at the first
	 * buffer swap of the display (logProgramBuildSummary): what was built from the setup of the display to its
	 * first frame. A program first needed later, for a material that comes into view, is counted on but said by
	 * no line. */
	uint32 m_ProgramBuilds[ProgramBuildCount];
	NLMISC::TTicks m_ProgramBuildTicks[ProgramBuildCount];
	NLMISC::TTicks m_SlowestProgramBuildTicks;
	/// What the slowest was, as the line of the log says it
	std::string m_SlowestProgramBuild;
	/// When the setup of the display began
	NLMISC::TTicks m_DisplaySetupTicks;
	bool m_ProgramBuildSummaryLogged;
	/// Each display counts its own
	void resetProgramBuilds();
	/// Counts a compile or a link that began at start and has its status now, and returns the time it took; partner
	/// is the pixel stage of a pair
	NLMISC::TTicks noteProgramBuild(TProgramBuild build, NLMISC::TTicks start, const char *stageName, const std::string &name, const std::string *partner = nullptr);
	/// The line of the log, once for a display (swapBuffers)
	void logProgramBuildSummary();

	// Whether the currently active VP outputs specularColor at VaryingLocationSpecularColor
	bool m_VPSpecularOutput;

	// Whether the currently active VP outputs world-space normal at VaryingLocationNormal
	bool m_VPNormalOutput;

	// Whether the currently active VP outputs world-space position at VaryingLocationEcPos
	bool m_VPWorldSpacePositionOutput;

	// Whether the currently active VP supports PPL
	bool m_ProgramSupportsPPL;

	// Per-program UBO usage flags (indexed by IDriver::TProgram)
	static const uint NumTProgram = IDriver::ProgramNb;
	bool m_ProgramNoUniforms[NumTProgram];        // Program has no uniforms or UBOs — skip all setup
	bool m_ProgramNoBuiltinUniforms[NumTProgram]; // Program has no driver-set uniforms/UBOs — skip builtin setup
	bool m_ProgramOnlyUBOs[NumTProgram];          // Program has only UBOs, no individual uniforms
	bool m_ProgramUsesLightTableUBO[NumTProgram]; // Program reads from NlLightTable UBO
	bool m_ProgramUsesCameraUBO[NumTProgram];     // Program reads camera/fog/clip from NlCamera UBO
	bool m_ProgramUsesObjectUBO[NumTProgram];     // Program reads from NlModel UBO
	bool m_ProgramUsesMaterialUBO[NumTProgram];   // Program reads from NlMaterial UBO
	CUniformBuffer *m_NelvpActiveUB;              // Non-null when active VP is nelvp-converted

	/** How the driver gets the data that changes with the draws to the GPU, chosen once
	 * when the display is set up.
	 * Stream mode (true): the context has buffer storage with a persistent mapping. The
	 * data is written into stream buffers (CStreamBufferGL3) and drawn from ranges of them.
	 * Per-buffer mode (false): every owner of such data has a GL buffer of its own, which
	 * gets new storage with the data for every write.
	 * The code that uses the data does not know the mode: it goes through one function per
	 * kind of data (useUniformBlock, useIndices), or gets the object that does it for its
	 * mode (createVertexBufferGL).
	 */
	bool _StreamMode;

	// The log has the line about storage that stays mapped that a vertex buffer could not get
	// (see CVertexBufferGL3). Once for as long as the display lasts.
	bool _VertexStorageFailureWarned;

	// Stream mode: the uniform blocks are written into this stream, and bound as ranges of its buffers
	CStreamBufferGL3 _UniformStream;
	/** The one way to use a uniform block: writes the data when asked to (write) or when
	 * the driver no longer has it, and binds it to the binding point.
	 * size bytes of data are written, allocSize bytes are reserved and bound: the size
	 * of the block as the shader declares it, never less.
	 * In stream mode the block is a range of the uniform stream, which is asked whether it
	 * still holds it, and told that the current frame uses it.
	 * \return true when the data has been written
	 */
	bool useUniformBlock(GLuint binding, CUniformBlockGL3 &block, const void *data, uint32 size, uint32 allocSize, bool write);
	/// True when useUniformBlock is going to write the block whatever it is asked: the driver does not have its data
	bool isUniformBlockStale(const CUniformBlockGL3 &block) const;

public:
	/// For the owner of a uniform block that goes away: deletes the GL buffer of the block, if it has one
	void releaseUniformBlock(CUniformBlockGL3 &block);

private:
	// Per-Object UBO (runtime state of currently bound program)
	CUniformBlockGL3 _ObjectUBOBlock; // Where the driver has the last block
	CObjectUBOData _ObjectUBOWritten; // The data that _ObjectUBOBlock holds
	// GLuint  _OverrideMaterialUBOId; // Global buffer for per-pass material overrides (lightmap) — replaced by per-material UBO slots
	void    uploadObjectUBO();
	void    uploadMaterialUBO();

	// User UBO bindings (deferred upload — flushed in setupUniforms)
	// What is at each GL binding point is known by _DriverGLStates
	NLMISC::CRefPtr<CUniformBuffer> _BoundUserUB[UBBindingCount]; // NULL = unbound, auto-nullifies on deletion
	void    flushUserUBOs();

#if NL3D_GL3_STREAM_STATS
	// Counts since the last log line
	struct CStreamStats
	{
		uint32 Frames;
		uint32 ObjectWritten; // Object blocks written
		uint32 ObjectSkipped; // Object blocks that were the same as the one before
		uint32 MaterialWritten; // Material slots written
		// Stream mode: the writes of each kind of uniform block, and the bytes that were
		// reserved for them (the size of the block; the stream adds what the alignment takes)
		enum TBlockKind
		{
			BlockCamera = 0,
			BlockLightTable,
			BlockUserLights,
			BlockLightMapLight,
			BlockObject,
			BlockMaterial,
			BlockUser,
			BlockKindCount
		};
		uint32 BlockWrites[BlockKindCount];
		uint64 BlockReserved[BlockKindCount];
		uint32 LightTableAppends; // Stream mode: times that entries were added to the light table where it is
		uint64 LightTableAppendBytes; // Bytes of those entries
		uint32 BufferWrites; // Per-buffer mode: uniform blocks written, each to its GL buffer
		uint64 BufferBytes; // Per-buffer mode: bytes of those writes
		uint32 IndexBufferWrites; // Per-buffer mode: writes of indices to a GL buffer
		uint64 IndexBufferBytes; // Per-buffer mode: bytes of those writes
		uint32 IndexObjectDraws; // Render calls that drew from the GL buffer of their index buffer
		uint32 IndexStreamDraws; // Render calls that had the indices of their index buffer written for them
		uint64 IndexStreamDrawBytes; // Bytes of those indices
		uint32 IndexObjectUploads; // Times that an index buffer gave its GL buffer its indices
		uint64 IndexObjectUploadBytes; // Bytes of those
		uint32 ShadowUploads; // Times that a vertex buffer with a shadow copy gave its GL buffer vertices
		uint64 ShadowUploadBytes; // Bytes of those
		uint32 VertexLocksMapped[CVertexBuffer::UsageCount]; // Locks of a vertex buffer that mapped its GL buffer, by the usage of the vertex buffer
		uint32 VertexLocksPersistent; // Locks of a vertex buffer whose storage stays mapped: no GL call
		uint32 VertexRingAdds; // Buffers added to the rings of such vertex buffers
		uint32 VertexRingDiscards; // Times that a buffer of such a ring got new storage, the ring being at its limit
		uint32 TextureWholeUploads; // Textures that setupTextureEx gave to GL as a whole
		uint64 TextureWholeBytes; // Bytes of their pixels, all mipmaps (none for a texture that only got its storage)
		uint32 TexturePartUploads; // Textures of which setupTextureEx gave rectangles to GL
		uint32 TexturePartRects; // Those rectangles, one for each mipmap they were given for
		uint64 TexturePartBytes; // Bytes of their pixels
		uint32 TexturePartStreamRects; // Of those rectangles, the ones that GL read from the pixel stream
		uint32 TexturePartRefusedRects; // And the ones that were for the pixel stream and went through the mapped buffer: more bytes than a chunk, or the stream had no storage
		uint32 TextureDirectUploads; // Calls of uploadTexture that gave pixels to GL
		uint64 TextureDirectBytes; // Bytes of those
		NLMISC::TTime LastTime;
	} _StreamStats;
	// The uploads of textures since the last log line, by the name the log gives them
	struct CTextureUploadStats
	{
		uint32 Uploads; // Times that pixels of a texture of the name were given to GL: once for a whole texture, once for the rectangles of one setup, once per uploadTexture
		uint64 Bytes; // Bytes of those pixels
		std::set<const ITexture *> Textures; // The textures of the name
		CTextureUploadStats()
		    : Uploads(0)
		    , Bytes(0)
		{
		}
	};
	std::map<std::string, CTextureUploadStats> _TextureUploadStats;
	/// Count an upload of a texture under its name: the share name of a texture that is shared, else its class and size
	void countTextureUpload(ITexture &tex, uint64 bytes);
	void displayStreamStats();
#endif

	// Lightmap object UBO override (staged by setupLightMapPass, read by setupBuiltinPrograms in setupPass)
	// Material-level fields (diffuse, specular, lightmapscale, constants) moved to per-material UBO slots.
	struct CLightMapUBOOverride
	{
		bool  Active;
		float SelfIllumination[4];
		bool  ZeroLightFactors;       // Zero all light factors (pass > 0)
		// float MaterialDiffuse[4];  // Now in matDrv->MaterialUBO[slot]
		// float MaterialSpecular[4]; // Now in matDrv->MaterialUBO[slot]
		// float LightMapScale;       // Now in matDrv->MaterialUBO[slot]
		// float Constants[IDRV_MAT_MAXTEXTURES][4]; // Now in matDrv->MaterialUBO[slot]
	} _LightMapUBOOverride;

	// EMBM support
	void	initEMBM();
	float	_EMBMMatrix[IDRV_MAT_MAXTEXTURES][4];



	bool				_PolygonSmooth;

	/// \Render to texture
	// @{
	CSmartPtr<ITexture>		_TextureTarget;
	uint32					_TextureTargetLevel;
	uint32					_TextureTargetX;
	uint32					_TextureTargetY;
	uint32					_TextureTargetWidth;
	uint32					_TextureTargetHeight;
	bool					_TextureTargetUpload;
	uint					_TextureTargetCubeFace;
	// @}
	// misc
public:
	friend class COcclusionQueryGL3;
	static GLenum NLCubeFaceToGLCubeFace[6];
	static CMaterial::CTexEnv	_TexEnvReplace;
	// occlusion query
	TOcclusionQueryList			_OcclusionQueryList;
	COcclusionQueryGL3			*_CurrentOcclusionQuery;
protected:
	// is the window active ,
	bool					_WndActive;
	uint64					_SwapBufferCounter;
private:
	uint64					_SwapBufferInFlight;
	GLsync					_SwapBufferSync[NL3D_GL3_FRAME_QUEUE_MAX];
	// The buffer that the pixels of a rectangle of a texture go through where they do not go
	// through _PixelStream: it gets new storage and is mapped for each rectangle
	GLuint					_PixelUploadPBO;
	// Stream mode, with NL3D_GL3_TEXTURE_UPLOAD_STREAM: the pixels of the rectangles of the
	// textures that are updated in part are written into this stream (see setupTextureEx)
	CStreamBufferGL3		_PixelStream;
public:
	void incrementResetCounter() { ++_ResetCounter; }
	bool isWndActive() const { return _WndActive; }
	const IVertexBufferGL3	*getCurrentVertexBufferHard() const { return _CurrentVertexBufferGL; }
	// For debug : dump list of mapped buffers
	#ifdef NL_DEBUG
		void dumpMappedBuffers();
	#endif

	emptyProc ExitFunc;
private:
	/** Bind a texture at stage 0 for the good texture mode(2d or cube)
	  * Parameters / part of the texture are ready to be changed in the gl after that
	  * _CurrentTexture & _CurrentTextureInfoGL are not modified !
	  */
	inline void bindTextureWithMode(ITexture &tex);
	/** Force to set clamp & wrap mode for the given texture
	  * Setup is done for texture currently bind to the gl, so calling bindTextureWithMode is necessary
	  */
	inline void setupTextureBasicParameters(ITexture &tex);

};


class CProgramDrvInfosGL3 : public IProgramDrvInfos
{
public:
	CProgramDrvInfosGL3(CDriverGL3 *drv, ItGPUPrgDrvInfoPtrList it);
	~CProgramDrvInfosGL3() NL_OVERRIDE;
	// The driver the program is compiled for: it forgets the pairs of the program when the program goes
	CDriverGL3 *m_Owner;
	// The destructor runs: the driver passes the info by when it walks its infos (CDriverGL3::forgetProgram)
	bool m_Destroying;
	uint getUniformIndex(const char *name) const NL_OVERRIDE;
	GLuint getProgramId() const { return programId; }
	void setProgramId(GLuint id) { programId = id; }

	// Cached UBO block indices (resolved once at compile time, GL_INVALID_INDEX if not present)
	GLuint getLightTableBlockIndex() const { return lightTableBlockIndex; }
	void setLightTableBlockIndex(GLuint idx) { lightTableBlockIndex = idx; }
	GLuint getCameraBlockIndex() const { return cameraBlockIndex; }
	void setCameraBlockIndex(GLuint idx) { cameraBlockIndex = idx; }
	GLuint getObjectBlockIndex() const { return objectBlockIndex; }
	void setObjectBlockIndex(GLuint idx) { objectBlockIndex = idx; }
	GLuint getMaterialBlockIndex() const { return materialBlockIndex; }
	void setMaterialBlockIndex(GLuint idx) { materialBlockIndex = idx; }

#if NL3D_GL3_STATE_CHECKS
	// For CDriverGL3::checkUniformBlocksCovered
	bool HasUserBlock; // The program has at least one of the user uniform blocks of its source
	uint BlockCheckWarned; // One bit per uniform block that the check has reported for this program
#endif

	// Linked program cache for user VP + mega PP combinations
	// Indexed by [fogOrPpl][cube][specular][clip] (clip = hwClip|ppClip,
	// mutually exclusive by m_PPClipPlanes — the pass-level clip toggle)
	NLMISC::CSmartPtr<CShaderProgram> LinkedVPMegaPP[2][MegaCubeVariants][2][2];
	// The combinations of the caches that did not link: they are not linked again for each draw
	bool m_LinkedVPMegaPPFailed[2][MegaCubeVariants][2][2];

	// Linked program cache for mega VP + user PP combinations
	// Indexed by [fogOrPpl][hwClip]
	NLMISC::CSmartPtr<CShaderProgram> LinkedMegaVPPP[2][2];
	bool m_LinkedMegaVPPPFailed[2][2];

	// Linked program cache for user VP + user PP combinations
	// Keyed by the other program's drvinfo pointer, indexed by clip; null for a pair that did not link. The entries
	// of a program go with it (CDriverGL3::forgetProgram)
	std::map<CProgramDrvInfosGL3*, NLMISC::CSmartPtr<CShaderProgram> > LinkedUserVPPP[2];

	// nelvp-converted program state
	bool isNelvpConverted;                                // True if this VP was converted from nelvp
	NLMISC::CSmartPtr<CUniformBuffer> NelvpConstantUB;   // UBO for nelvp constant registers (96 + 4 modelView)
	std::map<std::string, uint> NelvpParamIndices;        // ParamIndices from nelvp source (name → register index)
	// Clip variant (native clip mode only): the same conversion with the
	// gl_ClipDistance epilogue, substituted per pass when clip planes are
	// enabled — a compiled split like the mega VP hwClip axis, so the base
	// program carries no clip cost in ordinary passes. Shares the outer
	// program's NelvpConstantUB (this variant's own drvinfo has none).
	NLMISC::CSmartPtr<CVertexProgram> NelvpClipVP;

	// The program made of the separable sources of a program of a linked profile, for the draws in which it cannot
	// be linked (CDriverGL3::separableVariant); tried once
	NLMISC::CSmartPtr<IProgram> m_SeparableVariant;
	bool m_SeparableVariantTried;

	// The program object was made with glCreateShaderProgramv (GL_PROGRAM_SEPARABLE) and can be a stage of the
	// pipeline; a single-stage program of a linked profile cannot (only the programs linked from it are used)
	bool isSeparable;
	// The shader a single-stage program of a linked profile keeps attached, for the programs linked from it; 0 for
	// another program. It goes with the info, as the program object
	GLuint m_StageShader;

	// VP insert program state (glsl3vi profile)
	bool isInsertProgram;                                 // True if this VP is a VP insert
	std::string InsertSource;                             // Cached insert GLSL text
	// Compiled mega VP variants with this insert spliced in
	// [linked][fogOrPpl][hwClip] — always all-UBO dimensions
	NLMISC::CSmartPtr<CVertexProgram> InsertMegaVP[2][2][2];
	// Linked combos: insert mega VP + mega PP
	// [fogOrPpl][cube][specular][ppClip]
	NLMISC::CSmartPtr<CShaderProgram> InsertLinkedVPMegaPP[2][MegaCubeVariants][2][2];
	bool m_InsertLinkedVPMegaPPFailed[2][MegaCubeVariants][2][2];

private:
	GLuint programId;
	GLuint lightTableBlockIndex;
	GLuint cameraBlockIndex;
	GLuint objectBlockIndex;
	GLuint materialBlockIndex;

	// Lets go of the linked programs and the variants that the info holds (see the destructor)
	void releaseHeldPrograms();
};

/*
class CProgramDrvInfosGL3 : public IProgramDrvInfos
{
public:
	CProgramDrvInfosGL3(CDriverGL3 *drv, ItGPUPrgDrvInfoPtrList it);
	~CProgramDrvInfosGL3();
	uint getUniformIndex(const char *name) const;
	uint getProgramId() const{ return programId; }
	void setProgramId(uint id) { programId = id; }

private:
	uint programId;
};

class CProgramDrvInfosGL3 : public IProgramDrvInfos
{
public:
	CProgramDrvInfosGL3(CDriverGL3 *drv, ItGPUPrgDrvInfoPtrList it);
	~CProgramDrvInfosGL3();
	uint getUniformIndex(const char *name) const;
	uint getProgramId() const{ return programId; }
	void setProgramId(uint id) { programId = id; }

private:
	uint programId;

};
*/

} // NLDRIVERGL3
} // NL3D

#endif // NL_DRIVER_OPENGL3_H
