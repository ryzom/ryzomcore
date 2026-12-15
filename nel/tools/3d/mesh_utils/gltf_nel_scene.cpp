/**
 * \file gltf_nel_scene.cpp
 * \brief See gltf_nel_scene.h. The reconstruction inverts the encoding documented in
 * pipeline_max_export_gltf/gltf_build.cpp (and wiki drafts/nel_gltf_extras.md): original
 * vertex array from nel_vertices, faces scattered back into nel_faces order with corners
 * rebuilt from primitive attributes + nel_vertex_ids, materials from the nel_* extras codec.
 * The shape build then replays exactly what pipeline_max_export_shape's buildShapeForNode does
 * for the mesh path (CMesh / CMeshMRM(Skinned) via the same NL3D calls, optimizeMaterialUsage,
 * animated-material names, auto-anim, dist-max, the current stream versions of every class, as
 * shapeToExportFileBytes writes them) — identical inputs through identical code, so
 * the output .shape is byte-identical to the direct route's on the same host.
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
#include "gltf_nel_scene.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <set>
#include <string>
#include <typeinfo>
#include <vector>

#include <nel/misc/base64.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/i_xml.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/animated_material.h>
#include <nel/3d/animated_morph.h>
#include <nel/3d/animated_value.h>
#include <nel/3d/animation.h>
#include <nel/3d/lod_character_shape.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_mrm.h>
#include <nel/3d/mesh_mrm_skinned.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/mrm_parameters.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene_group.h>
#include <nel/3d/seg_remanence_shape.h>
#include <nel/3d/shape.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/skeleton_weight.h>
#include <nel/3d/track.h>
#include <nel/3d/transformable.h>
#include <nel/3d/vegetable_shape.h>
#include <nel/3d/vertex_buffer.h>
#include <nel/3d/index_buffer.h>
#include <nel/3d/zone.h>
#include <nel/ligo/zone_bank.h>
#include <nel/pacs/collision_mesh_build.h>
#include <nel/pacs/primitive_block.h>

#include "../nel_gltf/json_value.h"
#include "../nel_gltf/gltf_json_patch.h"
#include "../nel_gltf/gltf_material.h"
#include "../nel_gltf/gltf_special_shape.h"
#include "../nel_gltf/shape_export_bytes.h"
#include "../nel_gltf/mesh_shape_build.h"
#include "../nel_gltf/hex_blob.h"
#include "../nel_gltf/gltf_node_props.h"
#include "../nel_gltf/json_checks.h"

#include "mesh_utils.h"
#include "scene_context.h"

// (last: what a buffer of a glTF names is asked of the system, see pathKind)
#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

using namespace NLMISC;
using namespace NL3D;
using namespace NLGLTF;

namespace {

// What to do with a file that fails a check: the end of its refusal
const char *const s_RewriteRemedy = "write the file again with the converter";

// The refusal of a file: the problem, and that nothing of the file is written
std::string refusalOf(const std::string &problem)
{
	return problem + ". Nothing of the file is written: " + s_RewriteRemedy;
}

// ---------------------------------------------------------------------------------------------
// Document + accessor access (strict to what pipeline_max_export_gltf emits: one tightly-packed
// bufferView per accessor, no accessor byteOffset). The file is a .gltf, whose buffers are files
// beside it that its JSON names (the converter writes one) or base64 data URIs, or a .glb, whose
// first buffer may be its binary chunk (a .gltf of the converter and its .bin packed into one
// file). Which of the two is told by the bytes of the file (a .glb starts with its magic), as
// every reader of a glTF here does; the name only admits the file (checkNelGltfBytes).

// The bytes of a file, and their number in size; false when it cannot be opened (or is a folder, which some systems
// open). std::bad_alloc when they cannot be held in memory.
bool readFileBytes(const std::string &path, std::string &bytes, uint64 *size = NULL)
{
	bytes.clear();
	CIFile f;
	if (CFile::isDirectory(path) || !f.open(path))
		return false;
	if (size)
		*size = f.getFileSize();
	bytes.resize(f.getFileSize());
	if (!bytes.empty())
		f.serialBuffer((uint8 *)&bytes[0], (uint)bytes.size());
	return true;
}

// What to do with a .glb or a .gltf the export cannot read (the end of a reason)
const char *const s_GlbRemedy = "Make the .glb again from the .gltf and the .bin the converter wrote (the .bin as its binary chunk, the buffer without a "
                                "\"uri\"), or export those";
const char *const s_GltfRemedy = "Write the file again with the converter";

// The bytes of the base64 text of a data URI from begin on, their number in length; bytes NULL: the number alone. False
// for a character base64 does not use, a '=' that is not at the end, or a text that ends inside a byte.
bool decodeBase64(const std::string &text, size_t begin, std::string *bytes, uint64 &length)
{
	size_t end = text.size();
	for (uint pad = 0; pad < 2 && end > begin && text[end - 1] == '='; ++pad)
		--end;
	for (size_t i = begin; i < end; ++i)
	{
		const char c = text[i];
		if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/'))
			return false;
	}
	if ((end - begin) % 4 == 1)
		return false;
	// (each four characters are three bytes, two or three at the end are one or two)
	length = (uint64)(end - begin) * 3 / 4;
	if (bytes)
		*bytes = base64::decode(text.substr(begin, end - begin));
	return true;
}

// What a path names, asked without opening it to read: nothing, a file, a folder, or something else (a device, a
// pipe). For a file, identity is the same for every name of it (another spelling of the path, a link, a short name,
// another case of the letters where the system ignores it), empty when the system cannot be asked.
enum TPathKind
{
	PathMissing,
	PathFile,
	PathFolder,
	PathOther
};

TPathKind pathKind(const std::string &path, std::string &identity)
{
	identity.clear();
#ifdef NL_OS_WINDOWS
	const std::wstring wide = NLMISC::utf8ToWide(path);
	const DWORD attributes = GetFileAttributesW(wide.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return PathMissing;
	if (attributes & FILE_ATTRIBUTE_DIRECTORY)
		return PathFolder;
	// (no access asked: the handle only names what is there, and nothing is read from a device)
	const HANDLE handle
	    = CreateFileW(wide.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (handle == INVALID_HANDLE_VALUE)
		return PathFile;
	const DWORD type = GetFileType(handle);
	BY_HANDLE_FILE_INFORMATION info;
	const bool known = type == FILE_TYPE_DISK && GetFileInformationByHandle(handle, &info) != 0;
	CloseHandle(handle);
	if (type != FILE_TYPE_DISK)
		return PathOther;
	if (known)
		identity = toString("%08x:%08x%08x", (uint)info.dwVolumeSerialNumber, (uint)info.nFileIndexHigh, (uint)info.nFileIndexLow);
	return PathFile;
#else
	struct stat st;
	if (stat(path.c_str(), &st) != 0)
		return PathMissing;
	if (S_ISDIR(st.st_mode))
		return PathFolder;
	if (!S_ISREG(st.st_mode))
		return PathOther;
	identity = toString("%" NL_I64 "u:%" NL_I64 "u", (uint64)st.st_dev, (uint64)st.st_ino);
	return PathFile;
#endif
}

// A uri in a reason: a data URI is not written out
std::string uriInText(const std::string &uri)
{
	return uri.compare(0, 5, "data:") == 0 ? std::string("a data URI") : "'" + printableName(uri) + "'";
}

// What to do when the bytes of a file or a buffer cannot be held in memory (the end of a reason)
const char *const s_MemoryRemedy = "free memory (close other programs), then export again";

struct SGltfDoc
{
	/// A buffer of the file
	struct SBuffer
	{
		/// A bufferView names it: it is read (one no view names is not looked at: nothing reads it)
		bool Named;
		/// Its bytes and their number (Data NULL for an empty buffer, and in a check, which reads none). The buffers
		/// that name one file share its bytes.
		const uint8 *Data;
		uint64 Size;
		/// The bytes held at Data (of a file: as many as the buffer that takes the most of it)
		uint64 Held;

		SBuffer()
		    : Named(false)
		    , Data(NULL)
		    , Size(0)
		    , Held(0)
		{
		}
	};
	/// A file the buffers name: read once, however many of them name it and however they spell it
	struct SFile
	{
		std::string Path;
		/// The first buffer that names it (for the messages), its size, the most bytes a buffer takes of it, and the
		/// buffers that name it
		uint Buffer;
		uint64 Size;
		uint64 Length;
		std::vector<uint> Buffers;

		SFile()
		    : Buffer(0)
		    , Size(0)
		    , Length(0)
		{
		}
	};

	CJsonValue Json;
	/// The buffers, by their index in "buffers"
	std::vector<SBuffer> Buffers;
	std::string Path;
	/// What the export reads in a way the format does not quite give (a binary chunk no buffer is, a binary chunk or a
	/// buffer file longer than its buffer), each with the remedy
	std::vector<std::string> Warnings;
	/// For a check (read with withBuffers false): the rule for the files the buffers name. A file it refuses is not
	/// looked at. NULL: any file is.
	const IMeshUtilsFileAccess *Access;
	/// The bytes of the file (loaded: the binary chunk of a .glb is read from them), and the bytes the buffers hold of
	/// data URIs and of files (a file once)
	std::string Bytes;
	std::list<std::string> Held;
	/// Copies of the bytes held at the Data of buffers, from their byte 0 to 3 on, so that a view a float or a 32-bit
	/// integer is read from that does not start where one can be read starts where it can in a copy: made when a view
	/// needs one, at most four of the bytes of each file, data URI or binary chunk
	mutable std::map<std::pair<const uint8 *, uint>, std::vector<uint32> > Aligned;

	SGltfDoc()
	    : Access(NULL)
	{
	}

	// Reads the file and the buffers its views name. False with the reason and the remedy (the caller says the path).
	bool load(const std::string &path, std::string *err)
	{
		Path = path;
		uint64 size = 0;
		try
		{
			if (!readFileBytes(path, Bytes, &size))
			{
				if (err) *err = "the file cannot be opened for reading: check that it is there and not locked";
				return false;
			}
		}
		catch (const std::bad_alloc &)
		{
			Bytes.clear();
			if (err) *err = toString("its %" NL_I64 "u bytes cannot be held in memory: ", size) + s_MemoryRemedy;
			return false;
		}
		return read(Bytes, true, err);
	}

	// The same of the bytes of the file at Path (loaded: Bytes, which the buffers may point into). withBuffers false:
	// the files the buffers name are looked for and their sizes checked, not read (a check of the file).
	bool read(const std::string &bytes, bool withBuffers, std::string *err)
	{
		Json.clear();
		Buffers.clear();
		Held.clear();
		Aligned.clear();
		Warnings.clear();
		std::string why;
		const bool binary = NLGLTF::isGlbBytes(bytes);
		NLGLTF::SGlbChunks chunks;
		if (binary && !NLGLTF::readGlbChunks(bytes, chunks, why))
		{
			if (err) *err = "the .glb container cannot be read: " + why + ". " + s_GlbRemedy;
			return false;
		}
		if (!Json.parse(binary ? bytes.substr(chunks.JsonBegin, chunks.JsonEnd - chunks.JsonBegin) : bytes, &why) || !Json.isObject())
		{
			// (the reason may quote the text of the file: printable, on one line)
			if (err)
				*err = std::string(binary ? "the JSON chunk of the .glb" : "the JSON of the .gltf") + " cannot be read ("
				    + (why.empty() ? std::string("it is not an object") : printableName(why)) + "). " + (binary ? s_GlbRemedy : s_GltfRemedy);
			Json.clear();
			return false;
		}
		// The buffers: none (a file without meshes may have none), the one the converter writes, or more
		const CJsonValue *buffers = Json.get("buffers");
		if (!buffers)
			return true;
		if (!buffers->isArray())
		{
			if (err) *err = std::string("its \"buffers\" member is not an array. ") + (binary ? s_GlbRemedy : s_GltfRemedy);
			return false;
		}
		Buffers.resize(buffers->size());
		// (the format: the binary chunk is the first buffer when that has no "uri"; one that has one is what it names)
		const CJsonValue *first = buffers->at(0);
		const CJsonValue *firstUri = first && first->isObject() ? first->get("uri") : NULL;
		if (binary && chunks.HasBin && firstUri && firstUri->isString())
			Warnings.push_back("the first buffer of the .glb names " + uriInText(firstUri->asString())
			    + ", so its binary chunk is not read: the binary chunk is the first buffer when that has no \"uri\". " + s_GlbRemedy);
		// the buffers the views name (a buffer no view names is not read: nothing reads it)
		const CJsonValue *views = Json.get("bufferViews");
		for (size_t v = 0; views && views->isArray() && v < views->size(); ++v)
		{
			const CJsonValue *view = views->at(v);
			const sint64 b = view->isObject() ? view->getInt("buffer", 0) : -1;
			if (b >= 0 && (uint64)b < (uint64)Buffers.size())
				Buffers[(size_t)b].Named = true;
		}
		std::map<std::string, SFile> files;
		for (size_t b = 0; b < buffers->size(); ++b)
		{
			if (Buffers[b].Named && !readBuffer((uint)b, *buffers->at(b), binary, bytes, chunks, withBuffers, files, err))
			{
				Buffers.clear();
				Held.clear();
				return false;
			}
		}
		if (withBuffers && !readFiles(files, err))
		{
			Buffers.clear();
			Held.clear();
			return false;
		}
		return true;
	}

	// Buffer b, which a view names: an empty one, the binary chunk of a .glb (its first buffer when that has no "uri"),
	// the data of a base64 data URI, or a file named relative to the folder of the glTF (into files, which readFiles
	// reads). As the glTF readers take a buffer: byteLength bytes of the data, which is that long (a data URI) or longer
	// (a file, the binary chunk: by more than the three bytes that pad a chunk to four, a warning).
	bool readBuffer(uint b, const CJsonValue &buf, bool binary, const std::string &bytes, const NLGLTF::SGlbChunks &chunks, bool withBuffers,
	    std::map<std::string, SFile> &files, std::string *err)
	{
		const char *const remedy = binary ? s_GlbRemedy : s_GltfRemedy;
		if (!buf.isObject())
		{
			if (err) *err = toString("buffer %u is not an object. ", b) + remedy;
			return false;
		}
		const CJsonValue *uriValue = buf.get("uri");
		if (uriValue && !uriValue->isString())
		{
			if (err) *err = toString("the \"uri\" of buffer %u is not a text. ", b) + remedy;
			return false;
		}
		const std::string uri = uriValue ? uriValue->asString() : std::string();
		// (its length is there and a whole number the format allows; an empty buffer is read as one, wherever it is: the
		// converter gives a file without meshes such a buffer)
		CJsonChecks lengthChecks;
		sint64 byteLength = 0;
		if (!lengthChecks.integer(&buf, jsonPlace("buffers", (size_t)b), "byteLength", 0, 0xFFFFFFFF, byteLength, true))
		{
			if (err) *err = lengthChecks.problem() + ". " + remedy;
			return false;
		}
		if (byteLength == 0)
			return true;
		SBuffer &out = Buffers[b];
		out.Size = (uint64)byteLength;
		if (!uriValue)
		{
			if (!binary)
			{
				if (err)
					*err = toString("buffer %u has %" NL_I64 "u bytes and no \"uri\": a buffer of a .gltf is a file or a data URI (a buffer without one is the "
					                "binary chunk of a .glb). ",
					           b, (uint64)byteLength)
					    + s_GltfRemedy;
				return false;
			}
			if (b != 0)
			{
				if (err)
					*err = toString("buffer %u has %" NL_I64 "u bytes and no \"uri\": only the first buffer of a .glb is its binary chunk. ", b, (uint64)byteLength)
					    + s_GlbRemedy;
				return false;
			}
			if (!chunks.HasBin)
			{
				if (err)
					*err = toString("buffer 0 has %" NL_I64 "u bytes and no \"uri\", and the .glb has no binary chunk that holds it. ", (uint64)byteLength) + s_GlbRemedy;
				return false;
			}
			// the chunk is the buffer padded to four bytes; of a longer one the bytes of the buffer are read, as of a file
			const uint64 chunkLength = (uint64)(chunks.BinEnd - chunks.BinBegin);
			if ((uint64)byteLength > chunkLength)
			{
				if (err)
					*err = toString("the binary chunk of the .glb has %" NL_I64 "u bytes and buffer 0 %" NL_I64 "u: the chunk is the buffer, padded to four bytes. ",
					           chunkLength, (uint64)byteLength)
					    + s_GlbRemedy;
				return false;
			}
			if (chunkLength - (uint64)byteLength > 3)
				Warnings.push_back(toString("the binary chunk of the .glb has %" NL_I64 "u bytes and buffer 0 %" NL_I64 "u: the first %" NL_I64
				                            "u are read (the chunk is the buffer, padded to four bytes). ",
				                       chunkLength, (uint64)byteLength, (uint64)byteLength)
				    + s_GlbRemedy);
			if (withBuffers)
			{
				out.Data = (const uint8 *)bytes.data() + chunks.BinBegin;
				out.Held = out.Size;
			}
			return true;
		}
		if (uri.compare(0, 5, "data:") == 0)
		{
			// data:[<media type>][;base64],<data>
			const std::string::size_type comma = uri.find(',');
			const std::string head = comma == std::string::npos ? std::string() : NLMISC::toLowerAscii(uri.substr(5, comma - 5));
			if (head.size() < 7 || head.compare(head.size() - 7, 7, ";base64") != 0)
			{
				if (err)
					*err = toString("buffer %u is a data URI whose data is not in base64 (\"data:<type>;base64,<data>\"): the export reads the data of a data URI "
					                "in base64. ",
					           b)
					    + remedy;
				return false;
			}
			// (a check counts the bytes of the data without decoding them)
			std::string data;
			uint64 length = 0;
			try
			{
				if (!decodeBase64(uri, comma + 1, withBuffers ? &data : NULL, length))
				{
					if (err) *err = toString("the base64 data of buffer %u has a character base64 does not use, or ends inside a byte. ", b) + remedy;
					return false;
				}
				if (length != (uint64)byteLength)
				{
					if (err)
						*err = toString("the data URI of buffer %u holds %" NL_I64 "u bytes, and its \"byteLength\" says %" NL_I64 "u: the two are the same in a glTF. ",
						           b, length, (uint64)byteLength)
						    + remedy;
					return false;
				}
				if (withBuffers)
				{
					Held.push_back(std::string());
					Held.back().swap(data);
					out.Data = (const uint8 *)Held.back().data();
					out.Held = out.Size;
				}
			}
			catch (const std::bad_alloc &)
			{
				if (err) *err = toString("the %" NL_I64 "u bytes of the data URI of buffer %u cannot be held in memory: ", (uint64)byteLength, b) + s_MemoryRemedy;
				return false;
			}
			return true;
		}
		// a file, named relative to the folder of the glTF (a check through a rule looks at none it refuses: the import
		// that reads the model through the same rule says why)
		const std::string file = CFile::getPath(Path) + uri;
		std::string refused;
		if (!withBuffers && Access && !Access->allowFile(file, refused))
			return true;
		// (only a file is read: a folder or a device it names is said as one, and not opened)
		std::string identity;
		const TPathKind kind = pathKind(file, identity);
		if (kind != PathFile)
		{
			if (err && kind == PathMissing)
				*err = toString("buffer %u is the file '%s', which is not there: put the .bin the converter wrote beside the file", b, printableName(file).c_str());
			else if (err)
				*err = toString("buffer %u names '%s', which is %s, not a file. ", b, printableName(file).c_str(), kind == PathFolder ? "a folder" : "a device or a pipe")
				    + remedy;
			return false;
		}
		// one file under every name of it, opened here once for its size and read once by readFiles
		const std::string key = identity.empty() ? "path:" + file : identity;
		std::map<std::string, SFile>::iterator named = files.find(key);
		if (named == files.end())
		{
			// (its size as the open file has it: CFile::getFileSize takes a name with '@' for a file in a package)
			CIFile f;
			if (!f.open(file))
			{
				if (err)
					*err = toString("buffer %u is the file '%s', which cannot be opened for reading: check that it is not locked and not empty", b,
					    printableName(file).c_str());
				return false;
			}
			named = files.insert(std::make_pair(key, SFile())).first;
			named->second.Path = file;
			named->second.Buffer = b;
			named->second.Size = (uint64)f.getFileSize();
		}
		SFile &entry = named->second;
		if (entry.Size < (uint64)byteLength)
		{
			if (err)
				*err = toString("buffer %u is the file '%s', which has %" NL_I64 "u bytes, and the buffer %" NL_I64
				                "u: put the .bin the converter wrote with the file beside it",
				    b, printableName(file).c_str(), entry.Size, (uint64)byteLength);
			return false;
		}
		if (entry.Size - (uint64)byteLength > 3)
			Warnings.push_back(toString("buffer %u is the file '%s', which has %" NL_I64 "u bytes, and the buffer %" NL_I64 "u: the first %" NL_I64
			                            "u are read. Put the .bin the converter wrote with the file beside it",
			    b, printableName(file).c_str(), entry.Size, (uint64)byteLength, (uint64)byteLength));
		entry.Length = std::max(entry.Length, (uint64)byteLength);
		entry.Buffers.push_back(b);
		return true;
	}

	// Each file the buffers name, once, as many bytes of it as the buffer that takes the most: the buffers that name it
	// share them
	bool readFiles(const std::map<std::string, SFile> &files, std::string *err)
	{
		for (std::map<std::string, SFile>::const_iterator it = files.begin(); it != files.end(); ++it)
		{
			const SFile &file = it->second;
			CIFile f;
			if (!f.open(file.Path) || (uint64)f.getFileSize() < file.Length)
			{
				if (err)
					*err = toString("buffer %u is the file '%s', which changed while it was read: export again", file.Buffer, printableName(file.Path).c_str());
				return false;
			}
			try
			{
				Held.push_back(std::string());
				Held.back().resize((size_t)file.Length);
			}
			catch (const std::bad_alloc &)
			{
				if (err)
					*err = toString("buffer %u is the file '%s', whose %" NL_I64 "u bytes cannot be held in memory: ", file.Buffer, printableName(file.Path).c_str(),
					           file.Length)
					    + s_MemoryRemedy;
				return false;
			}
			std::string &data = Held.back();
			try
			{
				if (!data.empty())
					f.serialBuffer((uint8 *)&data[0], (uint)data.size());
			}
			catch (const NLMISC::Exception &e)
			{
				if (err)
					*err = toString("buffer %u is the file '%s', which cannot be read (%s): check that it is not locked, then export again", file.Buffer,
					    printableName(file.Path).c_str(), printableName(e.what()).c_str());
				return false;
			}
			for (size_t i = 0; i < file.Buffers.size(); ++i)
			{
				Buffers[file.Buffers[i]].Data = (const uint8 *)data.data();
				Buffers[file.Buffers[i]].Held = file.Length;
			}
		}
		return true;
	}

	// The bytes at byte offset of a buffer where a 32-bit value can be read from them: in a copy of the bytes held at its
	// Data from the byte they are off on (made once per Data and that byte), as they are not where one can be read
	const uint8 *alignedCopy(const SBuffer &bin, size_t offset, std::string *err) const
	{
		const uint shift = (uint)(offset & 3);
		const std::pair<const uint8 *, uint> key(bin.Data, shift);
		std::map<std::pair<const uint8 *, uint>, std::vector<uint32> >::iterator it = Aligned.find(key);
		if (it == Aligned.end())
		{
			try
			{
				std::vector<uint32> copy((size_t)((bin.Held - shift + 3) / 4));
				memcpy(&copy[0], bin.Data + shift, (size_t)(bin.Held - shift));
				it = Aligned.insert(std::make_pair(key, std::vector<uint32>())).first;
				it->second.swap(copy);
			}
			catch (const std::bad_alloc &)
			{
				if (err) *err = toString("the %" NL_I64 "u bytes of a buffer cannot be held in memory a second time, for a view that does not start at a multiple of four bytes", bin.Held);
				return NULL;
			}
		}
		return (const uint8 *)&it->second[0] + (offset - shift);
	}

	// The bytes of an accessor, read as the component type and the type asked (elemBytes each), and their number in
	// count. The members of the accessor and of its view that are taken are checked here, each by itself (its type,
	// its range, the view inside its buffer, a count the view holds). NULL with the first problem in err, in the
	// words "<place> is <value>, and <limit>". alignment: 4 for 32-bit values, which are then read where they can be (a
	// view that does not start at a multiple of four bytes: from a copy), 1 for bytes.
	const uint8 *accessor(sint idx, int componentType, const char *type, size_t elemBytes, size_t alignment, size_t &count, std::string *err) const
	{
		count = 0;
		CJsonChecks checks;
		const uint8 *data = checkedAccessor(checks, idx, componentType, type, elemBytes, alignment, count);
		if (!data)
		{
			count = 0;
			if (err) *err = checks.problem();
		}
		return data;
	}

	const uint8 *checkedAccessor(CJsonChecks &checks, sint idx, int componentType, const char *type, size_t elemBytes, size_t alignment, size_t &count) const
	{
		const CJsonValue *accessors = Json.get("accessors");
		const CJsonValue *views = Json.get("bufferViews");
		const std::string acPlace = jsonPlace("accessors", idx < 0 ? (size_t)0 : (size_t)idx);
		const CJsonValue *ac = idx >= 0 && accessors && accessors->isArray() ? accessors->at((size_t)idx) : NULL;
		if (!ac || !ac->isObject())
		{
			checks.failAbsent(acPlace, "an accessor of the file is an object");
			return NULL;
		}
		// the format: the accessor is read as the component type and the type of the member that names it
		sint64 value = 0;
		std::string text;
		if (!checks.integer(ac, acPlace, "componentType", 0, 0x7FFFFFFF, value, true))
			return NULL;
		if (value != componentType)
		{
			checks.fail(jsonPlace(acPlace, "componentType"), *ac->get("componentType"), NLMISC::toString("it is read as the component type %d here", componentType));
			return NULL;
		}
		if (!checks.text(ac, acPlace, "type", text, true))
			return NULL;
		if (text != type)
		{
			checks.fail(jsonPlace(acPlace, "type"), *ac->get("type"), NLMISC::toString("it is read as %s here", type));
			return NULL;
		}
		if (!checks.integer(ac, acPlace, "byteOffset", 0, 0, value, false, "a glTF of the converter has accessors that start at the first byte of their view"))
			return NULL;
		sint64 elements = 0;
		if (!checks.integer(ac, acPlace, "count", 0, 0xFFFFFFFF, elements, true))
			return NULL;
		size_t v = 0;
		if (!checks.index(ac, acPlace, "bufferView", views && views->isArray() ? views->size() : 0, "the bufferViews of the file", v, true))
			return NULL;
		// the view: of the buffer it names (any buffer of the file: the binary chunk of a .glb, a file or a data URI), tightly
		// packed, inside the bytes of that buffer (the offset against the bytes there are, the length against those after the
		// offset)
		const CJsonValue *bv = views->at(v);
		const std::string vPlace = jsonPlace("bufferViews", v);
		if (!bv->isObject())
		{
			checks.fail(vPlace, *bv, "each element is an object in a glTF of the converter");
			return NULL;
		}
		if (bv->get("byteStride"))
		{
			checks.fail(jsonPlace(vPlace, "byteStride"), *bv->get("byteStride"), "a glTF of the converter has views of tightly packed elements");
			return NULL;
		}
		size_t bufferIndex = 0;
		if (!checks.index(bv, vPlace, "buffer", Buffers.size(), "the buffers of the file", bufferIndex, true))
			return NULL;
		const SBuffer &bin = Buffers[bufferIndex];
		const sint64 size = (sint64)bin.Size;
		sint64 off = 0, len = 0;
		if (!checks.integer(bv, vPlace, "byteOffset", 0, size, off, true,
		        NLMISC::toString("a view lies inside its buffer, which has %u bytes: it is a whole number from 0 to %u", (uint)size, (uint)size)))
			return NULL;
		if (!checks.integer(bv, vPlace, "byteLength", 0, size - off, len, true,
		        NLMISC::toString("a view lies inside its buffer, which has %u bytes, and this one starts at %u: it is a whole number from 0 to %u", (uint)size,
		            (uint)off, (uint)(size - off))))
			return NULL;
		if (!elemBytes || (uint64)elements > (uint64)len / elemBytes)
		{
			checks.fail(jsonPlace(acPlace, "count"), *ac->get("count"),
			    NLMISC::toString("the %u bytes of %s hold %u elements of %u bytes at most (%s)", (uint)len, vPlace.c_str(), (uint)(elemBytes ? (uint64)len / elemBytes : 0),
			        (uint)elemBytes, type));
			return NULL;
		}
		count = (size_t)elements;
		// (an accessor of no element in an empty buffer reads nothing)
		static const uint8 s_NoBytes = 0;
		if (!bin.Data)
			return &s_NoBytes;
		const uint8 *at = bin.Data + (size_t)off;
		if (count && ((size_t)at % alignment) != 0)
		{
			std::string why;
			const uint8 *copy = alignedCopy(bin, (size_t)off, &why);
			if (!copy)
			{
				const CJsonValue *offset = bv->get("byteOffset");
				if (offset)
					checks.fail(jsonPlace(vPlace, "byteOffset"), *offset, why);
				else
					checks.failAbsent(jsonPlace(vPlace, "byteOffset"), why);
			}
			return copy;
		}
		return at;
	}

	const float *floats(sint idx, const char *type, int nComp, size_t &count, std::string *err) const
	{
		return (const float *)accessor(idx, 5126, type, (size_t)nComp * 4, 4, count, err);
	}
	const uint32 *u32s(sint idx, size_t &count, std::string *err) const
	{
		return (const uint32 *)accessor(idx, 5125, "SCALAR", 4, 4, count, err);
	}
	const uint8 *u8vec4(sint idx, size_t &count, std::string *err) const
	{
		return accessor(idx, 5121, "VEC4", 4, 1, count, err);
	}

	/// The bytes the buffers of the file hold: what a count of the file is held to where each element takes bytes there
	uint64 bufferBytes() const
	{
		// (the bytes held in memory, each once: the binary chunk, each data URI and each file once, not a sum over the
		// buffers that name them nor over their declared lengths, so that a count stays bound by what the file holds; the
		// buffers that name one file share its bytes, and count once, as the most of them a buffer takes)
		std::map<const uint8 *, uint64> held;
		for (size_t b = 0; b < Buffers.size(); ++b)
		{
			const SBuffer &buf = Buffers[b];
			if (!buf.Data)
				continue;
			uint64 &size = held[buf.Data];
			if (buf.Size > size)
				size = buf.Size;
		}
		uint64 total = 0;
		for (std::map<const uint8 *, uint64>::const_iterator it = held.begin(); it != held.end(); ++it)
			total += it->second;
		return total;
	}
};

// ---------------------------------------------------------------------------------------------
// The values of the file as the route takes them: each member and each number is checked where it is read
// (NLGLTF::CJsonChecks), and the first that fails refuses the file with its place, its value and its limit. The places
// are those of the JSON ("meshes[2].primitives[0].extras.nel_material_id").

// The accessor a member names (an index of the accessors of the file), read as the type asked; NULL with the problem
// otherwise. named: the member and the accessor, for the problems that follow ("<place>.NORMAL (accessors[8])").
const uint8 *namedAccessor(const SGltfDoc &doc, CJsonChecks &checks, const CJsonValue &object, const std::string &place, const char *key,
    int componentType, const char *type, size_t elemBytes, size_t &count, std::string &named)
{
	count = 0;
	const CJsonValue *accessors = doc.Json.get("accessors");
	size_t index = 0;
	if (!checks.index(&object, place, key, accessors && accessors->isArray() ? accessors->size() : 0, "the accessors of the file", index, true))
		return NULL;
	named = jsonPlace(place, key) + NLMISC::toString(" (accessors[%u])", (uint)index);
	std::string err;
	// (the values are read where they can be: bytes anywhere, 16-bit values at two bytes, 32-bit values at four)
	const size_t alignment = componentType == 5120 || componentType == 5121 ? 1 : componentType == 5122 || componentType == 5123 ? 2 : 4;
	const uint8 *data = doc.accessor((sint)index, componentType, type, elemBytes, alignment, count, &err);
	if (!data)
	{
		count = 0;
		checks.fail(named + ": " + err);
		return NULL;
	}
	return data;
}

const float *floatsOf(const SGltfDoc &doc, CJsonChecks &checks, const CJsonValue &object, const std::string &place, const char *key, const char *type,
    int nComp, size_t &count, std::string &named)
{
	return (const float *)namedAccessor(doc, checks, object, place, key, 5126, type, (size_t)nComp * 4, count, named);
}

const uint32 *u32sOf(const SGltfDoc &doc, CJsonChecks &checks, const CJsonValue &object, const std::string &place, const char *key, size_t &count,
    std::string &named)
{
	return (const uint32 *)namedAccessor(doc, checks, object, place, key, 5125, "SCALAR", 4, count, named);
}

const uint8 *u8vec4Of(const SGltfDoc &doc, CJsonChecks &checks, const CJsonValue &object, const std::string &place, const char *key, size_t &count,
    std::string &named)
{
	return namedAccessor(doc, checks, object, place, key, 5121, "VEC4", 4, count, named);
}

// The count of an accessor where it must be the count of another ("<named> has 200 elements, and <other> 206: <why>")
bool sameCount(CJsonChecks &checks, const std::string &named, size_t count, const std::string &other, size_t expected, const char *why)
{
	if (count == expected)
		return true;
	return checks.fail(NLMISC::toString("%s has %u elements, and %s %u: %s", named.c_str(), (uint)count, other.c_str(), (uint)expected, why));
}

// An element of an accessor that is outside its limit ("<named> element 5 is 300, and <limit>")
bool badElement(CJsonChecks &checks, const std::string &named, size_t element, uint64 value, const std::string &limit)
{
	return checks.fail(NLMISC::toString("%s element %u is %" NL_I64 "u, and ", named.c_str(), (uint)element, value) + limit);
}

// nel_uv_stages of a mesh (ex: the place of its extras): the stage of the vertex buffer each TEXCOORD_<n> of its
// primitives goes to, one of the CVertexBuffer::MaxStage stages
bool readUvStages(const CJsonValue &mex, const std::string &ex, CJsonChecks &checks, std::vector<uint> &stages)
{
	stages.clear();
	const CJsonValue *st = checks.array(&mex, ex, "nel_uv_stages", false);
	if (!checks.ok())
		return false;
	const std::string place = jsonPlace(ex, "nel_uv_stages");
	if (st && st->size() > CVertexBuffer::MaxStage)
		return checks.fail(place, *st, "a vertex buffer has 8 stages");
	for (size_t s = 0; st && s < st->size(); ++s)
	{
		sint64 stage = 0;
		if (!checks.integerAt(*st, place, s, 0, CVertexBuffer::MaxStage - 1, stage, "a vertex buffer has 8 stages, from 0 to 7"))
			return false;
		stages.push_back((uint)stage);
	}
	return true;
}

// ---------------------------------------------------------------------------------------------

struct SStats
{
	uint Exported;
	uint Igs;
	uint Anims;
	uint Zones;
	uint Others; // single-output process blobs (swt, pacs_prim, ...)
	uint Skipped;
	std::map<std::string, uint> SkipReasons;
	SStats() : Exported(0), Igs(0), Anims(0), Zones(0), Others(0), Skipped(0) { }
	void skip(const std::string &r)
	{
		++Skipped;
		++SkipReasons[r];
	}
};

// The mesh build of a mesh of the file, from its nel_* data (meshPlace: its place in the file, "meshes[3]"). Every value
// is checked where it is read: false with the problem in checks, and nothing of the mesh is used then.
bool reconstructMeshBuild(const SGltfDoc &doc, const CJsonValue &mesh, const std::string &meshPlace, CMesh::CMeshBuild &mb, CJsonChecks &checks)
{
	const CJsonValue *mex = checks.object(&mesh, meshPlace, "extras", true);
	if (!mex)
		return false;
	const std::string ex = jsonPlace(meshPlace, "extras");

	// (a mask of the flags of a vertex buffer: CVertexBuffer, bits 0 to 15)
	sint64 vertexFlags = 0;
	if (!checks.integer(mex, ex, "nel_vertex_flags", 0, 0xFFFF, vertexFlags, false, "it is a mask of the flags of a vertex buffer, from 0 to 65535"))
		return false;
	mb.VertexFlags = (sint32)vertexFlags;
	{
		const CJsonValue *routing = checks.array(mex, ex, "nel_uv_routing", false);
		if (!checks.ok())
			return false;
		const std::string place = jsonPlace(ex, "nel_uv_routing");
		if (routing && routing->size() > CVertexBuffer::MaxStage)
			return checks.fail(place, *routing, "a vertex buffer has 8 stages");
		for (uint i = 0; i < CVertexBuffer::MaxStage; ++i)
		{
			sint64 stage = i;
			if (routing && i < routing->size()
			    && !checks.integerAt(*routing, place, i, 0, CVertexBuffer::MaxStage - 1, stage, "a vertex buffer has 8 stages, from 0 to 7"))
				return false;
			mb.UVRouting[i] = (uint8)stage;
		}
	}
	std::vector<uint> uvStages;
	if (!readUvStages(*mex, ex, checks, uvStages))
		return false;

	// Original vertex array (the converter writes -1 for a mesh without vertices)
	const CJsonValue *vertices = mex->get("nel_vertices");
	if (vertices && !(vertices->isInt() && vertices->asInt() == -1))
	{
		size_t count = 0;
		std::string named;
		const float *v = floatsOf(doc, checks, *mex, ex, "nel_vertices", "VEC3", 3, count, named);
		if (!v)
			return false;
		mb.Vertices.resize(count);
		for (size_t i = 0; i < count; ++i)
			mb.Vertices[i].set(v[i * 3], v[i * 3 + 1], v[i * 3 + 2]);
	}

	// The materials of the mesh, which its faces name by their number (nel_material_id)
	const CJsonValue *materials = checks.array(mex, ex, "nel_materials", false);
	if (!checks.ok())
		return false;
	const size_t numMaterials = materials ? materials->size() : 0;
	const std::string materialsWhat = "the materials of the mesh (" + jsonPlace(ex, "nel_materials") + ")";

	// Faces from the primitives, scattered into original global order. Each face has its number in the nel_faces of its
	// primitive, four bytes of the buffers: the faces of the mesh are held to what the buffers can hold before any is made.
	const CJsonValue *prims = checks.arrayOfObjects(&mesh, meshPlace, "primitives", false);
	if (!checks.ok())
		return false;
	const std::string primsPlace = jsonPlace(meshPlace, "primitives");
	uint64 totalFaces = 0;
	for (size_t p = 0; prims && p < prims->size(); ++p)
	{
		const std::string pp = jsonPlace(primsPlace, p);
		const CJsonValue *pex = checks.object(prims->at(p), pp, "extras", true);
		if (!pex)
			return false;
		size_t nf = 0;
		std::string named;
		if (!u32sOf(doc, checks, *pex, jsonPlace(pp, "extras"), "nel_faces", nf, named))
			return false;
		totalFaces += nf;
	}
	if (totalFaces > doc.bufferBytes() / 4)
		return checks.fail(NLMISC::toString("the nel_faces of %s name %" NL_I64 "u faces, and the buffers of the file hold %" NL_I64
		                                    "u bytes: room for the numbers of %" NL_I64 "u faces",
		    primsPlace.c_str(), totalFaces, doc.bufferBytes(), doc.bufferBytes() / 4));
	mb.Faces.resize((size_t)totalFaces);
	std::vector<bool> faceSeen((size_t)totalFaces, false);

	for (size_t p = 0; prims && p < prims->size(); ++p)
	{
		const CJsonValue *prim = prims->at(p);
		const std::string pp = jsonPlace(primsPlace, p);
		const CJsonValue *pex = prim->get("extras");
		const std::string pe = jsonPlace(pp, "extras");
		const CJsonValue *attrs = checks.object(prim, pp, "attributes", true);
		if (!attrs)
			return false;
		const std::string pa = jsonPlace(pp, "attributes");
		size_t matId = 0;
		if (!checks.index(pex, pe, "nel_material_id", numMaterials, materialsWhat.c_str(), matId, true))
			return false;

		// Of the attributes of a primitive, the viewing tier a glTF viewer draws, the exact build takes:
		//  - POSITION for its count alone (the positions are nel_vertices);
		//  - NORMAL as the exact corner normals, unless the primitive has nel_normals: a mesh in another space than
		//    its node's (the mesh of a LOD node is in the space of the node with the LOD list, layout 5) has its
		//    viewing tier in its node's space, and its exact normals there;
		//  - TEXCOORD_n and COLOR_0 as they are (no space changes them);
		//  - no TANGENT (the converter writes none); the skin from nel_skin_*, the weld from nel_iface_* and the
		//    morph targets from nel_bs_*, the exact data of their own.
		// An attribute added to the exact build is asked the same: does the space of a mesh change it?
		// The attributes of the primitive have one count.
		size_t nVerts = 0, n = 0;
		std::string posNamed, named;
		if (!floatsOf(doc, checks, *attrs, pa, "POSITION", "VEC3", 3, nVerts, posNamed))
			return false;
		const float *norm = floatsOf(doc, checks, *attrs, pa, "NORMAL", "VEC3", 3, n, named);
		if (!norm || !sameCount(checks, named, n, posNamed, nVerts, "the attributes of a primitive have one count"))
			return false;
		if (pex && pex->get("nel_normals"))
		{
			norm = floatsOf(doc, checks, *pex, pe, "nel_normals", "VEC3", 3, n, named);
			if (!norm || !sameCount(checks, named, n, posNamed, nVerts, "the attributes of a primitive have one count"))
				return false;
		}
		std::vector<const float *> uvs(uvStages.size(), (const float *)NULL);
		for (size_t s = 0; s < uvStages.size(); ++s)
		{
			char an[24];
			snprintf(an, sizeof(an), "TEXCOORD_%u", (uint)s);
			uvs[s] = floatsOf(doc, checks, *attrs, pa, an, "VEC2", 2, n, named);
			if (!uvs[s] || !sameCount(checks, named, n, posNamed, nVerts, "the attributes of a primitive have one count"))
				return false;
		}
		const uint8 *colors = NULL;
		if ((uint32)mb.VertexFlags & CVertexBuffer::PrimaryColorFlag)
		{
			colors = u8vec4Of(doc, checks, *attrs, pa, "COLOR_0", n, named);
			if (!colors || !sameCount(checks, named, n, posNamed, nVerts, "the attributes of a primitive have one count"))
				return false;
		}
		size_t nIdx = 0, nFaces = 0, nSm = 0, nVid = 0;
		std::string indicesNamed, facesNamed, smNamed, vidNamed;
		const uint32 *indices = u32sOf(doc, checks, *prim, pp, "indices", nIdx, indicesNamed);
		if (!indices)
			return false;
		const uint32 *faces = u32sOf(doc, checks, *pex, pe, "nel_faces", nFaces, facesNamed);
		if (!faces)
			return false;
		const uint32 *smGroups = u32sOf(doc, checks, *pex, pe, "nel_smgroups", nSm, smNamed);
		if (!smGroups)
			return false;
		const uint32 *vertexIds = u32sOf(doc, checks, *pex, pe, "nel_vertex_ids", nVid, vidNamed);
		if (!vertexIds)
			return false;
		if (nIdx != nFaces * 3)
			return checks.fail(NLMISC::toString("%s has %u elements, and %s %u faces: three indices per face", indicesNamed.c_str(), (uint)nIdx,
			    facesNamed.c_str(), (uint)nFaces));
		if (!sameCount(checks, smNamed, nSm, facesNamed, nFaces, "a smoothing group per face")
		    || !sameCount(checks, vidNamed, nVid, posNamed, nVerts, "a vertex of the mesh per vertex of the primitive"))
			return false;

		for (size_t k = 0; k < nFaces; ++k)
		{
			const uint32 gf = faces[k];
			if (gf >= totalFaces)
				return badElement(checks, facesNamed, k, gf,
				    NLMISC::toString("the primitives of the mesh have %" NL_I64 "u faces: it is from 0 to %" NL_I64 "d", totalFaces, (sint64)totalFaces - 1));
			if (faceSeen[gf])
				return badElement(checks, facesNamed, k, gf, "a nel_faces of the mesh names that face before it: each face is named once");
			faceSeen[gf] = true;
			CMesh::CFace &face = mb.Faces[gf];
			face.MaterialId = (sint32)matId;
			face.SmoothGroup = (sint32)smGroups[k];
			for (uint c = 0; c < 3; ++c)
			{
				const uint32 gv = indices[k * 3 + c];
				if (gv >= nVerts)
					return badElement(checks, indicesNamed, k * 3 + c, gv, NLMISC::toString("the primitive has %u vertices", (uint)nVerts));
				CMesh::CCorner &corner = face.Corner[c];
				if (vertexIds[gv] >= mb.Vertices.size())
					return badElement(checks, vidNamed, gv, vertexIds[gv],
					    NLMISC::toString("the mesh has %u vertices (%s)", (uint)mb.Vertices.size(), jsonPlace(ex, "nel_vertices").c_str()));
				corner.Vertex = (sint32)vertexIds[gv];
				corner.Normal.set(norm[gv * 3], norm[gv * 3 + 1], norm[gv * 3 + 2]);
				for (size_t s = 0; s < uvStages.size(); ++s)
				{
					corner.Uvws[uvStages[s]].U = uvs[s][gv * 2];
					corner.Uvws[uvStages[s]].V = uvs[s][gv * 2 + 1];
					corner.Uvws[uvStages[s]].W = 0.0f;
				}
				if (colors)
				{
					corner.Color.R = colors[gv * 4];
					corner.Color.G = colors[gv * 4 + 1];
					corner.Color.B = colors[gv * 4 + 2];
					corner.Color.A = colors[gv * 4 + 3];
				}
			}
		}
	}
	for (size_t f = 0; f < faceSeen.size(); ++f)
		if (!faceSeen[f])
			return checks.fail(NLMISC::toString("no nel_faces of %s names the face %u of the %" NL_I64 "u faces of the mesh: each face is named once",
			    primsPlace.c_str(), (uint)f, totalFaces));

	// Interface weld state
	{
		const CJsonValue *counts = checks.array(mex, ex, "nel_iface_counts", false);
		if (!checks.ok())
			return false;
		if (counts && counts->size())
		{
			size_t nPos = 0, nNorm = 0;
			std::string posNamed, normNamed;
			const float *ipos = floatsOf(doc, checks, *mex, ex, "nel_iface_pos", "VEC3", 3, nPos, posNamed);
			if (!ipos)
				return false;
			const float *inorm = floatsOf(doc, checks, *mex, ex, "nel_iface_norm", "VEC3", 3, nNorm, normNamed);
			if (!inorm || !sameCount(checks, normNamed, nNorm, posNamed, nPos, "a normal per position"))
				return false;
			const std::string place = jsonPlace(ex, "nel_iface_counts");
			size_t at = 0;
			mb.Interfaces.resize(counts->size());
			for (size_t m = 0; m < counts->size(); ++m)
			{
				// (the positions of each interface follow those of the one before it)
				sint64 n = 0;
				if (!checks.integerAt(*counts, place, m, 0, (sint64)(nPos - at), n,
				        NLMISC::toString("%s holds %u positions, %u of them after the interfaces before it", posNamed.c_str(), (uint)nPos, (uint)(nPos - at))))
					return false;
				mb.Interfaces[m].Vertices.resize((size_t)n);
				for (size_t k = 0; k < (size_t)n; ++k)
				{
					mb.Interfaces[m].Vertices[k].Pos.set(ipos[(at + k) * 3], ipos[(at + k) * 3 + 1], ipos[(at + k) * 3 + 2]);
					mb.Interfaces[m].Vertices[k].Normal.set(inorm[(at + k) * 3], inorm[(at + k) * 3 + 1], inorm[(at + k) * 3 + 2]);
				}
				at += (size_t)n;
			}
		}
		const CJsonValue *links = checks.array(mex, ex, "nel_iface_links", false);
		if (!checks.ok())
			return false;
		if (links && links->size())
		{
			const std::string place = jsonPlace(ex, "nel_iface_links");
			if (links->size() != mb.Vertices.size() * 2)
				return checks.fail(place, *links,
				    NLMISC::toString("it holds a pair (interface, vertex of the interface) per vertex of the mesh, which has %u", (uint)mb.Vertices.size()));
			mb.InterfaceLinks.resize(mb.Vertices.size());
			mb.InterfaceVertexFlag.resize((uint)mb.Vertices.size());
			const std::string interfaces = NLMISC::toString("it is -1 (no interface) or one of the %u interfaces of %s, from 0", (uint)mb.Interfaces.size(),
			    jsonPlace(ex, "nel_iface_counts").c_str());
			for (size_t k = 0; k < mb.InterfaceLinks.size(); ++k)
			{
				sint64 id = -1, vertex = 0;
				if (!checks.integerAt(*links, place, k * 2, -1, (sint64)mb.Interfaces.size() - 1, id, interfaces))
					return false;
				// (the vertex of a link to no interface is not read)
				const sint64 maxVertex = id >= 0 ? (sint64)mb.Interfaces[(size_t)id].Vertices.size() - 1 : (sint64)0xFFFFFFFF;
				if (!checks.integerAt(*links, place, k * 2 + 1, 0, maxVertex, vertex,
				        id >= 0 ? NLMISC::toString("the interface %d has %u vertices", (sint)id, (uint)mb.Interfaces[(size_t)id].Vertices.size())
				                : std::string("it is a whole number from 0 to 4294967295")))
					return false;
				mb.InterfaceLinks[k].InterfaceId = (sint)id;
				mb.InterfaceLinks[k].InterfaceVertexId = (uint)vertex;
				if (id >= 0)
					mb.InterfaceVertexFlag.set((uint)k);
			}
		}
	}

	// Skinning: per-original-vertex weights/joints (parallel to nel_vertices) + the full bone
	// name list applyPhysiqueSkinning produced on the writer side
	if ((uint32)mb.VertexFlags & CVertexBuffer::PaletteSkinFlag)
	{
		size_t nW = 0, nJ = 0;
		std::string weightsNamed, jointsNamed;
		const float *weights = floatsOf(doc, checks, *mex, ex, "nel_skin_weights", "VEC4", 4, nW, weightsNamed);
		if (!weights || !sameCount(checks, weightsNamed, nW, jsonPlace(ex, "nel_vertices"), mb.Vertices.size(), "a weight per vertex of the mesh"))
			return false;
		const uint32 *joints = u32sOf(doc, checks, *mex, ex, "nel_skin_joints", nJ, jointsNamed);
		if (!joints)
			return false;
		if (nJ != nW * 4)
			return checks.fail(NLMISC::toString("%s has %u elements, and %s %u vertices: four bones per vertex", jointsNamed.c_str(), (uint)nJ,
			    weightsNamed.c_str(), (uint)nW));
		const CJsonValue *bones = checks.array(mex, ex, "nel_bones_names", false);
		if (!checks.ok())
			return false;
		for (size_t i = 0; bones && i < bones->size(); ++i)
		{
			std::string bone;
			if (!checks.textAt(*bones, jsonPlace(ex, "nel_bones_names"), i, bone))
				return false;
			mb.BonesNames.push_back(bone);
		}
		// (the builds take the bone of each weight above 0, and that of the first weight, which is above 0)
		mb.SkinWeights.resize(nW);
		for (size_t i = 0; i < nW; ++i)
			for (uint k = 0; k < NL3D_MESH_SKINNING_MAX_MATRIX; ++k)
			{
				const float w = weights[i * 4 + k];
				if (!(w >= 0.f && w <= FLT_MAX) || (k == 0 && !(w > 0.f)))
					return checks.fail(NLMISC::toString("%s element %u has the weight %s for its bone %u, and a weight is a finite number of 0 or more, the first above 0",
					    weightsNamed.c_str(), (uint)i, formatJsonDouble(w).c_str(), k));
				const uint32 joint = joints[i * 4 + k];
				if ((w > 0.f || k == 0) && joint >= mb.BonesNames.size())
					return badElement(checks, jointsNamed, i * 4 + k, joint,
					    NLMISC::toString("the mesh has %u bones (%s)", (uint)mb.BonesNames.size(), jsonPlace(ex, "nel_bones_names").c_str()));
				mb.SkinWeights[i].Weights[k] = w;
				mb.SkinWeights[i].MatrixId[k] = joint;
			}
	}

	mb.VertLink.clear();
	mb.MeshVertexProgram = NULL;
	return true;
}

// MRM morph-target list from the nel_bs_* mesh extras: per-target full vertex array + corner
// attribute streams in global face order. The bs meshes' own face topology is never read by
// CMRMBuilder::buildBlendShapes (it iterates the BASE faces), so topology fields are copied
// from the base build. Caller owns (and deletes) the returned builds, like the direct route.
// channels: the morph channels of the node (its nel_bs_names), each target is one of them.
bool reconstructBsList(const SGltfDoc &doc, const CJsonValue &mex, const std::string &ex, const CMesh::CMeshBuild &base, size_t channels,
    std::vector<CMesh::CMeshBuild *> &bsList, CJsonChecks &checks)
{
	std::vector<uint> uvStages;
	if (!readUvStages(mex, ex, checks, uvStages))
		return false;
	bool hasColor = ((uint32)base.VertexFlags & CVertexBuffer::PrimaryColorFlag) != 0;
	bool hasNormal = ((uint32)base.VertexFlags & CVertexBuffer::NormalFlag) != 0;
	size_t nCorners = base.Faces.size() * 3;
	// The targets: a morph channel of the node each, and each holds its vertices and the data of the corners of the base
	// in the buffers (what a target takes of them, for the bound of their number)
	sint64 count = 0;
	if (!checks.integer(&mex, ex, "nel_bs_geoms", 0, (sint64)channels, count, false,
	        NLMISC::toString("the node has %u morph channels (its nel_bs_names): a target per channel at most", (uint)channels)))
		return false;
	// (each target also takes a copy of the faces of the mesh, counted as 4 bytes of the buffers a face, as the faces of
	// the mesh are, so that the copies stay in proportion to what the file holds)
	const uint64 perTarget = (uint64)base.Vertices.size() * 12 + (uint64)nCorners * ((hasNormal ? 12 : 0) + (hasColor ? 4 : 0) + 8 * (uint64)uvStages.size())
	    + (uint64)base.Faces.size() * 4;
	if (count && perTarget && (uint64)count > doc.bufferBytes() / perTarget)
		return checks.fail(jsonPlace(ex, "nel_bs_geoms")
		    + NLMISC::toString(" is %" NL_I64 "d, and each target holds %" NL_I64 "u bytes of the buffers with a copy of the %u faces of the mesh (4 bytes a "
		                       "face), and the buffers hold %" NL_I64 "u",
		        count, perTarget, (uint)base.Faces.size(), doc.bufferBytes()));
	for (sint i = 0; i < (sint)count; ++i)
	{
		char keyBuf[40];
		CMesh::CMeshBuild *bs = new CMesh::CMeshBuild;
		bsList.push_back(bs); // caller frees the partial list on failure too
		bs->VertexFlags = base.VertexFlags;
		for (uint s = 0; s < CVertexBuffer::MaxStage; ++s)
		{
			bs->UVRouting[s] = base.UVRouting[s];
			bs->NumCoords[s] = base.NumCoords[s];
		}
		{
			size_t nV = 0;
			std::string named;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_vertices", (uint)i);
			const float *v = floatsOf(doc, checks, mex, ex, keyBuf, "VEC3", 3, nV, named);
			if (!v || !sameCount(checks, named, nV, jsonPlace(ex, "nel_vertices"), base.Vertices.size(), "a target has the vertices of its mesh"))
				return false;
			bs->Vertices.resize(nV);
			for (size_t k = 0; k < nV; ++k)
				bs->Vertices[k].set(v[k * 3], v[k * 3 + 1], v[k * 3 + 2]);
		}
		const std::string corners = NLMISC::toString("the %u faces of the mesh have", (uint)base.Faces.size());
		const float *norms = NULL;
		const uint8 *cols = NULL;
		std::vector<const float *> uvs(uvStages.size(), (const float *)NULL);
		if (hasNormal && nCorners)
		{
			size_t n = 0;
			std::string named;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_normals", (uint)i);
			norms = floatsOf(doc, checks, mex, ex, keyBuf, "VEC3", 3, n, named);
			if (!norms || !sameCount(checks, named, n, corners, nCorners, "a target has a normal per corner"))
				return false;
		}
		if (hasColor && nCorners)
		{
			size_t n = 0;
			std::string named;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_colors", (uint)i);
			cols = u8vec4Of(doc, checks, mex, ex, keyBuf, n, named);
			if (!cols || !sameCount(checks, named, n, corners, nCorners, "a target has a color per corner"))
				return false;
		}
		for (size_t s = 0; s < uvStages.size() && nCorners; ++s)
		{
			size_t n = 0;
			std::string named;
			snprintf(keyBuf, sizeof(keyBuf), "nel_bs_%u_uvw%u", (uint)i, uvStages[s]);
			uvs[s] = floatsOf(doc, checks, mex, ex, keyBuf, "VEC2", 2, n, named);
			if (!uvs[s] || !sameCount(checks, named, n, corners, nCorners, "a target has texture coordinates per corner"))
				return false;
		}
		bs->Faces.resize(base.Faces.size());
		for (size_t f = 0; f < base.Faces.size(); ++f)
		{
			CMesh::CFace &face = bs->Faces[f];
			face.MaterialId = base.Faces[f].MaterialId;
			face.SmoothGroup = base.Faces[f].SmoothGroup;
			for (uint c = 0; c < 3; ++c)
			{
				CMesh::CCorner &corner = face.Corner[c];
				corner.Vertex = base.Faces[f].Corner[c].Vertex;
				size_t at = f * 3 + c;
				if (norms)
					corner.Normal.set(norms[at * 3], norms[at * 3 + 1], norms[at * 3 + 2]);
				for (size_t s = 0; s < uvStages.size(); ++s)
				{
					corner.Uvws[uvStages[s]].U = uvs[s][at * 2];
					corner.Uvws[uvStages[s]].V = uvs[s][at * 2 + 1];
					corner.Uvws[uvStages[s]].W = 0.0f;
				}
				if (cols)
				{
					corner.Color.R = cols[at * 4];
					corner.Color.G = cols[at * 4 + 1];
					corner.Color.B = cols[at * 4 + 2];
					corner.Color.A = cols[at * 4 + 3];
				}
			}
		}
	}
	return true;
}

// Whether the properties of the nodes are what a build reads of the file: the layout 3 of the NeL data and later
// (asset.extras.nel_layout; a file without it is of the first). A file of the layout before has the properties on
// its nodes too, and nothing of them is read.
bool fileCarriesProps(const SGltfDoc &doc)
{
	const CJsonValue *asset = doc.Json.get("asset");
	const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
	return assetExtras && assetExtras->getInt("nel_layout", 1) >= 3;
}

// Whether a property of a node is no longer what the file was converted with (carriesProps: fileCarriesProps of
// its file; false for a file of before, whatever its nodes hold). A value the converter wrote for the build is
// taken as it wrote it while the property is as it was, by the converter's own reading of the .max file, and from
// the property once the property was changed in the glTF.
bool nodePropChanged(const CJsonValue &extras, bool carriesProps, NLSCENEPROPS::TNodeProp prop)
{
	if (!carriesProps || (!extras.get(NLGLTF::NodePropsConvertedMember) && !extras.get(NLGLTF::NodePropsMember)))
		return false;
	return NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(&extras), prop)
	    != NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(&extras, NLGLTF::NodePropsConvertedMember), prop);
}

/// (mesh: the mesh of the node, NULL for the node with the LOD list of a multi-LOD shape that has none; nodePlace and
/// meshPlace: their places in the file. The members of the NeL data of the nodes are checked before, by checkNodes;
/// those of the mesh and the materials it names here. fileMaterials, when given, receives the material of the file of each
/// material of bbm; source, when given, gives the materials in place of those of the file, which are checked all the same)
bool reconstructBaseBuild(const SGltfDoc &doc, const CJsonValue &node, const std::string &nodePlace, const CJsonValue *mesh, const std::string &meshPlace,
    CMeshBase::CMeshBaseBuild &bbm, std::vector<std::string> &matNames, CJsonChecks &checks, std::vector<sint> *fileMaterials = NULL,
    INelGltfMaterialSource *source = NULL)
{
	const CJsonValue *extras = checks.object(&node, nodePlace, "extras", true);
	const CJsonValue *mex = mesh ? checks.object(mesh, meshPlace, "extras", true) : NULL;
	if (!checks.ok())
		return false;

	bbm.bCastShadows = extras->getBool("nel_cast_shadows", true);
	bbm.bRcvShadows = extras->getBool("nel_rcv_shadows", true);
	bbm.UseLightingLocalAttenuation = extras->getBool("nel_lighting_local_atten", false);
	bbm.CollisionMeshGeneration = (CMeshBase::TCameraCollisionGenerate)extras->getInt("nel_collision_mesh_gen", 0);
	if (nodePropChanged(*extras, fileCarriesProps(doc), NLSCENEPROPS::CameraCollision))
	{
		// (as the mesh build of the .max file reads it: SCENELIB's buildBaseMeshInterface)
		const sint32 cameraCol = NLSCENEPROPS::nodePropInt(NLGLTF::CGltfNodeProps(extras), NLSCENEPROPS::CameraCollision);
		bbm.CollisionMeshGeneration = cameraCol >= 3 ? CMeshBase::ForceCameraCol : (CMeshBase::TCameraCollisionGenerate)cameraCol;
	}

	bbm.DefaultPos.set((float)extras->getDouble("nel_tx", 0.0), (float)extras->getDouble("nel_ty", 0.0),
	                   (float)extras->getDouble("nel_tz", 0.0));
	bbm.DefaultRotQuat.set((float)extras->getDouble("nel_rx", 0.0), (float)extras->getDouble("nel_ry", 0.0),
	                       (float)extras->getDouble("nel_rz", 0.0), (float)extras->getDouble("nel_rw", 1.0));
	bbm.DefaultScale.set((float)extras->getDouble("nel_sx", 1.0), (float)extras->getDouble("nel_sy", 1.0),
	                     (float)extras->getDouble("nel_sz", 1.0));
	bbm.DefaultRotEuler.set(0, 0, 0);
	bbm.DefaultPivot.set(0, 0, 0);

	// Morph channel defaults (texts, and numbers as many: checkNodes)
	{
		const CJsonValue *bsn = extras->get("nel_bs_names");
		const CJsonValue *bsf = extras->get("nel_bs_factors");
		for (size_t i = 0; bsn && i < bsn->size(); ++i)
		{
			bbm.BSNames.push_back(bsn->at(i)->asString());
			bbm.DefaultBSFactors.push_back(bsf ? bsf->at(i)->asFloat() : 0.0f);
		}
	}

	// Materials: those of the mesh, or, for a node without a mesh that is the node with the LOD list of a
	// multi-LOD shape, those the node itself carries: each the index of a material of the file
	const std::string owner = mex ? jsonPlace(meshPlace, "extras") : jsonPlace(nodePlace, "extras");
	const char *const key = mex ? "nel_materials" : "nel_base_materials";
	const CJsonValue *mats = checks.array(mex ? mex : extras, owner, key, true);
	if (!mats)
		return false;
	const CJsonValue *gltfMats = doc.Json.get("materials");
	bbm.Materials.resize(mats->size());
	matNames.resize(mats->size());
	if (fileMaterials)
		fileMaterials->assign(mats->size(), -1);
	for (size_t i = 0; i < mats->size(); ++i)
	{
		size_t gi = 0;
		if (!checks.indexAt(*mats, jsonPlace(owner, key), i, gltfMats ? gltfMats->size() : 0, "the materials of the file", gi))
			return false;
		const CJsonValue *jm = gltfMats->at(gi);
		const std::string place = jsonPlace("materials", gi);
		const CJsonValue *jex = checks.object(jm, place, "extras", true);
		if (!jex || !checks.text(jm, place, "name", matNames[i]))
			return false;
		std::string err;
		if (!materialFromExtras(*jex, bbm.Materials[i], &err))
			return checks.fail(jsonPlace(place, "extras") + ": " + err);
		if (source)
			source->nelGltfMaterial((uint)gi, bbm.Materials[i]);
		if (fileMaterials)
			(*fileMaterials)[i] = (sint)gi;
	}

	return true;
}

// MRM parameters from a node's nel_mrm_* extras (defaults = buildMRMParameters' defaults on the
// writer side, though the writer always emits every key alongside nel_lod_mrm).
void mrmParamsFromExtras(const CJsonValue &extras, bool carriesProps, CMRMParameters &parameters)
{
	parameters.NLods = (uint)extras.getInt("nel_mrm_nlods", 11);
	parameters.Divisor = (uint)extras.getInt("nel_mrm_divisor", 20);
	parameters.SkinReduction = (CMRMParameters::TSkinReduction)extras.getInt("nel_mrm_skin_reduction", CMRMParameters::SkinReductionMax);
	parameters.DistanceFinest = (float)extras.getDouble("nel_mrm_dist_finest", 5.0);
	parameters.DistanceMiddle = (float)extras.getDouble("nel_mrm_dist_middle", 30.0);
	parameters.DistanceCoarsest = (float)extras.getDouble("nel_mrm_dist_coarsest", 200.0);
	// A number that was changed in the glTF, as the build of the .max file reads it (buildMRMParameters)
	const NLGLTF::CGltfNodeProps props(&extras);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmSteps))
		parameters.NLods = (uint)NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmSteps);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDivisor))
		parameters.Divisor = (uint)NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmDivisor);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmSkinReduction))
	{
		switch (NLSCENEPROPS::nodePropInt(props, NLSCENEPROPS::MrmSkinReduction))
		{
		case 0:
			parameters.SkinReduction = CMRMParameters::SkinReductionMin;
			break;
		case 1:
			parameters.SkinReduction = CMRMParameters::SkinReductionMax;
			break;
		case 2:
			parameters.SkinReduction = CMRMParameters::SkinReductionBest;
			break;
		}
	}
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistFinest))
		parameters.DistanceFinest = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistFinest);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistMiddle))
		parameters.DistanceMiddle = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistMiddle);
	if (nodePropChanged(extras, carriesProps, NLSCENEPROPS::MrmDistCoarsest))
		parameters.DistanceCoarsest = NLSCENEPROPS::nodePropFloat(props, NLSCENEPROPS::MrmDistCoarsest);
}

// Numbers of an MRM that its builder takes but that no build takes as meant: a distance that is not finite (a number of the
// file above the range of a float, or a property 'inf'). Empty when none.
std::string mrmLimitsProblem(const CMRMParameters &parameters)
{
	const float d[3] = { parameters.DistanceFinest, parameters.DistanceMiddle, parameters.DistanceCoarsest };
	for (uint i = 0; i < 3; ++i)
		if (!(d[i] - d[i] == 0.f))
			return NLMISC::toString("a distance of its MRM is not finite (finest %g, middle %g, coarsest %g): the distances are numbers within the range of a "
			                        "float",
			    parameters.DistanceFinest, parameters.DistanceMiddle, parameters.DistanceCoarsest);
	return std::string();
}

// The numbers of the MRM a node builds (mrmParamsFromExtras), and why its build does not take them, in words with the
// numbers and where the build read them: the members of the node's NeL data, or its properties that changed since the
// conversion (nodePlace: the place of the node in the file). Empty when the build takes them. The build of the .max
// file says the same of its node.
std::string mrmNumbersProblem(const CJsonValue &extras, const std::string &nodePlace, bool carriesProps, CMRMParameters &parameters)
{
	mrmParamsFromExtras(extras, carriesProps, parameters);
	std::string problem = mrmParametersProblem(parameters);
	if (problem.empty())
		problem = mrmLimitsProblem(parameters);
	if (problem.empty())
		return problem;
	// (the distances, when the problem stays with a steps count and a divisor the build takes; else those two)
	CMRMParameters distancesOnly = parameters;
	distancesOnly.NLods = distancesOnly.Divisor = 1;
	const bool distances = !mrmParametersProblem(distancesOnly).empty() || !mrmLimitsProblem(parameters).empty();
	static const struct
	{
		NLSCENEPROPS::TNodeProp Prop;
		const char *Key;
	} s_Numbers[5] = { { NLSCENEPROPS::MrmDistFinest, "nel_mrm_dist_finest" }, { NLSCENEPROPS::MrmDistMiddle, "nel_mrm_dist_middle" },
		{ NLSCENEPROPS::MrmDistCoarsest, "nel_mrm_dist_coarsest" }, { NLSCENEPROPS::MrmSteps, "nel_mrm_nlods" }, { NLSCENEPROPS::MrmDivisor, "nel_mrm_divisor" } };
	const std::string ep = jsonPlace(nodePlace, "extras");
	std::string places;
	for (uint k = distances ? 0 : 3; k < (distances ? 3u : 5u); ++k)
		places += (places.empty() ? "" : ", ")
		    + (nodePropChanged(extras, carriesProps, s_Numbers[k].Prop) ? jsonPlace(jsonPlace(ep, NLGLTF::NodePropsMember), NLSCENEPROPS::nodePropDesc(s_Numbers[k].Prop).Key)
		                                                                : jsonPlace(ep, s_Numbers[k].Key));
	return problem + " (read from " + places + ")";
}

// Whether one of the materials of the mesh of a node takes the program of its shader (per-pixel lighting), which the
// mesh then has in place of the node's own program (NLGLTF::nodeVertexProgram): the materials first to first + count of
// the base of the shape, those of the node, as the build of the .max file asks the material of the node
// (hasMaterialWithShaderForVP)
bool materialsTakeVertexProgram(const std::vector<CMaterial> &materials, size_t first, size_t count)
{
	for (size_t i = first; i < first + count && i < materials.size(); ++i)
		if (materials[i].getShader() == CMaterial::PerPixelLighting || materials[i].getShader() == CMaterial::PerPixelLightingNoSpec)
			return true;
	return false;
}

// A line the build of the shapes of the nodes says (a format of printf that ends with a new line): printed to stderr as the
// export prints it, or, for a build in memory (lines given), kept without its end of line
void sayLine(std::vector<std::string> *lines, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	if (!lines)
	{
		vfprintf(stderr, format, args);
		va_end(args);
		return;
	}
	const int size = vsnprintf(NULL, 0, format, args);
	va_end(args);
	std::string line(size > 0 ? (size_t)size + 1 : (size_t)1, '\0');
	va_start(args, format);
	vsnprintf(&line[0], line.size(), format, args);
	va_end(args);
	line.resize(size > 0 ? (size_t)size : 0);
	if (!line.empty() && line[line.size() - 1] == '\n')
		line.erase(line.size() - 1);
	lines->push_back(line);
}

// The vertex program of the mesh of a node, from the properties the node stores (NLGLTF::nodeVertexProgram, which the
// build of the .max file reads them with), in a file whose properties a build reads (carriesProps: the layout 3 and later;
// a file of before is refused for a node with a program, vertexProgramLayoutProblem). NULL for none. (lines: as sayLine)
NLMISC::CSmartPtr<IMeshVertexProgram> nodeVertexProgramOf(const CMeshUtilsSettings &settings, std::vector<std::string> *lines, const CJsonValue &node,
    bool carriesProps, bool materialProgram)
{
	if (!carriesProps)
		return NLMISC::CSmartPtr<IMeshVertexProgram>();
	std::string problem;
	NLMISC::CSmartPtr<IMeshVertexProgram> program = NLGLTF::nodeVertexProgram(NLGLTF::CGltfNodeProps(node.get("extras")), materialProgram, &problem);
	if (!problem.empty())
		sayLine(lines, "WARNING: %s: node '%s': %s\n", settings.SourceFilePath.c_str(), printableName(node.getString("name", "")).c_str(), problem.c_str());
	return program;
}

// Why the shape of a node of a file of a layout before the third is not built: its properties give its mesh a vertex
// program, and a build does not read the properties of such a file, so the shape would be without it (the mesh the
// conversion carried has the vertex colors the program reads). Empty else.
std::string vertexProgramLayoutProblem(const CJsonValue *extras, bool carriesProps, int layout)
{
	const sint32 program = NLSCENEPROPS::nodePropInt(NLGLTF::CGltfNodeProps(extras), NLSCENEPROPS::VertexProgram);
	if (carriesProps || program == 0)
		return std::string();
	return NLMISC::toString("its NeL properties give its mesh a vertex program (%s is %d), and the file has the layout %d of the NeL data, whose node "
	                        "properties a build does not read (the layouts from 3 have them read): the shape would be without its program",
	    NLSCENEPROPS::nodePropDesc(NLSCENEPROPS::VertexProgram).Key, (int)program, layout);
}

// IMeshGeom for one multilod slot — the slot node's own nel_lod_mrm extras pick the branch;
// the geom build itself is the shared NLGLTF::buildMeshGeom the direct route calls too.
// firstMaterial: where the materials of the slot's node start in the base of the shape (the faces of
// the mesh name them from 0). NULL with the problem in checks for a value of the file. (The numbers of its MRM are asked
// before, mrmNumbersProblem.)
// program: the vertex program of the slot's mesh (nodeVertexProgramOf), which the geometry takes.
IMeshGeom *buildGeomForSlot(const SGltfDoc &doc, const CJsonValue &slotExtras, const CJsonValue &mesh, const std::string &meshPlace, uint numMaxMaterial,
    uint firstMaterial, const NLMISC::CSmartPtr<IMeshVertexProgram> &program, CJsonChecks &checks)
{
	CMesh::CMeshBuild mb;
	if (!reconstructMeshBuild(doc, mesh, meshPlace, mb, checks))
		return NULL;
	mb.MeshVertexProgram = program;
	for (size_t f = 0; f < mb.Faces.size(); ++f)
	{
		mb.Faces[f].MaterialId += (sint32)firstMaterial;
		if (mb.Faces[f].MaterialId < 0 || (uint)mb.Faces[f].MaterialId >= numMaxMaterial)
		{
			checks.fail(NLMISC::toString("a face of %s names the material %d of the shape, which has %u", meshPlace.c_str(), (sint)mb.Faces[f].MaterialId, numMaxMaterial));
			return NULL;
		}
	}
	bool wantMrm = slotExtras.getBool("nel_lod_mrm", false);
	CMRMParameters parameters;
	if (wantMrm)
		mrmParamsFromExtras(slotExtras, fileCarriesProps(doc), parameters);
	return buildMeshGeom(mb, numMaxMaterial, wantMrm, parameters);
}

// A value the build reads of a node: the property the node stores, or the table's default, in a file that carries
// the properties of its nodes (fromProps); else the value the converter wrote for the build, in a file written
// before it did.
bool nodeBool(const CJsonValue &extras, bool fromProps, NLSCENEPROPS::TNodeProp prop, const char *key, bool def)
{
	return fromProps ? NLSCENEPROPS::nodePropBool(NLGLTF::CGltfNodeProps(&extras), prop) : extras.getBool(key, def);
}

float nodeFloat(const CJsonValue &extras, bool fromProps, NLSCENEPROPS::TNodeProp prop, const char *key, double def)
{
	return fromProps ? NLSCENEPROPS::nodePropFloat(NLGLTF::CGltfNodeProps(&extras), prop) : (float)extras.getDouble(key, def);
}

// The properties of a node whose value in effect is not the one the file was converted with
void changedNodeProps(const CJsonValue *extras, std::vector<NLSCENEPROPS::TNodeProp> &out)
{
	out.clear();
	const NLGLTF::CGltfNodeProps now(extras);
	const NLGLTF::CGltfNodeProps converted(extras, NLGLTF::NodePropsConvertedMember);
	for (uint p = 0; p < (uint)NLSCENEPROPS::NodePropCount; ++p)
		if (!(NLSCENEPROPS::nodePropValue(now, (NLSCENEPROPS::TNodeProp)p) == NLSCENEPROPS::nodePropValue(converted, (NLSCENEPROPS::TNodeProp)p)))
			out.push_back((NLSCENEPROPS::TNodeProp)p);
}

// "the NeL property '<key>' of the node '<name>' was <value> when the file was converted and is <value> now"
std::string changedPropText(const CJsonValue &node, NLSCENEPROPS::TNodeProp prop)
{
	const CJsonValue *extras = node.get("extras");
	return "the NeL property '" + std::string(NLSCENEPROPS::nodePropDesc(prop).Key) + "' of the node '" + printableName(node.getString("name", "")) + "' was "
	    + printableText(NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(extras, NLGLTF::NodePropsConvertedMember), prop).toString())
	    + " when the file was converted and is " + printableText(NLSCENEPROPS::nodePropValue(NLGLTF::CGltfNodeProps(extras), prop).toString()) + " now";
}

// Whether a changed property of a node may give the file an output of a kind it does not hold yet (kind: one
// NLSCENEPROPS::TKeptOutput): with the change the node is set up as the process of that kind takes a node, as far
// as its own properties and its place in the tree say (topLevel: it has no parent node). Each case is the test the
// process itself makes before it builds; what its build then makes of the node, only that build can tell, so a
// node that passes here may still give nothing.
bool mayGiveKeptOutput(const CJsonValue *extras, bool topLevel, NLSCENEPROPS::TNodeProp prop, uint32 kind)
{
	using namespace NLSCENEPROPS;
	const NLGLTF::CGltfNodeProps now(extras);
	const bool flaggedOffChanged = prop == DontExport;
	const bool flaggedOff = nodePropBool(now, DontExport);
	// what the object of the node is (nel_class), for the processes that take or leave a node by it
	const std::string objectClass = extras ? extras->getString("nel_class", "") : std::string();
	switch (kind)
	{
	case KeptInstanceGroups:
		// (the instance group process: a node with a group name whose object is geometry, a light or a helper; it
		// does not read the switch that keeps a node out of the export)
		return prop == InstanceGroup && !nodePropString(now, InstanceGroup).empty() && objectClass != "shape" && objectClass != "camera"
		    && objectClass != "other" && !objectClass.empty();
	case KeptCollision:
		// (a node flagged Collision Exterior alone is selected and gives the mesh no geometry)
		return (prop == Collision || prop == CollisionExterior) && nodePropBool(now, Collision);
	case KeptVegetables:
		// (the vegetable process: a node at the top of the scene, flagged, and not flagged not to export; no
		// particle system)
		return (prop == Vegetable || flaggedOffChanged) && topLevel && nodePropBool(now, Vegetable) && !flaggedOff && objectClass != "particles";
	case KeptCharacterLods:
		// (the character LOD process: the same of its own flag; no patch, particle system or PACS primitive)
		return (prop == CharacterLod || flaggedOffChanged) && topLevel && nodePropBool(now, CharacterLod) && !flaggedOff && objectClass != "patch"
		    && objectClass != "particles" && objectClass != "pacs_box" && objectClass != "pacs_cylinder";
	case KeptSkeletonWeights:
		return prop == ExportSwt && nodePropBool(now, ExportSwt);
	case KeptAnimation:
		return prop == ExportNodeAnimation && nodePropBool(now, ExportNodeAnimation);
	case KeptShapeAnimations:
		// (the shape process writes the default animation of a node flagged for it that none of the three switches
		// keeps out: SHAPEANIM::isAnimToBeExported)
		return (prop == AutomaticAnimation || flaggedOffChanged || prop == Collision || prop == CollisionExterior) && nodePropBool(now, AutomaticAnimation)
		    && !flaggedOff && !nodePropBool(now, Collision) && !nodePropBool(now, CollisionExterior);
	// (no property makes a PACS primitive of a node; the skeleton process takes the node named Bip01 and reads no
	// switch of it; a zone comes with its node)
	case KeptPacsPrimitives:
	case KeptSkeleton:
		return false;
	case KeptZones:
		// (a zone is made of a patch node)
		return flaggedOffChanged && objectClass == "patch";
	case KeptLightmapScene:
		// a node with LightMap materials becomes a receiver once it is a shape. (A light gives a file without a
		// receiver no lightmap scene: the scene is written for its receivers.)
		return (flaggedOffChanged || prop == Collision || prop == CollisionExterior || prop == AccelType) && extras && extras->getBool("nel_lightmap", false);
	// (a kind this function does not know: any change that may change it may give one)
	default:
		return true;
	}
}

// The outputs the file carries as the bytes the export of the .max file wrote at the conversion: the member of
// the asset extras of each kind, and its words in a message
struct SKept
{
	const char *Key;
	uint32 Kind;
	const char *What;
};
const SKept s_Kept[] = {
	{ "nel_igs", NLSCENEPROPS::KeptInstanceGroups, "the instance groups" }, { "nel_anim", NLSCENEPROPS::KeptAnimation, "the animation" },
	{ "nel_vegets", NLSCENEPROPS::KeptVegetables, "the vegetables" }, { "nel_clods", NLSCENEPROPS::KeptCharacterLods, "the character LODs" },
	{ "nel_cmbs", NLSCENEPROPS::KeptCollision, "the collision meshes" }, { "nel_swt", NLSCENEPROPS::KeptSkeletonWeights, "the skeleton weights" },
	{ "nel_pacs_prim", NLSCENEPROPS::KeptPacsPrimitives, "the PACS primitives" }, { "nel_skel", NLSCENEPROPS::KeptSkeleton, "the skeleton" },
	{ "nel_lmscene", NLSCENEPROPS::KeptLightmapScene, "the lightmap scene" }, { "nel_zones", NLSCENEPROPS::KeptZones, "the zones" },
	{ "nel_shape_anims", NLSCENEPROPS::KeptShapeAnimations, "the default animations of the shapes" }
};

// The first changed property of a node that the build of the shapes does not read from the node
// (NLSCENEPROPS::nodePropBuiltFromGltf); NodePropCount when there is none
NLSCENEPROPS::TNodeProp firstChangeNotBuilt(const std::vector<NLSCENEPROPS::TNodeProp> &changed, bool wholeShape)
{
	// (a property the shape process does not read changes no shape, in the .max file as here). A shape the file
	// holds whole as the conversion made it (a water surface, a remanence, a flare) follows the switches that
	// select its node, and no other property.
	for (size_t i = 0; i < changed.size(); ++i)
	{
		if (!NLSCENEPROPS::nodePropReadByShapeProcess(changed[i]))
			continue;
		if (wholeShape ? !NLSCENEPROPS::nodePropSelectsShape(changed[i]) : !NLSCENEPROPS::nodePropBuiltFromGltf(changed[i]))
			return changed[i];
	}
	return NLSCENEPROPS::NodePropCount;
}

// Whether the shape of a node is one the file holds whole (its bytes, or the parameters of a water surface, a
// remanence or a flare)
bool isWholeShape(const CJsonValue &extras)
{
	const std::string shapeClass = extras.getString("nel_shape_class", "");
	return !extras.getString("nel_shape_blob", "").empty() || shapeClass == "water" || shapeClass == "remanence" || shapeClass == "flare";
}

// A build of the shapes of the nodes of a file (the export, a build in memory): the file and what is read of it once, what
// it is asked to build, the summary and the exit code it adds to, and where what it says goes
struct SNodeShapes
{
	const CMeshUtilsSettings &Settings;
	const SGltfDoc &Doc;
	const CJsonValue *Nodes;
	const CJsonValue *Meshes;
	int Layout;
	bool CarriesProps;
	// Per node: its properties whose value is not the one the file was converted with (changedNodeProps)
	std::vector<std::vector<NLSCENEPROPS::TNodeProp> > ChangedOfNode;
	// The nodes by the name they have in the scene (nel_name where the file writes the node under another name) in lower
	// case, the last node of a name, and how many have each name
	std::map<std::string, size_t> ByLowerName;
	std::map<std::string, uint> OfLowerName;
	CJsonChecks *Checks;
	SStats &Stats;
	int &Ret;
	// NULL: printed as the export prints them (sayLine)
	std::vector<std::string> *Lines;
	// The materials in place of those of the file (INelGltfMaterialSource), NULL: those of the file
	INelGltfMaterialSource *Materials;

	SNodeShapes(const CMeshUtilsSettings &settings, const SGltfDoc &doc, SStats &stats, int &ret)
	    : Settings(settings)
	    , Doc(doc)
	    , Nodes(NULL)
	    , Meshes(NULL)
	    , Layout(1)
	    , CarriesProps(false)
	    , Checks(NULL)
	    , Stats(stats)
	    , Ret(ret)
	    , Lines(NULL)
	    , Materials(NULL)
	{
	}

	// The members of each node the build reads beside the node: the properties changed since the conversion, the names
	void readNodes()
	{
		ChangedOfNode.assign(Nodes ? Nodes->size() : 0, std::vector<NLSCENEPROPS::TNodeProp>());
		for (size_t ni = 0; CarriesProps && Nodes && ni < Nodes->size(); ++ni)
			changedNodeProps(Nodes->at(ni)->get("extras"), ChangedOfNode[ni]);
		ByLowerName.clear();
		OfLowerName.clear();
		for (size_t ni = 0; Nodes && ni < Nodes->size(); ++ni)
		{
			const CJsonValue *nodeExtras = Nodes->at(ni)->get("extras");
			const std::string own = Nodes->at(ni)->getString("name", "");
			const std::string lower = NLMISC::toLowerAscii(nodeExtras ? nodeExtras->getString("nel_name", own) : own);
			ByLowerName[lower] = ni;
			++OfLowerName[lower];
		}
	}
};

// A node whose shape the file's data cannot build (damaged or outdated data, not a class the route
// leaves out on purpose): an error of the export, with the place
void nodeNotBuilt(SNodeShapes &b, const char *kind, const std::string &name, const std::string &why)
{
	b.Stats.skip(kind);
	sayLine(b.Lines, "ERROR: %s: the shape of the node '%s' cannot be built (%s): %s; write the file again with the converter\n",
	    b.Settings.SourceFilePath.c_str(), printableName(name).c_str(), kind, printableName(why).c_str());
	b.Ret = EXIT_FAILURE;
}

// A node whose shape is not built for numbers of its own that no build takes (kind: the numbers of an MRM, the trail
// of a remanence): an error of the node with the file and the problem, which says where the numbers are, as the build
// of the .max file says it of its node. The other outputs of the file are written.
void nodeShapeNotBuilt(SNodeShapes &b, const char *kind, const std::string &name, const std::string &problem)
{
	b.Stats.skip(kind);
	sayLine(b.Lines, "ERROR: %s: node '%s': its shape is not built: %s\n", b.Settings.SourceFilePath.c_str(), printableName(name).c_str(), problem.c_str());
	b.Ret = EXIT_FAILURE;
}

// The limit of the steps of an MRM a file gives (MeshUtilsMaxMrmSteps)
const std::string s_MrmStepsLimit = NLMISC::toString("an MRM has at most %d steps in a file the export reads (a bound on what a file asks of the MRM builder)", (int)MeshUtilsMaxMrmSteps);

// The type a property of the table takes, for a problem
std::string propTypeLimit(NLSCENEPROPS::TNodeProp prop)
{
	switch (NLSCENEPROPS::nodePropDesc(prop).Type)
	{
	case NLSCENEPROPS::PropBool:
		return "the property takes true or false";
	case NLSCENEPROPS::PropInt:
	case NLSCENEPROPS::PropEnum:
		return "the property takes a whole number of 32 bits";
	case NLSCENEPROPS::PropFloat:
		return "the property takes a number, or 'inf', '-inf' or 'nan'";
	case NLSCENEPROPS::PropString:
		return "the property takes a text";
	case NLSCENEPROPS::PropColor:
		return "the property takes a color, an array of 3 or 4 whole numbers from 0 to 255";
	case NLSCENEPROPS::PropStringList:
		return "the property takes an array of texts";
	}
	return "the property takes a value of its row of the node properties";
}

// The members of the nodes the export reads, checked once before any is read: each node an object, its name a text, its
// mesh and its children indices, the members of its NeL data of the types the converter writes (a number that is a
// value of an enumeration of the engine in its range, the LOD list at most as long as the table's), and the properties
// of the table it stores of the types of their rows (carriesProps: the file carries them, the layout 3 and later; a
// file of before is read for one row alone, the automatic animation, and its nel_props_converted not at all)
bool checkNodes(const CJsonValue *nodes, size_t meshCount, bool carriesProps, CJsonChecks &checks)
{
	static const char *const s_Texts[] = { "nel_name", "nel_class", "nel_shape_name", "nel_shape_class", "nel_shape_blob", "nel_skip_class" };
	static const char *const s_Bools[] = { "nel_shape", "nel_coarse", "nel_cast_shadows", "nel_rcv_shadows", "nel_lighting_local_atten", "nel_lod_mrm",
		"nel_lod_dynamic_mesh", "nel_lod_blend_in", "nel_lod_blend_out", "nel_lod_coarse_mesh", "nel_animated_materials", "nel_auto_anim", "nel_lightmap" };
	static const char *const s_Numbers[] = { "nel_tx", "nel_ty", "nel_tz", "nel_rx", "nel_ry", "nel_rz", "nel_rw", "nel_sx", "nel_sy", "nel_sz",
		"nel_lod_dist_max", "nel_lod_blend_length", "nel_mrm_dist_finest", "nel_mrm_dist_middle", "nel_mrm_dist_coarsest" };
	const size_t count = nodes ? nodes->size() : 0;
	for (size_t n = 0; n < count; ++n)
	{
		const CJsonValue *node = nodes->at(n);
		const std::string np = jsonPlace("nodes", n);
		std::string text;
		size_t index = 0;
		if (!checks.text(node, np, "name", text) || !checks.index(node, np, "mesh", meshCount, "the meshes of the file", index, false))
			return false;
		const CJsonValue *children = checks.array(node, np, "children", false);
		for (size_t c = 0; children && c < children->size(); ++c)
			if (!checks.indexAt(*children, jsonPlace(np, "children"), c, count, "the nodes of the file", index))
				return false;
		const CJsonValue *extras = checks.object(node, np, "extras", false);
		if (!checks.ok())
			return false;
		if (!extras)
			continue;
		const std::string ep = jsonPlace(np, "extras");
		bool b = false;
		double d = 0.0;
		sint64 i = 0;
		for (size_t k = 0; k < sizeof(s_Texts) / sizeof(s_Texts[0]); ++k)
			if (!checks.text(extras, ep, s_Texts[k], text))
				return false;
		for (size_t k = 0; k < sizeof(s_Bools) / sizeof(s_Bools[0]); ++k)
			if (!checks.boolean(extras, ep, s_Bools[k], b))
				return false;
		for (size_t k = 0; k < sizeof(s_Numbers) / sizeof(s_Numbers[0]); ++k)
			if (!checks.number(extras, ep, s_Numbers[k], d))
				return false;
		for (uint l = 0; l < NLSCENEPROPS::LodNamesMax; ++l)
			if (!checks.text(extras, ep, NLMISC::toString("nel_lod_name_%u", l).c_str(), text))
				return false;
		// (the count of the LOD list as the converter writes it, the count the .max file stores: the build takes its
		// first 10 names, as the build of the .max file does)
		if (!checks.integer(extras, ep, "nel_lod_count", 0, 0xFFFFFFFF, i, false, "the count of a LOD list is a whole number of 32 bits")
		    || !checks.integer(extras, ep, "nel_collision_mesh_gen", 0, CMeshBase::ForceCameraCol, i, false,
		        "the camera collision of a mesh is 0 (automatic), 1 (none) or 2 (forced)")
		    || !checks.integer(extras, ep, "nel_mrm_skin_reduction", 0, CMRMParameters::SkinReductionBest, i, false,
		        "the skin reduction of an MRM is 0 (minimum), 1 (maximum) or 2 (best)")
		    || !checks.integer(extras, ep, "nel_mrm_nlods", -(sint64)0x80000000, 0x7FFFFFFF, i)
		    || !checks.integer(extras, ep, "nel_mrm_divisor", -(sint64)0x80000000, 0x7FFFFFFF, i))
			return false;
		const CJsonValue *names = checks.array(extras, ep, "nel_bs_names", false);
		const CJsonValue *factors = checks.array(extras, ep, "nel_bs_factors", false);
		for (size_t k = 0; checks.ok() && names && k < names->size(); ++k)
			checks.textAt(*names, jsonPlace(ep, "nel_bs_names"), k, text);
		for (size_t k = 0; checks.ok() && factors && k < factors->size(); ++k)
			checks.numberAt(*factors, jsonPlace(ep, "nel_bs_factors"), k, d);
		if (!checks.ok())
			return false;
		if (factors && (!names || factors->size() != names->size()))
			return checks.fail(jsonPlace(ep, "nel_bs_factors"), *factors,
			    NLMISC::toString("each morph channel of nel_bs_names has a factor, and they are %u", names ? (uint)names->size() : 0));
		// the properties of the table the node stores
		for (uint m = 0; m < (carriesProps ? 2u : 1u); ++m)
		{
			const char *const member = m ? NLGLTF::NodePropsConvertedMember : NLGLTF::NodePropsMember;
			const CJsonValue *props = checks.object(extras, ep, member, false);
			if (!checks.ok())
				return false;
			for (size_t p = 0; props && p < props->members().size(); ++p)
			{
				const NLSCENEPROPS::TNodeProp prop = NLSCENEPROPS::findNodeProp(props->members()[p].first);
				if (prop == NLSCENEPROPS::NodePropCount || (!carriesProps && prop != NLSCENEPROPS::AutomaticAnimation))
					continue;
				NLSCENEPROPS::CPropValue value;
				if (!NLGLTF::propValueFromJson(prop, *props->members()[p].second, value))
					return checks.fail(jsonPlace(jsonPlace(ep, member), props->members()[p].first.c_str()), *props->members()[p].second, propTypeLimit(prop));
			}
		}
		// The steps of the MRM the node builds (nel_lod_mrm) as the build takes them (mrmParamsFromExtras): the property
		// when it changed since the conversion, else nel_mrm_nlods. A node that builds no MRM has steps nothing reads.
		if (extras->getBool("nel_lod_mrm", false))
		{
			if (nodePropChanged(*extras, carriesProps, NLSCENEPROPS::MrmSteps))
			{
				const char *const key = NLSCENEPROPS::nodePropDesc(NLSCENEPROPS::MrmSteps).Key;
				const CJsonValue *props = extras->get(NLGLTF::NodePropsMember);
				const CJsonValue *steps = props ? props->get(key) : NULL;
				if (steps && NLSCENEPROPS::nodePropInt(NLGLTF::CGltfNodeProps(extras), NLSCENEPROPS::MrmSteps) > MeshUtilsMaxMrmSteps)
					return checks.fail(jsonPlace(jsonPlace(ep, NLGLTF::NodePropsMember), key), *steps, s_MrmStepsLimit);
			}
			else if (!checks.integer(extras, ep, "nel_mrm_nlods", -(sint64)0x80000000, MeshUtilsMaxMrmSteps, i, false, s_MrmStepsLimit))
				return false;
		}
	}
	return true;
}

// The outputs the file holds as the bytes of the conversion, checked once before any is read: each list an array of
// objects, each single entry an object, and the name and the data of each entry texts that are there (the data is
// checked for its digits where it is decoded, the name by the rule of the names of files where it names one)
bool checkKeptOutputs(const CJsonValue *assetExtras, CJsonChecks &checks)
{
	static const char *const s_Lists[] = { "nel_igs", "nel_vegets", "nel_clods", "nel_cmbs", "nel_zones", "nel_shape_anims" };
	static const char *const s_Singles[] = { "nel_anim", "nel_swt", "nel_pacs_prim", "nel_skel", "nel_lmscene" };
	const std::string ap = "asset.extras";
	std::string text;
	for (size_t k = 0; k < sizeof(s_Lists) / sizeof(s_Lists[0]); ++k)
	{
		const CJsonValue *list = checks.arrayOfObjects(assetExtras, ap, s_Lists[k], false);
		for (size_t e = 0; checks.ok() && list && e < list->size(); ++e)
		{
			const std::string place = jsonPlace(jsonPlace(ap, s_Lists[k]), e);
			if (checks.text(list->at(e), place, "name", text, true) && text.empty())
				checks.fail(jsonPlace(place, "name"), *list->at(e)->get("name"), "an entry names its file");
			checks.text(list->at(e), place, "data", text, true);
		}
		if (!checks.ok())
			return false;
	}
	for (size_t k = 0; k < sizeof(s_Singles) / sizeof(s_Singles[0]); ++k)
	{
		const CJsonValue *entry = checks.object(assetExtras, ap, s_Singles[k], false);
		if (entry)
		{
			const std::string place = jsonPlace(ap, s_Singles[k]);
			if (checks.text(entry, place, "name", text, true) && text.empty())
				checks.fail(jsonPlace(place, "name"), *entry->get("name"), "an entry names its file");
			checks.text(entry, place, "data", text, true);
		}
		if (!checks.ok())
			return false;
	}
	return true;
}

// The bytes of the data of an entry the file holds (its hexadecimal digits, checked by checkKeptOutputs for a text)
bool entryBytes(const CJsonValue &entry, const std::string &place, std::vector<uint8> &bytes, CJsonChecks &checks)
{
	const CJsonValue *data = entry.get("data");
	if (!data || !hexToBytes(data->asString(), bytes) || bytes.empty())
		return checks.fail(jsonPlace(place, "data"), data ? *data : entry, "it is the bytes of the file in hexadecimal digits, two a byte");
	return true;
}

// An output of the export: its path, the temporary file beside it that holds its bytes, the count of the summary it adds
// to, and the head of its error line
struct SOutput
{
	std::string Path;
	std::string Temp;
	uint *Counter;
	std::string What;
	SOutput()
	    : Counter(NULL)
	{
	}
};

// The outputs of the export of a file. Each is written as it is made to a temporary file beside its place, named as NeL
// names the temporary file of a file it writes (<file>.tmp<n>, n the outputs made before it: a name no longer than the
// file's own and five characters, which the longest paths of Windows allow for), and they take their places once the
// whole file is read and none of its values failed a check (commit). A file that fails one gives none of them: the
// temporary files are deleted, as they are when the export ends otherwise.
struct COutputs
{
	std::vector<SOutput> List;
	~COutputs()
	{
		for (size_t o = 0; o < List.size(); ++o)
			if (CFile::fileExists(List[o].Temp))
				CFile::deleteFile(List[o].Temp);
	}

	// Writes the bytes of an output to its temporary file; an output that cannot be written is an error of its own, said
	// with its head, and the others go on. The file of the output is as it was then.
	void add(const std::string &path, const std::vector<uint8> &bytes, uint &counter, const std::string &what, int &ret)
	{
		SOutput output;
		output.Path = path;
		output.Temp = path + NLMISC::toString(".tmp%u", (uint)List.size());
		output.Counter = &counter;
		output.What = what;
		CFile::createDirectoryTree(CFile::getPath(path));
		std::string err;
		COFile file;
		if (!file.open(output.Temp))
		{
			const int error = errno;
			err = NLMISC::toString("'%s' cannot be opened for writing (%s): check that its folder exists and can be written to", path.c_str(),
			    error ? strerror(error) : "no reason given");
#ifdef NL_OS_WINDOWS
			// (the temporary file has ".tmp" and a number more than the file)
			if (NLMISC::utf8ToWide(output.Temp).size() > 259)
				err += "; its path and that of the temporary file written beside it are longer than the 259 characters Windows takes, which is not "
				       "supported: write to a shorter path";
#endif
		}
		else
		{
			try
			{
				if (!bytes.empty())
					file.serialBuffer(const_cast<uint8 *>(&bytes[0]), (uint)bytes.size());
				// (what a small output holds is in the buffer of the stream until its close: a disk that is full, or a volume that
				// fails, shows there, and a close that returns false has not written it completely)
				if (!file.close())
					err = NLMISC::toString("'%s' is not written completely (check that its folder has room and can be written to): it is as it was", path.c_str());
			}
			catch (const NLMISC::EDiskFullError &)
			{
				err = NLMISC::toString("the disk is full: '%s' is as it was", path.c_str());
			}
			catch (const NLMISC::Exception &e)
			{
				err = NLMISC::toString("%s: '%s' is as it was", e.what(), path.c_str());
			}
		}
		if (!err.empty())
		{
			file.close();
			if (CFile::fileExists(output.Temp))
				CFile::deleteFile(output.Temp);
			fprintf(stderr, "ERROR: %s: %s\n", what.c_str(), err.c_str());
			ret = EXIT_FAILURE;
			return;
		}
		List.push_back(output);
	}

	// Each temporary file takes the place of its output, in the order they were made (of two outputs of one path the later
	// stays): a move that fails leaves that output as it was, and its temporary file is deleted
	void commit(int &ret)
	{
		for (size_t o = 0; o < List.size(); ++o)
		{
			if (CFile::replaceFile(List[o].Path, List[o].Temp))
				++*List[o].Counter;
			else
			{
				CFile::deleteFile(List[o].Temp);
				fprintf(stderr, "ERROR: %s: the written file cannot take the place of '%s' (is it open in another program?): it is as it was\n", List[o].What.c_str(),
				    List[o].Path.c_str());
				ret = EXIT_FAILURE;
			}
		}
		List.clear();
	}
};

// A file named after a name the glTF carries (a node, an instance group, an entry of the NeL data): the name must
// name a file in its output folder. Else an error of that entry, with the file, the entry and the reason
bool usableOutputName(const std::string &source, const std::string &fileName, const char *what, const std::string &name, int &ret)
{
	std::string why;
	if (CFile::isUsableFileName(fileName, &why))
		return true;
	fprintf(stderr, "ERROR: %s: %s '%s': its name cannot name its file, as %s\n", source.c_str(), what, printableName(name).c_str(), why.c_str());
	ret = EXIT_FAILURE;
	return false;
}

// An output of another process the glTF holds as the bytes of its file (extension: of that file) is written only when they
// read as the class of the file does (readNelGltfOutputBytes). Else an error of that entry, with the file, the entry, its
// place in the file and why, and no file of it (as the lines of a shape and of a default animation of a node read)
bool outputBytesRead(const std::string &source, const char *what, const std::string &name, const std::string &place, const std::string &extension,
    const std::vector<uint8> &bytes, int &ret)
{
	std::string why;
	if (readNelGltfOutputBytes(extension, bytes, why))
		return true;
	fprintf(stderr, "ERROR: %s: %s '%s': the bytes of its file (%s) do not read (%s): it is not written. Write the file again with the converter\n",
	    source.c_str(), what, printableName(name).c_str(), place.c_str(), printableName(why).c_str());
	ret = EXIT_FAILURE;
	return false;
}

// The members of a file the export reads more than once, checked once: the arrays of the file, the asset and its layout, the
// outputs the file holds, the nodes (false with the problem in checks; the members of a file of a layout above the one this
// build reads are not checked)
bool checkFileMembers(const SGltfDoc &doc, CJsonChecks &checks, const CJsonValue *&nodes, const CJsonValue *&meshes, const CJsonValue *&assetExtras,
    int &layout)
{
	nodes = checks.arrayOfObjects(&doc.Json, "", "nodes", false);
	meshes = checks.arrayOfObjects(&doc.Json, "", "meshes", false);
	checks.arrayOfObjects(&doc.Json, "", "materials", false);
	checks.arrayOfObjects(&doc.Json, "", "accessors", false);
	checks.arrayOfObjects(&doc.Json, "", "bufferViews", false);
	// (the mark, asset.extras.nel_source, makes the asset and its extras objects)
	const CJsonValue *asset = doc.Json.get("asset");
	assetExtras = asset ? asset->get("extras") : NULL;
	sint64 layoutValue = 1;
	if (checks.ok())
		checks.integer(assetExtras, "asset.extras", "nel_layout", 1, 0x7FFFFFFF, layoutValue, false, "the layout of the NeL data is a whole number from 1");
	layout = (int)layoutValue;
	if (checks.ok() && layout <= NLGLTF::NelDataLayout)
	{
		checkKeptOutputs(assetExtras, checks);
		checkNodes(nodes, meshes ? meshes->size() : 0, layout >= 3, checks);
	}
	return checks.ok();
}

// What the build of the shape of one node gives
struct SNodeShape
{
	enum TKind
	{
		// No shape: the node gives none, or the build said why not (an error or a SKIP line)
		KindNone,
		// A mesh, a multi-LOD shape or an MRM (MeshBase), with the materials of the file of its materials (FileMaterials)
		KindMesh,
		// A water, a remanence or a flare built of its parameters (Special, of the class ShapeClass)
		KindSpecial,
		// A shape the file holds as the bytes of its file (Blob, nel_shape_blob)
		KindBlob,
		// A value of the file failed a check: the file is refused (Refusal)
		KindRefused
	};
	TKind Kind;
	// The name of the node and of its shape file
	std::string Name;
	std::string ShapeName;
	// The export writes it among the shapes with a coarse mesh (nel_coarse)
	bool Coarse;
	// Owned by the caller
	CMeshBase *MeshBase;
	IShape *Special;
	std::string ShapeClass;
	std::vector<uint8> Blob;
	std::vector<sint> FileMaterials;
	// A multi-LOD shape: the node of each slot, and its place in the LOD list of the node (SNelGltfShape::LevelLods)
	std::vector<uint> Levels;
	std::vector<uint> LevelLods;
	// The switch of the node that keeps it out of the export (NodeGivesShape: none)
	NLSCENEPROPS::TNodeShapeSwitch Switch;
	std::string Refusal;

	SNodeShape()
	    : Kind(KindNone)
	    , Coarse(false)
	    , MeshBase(NULL)
	    , Special(NULL)
	    , Switch(NLSCENEPROPS::NodeGivesShape)
	{
	}
};

// The shape of the node ni of the file as the export builds it before it writes it, the lines the export says of it said as
// b says them. throughSwitch: build a node whose own switches keep it out of the export as if they did not (for a view; the
// export does not).
void buildNodeShape(SNodeShapes &b, size_t ni, bool throughSwitch, SNodeShape &out)
{
	const CMeshUtilsSettings &settings = b.Settings;
	const SGltfDoc &doc = b.Doc;
	const CJsonValue *nodes = b.Nodes;
	const CJsonValue *meshes = b.Meshes;
	const int layout = b.Layout;
	const bool carriesProps = b.CarriesProps;
	CJsonChecks &checks = *b.Checks;

	out = SNodeShape();
	const CJsonValue *node = nodes->at(ni);
	const CJsonValue *extras = node->get("extras");
	if (!extras)
		return;
	std::string name = node->getString("name", "");
	out.Name = name;
	const std::string nodePlace = jsonPlace("nodes", ni);
	if (carriesProps)
	{
		// A node with the data of a shape gives one unless a switch of its own says otherwise, as the shape
		// process selects a node of the .max file (SCENELIB::shapeProcessSwitchedOff)
		if (!extras->get("nel_shape_name"))
			return;
		// (a node its switches keep out gives no shape whatever else changed on it: nothing of it is refused)
		out.Switch = NLSCENEPROPS::nodeShapeSwitch(NLGLTF::CGltfNodeProps(extras));
		if (out.Switch != NLSCENEPROPS::NodeGivesShape && !throughSwitch)
			return;
		const NLSCENEPROPS::TNodeProp notBuilt = firstChangeNotBuilt(b.ChangedOfNode[ni], isWholeShape(*extras));
		if (notBuilt != NLSCENEPROPS::NodePropCount)
		{
			sayLine(b.Lines,
			    "ERROR: %s: the shape of the node '%s' is not written: %s, and a build from the glTF does not read that property "
			    "from the node yet (what it gave is in the data of the conversion): set it in the .max file and convert it again\n",
			    settings.SourceFilePath.c_str(), printableName(name).c_str(), changedPropText(*node, notBuilt).c_str());
			b.Stats.skip("property-changed");
			b.Ret = EXIT_FAILURE;
			return;
		}
	}
	else if (!extras->getBool("nel_shape", false))
		return;
	std::string shapeName = extras->getString("nel_shape_name", NLMISC::toLowerAscii(name));
	out.ShapeName = shapeName;
	out.Coarse = extras->getBool("nel_coarse", false);
	// the shape file is named after the node (its shape name): a name that cannot name it is an error of the node
	{
		std::string why;
		if (!CFile::isUsableFileName(shapeName + ".shape", &why))
		{
			sayLine(b.Lines, "ERROR: %s: node '%s': its shape name '%s' cannot name its shape file, as %s\n", settings.SourceFilePath.c_str(),
			    printableName(name).c_str(), printableName(shapeName).c_str(), why.c_str());
			b.Ret = EXIT_FAILURE;
			b.Stats.skip("unusable-name");
			return;
		}
	}
	// a value of the file that fails a check refuses the file: said with the node
	const std::string ofNode = "the node '" + printableName(name) + "': ";

	// Special IShape classes (water/remanence/flare): normally carried as STRUCTURAL
	// nel_water_*/nel_rem_*/nel_flare_* extras (full parity — the writer self-checked
	// them byte-exact against the directly-built shape before dropping the blob); rebuild
	// through the same setter sequence and serialize with the direct exporter's patches.
	// nel_shape_blob remains the writer's fallback carrier for a failed self-check — emit
	// it verbatim when present.
	{
		std::string blobHex = extras->getString("nel_shape_blob", "");
		std::string shapeClass = extras->getString("nel_shape_class", "");
		if (!blobHex.empty())
		{
			if (!hexToBytes(blobHex, out.Blob) || out.Blob.empty())
			{
				out.Kind = SNodeShape::KindRefused;
				out.Refusal = ofNode + jsonPlace(nodePlace, "extras.nel_shape_blob") + " is not the bytes of a shape in hexadecimal digits, two a byte";
				return;
			}
			out.Kind = SNodeShape::KindBlob;
			return;
		}
		else if (shapeClass == "water" || shapeClass == "remanence" || shapeClass == "flare")
		{
			std::string cerr;
			NL3D::IShape *shape = NULL;
			try
			{
				shape = specialShapeFromExtras(*extras, shapeClass, &cerr);
				if (!shape)
				{
					out.Kind = SNodeShape::KindRefused;
					out.Refusal = ofNode + jsonPlace(nodePlace, "extras") + ": " + cerr;
					return;
				}
				// (a remanence whose trail its render does not draw: an error of the node, as the build of the .max file
				// says it of its node)
				const NL3D::CSegRemanenceShape *remanence = dynamic_cast<const NL3D::CSegRemanenceShape *>(shape);
				const std::string trail = remanence ? remanenceTrailProblem(remanence->getNumCorners(), remanence->getNumSlices()) : std::string();
				if (!trail.empty())
				{
					delete shape;
					nodeShapeNotBuilt(b, "remanence-trail", name,
					    trail + " (read from " + jsonPlace(nodePlace, "extras.nel_rem_corners") + " and " + jsonPlace(nodePlace, "extras.nel_rem_num_slices") + ")");
					return;
				}
			}
			catch (const std::exception &e)
			{
				// (the build cannot be made: what the engine throws, an allocation it cannot have included)
				delete shape;
				nodeNotBuilt(b, "build", name, e.what());
				return;
			}
			out.Kind = SNodeShape::KindSpecial;
			out.Special = shape;
			out.ShapeClass = shapeClass;
			return;
		}
	}

	uint lodCount = (uint)extras->getInt("nel_lod_count", 0);
	if (lodCount > 0 && layout < 2)
	{
		// The meshes of the LOD nodes of such a file name the materials of the node with the LOD list by number:
		// the materials of the LOD nodes themselves are not in the file, and the shape built from it would have
		// the wrong ones
		nodeNotBuilt(b, "layout", name,
		    NLMISC::toString("it is a multi-LOD shape, and the file has the layout %d of the NeL data, in which the LOD nodes do not carry their own materials "
		                     "(the layouts from 2 have them). Convert the .max file again",
		        layout));
		return;
	}

	CMeshBase *meshBase = NULL;
	std::vector<sint> materialRemap;
	std::vector<std::string> matNames;
	// the material of the file of each material of the base of the shape, before the remap
	std::vector<sint> baseFileMaterials;

	if (lodCount > 0)
	{
		// CMeshMultiLod assembly — mirrors buildShapeForNode's multilod branch: LOD 0 is
		// this node's own mesh, LOD 1..count the slave nodes named by nel_lod_name_<i>
		// (case-insensitive), every slot encoded with the materials of its own node by the
		// writer. Slot order feeds CMeshMultiLod::build unchanged (it sorts by DistMax
		// itself); no optimizeMaterialUsage (fixed shared material list — identity remap).

		// Resolve the slot node+mesh pairs first, so a staged slave class skips the whole
		// shape before any geometry is built. A slot whose mesh is absent because the
		// writer's eval or Physique decode failed (nel_skip_class "mesh-eval"/
		// "skinned-physique", or an unselected node) drops out silently — the direct route
		// drops that slot the same way. (A node's mesh is an index of the meshes: checkNodes.)
		std::vector<std::pair<const CJsonValue *, const CJsonValue *> > slots;
		std::vector<size_t> slotNodes;
		// (the place of each slot in the LOD list, from 1; 0 for the node itself)
		std::vector<uint> slotLods;
		std::string stagedSlot;
		std::string changedSlot;
		std::string ambiguousSlot;
		std::string notCarriedSlot;
		// the LOD nodes whose level the file does not carry for this node: a LOD node of several nodes has its mesh
		// in the space of the first of them, and this node places it otherwise (the converter said so)
		std::set<std::string> notCarried;
		{
			const CJsonValue *nc = extras->get("nel_lod_not_carried");
			for (size_t k = 0; nc && nc->isArray() && k < nc->size(); ++k)
				notCarried.insert(NLMISC::toLowerAscii(nc->at(k)->asString()));
		}
		{
			const CJsonValue *jmesh = node->get("mesh");
			const CJsonValue *mesh = jmesh ? meshes->at((size_t)jmesh->asInt()) : NULL;
			if (mesh)
			{
				slots.push_back(std::make_pair(node, mesh));
				slotNodes.push_back(ni);
				slotLods.push_back(0);
			}
			else
			{
				std::string sc = extras->getString("nel_skip_class", "");
				if (sc != "mesh-eval" && sc != "skinned-physique" && !sc.empty())
					stagedSlot = sc;
			}
		}
		for (uint l = 0; l < lodCount && l < 10 && stagedSlot.empty(); ++l)
		{
			char keyBuf[32];
			snprintf(keyBuf, sizeof(keyBuf), "nel_lod_name_%u", l);
			std::string slaveName = extras->getString(keyBuf, "");
			if (slaveName.empty())
				continue;
			std::map<std::string, size_t>::const_iterator it = b.ByLowerName.find(NLMISC::toLowerAscii(slaveName));
			if (it != b.ByLowerName.end() && b.OfLowerName[NLMISC::toLowerAscii(slaveName)] > 1)
			{
				ambiguousSlot = NLMISC::toString("its LOD list names '%s', and %u nodes of the scene have that name", printableName(slaveName).c_str(),
				    b.OfLowerName[NLMISC::toLowerAscii(slaveName)]);
				break;
			}
			if (it == b.ByLowerName.end())
			{
				sayLine(b.Lines, "WARNING: multilod '%s': slave LOD '%s' not found\n",
				    printableName(name).c_str(), printableName(slaveName).c_str());
				continue;
			}
			const CJsonValue *slave = nodes->at(it->second);
			if (carriesProps && firstChangeNotBuilt(b.ChangedOfNode[it->second], false) != NLSCENEPROPS::NodePropCount)
			{
				changedSlot = changedPropText(*slave, firstChangeNotBuilt(b.ChangedOfNode[it->second], false));
				break;
			}
			const CJsonValue *jmesh = slave->get("mesh");
			const CJsonValue *mesh = jmesh ? meshes->at((size_t)jmesh->asInt()) : NULL;
			if (!mesh)
			{
				const CJsonValue *sx = slave->get("extras");
				std::string sc = sx ? sx->getString("nel_skip_class", "") : std::string();
				if (sc != "mesh-eval" && sc != "skinned-physique" && !sc.empty())
					stagedSlot = sc;
				continue;
			}
			if (notCarried.count(NLMISC::toLowerAscii(slaveName)))
			{
				notCarriedSlot = slaveName;
				break;
			}
			slots.push_back(std::make_pair(slave, mesh));
			slotNodes.push_back(it->second);
			slotLods.push_back(l + 1);
		}
		if (!notCarriedSlot.empty())
		{
			sayLine(b.Lines,
			    "ERROR: %s: the shape of the node '%s' is not written: its LOD node '%s' is a LOD node of another node too, which places it "
			    "otherwise, and the file carries its mesh in the space of that node alone. Build the shape from the .max file, or give each "
			    "of the two a LOD node of its own\n",
			    settings.SourceFilePath.c_str(), printableName(name).c_str(), printableName(notCarriedSlot).c_str());
			b.Stats.skip("lod-not-carried");
			b.Ret = EXIT_FAILURE;
			return;
		}
		if (!changedSlot.empty())
		{
			sayLine(b.Lines,
			    "ERROR: %s: the shape of the node '%s' is not written: %s, and a build from the glTF does not read that property "
			    "from the node yet (what it gave is in the data of the conversion): set it in the .max file and convert it again\n",
			    settings.SourceFilePath.c_str(), printableName(name).c_str(), changedSlot.c_str());
			b.Stats.skip("property-changed");
			b.Ret = EXIT_FAILURE;
			return;
		}
		if (!ambiguousSlot.empty())
		{
			sayLine(b.Lines, "ERROR: %s: node '%s': its shape is not built: %s (the ASSET ERROR of this node says which)\n", settings.SourceFilePath.c_str(),
			    printableName(name).c_str(), ambiguousSlot.c_str());
			b.Stats.skip("ambiguous-lod-name");
			b.Ret = EXIT_FAILURE;
			return;
		}
		if (!stagedSlot.empty())
		{
			b.Stats.skip("multilod-" + printableName(stagedSlot));
			sayLine(b.Lines, "SKIP gltf-import '%s': multilod slot class '%s' not carried yet\n",
			    printableName(name).c_str(), printableName(stagedSlot).c_str());
			return;
		}
		if (slots.empty())
		{
			// direct parity: no LOD came through -> no shape
			b.Stats.skip("mesh-eval");
			return;
		}
		// A file of a layout from before the meshes of LOD nodes were in the space of the node with the LOD list has
		// the level of a LOD node in that node's own space, and does not say whether the node is placed otherwise:
		// no shape with such a level (a shape whose LOD nodes give none is built as it was)
		if (layout < NLGLTF::LodLevelsPlacedLayout)
		{
			std::string lodNode;
			for (size_t s = 0; s < slots.size() && lodNode.empty(); ++s)
				if (slots[s].first != node)
					lodNode = slots[s].first->getString("name", "");
			if (!lodNode.empty())
			{
				nodeNotBuilt(b, "layout", name,
				    NLMISC::toString("it is a multi-LOD shape with a level of the LOD node '%s', and the file has the layout %d of the NeL data: it was "
				                     "written before LOD levels were placed in the space of the node with the LOD list (the layouts from %d have them "
				                     "there), so the level may stand elsewhere than in the game. Convert the .max file again",
				        printableName(lodNode).c_str(), layout, NLGLTF::LodLevelsPlacedLayout));
				return;
			}
		}
		// (a level whose node has a vertex program by properties the build does not read of the file)
		{
			std::string problem;
			for (size_t s = 0; s < slots.size() && problem.empty(); ++s)
			{
				problem = vertexProgramLayoutProblem(slots[s].first->get("extras"), carriesProps, layout);
				if (!problem.empty() && slots[s].first != node)
					problem = "its LOD '" + printableName(slots[s].first->getString("name", "")) + "': " + problem;
			}
			if (!problem.empty())
			{
				nodeNotBuilt(b, "layout", name, problem);
				return;
			}
		}

		try
		{
			CMeshMultiLod::CMeshMultiLodBuild mlBuild;
			mlBuild.StaticLod = !nodeBool(*extras, carriesProps, NLSCENEPROPS::LodDynamicMesh, "nel_lod_dynamic_mesh", false);
			// The base of the shape as the direct route builds it: that of the node with the LOD list, to which
			// each LOD node adds its own materials, after those the base holds, for the faces of its slot. The
			// node's own mesh carries its materials; a node without one (its mesh was not evaluated) carries them
			// itself.
			CMeshBase::CMeshBaseBuild &base = mlBuild.BaseMesh;
			const bool ownMesh = slots[0].first == node;
			const std::string ownMeshPlace = ownMesh ? jsonPlace("meshes", (size_t)node->get("mesh")->asInt()) : std::string();
			if (!reconstructBaseBuild(doc, *node, nodePlace, ownMesh ? slots[0].second : NULL, ownMeshPlace, base, matNames, checks, &baseFileMaterials, b.Materials))
			{
				out.Kind = SNodeShape::KindRefused;
				out.Refusal = ofNode + checks.problem();
				return;
			}
			// what the shape keeps of the node with the LOD list, whatever a slot puts into the base after it
			const CVector lod0Scale = base.DefaultScale;
			const CQuat lod0RotQuat = base.DefaultRotQuat;
			const CVector lod0Pos = base.DefaultPos;
			const CMeshBase::TCameraCollisionGenerate lod0CollisionMeshGeneration = base.CollisionMeshGeneration;
			uint numMaterials = (uint)base.Materials.size();
			bool slotFail = false;
			// (MRM numbers of a slot that the builder does not take: an error of the values, said of the node that
			// holds them as the build of the .max file says it, and no file to write again)
			std::string mrmProblem;
			for (size_t s = 0; s < slots.size(); ++s)
			{
				const CJsonValue *sx = slots[s].first->get("extras");
				const std::string slotPlace = jsonPlace("nodes", slotNodes[s]);
				const std::string slotMeshPlace = jsonPlace("meshes", (size_t)slots[s].first->get("mesh")->asInt());
				// the materials of the slot's node: those of the base for the node with the LOD list, its own
				// after them for a LOD node, with the flags of its node over those of the slot before it
				uint firstMaterial = 0;
				if (slots[s].first != node)
				{
					CMeshBase::CMeshBaseBuild slotBase;
					std::vector<std::string> slotNames;
					std::vector<sint> slotFileMaterials;
					if (!reconstructBaseBuild(doc, *slots[s].first, slotPlace, slots[s].second, slotMeshPlace, slotBase, slotNames, checks, &slotFileMaterials, b.Materials))
					{
						slotFail = true;
						break;
					}
					firstMaterial = (uint)base.Materials.size();
					base.Materials.insert(base.Materials.end(), slotBase.Materials.begin(), slotBase.Materials.end());
					matNames.insert(matNames.end(), slotNames.begin(), slotNames.end());
					baseFileMaterials.insert(baseFileMaterials.end(), slotFileMaterials.begin(), slotFileMaterials.end());
					base.bCastShadows = slotBase.bCastShadows;
					base.bRcvShadows = slotBase.bRcvShadows;
					base.UseLightingLocalAttenuation = slotBase.UseLightingLocalAttenuation;
					base.BSNames.insert(base.BSNames.end(), slotBase.BSNames.begin(), slotBase.BSNames.end());
					base.DefaultBSFactors.insert(base.DefaultBSFactors.end(), slotBase.DefaultBSFactors.begin(), slotBase.DefaultBSFactors.end());
					numMaterials = (uint)base.Materials.size();
				}
				const uint slotMaterials = numMaterials - firstMaterial;
				CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot slot;
				slot.DistMax = nodeFloat(*sx, carriesProps, NLSCENEPROPS::LodDistMax, "nel_lod_dist_max", 1000.0);
				slot.BlendLength = nodeFloat(*sx, carriesProps, NLSCENEPROPS::LodBlendLength, "nel_lod_blend_length", 0.0);
				slot.Flags = 0;
				if (nodeBool(*sx, carriesProps, NLSCENEPROPS::LodBlendIn, "nel_lod_blend_in", false))
					slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendIn;
				if (nodeBool(*sx, carriesProps, NLSCENEPROPS::LodBlendOut, "nel_lod_blend_out", false))
					slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::BlendOut;
				if (sx->getBool("nel_lod_coarse_mesh", false))
				{
					// (the build of a multi-LOD shape takes a coarse mesh of a plain mesh alone: CMeshMultiLod::build)
					if (sx->getBool("nel_lod_mrm", false))
					{
						checks.fail(jsonPlace(slotPlace, "extras.nel_lod_coarse_mesh") + " is true, and " + jsonPlace(slotPlace, "extras.nel_lod_mrm")
						    + " too: a coarse mesh of a multi-LOD shape is no MRM");
						slotFail = true;
						break;
					}
					slot.Flags |= CMeshMultiLod::CMeshMultiLodBuild::CBuildSlot::CoarseMesh;
				}
				// the render passes of the slot, from the materials of its node as the direct route sets them
				slot.Flags |= NLGLTF::lodSlotOpacityFlags(base.Materials, firstMaterial, slotMaterials);
				if (sx->getBool("nel_lod_mrm", false))
				{
					CMRMParameters slotParameters;
					mrmProblem = mrmNumbersProblem(*sx, slotPlace, carriesProps, slotParameters);
					if (!mrmProblem.empty())
					{
						if (slots[s].first != node)
							mrmProblem = "its LOD '" + printableName(slots[s].first->getString("name", "")) + "': " + mrmProblem;
						slotFail = true;
						break;
					}
				}
				// (each level has the vertex program of its own node)
				const NLMISC::CSmartPtr<IMeshVertexProgram> program = nodeVertexProgramOf(settings, b.Lines, *slots[s].first, carriesProps,
				    materialsTakeVertexProgram(base.Materials, firstMaterial, slotMaterials));
				slot.MeshGeom = buildGeomForSlot(doc, *sx, *slots[s].second, slotMeshPlace, numMaterials, firstMaterial, program, checks);
				if (!slot.MeshGeom)
				{
					slotFail = true;
					break;
				}
				mlBuild.LodMeshes.push_back(slot);
			}
			if (slotFail)
			{
				for (size_t s = 0; s < mlBuild.LodMeshes.size(); ++s)
					delete mlBuild.LodMeshes[s].MeshGeom;
				if (!checks.ok())
				{
					out.Kind = SNodeShape::KindRefused;
					out.Refusal = ofNode + checks.problem();
					return;
				}
				nodeShapeNotBuilt(b, "mrm-numbers", name, mrmProblem);
				return;
			}
			base.DefaultScale = lod0Scale;
			base.DefaultRotQuat = lod0RotQuat;
			base.DefaultPos = lod0Pos;
			base.CollisionMeshGeneration = lod0CollisionMeshGeneration;
			CMeshMultiLod *ml = new CMeshMultiLod;
			ml->build(mlBuild);
			materialRemap.resize(numMaterials);
			for (uint m = 0; m < numMaterials; ++m)
				materialRemap[m] = (sint)m;
			meshBase = ml;
			for (size_t s = 0; s < slotNodes.size(); ++s)
			{
				out.Levels.push_back((uint)slotNodes[s]);
				out.LevelLods.push_back(slotLods[s]);
			}
		}
		catch (const std::exception &e)
		{
			// (the build cannot be made: what the engine throws, an allocation it cannot have included)
			nodeNotBuilt(b, "build", name, e.what());
			return;
		}
	}
	else
	{
		bool wantMrm = extras->getBool("nel_lod_mrm", false);

		const CJsonValue *jmesh = node->get("mesh");
		const CJsonValue *mesh = jmesh ? meshes->at((size_t)jmesh->asInt()) : NULL;
		if (!mesh)
		{
			b.Stats.skip("no-mesh");
			return;
		}
		const std::string meshPlace = jsonPlace("meshes", (size_t)jmesh->asInt());
		{
			const std::string problem = vertexProgramLayoutProblem(extras, carriesProps, layout);
			if (!problem.empty())
			{
				nodeNotBuilt(b, "layout", name, problem);
				return;
			}
		}

		std::vector<CMesh::CMeshBuild *> bsList;
		try
		{
			CMeshBase::CMeshBaseBuild bbm;
			CMesh::CMeshBuild mb;
			// MRM morph targets (nel_bs_* streams — the direct route's buildBSList output)
			if (!reconstructBaseBuild(doc, *node, nodePlace, mesh, meshPlace, bbm, matNames, checks, &baseFileMaterials, b.Materials)
			    || !reconstructMeshBuild(doc, *mesh, meshPlace, mb, checks)
			    || (wantMrm && !reconstructBsList(doc, *mesh->get("extras"), jsonPlace(meshPlace, "extras"), mb, bbm.BSNames.size(), bsList, checks)))
			{
				for (size_t k = 0; k < bsList.size(); ++k)
					delete bsList[k];
				out.Kind = SNodeShape::KindRefused;
				out.Refusal = ofNode + checks.problem();
				return;
			}
			mb.MeshVertexProgram = nodeVertexProgramOf(settings, b.Lines, *node, carriesProps, materialsTakeVertexProgram(bbm.Materials, 0, bbm.Materials.size()));

			// Replay the shape build — the shared NLGLTF::buildMeshShape the direct route's
			// buildShapeForNode mesh path calls too (identical inputs through identical code).
			CMRMParameters parameters;
			if (wantMrm)
			{
				// (numbers of an MRM its build does not take: no shape, as the build of the .max file)
				const std::string problem = mrmNumbersProblem(*extras, nodePlace, carriesProps, parameters);
				if (!problem.empty())
				{
					for (size_t k = 0; k < bsList.size(); ++k)
						delete bsList[k];
					nodeShapeNotBuilt(b, "mrm-numbers", name, problem);
					return;
				}
			}
			std::string skipReason;
			meshBase = buildMeshShape(bbm, mb, bsList, wantMrm, parameters, materialRemap,
			    &skipReason);
			for (size_t k = 0; k < bsList.size(); ++k)
				delete bsList[k];
			bsList.clear();
			if (!meshBase)
			{
				b.Stats.skip(skipReason.empty() ? "build" : skipReason);
				return;
			}
		}
		catch (const std::exception &e)
		{
			// (the build cannot be made: what the engine throws, an allocation it cannot have included)
			for (size_t k = 0; k < bsList.size(); ++k)
				delete bsList[k];
			nodeNotBuilt(b, "build", name, e.what());
			return;
		}
	}

	if (nodeBool(*extras, carriesProps, NLSCENEPROPS::AnimatedMaterials, "nel_animated_materials", false))
	{
		for (uint i = 0; i < matNames.size(); ++i)
		{
			sint dstMatId = i < materialRemap.size() ? materialRemap[i] : (sint)i;
			if (dstMatId < 0)
				continue;
			// (an animated material is found by its name: CMeshBase::setAnimatedMaterial takes no material without one)
			if (matNames[i].empty())
			{
				delete meshBase;
				out.Kind = SNodeShape::KindRefused;
				out.Refusal = ofNode + NLMISC::toString("its material %u has no name, and the node animates its materials (nel_animated_materials, or the "
				                                        "property animation.materials): each of its materials has a name",
				                  i);
				return;
			}
			meshBase->setAnimatedMaterial((uint)dstMatId, matNames[i]);
		}
	}
	if (nodeBool(*extras, carriesProps, NLSCENEPROPS::AutomaticAnimation, "nel_auto_anim", false))
		meshBase->setAutoAnim(true);
	if (lodCount == 0) // a multi-lod shape keeps the dist max its build takes from the last lod
		meshBase->setDistMax(nodeFloat(*extras, carriesProps, NLSCENEPROPS::LodDistMax, "nel_lod_dist_max", 1000.0));

	// the material of the file of each material of the shape
	out.FileMaterials.assign(meshBase->getNbMaterial(), -1);
	for (size_t i = 0; i < baseFileMaterials.size(); ++i)
	{
		const sint to = i < materialRemap.size() ? materialRemap[i] : (sint)i;
		if (to >= 0 && (uint)to < out.FileMaterials.size())
			out.FileMaterials[to] = baseFileMaterials[i];
	}
	out.Kind = SNodeShape::KindMesh;
	out.MeshBase = meshBase;
}

} // anonymous namespace

