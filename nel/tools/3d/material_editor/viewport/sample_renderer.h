/**
 * \file sample_renderer.h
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

#ifndef NL_MATERIAL_EDITOR_SAMPLE_RENDERER_H
#define NL_MATERIAL_EDITOR_SAMPLE_RENDERER_H

#include "viewport/viewport_options.h"

#include <nel/misc/types_nl.h>
#include <nel/misc/rgba.h>

#include <nel/3d/index_buffer.h>
#include <nel/3d/vertex_buffer.h>

#include <QImage>
#include <QString>

#include <string>

namespace NLMISC {
class CBitmap;
}

namespace NL3D {
class CMaterial;
class UDriver;
}

/**
 * Draws one material on a lit sphere into a render target of the driver the view uses, so the
 * textures the view loaded are shared, and reads it back. Opaque materials sit on a plain grey;
 * blended and alpha tested ones on a checker, as in the legacy sample slots. Samples are drawn
 * between two frames of the view; the driver state the view sets up every frame is not kept.
 *
 * The drivers read back within their window only, so a sample is at most as large as the window
 * of the view (a collapsed view cannot draw samples; render() says so). With Direct3D the read back
 * takes the back buffer, so the target is first copied into it.
 */
class CSampleRenderer
{
public:
	CSampleRenderer();
	~CSampleRenderer();

	/// The driver the samples are drawn with: the view's, once it exists; null when it is released.
	void setDriver(NL3D::UDriver *driver, TViewportDriver type);
	NL3D::UDriver *driver() const { return m_Driver; }

	/// Draws `material` on the sphere, `size` pixels square, into `image` (RGBA, top row first). False
	/// with the reason in `error`.
	bool render(const NL3D::CMaterial &material, uint32 size, NLMISC::CBitmap &image, std::string &error);
	/// The same as a QImage (RGBA8888); a null image with the reason in `error`.
	QImage renderImage(const NL3D::CMaterial &material, int size, QString &error);

	/// Blended or alpha tested: drawn on the checker.
	static bool needsChecker(const NL3D::CMaterial &material);
	/// A copy of an RGBA bitmap as a QImage.
	static QImage toImage(const NLMISC::CBitmap &bitmap);

	/// The plain background and the two colours of the checker.
	static const NLMISC::CRGBA Background;
	static const NLMISC::CRGBA CheckerDark;
	static const NLMISC::CRGBA CheckerLight;

private:
	void buildSphere();

	NL3D::UDriver *m_Driver;
	TViewportDriver m_Type;
	NL3D::CVertexBuffer m_Vertices;
	NL3D::CIndexBuffer m_Indices;
	uint32 m_Triangles;
};

#endif // NL_MATERIAL_EDITOR_SAMPLE_RENDERER_H
