/**
 * \file param_diff.cpp
 * \brief See param_diff.h.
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

#include "param_diff.h"

using namespace NLMTL;

namespace NLMTLDOC {

void SParamsDiff::fill(SMaterialChange &change) const
{
	change.Keys.clear();
	change.Tracks.clear();
	for (size_t i = 0; i < Edits.size(); ++i)
		change.Keys.push_back(Edits[i].Key);
	for (size_t i = 0; i < Tracks.size(); ++i)
		change.Tracks.push_back(Tracks[i].Track);
	change.NameChanged = NameChanged;
}

SParamsDiff diffParams(const CMaterialParams &before, const CMaterialParams &after)
{
	SParamsDiff diff;
	const std::vector<CParamInfo> &rows = paramCatalogue();
	for (size_t i = 0; i < rows.size(); ++i)
	{
		if (rows[i].Type == ParamTexMap)
			continue;
		CParamKey key(rows[i].Id);
		CParamValue a = getValue(before, key);
		CParamValue b = getValue(after, key);
		if (a != b)
			diff.Edits.push_back(SParamEdit(key, a, b));
	}
	const std::vector<CTexFieldInfo> &fields = texFieldCatalogue();
	for (uint s = 0; s < NumTextureSlots; ++s)
	{
		for (size_t f = 0; f < fields.size(); ++f)
		{
			CParamKey key(textureParam(s), fields[f].Id);
			CParamValue a = getValue(before, key);
			CParamValue b = getValue(after, key);
			if (a != b)
				diff.Edits.push_back(SParamEdit(key, a, b));
		}
		for (uint c = 0; c < NumTexMatCoords; ++c)
		{
			if (before.Slots[s].Tracks[c] != after.Slots[s].Tracks[c])
			{
				STrackEdit t;
				t.Track = STrackRef(s, (TTexMatCoord)c);
				t.Old = before.Slots[s].Tracks[c];
				t.New = after.Slots[s].Tracks[c];
				diff.Tracks.push_back(t);
			}
		}
	}
	// the values of a material that is no NeL Material
	for (uint f = 0; f < (uint)NumStandardFields; ++f)
	{
		CParamKey key((TStandardField)f);
		CParamValue a = getValue(before, key);
		CParamValue b = getValue(after, key);
		if (a != b)
			diff.Edits.push_back(SParamEdit(key, a, b));
	}
	if (before.Name != after.Name)
	{
		diff.NameChanged = true;
		diff.OldName = before.Name;
		diff.NewName = after.Name;
	}
	return diff;
}

bool applyDiff(CMaterialParams &params, const SParamsDiff &diff, bool forward, std::string *error)
{
	for (size_t i = 0; i < diff.Edits.size(); ++i)
	{
		const SParamEdit &e = diff.Edits[i];
		if (!setValue(params, e.Key, forward ? e.New : e.Old, error))
			return false;
	}
	for (size_t i = 0; i < diff.Tracks.size(); ++i)
	{
		const STrackEdit &t = diff.Tracks[i];
		if (t.Track.Slot >= NumTextureSlots || (uint)t.Track.Coord >= (uint)NumTexMatCoords)
		{
			if (error)
				*error = "an animation track outside the texture slots";
			return false;
		}
		params.Slots[t.Track.Slot].Tracks[t.Track.Coord] = forward ? t.New : t.Old;
	}
	if (diff.NameChanged)
		params.Name = forward ? diff.NewName : diff.OldName;
	return true;
}

static bool needsShape(const CParamKey &key, const CMaterialParams &before, const CMaterialParams &after)
{
	// (a map of a Standard material: the export's own path builds the material again from the scene)
	if (key.isStandardField())
		return true;
	if (key.isTexField())
	{
		switch (key.Field)
		{
		case TexFieldKind:
		case TexFieldMapChannel:
		case TexFieldCropApply:
		case TexFieldCropU:
		case TexFieldCropV:
		case TexFieldCropW:
		case TexFieldCropH:
			return true;
		default:
			return false;
		}
	}
	const TParamId p = key.Param;
	if (p >= P_bEnableSlot_1 && p < P_bEnableSlot_1 + NumTextureSlots)
		return true;
	if (p >= P_bTexGen_1 && p < P_bTexGen_1 + NumTextureSlots)
		return true;
	switch (p)
	{
	case P_bColorVertex:
	case P_bAlphaVertex:
	case P_iAlphaVertexChannel:
	case P_iShaderType:
	case P_bLightMap:
	case P_bWater:
	case P_bUserColor:
	case P_bSpecular:
	case P_bNormalShader:
	case P_bPerPixelLightingShader:
	case P_iLightMapChannel:
	case P_bUnlighted:
		return true;
	case P_bAlphaBlend:
	case P_bAlphaTest:
		// the vertex alpha is taken only with blending or alpha test
		return before.bAlphaVertex || after.bAlphaVertex;
	default:
		return false;
	}
}

uint32 genericRebuild(const CMaterialParams &before, const CMaterialParams &after, const SParamsDiff &diff)
{
	uint32 flags = RebuildNone;
	if (!diff.Tracks.empty())
		flags |= RebuildAnimation;
	if (diff.Edits.empty() && !diff.NameChanged)
		return flags;
	flags |= RebuildMaterial;
	// A water material is built into a water shape from its parameters
	if (before.bWater || after.bWater || diff.NameChanged)
		return flags | RebuildShape;
	for (size_t i = 0; i < diff.Edits.size(); ++i)
		if (needsShape(diff.Edits[i].Key, before, after))
			return flags | RebuildShape;
	return flags;
}

bool bakedIntoVertexColors(const CParamKey &key)
{
	return key.isParam() && (key.Param == P_cDiffuse || key.Param == P_pOpacity);
}

} /* namespace NLMTLDOC */

/* end of file */
