/**
 * \file shape_export_bytes.h
 * \brief The one .shape serializer of the export toolchain: an in-memory IShape to the exact
 * bytes the reference-era pipeline writes for it. Previously four copies of this logic lived in
 * the direct shape exporter, the glTF writer, the special-shape codec and the glTF reader —
 * byte-parity between the direct and glTF routes hangs on this transformation, so it is defined
 * exactly once.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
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

#ifndef NL_GLTF_SHAPE_EXPORT_BYTES_H
#define NL_GLTF_SHAPE_EXPORT_BYTES_H

#include <nel/misc/types_nl.h>

#include <string>
#include <vector>

#include "export_stream_versions.h"

namespace NL3D {
	class IShape;
}

namespace NLMISC {
class COFile;
}

namespace NLGLTF {

/** The files of the export tools are written through a temporary file beside them ('<path>.tmp<n>'),
 *	which takes the place of the file only when all of it is written: a failure leaves the file as it
 *	was and no temporary file behind.
 *
 *	openOutputFile opens path so; false with the reason (the path, the system's reason, the remedy)
 *	in err. Paths longer than the platform's classic limit (259 characters on Windows, the temporary
 *	file's included) are not supported, and the reason says so.
 */
bool openOutputFile(NLMISC::COFile &file, const std::string &path, std::string *err);

/// Closes a file openOutputFile opened, which then takes the place of path. False with the reason in
/// err when what was written does not reach the disk or cannot take the place of path (a file open in
/// another program): path is then as it was, and the temporary file is deleted.
bool closeOutputFile(NLMISC::COFile &file, const std::string &path, std::string *err);

/// The two around the bytes.
bool writeOutputFile(const std::string &path, const std::vector<uint8> &bytes, std::string *err);

/// Serialize a shape to the exact bytes the export pipeline writes for it, of the stream versions
/// exportStreamVersions() says (export_stream_versions.h): shapeToFileBytes with those. Returns false with *err set on
/// failure.
bool shapeToExportFileBytes(NL3D::IShape *shape, std::vector<uint8> &out, std::string *err);

/// Serialize a shape to the bytes of the stream versions given: the switches of the buffers set for the call (and put
/// back after), the temp-file COFile route (CMeshMRMGeom::save seeks back and forward to patch per-lod offsets —
/// CMemStream rejects the forward seek), then for an older version of a class its version byte (CMeshBase v10 -> v9
/// for the CMesh family and CMeshMultiLod; CWaterShape v7 -> v4 and its last 14 bytes cut) — see the implementation for
/// the full rationale on each. Returns false with *err set on failure.
bool shapeToFileBytes(NL3D::IShape *shape, const SStreamVersions &versions, std::vector<uint8> &out, std::string *err);

/// shapeToExportFileBytes + write the bytes to outPath (writeOutputFile).
bool writeShapeExportFile(NL3D::IShape *shape, const std::string &outPath, std::string *err);

} /* namespace NLGLTF */

#endif /* NL_GLTF_SHAPE_EXPORT_BYTES_H */

/* end of file */
