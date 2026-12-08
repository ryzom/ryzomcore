/**
 * \file storage_bytes.h
 * \brief The bytes of chunks, for the classes that build the content of a new object.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * A new object of a scene is given to CSceneClassContainer::appendObject as the chunks a file
 * stores for it. These helpers write such chunks into a byte vector: little-endian values, and a
 * chunk as its header and its content. A header is the id and the size with the header, in one of
 * two widths: narrow, the size in 32 bits with the top bit set for a container (6 bytes), or wide,
 * a zero in those 32 bits and then the size in 64 bits with its top bit set for a container (14
 * bytes). A file stores the chunks of its objects in one of them (the files of the modelling program
 * of version 9 in the graphics repository: wide; the one of version 2010: narrow), and a new object
 * is built in the width of the file (CStorageContainer::chunksWere64Bit of an object of it).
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

#ifndef PIPELINE_STORAGE_BYTES_H
#define PIPELINE_STORAGE_BYTES_H
#include <nel/misc/types_nl.h>

// STL includes
#include <cstring>
#include <vector>

namespace PIPELINE {
namespace MAX {

inline void bytesPut16(std::vector<uint8> &out, uint16 v)
{
	out.push_back((uint8)(v & 0xff));
	out.push_back((uint8)(v >> 8));
}

inline void bytesPut32(std::vector<uint8> &out, uint32 v)
{
	for (uint i = 0; i < 4; ++i)
		out.push_back((uint8)((v >> (8 * i)) & 0xff));
}

inline void bytesPutFloat(std::vector<uint8> &out, float v)
{
	uint32 bits;
	memcpy(&bits, &v, 4);
	bytesPut32(out, bits);
}

/// The header of a chunk of this content size
inline void bytesPutHeader(std::vector<uint8> &out, uint16 id, size_t contentSize, bool container, bool wide)
{
	bytesPut16(out, id);
	if (wide)
	{
		bytesPut32(out, 0);
		bytesPut32(out, (uint32)(contentSize + 14));
		bytesPut32(out, container ? 0x80000000u : 0u);
	}
	else
	{
		bytesPut32(out, (uint32)(contentSize + 6) | (container ? 0x80000000u : 0u));
	}
}

/// A leaf chunk of this content
inline void bytesPutLeaf(std::vector<uint8> &out, uint16 id, const std::vector<uint8> &content, bool wide)
{
	bytesPutHeader(out, id, content.size(), false, wide);
	out.insert(out.end(), content.begin(), content.end());
}

/// A container chunk of this content (the chunks it holds)
inline void bytesPutContainer(std::vector<uint8> &out, uint16 id, const std::vector<uint8> &content, bool wide)
{
	bytesPutHeader(out, id, content.size(), true, wide);
	out.insert(out.end(), content.begin(), content.end());
}

/// A leaf chunk of one 32-bit value
inline void bytesPutLeaf32(std::vector<uint8> &out, uint16 id, uint32 v, bool wide)
{
	std::vector<uint8> content;
	bytesPut32(content, v);
	bytesPutLeaf(out, id, content, wide);
}

/// The chunks every object that holds references stores after its reference chunk in a file of the scene
/// version 0x200e (the modelling program of version 9): 0x2045, a zero, and 0x2047 with the number of its
/// references twice, once with a zero mask (0x2048) and once with a mask of the references that are filled
/// (0x2049), then an empty 0x204a. \a filled has one entry per reference.
inline void bytesPutReferenceState(std::vector<uint8> &out, const std::vector<bool> &filled, bool wide)
{
	bytesPutLeaf32(out, 0x2045, 0, wide);
	const uint32 count = (uint32)filled.size();
	const uint32 words = count ? (count + 31) / 32 : 1;
	std::vector<uint8> none, mask;
	bytesPut32(none, count);
	bytesPut32(mask, count);
	for (uint32 w = 0; w < words; ++w)
	{
		uint32 bits = 0;
		for (uint32 b = 0; b < 32 && w * 32 + b < count; ++b)
			if (filled[w * 32 + b]) bits |= 1u << b;
		bytesPut32(none, 0);
		bytesPut32(mask, bits);
	}
	std::vector<uint8> a, b, state;
	bytesPutLeaf(a, 0x2700, none, wide);
	bytesPutLeaf(b, 0x2700, mask, wide);
	bytesPutContainer(state, 0x2048, a, wide);
	bytesPutContainer(state, 0x2049, b, wide);
	bytesPutLeaf(state, 0x204a, std::vector<uint8>(), wide);
	bytesPutContainer(out, 0x2047, state, wide);
}

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_STORAGE_BYTES_H */

/* end of file */
