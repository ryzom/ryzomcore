/**
 * \file sample_renderer.cpp
 * \brief Material samples: a material drawn on a sphere in an offscreen render target of the
 * viewport's driver, as the sample slots of the legacy material editor showed them.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include "viewport/sample_renderer.h"
#include "viewport/test_sphere.h"

#include <nel/misc/bitmap.h>
#include <nel/misc/common.h>
#include <nel/misc/geom_ext.h>
#include <nel/misc/matrix.h>

#include <nel/3d/driver.h>
#include <nel/3d/driver_user.h>
#include <nel/3d/dru.h>
#include <nel/3d/light.h>
#include <nel/3d/material.h>
#include <nel/3d/render_target_manager.h>
#include <nel/3d/scissor.h>
#include <nel/3d/texture_user.h>
#include <nel/3d/u_driver.h>
#include <nel/3d/viewport.h>

#include <cmath>
#include <cstring>

const NLMISC::CRGBA CSampleRenderer::Background(64, 64, 64);
const NLMISC::CRGBA CSampleRenderer::CheckerDark(40, 40, 40);
const NLMISC::CRGBA CSampleRenderer::CheckerLight(150, 150, 150);

namespace {

/// The sphere fills most of the sample: a narrow lens from a few radii away.
const float s_SampleFov = (float)(30.0 * NLMISC::Pi / 180.0);
const float s_SampleDistance = 4.2f;
/// Eight checks across the sample.
const uint s_Checks = 8;

} // namespace

CSampleRenderer::CSampleRenderer()
    : m_Driver(nullptr)
    , m_Type(ViewportOpenGl)
    , m_Triangles(0)
{
	buildSphere();
}

CSampleRenderer::~CSampleRenderer()
{
}

void CSampleRenderer::setDriver(NL3D::UDriver *driver, TViewportDriver type)
{
	m_Driver = driver;
	m_Type = type;
}

void CSampleRenderer::buildSphere()
{
	SSphereGeometry geometry;
	buildSphereGeometry(1.f, 40, 20, geometry);

	// every stage reads the sphere's mapping; no vertex colour, which the drivers would take over the
	// colour of an unlit material (a mesh without vertex colours shows the material's)
	m_Vertices.setName("nl_material_editor_sample");
	m_Vertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag
	    | NL3D::CVertexBuffer::TexCoord1Flag | NL3D::CVertexBuffer::TexCoord2Flag | NL3D::CVertexBuffer::TexCoord3Flag);
	m_Vertices.setBufferUsage(NL3D::CVertexBuffer::Immutable, false);
	m_Vertices.setNumVertices((uint32)geometry.Positions.size());
	{
		NL3D::CVertexBufferReadWrite access;
		m_Vertices.lock(access);
		for (uint32 i = 0; i < (uint32)geometry.Positions.size(); ++i)
		{
			access.setVertexCoord(i, geometry.Positions[i]);
			access.setNormalCoord(i, geometry.Normals[i]);
			for (uint8 stage = 0; stage < 4; ++stage)
				access.setTexCoord(i, stage, geometry.UVs[i]);
		}
	}

	m_Triangles = (uint32)(geometry.Indices.size() / 3);
	m_Indices.setFormat(NL3D::CIndexBuffer::Indices32);
	m_Indices.setBufferUsage(NL3D::CIndexBuffer::Immutable, false);
	m_Indices.setNumIndexes((uint32)geometry.Indices.size());
	{
		NL3D::CIndexBufferReadWrite access;
		m_Indices.lock(access);
		for (uint32 t = 0; t < m_Triangles; ++t)
			access.setTri(t * 3, geometry.Indices[t * 3], geometry.Indices[t * 3 + 1], geometry.Indices[t * 3 + 2]);
	}
}

bool CSampleRenderer::needsChecker(const NL3D::CMaterial &material)
{
	return material.getBlend() || material.getAlphaTest();
}

bool CSampleRenderer::render(const NL3D::CMaterial &material, uint32 size, NLMISC::CBitmap &image, std::string &error)
{
	image.reset();
	if (!m_Driver)
	{
		error = "The 3D view has no driver: samples are drawn with the driver of the view, which is created when the view is first shown.";
		return false;
	}
	if (size == 0)
	{
		error = "A sample of no pixels was asked for.";
		return false;
	}
	NL3D::IDriver *driver = static_cast<NL3D::CDriverUser *>(m_Driver)->getDriver();
	m_Driver->activate();
	uint32 windowWidth = 0, windowHeight = 0;
	driver->getWindowSize(windowWidth, windowHeight);
	if (size > windowWidth || size > windowHeight)
	{
		error = NLMISC::toString("The window of the 3D view is %ux%u pixels, smaller than a sample of %u pixels: the %s driver reads back "
		                         "within its window. Make the view larger.",
		    windowWidth, windowHeight, size, viewportDriverLabel(m_Type));
		return false;
	}

	NL3D::CRenderTargetManager &targets = m_Driver->getRenderTargetManager();
	NL3D::CTextureUser *target = targets.getRenderTarget(size, size);
	NL3D::ITexture *texture = target->getITexture();
	if (!driver->setRenderTarget(texture))
	{
		targets.recycleRenderTarget(target);
		error = NLMISC::toString("The %s driver cannot draw into an offscreen render target of %u pixels.", viewportDriverLabel(m_Type), size);
		return false;
	}
	driver->setupViewport(NL3D::CViewport());
	driver->setupScissor(NL3D::CScissor());

	// background
	if (needsChecker(material))
	{
		const float step = 1.f / (float)s_Checks;
		for (uint y = 0; y < s_Checks; ++y)
		{
			for (uint x = 0; x < s_Checks; ++x)
			{
				const NLMISC::CRGBA colour = ((x + y) & 1) ? CheckerLight : CheckerDark;
				NL3D::CDRU::drawQuad(x * step, y * step, (x + 1) * step, (y + 1) * step, *driver, colour, NL3D::CViewport());
			}
		}
	}
	else
	{
		driver->clear2D(Background);
	}
	driver->clearZBuffer();

	// the sphere, from the front, lit from the upper left
	const float halfWidth = 0.1f * tanf(s_SampleFov * 0.5f);
	driver->setFrustum(-halfWidth, halfWidth, -halfWidth, halfWidth, 0.1f, 20.f, true);
	NLMISC::CMatrix camera;
	camera.identity();
	camera.setPos(NLMISC::CVector(0.f, -s_SampleDistance, 0.f));
	driver->setupViewMatrix(camera.inverted());
	NLMISC::CMatrix model;
	model.identity();
	driver->setupModelMatrix(model);

	NL3D::CLight light;
	light.setupDirectional(NLMISC::CRGBA::Black, NLMISC::CRGBA(255, 250, 240), NLMISC::CRGBA(255, 255, 255), NLMISC::CVector(1.f, 1.f, -1.f).normed());
	driver->setLight(0, light);
	driver->enableLight(0, true);
	for (uint8 i = 1; i < 8; ++i)
		driver->enableLight(i, false);
	driver->setAmbientColor(NLMISC::CRGBA(64, 64, 64));

	NL3D::CMaterial drawn = material;
	driver->activeVertexBuffer(m_Vertices);
	driver->activeIndexBuffer(m_Indices);
	driver->renderTriangles(drawn, 0, m_Triangles);
	driver->enableLight(0, false);

	NLMISC::CRect rect(0, 0, size, size);
	if (m_Type == ViewportDirect3d)
	{
		// the Direct3D read back takes the back buffer: the target goes to its top left corner first;
		// drawn with the texture coordinates of OpenGL, where Direct3D's first row is the top, it lands
		// upside down
		driver->setRenderTarget(nullptr);
		driver->setupViewport(NL3D::CViewport());
		NL3D::CDRU::drawBitmap(0.f, 1.f - (float)size / (float)windowHeight, (float)size / (float)windowWidth,
		    (float)size / (float)windowHeight, *texture, *driver, NL3D::CViewport(), false);
		driver->getBufferPart(image, rect);
		image.flipV();
	}
	else
	{
		// OpenGL reads the bound render target, bottom row first
		driver->getBufferPart(image, rect);
		image.flipV();
		driver->setRenderTarget(nullptr);
	}
	targets.recycleRenderTarget(target);

	if (image.getWidth() != size || image.getHeight() != size)
	{
		error = NLMISC::toString("The %s driver read back %ux%u pixels of a %u pixel sample.", viewportDriverLabel(m_Type), image.getWidth(),
		    image.getHeight(), size);
		image.reset();
		return false;
	}
	return true;
}

QImage CSampleRenderer::toImage(const NLMISC::CBitmap &bitmap)
{
	if (bitmap.getPixelFormat() != NLMISC::CBitmap::RGBA || bitmap.getWidth() == 0 || bitmap.getHeight() == 0)
		return QImage();
	QImage image((int)bitmap.getWidth(), (int)bitmap.getHeight(), QImage::Format_RGBA8888);
	const uint8 *pixels = &bitmap.getPixels()[0];
	const size_t row = (size_t)bitmap.getWidth() * 4;
	for (int y = 0; y < image.height(); ++y)
		std::memcpy(image.scanLine(y), pixels + row * y, row);
	return image;
}

QImage CSampleRenderer::renderImage(const NL3D::CMaterial &material, int size, QString &error)
{
	NLMISC::CBitmap bitmap;
	std::string message;
	if (size <= 0 || !render(material, (uint32)size, bitmap, message))
	{
		error = size <= 0 ? QString("A sample of no pixels was asked for.") : QString::fromUtf8(message.c_str());
		return QImage();
	}
	// the samples are opaque pictures (the checker is the transparency)
	QImage image = toImage(bitmap).convertToFormat(QImage::Format_RGB32);
	return image;
}
