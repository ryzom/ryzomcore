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
#include "nel/3d/texture_cube.h"
#include "nel/3d/texture_offscreen.h"
#include "nel/misc/rect.h"
#include "nel/misc/file.h" // temp

// Define this to force nearest filter (debug)
// #define NEL_FORCE_NEAREST

using	namespace NLMISC;
using	namespace std;


//#define NEL_DUMP_UPLOAD_TIME


#ifdef NEL_DUMP_UPLOAD_TIME
	#define NEL_MEASURE_UPLOAD_TIME_START NLMISC::TTicks startTick = CTime::getPerformanceTime();
	#define NEL_MEASURE_UPLOAD_TIME_END NLMISC::TTicks endTick = CTime::getPerformanceTime(); \
		nlinfo("3D: upload time = %.2f ms", (float) (1000 * (CTime::ticksToSecond(endTick) - CTime::ticksToSecond(startTick))));
#else
	#define NEL_MEASURE_UPLOAD_TIME_START
	#define NEL_MEASURE_UPLOAD_TIME_END
#endif

namespace NL3D {
namespace NLDRIVERGL3 {

// ***************************************************************************
CTextureDrvInfosGL3::CTextureDrvInfosGL3(IDriver *drv, ItTexDrvInfoPtrMap it, CDriverGL3 *drvGl, bool isRectangleTexture) : ITextureDrvInfos(drv, it)
{
	H_AUTO_OGL(CTextureDrvInfosGL3_CTextureDrvInfosGL3)
	//nldebug("3D: CTextureDrvInfosGL3::ctor()");
	// The id is auto created here.
	glGenTextures(1,&ID);

	Compressed = false;
	MipMap = false;
	TextureMemory = 0;

	// Nb: at Driver dtor, all tex infos are deleted, so _Driver is always valid.
	_Driver= drvGl;

	TextureMode = isRectangleTexture?GL_TEXTURE_RECTANGLE:GL_TEXTURE_2D;
	SwizzleFormat = ITexture::Auto;

	FBOId = 0;

	InitFBO = false;
	AttachDepthStencil = true;
}
// ***************************************************************************
CTextureDrvInfosGL3::~CTextureDrvInfosGL3()
{
	H_AUTO_OGL(CTextureDrvInfosGL3_CTextureDrvInfosGLDtor)
	CDriverGL3::CContextScope scope(*_Driver);
	// The id is auto deleted here. GL takes the texture out of the units it is bound to, the state cache follows.
	_Driver->_DriverGLStates.textureDeleted(ID);
	glDeleteTextures(1,&ID);

	// release profiling texture mem.
	_Driver->_AllocatedTextureMemory-= TextureMemory;

	// release in TextureUsed.
	_Driver->_TextureUsed.erase (this);

	if (InitFBO)
	{
		nglDeleteFramebuffers(1, &FBOId);
	}
}

CDepthStencilFBO::CDepthStencilFBO(CDriverGL3 *driver, uint width, uint height)
{
	nldebug("3D: Init shared FBO");

	m_Driver = driver;
	Width = width;
	Height = height;

	// GL 3.3 core: always use packed depth-stencil.
	// GL_RENDERBUFFER is a setup-only binding point: bind to allocate storage via
	// nglRenderbufferStorage, then reference by ID in nglFramebufferRenderbuffer.
	// It is never read or depended on during rendering, so not tracked in the state cache.
	nglGenRenderbuffers(1, &DepthFBOId);
	StencilFBOId = DepthFBOId;
	nglBindRenderbuffer(GL_RENDERBUFFER, DepthFBOId);
	nglRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);

	nlassert(DepthFBOId);

	driver->_DepthStencilFBOs.push_back(this);
}

CDepthStencilFBO::~CDepthStencilFBO()
{
	CDriverGL3::CContextScope scope(*m_Driver);
	// driver remove
	m_Driver->_DepthStencilFBOs.erase(std::find(m_Driver->_DepthStencilFBOs.begin(), m_Driver->_DepthStencilFBOs.end(), this));

	if (DepthFBOId)
	{
		nldebug("3D: Release shared FBO");
		nglDeleteRenderbuffers(1, &DepthFBOId);
		DepthFBOId = 0;
		StencilFBOId = 0;
	}
}

// ***************************************************************************
bool CTextureDrvInfosGL3::initFrameBufferObject(ITexture * tex)
{
	if (!InitFBO)
	{
		if (tex->isOffscreenTexture())
		{
			AttachDepthStencil = static_cast<CTextureOffscreen *>(tex)->needsDepthStencil();
		}

		// generate IDs
		nglGenFramebuffers(1, &FBOId);

		// initialize FBO
		_Driver->_DriverGLStates.forceBindFramebuffer(FBOId);
		nglFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, TextureMode, ID, 0);

		// attach depth/stencil render to FBO
		if (AttachDepthStencil)
		{
			for (std::vector<CDepthStencilFBO *>::iterator it(_Driver->_DepthStencilFBOs.begin()), end(_Driver->_DepthStencilFBOs.end()); it != end; ++it)
			{
				if ((*it)->Width == tex->getWidth() && (*it)->Height == tex->getHeight())
				{
					DepthStencilFBO = (*it);
					break;
				}
			}

			if (!DepthStencilFBO)
			{
				DepthStencilFBO = new CDepthStencilFBO(_Driver, tex->getWidth(), tex->getHeight());
			}

			// GL 3.3 core: use GL_DEPTH_STENCIL_ATTACHMENT for packed depth-stencil
			nglFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
				GL_RENDERBUFFER, DepthStencilFBO->DepthFBOId);
		}

		// check status
		GLenum status;
		status = (GLenum) nglCheckFramebufferStatus(GL_FRAMEBUFFER);

		switch(status) {
#ifdef GL_FRAMEBUFFER_COMPLETE
			case GL_FRAMEBUFFER_COMPLETE:
				InitFBO = true;
				break;
#endif
#ifdef GL_FRAMEBUFFER_UNSUPPORTED
			case GL_FRAMEBUFFER_UNSUPPORTED:
				nlwarning("Unsupported framebuffer format");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT
			case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
				nlwarning("Framebuffer incomplete attachment");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT
			case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
				nlwarning("Framebuffer incomplete, missing attachment");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_DUPLICATE_ATTACHMENT
			case GL_FRAMEBUFFER_INCOMPLETE_DUPLICATE_ATTACHMENT:
				nlwarning("Framebuffer incomplete, duplicate attachment");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS
			case GL_FRAMEBUFFER_INCOMPLETE_DIMENSIONS:
				nlwarning("Framebuffer incomplete, attached images must have same dimensions");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_FORMATS
			case GL_FRAMEBUFFER_INCOMPLETE_FORMATS:
				nlwarning("Framebuffer incomplete, attached images must have same format");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER
			case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
				nlwarning("Framebuffer incomplete, missing draw buffer");
				break;
#endif
#ifdef GL_FRAMEBUFFER_BINDING
			case GL_FRAMEBUFFER_BINDING:
				nlwarning("Framebuffer BINDING_EXT");
				break;
#endif
#ifdef GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE
			case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
				nlwarning("Framebuffer incomplete multisample");
				break;
#endif
			default:
				nlwarning("Framebuffer incomplete status %d", (sint)status);
		}

		// clean up resources if allocation failed
		if (!InitFBO)
		{
			nglDeleteFramebuffers(1, &FBOId);
			// (the frame buffer object was bound, and with it gone the frame buffer of the window is: said
			// here, for the record the driver keeps of what is bound, and as it may be another one than 0, see
			// CDriverGL3::getWindowFrameBuffer)
			_Driver->_DriverGLStates.forceBindFramebuffer(_Driver->getWindowFrameBuffer());

			if (AttachDepthStencil)
			{
				DepthStencilFBO = nullptr;
			}
		}

	}

	return InitFBO;
}

// ***************************************************************************
bool CTextureDrvInfosGL3::activeFrameBufferObject(ITexture * tex)
{
	if (tex)
	{
		if (initFrameBufferObject(tex))
		{
			// The active unit loses the texture it has on this target, so the stage is no
			// longer what the driver has noted for it: its next texture is bound for real.
			// (setRenderTarget has cleared every stage before this; the picture mode of a
			// minimized window binds a render target again with the stages in use.)
			_Driver->_DriverGLStates.forceBindTexture(TextureMode, 0);
			const uint unit = _Driver->_DriverGLStates.getActiveTexture();
			if (unit < IDRV_PROGRAM_MAXSAMPLERS)
			{
				_Driver->_CurrentTexture[unit] = nullptr;
				_Driver->_CurrentTextureInfoGL[unit] = nullptr;
			}
			_Driver->_DriverGLStates.forceBindFramebuffer(FBOId);
		}
		else
			return false;
	}
	else
	{
		// the frame buffer of the window, or what stands for it (see CDriverGL3::getWindowFrameBuffer)
		_Driver->_DriverGLStates.forceBindFramebuffer(_Driver->getWindowFrameBuffer());
	}

	return true;
}

// ***************************************************************************
// Get the glText mirror of an existing setuped texture.
static inline CTextureDrvInfosGL3* getTextureGl(ITexture& tex)
{
	H_AUTO_OGL(getTextureGl)
	CTextureDrvInfosGL3*	gltex;
	gltex= (CTextureDrvInfosGL3*)(ITextureDrvInfos*)(tex.TextureDrvShare->DrvTexture);
	return gltex;
}

