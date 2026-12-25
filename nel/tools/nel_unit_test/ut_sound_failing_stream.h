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

#ifndef UT_SOUND_FAILING_STREAM_H
#define UT_SOUND_FAILING_STREAM_H

#include <nel/misc/mem_stream.h>

// A file in memory that can no longer be read once a number of its bytes were read, as a file on a disc that is
// gone: every read after that throws.
class CUTFailingStream : public NLMISC::CMemStream
{
public:
	CUTFailingStream()
	    : NLMISC::CMemStream(true)
	    , BytesLeft(~0u)
	    , FailedReads(0)
	{
	}

	/// The bytes that can still be read
	uint32 BytesLeft;
	/// The reads that threw
	uint FailedReads;

	virtual void serialBuffer(uint8 *buf, uint len) NL_OVERRIDE
	{
		if (len > BytesLeft)
		{
			BytesLeft = 0;
			++FailedReads;
			throw NLMISC::EStream(*this, "the test stream cannot be read any longer");
		}
		BytesLeft -= len;
		NLMISC::CMemStream::serialBuffer(buf, len);
	}
};

#endif // UT_SOUND_FAILING_STREAM_H
