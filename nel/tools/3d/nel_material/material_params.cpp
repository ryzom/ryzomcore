/**
 * \file material_params.cpp
 * \brief See material_params.h.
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
#include "material_params.h"

#include "material_catalogue.h"

namespace NLMTL {

bool CParamTrack::operator==(const CParamTrack &o) const
{
	return Interpolation == o.Interpolation && Keys == o.Keys && HasRange == o.HasRange
	    && RangeBegin == o.RangeBegin && RangeEnd == o.RangeEnd && ControllerClass == o.ControllerClass && AtTime == o.AtTime;
}

// The values come from the texmap field rows of the catalogue; the members are initialised first so
// that no field is ever read uninitialised.
CTextureSlot::CTextureSlot()
    : Enabled(false)
    , TexGen(false)
    , Kind(TexMapNone)
    , UOffset(0.f)
    , VOffset(0.f)
    , UTiling(1.f)
    , VTiling(1.f)
    , UAngle(0.f)
    , VAngle(0.f)
    , WAngle(0.f)
    , WrapU(true)
    , WrapV(true)
    , MapChannel(1)
    , CropApply(false)
    , CropU(0.f)
    , CropV(0.f)
    , CropW(1.f)
    , CropH(1.f)
{
	applyTexMapDefaults(*this);
}

void CTextureSlot::resetTexMap()
{
	applyTexMapDefaults(*this);
	Facts = CTextureSlotFacts();
}

bool CTextureSlot::operator==(const CTextureSlot &o) const
{
	if (Enabled != o.Enabled || TexGen != o.TexGen || Kind != o.Kind || ClassName != o.ClassName || Name != o.Name || File != o.File)
		return false;
	for (uint i = 0; i < NumMultiBitmapFiles; ++i)
		if (MultiFiles[i] != o.MultiFiles[i]) return false;
	for (uint i = 0; i < NumCubeFaces; ++i)
		if (CubeFiles[i] != o.CubeFiles[i]) return false;
	if (UOffset != o.UOffset || VOffset != o.VOffset || UTiling != o.UTiling || VTiling != o.VTiling
	    || UAngle != o.UAngle || VAngle != o.VAngle || WAngle != o.WAngle
	    || WrapU != o.WrapU || WrapV != o.WrapV || MapChannel != o.MapChannel)
		return false;
	if (CropApply != o.CropApply || CropU != o.CropU || CropV != o.CropV || CropW != o.CropW || CropH != o.CropH)
		return false;
	for (uint i = 0; i < NumTexMatCoords; ++i)
		if (Tracks[i] != o.Tracks[i]) return false;
	return true;
}

CStandardMap::CStandardMap()
    : Present(false)
    , Enabled(false)
{
}

bool CStandardMap::operator==(const CStandardMap &o) const
{
	return Present == o.Present && Enabled == o.Enabled && ClassName == o.ClassName && Name == o.Name;
}

CStageParams::CStageParams()
    : iRgbOperation(1)
    , iRgbBlendSource(1)
    , iRgbArg0(1)
    , iRgbArg1(1)
    , iRgbArg2(1)
    , iRgbArg0Operand(1)
    , iRgbArg1Operand(1)
    , iRgbArg2Operand(1)
    , iAlphaOperation(1)
    , iAlphaBlendSource(1)
    , iAlphaArg0(1)
    , iAlphaArg1(1)
    , iAlphaArg2(1)
    , iAlphaArg0Operand(3)
    , iAlphaArg1Operand(3)
    , iAlphaArg2Operand(3)
    , iTextureShader(1)
    , iConstantAlpha(255)
{
	applyStageDefaults(*this);
}

bool CStageParams::operator==(const CStageParams &o) const
{
	return cConstant == o.cConstant && iRgbOperation == o.iRgbOperation && iRgbBlendSource == o.iRgbBlendSource
	    && iRgbArg0 == o.iRgbArg0 && iRgbArg1 == o.iRgbArg1 && iRgbArg2 == o.iRgbArg2
	    && iRgbArg0Operand == o.iRgbArg0Operand && iRgbArg1Operand == o.iRgbArg1Operand && iRgbArg2Operand == o.iRgbArg2Operand
	    && iAlphaOperation == o.iAlphaOperation && iAlphaBlendSource == o.iAlphaBlendSource
	    && iAlphaArg0 == o.iAlphaArg0 && iAlphaArg1 == o.iAlphaArg1 && iAlphaArg2 == o.iAlphaArg2
	    && iAlphaArg0Operand == o.iAlphaArg0Operand && iAlphaArg1Operand == o.iAlphaArg1Operand && iAlphaArg2Operand == o.iAlphaArg2Operand
	    && iTextureShader == o.iTextureShader && iConstantAlpha == o.iConstantAlpha;
}

CMaterialParams::CMaterialParams()
    : Kind(MaterialNel)
    , Version(ScriptVersionCurrent)
{
	// Every scalar member is set from its catalogue row.
	applyCatalogueDefaults(*this);
}

bool CMaterialParams::operator==(const CMaterialParams &o) const
{
	if (Kind != o.Kind || Version != o.Version || Name != o.Name)
		return false;
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		if (rows[i].Type != ParamTexMap && getParam(*this, rows[i].Id) != getParam(o, rows[i].Id))
			return false;
	for (uint s = 0; s < NumTextureSlots; ++s)
		if (Slots[s] != o.Slots[s]) return false;
	if (OpacityMap != o.OpacityMap) return false;
	return Notes == o.Notes;
}

bool CMaterialParams::isConstant(TParamId param) const
{
	for (uint i = 0; i < Notes.size(); ++i)
		if (Notes[i].Param == param) return false;
	return true;
}

} /* namespace NLMTL */

/* end of file */