// ***************************************************************************
// Upload format with Auto resolved from the bitmap pixel format: the part of
// getGlTextureFormat that picks the one, two or four channel path.
static ITexture::TUploadFormat getEffectiveUploadFormat(ITexture &tex)
{
	ITexture::TUploadFormat texfmt = tex.getUploadFormat();
	if (texfmt != ITexture::Auto)
		return texfmt;
	switch (tex.getPixelFormat())
	{
		case CBitmap::Luminance: return ITexture::Luminance;
		case CBitmap::Alpha: return ITexture::Alpha;
		case CBitmap::AlphaLuminance: return ITexture::AlphaLuminance;
		case CBitmap::DsDt: return ITexture::DsDt;
		default: return ITexture::RGBA8888;
	}
}

// ***************************************************************************
// Translation of TexFmt mode.
GLint	CDriverGL3::getGlTextureFormat(ITexture& tex, bool &compressed)
{
	H_AUTO_OGL(CDriverGL3_getGlTextureFormat)
	ITexture::TUploadFormat		texfmt= tex.getUploadFormat();

	// If auto, retrieve the pixel format of the bitmap.
	if (texfmt== ITexture::Auto)
	{
		switch(tex.getPixelFormat())
		{
			case CBitmap::RGBA:
				if (_ForceDXTCCompression && tex.allowDegradation())
					texfmt= ITexture::DXTC5;
				else
					texfmt= ITexture::RGBA8888;
				break;
			case CBitmap::DXTC1: texfmt= ITexture::DXTC1; break;
			case CBitmap::DXTC1Alpha: texfmt= ITexture::DXTC1Alpha; break;
			case CBitmap::DXTC3: texfmt= ITexture::DXTC3; break;
			case CBitmap::DXTC5: texfmt= ITexture::DXTC5; break;
			case CBitmap::Luminance: texfmt= ITexture::Luminance; break;
			case CBitmap::Alpha: texfmt= ITexture::Alpha; break;
			case CBitmap::AlphaLuminance: texfmt= ITexture::AlphaLuminance; break;
			case CBitmap::DsDt: texfmt= ITexture::DsDt; break;
			default: texfmt= ITexture::RGBA8888; break;
		}
	}

	// Get gl tex format, try S3TC compressed ones.
	if (_Extensions.EXTTextureCompressionS3TC)
	{
		compressed= true;
		// Try Compressed ones.
		switch(texfmt)
		{
#ifdef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
			case ITexture::DXTC1:		return GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
			case ITexture::DXTC1Alpha:	return GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
			case ITexture::DXTC3:		return GL_COMPRESSED_RGBA_S3TC_DXT3_EXT;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
			case ITexture::DXTC5:		return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
#endif
			default: break;
		}
	}

	// Get standard gl tex format.
	compressed= false;
	switch(texfmt)
	{
		case ITexture::RGBA8888: return GL_RGBA8;
		case ITexture::RGBA4444: return GL_RGBA4;
		case ITexture::RGBA5551: return GL_RGB5_A1;
		case ITexture::RGB888: return GL_RGB8;
		case ITexture::RGB565: return GL_RGB5;
#ifdef USE_OPENGLES3
		// WebGL 2.0: No texture swizzle support, so Alpha/Luminance textures
		// must be uploaded as RGBA and converted on the CPU side.
		case ITexture::Luminance: return GL_RGBA8;
		case ITexture::Alpha: return GL_RGBA8;
		case ITexture::AlphaLuminance: return GL_RGBA8;
#else
		case ITexture::Luminance: return GL_R8; // GL_LUMINANCE8;
		case ITexture::Alpha: return GL_R8; // GL_ALPHA8;
		case ITexture::AlphaLuminance: return GL_RG8; // GL_LUMINANCE8_ALPHA8;
#endif
		case ITexture::DsDt:
			return GL_RG8_SNORM; // Signed normalized for du/dv bump map data
		break;
		default:
		break;
	}

	return GL_RGBA8;
}

// ***************************************************************************
static GLint	getGlSrcTextureFormat(ITexture &tex, GLint glfmt)
{
	H_AUTO_OGL(getGlSrcTextureFormat)

	// Is destination format is alpha or lumiance ?
	if ((glfmt==GL_R8)||(glfmt==GL_RG8)||(glfmt==GL_RG8_SNORM))
	{
		switch(tex.getPixelFormat())
		{
		case CBitmap::Alpha:	return GL_RED; // GL_ALPHA;
		case CBitmap::AlphaLuminance:	return GL_RG; // GL_LUMINANCE_ALPHA;
		case CBitmap::Luminance:	return GL_RED; // GL_LUMINANCE;
		default: break;
		}
	}

	if (glfmt == GL_RG8 || glfmt == GL_RG8_SNORM)
		return GL_RG;

	// Else, not a Src format for upload, or RGBA.
	return GL_RGBA;
}

// ***************************************************************************
static GLenum getGlSrcTextureComponentType(ITexture &tex, GLint texSrcFormat)
{
	H_AUTO_OGL(getGlSrcTextureComponentType);

	if (tex.getPixelFormat() == CBitmap::DsDt)
		return GL_BYTE;

	return GL_UNSIGNED_BYTE;
}

// ***************************************************************************
uint				CDriverGL3::computeMipMapMemoryUsage(uint w, uint h, GLint glfmt) const
{
	H_AUTO_OGL(CDriverGL3_computeMipMapMemoryUsage)
	switch(glfmt)
	{
#ifdef GL_RGBA8
	case GL_RGBA8:		return w*h* 4;
#endif
#ifdef GL_RGBA
	case GL_RGBA:		return w*h* 4;
#endif
	// Well this is ugly, but simple :). GeForce 888 is stored as 32 bits.
#ifdef GL_RGB8
	case GL_RGB8:		return w*h* 4;
#endif
#ifdef GL_RGB
	case GL_RGB:		return w*h* 4;
#endif
#ifdef GL_RGBA4
	case GL_RGBA4:		return w*h* 2;
#endif
#ifdef GL_RGB5_A1
	case GL_RGB5_A1:	return w*h* 2;
#endif
#ifdef GL_RGB5
	case GL_RGB5:		return w*h* 2;
#endif
#ifdef GL_R8
	case GL_R8:	return w*h* 1;
#endif
#ifdef GL_RED
	case GL_RED:	return w*h* 1;
#endif
#ifdef GL_RG8
	case GL_RG8:	return w*h* 2;
#endif
#ifdef GL_RG8_SNORM
	case GL_RG8_SNORM:	return w*h* 2; // DsDt (EMBM) bump map format
#endif
#ifdef GL_RG
	case GL_RG:	return w*h* 2;
#endif
#ifdef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
	case GL_COMPRESSED_RGB_S3TC_DXT1_EXT:	return w*h /2;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
	case GL_COMPRESSED_RGBA_S3TC_DXT1_EXT:	return w*h /2;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
	case GL_COMPRESSED_RGBA_S3TC_DXT3_EXT:	return w*h* 1;
#endif
#ifdef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
	case GL_COMPRESSED_RGBA_S3TC_DXT5_EXT:	return w*h* 1;
#endif
	}

	// One format has not been coded.
	nlstop;

	/// ???
	return w*h* 4;
}

// ***************************************************************************
// Translation of Wrap mode.
static inline GLenum	translateWrapToGl(ITexture::TWrapMode mode, const CGlExtensions	&extensions)
{
	H_AUTO_OGL(translateWrapToGl)
	if (mode== ITexture::Repeat)
		return GL_REPEAT;
	
	return GL_CLAMP_TO_EDGE;
}

// ***************************************************************************
static inline GLenum	translateMagFilterToGl(CTextureDrvInfosGL3 *glText)
{
	H_AUTO_OGL(translateMagFilterToGl)
#ifdef NEL_FORCE_NEAREST
	return GL_NEAREST;
#else // NEL_FORCE_NEAREST
	switch(glText->MagFilter)
	{
		case ITexture::Linear: return GL_LINEAR;
		case ITexture::Nearest: return GL_NEAREST;
		default: break;
	}

	nlstop;
	return GL_LINEAR;
#endif // NEL_FORCE_NEAREST
}


// ***************************************************************************
static inline GLenum	translateMinFilterToGl(CTextureDrvInfosGL3 *glText)
{
	H_AUTO_OGL(translateMinFilterToGl)
#ifdef NEL_FORCE_NEAREST
	return GL_NEAREST;
#else // NEL_FORCE_NEAREST

	if (glText->MipMap)
	{
		switch(glText->MinFilter)
		{
			case ITexture::NearestMipMapOff: return GL_NEAREST;
			case ITexture::NearestMipMapNearest: return GL_NEAREST_MIPMAP_NEAREST;
			case ITexture::NearestMipMapLinear: return GL_NEAREST_MIPMAP_LINEAR;
			case ITexture::LinearMipMapOff: return GL_LINEAR;
			case ITexture::LinearMipMapNearest: return GL_LINEAR_MIPMAP_NEAREST;
			case ITexture::LinearMipMapLinear: return GL_LINEAR_MIPMAP_LINEAR;
			default: break;
		}
	}
	else
	{
		switch(glText->MinFilter)
		{
			case ITexture::NearestMipMapOff:
			case ITexture::NearestMipMapNearest:
			case ITexture::NearestMipMapLinear:
				 return GL_NEAREST;
			case ITexture::LinearMipMapOff:
			case ITexture::LinearMipMapNearest:
			case ITexture::LinearMipMapLinear:
				 return GL_LINEAR;
			default: break;
		}
	}

	nlstop;
	return GL_LINEAR;
#endif // NEL_FORCE_NEAREST
}

// ***************************************************************************
static inline bool		sameDXTCFormat(ITexture &tex, GLint glfmt)
{
	H_AUTO_OGL(sameDXTCFormat);

#ifdef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
	if (glfmt==GL_COMPRESSED_RGB_S3TC_DXT1_EXT && tex.PixelFormat==CBitmap::DXTC1)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT1_EXT && tex.PixelFormat==CBitmap::DXTC1Alpha)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT3_EXT && tex.PixelFormat==CBitmap::DXTC3)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT5_EXT && tex.PixelFormat==CBitmap::DXTC5)
		return true;
