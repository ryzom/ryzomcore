// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013-2014  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "std3d.h"

// NEL3D
#include "nel/3d/u_driver.h"
#include "nel/3d/u_scene.h"
#include "nel/3d/u_camera.h"

//3D
#include "nel/3d/driver_user.h"
#include "nel/3d/texture_offscreen.h"
#include "nel/3d/texture_user.h"

#include "nel/3d/bloom_effect.h"
#include "nel/3d/vertex_program.h"
#include "nel/3d/uniform_buffer_format.h"
#include "nel/3d/uniform_buffer.h"


using namespace NLMISC;
using namespace NL3D;
using namespace std;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{


// vertex program used to blur texture
static const char *TextureOffset =
"!!VP1.0																	\n\
	MOV o[COL0].x, c[8].x;	          										\n\
	MOV o[COL0].y, c[8].y;	          										\n\
	MOV o[COL0].z, c[8].z;	          										\n\
	MOV o[COL0].w, c[8].w;	          										\n\
	MOV o[HPOS].x, v[OPOS].x;												\n\
	MOV o[HPOS].y, v[OPOS].y;												\n\
	MOV o[HPOS].z, v[OPOS].z;												\n\
	MOV o[HPOS].w, c[9].w;													\n\
	ADD o[TEX0], v[TEX0], c[10];											\n\
	ADD o[TEX1], v[TEX0], c[11];											\n\
	ADD o[TEX2], v[TEX0], c[12];											\n\
	ADD o[TEX3], v[TEX0], c[13];											\n\
	END \n";

// GLSL 330 version of the same vertex program for the GL3 driver.
// Varying locations follow TAttribOffset: diffuseColor=3, texCoord0-3=8-11.
static const char *TextureOffsetGLSL =
	"#version 330\n"
	"#extension GL_ARB_separate_shader_objects : enable\n"
	"\n"
	"out gl_PerVertex { vec4 gl_Position; };\n"
	"\n"
	"layout(location = 0) in vec4 vposition;\n"
	"layout(location = 8) in vec4 vtexCoord0;\n"
	"\n"
	"layout(location = 3) smooth out vec4 diffuseColor;\n"
	"layout(location = 8) smooth out vec4 texCoord0;\n"
	"layout(location = 9) smooth out vec4 texCoord1;\n"
	"layout(location = 10) smooth out vec4 texCoord2;\n"
	"layout(location = 11) smooth out vec4 texCoord3;\n"
	"\n"
	"uniform vec4 color;\n"
	"uniform vec4 posW;\n"
	"uniform vec2 offset0;\n"
	"uniform vec2 offset1;\n"
	"uniform vec2 offset2;\n"
	"uniform vec2 offset3;\n"
	"\n"
	"void main()\n"
	"{\n"
	"  gl_Position = vec4(vposition.xyz, posW.w);\n"
	"  diffuseColor = clamp(color, 0.0, 1.0);\n"
	"  texCoord0 = vec4(vtexCoord0.xy + offset0, 0.0, 0.0);\n"
	"  texCoord1 = vec4(vtexCoord0.xy + offset1, 0.0, 0.0);\n"
	"  texCoord2 = vec4(vtexCoord0.xy + offset2, 0.0, 0.0);\n"
	"  texCoord3 = vec4(vtexCoord0.xy + offset3, 0.0, 0.0);\n"
	"}\n";

// Pipeline-stage UBO body for Bloom VP.
// All params come from NlBloom user UBO (UBBindingVertexProgram).
static const char *TextureOffsetGLSL_UBO =
	"#version 300 es\n"
	"precision highp float;\n"
	"precision highp int;\n"
	"layout(location = 0) in vec4 vposition;\n"
	"layout(location = 8) in vec4 vtexCoord0;\n"
	"smooth out vec4 diffuseColor;\n"
	"smooth out vec4 texCoord0;\n"
	"smooth out vec4 texCoord1;\n"
	"smooth out vec4 texCoord2;\n"
	"smooth out vec4 texCoord3;\n"
	"// color, posW, offset0-3 from NlBloom UBO\n"
	"void main()\n"
	"{\n"
	"  gl_Position = vec4(vposition.xyz, posW.w);\n"
	"  diffuseColor = clamp(color, 0.0, 1.0);\n"
	"  texCoord0 = vec4(vtexCoord0.xy + offset0, 0.0, 0.0);\n"
	"  texCoord1 = vec4(vtexCoord0.xy + offset1, 0.0, 0.0);\n"
	"  texCoord2 = vec4(vtexCoord0.xy + offset2, 0.0, 0.0);\n"
	"  texCoord3 = vec4(vtexCoord0.xy + offset3, 0.0, 0.0);\n"
	"}\n";

// Bloom VP UBO format and offsets
struct CBloomUBOOffsets
{
	sint Color;
	sint PosW;
	sint Offset[4];
};
static CBloomUBOOffsets s_BloomUBOOffsets;
static NLMISC::CSmartPtr<CUniformBufferFormat> s_BloomUBFormat;
static NLMISC::CSmartPtr<CUniformBuffer> s_BloomUB;

class CVertexProgramTextureOffset : public CVertexProgram
{
public:
	struct CIdx
	{
		uint Color;
		uint PosW;
		uint Offset[4];
	};

	CVertexProgramTextureOffset(const char *nelvp) : CVertexProgram(nelvp) { }

	virtual void buildInfo() NL_OVERRIDE
	{
		CVertexProgram::buildInfo();
		if (source() && source()->Features.OnlyUBOs)
			return;
		if (profile() == nelvp || profile() == arbvp1 || profile() == vs_2_0)
		{
			m_Idx.Color = 8;
			m_Idx.PosW = 9;
			m_Idx.Offset[0] = 10;
			m_Idx.Offset[1] = 11;
			m_Idx.Offset[2] = 12;
			m_Idx.Offset[3] = 13;
		}
		else
		{
			m_Idx.Color = getUniformIndex("color");
			m_Idx.PosW = getUniformIndex("posW");
			m_Idx.Offset[0] = getUniformIndex("offset0");
			m_Idx.Offset[1] = getUniformIndex("offset1");
			m_Idx.Offset[2] = getUniformIndex("offset2");
			m_Idx.Offset[3] = getUniformIndex("offset3");
		}
	}

	const CIdx &idx() const { return m_Idx; }

private:
	CIdx m_Idx;
};

static NLMISC::CSmartPtr<CVertexProgramTextureOffset> TextureOffsetVertexProgram; // STATIC GPU RESOURCE: Blocks multiple driver instances


//-----------------------------------------------------------------------------------------------------------

CBloomEffect::CBloomEffect()
{
	if (!TextureOffsetVertexProgram)
	{
		TextureOffsetVertexProgram = new CVertexProgramTextureOffset(TextureOffset);

		// Build Bloom VP UBO format (once)
		if (!s_BloomUBFormat)
		{
			CUniformBufferFormat *fmt = new CUniformBufferFormat();
			fmt->Name = "NlBloom";
			s_BloomUBOOffsets.Color = fmt->push("color", CUniformBufferFormat::FloatVec4);
			s_BloomUBOOffsets.PosW = fmt->push("posW", CUniformBufferFormat::FloatVec4);
			s_BloomUBOOffsets.Offset[0] = fmt->push("offset0", CUniformBufferFormat::FloatVec2);
			s_BloomUBOOffsets.Offset[1] = fmt->push("offset1", CUniformBufferFormat::FloatVec2);
			s_BloomUBOOffsets.Offset[2] = fmt->push("offset2", CUniformBufferFormat::FloatVec2);
			s_BloomUBOOffsets.Offset[3] = fmt->push("offset3", CUniformBufferFormat::FloatVec2);
			s_BloomUBFormat = fmt;
			s_BloomUB = new CUniformBuffer();
			s_BloomUB->Format = *fmt;
		}

		// glsl300esv — pipeline stage UBO source (preferred for linked program path)
		{
			IProgram::CSource *src = new IProgram::CSource();
			src->Profile = CVertexProgram::glsl300esv;
			src->Features.OnlyUBOs = true;
			src->UniformBufferFormats[UBBindingVertexProgram] = s_BloomUBFormat;
			src->DisplayName = "TextureOffset/glsl300esv/UBO";
			src->Features.VPVertexFormat = CVertexBuffer::TexCoord0Flag
				| CVertexBuffer::TexCoord1Flag | CVertexBuffer::TexCoord2Flag
				| CVertexBuffer::TexCoord3Flag;
			src->setSourcePtr(TextureOffsetGLSL_UBO);
			TextureOffsetVertexProgram->addSource(src);
		}

		// glsl330v — SSO fallback
		{
			IProgram::CSource *glslSrc = new IProgram::CSource();
			glslSrc->Profile = CVertexProgram::glsl330v;
			glslSrc->DisplayName = "TextureOffset/glsl330v";
			glslSrc->setSourcePtr(TextureOffsetGLSL);
			glslSrc->Features.VPVertexFormat = CVertexBuffer::TexCoord0Flag
				| CVertexBuffer::TexCoord1Flag | CVertexBuffer::TexCoord2Flag
				| CVertexBuffer::TexCoord3Flag;
			TextureOffsetVertexProgram->addSource(glslSrc);
		}
	}

	_Driver = nullptr;
	_Scene = nullptr;
	_SquareBloom = true;
	_DensityBloom = 128;
	_Init = false;

	_BlurFinalTex = nullptr;
	_BlurHorizontalTex = nullptr;
}

//-----------------------------------------------------------------------------------------------------------

CBloomEffect::~CBloomEffect()
{
	if (_Init)
	{
		if (!_DisplayBlurMat.empty())
		{
			if (_Driver) _Driver->deleteMaterial(_DisplayBlurMat);
		}

		if (!_DisplaySquareBlurMat.empty())
		{
			if (_Driver) _Driver->deleteMaterial(_DisplaySquareBlurMat);
		}

		if (!_BlurMat.empty())
		{
			if (_Driver) _Driver->deleteMaterial(_BlurMat);
		}
	}
}

//-----------------------------------------------------------------------------------------------------------

void CBloomEffect::init()
{
	if (!((CDriverUser *)_Driver)->getDriver()->supportBloomEffect())
		return;

	CDriverUser *dru = static_cast<CDriverUser *>(_Driver);
	IDriver *drv = dru->getDriver();

	_BlurWidth = 256;
	_BlurHeight = 256;

	// initialize blur material
	_BlurMat = _Driver->createMaterial();
	CMaterial * matObject = _BlurMat.getObjectPtr();
	_BlurMat.initUnlit();
	_BlurMat.setColor(CRGBA::White);
	_BlurMat.setBlend (false);
	_BlurMat.setAlphaTest (false);
	matObject->setBlendFunc (CMaterial::one, CMaterial::zero);
	matObject->setZWrite(false);
	matObject->setZFunc(CMaterial::always);
	matObject->setDoubleSided(true);

	// initialize stages of fixed pipeline
	CRGBA constantCol1(85, 85, 85, 85);
	CRGBA constantCol2(43, 43, 43, 43);
	// stage 0
	matObject->texConstantColor(0, constantCol1);
	matObject->texEnvOpRGB(0, CMaterial::Modulate);
	matObject->texEnvArg0RGB(0, CMaterial::Texture, CMaterial::SrcColor);
	matObject->texEnvArg1RGB(0, CMaterial::Constant, CMaterial::SrcColor);

	// stage 1
	matObject->texConstantColor(1, constantCol2);
	matObject->texEnvOpRGB(1, CMaterial::Mad);
	matObject->texEnvArg0RGB(1, CMaterial::Texture, CMaterial::SrcColor);
	matObject->texEnvArg1RGB(1, CMaterial::Constant, CMaterial::SrcColor);
	matObject->texEnvArg2RGB(1, CMaterial::Previous, CMaterial::SrcColor);

	// stage 2
	matObject->texConstantColor(2, constantCol1);
	matObject->texEnvOpRGB(2, CMaterial::Mad);
	matObject->texEnvArg0RGB(2, CMaterial::Texture, CMaterial::SrcColor);
	matObject->texEnvArg1RGB(2, CMaterial::Constant, CMaterial::SrcColor);
	matObject->texEnvArg2RGB(2, CMaterial::Previous, CMaterial::SrcColor);

	// stage 3
	matObject->texConstantColor(3, constantCol2);
	matObject->texEnvOpRGB(3, CMaterial::Mad);
	matObject->texEnvArg0RGB(3, CMaterial::Texture, CMaterial::SrcColor);
	matObject->texEnvArg1RGB(3, CMaterial::Constant, CMaterial::SrcColor);
	matObject->texEnvArg2RGB(3, CMaterial::Previous, CMaterial::SrcColor);

	// initialize linear blur material
	_DisplayBlurMat = _Driver->createMaterial();
	CMaterial * matObjectFinal = _DisplayBlurMat.getObjectPtr();
	_DisplayBlurMat.initUnlit();
	_DisplayBlurMat.setColor(CRGBA::White);
	matObjectFinal->setBlend(true);
	matObjectFinal->setBlendFunc(CMaterial::one, CMaterial::invsrccolor);
	matObjectFinal->setZWrite(false);
	matObjectFinal->setZFunc(CMaterial::always);
	matObjectFinal->setDoubleSided(true);

	// matObjectFinal->setTexture(0, _BlurFinalTex);
	matObjectFinal->texEnvOpRGB(0, CMaterial::Modulate);
	matObjectFinal->texEnvArg0RGB(0, CMaterial::Texture, CMaterial::SrcColor);
	matObjectFinal->texEnvArg1RGB(0, CMaterial::Constant, CMaterial::SrcColor);

	// initialize square blur material
	_DisplaySquareBlurMat = _Driver->createMaterial();
	matObjectFinal = _DisplaySquareBlurMat.getObjectPtr();
	_DisplaySquareBlurMat.initUnlit();
	_DisplaySquareBlurMat.setColor(CRGBA::White);
	matObjectFinal->setBlend(true);
	matObjectFinal->setBlendFunc(CMaterial::one, CMaterial::invsrccolor);
	matObjectFinal->setZWrite(false);
	matObjectFinal->setZFunc(CMaterial::always);
	matObjectFinal->setDoubleSided(true);

	matObjectFinal->texEnvOpRGB(0, CMaterial::Modulate);
	matObjectFinal->texEnvArg0RGB(0, CMaterial::Texture, CMaterial::SrcColor);
	matObjectFinal->texEnvArg1RGB(0, CMaterial::Constant, CMaterial::SrcColor);

	matObjectFinal->texEnvOpRGB(1, CMaterial::Modulate);
	matObjectFinal->texEnvArg0RGB(1, CMaterial::Texture, CMaterial::SrcColor);
	matObjectFinal->texEnvArg1RGB(1, CMaterial::Previous, CMaterial::SrcColor);

	// initialize quads
	_BlurQuad.V0 = CVector(-1.f, -1.f,	0.5f);
	_BlurQuad.V1 = CVector(1.f,	 -1.f,	0.5f);
	_BlurQuad.V2 = CVector(1.f,	 1.f,	0.5f);
	_BlurQuad.V3 = CVector(-1.f, 1.f,	0.5f);
	if (drv->textureCoordinateAlternativeMode())
	{
		_BlurQuad.Uv0 = CUV(0.f, 1.f);
		_BlurQuad.Uv1 = CUV(1.f, 1.f);
		_BlurQuad.Uv2 = CUV(1.f, 0.f);
		_BlurQuad.Uv3 = CUV(0.f, 0.f);
	}
	else
	{
		_BlurQuad.Uv0 = CUV(0.f, 0.f);
		_BlurQuad.Uv1 = CUV(1.f, 0.f);
		_BlurQuad.Uv2 = CUV(1.f, 1.f);
		_BlurQuad.Uv3 = CUV(0.f, 1.f);
	}

	_Init = true;
}

//-----------------------------------------------------------------------------------------------------------

void CBloomEffect::applyBloom()
{
	if (!((CDriverUser *)_Driver)->getDriver()->supportBloomEffect())
		return;

	// don't activate bloom when PolygonMode is different from Filled
	if (_Driver->getPolygonMode() != UDriver::Filled) return;

	if (_Driver->getWindowWidth()==0 || _Driver->getWindowHeight()==0)
		return;

	if (!_Init)
		init();

	CDriverUser *dru = static_cast<CDriverUser *>(_Driver);
	IDriver *drv = dru->getDriver();

	// where the display refuses the program of the passes there is no bloom, as with a driver that has none
	if (!drv->compileVertexProgram(TextureOffsetVertexProgram))
		return;

	// backup
	bool fogEnabled = _Driver->fogEnabled();
	_Driver->enableFog(false);

	NL3D::ITexture *renderTarget = drv->getRenderTarget();
	nlassert(renderTarget);
	nlassert(renderTarget->isOffscreenTexture());

	uint width = renderTarget->getWidth();
	uint height = renderTarget->getHeight();
	nlassert(renderTarget->getUploadFormat() == ITexture::Auto);

	if (width >= 256) _BlurWidth = 256;
	else _BlurWidth = raiseToNextPowerOf2(width) / 2;
	if (height >= 256) _BlurHeight = 256;
	else _BlurHeight = raiseToNextPowerOf2(height) / 2;
	// half the size of a render target of one pixel is no pixel: the blur textures keep an area
	if (_BlurWidth == 0) _BlurWidth = 1;
	if (_BlurHeight == 0) _BlurHeight = 1;

	nlassert(!_BlurFinalTex);
	_BlurFinalTex = _Driver->getRenderTargetManager().getRenderTarget(_BlurWidth, _BlurHeight, false);
	nlassert(!_BlurHorizontalTex);
	_BlurHorizontalTex = _Driver->getRenderTargetManager().getRenderTarget(_BlurWidth, _BlurHeight, false);

	_DisplayBlurMat.getObjectPtr()->setTexture(0, _BlurFinalTex->getITexture());
	_DisplaySquareBlurMat.getObjectPtr()->setTexture(0, _BlurFinalTex->getITexture());
	_DisplaySquareBlurMat.getObjectPtr()->setTexture(1, _BlurFinalTex->getITexture());

	CTextureUser texNull;
	dru->setRenderTarget(texNull);

	// Stretch original render target into blur texture
	CTextureUser txt1(renderTarget);
	CTextureUser txt2(_BlurFinalTex->getITexture());
	CRect rect1(0, 0, width, height);
	CRect rect2(0, 0, _BlurWidth, _BlurHeight);
	dru->stretchRect(_Scene, txt1, rect1, txt2, rect2);
	_Driver->setMatrixMode2D11();

	// horizontal blur pass
	doBlur(true);

	// vertical blur pass
	doBlur(false);

	// apply blur with a blend operation
	drv->setRenderTarget(renderTarget);
	_Driver->setMatrixMode2D11();
	applyBlur();

	// cleanup material texture references
	_DisplayBlurMat.getObjectPtr()->setTexture(0, nullptr);
	_DisplaySquareBlurMat.getObjectPtr()->setTexture(0, nullptr);
	_DisplaySquareBlurMat.getObjectPtr()->setTexture(1, nullptr);
	_BlurMat.getObjectPtr()->setTexture(0, nullptr);
	_BlurMat.getObjectPtr()->setTexture(1, nullptr);
	_BlurMat.getObjectPtr()->setTexture(2, nullptr);
	_BlurMat.getObjectPtr()->setTexture(3, nullptr);

	// restore
	_Driver->enableFog(fogEnabled);

	// recycle render targets
	_Driver->getRenderTargetManager().recycleRenderTarget(_BlurFinalTex);
	_BlurFinalTex = nullptr;
	_Driver->getRenderTargetManager().recycleRenderTarget(_BlurHorizontalTex);
	_BlurHorizontalTex = nullptr;
}

//-----------------------------------------------------------------------------------------------------------

void CBloomEffect::applyBlur()
{
	NL3D::IDriver *drvInternal = ((CDriverUser *) _Driver)->getDriver();

	// initialize vertex program
	drvInternal->activeVertexProgram(TextureOffsetVertexProgram);
	bool vpUBO = TextureOffsetVertexProgram->source() && TextureOffsetVertexProgram->source()->Features.OnlyUBOs;
	if (vpUBO)
	{
		s_BloomUB->lock();
		s_BloomUB->set(s_BloomUBOOffsets.Color, 255.f, 255.f, 255.f, 255.f);
		s_BloomUB->set(s_BloomUBOOffsets.PosW, 0.0f, 0.f, 0.f, 1.f);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[0], 0.f, 0.f);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[1], 0.f, 0.f);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[2], 0.f, 0.f);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[3], 0.f, 0.f);
		s_BloomUB->unlock();
		drvInternal->bindUniformBuffer(UBBindingVertexProgram, s_BloomUB);
	}
	else
	{
		drvInternal->setUniform4f(IDriver::VertexProgram, TextureOffsetVertexProgram->idx().Color, 255.f, 255.f, 255.f, 255.f);
		drvInternal->setUniform4f(IDriver::VertexProgram, TextureOffsetVertexProgram->idx().PosW, 0.0f, 0.f, 0.f, 1.f);
	}

	// initialize blur material
	UMaterial displayBlurMat;
	if(_SquareBloom)
	{
		displayBlurMat = _DisplaySquareBlurMat;
	}
	else
	{
		displayBlurMat = _DisplayBlurMat;
	}
	CMaterial * matObjectFinal = displayBlurMat.getObjectPtr();

	uint8 d = _DensityBloom;
	CRGBA constCoeff(d, d, d, d);
	matObjectFinal->texConstantColor(0, constCoeff);

	// display quad
	_Driver->drawQuad(_BlurQuad, displayBlurMat);

	// disable vertex program
	drvInternal->activeVertexProgram(nullptr);
	if (vpUBO) drvInternal->bindUniformBuffer(UBBindingVertexProgram, nullptr);
}

