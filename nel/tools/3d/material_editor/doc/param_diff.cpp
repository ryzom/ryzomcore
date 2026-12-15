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

#include <nel/misc/string_common.h>

#include "../../nel_material/material_build.h"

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

bool isPlacementRow(TTexField field)
{
	switch (field)
	{
	case TexFieldUOffset:
	case TexFieldVOffset:
	case TexFieldUTiling:
	case TexFieldVTiling:
	case TexFieldUAngle:
	case TexFieldVAngle:
	case TexFieldWAngle:
	case TexFieldMapChannel:
		return true;
	default:
		return false;
	}
}

std::string maxPlacementAnimationNote(const CMaterialParams &params, bool turn)
{
	return maxPlacementAnimationNoteAt(params, turn, "frame 0");
}

std::string maxPlacementAnimationNoteAt(const CMaterialParams &params, bool turn, const std::string &at)
{
	// An animation of the placement plays in the game through the animated material of a shape: the tracks of the
	// offsets, tilings and W angle of a NeL Material that exports its texture matrix, in the default animation of a node
	// with Export animated materials, which the shape process writes for a node with Allow automatic animation. No
	// track turns a map about U or V (CAnimatedMaterial has none), and a Standard material has no texture matrix
	if (turn)
		return "No export animates a turn about U or V: the value at " + at + " goes into "
		    + (params.Kind == MaterialNel && params.bExportTextureMatrix ? "the texture matrix of the material" : "the texture coordinates")
		    + ", and the texture does not turn.";
	const std::string where = " (in the Animation rollout of the Node page; the shape process writes the animation of a node with Allow automatic animation)";
	if (params.Kind != MaterialNel)
		return "A Standard material has no texture matrix, so the export puts the value at " + at
		    + " into the texture coordinates and the texture does not move. A NeL Material with Export texture matrix exports the animation.";
	if (!params.bExportTextureMatrix)
		return "The material does not export its texture matrix, so the export puts the value at " + at
		    + " into the texture coordinates and the texture does not move. To export the animation, turn on Export texture matrix, and Export "
		      "animated materials on the nodes that show the material"
		    + where + ".";
	return "The texture matrix of the material starts at the value at " + at + ", and the animation moves it on a node with Export animated materials"
	    + where + "; on another node the texture does not move.";
}

std::string placementNote(const CMaterialParams &params, uint slot)
{
	return placementNote(params, slot, maxPlacementAnimationNote);
}

std::string placementNote(const CMaterialParams &params, uint slot, const TPlacementAnimationNote &animation)
{
	if (slot >= NumTextureSlots)
		return std::string();
	const CPlacementFate fate = placementFate(params, slot);
	if (!fate.Used)
		return std::string();
	const CTextureSlot &texture = params.Slots[slot];
	std::string note;
	if (fate.ReadsSlot >= 0)
	{
		const std::string other = NLMISC::toString("Texture %d", fate.ReadsSlot + 1);
		note += NLMISC::toString("The placement and crop of this texture are not exported: it uses map channel %d, as ", (sint)texture.MapChannel) + other
		    + " before it does, so the object stores those texture coordinates once, placed as " + other
		    + ". Give this texture a map channel of its own, or turn on Export texture matrix. (An object whose other materials use the two textures on "
		      "different map channels stores both; this placement is exported there.) ";
	}
	const std::string alone = ": the texture is exported on its map channel with its offset, tiling and angles alone";
	if (!texture.Facts.UnreadPlacement.empty())
		note += "The file sets " + texture.Facts.UnreadPlacement + " for this map, which is not exported" + alone + ", as the 3ds Max plugin exports it. ";
	if (!texture.Facts.UnreadUnlikeReference.empty())
		note += "The file sets " + texture.Facts.UnreadUnlikeReference + " for this map, which this export does not do" + alone
		    + ". The 3ds Max plugin exports that setting, so its shapes differ. ";
	if (!texture.Facts.UnreadNotKnown.empty())
		note += "The file sets " + texture.Facts.UnreadNotKnown + " for this map, which is not exported" + alone + ". ";
	// what becomes of the keys of the placement, by the kind of file (the sentences of its backend)
	CTextureSlot keyed = texture;
	keyed.Facts.AnimatedRead.clear();
	const std::string tracked = animatedPlacementText(keyed);
	if (!tracked.empty())
		note += "Animated in the file: " + tracked + ". " + animation(params, false) + " ";
	if (!texture.Facts.AnimatedRead.empty())
		note += "Animated in the file: " + texture.Facts.AnimatedRead + ". " + animation(params, true) + " ";
	if (!texture.Facts.AnimatedNotRead.empty())
		note += "Driven by a controller the export does not read: " + texture.Facts.AnimatedNotRead
		    + ". The export uses 0 for such an offset or angle and 1 for such a tiling; a Linear Float or Bezier Float controller is read. ";
	if (!note.empty())
		note.resize(note.size() - 1);
	return note;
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
		// (the placement of a map is baked into the UVs of the mesh, unless the material exports it as its texture matrix)
		case TexFieldUOffset:
		case TexFieldVOffset:
		case TexFieldUTiling:
		case TexFieldVTiling:
		case TexFieldUAngle:
		case TexFieldVAngle:
		case TexFieldWAngle:
			return !before.bExportTextureMatrix || !after.bExportTextureMatrix;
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
	// (with it the placements of the maps are the texture matrix of the material, without it they are in the UVs)
	case P_bExportTextureMatrix:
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
	// A track that starts at another value moves the placement the export takes, which is the one at frame 0
	// (NLMTL::placementAtFileTime): the texture matrix of a material that exports it, the UVs of the mesh of one
	// that does not
	for (size_t i = 0; i < diff.Tracks.size(); ++i)
	{
		float was = 0.f, is = 0.f;
		const bool had = trackValueAtFileTime(diff.Tracks[i].Old, was), has = trackValueAtFileTime(diff.Tracks[i].New, is);
		if (had == has && (!has || was == is))
			continue;
		flags |= RebuildMaterial;
		if (!before.bExportTextureMatrix || !after.bExportTextureMatrix)
			flags |= RebuildShape;
	}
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