#endif

	return false;
}

// ***************************************************************************
static inline bool		isDXTCFormat(GLint glfmt)
{
	H_AUTO_OGL(isDXTCFormat);

#ifdef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
	if (glfmt==GL_COMPRESSED_RGB_S3TC_DXT1_EXT)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT1_EXT)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT3_EXT)
		return true;
#endif

#ifdef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
	if (glfmt==GL_COMPRESSED_RGBA_S3TC_DXT5_EXT)
		return true;
#endif

	return false;
}

// ***************************************************************************
bool CDriverGL3::setupTexture (ITexture& tex)
{
	H_AUTO_OGL(setupTexture)
	bool nTmp;
	return setupTextureEx (tex, true, nTmp);
}

// ***************************************************************************
bool CDriverGL3::flushTextureUploads ()
{
	H_AUTO_OGL(flushTextureUploads)

	// Bring every touched texture to the GPU, the way a bind would during a draw. A texture that the driver does
	// not know holds nothing pending: it never was set up, hence never touched by an upload.

	for (ItTexDrvSharePtrList it = _TexDrvShares.begin(); it != _TexDrvShares.end(); ++it)
	{
		if (!(*it))
			continue;
		ITexture *tex = (*it)->getOwnerTexture();
		if (tex && tex->touched())
		{
			if (!setupTexture(*tex))
				return false;
		}
	}

	return true;
}

// ***************************************************************************
#ifndef NL_DEBUG
	inline
#endif
void CDriverGL3::bindTextureWithMode(ITexture &tex)
{
	CTextureDrvInfosGL3*	gltext;
	gltext= getTextureGl(tex);
	// system of "backup the previous binded texture" seems to not work with some drivers....
	_DriverGLStates.activeTexture(0);
	if (tex.isTextureCube())
	{
		// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureCubeMap);
		// Bind this texture
		_DriverGLStates.forceBindTexture(GL_TEXTURE_CUBE_MAP, gltext->ID);
	}
	else
	{
		// FIXME GL3 TEXTUREMODE CDriverGLStates3::TTextureMode textureMode= CDriverGLStates3::Texture2D;

		// FIXME GL3 TEXTUREMODE if (gltext->TextureMode == GL_TEXTURE_RECTANGLE)
		// FIXME GL3 TEXTUREMODE 	textureMode = CDriverGLStates3::TextureRect;

		// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(textureMode);
		// Bind this texture
		_DriverGLStates.forceBindTexture(gltext->TextureMode, gltext->ID);
	}
}

// ***************************************************************************
#ifndef NL_DEBUG
	inline
#endif
void CDriverGL3::setupTextureBasicParameters(ITexture &tex)
{
	CTextureDrvInfosGL3*	gltext;
	gltext = getTextureGl(tex);
	// TODO: possible cache here, but beware, this is called just after texture creation as well, so these fields
	// haven't ever been filled.
	gltext->WrapS = tex.getWrapS();
	gltext->WrapT = tex.getWrapT();
	gltext->MagFilter = tex.getMagFilter();
	gltext->MinFilter = tex.getMinFilter();
	if (tex.isTextureCube())
	{
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, translateWrapToGl(ITexture::Clamp, _Extensions));
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, translateWrapToGl(ITexture::Clamp, _Extensions));
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, translateWrapToGl(ITexture::Clamp, _Extensions));
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, translateMagFilterToGl(gltext));
		glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, translateMinFilterToGl(gltext));

		if (_AnisotropicFilter > 1.f && gltext->MinFilter > ITexture::NearestMipMapLinear)
			glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_ANISOTROPY_EXT, _AnisotropicFilter);
	}
	else
	{
		glTexParameteri(gltext->TextureMode,GL_TEXTURE_WRAP_S, translateWrapToGl(gltext->WrapS, _Extensions));
		glTexParameteri(gltext->TextureMode,GL_TEXTURE_WRAP_T, translateWrapToGl(gltext->WrapT, _Extensions));
		glTexParameteri(gltext->TextureMode,GL_TEXTURE_MAG_FILTER, translateMagFilterToGl(gltext));
		glTexParameteri(gltext->TextureMode,GL_TEXTURE_MIN_FILTER, translateMinFilterToGl(gltext));

		if (_AnisotropicFilter > 1.f && gltext->MinFilter > ITexture::NearestMipMapLinear)
			glTexParameteri(gltext->TextureMode, GL_TEXTURE_MAX_ANISOTROPY_EXT, _AnisotropicFilter);
	}
	// The swizzle gives GL_R8 and GL_RG8 textures their legacy luminance and alpha
	// semantics. A file texture uploads as Auto, so use the format resolved at upload.
#ifndef USE_OPENGLES3
	const GLenum swizzleTarget = tex.isTextureCube() ? GL_TEXTURE_CUBE_MAP : gltext->TextureMode;
