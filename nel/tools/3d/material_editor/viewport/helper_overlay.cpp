/**
 * \file helper_overlay.cpp
 * \brief What the view draws over the scene for the nodes that are no shapes: the lights, the PACS primitives, and
 * the markers of the further categories of the view filter (cameras, dummies and targets, the bones of a skeleton).
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include "viewport/helper_overlay.h"

#include <algorithm>
#include <cmath>

#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <nel/3d/driver.h>
#include <nel/3d/texture_mem.h>

const uint CHelperOverlay::IconPixels;
const uint CHelperOverlay::PickPixels;
const uint CHelperOverlay::MarkPixels;

namespace {

/// The segments of a circle of a handle.
const uint CircleSegments = 32;
/// The cell of the icon picture, in texels (the picture is HelperIconColumns cells wide: a power of two each way).
const uint IconCell = 32;
/// A marker that stands for something wrong, and its lines
const NLMISC::CRGBA ProblemColor(240, 70, 60, 255);
/// What a surface covers is drawn at this part of its opacity: the lines, and the icons, which must still be found.
const float GhostAlpha = 0.18f;
const float GhostIconAlpha = 0.4f;
/// The widest half-angle a cone is drawn at.
const float MaxConeAngle = 1.48f;

const NLMISC::CRGBA PacsColor(230, 60, 220, 255);

NLMISC::CRGBA withAlpha(NLMISC::CRGBA color, float alpha)
{
	color.A = (uint8)std::max(0.f, std::min(255.f, (float)color.A * alpha + 0.5f));
	return color;
}

/// The color of a light as its helper is drawn: a dark one is lightened so that it is seen against the scene.
NLMISC::CRGBA helperTint(NLMISC::CRGBA color)
{
	const uint top = std::max((uint)color.R, std::max((uint)color.G, (uint)color.B));
	if (top == 0)
		return NLMISC::CRGBA(150, 150, 150, 255);
	if (top < 150)
	{
		const float scale = 150.f / (float)top;
		color.R = (uint8)std::min(255.f, (float)color.R * scale);
		color.G = (uint8)std::min(255.f, (float)color.G * scale);
		color.B = (uint8)std::min(255.f, (float)color.B * scale);
	}
	color.A = 255;
	return color;
}

/// Two unit vectors that span the plane across a direction.
void planeAcross(const NLMISC::CVector &direction, NLMISC::CVector &u, NLMISC::CVector &v)
{
	const NLMISC::CVector other = fabsf(direction.z) < 0.9f ? NLMISC::CVector::K : NLMISC::CVector::I;
	u = direction ^ other;
	u.normalize();
	v = direction ^ u;
	v.normalize();
}

float distanceToSegment(float px, float py, float ax, float ay, float bx, float by, float &along)
{
	const float dx = bx - ax, dy = by - ay;
	const float length2 = dx * dx + dy * dy;
	along = length2 > 0.f ? ((px - ax) * dx + (py - ay) * dy) / length2 : 0.f;
	along = std::max(0.f, std::min(1.f, along));
	const float cx = ax + along * dx - px, cy = ay + along * dy - py;
	return sqrtf(cx * cx + cy * cy);
}

} // namespace

std::vector<SLineDraw> viewLineDraws(uint firstVertex, uint lines, uint perDraw)
{
	std::vector<SLineDraw> draws;
	for (uint first = 0; first < lines && perDraw != 0; first += perDraw)
	{
		SLineDraw draw;
		draw.FirstVertex = firstVertex + 2 * first;
		draw.Lines = std::min(perDraw, lines - first);
		draws.push_back(draw);
	}
	return draws;
}

void paintHelperIcons(std::vector<uint8> &rgba, uint cell)
{
	QImage image((int)(cell * HelperIconColumns), (int)cell, QImage::Format_RGBA8888);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	const qreal unit = (qreal)cell / 16.0;
	const QColor rim(20, 22, 28, 235);
	const QColor fill(255, 255, 255, 255);
	const QPen rimPen(rim, 1.3 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
	for (int kind = 0; kind < HelperIconCount; ++kind)
	{
		painter.save();
		painter.translate((qreal)(kind * (int)cell), 0.0);
		painter.setPen(rimPen);
		painter.setBrush(fill);
		if (kind == HelperIconCamera)
		{
			// a camera: its body, and the cone of its lens to the right
			QPainterPath lens;
			lens.moveTo(9.4 * unit, 8.0 * unit);
			lens.lineTo(14.6 * unit, 4.4 * unit);
			lens.lineTo(14.6 * unit, 11.6 * unit);
			lens.closeSubpath();
			painter.setBrush(QColor(200, 204, 210));
			painter.drawPath(lens);
			QPainterPath body;
			body.addRoundedRect(QRectF(1.4 * unit, 4.2 * unit, 8.6 * unit, 7.6 * unit), 1.2 * unit, 1.2 * unit);
			painter.setBrush(fill);
			painter.drawPath(body);
		}
		else if (kind == HelperIconDummy)
		{
			// a dummy: a box seen from a corner, its back square behind its front one
			painter.setBrush(Qt::NoBrush);
			for (int pass = 0; pass < 2; ++pass)
			{
				painter.setPen(pass == 0 ? QPen(rim, 3.0 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin) : QPen(fill, 1.3 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				painter.drawRect(QRectF(2.4 * unit, 5.6 * unit, 8.0 * unit, 8.0 * unit));
				painter.drawRect(QRectF(5.6 * unit, 2.4 * unit, 8.0 * unit, 8.0 * unit));
				painter.drawLine(QPointF(2.4 * unit, 5.6 * unit), QPointF(5.6 * unit, 2.4 * unit));
				painter.drawLine(QPointF(10.4 * unit, 5.6 * unit), QPointF(13.6 * unit, 2.4 * unit));
				painter.drawLine(QPointF(2.4 * unit, 13.6 * unit), QPointF(5.6 * unit, 10.4 * unit));
				painter.drawLine(QPointF(10.4 * unit, 13.6 * unit), QPointF(13.6 * unit, 10.4 * unit));
			}
		}
		else if (kind == HelperIconTarget)
		{
			// a target: a ring with a cross through it
			painter.setBrush(Qt::NoBrush);
			for (int pass = 0; pass < 2; ++pass)
			{
				painter.setPen(pass == 0 ? QPen(rim, 3.0 * unit, Qt::SolidLine, Qt::RoundCap) : QPen(fill, 1.3 * unit, Qt::SolidLine, Qt::RoundCap));
				painter.drawEllipse(QRectF(4.0 * unit, 4.0 * unit, 8.0 * unit, 8.0 * unit));
				painter.drawLine(QPointF(8.0 * unit, 1.6 * unit), QPointF(8.0 * unit, 14.4 * unit));
				painter.drawLine(QPointF(1.6 * unit, 8.0 * unit), QPointF(14.4 * unit, 8.0 * unit));
			}
		}
		else if (kind == HelperIconBoneScale)
		{
			// two arrows pointing apart along the diagonal, with a small square at the middle
			painter.setBrush(Qt::NoBrush);
			for (int pass = 0; pass < 2; ++pass)
			{
				painter.setPen(pass == 0 ? QPen(rim, 3.0 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin) : QPen(fill, 1.3 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
				painter.drawLine(QPointF(2.4 * unit, 13.6 * unit), QPointF(13.6 * unit, 2.4 * unit));
				painter.drawLine(QPointF(13.6 * unit, 2.4 * unit), QPointF(9.0 * unit, 2.4 * unit));
				painter.drawLine(QPointF(13.6 * unit, 2.4 * unit), QPointF(13.6 * unit, 7.0 * unit));
				painter.drawLine(QPointF(2.4 * unit, 13.6 * unit), QPointF(7.0 * unit, 13.6 * unit));
				painter.drawLine(QPointF(2.4 * unit, 13.6 * unit), QPointF(2.4 * unit, 9.0 * unit));
				painter.drawRect(QRectF(6.2 * unit, 6.2 * unit, 3.6 * unit, 3.6 * unit));
			}
		}
		else if (kind == HelperIconPivot)
		{
			// a dot with eight rays: the normals point away from it
			for (int ray = 0; ray < 8; ++ray)
			{
				const qreal angle = (qreal)ray * 3.14159265358979323846 / 4.0 + 3.14159265358979323846 / 8.0;
				const QPointF from(8 * unit + 3.4 * unit * std::cos(angle), 8 * unit + 3.4 * unit * std::sin(angle));
				const QPointF to(8 * unit + 7 * unit * std::cos(angle), 8 * unit + 7 * unit * std::sin(angle));
				painter.setPen(QPen(rim, 2.6 * unit, Qt::SolidLine, Qt::RoundCap));
				painter.drawLine(from, to);
				painter.setPen(QPen(fill, 1.2 * unit, Qt::SolidLine, Qt::RoundCap));
				painter.drawLine(from, to);
			}
			painter.setPen(rimPen);
			painter.drawEllipse(QRectF(5.6 * unit, 5.6 * unit, 4.8 * unit, 4.8 * unit));
		}
		else if (kind == HelperIconInstance)
		{
			// two boxes, the front one the copy of the one behind it
			QPainterPath back;
			back.addRoundedRect(QRectF(1.6 * unit, 1.6 * unit, 8.6 * unit, 8.6 * unit), 1.2 * unit, 1.2 * unit);
			painter.setBrush(QColor(200, 204, 210));
			painter.drawPath(back);
			QPainterPath front;
			front.addRoundedRect(QRectF(5.8 * unit, 5.8 * unit, 8.6 * unit, 8.6 * unit), 1.2 * unit, 1.2 * unit);
			painter.setBrush(fill);
			painter.drawPath(front);
		}
		else if (kind == HelperIconParticles)
		{
			// sparks rising from a point: a fan of dots over a small base
			const QPointF sparks[6] = { QPointF(8.0, 2.2), QPointF(4.2, 3.8), QPointF(11.8, 3.8), QPointF(2.6, 7.6), QPointF(13.4, 7.6), QPointF(8.0, 6.6) };
			for (const QPointF &spark : sparks)
				painter.drawEllipse(QPointF(spark.x() * unit, spark.y() * unit), 1.6 * unit, 1.6 * unit);
			QPainterPath base;
			base.moveTo(8.0 * unit, 9.0 * unit);
			base.lineTo(11.6 * unit, 14.6 * unit);
			base.lineTo(4.4 * unit, 14.6 * unit);
			base.closeSubpath();
			painter.drawPath(base);
		}
		else if (kind >= HelperIconNumber0 && kind < (int)HelperIconNumber0 + (int)HelperIconNumbers)
		{
			// a number on a disc: the digits of the number in the color of the rim
			const int number = kind - (int)HelperIconNumber0;
			painter.drawEllipse(QRectF(1.0 * unit, 1.0 * unit, 14.0 * unit, 14.0 * unit));
			QFont font = painter.font();
			font.setPixelSize((int)((number > 9 ? 8.0 : 10.5) * unit));
			font.setBold(true);
			painter.setFont(font);
			painter.setPen(rim);
			painter.drawText(QRectF(0.0, 0.0, 16.0 * unit, 16.0 * unit), Qt::AlignCenter, QString::number(number));
		}
		else if (kind == HelperIconProblem)
		{
			// a question mark on a disc
			painter.drawEllipse(QRectF(1.6 * unit, 1.6 * unit, 12.8 * unit, 12.8 * unit));
			QFont font = painter.font();
			font.setPixelSize((int)(10.0 * unit));
			font.setBold(true);
			painter.setFont(font);
			painter.setPen(rim);
			painter.drawText(QRectF(0.0, 0.0, 16.0 * unit, 16.0 * unit), Qt::AlignCenter, QString("?"));
		}
		else if (kind == HelperLightDirectional)
		{
			// a sun: a disc with eight rays
			for (int ray = 0; ray < 8; ++ray)
			{
				const qreal angle = (qreal)ray * 3.14159265358979323846 / 4.0;
				const QPointF from(8 * unit + 4.6 * unit * std::cos(angle), 8 * unit + 4.6 * unit * std::sin(angle));
				const QPointF to(8 * unit + 7 * unit * std::cos(angle), 8 * unit + 7 * unit * std::sin(angle));
				painter.setPen(QPen(rim, 2.6 * unit, Qt::SolidLine, Qt::RoundCap));
				painter.drawLine(from, to);
				painter.setPen(QPen(fill, 1.2 * unit, Qt::SolidLine, Qt::RoundCap));
				painter.drawLine(from, to);
			}
			painter.setPen(rimPen);
			painter.drawEllipse(QRectF(4.4 * unit, 4.4 * unit, 7.2 * unit, 7.2 * unit));
		}
		else if (kind == HelperLightPoint)
		{
			// a bulb on its base
			QPainterPath base;
			base.addRoundedRect(QRectF(5.6 * unit, 10.4 * unit, 4.8 * unit, 4.4 * unit), 0.8 * unit, 0.8 * unit);
			painter.setBrush(QColor(200, 204, 210));
			painter.drawPath(base);
			painter.setBrush(fill);
			painter.drawEllipse(QRectF(2.8 * unit, 1.0 * unit, 10.4 * unit, 10.4 * unit));
		}
		else if (kind == HelperLightSpot)
		{
			// a lamp head with its beam
			QPainterPath beam;
			beam.moveTo(6.2 * unit, 6.4 * unit);
			beam.lineTo(1.6 * unit, 14.6 * unit);
			beam.lineTo(14.4 * unit, 14.6 * unit);
			beam.lineTo(9.8 * unit, 6.4 * unit);
			beam.closeSubpath();
			painter.setBrush(QColor(255, 255, 255, 170));
			painter.drawPath(beam);
			QPainterPath head;
			head.addRoundedRect(QRectF(5.0 * unit, 1.2 * unit, 6.0 * unit, 5.6 * unit), 1.4 * unit, 1.4 * unit);
			painter.setBrush(fill);
			painter.drawPath(head);
		}
		else
		{
			// ambient: a soft ring
			painter.setBrush(QColor(255, 255, 255, 120));
			painter.drawEllipse(QRectF(2.0 * unit, 2.0 * unit, 12.0 * unit, 12.0 * unit));
			painter.setBrush(fill);
			painter.drawEllipse(QRectF(5.6 * unit, 5.6 * unit, 4.8 * unit, 4.8 * unit));
		}
		painter.restore();
	}
	painter.end();
	rgba.resize((size_t)image.width() * (size_t)image.height() * 4);
	for (int y = 0; y < image.height(); ++y)
		memcpy(&rgba[(size_t)y * (size_t)image.width() * 4], image.constScanLine(y), (size_t)image.width() * 4);
}

CHelperOverlay::CHelperOverlay()
{
	for (uint kind = 0; kind < HelperKindCount; ++kind)
		m_KindShown[kind] = false;
	m_Camera.identity();
	m_View.identity();
}

CHelperOverlay::~CHelperOverlay()
{
}

void CHelperOverlay::setHelpers(const std::vector<SViewHelper> &helpers)
{
	m_Helpers = helpers;
	m_Lines.clear();
	m_Icons.clear();
	m_Counts = SCounts();
}

void CHelperOverlay::setKindShown(THelperKind kind, bool shown)
{
	m_KindShown[kind] = shown;
}

bool CHelperOverlay::isShown(quint32 viewNode) const
{
	// (a node may have helpers of several kinds: any of them)
	for (const SViewHelper &helper : m_Helpers)
	{
		if (helper.ViewNode == viewNode && m_KindShown[helper.Kind])
			return true;
	}
	return false;
}

bool CHelperOverlay::isDrawn(quint32 viewNode) const
{
	return !m_Hidden.count(viewNode) && isShown(viewNode);
}

bool CHelperOverlay::bounds(quint32 viewNode, NLMISC::CAABBox &box, bool handles) const
{
	bool any = false;
	NLMISC::CVector low, high;
	for (const SViewHelper &helper : m_Helpers)
	{
		if (helper.ViewNode != viewNode || !m_KindShown[helper.Kind])
			continue;
		if (!any)
			low = high = helper.Position;
		any = true;
		const auto take = [&low, &high](const NLMISC::CVector &point) {
			low.minof(low, point);
			high.maxof(high, point);
		};
		take(helper.Position);
		if (helper.Kind == HelperLigo)
		{
			// the cells themselves
			for (const SViewCell &cell : helper.Cells)
			{
				take(NLMISC::CVector((float)cell.X * helper.CellSize, (float)cell.Y * helper.CellSize, cell.Z));
				take(NLMISC::CVector((float)(cell.X + 1) * helper.CellSize, (float)(cell.Y + 1) * helper.CellSize, cell.Z));
			}
		}
		else if (helper.Kind >= HelperCamera)
		{
			// a marker is a point: a box of half a metre around it, and with handles the places it links to
			take(helper.Position - NLMISC::CVector(0.25f, 0.25f, 0.25f));
			take(helper.Position + NLMISC::CVector(0.25f, 0.25f, 0.25f));
			for (size_t i = 0; handles && i < helper.Links.size(); ++i)
				take(helper.Links[i]);
			for (size_t i = 0; handles && i < helper.Axes.size(); ++i)
				take(helper.Axes[i]);
		}
		else if (helper.Kind == HelperLight)
		{
			if (handles && helper.HasTarget)
				take(helper.Target);
			// (a directional light has no range: its arrow, when it has no target)
			if (handles && !helper.Dim && helper.Light == HelperLightDirectional)
			{
				if (!helper.HasTarget)
					take(helper.Position + helper.Direction * m_ArrowLength);
			}
			else if (handles && !helper.Dim && helper.AttenuationEnd > 0.f)
			{
				const NLMISC::CVector reach(helper.AttenuationEnd, helper.AttenuationEnd, helper.AttenuationEnd);
				if (helper.Light == HelperLightSpot)
					take(helper.Position + helper.Direction * helper.AttenuationEnd);
				else
				{
					take(helper.Position - reach);
					take(helper.Position + reach);
				}
			}
			// a light alone is a point: a box of half a metre around it, so that a frame has something to hold
			take(helper.Position - NLMISC::CVector(0.25f, 0.25f, 0.25f));
			take(helper.Position + NLMISC::CVector(0.25f, 0.25f, 0.25f));
		}
		else
		{
			const float reach = helper.Kind == HelperPacsCylinder ? helper.Length[0] : 0.5f * sqrtf(helper.Length[0] * helper.Length[0] + helper.Length[1] * helper.Length[1]);
			take(helper.Position - NLMISC::CVector(reach, reach, 0.f));
			take(helper.Position + NLMISC::CVector(reach, reach, helper.Height));
		}
	}
	if (any)
		box.setMinMax(low, high);
	return any;
}

bool CHelperOverlay::project(const NLMISC::CVector &world, float &x, float &y, float &depth) const
{
	if (m_Width == 0 || m_Height == 0)
		return false;
	const NLMISC::CVector local = m_View * world;
	depth = local.y;
	float px = local.x, pz = local.z;
	if (m_Frustum.Perspective)
	{
		if (local.y <= m_Frustum.Near * 0.01f || local.y <= 0.f)
			return false;
		px = local.x * m_Frustum.Near / local.y;
		pz = local.z * m_Frustum.Near / local.y;
	}
	const float wide = m_Frustum.Right - m_Frustum.Left, tall = m_Frustum.Top - m_Frustum.Bottom;
	if (wide == 0.f || tall == 0.f)
		return false;
	x = (px - m_Frustum.Left) / wide * (float)m_Width;
	y = (1.f - (pz - m_Frustum.Bottom) / tall) * (float)m_Height;
	return true;
}

float CHelperOverlay::worldPerPixel(const NLMISC::CVector &world) const
{
	if (m_Width == 0)
		return 0.f;
	const float wide = m_Frustum.Right - m_Frustum.Left;
	if (!m_Frustum.Perspective)
		return wide / (float)m_Width;
	const float depth = std::max((m_View * world).y, m_Frustum.Near);
	return m_Frustum.Near > 0.f ? wide / m_Frustum.Near * depth / (float)m_Width : 0.f;
}

void CHelperOverlay::addLine(uint helper, const NLMISC::CVector &a, const NLMISC::CVector &b, NLMISC::CRGBA color)
{
	SLine line;
	line.A = a;
	line.B = b;
	line.Color = color;
	line.Helper = helper;
	m_Lines.push_back(line);
}

void CHelperOverlay::addCircle(uint helper, const NLMISC::CVector &centre, const NLMISC::CVector &u, const NLMISC::CVector &v, float radius, NLMISC::CRGBA color)
{
	NLMISC::CVector before = centre + u * radius;
	for (uint i = 1; i <= CircleSegments; ++i)
	{
		const float angle = (float)i * 2.f * (float)NLMISC::Pi / (float)CircleSegments;
		const NLMISC::CVector point = centre + u * (radius * cosf(angle)) + v * (radius * sinf(angle));
		addLine(helper, before, point, color);
		before = point;
	}
}

void CHelperOverlay::addLight(uint helper, const SViewHelper &h, bool selected)
{
	const NLMISC::CRGBA tint = h.Dim ? NLMISC::CRGBA(140, 140, 140, 150) : helperTint(h.Color);
	SIcon icon;
	icon.Centre = h.Position;
	icon.Half = 0.5f * (float)IconPixels * m_DisplayScale * worldPerPixel(h.Position);
	icon.Cell = (uint)h.Light;
	icon.Color = tint;
	icon.Helper = helper;
	m_Icons.push_back(icon);

	// the handles of the selected light stand out from those of the others, which a scene may have tens of
	const NLMISC::CRGBA strong = withAlpha(tint, selected ? 1.f : 0.6f);
	const NLMISC::CRGBA soft = withAlpha(tint, selected ? 0.6f : 0.3f);
	NLMISC::CVector direction = h.Direction;
	if (direction.isNull())
		direction = NLMISC::CVector(0.f, 0.f, -1.f);
	direction.normalize();
	const float toTarget = h.HasTarget ? (h.Target - h.Position).norm() : 0.f;

	// the target: the line to it, and a mark that keeps its size on the screen
	if (h.HasTarget && toTarget > 0.f)
	{
		addLine(helper, h.Position, h.Target, soft);
		const float mark = (float)MarkPixels * m_DisplayScale * worldPerPixel(h.Target);
		const NLMISC::CVector right = m_Camera.getI() * mark, up = m_Camera.getK() * mark;
		addLine(helper, h.Target - right, h.Target + up, strong);
		addLine(helper, h.Target + up, h.Target + right, strong);
		addLine(helper, h.Target + right, h.Target - up, strong);
		addLine(helper, h.Target - up, h.Target - right, strong);
	}
	// a light no export reads has no other handle: its kind, its cone and its range are not known
	if (h.Dim)
		return;

	if (h.Light == HelperLightPoint || h.Light == HelperLightAmbient)
	{
		// the range: a level ring at the end of the attenuation; of the selected light also the rings of the two upright
		// planes, and a ring where the attenuation begins
		if (h.AttenuationEnd > 0.f)
		{
			addCircle(helper, h.Position, NLMISC::CVector::I, NLMISC::CVector::J, h.AttenuationEnd, selected ? strong : soft);
			if (selected)
			{
				addCircle(helper, h.Position, NLMISC::CVector::I, NLMISC::CVector::K, h.AttenuationEnd, soft);
				addCircle(helper, h.Position, NLMISC::CVector::J, NLMISC::CVector::K, h.AttenuationEnd, soft);
				if (h.AttenuationBegin > 0.f && h.AttenuationBegin < h.AttenuationEnd)
					addCircle(helper, h.Position, NLMISC::CVector::I, NLMISC::CVector::J, h.AttenuationBegin, soft);
			}
		}
		return;
	}

	NLMISC::CVector u, v;
	planeAcross(direction, u, v);
	// how far the handles of the direction reach: to the target; else, of a spot, to the end of its range; else a
	// length of the view's (a directional light has no range: no export reads one of it)
	const float range = h.Light == HelperLightSpot ? h.AttenuationEnd : 0.f;
	const float reach = toTarget > 0.f ? toTarget : (range > 0.f ? range : m_ArrowLength);
	const NLMISC::CVector end = h.Position + direction * reach;

	if (h.Light == HelperLightSpot)
	{
		// the cone: the circles of the falloff and of the hotspot at the end of the reach, four lines from the light
		const float falloff = std::min(std::max(h.SpotAngleEnd, 0.f), MaxConeAngle);
		const float hotspot = std::min(std::max(h.SpotAngleBegin, 0.f), falloff);
		const float wide = reach * tanf(falloff);
		addCircle(helper, end, u, v, wide, strong);
		if (hotspot > 0.f && hotspot < falloff)
			addCircle(helper, end, u, v, reach * tanf(hotspot), soft);
		// (of the selected light the four lines and the axis go on to the end of the attenuation where it lies beyond the
		// target: the circle there is a part of the same cone. Of the others the cone ends at the reach, and nothing is
		// drawn beyond it: a scene may have tens of lamps whose range is several times the way to their target)
		const float length = selected ? std::max(reach, h.AttenuationEnd) : reach;
		const NLMISC::CVector tip = h.Position + direction * length;
		const float wideAtTip = length * tanf(falloff);
		addLine(helper, h.Position, tip + u * wideAtTip, strong);
		addLine(helper, h.Position, tip - u * wideAtTip, strong);
		addLine(helper, h.Position, tip + v * wideAtTip, strong);
		addLine(helper, h.Position, tip - v * wideAtTip, strong);
		// across the cone, where the attenuation begins and where it ends (unless the cone ends there), as far as the cone
		// is drawn
		if (h.AttenuationEnd > 0.f)
		{
			if (h.AttenuationBegin > 0.f && h.AttenuationBegin < h.AttenuationEnd && h.AttenuationBegin <= length)
				addCircle(helper, h.Position + direction * h.AttenuationBegin, u, v, h.AttenuationBegin * tanf(falloff), soft);
			if (fabsf(h.AttenuationEnd - reach) > 1e-4f * reach && h.AttenuationEnd <= length)
				addCircle(helper, h.Position + direction * h.AttenuationEnd, u, v, h.AttenuationEnd * tanf(falloff), soft);
		}
		addLine(helper, h.Position, tip, soft);
		return;
	}

	// a directional light: an arrow the way it shines, and four shorter ones around it
	const float head = 0.12f * reach;
	addLine(helper, h.Position, end, strong);
	addLine(helper, end, end - direction * head + u * (0.5f * head), strong);
	addLine(helper, end, end - direction * head - u * (0.5f * head), strong);
	addLine(helper, end, end - direction * head + v * (0.5f * head), strong);
	addLine(helper, end, end - direction * head - v * (0.5f * head), strong);
	const float around = 0.15f * reach;
	for (uint i = 0; i < 4; ++i)
	{
		const NLMISC::CVector side = (i < 2 ? u : v) * ((i & 1) ? -around : around);
		addLine(helper, h.Position + side, h.Position + side + direction * (0.6f * reach), soft);
	}
}

void CHelperOverlay::addPacs(uint helper, const SViewHelper &h, bool selected)
{
	const NLMISC::CRGBA strong = withAlpha(PacsColor, selected ? 1.f : 0.8f);
	const NLMISC::CRGBA soft = withAlpha(PacsColor, 0.5f);
	const NLMISC::CVector up(0.f, 0.f, h.Height);
	if (h.Kind == HelperPacsCylinder)
	{
		addCircle(helper, h.Position, NLMISC::CVector::I, NLMISC::CVector::J, h.Length[0], strong);
		addCircle(helper, h.Position + up, NLMISC::CVector::I, NLMISC::CVector::J, h.Length[0], strong);
		for (uint i = 0; i < 4; ++i)
		{
			const NLMISC::CVector side = (i < 2 ? NLMISC::CVector::I : NLMISC::CVector::J) * ((i & 1) ? -h.Length[0] : h.Length[0]);
			addLine(helper, h.Position + side, h.Position + side + up, strong);
		}
		return;
	}
	// the box as the collision places it (NLPACS: Length[0] along its own X, Length[1] along its own Y, turned about Z)
	const float cosine = cosf(h.Orientation), sine = sinf(h.Orientation);
	const float halfWidth = 0.5f * h.Length[0], halfDepth = 0.5f * h.Length[1];
	NLMISC::CVector corner[4];
	for (uint i = 0; i < 4; ++i)
	{
		const float x = (i == 1 || i == 2) ? halfWidth : -halfWidth;
		const float y = (i >= 2) ? halfDepth : -halfDepth;
		corner[i] = h.Position + NLMISC::CVector(cosine * x - sine * y, sine * x + cosine * y, 0.f);
	}
	for (uint i = 0; i < 4; ++i)
	{
		const uint next = (i + 1) & 3;
		addLine(helper, corner[i], corner[next], strong);
		addLine(helper, corner[i] + up, corner[next] + up, strong);
		addLine(helper, corner[i], corner[i] + up, strong);
	}
	// a cross on the floor of the box tells it from a mesh drawn in wireframe
	addLine(helper, corner[0], corner[2], soft);
	addLine(helper, corner[1], corner[3], soft);
}

void CHelperOverlay::addMarker(uint helper, const SViewHelper &h, bool selected)
{
	// the icon of its kind in its color; a marker of something wrong: the question mark, in red
	NLMISC::CRGBA tint = h.Problem ? ProblemColor : h.Color;
	tint.A = 255;
	SIcon icon;
	icon.Centre = h.Position;
	icon.Half = 0.5f * (float)IconPixels * m_DisplayScale * worldPerPixel(h.Position);
	icon.Cell = (uint)(h.Problem ? HelperIconProblem : helperMarkerIcon(h.Kind));
	icon.Color = withAlpha(tint, selected ? 1.f : 0.85f);
	icon.Helper = helper;
	m_Icons.push_back(icon);
	// its links: a line to each place, with a small square at the far end that keeps its size on the screen
	const NLMISC::CRGBA line = withAlpha(tint, selected ? 1.f : 0.6f);
	for (const NLMISC::CVector &to : h.Links)
	{
		addLine(helper, h.Position, to, line);
		const float mark = 0.6f * (float)MarkPixels * m_DisplayScale * worldPerPixel(to);
		const NLMISC::CVector right = m_Camera.getI() * mark, up = m_Camera.getK() * mark;
		addLine(helper, to - right - up, to + right - up, line);
		addLine(helper, to + right - up, to + right + up, line);
		addLine(helper, to + right + up, to - right + up, line);
		addLine(helper, to - right + up, to - right - up, line);
	}
}

void CHelperOverlay::addBone(uint helper, const SViewHelper &h, bool selected)
{
	// a diamond at the joint that keeps its size on the screen, a line to each child; the root also has a ring around its
	// diamond
	NLMISC::CRGBA tint = h.Color;
	tint.A = 255;
	const NLMISC::CRGBA strong = withAlpha(tint, selected ? 1.f : 0.85f);
	const NLMISC::CRGBA soft = withAlpha(tint, selected ? 1.f : 0.6f);
	const float size = (float)MarkPixels * m_DisplayScale * worldPerPixel(h.Position);
	const NLMISC::CVector right = m_Camera.getI() * size, up = m_Camera.getK() * size;
	addLine(helper, h.Position - right, h.Position + up, strong);
	addLine(helper, h.Position + up, h.Position + right, strong);
	addLine(helper, h.Position + right, h.Position - up, strong);
	addLine(helper, h.Position - up, h.Position - right, strong);
	if (h.Kind == HelperBoneRoot)
		addCircle(helper, h.Position, m_Camera.getI(), m_Camera.getK(), 2.f * size, strong);
	for (const NLMISC::CVector &to : h.Links)
		addLine(helper, h.Position, to, soft);
}

void CHelperOverlay::addInstance(uint helper, const SViewHelper &h, bool selected)
{
	// its icon as a marker's, and the axes of its node in the colors of the axes of the modelling program
	addMarker(helper, h, selected);
	static const NLMISC::CRGBA axisColors[3] = { NLMISC::CRGBA(235, 70, 70), NLMISC::CRGBA(80, 210, 80), NLMISC::CRGBA(80, 130, 255) };
	for (size_t a = 0; a < h.Axes.size() && a < 3; ++a)
		addLine(helper, h.Position, h.Axes[a], withAlpha(axisColors[a], selected ? 1.f : 0.75f));
}

void CHelperOverlay::addLigo(uint helper, const SViewHelper &h, bool selected)
{
	// the edges of each cell in the color of the helper, in red for a cell that stands for something missing; the edge two cells
	// share is drawn once (a cell draws its lower and its left edge, and the upper and the right one when no cell of the helper
	// is there); the number of a cell on a disc at its middle
	NLMISC::CRGBA tint = h.Color;
	tint.A = 255;
	const NLMISC::CRGBA good = withAlpha(tint, selected ? 1.f : 0.8f);
	const NLMISC::CRGBA bad = withAlpha(ProblemColor, selected ? 1.f : 0.9f);
	std::set<std::pair<sint32, sint32>> cells;
	for (const SViewCell &cell : h.Cells)
		cells.insert(std::make_pair(cell.X, cell.Y));
	const float size = h.CellSize;
	for (const SViewCell &cell : h.Cells)
	{
		const NLMISC::CRGBA color = cell.Problem ? bad : good;
		const float x0 = (float)cell.X * size, x1 = x0 + size, y0 = (float)cell.Y * size, y1 = y0 + size;
		const NLMISC::CVector low0(x0, y0, cell.Z), low1(x1, y0, cell.Z), high0(x0, y1, cell.Z), high1(x1, y1, cell.Z);
		addLine(helper, low0, low1, color);
		addLine(helper, low0, high0, color);
		if (!cells.count(std::make_pair(cell.X, cell.Y + 1)))
			addLine(helper, high0, high1, color);
		if (!cells.count(std::make_pair(cell.X + 1, cell.Y)))
			addLine(helper, low1, high1, color);
		if (cell.Number < 0 || cell.Number >= (sint32)HelperIconNumbers)
			continue;
		SIcon icon;
		icon.Centre = NLMISC::CVector(0.5f * (x0 + x1), 0.5f * (y0 + y1), cell.Z);
		icon.Half = 0.5f * (float)IconPixels * m_DisplayScale * worldPerPixel(icon.Centre);
		icon.Cell = (uint)HelperIconNumber0 + (uint)cell.Number;
		icon.Color = cell.Problem ? bad : withAlpha(tint, selected ? 1.f : 0.9f);
		icon.Helper = helper;
		m_Icons.push_back(icon);
	}
}

void CHelperOverlay::addLodLevel(uint helper, const SViewHelper &h, bool selected)
{
	// the number of the level on a disc, in a row to the right of the first, a mark and a gap of two pixels apart whatever the distance;
	// the mark of the level the shape draws now is bright. A name of the list that names no node or several: the question mark, in red,
	// in its place of the row
	NLMISC::CRGBA tint = h.Problem ? ProblemColor : h.Color;
	tint.A = 255;
	std::map<quint32, uint>::const_iterator drawn = m_LodShown.find(h.Group);
	const bool bright = h.Problem || (drawn != m_LodShown.end() && drawn->second == h.Level);
	const float pixel = m_DisplayScale * worldPerPixel(h.Position);
	SIcon icon;
	icon.Centre = h.Position + m_Camera.getI() * ((float)(std::max(h.Level, 1u) - 1) * (float)(IconPixels + 2) * pixel);
	icon.Half = 0.5f * (float)IconPixels * pixel;
	icon.Cell = h.Problem ? (uint)HelperIconProblem : (uint)HelperIconNumber0 + std::min(h.Level, HelperIconNumbers - 1);
	icon.Color = withAlpha(tint, bright || selected ? 1.f : 0.55f);
	icon.Helper = helper;
	m_Icons.push_back(icon);
}

void CHelperOverlay::build(const NLMISC::CMatrix &camera, const NL3D::CFrustum &frustum, uint width, uint height, float displayScale)
{
	m_Camera = camera;
	m_View = camera;
	m_View.invert();
	m_Frustum = frustum;
	m_Width = width;
	m_Height = height;
	m_DisplayScale = displayScale > 0.f ? displayScale : 1.f;
	m_Lines.clear();
	m_Icons.clear();
	m_Counts = SCounts();
	for (uint i = 0; i < (uint)m_Helpers.size(); ++i)
	{
		const SViewHelper &helper = m_Helpers[i];
		if (!m_KindShown[helper.Kind] || m_Hidden.count(helper.ViewNode))
			continue;
		const bool selected = m_Selected.count(helper.ViewNode) != 0;
		if (helper.Kind == HelperLight)
			addLight(i, helper, selected);
		else if (helper.Kind == HelperPacsBox || helper.Kind == HelperPacsCylinder)
			addPacs(i, helper, selected);
		else if (helper.Kind == HelperBone || helper.Kind == HelperBoneRoot)
			addBone(i, helper, selected);
		else if (helper.Kind == HelperInstance)
			addInstance(i, helper, selected);
		else if (helper.Kind == HelperLigo)
			addLigo(i, helper, selected);
		else if (helper.Kind == HelperLodLevel)
			addLodLevel(i, helper, selected);
		else
			addMarker(i, helper, selected);
		++m_Counts.Helpers;
	}
	m_Counts.Lines = (uint)m_Lines.size();
	m_Counts.Icons = (uint)m_Icons.size();
}

quint32 CHelperOverlay::pick(int x, int y) const
{
	const float px = (float)x + 0.5f, py = (float)y + 0.5f;
	bool found = false;
	float nearest = 0.f;
	uint helper = 0;
	const auto take = [&found, &nearest, &helper](float depth, uint index) {
		if (!found || depth < nearest)
		{
			found = true;
			nearest = depth;
			helper = index;
		}
	};
	for (const SIcon &icon : m_Icons)
	{
		float cx, cy, depth;
		if (!project(icon.Centre, cx, cy, depth))
			continue;
		const float half = 0.5f * (float)IconPixels * m_DisplayScale;
		if (fabsf(px - cx) <= half && fabsf(py - cy) <= half)
			take(depth, icon.Helper);
	}
	for (const SLine &line : m_Lines)
	{
		float ax, ay, ad, bx, by, bd;
		if (!project(line.A, ax, ay, ad) || !project(line.B, bx, by, bd))
			continue;
		float along;
		if (distanceToSegment(px, py, ax, ay, bx, by, along) <= (float)PickPixels * m_DisplayScale)
			take(ad + (bd - ad) * along, line.Helper);
	}
	return found ? m_Helpers[helper].ViewNode : 0;
}

void CHelperOverlay::ensureMaterials()
{
	if (m_MaterialsReady)
		return;
	for (NL3D::CMaterial *material : { &m_LineMaterial, &m_LineGhostMaterial, &m_IconMaterial, &m_IconGhostMaterial })
	{
		*material = NL3D::CMaterial();
		material->initUnlit();
		material->setColor(NLMISC::CRGBA::White);
		material->setBlend(true);
		material->setSrcBlend(NL3D::CMaterial::srcalpha);
		material->setDstBlend(NL3D::CMaterial::invsrcalpha);
		material->setZWrite(false);
		material->setDoubleSided(true);
	}
	m_LineMaterial.setZFunc(NL3D::CMaterial::lessequal);
	m_IconMaterial.setZFunc(NL3D::CMaterial::lessequal);
	m_LineGhostMaterial.setZFunc(NL3D::CMaterial::always);
	m_IconGhostMaterial.setZFunc(NL3D::CMaterial::always);
	// the icons: their picture tinted by the color of the vertices
	paintHelperIcons(m_IconPixels, IconCell);
	NL3D::CTextureMem *texture = new NL3D::CTextureMem(&m_IconPixels[0], (uint32)m_IconPixels.size(), false, false, IconCell * HelperIconColumns, IconCell,
	    NLMISC::CBitmap::RGBA);
	texture->setFilterMode(NL3D::ITexture::Linear, NL3D::ITexture::LinearMipMapOff);
	texture->setWrapS(NL3D::ITexture::Clamp);
	texture->setWrapT(NL3D::ITexture::Clamp);
	m_IconTexture = texture;
	for (NL3D::CMaterial *material : { &m_IconMaterial, &m_IconGhostMaterial })
	{
		material->setTexture(0, texture);
		material->texEnvOpRGB(0, NL3D::CMaterial::Modulate);
		material->texEnvArg0RGB(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcColor);
		material->texEnvArg1RGB(0, NL3D::CMaterial::Diffuse, NL3D::CMaterial::SrcColor);
		material->texEnvOpAlpha(0, NL3D::CMaterial::Modulate);
		material->texEnvArg0Alpha(0, NL3D::CMaterial::Texture, NL3D::CMaterial::SrcAlpha);
		material->texEnvArg1Alpha(0, NL3D::CMaterial::Diffuse, NL3D::CMaterial::SrcAlpha);
	}
	m_MaterialsReady = true;
}

void CHelperOverlay::fillBuffers()
{
	// the lines twice: as they are, then as what a surface covers is drawn
	const uint lineVertices = (uint)m_Lines.size() * 4;
	if (m_LineVertices.getVertexFormat() == 0)
	{
		m_LineVertices.setName("CHelperOverlay::m_LineVertices");
		m_LineVertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::PrimaryColorFlag);
		// FullStream: all of it is written again for every frame, and it is some thousands of vertices for a scene with
		// many lights (SmallStream is the usage of a few quads, which the OpenGL driver keeps in system memory)
		m_LineVertices.setBufferUsage(NL3D::CVertexBuffer::FullStream, false);
	}
	if (m_LineVertices.getNumVertices() != lineVertices)
		m_LineVertices.setNumVertices(lineVertices);
	if (lineVertices != 0)
	{
		NL3D::CVertexBufferReadWrite vertices;
		m_LineVertices.lock(vertices);
		uint at = 0;
		for (uint pass = 0; pass < 2; ++pass)
		{
			for (const SLine &line : m_Lines)
			{
				const NLMISC::CRGBA color = pass == 0 ? line.Color : withAlpha(line.Color, GhostAlpha);
				vertices.setVertexCoord(at, line.A);
				vertices.setColor(at++, color);
				vertices.setVertexCoord(at, line.B);
				vertices.setColor(at++, color);
			}
		}
	}
	const uint iconVertices = (uint)m_Icons.size() * 8;
	if (m_IconVertices.getVertexFormat() == 0)
	{
		m_IconVertices.setName("CHelperOverlay::m_IconVertices");
		m_IconVertices.setVertexFormat(NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::PrimaryColorFlag | NL3D::CVertexBuffer::TexCoord0Flag);
		m_IconVertices.setBufferUsage(NL3D::CVertexBuffer::FullStream, false);
	}
	if (m_IconVertices.getNumVertices() != iconVertices)
		m_IconVertices.setNumVertices(iconVertices);
	if (iconVertices != 0)
	{
		NL3D::CVertexBufferReadWrite vertices;
		m_IconVertices.lock(vertices);
		const NLMISC::CVector right = m_Camera.getI(), up = m_Camera.getK();
		uint at = 0;
		for (uint pass = 0; pass < 2; ++pass)
		{
			for (const SIcon &icon : m_Icons)
			{
				const NLMISC::CRGBA color = pass == 0 ? icon.Color : withAlpha(icon.Color, GhostIconAlpha);
				const float u0 = (float)icon.Cell / (float)HelperIconColumns, u1 = (float)(icon.Cell + 1) / (float)HelperIconColumns;
				const NLMISC::CVector x = right * icon.Half, z = up * icon.Half;
				// (the top row of the picture is v = 0)
				vertices.setVertexCoord(at, icon.Centre - x - z);
				vertices.setTexCoord(at, 0, u0, 1.f);
				vertices.setColor(at++, color);
				vertices.setVertexCoord(at, icon.Centre + x - z);
				vertices.setTexCoord(at, 0, u1, 1.f);
				vertices.setColor(at++, color);
				vertices.setVertexCoord(at, icon.Centre + x + z);
				vertices.setTexCoord(at, 0, u1, 0.f);
				vertices.setColor(at++, color);
				vertices.setVertexCoord(at, icon.Centre - x + z);
				vertices.setTexCoord(at, 0, u0, 0.f);
				vertices.setColor(at++, color);
			}
		}
	}
}

void CHelperOverlay::draw(NL3D::IDriver *driver)
{
	if (!driver || (m_Lines.empty() && m_Icons.empty()))
		return;
	ensureMaterials();
	fillBuffers();
	const uint lines = (uint)m_Lines.size(), icons = (uint)m_Icons.size();
	if (lines != 0)
	{
		// the faint copies, which are the second half of the buffer, then the lines; each in parts (ViewLinesPerDraw)
		driver->activeVertexBuffer(m_LineVertices);
		for (const SLineDraw &part : viewLineDraws(2 * lines, lines))
			driver->renderRawLines(m_LineGhostMaterial, part.FirstVertex, part.Lines);
		for (const SLineDraw &part : viewLineDraws(0, lines))
			driver->renderRawLines(m_LineMaterial, part.FirstVertex, part.Lines);
	}
	if (icons != 0)
	{
		driver->activeVertexBuffer(m_IconVertices);
		driver->renderRawQuads(m_IconGhostMaterial, 4 * icons, icons);
		driver->renderRawQuads(m_IconMaterial, 0, icons);
	}
}

void CHelperOverlay::release()
{
	m_LineMaterial = NL3D::CMaterial();
	m_LineGhostMaterial = NL3D::CMaterial();
	m_IconMaterial = NL3D::CMaterial();
	m_IconGhostMaterial = NL3D::CMaterial();
	m_IconTexture = nullptr;
	m_LineVertices = NL3D::CVertexBuffer();
	m_IconVertices = NL3D::CVertexBuffer();
	m_MaterialsReady = false;
}
