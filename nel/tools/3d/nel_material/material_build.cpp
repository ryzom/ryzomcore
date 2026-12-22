/**
 * \file material_build.cpp
 * \brief See material_build.h.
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

#include <nel/misc/types_nl.h>

#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "material_build.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/path.h>
#include <nel/misc/rgba.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "material_catalogue.h"
#include "material_logic.h"

using namespace NLMISC;
using namespace NL3D;

namespace NLMTL {

// ---------------------------------------------------------------------------------------------
// UV matrices. The operations follow the modelling program's Matrix3 one for one (row vectors,
// post-multiplied transforms), in float, so that the exported texture matrices keep their bits.

CUVMatrix CUVMatrix::identity()
{
	CUVMatrix r;
	memset(r.m, 0, sizeof(r.m));
	r.m[0][0] = r.m[1][1] = r.m[2][2] = 1.0f;
	return r;
}

bool CUVMatrix::operator==(const CUVMatrix &o) const
{
	for (uint i = 0; i < 4; ++i)
		for (uint j = 0; j < 3; ++j)
			if (m[i][j] != o.m[i][j]) return false;
	return true;
}

static CUVMatrix mul(const CUVMatrix &a, const CUVMatrix &b)
{
	CUVMatrix r;
	for (int i = 0; i < 4; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
		}
	}
	r.m[3][0] += b.m[3][0];
	r.m[3][1] += b.m[3][1];
	r.m[3][2] += b.m[3][2];
	return r;
}

static CUVMatrix rotateXMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	const float c = (float)cos((double)a), s = (float)sin((double)a);
	r.m[1][1] = c;
	r.m[1][2] = s;
	r.m[2][1] = -s;
	r.m[2][2] = c;
	return r;
}

static CUVMatrix rotateYMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	const float c = (float)cos((double)a), s = (float)sin((double)a);
	r.m[0][0] = c;
	r.m[0][2] = -s;
	r.m[2][0] = s;
	r.m[2][2] = c;
	return r;
}

static CUVMatrix rotateZMatrix(float a)
{
	CUVMatrix r = CUVMatrix::identity();
	const float c = (float)cos((double)a), s = (float)sin((double)a);
	r.m[0][0] = c;
	r.m[0][1] = s;
	r.m[1][0] = -s;
	r.m[1][1] = c;
	return r;
}

// A component of a point through a matrix as the modelling program multiplies them: every product and every sum in single
// precision, the products of the second and the third component added first, the translation last
static float throughMatrix(const CUVMatrix &m, float u, float v, float w, uint component)
{
	const float pu = u * m.m[0][component], pv = v * m.m[1][component], pw = w * m.m[2][component];
	const float turned = pu + (pv + pw);
	return turned + m.m[3][component];
}

bool trackValueAtFileTime(const CParamTrack &track, float &out)
{
	const std::vector<CTrackKey> &keys = track.Keys;
	if (keys.empty() || track.AtTime || (track.Interpolation != CParamTrack::Linear && track.Interpolation != CParamTrack::Bezier))
		return false;
	// (CControlKeyFramerBase::floatValueAt at tick 0 of the .max library in a file saved at tick 0, on the keys as a
	// slot keeps them)
	size_t index = 0;
	float towardsNext = 0.f;
	if (keys.front().Time >= 0)
		index = 0;
	else if (keys.back().Time <= 0)
		index = keys.size() - 1;
	else
	{
		for (size_t i = 0; i + 1 < keys.size(); ++i)
		{
			if (keys[i].Time > 0 || keys[i + 1].Time < 0)
				continue;
			index = keys[i + 1].Time == 0 ? i + 1 : i;
			if (keys[i + 1].Time != 0 && keys[i].Time != 0)
				towardsNext = (0.f - (float)keys[i].Time) / ((float)keys[i + 1].Time - (float)keys[i].Time);
			break;
		}
	}
	out = keys[index].Value;
	// (with the roundings of the library, which are those of the modelling program)
	if (towardsNext != 0.f && track.Interpolation == CParamTrack::Linear)
		out = (1.f - towardsNext) * keys[index].Value + towardsNext * keys[index + 1].Value;
	return true;
}

static float *placementCoord(CTextureSlot &slot, uint coord)
{
	switch (coord)
	{
	case TexMatUOffset: return &slot.UOffset;
	case TexMatVOffset: return &slot.VOffset;
	case TexMatUTiling: return &slot.UTiling;
	case TexMatVTiling: return &slot.VTiling;
	default: return &slot.WAngle;
	}
}

CTextureSlot placementAtFileTime(const CTextureSlot &slot)
{
	CTextureSlot atTime = slot;
	for (uint c = 0; c < NumTexMatCoords; ++c)
	{
		float v;
		if (trackValueAtFileTime(slot.Tracks[c], v))
			*placementCoord(atTime, c) = v;
	}
	return atTime;
}

static std::string floatText(float v);

std::string animatedPlacementText(const CTextureSlot &slot)
{
	static const char *const names[NumTexMatCoords] = { "U offset", "V offset", "U tiling", "V tiling", "W angle" };
	std::string text;
	for (uint c = 0; c < NumTexMatCoords; ++c)
	{
		float v;
		if (!trackValueAtFileTime(slot.Tracks[c], v))
			continue;
		if (!text.empty())
			text += ", ";
		text += std::string(names[c]) + (slot.Tracks[c].Interpolation == CParamTrack::Linear ? " (Linear Float, " : " (Bezier Float, ") + floatText(v) + " at frame 0)";
	}
	if (!slot.Facts.AnimatedRead.empty())
		text += (text.empty() ? "" : ", ") + slot.Facts.AnimatedRead;
	return text;
}

CUVMatrix placementMatrix(const CTextureSlot &stored)
{
	// (an animated coordinate at its value at the time of the file)
	const CTextureSlot slot = placementAtFileTime(stored);
	// uvw' = S * R * (uvw - offset - middle) + middle, the middle of the map being (0.5, 0.5, 0.5): the offset is
	// taken off first, then the map is turned about its middle (about U, V and W), then tiled about it. So an offset
	// of 0.25 moves the map a quarter of its width along U, a turn turns it in place, and a tiling of 2 keeps its
	// middle where it was. It is the transform NeL itself makes of the same five values of an animated texture matrix
	// (CAnimatedMaterial::update, CMaterial::decompUserTexMat).
	// A turn about U or V goes through the third coordinate of the map channel, about its middle as well: a U angle a
	// gives v' = cos a (v - 1/2) - sin a (w - 1/2) + 1/2, a V angle a gives u' = 2 (cos a (u - 1/2) + sin a (w - 1/2)) +
	// 1/2 (U tiling 2). Not measured: an offset or a V tiling together with such a turn, and a turn about U together
	// with another, which follow the order written here.
	// The W offset and W tiling of the placement are not read (0 and 1).
	//
	// The modelling program does not compose the matrix of matrices: it takes points through the transform and makes the
	// matrix of them, the translation what (0, 0, 0) gives, each row what the unit point of its axis gives less the
	// translation. So the rows carry the rounding of the translation: a quarter turn about W has a second row of
	// (-1, -2^-25), an offset of 0.05 a translation of -0.0500000119, a tiling of 1.1 a first row of 1.0999999. To the bit
	// for the 15 placements whose matrices the export plugin wrote (angles of W and V, tilings, offsets, together).
	const CUVMatrix turn = mul(mul(rotateXMatrix(slot.UAngle), rotateYMatrix(slot.VAngle)), rotateZMatrix(slot.WAngle));
	const float offset[3] = { slot.UOffset, slot.VOffset, 0.f };
	const float tiling[3] = { slot.UTiling, slot.VTiling, 1.f };
	float placed[4][3]; // what the unit points of U, V and W and the origin give
	for (uint i = 0; i < 4; ++i)
	{
		float p[3];
		for (uint a = 0; a < 3; ++a)
		{
			p[a] = (a == i ? 1.f : 0.f) - offset[a];
			p[a] = p[a] - 0.5f;
		}
		for (uint a = 0; a < 3; ++a)
		{
			const float tiled = throughMatrix(turn, p[0], p[1], p[2], a) * tiling[a];
			placed[i][a] = tiled + 0.5f;
		}
	}
	CUVMatrix tm;
	for (uint a = 0; a < 3; ++a)
	{
		for (uint i = 0; i < 3; ++i)
			tm.m[i][a] = placed[i][a] - placed[3][a];
		tm.m[3][a] = placed[3][a];
	}
	return tm;
}

void bakeCoordinates(const CUVMatrix &m, float u, float v, float w, float cropU, float cropV, float cropW, float cropH, float &outU, float &outV)
{
	const float placedU = throughMatrix(m, u, v, w, 0);
	const float placedV = throughMatrix(m, u, v, w, 1);
	// each one expression of the plugin, in double precision, rounded once
	outU = (float)((double)placedU * cropW + cropU);
	outV = (float)((1.0 - placedV) * cropH + cropV);
}

CPlacementFate placementFate(const CMaterialParams &params, uint slot)
{
	// (the rules of buildMaterial: the stages of the shader, the slots that are on and hold a map, generated
	// coordinates, and the routing of a stage to the first earlier entry of its map channel)
	CPlacementFate fate;
	const uint stageCount = materialStageCount(params.iShaderType);
	if (slot >= NumTextureSlots || slot >= stageCount || slot >= IDRV_MAT_MAXTEXTURES)
		return fate;
	const CTextureSlot &own = params.Slots[slot];
	if (!own.Enabled || (own.Kind != TexMapBitmap && own.Kind != TexMapMultiBitmap))
		return fate;
	if (own.TexGen || (slot == 1 && params.iShaderType == ShaderSpecular))
		return fate;
	fate.Used = true;
	fate.InTextureMatrix = params.bExportTextureMatrix;
	const CUVMatrix ownMatrix = placementMatrix(own);
	if (!fate.InTextureMatrix)
	{
		// the entries of the build skip the slots that are off or empty; an entry is found by its place among them
		std::vector<uint> entries;
		for (uint s = 0; s < slot; ++s)
			if (params.Slots[s].Enabled && params.Slots[s].Kind != TexMapNone)
				entries.push_back(s);
		for (uint j = 0; j < slot; ++j)
		{
			if (j >= entries.size())
				continue;
			const CTextureSlot &other = params.Slots[entries[j]];
			const bool generated = other.TexGen || (entries[j] == 1 && params.iShaderType == ShaderSpecular);
			const bool mapped = other.Kind == TexMapBitmap || other.Kind == TexMapMultiBitmap || other.Kind == TexMapCube;
			if (generated || !mapped || other.MapChannel != own.MapChannel)
				continue;
			const CUVMatrix otherMatrix = placementMatrix(other);
			const bool sameCrop = (own.CropApply ? own.CropU : 0.f) == (other.CropApply ? other.CropU : 0.f) && (own.CropApply ? own.CropV : 0.f) == (other.CropApply ? other.CropV : 0.f)
			    && (own.CropApply ? own.CropW : 1.f) == (other.CropApply ? other.CropW : 1.f) && (own.CropApply ? own.CropH : 1.f) == (other.CropApply ? other.CropH : 1.f);
			if (!(ownMatrix == otherMatrix) || !sameCrop)
				fate.ReadsSlot = (sint)entries[j];
			break;
		}
	}
	return fate;
}

NLMISC::CMatrix uvMatrixToNel(const CUVMatrix &m)
{
	// The reference exporter's uvMatrix2NelUVMatrix: the rows as the NeL basis and translation,
	// then dest = C * dest * C with C.rot = (I, -J, K) and C.pos = J, the V flip between the two
	// UV conventions.
	NLMISC::CVector I(m.m[0][0], m.m[0][1], m.m[0][2]);
	NLMISC::CVector J(m.m[1][0], m.m[1][1], m.m[1][2]);
	NLMISC::CVector K(m.m[2][0], m.m[2][1], m.m[2][2]);
	NLMISC::CVector P(m.m[3][0], m.m[3][1], m.m[3][2]);
	NLMISC::CMatrix dest;
	dest.identity();
	dest.setRot(I, J, K);
	dest.setPos(P);
	NLMISC::CMatrix convert;
	convert.setRot(NLMISC::CVector::I, -NLMISC::CVector::J, NLMISC::CVector::K);
	convert.setPos(NLMISC::CVector::J);
	dest = convert * dest * convert;
	return dest;
}

NLMISC::CMatrix meshSideMatrix(const SMaterialDesc &entry, bool cropped, bool placed)
{
	// the mesh build: (u, v) = the coordinate of the map channel through the placement, then
	// u' = u * CropW + CropU, v' = (1 - v) * CropH + CropV; in NeL's convention the placement is uvMatrixToNel
	NLMISC::CMatrix m;
	m.identity();
	if (placed)
		m = uvMatrixToNel(entry.UVMatrix);
	if (cropped)
	{
		NLMISC::CMatrix crop;
		crop.identity();
		crop.setRot(NLMISC::CVector(entry.CropW, 0.f, 0.f), NLMISC::CVector(0.f, entry.CropH, 0.f), NLMISC::CVector::K);
		crop.setPos(NLMISC::CVector(entry.CropU, entry.CropV, 0.f));
		m = crop * m;
	}
	return m;
}

// ---------------------------------------------------------------------------------------------

SMaterialDesc::SMaterialDesc()
    : IndexInMaxMaterial(UVGenMissing)
    , IndexInMaxMaterialAlternative(UVGenMissing)
    , UVMatrix(CUVMatrix::identity())
    , CropU(0.f)
    , CropV(0.f)
    , CropW(1.f)
    , CropH(1.f)
{
}

SMaterialInfo::SMaterialInfo()
    : AlphaVertex(false)
    , ColorVertex(false)
    , AlphaVertexChannel(0)
    , TextureMatrixEnabled(false)
{
	for (uint i = 0; i < NumUVRoutings; i++)
		UVRouting[i] = 0xff;
}

std::string CBaseNameResolver::textureFileName(const std::string &authored) const
{
	return NLMISC::CFile::getFilename(authored);
}

// ---------------------------------------------------------------------------------------------
// Checks

static void checkItem(const CMaterialParams &params, TParamId id, std::vector<std::string> &errors)
{
	const CParamInfo &r = paramInfo(id);
	sint32 v = getParam(params, id).asInt();
	if (v < 1 || v > (sint32)r.Items.size())
	{
		char buf[512];
		snprintf(buf, sizeof(buf), "%s is %d, outside its list (1 to %u): choose one of the items of \"%s\"",
		    r.Name.c_str(), (int)v, (uint)r.Items.size(), r.Label.c_str());
		errors.push_back(buf);
	}
}

void checkBuildValues(const CMaterialParams &params, const CBuildOptions &options, std::vector<std::string> &errors)
{
	sint32 shaderType = params.iShaderType;
	if (shaderType < ShaderNormal || shaderType > ShaderPerPixelLightingNoSpec)
		errors.push_back(NLMISC::toString("%s is %d, not a shader type: choose a shader type", paramInfo(P_iShaderType).Name.c_str(), (int)shaderType));
	if (shaderType == ShaderLightMap && !options.ExportLighting)
		shaderType = ShaderNormal;
	checkItem(params, P_iBlendSrcFunc, errors);
	checkItem(params, P_iBlendDestFunc, errors);
	if (shaderType != ShaderNormal)
		return;
	// The combiner of all four stages is built under the Normal shader, enabled or not.
	for (uint s = 0; s < NumStages; ++s)
	{
		for (uint f = 0; f < NumStageFields; ++f)
		{
			TParamId id = stageParam(s, (TStageField)f);
			if (paramInfo(id).isDropDown())
				checkItem(params, id, errors);
		}
		const TStageField alphaOperands[] = { StageAlphaArg0Operand, StageAlphaArg1Operand, StageAlphaArg2Operand };
		for (uint k = 0; k < 3; ++k)
		{
			TParamId id = stageParam(s, alphaOperands[k]);
			sint32 v = getParam(params, id).asInt();
			if (v >= 1 && v <= 2)
				errors.push_back(NLMISC::toString("%s is %d (RGB or Inv RGB): an alpha argument takes Alpha or Inv Alpha, NeL stops on this material; "
				                                  "choose Alpha or Inv Alpha",
				    paramInfo(id).Name.c_str(), (int)v));
		}
		TParamId ca = stageParam(s, StageConstantAlpha);
		sint32 a = getParam(params, ca).asInt();
		if (a < 0 || a > 255)
			errors.push_back(NLMISC::toString("%s is %d, outside 0 to 255: set a value in that range", paramInfo(ca).Name.c_str(), (int)a));
	}
}

// ---------------------------------------------------------------------------------------------
// Build

// float 0..1 -> uint8 with +0.5 rounding (the reference exporter's convertColor)
static CRGBA convertColor(const CColorF &c)
{
	float fR = c.R * 255.f + 0.5f;
	float fG = c.G * 255.f + 0.5f;
	float fB = c.B * 255.f + 0.5f;
	clamp(fR, 0.f, 255.f);
	clamp(fG, 0.f, 255.f);
	clamp(fB, 0.f, 255.f);
	return CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
}

static void warn(CBuildReport *report, const std::string &text)
{
	if (report)
		report->Warnings.push_back(text);
}

// (information only: see CBuildReport::Notes)
static void note(CBuildReport *report, const std::string &text)
{
	if (report)
		report->Notes.push_back(text);
}

static std::string floatText(float v)
{
	// (the shortest text that reads back as about the value: a message, not data)
	std::string s = NLMISC::toString("%g", v);
	return s == "-0" ? "0" : s;
}

std::string placementText(const CTextureSlot &stored)
{
	const CTextureSlot slot = placementAtFileTime(stored);
	return "offset " + floatText(slot.UOffset) + " " + floatText(slot.VOffset) + ", tiling " + floatText(slot.UTiling) + " " + floatText(slot.VTiling)
	    + ", angles " + floatText(slot.UAngle) + " " + floatText(slot.VAngle) + " " + floatText(slot.WAngle);
}

std::string slotLabel(uint slotNumber, const CTextureSlot &slot)
{
	std::string file = slot.Kind == TexMapMultiBitmap ? slot.MultiFiles[0] : slot.File;
	file = NLMISC::CFile::getFilename(file);
	std::string label = slotNumber == 0 ? std::string("the Diffuse map") : NLMISC::toString("texture slot %u", slotNumber);
	label += " '" + slot.Name + "'";
	if (!file.empty())
		label += " (" + file + ")";
	return label;
}

void placementFactsOfSlot(const CTextureSlot &slot, const std::string &label, bool exportsMatrix, CBuildReport *report)
{
	const CTextureSlotFacts &facts = slot.Facts;
	const std::string where = exportsMatrix ? "the texture matrix of the material" : "the texture coordinates of the mesh";
	const std::string animated = animatedPlacementText(slot);
	if (!animated.empty() && !exportsMatrix)
	{
		std::string text = label + ": " + animated + " is animated in the file and the material does not export its texture matrix: ";
		bool atTime = false;
		for (uint c = 0; c < NumTexMatCoords; ++c)
			atTime = atTime || slot.Tracks[c].AtTime;
		text += std::string(atTime ? "the value at the time the file is read at" : "the value at frame 0") + " is baked into the texture coordinates of the mesh, the animation is not exported";
		warn(report, text);
	}
	if (!facts.AnimatedNotRead.empty())
	{
		std::string text = label + ": " + facts.AnimatedNotRead + " is driven by a controller the export does not evaluate: ";
		text += "the default (0 for an offset or an angle, 1 for a tiling) goes into " + where;
		text += " instead. A Linear Float or Bezier Float controller, or a constant, is read";
		warn(report, text);
	}
	const std::string alone = ": in " + where + " the map is on its map channel with its offset, its tiling and its angles alone (" + placementText(slot) + ")";
	const std::string stores = label + ": its placement stores ";
	// (left out as the reference exporter plugin leaves it out: the export gives what it gives, a note)
	if (!facts.UnreadPlacement.empty())
		note(report, stores + facts.UnreadPlacement + ", which is not exported, as in the shapes written by the reference exporter plugin" + alone);
	if (!facts.UnreadUnlikeReference.empty())
	{
		std::string text = stores + facts.UnreadUnlikeReference;
		text += ", which this export leaves out and the reference exporter plugin puts into the texture coordinates of a mesh";
		warn(report, text + alone);
	}
	if (!facts.UnreadNotKnown.empty())
	{
		std::string text = stores + facts.UnreadNotKnown;
		text += ", which is not exported (what the reference exporter plugin makes of it is not measured)";
		warn(report, text + alone);
	}
}

// buildATexture: the texture of a slot, and its UV channel description.
ITexture *buildSlotTexture(const CTextureSlot &slot, SMaterialDesc &remap, bool forceCubic, const ITextureResolver &resolver, CBuildReport *report)
{
	ITexture *pTexture = nullptr;
	if (slot.Kind == TexMapNone)
		return nullptr;
	if (slot.Kind == TexMapBitmap || slot.Kind == TexMapMultiBitmap)
	{
		if (slot.CropApply)
		{
			remap.CropU = slot.CropU;
			remap.CropV = slot.CropV;
			remap.CropW = slot.CropW;
			remap.CropH = slot.CropH;
		}

		if (slot.Kind == TexMapMultiBitmap)
		{
			// Texture set: one file per set. The reference exporter meant to build a CTextureFile
			// for a single file, but its test can never hold: a multi bitmap always gives a
			// CTextureMultiFile, sized up to the last file that is set (empty ones in between stay).
			uint numUsedSlots = 0;
			for (uint l = 0; l < NumMultiBitmapFiles; ++l)
				if (!slot.MultiFiles[l].empty()) numUsedSlots = l + 1;
			if (numUsedSlots == 0)
				warn(report, "multi bitmap texture without file names");
			CTextureMultiFile *multi = new CTextureMultiFile(numUsedSlots);
			for (uint k = 0; k < numUsedSlots; ++k)
				if (!slot.MultiFiles[k].empty())
					multi->setFileName(k, resolver.textureFileName(slot.MultiFiles[k]).c_str());
			pTexture = multi;
		}
		else
		{
			if (slot.File.empty())
				warn(report, "bitmap texture without file name");
			CTextureFile *tf = new CTextureFile;
			tf->setFileName(resolver.textureFileName(slot.File));
			pTexture = tf;
		}

		if (forceCubic)
		{
			// The specular shader's stage 1: the 2D texture copied onto the six faces of a cube.
			const static CTextureCube::TFace tfNewOrder[6] = {
				CTextureCube::positive_z, CTextureCube::negative_z,
				CTextureCube::negative_x, CTextureCube::positive_x,
				CTextureCube::positive_y, CTextureCube::negative_y
			};
			CTextureCube *cube = new CTextureCube;
			for (uint side = 0; side < 6; side++)
			{
				if (dynamic_cast<CTextureMultiFile *>(pTexture))
					cube->setTexture(tfNewOrder[side], new CTextureMultiFile(*static_cast<CTextureMultiFile *>(pTexture)));
				else
					cube->setTexture(tfNewOrder[side], new CTextureFile(*static_cast<CTextureFile *>(pTexture)));
			}
			delete pTexture;
			pTexture = cube;
		}
	}
	else if (slot.Kind == TexMapCube)
	{
		// The reference exporter's cube maps from six bitmaps (Reflect/Refract, Composite). Each face is a file texture,
		// as the reference exporter builds the six faces of a Reflect/Refract from its bitmap names: a face without a file
		// name is a file texture without one, as a bitmap without a file name is. (A face that is not set is drawn as the
		// first face that is, CTextureCube::doGenerate, and a cube without faces as a stage without a texture, with a
		// warning, in every driver. The reference exporter leaves faces unset for a Composite with a missing map, a texmap
		// the .max reader does not decode.)
		CTextureCube *cube = new CTextureCube;
		cube->setWrapS(ITexture::Clamp);
		cube->setWrapT(ITexture::Clamp);
		cube->setFilterMode(ITexture::Linear, ITexture::LinearMipMapOff);
		uint emptyFaces = 0;
		for (uint face = 0; face < NumCubeFaces; ++face)
			emptyFaces += slot.CubeFiles[face].empty() ? 1 : 0;
		if (emptyFaces == NumCubeFaces)
			warn(report, "cube texture without file names");
		else if (emptyFaces != 0)
			warn(report, NLMISC::toString("cube texture with %u of its %u faces without a file name", emptyFaces, (uint)NumCubeFaces));
		for (uint face = 0; face < NumCubeFaces; ++face)
		{
			CTextureFile *tf = new CTextureFile;
			tf->setFileName(resolver.textureFileName(slot.CubeFiles[face]));
			cube->setTexture((CTextureCube::TFace)face, tf);
		}
		pTexture = cube;
	}
	else
	{
		warn(report, "texmap class " + slot.ClassName + " not supported");
		return nullptr;
	}

	remap.IndexInMaxMaterial = slot.MapChannel;
	remap.UVMatrix = placementMatrix(slot);

	if (pTexture)
	{
		if (!slot.WrapU) pTexture->setWrapS(ITexture::Clamp);
		if (!slot.WrapV) pTexture->setWrapT(ITexture::Clamp);
	}
	return pTexture;
}

bool buildMaterial(const CMaterialParams &p, const ITextureResolver &resolver, const CBuildOptions &options,
    CMaterial &material, SMaterialInfo &materialInfo, CBuildReport *report)
{
	if (options.CheckValues)
	{
		std::vector<std::string> errors;
		checkBuildValues(p, options, errors);
		if (!errors.empty())
		{
			if (report)
				report->Errors.insert(report->Errors.end(), errors.begin(), errors.end());
			return false;
		}
	}

	// Shader type
	sint32 iShaderType = p.iShaderType;
	if (iShaderType == ShaderLightMap && !options.ExportLighting)
		iShaderType = ShaderNormal;
	bool isWaterOrLightmap = iShaderType == ShaderWater || iShaderType == ShaderLightMap;
	bool isLightmap = iShaderType == ShaderLightMap;

	// Lighted?
	bool bUnlighted = p.bUnlighted;
	if (isLightmap)
		bUnlighted = true;
	if (bUnlighted)
		material.initUnlit();
	else
		material.initLighted();

	// Shader
	switch (iShaderType)
	{
	case ShaderNormal:
	case ShaderBump:
	case ShaderUserColor:
	case ShaderLightMap:
	case ShaderSpecular:
	case ShaderPerPixelLighting:
	case ShaderPerPixelLightingNoSpec:
		material.setShader((CMaterial::TShader)(iShaderType - 1));
		break;
	case ShaderWater:
		// A water material as a sub-material (a single one makes a water shape instead)
		material.setShader(CMaterial::Normal);
		break;
	default: {
		char buf[64];
		snprintf(buf, sizeof(buf), "unknown iShaderType %d", (int)iShaderType);
		warn(report, buf);
		material.setShader(CMaterial::Normal);
		break;
	}
	}

	// Stained glass window flag
	material.setStainedGlassWindow(p.bStainedGlassWindow);

	// Alpha
	bool bAlphaBlend = p.bAlphaBlend;
	material.setBlend(bAlphaBlend);
	material.setSrcBlend((CMaterial::TBlend)(p.iBlendSrcFunc - 1));
	material.setDstBlend((CMaterial::TBlend)(p.iBlendDestFunc - 1));
	if (isWaterOrLightmap)
		material.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);

	bool bAlphaTest = p.bAlphaTest;
	material.setAlphaTest(bAlphaTest);

	bool bAlphaVertex = p.bAlphaVertex;
	if (isWaterOrLightmap)
		bAlphaVertex = false;
	materialInfo.AlphaVertex = (bAlphaBlend || bAlphaTest) && bAlphaVertex;
	materialInfo.AlphaVertexChannel = (uint)p.iAlphaVertexChannel;

	// ZBuffer
	material.setZBias(p.fZBias);
	if (bAlphaBlend)
		material.setZWrite(p.bForceZWrite);
	else
		material.setZWrite(!p.bForceNoZWrite);

	// Colors
	material.setLightedVertexColor(material.isLighted() && p.bColorVertex);
	materialInfo.ColorVertex = p.bColorVertex;

	// Diffuse + opacity
	CRGBA nelDiffuse = convertColor(p.cDiffuse);
	{
		float fA = p.pOpacity * 255.f + 0.5f;
		clamp(fA, 0.f, 255.f);
		nelDiffuse.A = (uint8)fA;
	}
	if (bUnlighted)
	{
		material.setColor(nelDiffuse);
		material.setDiffuse(nelDiffuse);
	}
	else
	{
		material.setDiffuse(nelDiffuse);
		material.setOpacity(nelDiffuse.A);
	}

	// Self illum
	{
		CRGBA nelEmissive;
		if (p.bUseSelfIllumColor)
		{
			nelEmissive = convertColor(p.cSelfIllumColor);
		}
		else
		{
			float amount = p.pSelfIllumAmount;
			// The exporter reads the diffuse for this product with a black fallback, while the
			// diffuse itself falls back to white: a diffuse that is not a stored constant gives a
			// black emissive.
			CColorF c = p.isConstant(P_cDiffuse) ? p.cDiffuse : CColorF(0.f, 0.f, 0.f);
			float fR = c.R * amount * 255.f + 0.5f;
			float fG = c.G * amount * 255.f + 0.5f;
			float fB = c.B * amount * 255.f + 0.5f;
			clamp(fR, 0.f, 255.f);
			clamp(fG, 0.f, 255.f);
			clamp(fB, 0.f, 255.f);
			nelEmissive = CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
		}
		material.setEmissive(nelEmissive);
	}

	// Ambient
	material.setAmbient(convertColor(p.cAmbient));

	// Specular
	{
		CRGBA nelSpecular = convertColor(p.cSpecular);
		float shininess = p.pSpecularLevel;
		clamp(shininess, 0.f, 1.f);
		CRGBAF fColor = nelSpecular;
		fColor *= shininess;
		nelSpecular = fColor;
		material.setSpecular(nelSpecular);

		shininess = p.pGlossiness;
		shininess = (float)pow(2.0, shininess * 10.0) * 4.f;
		material.setShininess(shininess);
	}

	// User color
	if (iShaderType == ShaderUserColor)
		material.setUserColor(convertColor(p.cUserColor));

	// Double sided
	material.setDoubleSided(p.bTwoSided);

	// Textures
	bool bExportTexMatAnim = p.bExportTextureMatrix;
	materialInfo.TextureMatrixEnabled = bExportTexMatAnim;
	materialInfo.RemapChannel.clear();

	uint stageCount = materialStageCount(iShaderType);
	for (uint i = 0; i < IDRV_MAT_MAXTEXTURES; i++)
	{
		if (i >= stageCount) break;

		const CTextureSlot &slot = p.Slots[i];
		if (!slot.Enabled) continue;
		if (slot.Kind == TexMapNone) continue;

		SMaterialDesc materialDesc;
		bool specularCube = (i == 1) && (iShaderType == ShaderSpecular);
		ITexture *pTexture = buildSlotTexture(slot, materialDesc, specularCube, resolver, report);

		if (specularCube || slot.TexGen)
			materialDesc.IndexInMaxMaterial = UVGenReflexion;

		// What the file says of the map beside the parameters, said per map
		if (materialDesc.IndexInMaxMaterial >= 0)
			placementFactsOfSlot(slot, slotLabel(i + 1, slot), bExportTexMatAnim, report);

		materialInfo.RemapChannel.push_back(materialDesc);

		// UV routing: a stage reuses the UV set of an earlier entry with the same channel. The
		// index runs over the RemapChannel entries, which skip disabled slots, as in the
		// reference exporter.
		if (materialDesc.IndexInMaxMaterial >= 0)
		{
			uint j;
			for (j = 0; j < i; j++)
			{
				if (j < materialInfo.RemapChannel.size()
				    && materialInfo.RemapChannel[j].IndexInMaxMaterial == materialDesc.IndexInMaxMaterial)
					break;
			}
			materialInfo.UVRouting[i] = (uint8)((j == i) ? i : j);
			// The stage reads the UV set of that earlier entry: where it has another placement or crop of its own,
			// that one reaches nothing on a node that routes the stage so (the node decides, see SMaterialInfo)
			if (j != i && !bExportTexMatAnim)
			{
				const SMaterialDesc &read = materialInfo.RemapChannel[j];
				if (!(materialDesc.UVMatrix == read.UVMatrix) || materialDesc.CropU != read.CropU || materialDesc.CropV != read.CropV
				    || materialDesc.CropW != read.CropW || materialDesc.CropH != read.CropH)
				{
					materialInfo.RoutedPlacementStages.push_back((uint8)i);
					materialInfo.RoutedPlacementNotes.push_back(slotLabel(i + 1, slot) + NLMISC::toString(": it has the map channel of an earlier texture (map channel %d), so the mesh stores those texture coordinates once, with the placement and crop of that texture; its own placement (", (sint)slot.MapChannel)
					    + placementText(slot) + ") and crop are not exported. Give the map a map channel of its own, or have the material export its texture matrix");
				}
			}
		}

		material.setTexture((uint8)i, pTexture);
		// An unsupported texmap has no UV channel: the stage gets the texgen flag (as always).
		material.setTexCoordGen(i, materialDesc.IndexInMaxMaterial < 0);

		if (bExportTexMatAnim)
		{
			material.enableUserTexMat(i);
			material.setUserTexMat(i, uvMatrixToNel(materialDesc.UVMatrix));
		}
	}

	// Lightmap channel
	if (iShaderType == ShaderLightMap)
	{
		uint size = (uint)materialInfo.RemapChannel.size();
		materialInfo.RemapChannel.resize(size + 1);
		if (materialInfo.RemapChannel.size() > 1)
			materialInfo.RemapChannel[size] = materialInfo.RemapChannel[0];
		materialInfo.RemapChannel[size].IndexInMaxMaterial = p.iLightMapChannel;
		materialInfo.RemapChannel[size].IndexInMaxMaterialAlternative = materialInfo.RemapChannel[0].IndexInMaxMaterial;
	}

	// Multitexture stage environments (Normal shader only)
	for (uint stage = 0; stage < NumStages && stage < IDRV_MAT_MAXTEXTURES; stage++)
	{
		if (iShaderType != ShaderNormal) continue;
		const CStageParams &st = p.Stages[stage];

		sint32 opRGB = st.iRgbOperation;
		if (opRGB < 5)
			material.texEnvOpRGB(stage, (CMaterial::TTexOperator)(opRGB - 1));
		else if (opRGB == 6)
			material.texEnvOpRGB(stage, CMaterial::Mad);
		else
			material.texEnvOpRGB(stage, (CMaterial::TTexOperator)(st.iRgbBlendSource + 3));
		material.texEnvArg0RGB(stage, (CMaterial::TTexSource)(st.iRgbArg0 - 1), (CMaterial::TTexOperand)(st.iRgbArg0Operand - 1));
		// Arg1 and Arg2 lists start with Previous: 1..3 are Previous, Diffuse, Constant; 4 Texture
		if (st.iRgbArg1 == 4)
			material.texEnvArg1RGB(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iRgbArg1Operand - 1));
		else
			material.texEnvArg1RGB(stage, (CMaterial::TTexSource)(st.iRgbArg1), (CMaterial::TTexOperand)(st.iRgbArg1Operand - 1));
		if (st.iRgbArg2 == 4)
			material.texEnvArg2RGB(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iRgbArg2Operand - 1));
		else
			material.texEnvArg2RGB(stage, (CMaterial::TTexSource)(st.iRgbArg2), (CMaterial::TTexOperand)(st.iRgbArg2Operand - 1));

		sint32 opAlpha = st.iAlphaOperation;
		if (opAlpha < 5)
			material.texEnvOpAlpha(stage, (CMaterial::TTexOperator)(opAlpha - 1));
		else if (opAlpha == 6)
			material.texEnvOpAlpha(stage, CMaterial::Mad);
		else
			material.texEnvOpAlpha(stage, (CMaterial::TTexOperator)(st.iAlphaBlendSource + 3));
		material.texEnvArg0Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg0 - 1), (CMaterial::TTexOperand)(st.iAlphaArg0Operand - 1));
		if (st.iAlphaArg1 == 4)
			material.texEnvArg1Alpha(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iAlphaArg1Operand - 1));
		else
			material.texEnvArg1Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg1), (CMaterial::TTexOperand)(st.iAlphaArg1Operand - 1));
		if (st.iAlphaArg2 == 4)
			material.texEnvArg2Alpha(stage, CMaterial::Texture, (CMaterial::TTexOperand)(st.iAlphaArg2Operand - 1));
		else
			material.texEnvArg2Alpha(stage, (CMaterial::TTexSource)(st.iAlphaArg2), (CMaterial::TTexOperand)(st.iAlphaArg2Operand - 1));

		// Constant color + alpha
		CRGBA nelConstantColor = convertColor(st.cConstant);
		nelConstantColor.A = (uint8)st.iConstantAlpha;
		material.texConstantColor(stage, nelConstantColor);

		// Texture addressing mode. The first stage with a texture shader turns every stage's mode
		// to TextureOff, so stages left on "Disable" become TextureOff.
		sint32 texEnvMode = st.iTextureShader;
		if (texEnvMode > 1)
		{
			material.enableTexAddrMode();
			material.setTexAddressingMode((uint8)stage, (CMaterial::TTexAddressingMode)(texEnvMode - 2));
		}
	}

	materialInfo.MaterialName = p.Name;
	return true;
}

} /* namespace NLMTL */

/* end of file */