#endif
	switch (gltext->SwizzleFormat != ITexture::Auto ? gltext->SwizzleFormat : tex.getUploadFormat())
	{
		case ITexture::Luminance:
		{
#ifndef USE_OPENGLES3
			// GL_LUMINANCE semantics on a GL_R8 texture: luminance to RGB, opaque
			static const GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ONE };
			glTexParameteriv(swizzleTarget, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
#endif
			break;
		}
		case ITexture::Alpha:
		{
#ifndef USE_OPENGLES3
			// Desktop GL3.3: Use texture swizzle to replicate R channel to all RGBA
			static const GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_RED };
			glTexParameteriv(swizzleTarget, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
#endif
			break;
		}
		case ITexture::AlphaLuminance:
		{
#ifndef USE_OPENGLES3
			// GL_LUMINANCE_ALPHA semantics on a GL_RG8 texture: luminance to RGB, alpha to A
			static const GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_GREEN };
			glTexParameteriv(swizzleTarget, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
#endif
			break;
		}
		case ITexture::DsDt:
		{
#ifndef USE_OPENGLES3
			static const GLint swizzleMask[] = { GL_RED, GL_GREEN, GL_RED, GL_GREEN };
			glTexParameteriv(swizzleTarget, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
#endif
			break;
		}
		default:
		{
#ifndef USE_OPENGLES3
			// Reset in case the texture object was reused with another format
			static const GLint swizzleMask[] = { GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA };
			glTexParameteriv(swizzleTarget, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
#endif
			break;
		}
	}
	//
	tex.clearFilterOrWrapModeTouched();
}

// ***************************************************************************
bool CDriverGL3::setupTextureEx (ITexture& tex, bool bUpload, bool &bAllUploaded, bool bMustRecreateSharedTexture)
{
	H_AUTO_OGL(setupTextureEx)
	//nldebug("3D: CDriverGL3::setupTextureEx(%016p, %d, %d, %d)", &tex, bUpload, bAllUploaded, bMustRecreateSharedTexture);
	bAllUploaded = false;

	// 0. Create/Retrieve the driver texture.
	//=======================================
	bool mustCreate = false;
	if (!tex.TextureDrvShare)
	{
		//nldebug("3D:   creating CTextureDrvShare()");
		// insert into driver list. (so it is deleted when driver is deleted).
		ItTexDrvSharePtrList it = _TexDrvShares.insert(_TexDrvShares.end(), (NL3D::CTextureDrvShare*)nullptr);
		// create and set iterator, for future deletion.
		*it = tex.TextureDrvShare = new CTextureDrvShare(this, it, &tex);

		// Must (re)-create the texture.
		mustCreate = true;
	}

	// Does the texture has been touched ?
	if ((!tex.touched()) && (!mustCreate))
	{
		// if wrap mode or filter mode is touched, update it here
		if (tex.filterOrWrapModeTouched())
		{
			activateTexture(0, nullptr); // unbind any previous texture
			bindTextureWithMode(tex);
			//
			setupTextureBasicParameters(tex); // setup what has changed (will reset the touch flag)

			// Disable texture 0
			_CurrentTexture[0] = nullptr;
			_CurrentTextureInfoGL[0] = nullptr;
			// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureDisabled);
			//
		}
		//
		return true; // Do not do anything
	}

	// 1. If modified, may (re)load texture part or all of the texture.
	//=================================================================

	bool mustLoadAll = false;
	bool mustLoadPart = false;

	// To avoid any delete/new ptr problem, disable all texturing.
	/* If an old texture is deleted, _CurrentTexture[*] and _CurrentTextureInfoGL[*] are invalid.
		But this is grave only if a new texture is created, with the same pointer (bad luck).
		Since an newly allocated texture always pass here before use, we are sure to avoid any problems.
	*/
	for (uint stage = 0; stage < std::min(_Extensions.MaxFragmentTextureImageUnits, (GLint)IDRV_PROGRAM_MAXSAMPLERS); ++stage)
	{
		activateTexture(stage, nullptr);
	}

	// A. Share mgt.
	//==============
	if (tex.supportSharing())
	{
		// Try to get the shared texture.

		// Create the shared Name.
		std::string	name;
		getTextureShareName (tex, name);

		// Destructor of texture infos locks _SyncTexDrvInfos, so any existing pointers must be deleted outside the lock
		NLMISC::CSmartPtr<ITextureDrvInfos> maybeDeleted;

		// insert or get the texture.
		{
			CSynchronized<TTexDrvInfoPtrMap>::CAccessor access(&_SyncTexDrvInfos);
			TTexDrvInfoPtrMap &rTexDrvInfos = access.value();

			ItTexDrvInfoPtrMap	itTex;
			itTex= rTexDrvInfos.find(name);

			// texture not found?
			if (itTex==rTexDrvInfos.end())
			{
				// insert into driver map. (so it is deleted when driver is deleted).
				itTex= (rTexDrvInfos.insert(make_pair(name, (ITextureDrvInfos*)nullptr))).first;
				// keep old value, so it only gets deleted after we release the lock on _SyncTexDrvInfos
				maybeDeleted = tex.TextureDrvShare->DrvTexture;
				// create and set iterator, for future deletion.
				itTex->second= tex.TextureDrvShare->DrvTexture = new CTextureDrvInfosGL3(this, itTex, this, isTextureRectangle(&tex));

				// need to load ALL this texture.
				mustLoadAll= true;
			}
			else
			{
				// keep old value, so it only gets deleted after we release the lock on _SyncTexDrvInfos
				maybeDeleted = tex.TextureDrvShare->DrvTexture;
				tex.TextureDrvShare->DrvTexture= itTex->second;

				if (bMustRecreateSharedTexture)
					// reload this shared texture (user request)
					mustLoadAll= true;
				else
					// Do not need to reload this texture, even if the format/mipmap has changed, since we found this
					// couple in the map.
					mustLoadAll= false;
			}
		}
		// Do not test if part of texture may need to be computed, because Rect invalidation is incompatible
		// with texture sharing.
	}
	else
	{
		// If texture not already created.
		if (!tex.TextureDrvShare->DrvTexture)
		{
			// Must create it. Create auto a GL id (in constructor).
			// Do not insert into the map. This un-shared texture will be deleted at deletion of the texture.
			// Inform ITextureDrvInfos by passing NULL _Driver.
			tex.TextureDrvShare->DrvTexture = new CTextureDrvInfosGL3(nullptr, ItTexDrvInfoPtrMap(), this, isTextureRectangle(&tex));

			// need to load ALL this texture.
			mustLoadAll= true;
		}
		else if (tex.isAllInvalidated())
			mustLoadAll= true;
		else if (tex.touched())
			mustLoadPart= true;
	}

	// B. Setup texture.
	//==================
	if (mustLoadAll || mustLoadPart)
	{
		// system of "backup the previous binded texture" seems to not work with some drivers....
		bindTextureWithMode(tex);

		CTextureDrvInfosGL3*	gltext;
		gltext= getTextureGl(tex);

		// glPixelStorei controls how glTexImage2D/glTexSubImage2D unpack client memory.
		// It is transient upload state, not rendering state: set before the upload call,
		// reset to defaults immediately after. Not tracked in the state cache.
		glPixelStorei(GL_UNPACK_ALIGNMENT,1);

		// a. Load All the texture case.
		//==============================
		if (mustLoadAll)
		{
			// profiling. sub old textre memory usage, and reset.
			_AllocatedTextureMemory-= gltext->TextureMemory;
			gltext->TextureMemory= 0;

			// the levels the texture gets below
			sint levels = 1;

#if NL3D_GL3_STREAM_STATS
			// The bytes of the pixels that are given to GL below
			uint64 statBytes = 0;
#endif

			if (tex.isTextureCube())
			{
				// the faces go to the device whole: there is no upload of a piece of one (uploadTextureCube)
				bUpload = true;
				CTextureCube *pTC = NLMISC::safe_cast<CTextureCube *>(&tex);

				// Regenerate all the texture.
				tex.generate();

				// One internal format for the cube, the one of its first face, which CTextureCube::doGenerate makes the
				// others like: a cube whose faces have other formats is incomplete, and its programs sample black (the
				// faces of an upload format that follows the pixels may differ in whether they allow a degradation,
				// which decides the format under the forced DXTC compression)
				GLint glfmt = 0;
				bool cubeFormat = false;
				for (uint nText = 0; nText < 6; ++nText)
				if (pTC->getTexture((CTextureCube::TFace)nText) != nullptr)
				{
					ITexture *pTInTC = pTC->getTexture((CTextureCube::TFace)nText);

					// Get the correct texture format from texture...
					gltext->SwizzleFormat = getEffectiveUploadFormat(*pTInTC);
					if (!cubeFormat)
					{
						glfmt = getGlTextureFormat(*pTInTC, gltext->Compressed);
						cubeFormat = true;
					}
					GLint	glSrcFmt= getGlSrcTextureFormat(*pTInTC, glfmt);
					GLenum  glSrcType= getGlSrcTextureComponentType(*pTInTC,glSrcFmt);

					// OpenGL has the pictures of a cube map mirrored: a copy of the face is, as the texture of the face
					// can fill other places, of this cube or of another one, or be drawn by itself
					CBitmap face(*pTInTC);
					if (nText == CTextureCube::positive_z || nText == CTextureCube::negative_z)
						face.flipV();
					else
						face.flipH();

					sint	nMipMaps;
					if (glSrcFmt == GL_RGBA && face.getPixelFormat() != CBitmap::RGBA)
						face.convertToType(CBitmap::RGBA);
					if (tex.mipMapOn())
					{
						face.buildMipMaps();
						nMipMaps = face.getMipMapCount();
					}
					else
						nMipMaps= 1;

					// MipMap upload?
					gltext->MipMap= nMipMaps>1;
					levels = nMipMaps;

					// Fill mipmaps.
					for (sint i=0;i<nMipMaps;i++)
					{
						void *ptr = face.getPixels(i).getPtr();
						uint w = face.getWidth(i);
						uint h = face.getHeight(i);
						if (bUpload)
						{
							NEL_MEASURE_UPLOAD_TIME_START
							glTexImage2D (NLCubeFaceToGLCubeFace[nText], i, glfmt, w, h, 0, glSrcFmt, glSrcType, ptr);
							bAllUploaded = true;
							NEL_MEASURE_UPLOAD_TIME_END
#if NL3D_GL3_STREAM_STATS
							statBytes += face.getPixels(i).size();
#endif
						}
						else
						{
							NEL_MEASURE_UPLOAD_TIME_START
							glTexImage2D (NLCubeFaceToGLCubeFace[nText], i, glfmt, w, h, 0, glSrcFmt, glSrcType, nullptr);
							NEL_MEASURE_UPLOAD_TIME_END
						}
						// profiling: count TextureMemory usage.
						gltext->TextureMemory+= computeMipMapMemoryUsage(w, h, glfmt);
					}
				}
			}
			else
			{
				// Regenerate all the texture.
				tex.generate();

				if (tex.getSize()>0)
				{
					// Get the correct texture format from texture...
					gltext->SwizzleFormat = getEffectiveUploadFormat(tex);
					GLint	glfmt= getGlTextureFormat(tex, gltext->Compressed);
					GLint	glSrcFmt= getGlSrcTextureFormat(tex, glfmt);
					GLenum  glSrcType= getGlSrcTextureComponentType(tex,glSrcFmt);

					// DXTC: if same format, and same mipmapOn/Off, use glTexCompressedImage*.
					// We cannot build the mipmaps if they are not here.
					if (_Extensions.EXTTextureCompressionS3TC && sameDXTCFormat(tex, glfmt))
					{
						sint	nMipMaps = 1;

						if (tex.mipMapOn())
							nMipMaps= tex.getMipMapCount();

						// MipMap upload?
						gltext->MipMap= nMipMaps>1;

						// Degradation in Size allowed only if DXTC texture are provided with mipmaps.
						// Because use them to resize !!!
						uint	decalMipMapResize= 0;
						if (_ForceTextureResizePower>0 && tex.allowDegradation() && nMipMaps>1)
						{
							decalMipMapResize= min(_ForceTextureResizePower, (uint)(nMipMaps-1));
						}
						levels = nMipMaps - (sint)decalMipMapResize;

						// Fill mipmaps.
						for (sint i=decalMipMapResize;i<nMipMaps;i++)
						{
							void	*ptr= tex.getPixels(i).getPtr();
							sint	size= tex.getPixels(i).size();
							if (bUpload)
							{
								nglCompressedTexImage2D(GL_TEXTURE_2D, i-decalMipMapResize, glfmt,
															tex.getWidth(i),tex.getHeight(i), 0, size, ptr);
								bAllUploaded = true;
#if NL3D_GL3_STREAM_STATS
								statBytes += size;
#endif
							}
							else
							{
								//glCompressedTexImage2DARB (GL_TEXTURE_2D, i-decalMipMapResize, glfmt,
								//							tex.getWidth(i),tex.getHeight(i), 0, size, NULL);
								NEL_MEASURE_UPLOAD_TIME_START

								glTexImage2D (gltext->TextureMode, i-decalMipMapResize, glfmt, tex.getWidth(i), tex.getHeight(i),
												0, glSrcFmt, glSrcType, nullptr);
								NEL_MEASURE_UPLOAD_TIME_END
							}

							// profiling: count TextureMemory usage.
							gltext->TextureMemory+= tex.getPixels(i).size();
						}
					}
					else
					{
						sint	nMipMaps;
#ifdef USE_OPENGLES3
						// WebGL 2.0: No texture swizzle. Convert Alpha/Luminance to RGBA
						// using a temporary copy so the original texture data is preserved.
						CBitmap::TType origFormat = tex.getPixelFormat();
						bool needsConvert = (glSrcFmt == GL_RGBA && origFormat != CBitmap::RGBA);
						CBitmap tmpTex;
						if (needsConvert)
						{
							bUpload = true;
							tmpTex = tex;
							tmpTex.convertToType(CBitmap::RGBA);
						}
						CBitmap &uploadTex = needsConvert ? tmpTex : tex;
#else
						if (glSrcFmt==GL_RGBA && tex.getPixelFormat()!=CBitmap::RGBA)
						{
							bUpload = true; // Force all upload
							tex.convertToType(CBitmap::RGBA);
						}
						CBitmap &uploadTex = tex;
#endif

						// Degradation in Size.
						if (_ForceTextureResizePower>0 && tex.allowDegradation())
						{
							uint	w= uploadTex.getWidth(0) >> _ForceTextureResizePower;
							uint	h= uploadTex.getHeight(0) >> _ForceTextureResizePower;
							w= max(1U, w);
							h= max(1U, h);
							uploadTex.resample(w, h);
						}

						if (tex.mipMapOn())
						{
							uploadTex.buildMipMaps();
							nMipMaps= uploadTex.getMipMapCount();
						}
						else
							nMipMaps= 1;

						// MipMap upload?
						gltext->MipMap= nMipMaps>1;
						levels = nMipMaps;

						// Fill mipmaps.
						for (sint i=0;i<nMipMaps;i++)
						{
							void	*ptr= uploadTex.getPixels(i).getPtr();
							uint	w= uploadTex.getWidth(i);
							uint	h= uploadTex.getHeight(i);

							if (bUpload)
							{
								NEL_MEASURE_UPLOAD_TIME_START
								glTexImage2D (gltext->TextureMode, i, glfmt, w, h, 0,glSrcFmt, glSrcType, ptr);
								NEL_MEASURE_UPLOAD_TIME_END
								bAllUploaded = true;
#if NL3D_GL3_STREAM_STATS
								statBytes += uploadTex.getPixels(i).size();
#endif
							}
							else
							{
								NEL_MEASURE_UPLOAD_TIME_START
								glTexImage2D (gltext->TextureMode, i, glfmt, w, h, 0,glSrcFmt, glSrcType, nullptr);
								NEL_MEASURE_UPLOAD_TIME_END
							}
							// profiling: count TextureMemory usage.
							gltext->TextureMemory += computeMipMapMemoryUsage (w, h, glfmt);
						}
					}
				}
			}
			//printf("%d,%d,%d\n", tex.getMipMapCount(), tex.getWidth(0), tex.getHeight(0));

			// A texture can have fewer levels than its size takes (a file with some of its mipmaps, which is drawn with
			// those by Direct3D): told so, OpenGL does not take it for incomplete
			if (tex.isTextureCube() || gltext->TextureMode == GL_TEXTURE_2D)
				glTexParameteri(tex.isTextureCube() ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);

			// profiling. add new TextureMemory usage.
			_AllocatedTextureMemory+= gltext->TextureMemory;

#if NL3D_GL3_STREAM_STATS
			++_StreamStats.TextureWholeUploads;
			_StreamStats.TextureWholeBytes += statBytes;
			countTextureUpload(tex, statBytes);
#endif
		}
		// b. Load part of the texture case.
		//==================================
		// Uses a PBO (Pixel Buffer Object) for async upload. The pixels of each rect are
		// copied into buffer memory (which buffer: see below), then glTexSubImage2D reads
		// from the buffer asynchronously via DMA, avoiding pipeline stalls that occur with
		// raw CPU pointer uploads.
		// NOTE: WebGL 2.0 / GLES 3.0 does not support glMapBufferRange on GL_PIXEL_UNPACK_BUFFER,
		// so we use direct glTexSubImage2D uploads instead.
		else if (mustLoadPart && !gltext->Compressed)
		{
			// Regenerate wanted part of the texture.
			tex.generate();

			if (tex.getSize() > 0)
			{
				// Get the correct texture format from texture...
				//===============================================
				bool dummy;
				GLint glfmt = getGlTextureFormat(tex, dummy);
				GLint glSrcFmt = getGlSrcTextureFormat(tex, glfmt);
				GLenum glSrcType = getGlSrcTextureComponentType(tex, glSrcFmt);

#if NL3D_GL3_STREAM_STATS
				// The bytes of the pixels that are given to GL below
				uint64 statBytes = 0;
#endif

				sint nMipMaps;
#ifndef USE_OPENGLES3
				if (glSrcFmt == GL_RGBA && tex.getPixelFormat() != CBitmap::RGBA)
					tex.convertToType(CBitmap::RGBA);
#endif
				// The mipmaps that are built here are released behind the uploads, which
				// read their pixels
				bool builtMipMaps = false;
				if (tex.mipMapOn())
				{
					builtMipMaps = tex.getMipMapCount() <= 1;
					tex.buildMipMaps();
					nMipMaps = tex.getMipMapCount();
				}
				else
					nMipMaps = 1;

#ifdef USE_OPENGLES3
				// WebGL 2.0: No MapBufferRange on PBOs and no texture swizzle.
				// For Alpha/Luminance textures, convert rect data to RGBA on the fly.
				for (list<NLMISC::CRect>::iterator itRect = tex._ListInvalidRect.begin(); itRect != tex._ListInvalidRect.end(); itRect++)
				{
					CRect &rect = *itRect;
					sint x0 = rect.X;
					sint y0 = rect.Y;
					sint x1 = rect.X + rect.Width;
					sint y1 = rect.Y + rect.Height;

					for (sint i = 0; i < nMipMaps; i++)
					{
						uint8 *ptr = (uint8 *)tex.getPixels(i).getPtr();
						sint w = tex.getWidth(i);
						sint h = tex.getHeight(i);
						clamp(x0, 0, w);
						clamp(y0, 0, h);
						clamp(x1, x0, w);
						clamp(y1, y0, h);

						sint rectW = x1 - x0;
						sint rectH = y1 - y0;
						if (rectW <= 0 || rectH <= 0)
							goto next_mipmap_gles;

						if (bUpload)
						{
							sint pixelSize = (sint)(tex.getPixels(i).size() / (w * h));

#if NL3D_GL3_STREAM_STATS
							++_StreamStats.TexturePartRects;
							statBytes += (uint64)(rectW * rectH * pixelSize);
#endif

							// Check if we need to convert Alpha/Luminance to RGBA
							if (pixelSize == 1 && glSrcFmt == GL_RGBA)
							{
								// Convert rect data from Alpha (1 byte) to RGBA (4 bytes) in temp buffer
								bool isAlpha = (tex.getUploadFormat() == ITexture::Alpha);
								std::vector<uint8> tmpBuf(rectW * rectH * 4);
								for (sint row = 0; row < rectH; ++row)
								{
									uint8 *src = ptr + (y0 + row) * w + x0;
									uint8 *dst = &tmpBuf[row * rectW * 4];
									for (sint col = 0; col < rectW; ++col)
									{
										if (isAlpha)
										{
											// Alpha: R=255, G=255, B=255, A=alpha_value
											dst[0] = 255;
											dst[1] = 255;
											dst[2] = 255;
											dst[3] = src[col];
										}
										else
										{
											// Luminance: R=lum, G=lum, B=lum, A=255
											dst[0] = src[col];
											dst[1] = src[col];
											dst[2] = src[col];
											dst[3] = 255;
										}
										dst += 4;
									}
								}
								glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
								glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
								glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
								glTexSubImage2D(GL_TEXTURE_2D, i, x0, y0, rectW, rectH, GL_RGBA, GL_UNSIGNED_BYTE, &tmpBuf[0]);
							}
							else if (pixelSize == 2 && glSrcFmt == GL_RGBA)
							{
								// AlphaLuminance: convert 2 bytes to RGBA
								std::vector<uint8> tmpBuf(rectW * rectH * 4);
								for (sint row = 0; row < rectH; ++row)
								{
									uint8 *src = ptr + ((y0 + row) * w + x0) * 2;
									uint8 *dst = &tmpBuf[row * rectW * 4];
									for (sint col = 0; col < rectW; ++col)
									{
										dst[0] = src[0]; // lum
										dst[1] = src[0]; // lum
										dst[2] = src[0]; // lum
										dst[3] = src[1]; // alpha
										src += 2;
										dst += 4;
									}
								}
								glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
								glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
								glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
								glTexSubImage2D(GL_TEXTURE_2D, i, x0, y0, rectW, rectH, GL_RGBA, GL_UNSIGNED_BYTE, &tmpBuf[0]);
							}
							else
							{
								// Standard format: upload directly
								glPixelStorei(GL_UNPACK_ROW_LENGTH, w);
								glPixelStorei(GL_UNPACK_SKIP_ROWS, y0);
								glPixelStorei(GL_UNPACK_SKIP_PIXELS, x0);
								glTexSubImage2D(GL_TEXTURE_2D, i, x0, y0, rectW, rectH, glSrcFmt, glSrcType, ptr);
							}
						}

					next_mipmap_gles:
						x0 = x0 / 2;
						y0 = y0 / 2;
						x1 = (x1 + 1) / 2;
						y1 = (y1 + 1) / 2;
					}
				}
				glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
				glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
				glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
#else
				// The pixels of a rectangle are copied row by row into buffer memory, packed,
				// and GL reads them from the buffer, which is bound as the pixel unpack buffer
				// for the upload: the pointer of the upload is then an offset into it.
				// In stream mode that memory is a range of the pixel stream, which stays
				// mapped: the copy costs no GL call, and nothing on the way returns a value
				// that the calling thread would have to wait for. GL reads the range when it
				// executes the upload, which may be after this function has returned: the
				// stream is told that the frame uses the chunk, and does not write it again
				// before the GPU has finished the frame.
				// Else, and for a rectangle that the stream does not take, the buffer of the
				// driver gets new storage for the rectangle and is mapped for the copy.
#if NL3D_GL3_TEXTURE_UPLOAD_STREAM
				const bool pixelStream = _StreamMode;
#else
				const bool pixelStream = false;
#endif

				// The pixels are packed in the buffer. Transient upload state, set back below.
				glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
				glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
				glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);

				// For all rect, update the texture/mipmap.
				//===============================================
				list<NLMISC::CRect>::iterator itRect;
				for (itRect = tex._ListInvalidRect.begin(); itRect != tex._ListInvalidRect.end(); itRect++)
				{
					CRect &rect = *itRect;
					sint x0 = rect.X;
					sint y0 = rect.Y;
					sint x1 = rect.X + rect.Width;
					sint y1 = rect.Y + rect.Height;

					// Fill mipmaps.
					for (sint i = 0; i < nMipMaps; i++)
					{
						void *ptr = tex.getPixels(i).getPtr();
						sint w = tex.getWidth(i);
						sint h = tex.getHeight(i);
						clamp(x0, 0, w);
						clamp(y0, 0, h);
						clamp(x1, x0, w);
						clamp(y1, y0, h);

						sint rectW = x1 - x0;
						sint rectH = y1 - y0;
						if (rectW <= 0 || rectH <= 0)
							goto next_mipmap;

						if (bUpload)
						{
							sint pixelSize = (sint)(tex.getPixels(i).size() / (w * h));
							sint rectBytes = rectW * rectH * pixelSize;

							// A mipmap that the texture has no pixels for has nothing to give to GL
							if (rectBytes <= 0)
								goto next_mipmap;

#if NL3D_GL3_STREAM_STATS
							++_StreamStats.TexturePartRects;
							statBytes += (uint64)rectBytes;
#endif

							const uint8 *src = (const uint8 *)ptr + y0 * w * pixelSize + x0 * pixelSize;
							const sint srcStride = w * pixelSize;
							const sint dstStride = rectW * pixelSize;

							// Where the pixels are in the buffer that is bound for the upload
							size_t bufferOffset = 0;
							bool inStream = false;

							// A rectangle of more bytes than a chunk of the stream goes the other way
							if (pixelStream && (uint32)rectBytes <= NL3D_GL3_PIXEL_STREAM_CHUNK_SIZE)
							{
								// When the stream is at its limit it may give up the chunks that only
								// the uploads before this one read: they are issued
								_PixelStream.nextDraw();
								CStreamHandleGL3 handle = _PixelStream.reserve((uint32)rectBytes);
								// (a stream that has no storage for the range has logged it)
								if (_PixelStream.isValid(handle))
								{
									uint8 *dst = _PixelStream.lock(handle);
									for (sint row = 0; row < rectH; ++row)
										memcpy(dst + row * dstStride, src + row * srcStride, dstStride);
									_PixelStream.unlock(handle);
									_DriverGLStates.bindPixelUnpackBuffer(_PixelStream.use(handle));
									bufferOffset = handle.Offset;
									inStream = true;
								}
							}

							if (!inStream)
							{
								_DriverGLStates.bindPixelUnpackBuffer(_PixelUploadPBO);

								// Orphan PBO (driver allocates fresh storage, no sync needed)
								nglBufferData(GL_PIXEL_UNPACK_BUFFER, rectBytes, nullptr, GL_STREAM_DRAW);

								// Map and copy rect rows into packed PBO
								void *pboPtr = nglMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, rectBytes,
								    GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
								if (pboPtr)
								{
									for (sint row = 0; row < rectH; ++row)
										memcpy((uint8 *)pboPtr + row * dstStride, src + row * srcStride, dstStride);
									nglUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
								}
							}

#if NL3D_GL3_STREAM_STATS
							if (inStream)
								++_StreamStats.TexturePartStreamRects;
							else if (pixelStream)
								++_StreamStats.TexturePartRefusedRects;
#endif

							// Async upload from the buffer (data is packed, no row padding)
							glTexSubImage2D(GL_TEXTURE_2D, i, x0, y0, rectW, rectH, glSrcFmt, glSrcType, (const GLvoid *)bufferOffset);
						}

					next_mipmap:
						// Next mipmap!!
						// floor .
						x0 = x0 / 2;
						y0 = y0 / 2;
						// ceil.
						x1 = (x1 + 1) / 2;
						y1 = (y1 + 1) / 2;
					}
				}

				// Nothing stays bound as the pixel unpack buffer: GL would take the pixels of
				// the next upload from memory out of it. Reset transient pixel store state.
				_DriverGLStates.bindPixelUnpackBuffer(0);
				glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
				glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
				glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
#endif

				if (builtMipMaps)
					tex.releaseMipMaps();

#if NL3D_GL3_STREAM_STATS
				++_StreamStats.TexturePartUploads;
				_StreamStats.TexturePartBytes += statBytes;
				countTextureUpload(tex, statBytes);
#endif
			}
		}

		// Release, if wanted.
		if (tex.getReleasable())
			tex.release();

		// Basic parameters.
		//==================
		setupTextureBasicParameters(tex);

		// Disable texture 0
		_CurrentTexture[0] = nullptr;
		_CurrentTextureInfoGL[0] = nullptr;
		// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureDisabled);
	}

	// The texture is correctly setuped.
	tex.clearTouched();
	return true;
}

