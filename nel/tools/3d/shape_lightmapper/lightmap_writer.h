/**
 * \file lightmap_writer.h
 * \brief The files of the standalone lightmapper: the lightmap textures and light list logs of a
 * receiver's result, its lightmapped shape. Shared by shape_lightmapper and the tests that
 * compare the in-memory results with the tool's files.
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

#ifndef NL_SHAPE_LIGHTMAPPER_LIGHTMAP_WRITER_H
#define NL_SHAPE_LIGHTMAPPER_LIGHTMAP_WRITER_H

#include <nel/misc/types_nl.h>
#include <nel/3d/lightmap_scene.h>
#include <nel/3d/mesh_lightmapper.h>

#include <string>

namespace NL3D {
class IShape;
}

namespace SLMWRITER {

/** Whether the files of a receiver can be named after its names: its shape (the node name), its lightmaps (the
 *	texture names of the result) and, with log, its light list log (<project>_<node>.txt; of a multi-LOD receiver
 *	one per lit level, named after the node of the level). False with the reason (the file and why) when one of
 *	them cannot name a file in its folder (NLMISC::CFile::isUsableFileName).
 */
bool usableReceiverNames(const NL3D::CLightmapReceiver &receiver, const NL3D::CMeshLightmapper::CReceiverResult &result,
    const std::string &projectName, bool log, std::string &error);

/** Writes the lightmap textures of a lit receiver into lightmapDir: every kept layer as a 32-bit TGA (of a
 *	multi-LOD receiver those of each lit level). With log, the light list log <project>_<node>.txt is written too
 *	(also when no layer is kept; per lit level, as the export plugin wrote one per lightmapped slot). False with the
 *	reason when a lightmap cannot be written (the receiver's shape must not be written then: it would name a
 *	lightmap that is not there).
 */
bool writeLightmapFiles(const NL3D::CMeshLightmapper::CReceiverResult &result, const std::string &lightmapDir,
    const std::string &projectName, bool log, std::string &error);

/** Removes the older lightmaps of a lit receiver whose files were written: the files <prefix>_<node>_0..255.tga
 *	in lightmapDir that this result did not write (an earlier run had more layers); of a multi-LOD receiver, those
 *	of each lit level, by the node of the level. Only the names of this receiver's lightmaps can match. A file that
 *	cannot be removed is reported (nlwarning) and kept.
 */
void removeOlderLightmaps(const NL3D::CMeshLightmapper::CReceiverResult &result, const std::string &lightmapDir);

/** The shape of a receiver: the result's mesh build with a copy of the receiver's base build set
 *	up by the result, built from the recipe of the receiver (CMesh or CMeshMRM, animated
 *	materials, automatic animation, dist max). A multi-LOD receiver gives a CMeshMultiLod, a slot per
 *	level, each built from its level's mesh build as the export builds the slot (CMeshGeom or CMeshMRMGeom
 *	for the materials of the base up to the end of its span; a coarse mesh slot in the coarse mesh vertex
 *	format, which has no lightmap UVs). Returns nullptr and the reason on failure.
 */
NL3D::IShape *buildReceiverShape(const NL3D::CLightmapReceiver &receiver,
    const NL3D::CMeshLightmapper::CReceiverResult &result, std::string &error);

/// The file of a receiver's shape in the shape or with-coarse-mesh directory
std::string receiverShapePath(const NL3D::CLightmapReceiver &receiver, const std::string &outDir,
    const std::string &outDirCoarse);

/** Writes a shape of the stream versions of the export tools (nel_gltf/export_stream_versions.h), through
 *	the temporary file tempPath (one shape at a time: the tool's is
 *	shape_lightmapper.<process id>.tmp in the temporary directory).
 */
bool writeShapeCompat(NL3D::IShape *shape, const std::string &outPath, const std::string &tempPath);

} // namespace SLMWRITER

#endif // NL_SHAPE_LIGHTMAPPER_LIGHTMAP_WRITER_H

/* end of file */
