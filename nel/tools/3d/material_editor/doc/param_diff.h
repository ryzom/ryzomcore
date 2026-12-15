/**
 * \file param_diff.h
 * \brief What differs between two parameter sets of a NeL material, by catalogue key, and what such a
 * difference needs rebuilt before the view shows it.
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

#ifndef NLMTLDOC_PARAM_DIFF_H
#define NLMTLDOC_PARAM_DIFF_H

#include <nel/misc/types_nl.h>

#include <functional>
#include <string>
#include <vector>

#include "doc_types.h"

namespace NLMTLDOC {

/// One scalar parameter or texmap field: its value before and after.
struct SParamEdit
{
	NLMTL::CParamKey Key;
	NLMTL::CParamValue Old;
	NLMTL::CParamValue New;

	SParamEdit() { }
	SParamEdit(const NLMTL::CParamKey &key, const NLMTL::CParamValue &oldValue, const NLMTL::CParamValue &newValue)
	    : Key(key)
	    , Old(oldValue)
	    , New(newValue)
	{
	}
	bool operator==(const SParamEdit &o) const { return Key == o.Key && Old == o.Old && New == o.New; }
};

/// One animation track: its key list (the whole track) before and after.
struct STrackEdit
{
	STrackRef Track;
	NLMTL::CParamTrack Old;
	NLMTL::CParamTrack New;

	bool operator==(const STrackEdit &o) const { return Track == o.Track && Old == o.Old && New == o.New; }
};

/// The difference of two parameter sets.
struct SParamsDiff
{
	/// Script parameters in catalogue order, then the texmap fields of slots 0..7 in field order.
	std::vector<SParamEdit> Edits;
	std::vector<STrackEdit> Tracks;
	/// The Name differs (Old and New names are the two sets' names).
	bool NameChanged;
	std::string OldName, NewName;

	SParamsDiff()
	    : NameChanged(false)
	{
	}
	bool empty() const { return Edits.empty() && Tracks.empty() && !NameChanged; }
	/// The keys and tracks of a material change.
	void fill(SMaterialChange &change) const;
};

/// Every catalogue key and track whose value differs, and the name. Kind, version and the notes are
/// not compared (they do not change by edits).
SParamsDiff diffParams(const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after);

/// Sets the New values of a difference (forward) or its Old values on params, tracks and name
/// included. False, with the reason, when a value does not type-check (NLMTL::setValue).
bool applyDiff(NLMTL::CMaterialParams &params, const SParamsDiff &diff, bool forward, std::string *error = nullptr);

/**
 * What a difference needs before the view shows it (TRebuildFlag mask), by the rules of the .max shape
 * build (analysis 02 section 4.5, and the vertex colours the mesh build modulates by the material):
 *
 * - RebuildShape: a texture slot enabled or disabled, its texgen, its texmap kind, map channel or
 *   crop; the vertex colour and vertex alpha flags and channel (blend and alpha test too while vertex
 *   alpha is on); the shader type and the flags derived from it, the lightmap channel; unlighted; the
 *   name (animated materials are bound by name); every parameter of a material that is or becomes a
 *   water material (the water shape is built from them).
 * - RebuildMaterial: everything else that changes the built material. The diffuse colour and the
 *   opacity are also baked into vertex colours: a backend raises those to RebuildShape when a shape
 *   that uses the material has vertex colours (SDocShape::VertexColors).
 * - RebuildAnimation: an animation track. A track whose value at frame 0 changes also moves the placement the
 *   export takes (NLMTL::placementAtFileTime): RebuildMaterial for the texture matrix, and RebuildShape where the
 *   material does not export its texture matrix (the placement is in the UVs of the mesh).
 *
 * A backend refines this for its own build (the assimp route reads no mesh-side parameter).
 */
uint32 genericRebuild(const NLMTL::CMaterialParams &before, const NLMTL::CMaterialParams &after, const SParamsDiff &diff);

/// Whether a key's change is baked into the vertex colours of a .max mesh build (cDiffuse, pOpacity).
bool bakedIntoVertexColors(const NLMTL::CParamKey &key);

/// Whether a field of a texture slot is one of its placement: an offset, a tiling, an angle or the map channel.
bool isPlacementRow(NLMTL::TTexField field);

/// What the user is told of the placement of texture slot `slot` (from 0) of a material with these parameters,
/// beside its values: where the export does not give the texture the placement its rows show (it reads the texture
/// coordinates of an earlier texture; the file sets something beside the coordinates that the export does not do,
/// a mirror, an environment mapping, other axes; a coordinate is driven by a controller the export does not read),
/// and what becomes of an animated coordinate: where the material does not export its texture matrix (a Standard
/// material has none), where it does and the animation needs the switches of the nodes, and for a turn about U or V,
/// which no export animates. One sentence or two per remark, joined by a space; empty when the placement is exported
/// as the rows show it and nothing of it is animated, and for a slot that gives no texture with texture coordinates
/// of the mesh. The rows of the placement show it in their tooltip, the endpoint gives it as "placement_note" of those
/// parameters. What becomes of an animated coordinate depends on the kind of file: animation gives those sentences
/// (IBackend::placementAnimationNote, CDocument::placementNote); without it, the reading of a .max file.
std::string placementNote(const NLMTL::CMaterialParams &params, uint slot);
/// The sentences that follow "Animated in the file: <the keys>." in placementNote, for the kind of file: what its export
/// takes at frame 0, whether the texture moves in the game, and what to do for it to move. turn: keys on a turn about U
/// or V, which no export animates; else keys on an offset, a tiling or the W angle.
typedef std::function<std::string(const NLMTL::CMaterialParams &params, bool turn)> TPlacementAnimationNote;
std::string placementNote(const NLMTL::CMaterialParams &params, uint slot, const TPlacementAnimationNote &animation);
/// Those sentences for a .max file: the shape process puts the value at the time of the file (at: "frame 0", the time of
/// a file saved there) into the texture coordinates of a material without a texture matrix, and writes the tracks of a
/// texture matrix into the default animation of a node with Export animated materials.
std::string maxPlacementAnimationNote(const NLMTL::CMaterialParams &params, bool turn);
std::string maxPlacementAnimationNoteAt(const NLMTL::CMaterialParams &params, bool turn, const std::string &at);

} /* namespace NLMTLDOC */

#endif /* NLMTLDOC_PARAM_DIFF_H */

/* end of file */