// ***************************************************************************
bool CDriverGL3::uploadTexture (ITexture& tex, CRect& rect, uint8 nNumMipMap)
{
	H_AUTO_OGL(uploadTexture)
	if (tex.TextureDrvShare == nullptr)
		return false; // Texture not created
	if (tex.TextureDrvShare->DrvTexture == nullptr)
		return false; // Texture not created
	if (tex.isTextureCube())
		return false;

	nlassert(nNumMipMap<(uint8)tex.getMipMapCount());

	// validate rect.
	sint x0 = rect.X;
	sint y0 = rect.Y;
	sint x1 = rect.X+rect.Width;
	sint y1 = rect.Y+rect.Height;
	sint w = tex.getWidth (nNumMipMap);
	sint h = tex.getHeight (nNumMipMap);
	clamp (x0, 0, w);
	clamp (y0, 0, h);
	clamp (x1, x0, w);
	clamp (y1, y0, h);

	// bind the texture to upload
	CTextureDrvInfosGL3*	gltext;
	gltext = getTextureGl (tex);

	// system of "backup the previous binded texture" seems to not work with some drivers....
	_DriverGLStates.activeTexture (0);
	// FIXME GL3 TEXTUREMODE CDriverGLStates3::TTextureMode textureMode= CDriverGLStates3::Texture2D;

	// FIXME GL3 TEXTUREMODE if (gltext->TextureMode == GL_TEXTURE_RECTANGLE)
	// FIXME GL3 TEXTUREMODE 	textureMode = CDriverGLStates3::TextureRect;

	// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode (textureMode);
	// Bind this texture, for reload...
	_DriverGLStates.forceBindTexture(gltext->TextureMode, gltext->ID);

	// Transient upload state, not rendering state — see note in setupTexture().
	glPixelStorei (GL_UNPACK_ALIGNMENT, 1);

	bool dummy;
	GLint glfmt = getGlTextureFormat (tex, dummy);
	GLint glSrcFmt = getGlSrcTextureFormat (tex, glfmt);
	GLenum  glSrcType= getGlSrcTextureComponentType(tex,glSrcFmt);

	// If DXTC format
	if (_Extensions.EXTTextureCompressionS3TC && sameDXTCFormat(tex, glfmt))
	{

		sint nUploadMipMaps;
		if (tex.mipMapOn())
			nUploadMipMaps = tex.getMipMapCount();
		else
			nUploadMipMaps = 1;

		uint decalMipMapResize = 0;
		if (_ForceTextureResizePower>0 && tex.allowDegradation() && nUploadMipMaps>1)
		{
			decalMipMapResize = min(_ForceTextureResizePower, (uint)(nUploadMipMaps-1));
		}

		// Compute src compressed size and location
		sint imageSize = (x1-x0)*(y1-y0);
		void *ptr = tex.getPixels(nNumMipMap).getPtr();

		// If DXTC1 or DXTC1A, then 4 bits/texel else 8 bits/texel
		if (glfmt == GL_COMPRESSED_RGB_S3TC_DXT1_EXT || glfmt == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT)
		{
			imageSize /= 2;
			ptr = (uint8*)ptr + y0*w/2 + x0/2;
		}
		else
		{
			ptr = (uint8*)ptr + y0*w + x0;
		}

		// Upload

		if (decalMipMapResize > nNumMipMap)
		{
			_CurrentTexture[0] = nullptr;
			_CurrentTextureInfoGL[0] = nullptr;
			// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode (CDriverGLStates3::TextureDisabled);
			return false;
		}

		nlassert (((x0&3) == 0) && ((y0&3) == 0));
		if ((w>=4) && (h>=4))
		{
			nglCompressedTexSubImage2D(
				GL_TEXTURE_2D, nNumMipMap-decalMipMapResize,
				x0, y0, (x1-x0), (y1-y0), glfmt, imageSize, ptr);
		}
		else
		{
			// The CompressedTexSubImage2DARB function do not work properly if width or height
			// of the mipmap is less than 4 pixel so we use the other form. (its not really time critical
			// to upload 16 bytes so we can do it twice if texture is cut)
			imageSize = tex.getPixels(nNumMipMap).size();
			nglCompressedTexImage2D(
				GL_TEXTURE_2D, nNumMipMap-decalMipMapResize,
										glfmt, w, h, 0, imageSize, ptr);
		}
#if NL3D_GL3_STREAM_STATS
		++_StreamStats.TextureDirectUploads;
		_StreamStats.TextureDirectBytes += (uint64)imageSize;
		countTextureUpload(tex, (uint64)imageSize);
#endif
	}
	else
	{
		// glSrcFmt and ITexture format must be identical
		nlassert (glSrcFmt!=GL_RGBA || tex.getPixelFormat()==CBitmap::RGBA);

		void	*ptr= tex.getPixels(nNumMipMap).getPtr();

		// Transient upload state — see note in setupTexture().
		glPixelStorei (GL_UNPACK_ROW_LENGTH, w);
		glPixelStorei (GL_UNPACK_SKIP_ROWS, y0);
		glPixelStorei (GL_UNPACK_SKIP_PIXELS, x0);
		glTexSubImage2D (GL_TEXTURE_2D, nNumMipMap, x0, y0, x1-x0, y1-y0, glSrcFmt,glSrcType, ptr);

		// Reset transient pixel store state
		glPixelStorei (GL_UNPACK_ROW_LENGTH, 0);
		glPixelStorei (GL_UNPACK_SKIP_ROWS, 0);
		glPixelStorei (GL_UNPACK_SKIP_PIXELS, 0);

#if NL3D_GL3_STREAM_STATS
		{
			// The bytes of a pixel, from the size of the mipmap
			const uint64 pixelSize = (w > 0 && h > 0) ? (uint64)tex.getPixels(nNumMipMap).size() / ((uint64)w * (uint64)h) : 0;
			const uint64 statBytes = (uint64)(x1 - x0) * (uint64)(y1 - y0) * pixelSize;
			++_StreamStats.TextureDirectUploads;
			_StreamStats.TextureDirectBytes += statBytes;
			countTextureUpload(tex, statBytes);
		}
#endif
	}

	// Disable texture 0
	_CurrentTexture[0] = nullptr;
	_CurrentTextureInfoGL[0] = nullptr;
	// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode (CDriverGLStates3::TextureDisabled);

	return true;
}

