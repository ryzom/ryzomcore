/**
 * \file track_build.h
 * \brief Shared Max controller → NL3D ITrack builders (buildATrack).
 *
 * Replicates CExportNel::buildATrack / createKeyFramer key conversions so both
 * pipeline_max_export_anim and pipeline_max_export_shape produce identical track
 * bytes. Supports typePos / typeRotation / typeScale / typeFloat / typeColor.
 *
 * \author Jan Boon (Kaetemi)
 * \author Grok 4.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_MAX_EXPORT_COMMON_TRACK_BUILD_H
#define PIPELINE_MAX_EXPORT_COMMON_TRACK_BUILD_H

#include <nel/misc/types_nl.h>
#include <nel/misc/vector.h>

#include <nel/3d/track.h>

#include <string>

namespace NL3D { class CAnimation; }
namespace PIPELINE { namespace MAX { namespace BUILTIN {
class CReferenceMaker;
class INode;
struct CStorageBezScaleKey;
struct CStorageTCBRotKey;
} } }

namespace TRACKBUILD {

/// Max ticks per second (GetTicksPerFrame * GetFrameRate = 4800).
static const float TICKS_PER_SECOND = 4800.0f;

enum TNelValueType
{
	typePos,
	typeRotation,
	typeScale,
	typeFloat,
	typeColor
};

/// The time of a key in seconds (CExportNel::convertTime: the ticks divided by GetTicksPerFrame * GetFrameRate)
inline float convertTime(sint32 ticks)
{
	return (float)ticks / TICKS_PER_SECOND;
}

/// What a caller may watch of the keys a track is built from (the animation tool prints them under its PMB_ANIM_DUMP_*
/// switches)
class IKeyWatcher
{
public:
	virtual ~IKeyWatcher() { }
	virtual void bezierScaleKeys(const PIPELINE::MAX::BUILTIN::CStorageBezScaleKey *keys, uint count) { }
	virtual void tcbRotationKeys(const PIPELINE::MAX::BUILTIN::CStorageTCBRotKey *keys, uint count) { }
};

/// The watcher of the tracks built from now on, NULL for none (the caller keeps it alive)
void setKeyWatcher(IKeyWatcher *watcher);

/// Build a NeL track from a typed Max keyframer controller, or NULL when unsupported / no keys.
/// Mirrors plugin_max/nel_mesh_lib/export_anim.cpp CExportNel::buildATrack.
NL3D::ITrack *buildATrack(PIPELINE::MAX::BUILTIN::CReferenceMaker *ctrl, TNelValueType type);

/// The NeL scale of the value of a scale key (its factors s and the quaternion q of its axis system): the diagonal of
/// Inverse(srtm) * ScaleMatrix(s) * srtm, srtm the matrix of q, as CExportNel::buildNelKey makes it with the modelling
/// program's operations.
NLMISC::CVector scaleKeyValue(const float s[3], const float q[4]);

/// First-wins add (delete track if the name is already present). TAnimation: NL3D::CAnimation, or a holder of tracks with
/// its getTrackByName and addTrack.
template <class TAnimation>
void addTrackChecked(TAnimation &animation, const std::string &name, NL3D::ITrack *track)
{
	if (!track) return;
	if (animation.getTrackByName(name.c_str()))
	{
		delete track;
		return;
	}
	animation.addTrack(name, track);
}

/// What the walks of the tracks of a node give their caller: each track, and what a caller may say of the controllers
/// (the animation tool lists the animated controllers that give no track; the animation of the shape route says nothing)
class ITrackWalkSink
{
public:
	virtual ~ITrackWalkSink() { }
	/// The track of a controller under its name, NULL when the controller gives none (the first track of a name wins)
	virtual void take(const std::string &name, NL3D::ITrack *track) = 0;
	/// The controller a track was asked of (owner: the node, or the modifier, it belongs to), with the track it gave
	virtual void asked(PIPELINE::MAX::BUILTIN::CReferenceMaker *ctrl, const NL3D::ITrack *track, const std::string &owner, TNelValueType type) { }
	/// The rotation or the position of a node gave no track (what: "rotation" or "position")
	virtual void noTransformTrack(PIPELINE::MAX::BUILTIN::INode &node, PIPELINE::MAX::BUILTIN::CReferenceMaker *ctrl, const char *what) { }
	/// The transform controller of a node is neither a PRS nor a LookAt controller: no track is built of it
	virtual void otherTransform(PIPELINE::MAX::BUILTIN::INode &node, PIPELINE::MAX::BUILTIN::CReferenceMaker *transform) { }
};

/// The tracks of the transform of a node (CExportNel::addNodeTracks): its scale, its rotation (a PRS controller) and its
/// position, named parentName + the value name, and of a camera node with a LookAt controller (isCamera: its object has
/// the camera superclass) its roll and the position of its target
void addNodeTracks(PIPELINE::MAX::BUILTIN::INode &node, const std::string &parentName, ITrackWalkSink &sink);

/// The tracks of the factors of the Morpher of a node (MAXSCENE::morpherOf; CExportNel::addMorphTracks): one per channel
/// with a target, named parentName + the target's name + "MorphFactor"
void addMorphTracks(PIPELINE::MAX::BUILTIN::INode &node, const std::string &parentName, ITrackWalkSink &sink);

} /* namespace TRACKBUILD */

#endif /* PIPELINE_MAX_EXPORT_COMMON_TRACK_BUILD_H */

/* end of file */