void checkNelGltfBytes(const std::string &filePath, const std::string &bytes, SNelGltfCheck &check, const IMeshUtilsFileAccess *access)
{
	check = SNelGltfCheck();
	const std::string ext = NLMISC::toLowerAscii(CFile::getExtension(filePath));
	if (ext != "gltf" && ext != "glb")
		return;
	// The mark, by the JSON alone, found as the import of another tool's model finds it, and in a .glb by the text of its
	// first chunk whatever else the container holds (a header that does not give the length of the file, padding that is
	// not spaces): the rules of the container are those of the route a marked file takes, and are told as its problem
	std::string json, why;
	CJsonValue root;
	bool parsed = NLGLTF::gltfJsonText(bytes, json, why) && root.parse(json, &why);
	if (!parsed && NLGLTF::isGlbBytes(bytes) && bytes.size() >= 20)
	{
		const uint32 length = (uint32)(uint8)bytes[12] | ((uint32)(uint8)bytes[13] << 8) | ((uint32)(uint8)bytes[14] << 16) | ((uint32)(uint8)bytes[15] << 24);
		std::string chunk = bytes.compare(16, 4, "JSON") == 0 && length <= bytes.size() - 20 ? bytes.substr(20, length) : std::string();
		while (!chunk.empty() && (chunk[chunk.size() - 1] == ' ' || chunk[chunk.size() - 1] == '\0'))
			chunk.erase(chunk.size() - 1);
		parsed = !chunk.empty() && root.parse(chunk);
	}
	if (!parsed)
	{
		// (the reason may quote the text of the file: printable, on one line)
		check.Mark = NelGltfUnknown;
		check.Problem = printableName(why);
		return;
	}
	const CJsonValue *asset = root.isObject() ? root.get("asset") : NULL;
	const CJsonValue *extras = asset && asset->isObject() ? asset->get("extras") : NULL;
	if (!extras || !extras->isObject() || !extras->get("nel_source"))
		return;
	check.Mark = NelGltfMarked;
	const bool binary = NLGLTF::isGlbBytes(bytes);
	if (binary && ext == "gltf")
		check.NameMismatch = "it is a binary glTF (a .glb) named .gltf: it is read as the .glb it is. Rename it to .glb";
	else if (!binary && ext == "glb")
		check.NameMismatch = "it is a glTF text named .glb: it is read as the .gltf it is, with the buffers it names. Rename it to .gltf";
	SGltfDoc doc;
	doc.Path = filePath;
	doc.Access = access;
	doc.read(bytes, false, &check.Problem);
	check.Warnings = doc.Warnings;
}