// ***************************************************************************
bool CDriverGL3::uploadTextureCube(ITexture & /* tex */, CRect & /* rect */, uint8 /* nNumMipMap */, uint8 /* nNumFace */)
{
	// a cube is uploaded whole (setupTextureEx)
	return false;
}

// ***************************************************************************
bool CDriverGL3::activateTexture(uint stage, ITexture *tex)
{
	H_AUTO_OGL(activateTexture)
	// a cube texture without faces has no image: the stage is one without a texture, as the incomplete texture of the
	// legacy OpenGL driver leaves its unit (the programs read the stages from the textures activated here)
	tex = CTextureCube::drawnTexture(tex);
	if (_CurrentTexture[stage] != tex)
	{
		// The unit is made the active one below, and only when something is set on it:
		// a stage that gets no texture, or the one that GL still has on its unit from
		// before the stage was unused, costs no GL call.
		if (tex && tex->TextureDrvShare)
		{
			// get the drv info. should be not NULL.
			CTextureDrvInfosGL3 *gltext;
			gltext = getTextureGl(*tex);

			// Profile, log the use of this texture
			//=========================================
			if (_SumTextureMemoryUsed)
			{
				// Insert the pointer of this texture
				_TextureUsed.insert (gltext);
			}

			if (tex->isTextureCube())
			{
				// setup texture mode, after activeTexture()
				// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureCubeMap);

				// Activate texturing...
				//======================

				// If the shared texture is the same than before, no op.
				if (_CurrentTextureInfoGL[stage] != gltext)
				{
					// Cache setup.
					_CurrentTextureInfoGL[stage] = gltext;

					// setup this texture: bound when the unit does not have it, or to change a parameter of it below
					if (gltext->MagFilter != tex->getMagFilter() || gltext->MinFilter != tex->getMinFilter()
					    || !_DriverGLStates.isTextureBound(stage, GL_TEXTURE_CUBE_MAP, gltext->ID))
					{
						_DriverGLStates.activeTexture(stage);
						_DriverGLStates.bindTexture(GL_TEXTURE_CUBE_MAP, gltext->ID);
					}

					// Change parameters of texture, if necessary.
					//============================================
					if (gltext->MagFilter!= tex->getMagFilter())
					{
						gltext->MagFilter= tex->getMagFilter();
						glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MAG_FILTER, translateMagFilterToGl(gltext));
					}
					if (gltext->MinFilter!= tex->getMinFilter())
					{
						gltext->MinFilter= tex->getMinFilter();
						glTexParameteri(GL_TEXTURE_CUBE_MAP,GL_TEXTURE_MIN_FILTER, translateMinFilterToGl(gltext));
					}
				}
			}
			else
			{
				// setup texture mode, after activeTexture()
				// FIXME GL3 TEXTUREMODE CDriverGLStates3::TTextureMode textureMode= CDriverGLStates3::Texture2D;
				// FIXME GL3 TEXTUREMODE if (gltext->TextureMode == GL_TEXTURE_RECTANGLE)
				// FIXME GL3 TEXTUREMODE 	textureMode = CDriverGLStates3::TextureRect;
				// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(/*CDriverGLStates3::Texture2D*/textureMode);

				// Activate texture...
				//======================

				// If the shared texture is the same than before, no op.
				if (_CurrentTextureInfoGL[stage] != gltext)
				{
					// Cache setup.
					_CurrentTextureInfoGL[stage]= gltext;

					// setup this texture: bound when the unit does not have it, or to change a parameter of it below
					if (gltext->WrapS != tex->getWrapS() || gltext->WrapT != tex->getWrapT()
					    || gltext->MagFilter != tex->getMagFilter() || gltext->MinFilter != tex->getMinFilter()
					    || !_DriverGLStates.isTextureBound(stage, gltext->TextureMode, gltext->ID))
					{
						_DriverGLStates.activeTexture(stage);
						_DriverGLStates.bindTexture(gltext->TextureMode, gltext->ID);
					}

					// Change parameters of texture, if necessary.
					//============================================
					if (gltext->WrapS!= tex->getWrapS())
					{
						gltext->WrapS= tex->getWrapS();
						glTexParameteri(gltext->TextureMode,GL_TEXTURE_WRAP_S, translateWrapToGl(gltext->WrapS, _Extensions));
					}
					if (gltext->WrapT!= tex->getWrapT())
					{
						gltext->WrapT= tex->getWrapT();
						glTexParameteri(gltext->TextureMode,GL_TEXTURE_WRAP_T, translateWrapToGl(gltext->WrapT, _Extensions));
					}
					if (gltext->MagFilter!= tex->getMagFilter())
					{
						gltext->MagFilter= tex->getMagFilter();
						glTexParameteri(gltext->TextureMode,GL_TEXTURE_MAG_FILTER, translateMagFilterToGl(gltext));
					}
					if (gltext->MinFilter!= tex->getMinFilter())
					{
						gltext->MinFilter= tex->getMinFilter();
						glTexParameteri(gltext->TextureMode,GL_TEXTURE_MIN_FILTER, translateMinFilterToGl(gltext));
					}
				}
			}
		}
		else
		{
			// Force no texturing for this stage. Deliberately cache-only:
			// the GL binding is left in place (deferred state; avoids bind
			// churn when materials alternate stage counts, and direct-bound
			// textures such as shadow maps must survive material stage
			// disables). The WebGL rendering-feedback-loop invariant (an
			// FBO-attached texture must not stay bound to a sampler unit)
			// is established in setRenderTarget, which unbinds all units
			// through the GL states cache when a render target is bound.
			_CurrentTextureInfoGL[stage] = nullptr;
			// setup texture mode, after activeTexture()
			// FIXME GL3 TEXTUREMODE _DriverGLStates.setTextureMode(CDriverGLStates3::TextureDisabled);

			/*if (_Extensions.ATITextureEnvCombine3)
			{
				// very strange bug with ATI cards : when a texture is set to NULL at a stage, the stage is still active sometimes...
				activateTexEnvMode(stage, _TexEnvReplace); // set the whole stage to replace fix the problem
			}*/
		}

		_CurrentTexture[stage]= tex;
	}

	return true;
}