//-----------------------------------------------------------------------------------------------------------

void CBloomEffect::doBlur(bool horizontalBlur)
{
	CVector2f blurVec;
	ITexture * startTexture;
	ITexture * endTexture;

	// set displayed texture and render target texture of the pass
	if (horizontalBlur)
	{
		blurVec = CVector2f(1.f, 0.f);
		startTexture = _BlurFinalTex->getITexture();
		endTexture = _BlurHorizontalTex->getITexture();
	}
	else
	{
		blurVec = CVector2f(0.f, 1.f);
		startTexture = _BlurHorizontalTex->getITexture();
		endTexture = _BlurFinalTex->getITexture();
	}

	NL3D::IDriver *drvInternal = ((CDriverUser *) _Driver)->getDriver();
	CTextureUser txt(endTexture);
	// initialize render target
	if(!((CDriverUser *) _Driver)->setRenderTarget(txt, 0, 0, _BlurWidth, _BlurHeight))
	{
		nlwarning("setRenderTarget return false with blur texture for bloom effect\n");
		return;
	}
	_Driver->setMatrixMode2D11();

	// initialize vertex program
	drvInternal->activeVertexProgram(TextureOffsetVertexProgram);
	bool vpUBO = TextureOffsetVertexProgram->source() && TextureOffsetVertexProgram->source()->Features.OnlyUBOs;

	// set several decal constants in order to obtain in the render target texture a mix of color
	// of a texel and its neighbored texels on the axe of the pass.
	float decalL, decal2L, decalR, decal2R;
	if (drvInternal->textureCoordinateAlternativeMode())
	{
		if (horizontalBlur)
		{
			decalL = 0.5f;
			decal2L = -0.5f;
			decalR = 1.5f;
			decal2R = 2.5f;
		}
		else
		{
			decalL = 0.0f;
			decal2L = -1.0f;
			decalR = 1.0f;
			decal2R = 2.0f;
		}
	}
	else
	{
		decalL = -0.5f;
		decal2L = -1.5f;
		decalR = 0.5f;
		decal2R = 1.5f;
	}

	if (vpUBO)
	{
		s_BloomUB->lock();
		s_BloomUB->set(s_BloomUBOOffsets.Color, 255.f, 255.f, 255.f, 255.f);
		s_BloomUB->set(s_BloomUBOOffsets.PosW, 0.0f, 0.f, 0.f, 1.f);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[0], (decalR/(float)_BlurWidth)*blurVec.x,   (decalR/(float)_BlurHeight)*blurVec.y);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[1], (decal2R/(float)_BlurWidth)*blurVec.x,  (decal2R/(float)_BlurHeight)*blurVec.y);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[2], (decalL/(float)_BlurWidth)*blurVec.x,   (decalL/(float)_BlurHeight)*blurVec.y);
		s_BloomUB->set(s_BloomUBOOffsets.Offset[3], (decal2L/(float)_BlurWidth)*blurVec.x,  (decal2L/(float)_BlurHeight)*blurVec.y);
		s_BloomUB->unlock();
		drvInternal->bindUniformBuffer(UBBindingVertexProgram, s_BloomUB);
	}
	else
	{
		drvInternal->setUniform4f(IDriver::VertexProgram, TextureOffsetVertexProgram->idx().Color, 255.f, 255.f, 255.f, 255.f);
		drvInternal->setUniform4f(IDriver::VertexProgram, TextureOffsetVertexProgram->idx().PosW, 0.0f, 0.f, 0.f, 1.f);
		const CVertexProgramTextureOffset::CIdx &vpIdx = TextureOffsetVertexProgram->idx();
		drvInternal->setUniform2f(IDriver::VertexProgram, vpIdx.Offset[0], (decalR/(float)_BlurWidth)*blurVec.x,		(decalR/(float)_BlurHeight)*blurVec.y);
		drvInternal->setUniform2f(IDriver::VertexProgram, vpIdx.Offset[1], (decal2R/(float)_BlurWidth)*blurVec.x,		(decal2R/(float)_BlurHeight)*blurVec.y);
		drvInternal->setUniform2f(IDriver::VertexProgram, vpIdx.Offset[2], (decalL/(float)_BlurWidth)*blurVec.x,		(decalL/(float)_BlurHeight)*blurVec.y);
		drvInternal->setUniform2f(IDriver::VertexProgram, vpIdx.Offset[3], (decal2L/(float)_BlurWidth)*blurVec.x,		(decal2L/(float)_BlurHeight)*blurVec.y);
	}

	// initialize material textures
	CMaterial * matObject = _BlurMat.getObjectPtr();
	matObject->setTexture(0, startTexture);
	matObject->setTexture(1, startTexture);
	matObject->setTexture(2, startTexture);
	matObject->setTexture(3, startTexture);

	// display
	_Driver->drawQuad(_BlurQuad, _BlurMat);

	// disable render target and vertex program
	drvInternal->activeVertexProgram(nullptr);
	if (vpUBO) drvInternal->bindUniformBuffer(UBBindingVertexProgram, nullptr);
	CTextureUser cu;
	((CDriverUser *)_Driver)->setRenderTarget(cu, 0, 0, 0, 0);
}

}; // NL3D
