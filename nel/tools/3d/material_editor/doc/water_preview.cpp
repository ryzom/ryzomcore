/**
 * \file water_preview.cpp
 * \brief See water_preview.h.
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

#include "water_preview.h"

#include <nel/misc/common.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/vector_2f.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/water_shape.h>

using namespace NLMTL;

namespace NLMTLDOC {

namespace {

// The texture slots of a water material (the water build's table)
const uint s_EnvAbove = 0;
const uint s_EnvAboveBlend = 1;
const uint s_EnvUnder = 2;
const uint s_EnvUnderBlend = 3;
const uint s_Bump = 4;
const uint s_Displace = 5;
const uint s_Colour = 6;

bool holdsTexMap(const CTextureSlot &slot)
{
	return slot.Kind != TexMapNone;
}

/// The texture of a slot as the water build makes it: a file of a bitmap, the files of a multi
/// bitmap up to the last one set; NULL for another texmap or a multi bitmap without a file.
NL3D::ITexture *slotTexture(const CTextureSlot &slot, const ITextureResolver &resolver)
{
	if (slot.Kind == TexMapBitmap)
	{
		if (slot.File.empty())
			return nullptr;
		NL3D::CTextureFile *texture = new NL3D::CTextureFile();
		texture->setFileName(resolver.textureFileName(slot.File));
		return texture;
	}
	if (slot.Kind == TexMapMultiBitmap)
	{
		uint used = 0;
		for (uint k = 0; k < NumMultiBitmapFiles; ++k)
			if (!slot.MultiFiles[k].empty())
				used = k + 1;
		if (used == 0)
			return nullptr;
		NL3D::CTextureMultiFile *texture = new NL3D::CTextureMultiFile(used);
		for (uint k = 0; k < used; ++k)
			if (!slot.MultiFiles[k].empty())
				texture->setFileName(k, resolver.textureFileName(slot.MultiFiles[k]).c_str());
		return texture;
	}
	return nullptr;
}

/// A map and, when the next slot holds a texmap that gives a texture, the blend of both.
NL3D::ITexture *blendedTexture(const CMaterialParams &params, uint first, uint second, const ITextureResolver &resolver)
{
	NL3D::ITexture *t0 = slotTexture(params.Slots[first], resolver);
	if (!t0 || !holdsTexMap(params.Slots[second]))
		return t0;
	NL3D::ITexture *t1 = slotTexture(params.Slots[second], resolver);
	if (!t1)
		return t0;
	NL3D::CTextureBlend *blend = new NL3D::CTextureBlend();
	blend->setBlendTexture(0, t0);
	blend->setBlendTexture(1, t1);
	return blend;
}

/// A copy of a shape through its serial.
NLMISC::CSmartPtr<NL3D::IShape> cloneShape(const NL3D::IShape &shape)
{
	NLMISC::CMemStream out(false);
	NL3D::CShapeStream write(const_cast<NL3D::IShape *>(&shape));
	write.serial(out);
	NLMISC::CMemStream in(true);
	in.fill(out.buffer(), out.length());
	NL3D::CShapeStream read;
	read.serial(in);
	return read.getShapePointer();
}

} // namespace

bool rebuildWaterShape(const NL3D::CWaterShape &built, const CMaterialParams &params, const ITextureResolver &resolver,
    NLMISC::CSmartPtr<NL3D::IShape> &out, std::string &error)
{
	out = nullptr;
	// what the water build requires: the environment above, the bump and the displacement
	const uint required[] = { s_EnvAbove, s_Bump, s_Displace };
	for (uint i = 0; i < sizeof(required) / sizeof(required[0]); ++i)
	{
		const CTextureSlot &slot = params.Slots[required[i]];
		if (!slot.Enabled || !holdsTexMap(slot))
		{
			error = NLMISC::toString("Texture slot %u of a water material must be enabled and hold a map (the environment in slot 1, the bump in "
			                         "slot 5, the displacement in slot 6): the export makes no water shape without it.",
			    required[i] + 1);
			return false;
		}
	}
	NLMISC::CSmartPtr<NL3D::ITexture> envAbove = blendedTexture(params, s_EnvAbove, s_EnvAboveBlend, resolver);
	NLMISC::CSmartPtr<NL3D::ITexture> bump = slotTexture(params.Slots[s_Bump], resolver);
	NLMISC::CSmartPtr<NL3D::ITexture> displace = slotTexture(params.Slots[s_Displace], resolver);
	if (!envAbove || !bump || !displace)
	{
		error = "The environment, bump or displacement map of the water material is not a bitmap or multi bitmap with a file: the export "
		        "makes no water shape.";
		return false;
	}
	NLMISC::CSmartPtr<NL3D::ITexture> envUnder = holdsTexMap(params.Slots[s_EnvUnder]) ? blendedTexture(params, s_EnvUnder, s_EnvUnderBlend, resolver)
	                                                                                   : nullptr;
	// the color map: the map of its slot, whether the switch of the slot is on or off; the switch makes the export refuse a
	// map that is not a bitmap
	const CTextureSlot &colourSlot = params.Slots[s_Colour];
	if (colourSlot.Enabled && holdsTexMap(colourSlot) && colourSlot.Kind != TexMapBitmap && colourSlot.Kind != TexMapMultiBitmap)
	{
		error = "Texture slot 7 of a water material is switched on and holds a map that is not a bitmap or multi bitmap: the export makes no water "
		        "shape with it. Put a bitmap in the slot, or switch the slot off.";
		return false;
	}
	NLMISC::CSmartPtr<NL3D::ITexture> colour = holdsTexMap(colourSlot) ? slotTexture(colourSlot, resolver) : nullptr;

	// the outline, the placement and the distance as built
	NLMISC::CSmartPtr<NL3D::IShape> copy = cloneShape(built);
	NL3D::CWaterShape *water = dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)copy);
	if (!water)
	{
		error = "The water shape cannot be copied.";
		return false;
	}
	water->setEnvMap(0, envAbove);
	water->setEnvMap(1, envUnder);
	water->setHeightMap(0, displace);
	water->setHeightMap(1, bump);
	water->setHeightMapScale(0, NLMISC::CVector2f(params.fDisplaceMapUScale, params.fDisplaceMapVScale));
	water->setHeightMapScale(1, NLMISC::CVector2f(params.fBumpUScale, params.fBumpVScale));
	water->setHeightMapSpeed(0, NLMISC::CVector2f(params.fDisplaceMapUSpeed, params.fDisplaceMapVSpeed));
	water->setHeightMapSpeed(1, NLMISC::CVector2f(params.fBumpUSpeed, params.fBumpVSpeed));
	water->setColorMap(colour);
	water->setWaveHeightFactor(params.fWaterHeightFactor);
	water->setWaterPoolID((uint32)params.iWaterPoolID);
	out = copy;
	return true;
}

} /* namespace NLMTLDOC */

/* end of file */