// This maps the CMaterial::TTexOperator
static	const	GLenum	OperatorLUT[9]= { GL_REPLACE, GL_MODULATE, GL_ADD, GL_ADD_SIGNED_EXT, GL_INTERPOLATE_EXT, GL_INTERPOLATE_EXT, GL_INTERPOLATE_EXT, GL_INTERPOLATE_EXT, GL_BUMP_ENVMAP_ATI };

// This maps the CMaterial::TTexSource
static	const	GLenum	SourceLUT[4]= { GL_TEXTURE, GL_PREVIOUS_EXT, GL_PRIMARY_COLOR_EXT, GL_CONSTANT_EXT };

// This maps the CMaterial::TTexOperand
static	const	GLenum	OperandLUT[4]= { GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA };

// This maps the CMaterial::TTexOperator, used for openGL Arg2 setup.
static	const	GLenum	InterpolateSrcLUT[8]= { GL_TEXTURE, GL_TEXTURE, GL_TEXTURE, GL_TEXTURE, GL_TEXTURE, GL_PREVIOUS_EXT, GL_PRIMARY_COLOR_EXT, GL_CONSTANT_EXT };
/*
// ***************************************************************************
void		CDriverGL3::forceActivateTexEnvMode(uint stage, const CMaterial::CTexEnv  &env)
{
	H_AUTO_OGL(forceActivateTexEnvMode)
	// cache mgt.
	_CurrentTexEnv[stage].EnvPacked= env.EnvPacked;
	// Disable Special tex env f().
	//_CurrentTexEnvSpecial[stage]= TexEnvSpecialDisabled;
}
*//*
// ***************************************************************************
void		CDriverGL3::activateTexEnvColor(uint stage, NLMISC::CRGBA col)
{
	H_AUTO_OGL(CDriverGL3_activateTexEnvColor)
	if (col != _CurrentTexEnv[stage].ConstantColor)
	{
		forceActivateTexEnvColor(stage, col);
	}
}*/
/*
// ***************************************************************************
void		CDriverGL3::activateTexEnvMode(uint stage, const CMaterial::CTexEnv  &env)
{
	H_AUTO_OGL(CDriverGL3_activateTexEnvMode)
	// If a special Texture environnement is setuped, or if not the same normal texture environnement,
	// must setup a new normal Texture environnement.
	if (_CurrentTexEnvSpecial[stage] != TexEnvSpecialDisabled || _CurrentTexEnv[stage].EnvPacked!= env.EnvPacked)
	{
		forceActivateTexEnvMode(stage, env);
	}
}*/