void checkNelGltfFile(const std::string &filePath, SNelGltfCheck &check)
{
	check = SNelGltfCheck();
	const std::string ext = NLMISC::toLowerAscii(CFile::getExtension(filePath));
	if (ext != "gltf" && ext != "glb")
		return;
	std::string bytes;
	uint64 size = 0;
	try
	{
		if (!readFileBytes(filePath, bytes, &size))
		{
			check.Mark = NelGltfUnknown;
			check.Problem = "the file cannot be opened for reading";
			return;
		}
	}
	catch (const std::bad_alloc &)
	{
		check.Mark = NelGltfUnknown;
		check.Problem = toString("its %" NL_I64 "u bytes cannot be held in memory", size);
		return;
	}
	checkNelGltfBytes(filePath, bytes, check);
}

bool isNelGltfFile(const std::string &filePath)
{
	SNelGltfCheck check;
	checkNelGltfFile(filePath, check);
	return check.Mark == NelGltfMarked;
}

uint32 nelGltfKeptOutputs(const NLGLTF::CJsonValue &root)
{
	const CJsonValue *asset = root.get("asset");
	const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
	uint32 mask = 0;
	for (size_t k = 0; assetExtras && assetExtras->isObject() && k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		if (assetExtras->get(s_Kept[k].Key))
			mask |= s_Kept[k].Kind;
	return mask;
}

uint32 nelGltfKeptOutputsChangedBy(const NLGLTF::CJsonValue &root, NLSCENEPROPS::TNodeProp prop)
{
	uint32 mask = NLSCENEPROPS::nodePropKeptOutputs(prop) & nelGltfKeptOutputs(root);
	// The zones of a ligo brick (zoneligos/<name>.ligozone): the brick flow of the zone process takes the patch of the
	// file whether it is flagged not to export or not
	if (prop == NLSCENEPROPS::DontExport && (mask & NLSCENEPROPS::KeptZones))
	{
		const CJsonValue *asset = root.get("asset");
		const CJsonValue *assetExtras = asset ? asset->get("extras") : NULL;
		const CJsonValue *zones = assetExtras ? assetExtras->get("nel_zones") : NULL;
		for (size_t i = 0; zones && zones->isArray() && i < zones->size(); ++i)
			if (zones->at(i)->getString("name", "").compare(0, 10, "zoneligos/") == 0)
				mask &= ~(uint32)NLSCENEPROPS::KeptZones;
	}
	return mask;
}

void nelGltfLodMasters(const NLGLTF::CJsonValue &root, std::vector<std::vector<uint> > &masters)
{
	const CJsonValue *nodes = root.get("nodes");
	const size_t count = nodes && nodes->isArray() ? nodes->size() : 0;
	masters.assign(count, std::vector<uint>());
	// the nodes by the name of the scene in lower case, as the export finds a level: the last node of a name, and how many
	// have it
	std::map<std::string, size_t> byLowerName;
	std::map<std::string, uint> ofLowerName;
	for (size_t ni = 0; ni < count; ++ni)
	{
		const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
		const std::string own = nodes->at(ni)->getString("name", "");
		const std::string lower = NLMISC::toLowerAscii(nodeExtras ? nodeExtras->getString("nel_name", own) : own);
		byLowerName[lower] = ni;
		++ofLowerName[lower];
	}
	for (size_t ni = 0; ni < count; ++ni)
	{
		const CJsonValue *extras = nodes->at(ni)->get("extras");
		if (!extras || !extras->get("nel_shape_name") || isWholeShape(*extras))
			continue;
		std::vector<size_t> levels;
		bool ambiguous = false;
		const uint lodCount = (uint)extras->getInt("nel_lod_count", 0);
		for (uint l = 0; l < lodCount && l < 10 && !ambiguous; ++l)
		{
			const std::string name = extras->getString(NLMISC::toString("nel_lod_name_%u", l).c_str(), "");
			const std::string lower = NLMISC::toLowerAscii(name);
			std::map<std::string, size_t>::const_iterator it = name.empty() ? byLowerName.end() : byLowerName.find(lower);
			if (it == byLowerName.end())
				continue;
			// (a name several nodes have: the export builds no shape of the list)
			ambiguous = ofLowerName[lower] > 1;
			levels.push_back(it->second);
		}
		for (size_t l = 0; l < levels.size() && !ambiguous; ++l)
			if (std::find(masters[levels[l]].begin(), masters[levels[l]].end(), (uint)ni) == masters[levels[l]].end())
				masters[levels[l]].push_back((uint)ni);
	}
}

void nelGltfKeptOutputWords(uint32 mask, std::vector<std::string> &words)
{
	words.clear();
	for (size_t k = 0; k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		if (mask & s_Kept[k].Kind)
			words.push_back(s_Kept[k].What);
}

bool nelGltfHoldsWholeShape(const NLGLTF::CJsonValue &nodeExtras)
{
	return isWholeShape(nodeExtras);
}

int exportNelGltfScene(const CMeshUtilsSettings &settings)
{
	SGltfDoc doc;
	std::string err;
	const bool loaded = doc.load(settings.SourceFilePath, &err);
	for (size_t i = 0; i < doc.Warnings.size(); ++i)
		fprintf(stderr, "WARNING: %s: %s\n", settings.SourceFilePath.c_str(), doc.Warnings[i].c_str());
	if (!loaded)
	{
		fprintf(stderr, "ERROR: %s: %s\n", settings.SourceFilePath.c_str(), err.c_str());
		return EXIT_FAILURE;
	}

	// The values of the file, each checked where it is read: the first that fails refuses the file, with its place, its
	// value and its limit, and none of its outputs takes its place (they are written to temporary files until the whole
	// file is read: COutputs)
	CJsonChecks checks;
	std::string refusal;
	COutputs outputs;

	// The members the export reads more than once, checked once
	const CJsonValue *nodes = NULL;
	const CJsonValue *meshes = NULL;
	const CJsonValue *assetExtras = NULL;
	int layout = 1;
	checkFileMembers(doc, checks, nodes, meshes, assetExtras, layout);
	if (!checks.ok())
	{
		fprintf(stderr, "ERROR: %s: %s\n", settings.SourceFilePath.c_str(), refusalOf(checks.problem()).c_str());
		return EXIT_FAILURE;
	}

	std::string outDir = CPath::standardizePath(settings.DestinationDirectoryPath, true);
	std::string coarseDir = settings.ShapeCoarseDirectoryPath.empty() ? outDir
		: CPath::standardizePath(settings.ShapeCoarseDirectoryPath, true);
	CFile::createDirectoryTree(outDir);
	if (coarseDir != outDir)
		CFile::createDirectoryTree(coarseDir);

	SStats stats;
	int ret = EXIT_SUCCESS;
	// A property that names a node by a name several nodes have: a mistake in the file, said once for the scene,
	// as the export of the .max file says it. The shape that follows such a reference is not built (below).
	// (The pivot of a radial normal group is none: the mesh the converter carried has the normals of the pivot it took,
	// the nearest of the nodes of the name, and said so.)
	if (nodes)
	{
		std::vector<std::string> mistakes;
		NLGLTF::ambiguousNodeReferences(*nodes, mistakes);
		for (size_t i = 0; i < mistakes.size(); ++i)
			fprintf(stderr, "%s\n", printableName(mistakes[i]).c_str());
	}
	// The layout of the NeL data (the converter writes it into the asset; a file without it is of the first)
	{
		if (layout > NLGLTF::NelDataLayout)
		{
			fprintf(stderr, "ERROR: %s: the file has the layout %d of the NeL data, and this build reads up to the layout %d: it is written by a newer "
			                "converter than this tool. Nothing of it is written\n",
			    settings.SourceFilePath.c_str(), layout, NLGLTF::NelDataLayout);
			return EXIT_FAILURE;
		}
		// (a file from before the placement of the maps went into its texture coordinates is built as it is)
		if (!NLGLTF::unplacedTexCoordsNote(layout).empty())
			fprintf(stderr, "WARNING: %s: the file %s\n", settings.SourceFilePath.c_str(), NLGLTF::unplacedTexCoordsNote(layout).c_str());
	}

	// A file whose nodes carry the NeL properties they store (layout 3 of the NeL data): the properties
	// are what this build reads, as the exporters read them from the .max file, so that a switch set in the glTF
	// does what it does there. What the file holds only as it was built at the conversion follows no change: a
	// node keeps its properties as they were then (nel_props_converted), and where one differs now
	//   - an output the file carries as bytes (instance groups, collision, animation, ...) is not written when a
	//     changed property may change it (nodePropKeptOutputs): an error per such kind the file has, with the change;
	//   - the shape of a node is built only when every change of the node that the shape process reads at all
	//     (nodePropReadByShapeProcess) is of a property this build reads from the node (nodePropBuiltFromGltf): an
	//     error of the node else.
	bool carriesProps = false;
	uint32 staleOutputs = 0;
	std::vector<std::vector<NLSCENEPROPS::TNodeProp> > changedOfNode(nodes ? nodes->size() : 0);
	{
		carriesProps = layout >= 3;
		// A file of the layout before carries the properties of its nodes already, and its build inputs alone are
		// what this build and the editor's import read of it: said once, so that an edit of them is not expected to count
		if (!carriesProps)
		{
			uint withProps = 0;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
				withProps += nodeExtras && nodeExtras->get(NLGLTF::NodePropsMember) ? 1 : 0;
			}
			if (withProps)
				fprintf(stderr, "WARNING: %s: the file has the layout %d of the NeL data: the NeL properties of its nodes (nel_props, on %u nodes) are "
				                "not read from it, and a change of them changes nothing. Convert the .max file again for a file whose "
				                "properties count\n",
				    settings.SourceFilePath.c_str(), layout, withProps);
		}
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
			changedNodeProps(nodes->at(ni)->get("extras"), changedOfNode[ni]);
		const SKept *const kept = s_Kept;
		// (the nodes that are a child of another: the others are at the top of the scene; the children are indices of
		// the nodes, checkNodes)
		std::vector<bool> childNode(nodes ? nodes->size() : 0, false);
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
		{
			const CJsonValue *children = nodes->at(ni)->get("children");
			for (size_t c = 0; children && c < children->size(); ++c)
				childNode[(size_t)children->at(c)->asInt()] = true;
		}
		// The nodes with LightMap materials: a receiver of the lightmap scene, each, once it gives a shape. A file
		// that has such nodes and no lightmap scene is one where none of them gave a shape at the conversion (or
		// that was converted without lighting): a change of a property this build reads from the node may make one
		// build that did not (the numbers of an MRM the builder did not take), the node itself or the multi-LOD
		// shape it is a level of, and the scene of the .max file then has a receiver.
		uint lightmapNodes = 0;
		for (size_t ni = 0; carriesProps && nodes && ni < nodes->size(); ++ni)
		{
			const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
			lightmapNodes += nodeExtras && nodeExtras->getBool("nel_lightmap", false) ? 1 : 0;
		}
		// What a change of each row leaves out of the outputs the file holds (nelGltfKeptOutputsChangedBy: the zones of a
		// ligo brick, which the brick flow of the zone process writes whether its patch is flagged not to export or not,
		// stay; the editor says the same beside the row)
		std::vector<uint32> keptChangedBy(carriesProps ? (size_t)NLSCENEPROPS::NodePropCount : 0, 0);
		for (size_t p = 0; p < keptChangedBy.size(); ++p)
			keptChangedBy[p] = nelGltfKeptOutputsChangedBy(doc.Json, (NLSCENEPROPS::TNodeProp)p);
		for (size_t k = 0; carriesProps && k < sizeof(s_Kept) / sizeof(s_Kept[0]); ++k)
		{
			// (an output the caller does not ask for is not missed)
			if (kept[k].Kind == NLSCENEPROPS::KeptShapeAnimations && settings.ShapeAnimDirectoryPath.empty())
				continue;
			// the file has this kind: any change that may change it; it has none: a change that may give it one
			const bool has = assetExtras->get(kept[k].Key) != NULL;
			uint changes = 0;
			std::string first;
			bool firstByBuild = false;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				for (size_t c = 0; c < changedOfNode[ni].size(); ++c)
				{
					const NLSCENEPROPS::TNodeProp prop = changedOfNode[ni][c];
					const bool counts = has ? (keptChangedBy[prop] & kept[k].Kind) != 0
					                        : (NLSCENEPROPS::nodePropKeptOutputs(prop) & kept[k].Kind) != 0
					        && mayGiveKeptOutput(nodes->at(ni)->get("extras"), !childNode[ni], prop, kept[k].Kind);
					const bool byBuild = !counts && !has && kept[k].Kind == NLSCENEPROPS::KeptLightmapScene && lightmapNodes
					    && NLSCENEPROPS::nodePropBuiltFromGltf(prop);
					if (!counts && !byBuild)
						continue;
					if (!changes)
					{
						first = changedPropText(*nodes->at(ni), prop);
						firstByBuild = byBuild;
					}
					++changes;
				}
			}
			if (!changes)
				continue;
			staleOutputs |= kept[k].Kind;
			const std::string more = changes > 1 ? NLMISC::toString(" (%u such properties differ in all)", changes) : std::string();
			if (has)
				fprintf(stderr, "ERROR: %s: %s: not written. That data of this file was made from the .max file when it was converted, and %s%s. "
				                "A build from the glTF does not make it from the nodes yet: set the property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, first.c_str(), more.c_str());
			else if (firstByBuild)
				fprintf(stderr, "ERROR: %s: %s: this file holds none: none of its %u nodes with LightMap materials was a receiver of lightmaps "
				                "when the file was converted. And %s%s, which the build reads from the node: a shape that is built now where none "
				                "was then takes lightmaps, and a build from the glTF does not make the lightmap scene from the nodes yet: set the "
				                "property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, lightmapNodes, first.c_str(), more.c_str());
			else
				fprintf(stderr, "ERROR: %s: %s: this file holds none, and %s%s, which sets the node up for that data. Whether the scene then has "
				                "some is for the build of that data to tell, and a build from the glTF does not make it from the nodes yet: set the "
				                "property in the .max file and convert it again\n",
				    settings.SourceFilePath.c_str(), kept[k].What, first.c_str(), more.c_str());
			ret = EXIT_FAILURE;
		}
	}

	// Instance groups: the asset-level nel_igs blob list carries each CInstanceGroup's exact
	// serial stream (dual representation — the per-node nel_ig_name tags are the editable
	// view; rebuilding an edited ig from them is future work, the blob is authoritative).
	// Each of the outputs below is written as the file holds it, once its bytes read as their class does.
	{
		const CJsonValue *igs = assetExtras && !(staleOutputs & NLSCENEPROPS::KeptInstanceGroups) ? assetExtras->get("nel_igs") : NULL;
		std::string igDir = settings.IGDirectoryPath.empty() ? outDir
			: CPath::standardizePath(settings.IGDirectoryPath, true);
		for (size_t i = 0; checks.ok() && igs && i < igs->size(); ++i)
		{
			const CJsonValue *e = igs->at(i);
			std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (!entryBytes(*e, jsonPlace("asset.extras.nel_igs", i), bytes, checks))
				break;
			if (!usableOutputName(settings.SourceFilePath, name + ".ig", "instance group", name, ret))
				continue;
			if (!outputBytesRead(settings.SourceFilePath, "instance group", name, jsonPlace("asset.extras.nel_igs", i), ".ig", bytes, ret))
				continue;
			outputs.add(igDir + name + ".ig", bytes, stats.Igs, igDir + name + ".ig", ret);
		}
	}

	// Animation: the asset-level nel_anim blob carries the exact CAnimation serial stream the
	// anim process built (dual representation — sampled glTF channels are a later additive
	// interop tier; the blob is authoritative).
	{
		const CJsonValue *anim = assetExtras && !(staleOutputs & NLSCENEPROPS::KeptAnimation) ? assetExtras->get("nel_anim") : NULL;
		std::vector<uint8> bytes;
		if (anim && checks.ok() && entryBytes(*anim, "asset.extras.nel_anim", bytes, checks))
		{
			std::string name = anim->getString("name", "");
			if (usableOutputName(settings.SourceFilePath, name + ".anim", "animation", name, ret)
			    && outputBytesRead(settings.SourceFilePath, "animation", name, "asset.extras.nel_anim", ".anim", bytes, ret))
			{
				std::string animDir = settings.AnimDirectoryPath.empty() ? outDir
					: CPath::standardizePath(settings.AnimDirectoryPath, true);
				outputs.add(animDir + name + ".anim", bytes, stats.Anims, animDir + name + ".anim", ret);
			}
		}
	}

	// The default animations of the shapes (nel_shape_anims): one file per node flagged for automatic animation, named
	// after the node, as the shape process writes them. Written where the caller names their folder, as the shape
	// export writes them only with its animation folder.
	if (!settings.ShapeAnimDirectoryPath.empty() && checks.ok())
	{
		const CJsonValue *anims = assetExtras && !(staleOutputs & NLSCENEPROPS::KeptShapeAnimations) ? assetExtras->get("nel_shape_anims") : NULL;
		// A file of a layout before the third was written by a converter that carried no default animation, whatever
		// the scene has. Where its nodes say that the scene has some, they are missing from this export, which the
		// export of the .max file writes: said, as what else such a file lacks is said.
		if (!carriesProps && !(assetExtras && assetExtras->get("nel_shape_anims")))
		{
			uint flagged = 0;
			std::string first;
			for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
			{
				const CJsonValue *nodeExtras = nodes->at(ni)->get("extras");
				if (!nodeExtras
				    || (!nodeExtras->getBool("nel_auto_anim", false) && !NLSCENEPROPS::nodePropBool(NLGLTF::CGltfNodeProps(nodeExtras), NLSCENEPROPS::AutomaticAnimation)))
					continue;
				if (!flagged)
					first = printableName(nodes->at(ni)->getString("name", ""));
				++flagged;
			}
			if (flagged)
			{
				// (an output the file cannot give, as a kept output a change made stale: the shapes of these nodes
				// keep their automatic animation, and the export of the .max file writes the animations)
				fprintf(stderr, "ERROR: %s: the default animations of the objects: not written. The file has the layout %d of the NeL data, "
				                "written by a converter that did not carry them, and %u of its nodes are flagged for automatic animation (the "
				                "first: '%s'). Convert the .max file again for a file that holds them\n",
				    settings.SourceFilePath.c_str(), layout, flagged, first.c_str());
				ret = EXIT_FAILURE;
			}
		}
		const std::string animDir = CPath::standardizePath(settings.ShapeAnimDirectoryPath, true);
		for (size_t i = 0; checks.ok() && anims && i < anims->size(); ++i)
		{
			const CJsonValue *e = anims->at(i);
			const std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (!entryBytes(*e, jsonPlace("asset.extras.nel_shape_anims", i), bytes, checks))
				break;
			if (!usableOutputName(settings.SourceFilePath, name + ".anim", "default animation", name, ret))
				continue;
			// written only when the bytes hold the animation alone, as a reader of the file takes it, and the value of each of its
			// tracks an instance of the shape binds to a channel is of the type of that channel (the load of the material editor
			// reads and checks them so too)
			std::string why;
			CAnimation *animation = readNelGltfShapeAnimationBytes(bytes, why);
			if (!animation)
			{
				fprintf(stderr, "ERROR: %s: node '%s': its default animation (%s) does not read (%s): it is not written. Write the file again with the converter\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), jsonPlace("asset.extras.nel_shape_anims", i).c_str(),
				    printableName(why).c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			const bool playable = checkNelGltfShapeAnimationChannels(*animation, why);
			delete animation;
			if (!playable)
			{
				fprintf(stderr, "ERROR: %s: node '%s': its default animation (%s) is refused (%s): it is not written. Write the file again with the converter\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), jsonPlace("asset.extras.nel_shape_anims", i).c_str(),
				    printableName(why).c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			outputs.add(animDir + name + ".anim", bytes, stats.Anims, animDir + name + ".anim", ret);
		}
	}

	// Per-node process blob lists (full parity): nel_vegets -> <name>.veget, nel_clods ->
	// <name>.clod — exact bytes verbatim.
	{
		static const struct
		{
			const char *Key;
			const char *Ext;
			const char *What;
		} kLists[] = {
			{ "nel_vegets", ".veget", "vegetable" },
			{ "nel_clods", ".clod", "character LOD" },
			{ "nel_cmbs", ".cmb", "collision mesh" },
		};
		static const uint32 kListKinds[3] = { NLSCENEPROPS::KeptVegetables, NLSCENEPROPS::KeptCharacterLods, NLSCENEPROPS::KeptCollision };
		for (uint li = 0; assetExtras && checks.ok() && li < 3; ++li)
		{
			if (staleOutputs & kListKinds[li])
				continue;
			const CJsonValue *list = assetExtras->get(kLists[li].Key);
			for (size_t vi = 0; checks.ok() && list && vi < list->size(); ++vi)
			{
				const CJsonValue *entry = list->at(vi);
				std::string name = entry->getString("name", "");
				std::vector<uint8> bytes;
				if (!entryBytes(*entry, jsonPlace(jsonPlace("asset.extras", kLists[li].Key), vi), bytes, checks))
					break;
				if (!usableOutputName(settings.SourceFilePath, name + kLists[li].Ext, kLists[li].Key, name, ret))
					continue;
				if (!outputBytesRead(settings.SourceFilePath, kLists[li].What, name, jsonPlace(jsonPlace("asset.extras", kLists[li].Key), vi), kLists[li].Ext,
				        bytes, ret))
					continue;
				outputs.add(outDir + name + kLists[li].Ext, bytes, stats.Others, outDir + name + kLists[li].Ext, ret);
			}
		}
	}

	// Single-output process blobs (full parity): nel_swt -> <name>.swt, nel_pacs_prim ->
	// <name>.pacs_prim, nel_skel -> <name>.skel, nel_lmscene -> <name>.lmscene — the shared
	// whole-file flows' exact bytes, re-emitted verbatim. The lightmap scene is a file of the tools (the lightmapper reads
	// it), which no reader of the engine reads: it is written as the file holds it.
	{
		static const struct
		{
			const char *Key;
			const char *Ext;
			const char *What;
		} kSingles[] = {
			{ "nel_swt", ".swt", "skeleton weight template" },
			{ "nel_pacs_prim", ".pacs_prim", "PACS primitives" },
			{ "nel_skel", ".skel", "skeleton" },
			{ "nel_lmscene", ".lmscene", NULL },
		};
		static const uint32 kSingleKinds[4] = { NLSCENEPROPS::KeptSkeletonWeights, NLSCENEPROPS::KeptPacsPrimitives, NLSCENEPROPS::KeptSkeleton,
			NLSCENEPROPS::KeptLightmapScene };
		for (uint si = 0; assetExtras && checks.ok() && si < 4; ++si)
		{
			if (staleOutputs & kSingleKinds[si])
				continue;
			const CJsonValue *entry = assetExtras->get(kSingles[si].Key);
			if (!entry)
				continue;
			std::string name = entry->getString("name", "");
			std::vector<uint8> bytes;
			if (!entryBytes(*entry, jsonPlace("asset.extras", kSingles[si].Key), bytes, checks))
				break;
			if (!usableOutputName(settings.SourceFilePath, name + kSingles[si].Ext, kSingles[si].Key, name, ret))
				continue;
			if (kSingles[si].What
			    && !outputBytesRead(settings.SourceFilePath, kSingles[si].What, name, jsonPlace("asset.extras", kSingles[si].Key), kSingles[si].Ext, bytes, ret))
				continue;
			outputs.add(outDir + name + kSingles[si].Ext, bytes, stats.Others, outDir + name + kSingles[si].Ext, ret);
		}
	}

	// Ligo zones: the asset-level nel_zones blob list carries every file the zone process
	// produced (zones/*.zone + zoneligos/*.ligozone, names carry the subdir) — emitted
	// verbatim. The tessellated nel_proxy nodes are viewing meshes only and are naturally
	// ignored below (they carry no nel_shape).
	{
		const CJsonValue *zones = assetExtras && !(staleOutputs & NLSCENEPROPS::KeptZones) ? assetExtras->get("nel_zones") : NULL;
		std::string zoneDir = settings.ZoneDirectoryPath.empty() ? outDir
			: CPath::standardizePath(settings.ZoneDirectoryPath, true);
		for (size_t i = 0; checks.ok() && zones && i < zones->size(); ++i)
		{
			const CJsonValue *e = zones->at(i);
			std::string name = e->getString("name", "");
			std::vector<uint8> bytes;
			if (!entryBytes(*e, jsonPlace("asset.extras.nel_zones", i), bytes, checks))
				break;
			// the name holds the folder of its kind, as the zone tool writes them: zones/<name>.zone or
			// zoneligos/<name>.ligozone, and nothing else
			const std::string::size_type slash = name.find('/');
			const std::string folder = slash == std::string::npos ? std::string() : name.substr(0, slash);
			const std::string file = slash == std::string::npos ? name : name.substr(slash + 1);
			const std::string ext = toLowerAscii(CFile::getExtension(file));
			if (!((folder == "zones" && ext == "zone") || (folder == "zoneligos" && ext == "ligozone")))
			{
				fprintf(stderr, "ERROR: zone '%s': it is neither zones/<name>.zone nor zoneligos/<name>.ligozone\n", printableName(name).c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			if (!usableOutputName(settings.SourceFilePath, file, "zone", name, ret))
				continue;
			if (!outputBytesRead(settings.SourceFilePath, "zone", name, jsonPlace("asset.extras.nel_zones", i), "." + ext, bytes, ret))
				continue;
			outputs.add(zoneDir + name, bytes, stats.Zones, zoneDir + name, ret);
		}
	}
	if (!checks.ok())
		refusal = checks.problem();

	// The shapes of the nodes, each built by buildNodeShape (the build in memory, buildNelGltfShapes, builds them by it too).
	// (Its lookup of the nodes for the levels of a multi-LOD shape is by the name the node has in the scene, nel_name where the
	// file writes the node under another name, the case of the letters aside. A LOD list that names a name several nodes have
	// gives no shape, as in the build from the .max file (MAXSHAPE::buildNodeShape): which of them is meant is in neither file)
	SNodeShapes build(settings, doc, stats, ret);
	build.Nodes = nodes;
	build.Meshes = meshes;
	build.Layout = layout;
	build.CarriesProps = carriesProps;
	build.Checks = &checks;
	build.readNodes();
	for (size_t ni = 0; refusal.empty() && nodes && ni < nodes->size(); ++ni)
	{
		SNodeShape built;
		buildNodeShape(build, ni, false, built);
		const std::string &name = built.Name;
		switch (built.Kind)
		{
		case SNodeShape::KindNone:
			continue;
		case SNodeShape::KindRefused:
			refusal = built.Refusal;
			continue;
		case SNodeShape::KindBlob: {
			// written only when the bytes hold the shape alone, as a reader of the file takes it (the build in memory takes them by
			// the same check)
			NLMISC::CSmartPtr<IShape> held;
			std::string why;
			if (!readNelGltfShapeBytes(built.Blob, held, why))
			{
				stats.skip("shape-bytes");
				fprintf(stderr, "ERROR: %s: node '%s': the shape it holds as the bytes of its file (%s) does not read (%s): it is not written. Write the file "
				                "again with the converter\n",
				    settings.SourceFilePath.c_str(), printableName(name).c_str(), jsonPlace(jsonPlace("nodes", ni), "extras.nel_shape_blob").c_str(),
				    printableName(why).c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			outputs.add(outDir + built.ShapeName + ".shape", built.Blob, stats.Exported, outDir + built.ShapeName + ".shape", ret);
			continue;
		}
		case SNodeShape::KindSpecial: {
			// (serialized with the direct exporter's patches)
			std::string cerr;
			std::vector<uint8> blob;
			bool serialized = false;
			try
			{
				serialized = shapeToExportFileBytes(built.Special, blob, &cerr) && !blob.empty();
			}
			catch (const std::exception &e)
			{
				// (what the engine throws, an allocation it cannot have included)
				delete built.Special;
				nodeNotBuilt(build, "build", name, e.what());
				continue;
			}
			delete built.Special;
			if (!serialized)
			{
				fprintf(stderr, "ERROR: structural %s rebuild failed for '%s': %s\n", built.ShapeClass.c_str(), printableName(name).c_str(), cerr.c_str());
				ret = EXIT_FAILURE;
				continue;
			}
			outputs.add(outDir + built.ShapeName + ".shape", blob, stats.Exported, outDir + built.ShapeName + ".shape", ret);
			continue;
		}
		case SNodeShape::KindMesh:
			break;
		}
		CMeshBase *meshBase = built.MeshBase;

		std::string outPath = (built.Coarse ? coarseDir : outDir)
		    + built.ShapeName + ".shape";
		std::vector<uint8> bytes;
		bool serialized = false;
		try
		{
			serialized = shapeToExportFileBytes(meshBase, bytes, &err);
		}
		catch (const std::exception &e)
		{
			// (what the engine throws, an allocation it cannot have included)
			delete meshBase;
			nodeNotBuilt(build, "build", name, e.what());
			continue;
		}
		if (!serialized)
		{
			fprintf(stderr, "ERROR: gltf-import '%s': %s\n", printableName(name).c_str(), err.c_str());
			ret = EXIT_FAILURE;
		}
		else
			outputs.add(outPath, bytes, stats.Exported, "gltf-import '" + printableName(name) + "'", ret);
		delete meshBase;
	}

	// A value that failed a check: the file is refused, and none of its outputs takes its place (the temporary files of
	// those made are deleted)
	if (!refusal.empty())
	{
		fprintf(stderr, "ERROR: %s: %s\n", settings.SourceFilePath.c_str(), refusalOf(refusal).c_str());
		return EXIT_FAILURE;
	}

	// The outputs take their places
	outputs.commit(ret);

	printf("GLTF-IMPORT %s (%u shapes, %u igs, %u anims, %u zones, %u others, %u skipped)\n", settings.SourceFilePath.c_str(),
	       stats.Exported, stats.Igs, stats.Anims, stats.Zones, stats.Others, stats.Skipped);
	for (std::map<std::string, uint>::iterator it = stats.SkipReasons.begin(); it != stats.SkipReasons.end(); ++it)
		printf("SKIPCLASS %s %u\n", it->first.c_str(), it->second);
	return ret;
}

bool readNelGltfShapeBytes(const std::vector<uint8> &bytes, NLMISC::CSmartPtr<IShape> &shape, std::string &why)
{
	shape = NULL;
	why.clear();
	try
	{
		// the classes of the shapes and of what they hold
		registerSerial3d();
		NLMISC::CMemStream stream(true);
		stream.fill(bytes.empty() ? NULL : &bytes[0], (uint32)bytes.size());
		CShapeStream read;
		read.serial(stream);
		NLMISC::CSmartPtr<IShape> held = read.getShapePointer();
		if ((uint32)stream.getPos() != (uint32)bytes.size())
		{
			why = NLMISC::toString("%u bytes follow the shape", (uint)(bytes.size() - (uint32)stream.getPos()));
			return false;
		}
		shape = held;
		return true;
	}
	catch (const std::bad_alloc &)
	{
		why = "it asks for more memory than there is";
	}
	catch (const NLMISC::Exception &e)
	{
		// (a stream error, a class of shape not registered)
		why = e.what();
	}
	return false;
}

CAnimation *readNelGltfShapeAnimationBytes(const std::vector<uint8> &bytes, std::string &why)
{
	why.clear();
	CAnimation *animation = NULL;
	try
	{
		// the classes of the tracks
		registerSerial3d();
		animation = new CAnimation();
		NLMISC::CMemStream stream(true);
		stream.fill(bytes.empty() ? NULL : &bytes[0], (uint32)bytes.size());
		animation->serial(stream);
		if ((uint32)stream.getPos() != (uint32)bytes.size())
			why = NLMISC::toString("%u bytes follow the animation", (uint)(bytes.size() - (uint32)stream.getPos()));
	}
	catch (const std::bad_alloc &)
	{
		why = "it asks for more memory than there is";
	}
	catch (const NLMISC::Exception &e)
	{
		// (a stream error, among them a track that is no object, one read twice or a name of a track that names none; a class of
		// track not registered)
		why = e.what();
	}
	if (why.empty())
		return animation;
	delete animation;
	return NULL;
}

namespace {

// The transform of an instance as an animatable: the values of its channels, by their names (no track of its own)
class CTransformValues : public ITransformable
{
public:
	virtual ITrack *getDefaultTrack(uint valueId) NL_OVERRIDE
	{
		(void)valueId;
		return NULL;
	}
	virtual void registerToChannelMixer(CChannelMixer *mixer, const std::string &prefix) NL_OVERRIDE
	{
		(void)mixer;
		(void)prefix;
	}
};

// The type of the value of each channel an instance of a shape binds its default animation to (registerToChannelMixer of the
// instance), by the name of the channel: those of the transform ("pos", "rotquat"...); of an animated material, which the
// instance names "<material>.<value>"; of a morph target, "<target>MorphFactor"
class CShapeAnimationChannels
{
public:
	CShapeAnimationChannels()
	{
		CTransformValues transform;
		for (uint id = ITransformable::OwnerBit + 1; id < ITransformable::AnimValueLast; ++id)
			m_Transform[transform.getValueName(id)] = &typeid(*transform.getValue(id));
		CMaterialBase base;
		CAnimatedMaterial material(&base);
		for (uint id = CAnimatedMaterial::OwnerBit + 1; id < CAnimatedMaterial::AnimValueLast; ++id)
			m_Material[material.getValueName(id)] = &typeid(*material.getValue(id));
		CMorphBase morphBase;
		CAnimatedMorph morph(&morphBase);
		m_MorphSuffix = morph.getValueName(CAnimatedMorph::FactorValue);
		m_Morph = &typeid(*morph.getValue(CAnimatedMorph::FactorValue));
	}

	// The type of the channel of the name; NULL for a name of none of them
	const std::type_info *typeOf(const std::string &name) const
	{
		std::map<std::string, const std::type_info *>::const_iterator it = m_Transform.find(name);
		if (it != m_Transform.end())
			return it->second;
		if (name.size() > m_MorphSuffix.size() && name.compare(name.size() - m_MorphSuffix.size(), m_MorphSuffix.size(), m_MorphSuffix) == 0)
			return m_Morph;
		const std::string::size_type dot = name.rfind('.');
		if (dot != std::string::npos && (it = m_Material.find(name.substr(dot + 1))) != m_Material.end())
			return it->second;
		return NULL;
	}

private:
	std::map<std::string, const std::type_info *> m_Transform, m_Material;
	std::string m_MorphSuffix;
	const std::type_info *m_Morph;
};

} // namespace

bool checkNelGltfShapeAnimationChannels(CAnimation &animation, std::string &why)
{
	why.clear();
	// (made once: the loads of the material editor run in threads of their own)
	static const CShapeAnimationChannels s_Channels;
	std::set<std::string> names;
	animation.getTrackNames(names);
	for (std::set<std::string>::const_iterator it = names.begin(); it != names.end(); ++it)
	{
		const std::type_info *channel = s_Channels.typeOf(*it);
		if (!channel)
			continue;
		ITrack *track = animation.getTrack(animation.getIdTrackByName(*it));
		CAnimatedValueBlock block;
		const IAnimatedValue &value = track->eval(track->getBeginTime(), block);
		if (typeid(value) != *channel)
		{
			why = NLMISC::toString("its track '%s' gives a value of another type than the channel of its name", it->c_str());
			return false;
		}
	}
	return true;
}

namespace {

// The bytes of an output read by the serial of its class from a stream of them alone: the object and nothing after it
template <class T>
void readOutputObject(const std::vector<uint8> &bytes, const char *what, std::string &why)
{
	NLMISC::CMemStream stream(true);
	stream.fill(bytes.empty() ? NULL : &bytes[0], (uint32)bytes.size());
	T object;
	object.serial(stream);
	if ((uint32)stream.getPos() != (uint32)bytes.size())
		why = NLMISC::toString("%u bytes follow the %s", (uint)(bytes.size() - (uint32)stream.getPos()), what);
}

// The same of an output its class writes as XML (CIXml, as the engine reads such a file: a text that does not parse is
// a stream error)
template <class T>
void readXmlOutputObject(const std::vector<uint8> &bytes, std::string &why)
{
	NLMISC::CMemStream stream(true);
	stream.fill(bytes.empty() ? NULL : &bytes[0], (uint32)bytes.size());
	NLMISC::CIXml xml;
	if (!xml.init(stream))
	{
		why = "its XML is not read";
		return;
	}
	T object;
	object.serial(xml);
}

} /* anonymous namespace */

bool readNelGltfOutputBytes(const std::string &extension, const std::vector<uint8> &bytes, std::string &why)
{
	why.clear();
	const std::string ext = toLowerAscii(extension);
	try
	{
		// the classes of what the outputs hold
		registerSerial3d();
		if (ext == ".ig")
			readOutputObject<CInstanceGroup>(bytes, "instance group", why);
		else if (ext == ".anim")
		{
			CAnimation *animation = readNelGltfShapeAnimationBytes(bytes, why);
			delete animation;
		}
		else if (ext == ".veget")
			readOutputObject<CVegetableShape>(bytes, "vegetable", why);
		else if (ext == ".clod")
			readOutputObject<CLodCharacterShapeBuild>(bytes, "character LOD", why);
		else if (ext == ".cmb")
			readOutputObject<NLPACS::CCollisionMeshBuild>(bytes, "collision mesh", why);
		else if (ext == ".swt")
			readOutputObject<CSkeletonWeight>(bytes, "skeleton weight template", why);
		else if (ext == ".zone")
			readOutputObject<CZone>(bytes, "zone", why);
		else if (ext == ".skel")
		{
			NLMISC::CSmartPtr<IShape> shape;
			if (readNelGltfShapeBytes(bytes, shape, why) && !dynamic_cast<CSkeletonShape *>(shape.getPtr()))
				why = "it holds a shape that is no skeleton";
		}
		else if (ext == ".pacs_prim")
			readXmlOutputObject<NLPACS::CPrimitiveBlock>(bytes, why);
		else if (ext == ".ligozone")
			readXmlOutputObject<NLLIGO::CZoneBankElement>(bytes, why);
		else
			why = "no reader of the engine reads a " + ext + " file";
	}
	catch (const std::bad_alloc &)
	{
		why = "it asks for more memory than there is";
	}
	catch (const NLMISC::Exception &e)
	{
		// (a stream error, among them XML that does not parse, whose message is followed by lines that show the place in the
		// text: its first line is kept; a class not registered)
		why = e.what();
		why = why.substr(0, why.find('\n'));
		while (!why.empty() && (why[why.size() - 1] == '\r' || why[why.size() - 1] == ' '))
			why.resize(why.size() - 1);
		if (why.empty())
			why = "a stream error";
	}
	return why.empty();
}

bool buildNelGltfShapes(const SNelGltfBuild &build, std::vector<SNelGltfShape> &shapes, std::vector<std::string> &lines, std::string &error)
{
	shapes.clear();
	lines.clear();
	error.clear();
	// (the messages name the file as the export names it)
	CMeshUtilsSettings settings;
	settings.SourceFilePath = build.Path;
	SGltfDoc doc;
	std::string err;
	bool loaded = false;
	if (build.Bytes)
	{
		doc.Path = build.Path;
		doc.Bytes = *build.Bytes;
		loaded = doc.read(doc.Bytes, true, &err);
	}
	else
	{
		loaded = doc.load(build.Path, &err);
	}
	for (size_t i = 0; i < doc.Warnings.size(); ++i)
		sayLine(&lines, "WARNING: %s: %s\n", settings.SourceFilePath.c_str(), doc.Warnings[i].c_str());
	if (!loaded)
	{
		error = err;
		return false;
	}
	// the checks of the export, which refuse the file whole
	CJsonChecks checks;
	const CJsonValue *nodes = NULL;
	const CJsonValue *meshes = NULL;
	const CJsonValue *assetExtras = NULL;
	int layout = 1;
	if (!checkFileMembers(doc, checks, nodes, meshes, assetExtras, layout))
	{
		error = refusalOf(checks.problem());
		return false;
	}
	if (layout > NLGLTF::NelDataLayout)
	{
		error = NLMISC::toString("the file has the layout %d of the NeL data, and this build reads up to the layout %d: it is written by a newer converter "
		                         "than this tool. Nothing of it is written",
		    layout, NLGLTF::NelDataLayout);
		return false;
	}
	SStats stats;
	int ret = EXIT_SUCCESS;
	SNodeShapes b(settings, doc, stats, ret);
	b.Nodes = nodes;
	b.Meshes = meshes;
	b.Layout = layout;
	b.CarriesProps = layout >= 3;
	b.Checks = &checks;
	b.Lines = &lines;
	b.Materials = build.Materials;
	b.readNodes();
	for (size_t ni = 0; nodes && ni < nodes->size(); ++ni)
	{
		SNodeShape built;
		buildNodeShape(b, ni, false, built);
		if (built.Kind == SNodeShape::KindNone && build.UnexportedShapes && built.Switch != NLSCENEPROPS::NodeGivesShape)
		{
			// A node its own switches keep out of the export, built for the view alone: the export does not read it, so what its
			// build says is no line of the export, and a value of it that fails a check refuses nothing
			CJsonChecks viewChecks;
			std::vector<std::string> viewLines;
			b.Checks = &viewChecks;
			b.Lines = &viewLines;
			buildNodeShape(b, ni, true, built);
			b.Checks = &checks;
			b.Lines = &lines;
			if (built.Kind == SNodeShape::KindRefused)
				continue;
		}
		if (built.Kind == SNodeShape::KindRefused)
		{
			shapes.clear();
			error = refusalOf(built.Refusal);
			return false;
		}
		if (built.Kind == SNodeShape::KindNone)
			continue;
		SNelGltfShape shape;
		shape.Node = (uint)ni;
		shape.ShapeName = built.ShapeName;
		shape.Switch = built.Switch;
		switch (built.Kind)
		{
		case SNodeShape::KindMesh:
			shape.Shape = built.MeshBase;
			shape.Materials = built.FileMaterials;
			shape.Levels = built.Levels;
			shape.LevelLods = built.LevelLods;
			break;
		case SNodeShape::KindSpecial:
			shape.Shape = built.Special;
			break;
		case SNodeShape::KindBlob:
			// (the bytes of the file of the shape, which the export writes when they read so, else not at all)
			readNelGltfShapeBytes(built.Blob, shape.Shape, shape.Unread);
			break;
		default:
			break;
		}
		shapes.push_back(shape);
	}
	return true;
}

/* end of file */
