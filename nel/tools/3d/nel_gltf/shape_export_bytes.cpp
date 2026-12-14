/**
 * \file shape_export_bytes.cpp
 * \brief See shape_export_bytes.h.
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

#include <nel/misc/types_nl.h>

// MSVC 9.0 (VS2008) has no C99 snprintf; _snprintf is equivalent for our fixed-size formatting.
#if defined(_MSC_VER) && _MSC_VER < 1900
#define snprintf _snprintf
#endif
#include "shape_export_bytes.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/3d/shape.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>

#ifdef NL_OS_WINDOWS
#include <process.h>
#define NLGLTF_SEB_GETPID _getpid
#else
#include <unistd.h>
#define NLGLTF_SEB_GETPID getpid
#endif

using namespace NLMISC;
using namespace NL3D;

namespace NLGLTF {

bool shapeToExportFileBytes(IShape *shape, std::vector<uint8> &out, std::string *err)
{
	// Write export-era stream versions: the reference plugin serialized against the 2004 NL3D
	// (vertex/index buffers in the "old preferred memory" form).
	bool oldVB = CVertexBuffer::SerialOldPreferredMemory;
	bool oldIB = CIndexBuffer::SerialOldPreferredMemory;
	CVertexBuffer::SerialOldPreferredMemory = true;
	CIndexBuffer::SerialOldPreferredMemory = true;
	std::string tmpPath = CPath::getTemporaryDirectory() + toString("nel_gltf_shape_bytes.%d.tmp", (int)NLGLTF_SEB_GETPID());
	bool ok = false;
	try
	{
		// COFile-not-CMemStream: CMeshMRMGeom::save uses a seek-back-then-forward pattern to
		// patch its per-lod offsets after writing each lod (mesh_mrm.cpp:1942-1972). CMemStream
		// rejects the forward seek because its `length()` (checked in `seek(begin)`) returns the
		// current write position, not the max ever written — so the writer silently overwrites
		// its own lod-offset placeholders and the resulting file cannot be loaded (see
		// pipeline_max_design.md §9 T2 note for the same limitation on the corpus tester). Route
		// the serialize through a real file to sidestep the CMemStream constraint.
		{
			COFile ofile;
			if (!ofile.open(tmpPath))
			{
				if (err) *err = "cannot open temp file";
				throw NLMISC::Exception("temp open");
			}
			CShapeStream shapeStream(shape);
			shapeStream.serial(ofile);
			ofile.close();
		}
		{
			CIFile ifile;
			if (!ifile.open(tmpPath))
			{
				if (err) *err = "cannot reopen temp file";
				throw NLMISC::Exception("temp reopen");
			}
			out.resize(ifile.getFileSize());
			if (!out.empty())
				ifile.serialBuffer(&out[0], (uint)out.size());
			ifile.close();
		}
		CFile::deleteFile(tmpPath);
		std::string className = shape->getClassName();
		uint32 len = (uint32)out.size();
		// CMeshBase version byte 10 -> 9: current NL3D writes CMeshBase version 10 ("Ryzom Core
		// release check", 2024) which adds no fields over the export-era version 9 — same
		// pure-version-byte class as the zone v4/v5 byte (see pipeline_max_design.md §10h).
		// Stream layout: "SHAP" + u64 0x1 + u32 nameLen + name + classVersion byte + meshBase
		// version byte — CMesh/CMeshMRM/CMeshMRMSkinned/CMeshMultiLod write their OWN version byte
		// first, THEN CMeshBase's, so the "+1" skips the outer class version to reach CMeshBase's.
		uint32 meshBaseVerOff = 4 + 8 + 4 + (uint32)className.size() + 1;
		if ((className == "CMesh" || className == "CMeshMRM" || className == "CMeshMRMSkinned" || className == "CMeshMultiLod")
			&& meshBaseVerOff < len && out[meshBaseVerOff] == 10)
			out[meshBaseVerOff] = 9;
		// CWaterShape: reference-era exports are stream version 4 (2004 plugin build). Our v7
		// adds RealtimeReflection (1 byte) + fresnel bias/scale/power (12 bytes) +
		// EnvMapCalcReflectivity (1 byte) at the END of the serial, in that order. To emit a v4
		// stream from a v7 in-memory shape: patch the version byte + truncate the trailing 14
		// bytes. Safe because those 4 fields sit right at the end and aren't referenced by any
		// later field. For a plain-IShape-derived shape there's no inner class version, so the
		// version byte sits right at the end of the class name (no +1 offset).
		uint32 waterVerOff = 4 + 8 + 4 + (uint32)className.size();
		if (className == "CWaterShape" && waterVerOff < len && out[waterVerOff] == 7 && len > 14)
		{
			out[waterVerOff] = 4;
			out.resize(len - 14);
		}
		ok = true;
	}
	catch (const NLMISC::Exception &e)
	{
		if (err && err->empty()) *err = e.what();
		// what was written is not kept (the files are closed: they were in the block that was left)
		if (CFile::fileExists(tmpPath))
			CFile::deleteFile(tmpPath);
	}
	CVertexBuffer::SerialOldPreferredMemory = oldVB;
	CIndexBuffer::SerialOldPreferredMemory = oldIB;
	return ok;
}

#ifdef NL_OS_WINDOWS
namespace {

// The characters of a UTF-8 path in UTF-16, as Windows counts them
size_t utf16Length(const std::string &path)
{
	size_t n = 0;
	for (size_t i = 0; i < path.size(); ++i)
	{
		const uint8 c = (uint8)path[i];
		if ((c & 0xC0) != 0x80)
			n += c >= 0xF0 ? 2 : 1;
	}
	return n;
}

} // namespace
#endif

bool openOutputFile(COFile &file, const std::string &path, std::string *err)
{
	if (file.open(path, false, false, true))
		return true;
	const int error = errno;
	if (err)
	{
		*err = toString("'%s' cannot be opened for writing (%s): check that its folder exists and can be written to, and that the file is not "
		                "read-only",
		    path.c_str(), error ? strerror(error) : "no reason given");
#ifdef NL_OS_WINDOWS
		// the temporary file beside it has ".tmp" and a number more
		if (utf16Length(path) + 5 > 259)
			*err += "; its path and that of the temporary file written beside it are longer than the 259 characters Windows takes, "
			        "which is not supported: write to a shorter path";
#endif
	}
	return false;
}

bool closeOutputFile(COFile &file, const std::string &path, std::string *err)
{
	try
	{
		file.close();
		return true;
	}
	catch (const ERenameError &e)
	{
		// what was written is not kept beside a file it could not replace: the export writes it again
		CFile::deleteFile(e.TempFilename);
		if (err)
			*err = toString("the written file cannot take the place of '%s' (is it open in another program?): it is as it was", path.c_str());
	}
	catch (const EDiskFullError &)
	{
		if (err)
			*err = toString("the disk is full: '%s' is as it was", path.c_str());
	}
	catch (const NLMISC::Exception &e)
	{
		if (err)
			*err = toString("%s: '%s' is as it was", e.what(), path.c_str());
	}
	return false;
}

bool writeOutputFile(const std::string &path, const std::vector<uint8> &bytes, std::string *err)
{
	COFile file;
	if (!openOutputFile(file, path, err))
		return false;
	try
	{
		if (!bytes.empty())
			file.serialBuffer(const_cast<uint8 *>(&bytes[0]), (uint)bytes.size());
	}
	catch (const NLMISC::Exception &e)
	{
		// the destructor gives the temporary file up
		if (err)
			*err = toString("%s: '%s' is as it was", e.what(), path.c_str());
		return false;
	}
	return closeOutputFile(file, path, err);
}

bool writeShapeExportFile(IShape *shape, const std::string &outPath, std::string *err)
{
	std::vector<uint8> bytes;
	if (!shapeToExportFileBytes(shape, bytes, err))
		return false;
	return writeOutputFile(outPath, bytes, err);
}

} /* namespace NLGLTF */

/* end of file */