/*
// ***************************************************************************
void		CDriverGL3::activateTexEnvColor(uint stage, const CMaterial::CTexEnv  &env)
{
	H_AUTO_OGL(CDriverGL3_activateTexEnvColor)
	if (_CurrentTexEnv[stage].ConstantColor!= env.ConstantColor)
	{
		forceActivateTexEnvColor(stage, env);
	}
}
*/

// ***************************************************************************
void		CDriverGL3::forceDXTCCompression(bool dxtcComp)
{
	H_AUTO_OGL(CDriverGL3_forceDXTCCompression)
	_ForceDXTCCompression= dxtcComp;
}

// ***************************************************************************
void		CDriverGL3::setAnisotropicFilter(sint filtering)
{
	H_AUTO_OGL(CDriverGL3_setAnisotropicFiltering);

	if (!_Extensions.EXTTextureFilterAnisotropic) return;

	if (filtering < 0 || filtering > _Extensions.EXTTextureFilterAnisotropicMaximum)
	{
		// set maximum value for anisotropic filter
		_AnisotropicFilter = _Extensions.EXTTextureFilterAnisotropicMaximum;
	}
	else
	{
		// set specified value for anisotropic filter
		_AnisotropicFilter = filtering;
	}
}

// ***************************************************************************
uint		CDriverGL3::getAnisotropicFilter() const
{
	H_AUTO_OGL(CDriverGL3_getAnisotropicFilter);

	return (uint)_AnisotropicFilter;
}

// ***************************************************************************
uint		CDriverGL3::getAnisotropicFilterMaximum() const
{
	H_AUTO_OGL(CDriverGL3_getAnisotropicFilterMaximum);

	return (uint)_Extensions.EXTTextureFilterAnisotropicMaximum;
}

// ***************************************************************************
void		CDriverGL3::forceTextureResize(uint divisor)
{
	H_AUTO_OGL(CDriverGL3_forceTextureResize)
	clamp(divisor, 1U, 256U);

	// 16 -> 4.
	_ForceTextureResizePower= getPowerOf2(divisor);
}


// ***************************************************************************
void		CDriverGL3::swapTextureHandle(ITexture &tex0, ITexture &tex1)
{
	H_AUTO_OGL(CDriverGL3_swapTextureHandle)
	// ensure creation of both texture
	setupTexture(tex0);
	setupTexture(tex1);

	// avoid any problem, disable all textures
	for (uint stage = 0; stage < std::min(_Extensions.MaxFragmentTextureImageUnits, (GLint)IDRV_PROGRAM_MAXSAMPLERS); ++stage)
	{
		activateTexture(stage, nullptr);
	}

	// get the handle.
	CTextureDrvInfosGL3	*t0= getTextureGl(tex0);
	CTextureDrvInfosGL3	*t1= getTextureGl(tex1);

	/* Swap contents. Can't swap directly the pointers cause would have to change all CTextureDrvShare which point on
		Can't do swap(*t0, *t1), because must keep the correct _DriverIterator
	*/
	swap(t0->ID, t1->ID);
	swap(t0->MipMap, t1->MipMap);
	swap(t0->Compressed, t1->Compressed);
	swap(t0->TextureMemory, t1->TextureMemory);
	swap(t0->WrapS, t1->WrapS);
	swap(t0->WrapT, t1->WrapT);
	swap(t0->MagFilter, t1->MagFilter);
	swap(t0->MinFilter, t1->MinFilter);
	swap(t0->TextureMode, t1->TextureMode);
	swap(t0->FBOId, t1->FBOId);
	swap(t0->DepthStencilFBO, t1->DepthStencilFBO);
	swap(t0->InitFBO, t1->InitFBO);
	// swap(t0->AttachDepthStencil, t1->AttachDepthStencil); ?
}


// ***************************************************************************
uintptr_t CDriverGL3::getTextureHandle(const ITexture &tex)
{
	H_AUTO_OGL(CDriverGL3_getTextureHandle)
	// If DrvShare not setuped
	if (!tex.TextureDrvShare)
		return 0;

	// If DrvInfo not setuped
	const CTextureDrvInfosGL3	*t0= (const CTextureDrvInfosGL3*)(const ITextureDrvInfos*)(tex.TextureDrvShare->DrvTexture);
	if (!t0)
		return 0;

	return t0->ID;
}

// ***************************************************************************

/*
	GL 3.3: render to texture always uses FBOs.
	setRenderTarget (tex) activates the FBO for the texture and sets the viewport.
	setRenderTarget (NULL) deactivates the FBO and restores the viewport.
 */

bool CDriverGL3::setRenderTarget (ITexture *tex, uint32 x, uint32 y, uint32 width, uint32 height, uint32 mipmapLevel, uint32 cubeFace)
{
	H_AUTO_OGL(CDriverGL3_setRenderTarget)

	// make backup of offscreen buffer to old texture if not using FBOs
	if (!_RenderTargetFBO && _TextureTarget && _TextureTargetUpload && (_TextureTarget != tex || _TextureTargetCubeFace != cubeFace))
	{
		// Flush it
		copyFrameBufferToTexture (_TextureTarget, _TextureTargetLevel, _TextureTargetX, _TextureTargetY, 0,
			0, _TextureTargetWidth, _TextureTargetHeight, _TextureTargetCubeFace);
	}

	// Set a new texture as render target ?
	if (tex)
	{
		// Check the texture is a render target
		nlassertex (tex->getRenderTarget(), ("The texture must be a render target. Call ITexture::setRenderTarget(true)."));

		// Use FBO path for CTextureOffscreen (bloom, FXAA, water env maps).
		// CTextureMem (shadows, clouds) uses legacy copy-from-framebuffer path.
		if (tex->isOffscreenTexture())
		{
			// A texture without area has no image (setupTextureEx uploads nothing for it), and a frame buffer
			// that has it attached is never complete: it is refused before anything is allocated for it, and
			// the render target stays what it is
			if (tex->getWidth() == 0 || tex->getHeight() == 0)
			{
				if (!m_ZeroAreaRenderTargetReported)
				{
					m_ZeroAreaRenderTargetReported = true;
					nlwarning("3D: A render target of %ux%u pixels was asked for; a render target needs an area, it is not set (reported once)", tex->getWidth(), tex->getHeight());
				}
				return false;
			}

			getViewport(_OldViewport);

			if (!width) width = tex->getWidth();
			if (!height) height = tex->getHeight();

			_RenderTargetFBO = tex;

			// Unbind all texture units: the target texture may still be
			// bound as a sampler from an earlier draw, and WebGL/ANGLE
			// treats that as a rendering feedback loop, silently dropping
			// every draw call into the FBO (desktop GL does not enforce
			// this, making the failure GLES-specific). Unbind through the
			// GL states cache, not activateTexture(stage, NULL): texture
			// setup/upload paths can leave a texture GL-bound while
			// _CurrentTexture[] already says NULL, which would defeat the
			// unbind exactly on the frame a render target is (re)created.
			for (uint stage = 0; stage < (uint)IDRV_PROGRAM_MAXSAMPLERS; ++stage)
			{
				_DriverGLStates.unbindTexture(stage);
				_CurrentTexture[stage] = nullptr;
				_CurrentTextureInfoGL[stage] = nullptr;
			}

			CViewport newVP;
			newVP.init(0, 0, (float)width / (float)tex->getWidth(),
			                  (float)height / (float)tex->getHeight());
			setupViewport(newVP);

			return activeFrameBufferObject(tex);
		}

		// Legacy path: backup parameters for copy-from-framebuffer
		_TextureTargetLevel = mipmapLevel;
		_TextureTargetX = x;
		_TextureTargetY = y;
		_TextureTargetWidth = width;
		_TextureTargetHeight = height;
		_TextureTargetUpload = true;
		_TextureTargetCubeFace = cubeFace;
	}
	else if (_RenderTargetFBO)
	{
		activeFrameBufferObject(nullptr);
		setupViewport(_OldViewport);
		_OldViewport = _CurrViewport;

		_RenderTargetFBO = nullptr;
		return false;
	}

	// Backup the texture
	_TextureTarget = tex;

	// Update the viewport
	setupViewport (_CurrViewport);

	// Update the scissor
	setupScissor (_CurrScissor);

	_RenderTargetFBO = nullptr;
	_OldViewport = _CurrViewport;

	return true;
}

// ***************************************************************************

bool CDriverGL3::copyTargetToTexture (ITexture *tex,
												 uint32 offsetx,
												 uint32 offsety,
												 uint32 x,
												 uint32 y,
												 uint32 width,
												 uint32 height,
		                                         uint32 mipmapLevel)
{
	H_AUTO_OGL(CDriverGL3_copyTargetToTexture)
	if (!_TextureTarget)
		return false;
	_TextureTargetUpload = false;
	if ((width == 0) || (height == 0))
	{
		uint32 _width;
		uint32 _height;
		getRenderTargetSize (_width, _height);
		if (width == 0)
			width = _width;
		if (height == 0)
			height = _height;
	}
	copyFrameBufferToTexture(tex, mipmapLevel, offsetx, offsety, x, y, width, height);
	return true;
}

// ***************************************************************************

bool CDriverGL3::getRenderTargetSize (uint32 &width, uint32 &height)
{
	H_AUTO_OGL(CDriverGL3_getRenderTargetSize)
	NLMISC::CSmartPtr<ITexture> tex = _RenderTargetFBO ? _RenderTargetFBO : (_TextureTarget ? _TextureTarget : nullptr);
	if (tex)
	{
		width = tex->getWidth();
		height = tex->getHeight();
	}
	else
	{
		getWindowSize(width, height);
	}

	return false;
}

// ***************************************************************************

} // NLDRIVERGL3
} // NL3D
