/**
 * \file export_stream_versions.h
 * \brief The stream versions of the files the export tools write, and why: the one place the shape, vegetable and
 * character LOD tools, the glTF converter and its reader, the lightmapper, the zone export and the zone painter take
 * them from.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#ifndef NL_GLTF_EXPORT_STREAM_VERSIONS_H
#define NL_GLTF_EXPORT_STREAM_VERSIONS_H

#include <nel/misc/types_nl.h>

namespace NLGLTF {

/** The stream versions a file is written with, where the serializers of NeL write a later one than an export of
 *	another time holds. Each older version holds the same fields as the later one, or fewer, and every reader of NeL
 *	and of these tools reads both. (The buffers of the export plugin of 2004, a vertex buffer header of version 3 and
 *	an index buffer of version 2, the engine no longer writes: it writes their current versions, which the reference
 *	export holds, and reads both.)
 */
struct SStreamVersions
{
	/// CMeshBase of version 9 in place of 10 (the version byte only: version 10 adds no field)
	bool OldMeshBase;
	/// CWaterShape of version 4 in place of 7 (its last four fields, 14 bytes, not written: the realtime reflection,
	/// the fresnel bias, scale and power, and the reflectivity of the environment map)
	bool OldWaterShape;
	/// CZone of version 4 in place of 5 (the version byte only: version 5 adds no field)
	bool OldZone;

	SStreamVersions(bool oldMeshBase, bool oldWaterShape, bool oldZone)
	    : OldMeshBase(oldMeshBase)
	    , OldWaterShape(oldWaterShape)
	    , OldZone(oldZone)
	{
	}
};

/// The versions of the classes of the export plugin of 2004, which wrote the older reference export: every one older
inline SStreamVersions olderPluginStreamVersions()
{
	return SStreamVersions(true, true, true);
}

/// The versions the export tools write: those the export plugin built on the NeL of this tree writes, which the
/// reference export holds (made by that plugin on 2026-12-14): every vertex and index buffer of its 3601 shapes and 126
/// vegetables is of the current versions, the CMeshBase of its 3286 meshes of version 10, its 220 water shapes of
/// version 7 and its 1321 zones of version 5; each shape and vegetable read and written again gives its bytes back.
inline SStreamVersions exportStreamVersions()
{
	return SStreamVersions(false, false, false);
}

} /* namespace NLGLTF */

#endif /* NL_GLTF_EXPORT_STREAM_VERSIONS_H */

/* end of file */
