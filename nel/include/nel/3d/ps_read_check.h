// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#ifndef NL_PS_READ_CHECK_H
#define NL_PS_READ_CHECK_H

#include "nel/misc/types_nl.h"
#include "nel/misc/common.h"
#include "nel/misc/mem_stream.h"
#include "nel/misc/stream.h"

#include <string>

namespace NL3D {

/**
 * The checks of what the classes of a particle system read from a stream. A stream that does not hold what a reader
 * expects (a damaged file) is a stream error, NLMISC::EStream, as for the other readers of a shape file: the program
 * refuses the file with the reason rather than ending at an assertion, and allocates nothing for a size the stream does
 * not hold. The assertions of the writing paths and of the running system stay.
 */

/// The number of elements a container of a particle system holds at most (CPSAttrib::resize, CPSLocated::resize).
const uint32 PSMaxReadElements = 1 << 16;

/// The segments of a ribbon or a tail at most: with the capacity of its located, the positions it keeps
/// (CPSRibbonBase::resize) stay fewer than 2^31.
const uint32 PSMaxReadRibbonSegments = 1 << 15;

/// The entries of the table of a gradient at most (CPSValueGradientFunc::setValues).
const uint32 PSMaxReadGradient = 1 << 20;

/// Throws NLMISC::EStream with the rule when a value read breaks it.
inline void checkPSRead(const NLMISC::IStream &f, bool ok, const char *rule)
{
	if (!ok)
		throw NLMISC::EStream(f, std::string("particle system: ") + rule);
}

/// Throws NLMISC::EStream when a value of an enum read is not one of the count values of its type: the switches of the
/// running system assert on another.
inline void checkPSReadEnum(const NLMISC::IStream &f, uint32 value, uint32 count, const char *what)
{
	if (value >= count)
		throw NLMISC::EStream(f, NLMISC::toString("particle system: %s %u, which is not one of the %u of its kind", what, value, count));
}

/// Throws NLMISC::EStream when a count read for what is limit or more, or when the stream holds fewer bytes after its
/// place than count elements of minBytes each: checked before the reader allocates them. A particle system is read from
/// the memory stream of its shape (CParticleSystemShape); of a stream of another kind only the limit is checked.
inline void checkPSReadCount(const NLMISC::IStream &f, uint32 count, uint32 limit, uint32 minBytes, const char *what)
{
	if (count >= limit)
		throw NLMISC::EStream(f, NLMISC::toString("particle system: %s: %u, more than %u", what, count, limit - 1));
	const NLMISC::CMemStream *memory = dynamic_cast<const NLMISC::CMemStream *>(&f);
	if (memory && memory->isReading())
	{
		const uint32 left = memory->length() - (uint32)memory->getPos();
		if ((uint64)count * minBytes > left)
			throw NLMISC::EStream(f, NLMISC::toString("particle system: %s: %u of %u bytes, and %u bytes are left", what, count, minBytes, left));
	}
}

/// Whether an object a reader took from a reference of the stream (serialPtr, serialPolyPtr) is one of the class it takes it
/// for: a damaged reference can name an object of another class that the stream read before.
template <class T>
bool isPSReadObjectOf(T *object)
{
	return object && dynamic_cast<T *>(static_cast<NLMISC::IStreamable *>(object)) == object;
}

/// Skips the bytes of a name the system does not keep (CParticleSystem::getSerializeIdentifierFlag): a length the stream
/// does not hold throws NLMISC::EStream.
inline void skipPSReadName(NLMISC::IStream &f)
{
	sint32 len;
	f.serial(len);
	if (len < 0 || !f.seek(len, NLMISC::IStream::current))
		throw NLMISC::EStream(f, NLMISC::toString("particle system: a name of %d bytes, which the stream does not hold", (int)len));
}

} // NL3D

#endif // NL_PS_READ_CHECK_H

/* End of ps_read_check.h */
