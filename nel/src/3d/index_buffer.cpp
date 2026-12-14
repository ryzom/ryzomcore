// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#include "std3d.h"

#include "nel/3d/index_buffer.h"
#include "nel/3d/driver.h"
#include "nel/misc/stream.h"
#include "nel/misc/fast_mem.h"

using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{

// --------------------------------------------------

bool CIndexBuffer::SerialOldPreferredMemory = false;

// ***************************************************************************

namespace /* anonymous */ {

/** True when the indices of an index buffer are to be read from the driver, and may be:
 * - The buffer is resident and has no local memory, so that its locks go to the driver.
 *   The copy of the index buffer itself (_NonResidentIndexes) is then not the one that
 *   is read and written, and it is freed for every usage but Immutable (see setLocation).
 * - The driver side is in RAM, which a lock for reading needs.
 * - The usage is not SmallStream or FullStream. Their indices are good for the frame
 *   they were written in, and a driver may give every lock of such a buffer new memory.
 * This is the condition that setLocation takes the indices back by.
 * False for a buffer that is not resident, which has its indices in its own copy.
 */
inline bool indexesAreInDriver(const CIndexBuffer &ib)
{
	return ib.isResident() && !ib.getKeepLocalMemory() && ib.getLocation() == CIndexBuffer::RAMResident
	    && ib.getBufferUsage() != CIndexBuffer::SmallStream && ib.getBufferUsage() != CIndexBuffer::FullStream;
}

} /* anonymous namespace */

// ***************************************************************************
// IIBDrvInfos
// ***************************************************************************

IIBDrvInfos::~IIBDrvInfos()
{
	_Driver->removeIBDrvInfoPtr(_DriverIterator);
}

// ***************************************************************************
// CIndexBuffer
// ***************************************************************************

CIndexBuffer::CIndexBuffer()
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/

	_Capacity = 0;
	_NbIndexes = 0;
	_InternalFlags = 0;
	_LockCounter = 0;
	_LockedBuffer = nullptr;
	_BufferUsage = CpuReadWrite;
	_Location = NotResident;
	_ResidentSize = 0;
	_KeepLocalMemory = false;
	_DirtyTracking = false;
	_Format = Indices32;
}

// ***************************************************************************

CIndexBuffer::CIndexBuffer(const CIndexBuffer &vb) : CRefCount()
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/
	_Capacity = 0;
	_NbIndexes = 0;
	_LockCounter = 0;
	_LockedBuffer = nullptr;
	_BufferUsage = CpuReadWrite;
	_Location = NotResident;
	_ResidentSize = 0;
	_KeepLocalMemory = false;
	_DirtyTracking = false;
	operator=(vb);
}

// ***************************************************************************
CIndexBuffer::CIndexBuffer(const char *name)
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/
	_Capacity = 0;
	_NbIndexes = 0;
	_InternalFlags = 0;
	_LockCounter = 0;
	_LockedBuffer = nullptr;
	_BufferUsage = CpuReadWrite;
	_Location = NotResident;
	_ResidentSize = 0;
	_KeepLocalMemory = false;
	_DirtyTracking = false;
	_Name = name;
}

// ***************************************************************************

CIndexBuffer::~CIndexBuffer()
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/

	// Single value
	if (DrvInfos)
		DrvInfos->IndexBufferPtr = nullptr;	// Tell the driver info to not restore memory when it will die

	// Must kill the drv mirror of this VB.
	DrvInfos.kill();
}

// ***************************************************************************

CIndexBuffer	&CIndexBuffer::operator=(const CIndexBuffer &vb)
{
	nlassertex (!isLocked(), ("The index buffer is locked."));
	// Single value
	_InternalFlags = vb._InternalFlags;
	_NbIndexes = vb._NbIndexes;
	_Capacity = vb._Capacity;
	if (indexesAreInDriver(vb))
	{
		// The source has its indices in the driver: they are read through a lock for reading,
		// from the first index on. The lock is taken over the capacity, which is what the
		// driver side was given (setLocation) and holds, and the capacity is copied: as from
		// a source that is not resident, and as setLocation takes the indices back.
		// A source that its user holds locked has the range of that lock, and no other can
		// be taken: the indices it has are copied, and what is behind them is zero.
		_NonResidentIndexes.clear();
		_NonResidentIndexes.resize(vb._Capacity * vb.getIndexNumBytes(), 0);
		const uint numIndexes = vb.isLocked() ? vb._NbIndexes : vb._Capacity;
		if (numIndexes)
		{
			CIndexBufferRead iba;
			if (vb.isLocked())
				vb.lock(iba);
			else
				vb.lock(iba, 0, vb._Capacity);
			memcpy(&(_NonResidentIndexes[0]), iba.getPtr(), numIndexes * vb.getIndexNumBytes());
		}
	}
	else
	{
		_NonResidentIndexes = vb._NonResidentIndexes;

		// A resident source that has neither a copy of its own nor indices that may be read
		// (it is in AGP or VRAM and not Immutable, or of a stream usage)
		if (vb.isResident() && !vb._KeepLocalMemory && vb._NbIndexes && vb._NonResidentIndexes.empty())
		{
			nlwarning("3D: the index buffer '%s' is copied without its indices: it is resident, and they are neither in a copy of its own nor in memory of the driver that may be read",
			    vb._Name.c_str());
		}
	}
	_BufferUsage = vb._BufferUsage;
	_KeepLocalMemory = vb._KeepLocalMemory;
	_DirtyTracking = false;
	_DirtyRanges.clear();
	_Format = vb._Format;

	// Set touch flags
	_InternalFlags |= TouchedAll;
	_Location = NotResident;
	_ResidentSize = 0;

	return *this;
}

// ***************************************************************************

void CIndexBuffer::setBufferUsage (TBufferUsage usage, bool keepLocalMemory)
{
	if ((_BufferUsage != usage) || (_KeepLocalMemory != keepLocalMemory))
	{
		_BufferUsage = usage;
		_KeepLocalMemory = keepLocalMemory;

		// Force non resident
		restoreNonResidentMemory();
	}
}

// ***************************************************************************

void CIndexBuffer::reserve(uint32 n)
{
	nlassert (!isLocked());
	if (_Capacity != n)
	{
		_Capacity= n;
		_NbIndexes=std::min (_NbIndexes,_Capacity);

		// Force non resident
		restoreNonResidentMemory();
	}
}

// ***************************************************************************

void CIndexBuffer::setNumIndexes(uint32 n)
{
	if(_Capacity<n)
	{
		reserve(n);
	}
	if(_NbIndexes != n)
	{
		_InternalFlags |= TouchedNumIndexes;
		_NbIndexes=n;
	}
}

// ***************************************************************************

void CIndexBuffer::setFormat(TFormat format)
{
	if (format == _Format) return;
	uint numIndexes = getNumIndexes();
	deleteAllIndexes();
	_Format = format;
	setNumIndexes(numIndexes);
}

// ***************************************************************************

void CIndexBuffer::deleteAllIndexes()
{
	if (_Capacity)
	{
		nlassert (!isLocked());
		// free memory.
		contReset(_NonResidentIndexes);
		_Capacity= 0;
		if(_NbIndexes!=0)
		{
			_NbIndexes=0;
			_InternalFlags |= TouchedNumIndexes;
		}

		// Force non resident
		restoreNonResidentMemory();

		// Delete driver info
		nlassert (DrvInfos == NULL);
	}
}

// ***************************************************************************

void CIndexBuffer::setLocation (TLocation newLocation)
{
	// Upload ?
	if (newLocation != NotResident)
	{
		// The driver must have setuped the driver info
		nlassert (DrvInfos);

		// Current size of the buffer
		const uint size = ((_BufferUsage==SmallStream)||(_BufferUsage==FullStream))?_NbIndexes:_Capacity;

		// The buffer must not be resident
		if (_Location != NotResident)
			setLocation (NotResident);

		// Copy the buffer content
		void *dest = DrvInfos->lock (0, size, false);
		nlassert (_NonResidentIndexes.size() / getIndexNumBytes() == _Capacity);	// Internal buffer must have the good size
		if (_Capacity != 0)
			memcpy (dest, &(_NonResidentIndexes[0]), size*getIndexNumBytes());
		DrvInfos->unlock(0, 0);

		// Reset the non resident container if not a static preferred memory and not put in RAM
		if ((_BufferUsage != Immutable) && (_Location != RAMResident) && !_KeepLocalMemory)
			contReset(_NonResidentIndexes);

		// Clear touched flags
		resetTouchFlags ();

		_Location =	newLocation;
		_ResidentSize = _Capacity;
	}
	else
	{
		// Resize the non resident buffer
		_NonResidentIndexes.resize (_Capacity * getIndexNumBytes());

		// If resident in RAM, backup the data in non resident memory
		if ((_Location == RAMResident) && (_BufferUsage != SmallStream) && (_BufferUsage != FullStream) && !_KeepLocalMemory)
		{
			// The driver must have setuped the driver info
			nlassert (DrvInfos);

			// Copy the old buffer data
			const void *src = DrvInfos->lock (0, _ResidentSize, true);
			uint size = std::min ((uint)(_Capacity*getIndexNumBytes()), (uint)(_ResidentSize*getIndexNumBytes()));
			if (size)
				memcpy (&(_NonResidentIndexes[0]), src, size);
			DrvInfos->unlock(0, 0);
		}

		_Location = NotResident;
		_ResidentSize = 0;

		// Touch the buffer
		_InternalFlags |= TouchedAll;
	}
}

// ***************************************************************************

void CIndexBuffer::restoreNonResidentMemory()
{
	setLocation (NotResident);

	_DirtyRanges.clear();
	_DirtyTracking = false;

	if (DrvInfos)
		DrvInfos->IndexBufferPtr = nullptr;	// Tell the driver info to not restore memory when it will die

	// Must kill the drv mirror of this VB.
	DrvInfos.kill();
}


// ***************************************************************************

void CIndexBuffer::invalidateRange(uint first, uint last)
{
	if (!_DirtyTracking || first >= last) return;
	uint indexBytes = getIndexNumBytes();
	CDirtyRange r;
	r.Begin = first * indexBytes;
	r.End = last * indexBytes;
	_DirtyRanges.push_back(r);
}

// ***************************************************************************
void CIndexBuffer::buildSerialVector(std::vector<uint32> &dest) const
{
	dest.resize(getNumIndexes());

	// The indices: the copy of this index buffer, or, when they are in the driver, what a
	// lock gives, from the first index on
	CIndexBufferRead iba;
	const void *indexes;
	if (indexesAreInDriver(*this))
	{
		if (!getNumIndexes())
			return;
		lock(iba);
		indexes = iba.getPtr();
	}
	else
	{
		// A resident buffer may have neither a copy of its own nor indices that may be read
		// (it is in AGP or VRAM and not Immutable, or of a stream usage): nothing to give
		nlassertex(!_NonResidentIndexes.empty() || !getNumIndexes(),
		    ("The index buffer '%s' has no indices to give: it is resident, and they are neither in a copy of its own nor in memory of the driver that may be read", _Name.c_str()));
		indexes = &_NonResidentIndexes[0];
	}

	if (_Format == Indices16)
	{
		const uint16 *src = (const uint16 *)indexes;
		// convert to 32 bits
		for(uint k = 0; k < getNumIndexes(); ++k)
		{
			dest[k] = *src ++;
		}
	}
	else
	{
		// direct copy
		memcpy(&dest[0], indexes, sizeof(uint32) * getNumIndexes());
	}
}

// ***************************************************************************
void CIndexBuffer::restoreFromSerialVector(const std::vector<uint32> &src)
{
	// for now, just convert to wanted format
	if (_Format == Indices16)
	{
		_NonResidentIndexes.resize(sizeof(uint16) * src.size());
		uint16 *dest = (uint16 *) &_NonResidentIndexes[0];
		for(uint k = 0; k < src.size(); ++k)
		{
			nlassert(src[k] <= 0xffff);
			*dest++ = (uint16) src[k];
		}
	}
	else
	{
		nlassert(_Format == Indices32);
		_NonResidentIndexes.resize(sizeof(uint32) * src.size());
		memcpy(&_NonResidentIndexes[0], &src[0], sizeof(uint32) * src.size());
	}
}

// ***************************************************************************
void CIndexBuffer::serial(NLMISC::IStream &f)
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/

	/** Version 3 : TBufferUsage replaces TPreferredMemory
	  * Version 2 : no more write only flags
	  * Version 1 : index buffer
	  * Version 0 : primitive block
	  */

	// (the switch chooses the version written; a reader takes every version of the class, whatever the switch)
	sint ver = f.serialVersion((SerialOldPreferredMemory && !f.isReading()) ? 2 : 3);

	// A resident index buffer that is read into leaves the driver first. At the end of
	// the read it would take back the indices that the driver has, over the ones read.
	if (f.isReading() && isResident())
		restoreNonResidentMemory();

	// Primitive block?
	if (ver < 1)
	{
		uint32 nb, capacity;
		std::vector<uint32>	indexes;

		// Skip lines
		f.serial(nb, capacity);
		f.serialCont(indexes);

		// Read tri
		// NB : for backward compatibility, indices are always saved in 32 bit format
		std::vector<uint32> nonResidentIndexes;
		if (!f.isReading())
		{
			buildSerialVector(nonResidentIndexes);
		}
		f.serial(nb, capacity);
		_NbIndexes = nb*3;
		_Capacity = capacity*3;
		f.serialCont(nonResidentIndexes);

		if (f.isReading())
		{
			restoreFromSerialVector(nonResidentIndexes);
		}

		// Skip quads
		f.serial(nb, capacity);
		f.serialCont(indexes);
	}

	// Index buffer?
	if (ver >= 1)
	{
		// NB : for backward compatibility, indices are always saved in 32 bit format
		std::vector<uint32> nonResidentIndexes;
		if (!f.isReading())
		{
			buildSerialVector(nonResidentIndexes);
		}
		f.serial(_NbIndexes, _Capacity);
		f.serialCont(nonResidentIndexes);

		if (ver >= 3)
		{
			// New TBufferUsage enum
			f.serialEnum(_BufferUsage);
		}
		else
		{
			// Version 1-2: old TPreferredMemory enum
			if (f.isReading())
			{
				sint32 oldPref;
				f.serial(oldPref);
				// Remap old enum values to new TBufferUsage
				switch (oldPref)
				{
				case 0: _BufferUsage = CpuReadWrite; break;  // RAMPreferred
				case 1: _BufferUsage = FullRewrite; break;    // AGPPreferred
				case 2: _BufferUsage = Immutable; break;      // StaticPreferred
				case 3: _BufferUsage = SmallStream; break;    // RAMVolatile
				case 4: _BufferUsage = FullStream; break;     // AGPVolatile
				default: _BufferUsage = CpuReadWrite; break;
				}
			}
			else
			{
				// Write the old format (SerialOldPreferredMemory compatibility mode; the
				// version byte above is 2 in that mode): TBufferUsage mapped back to
				// TPreferredMemory.
				nlassert(SerialOldPreferredMemory);
				sint32 oldPref;
				switch (_BufferUsage)
				{
				case CpuReadWrite: oldPref = 0; break;         // RAMPreferred
				case FullRewrite:
				case PartialWrite:
				case UnsynchronizedWrite: oldPref = 1; break;  // AGPPreferred
				case Immutable: oldPref = 2; break;            // StaticPreferred
				case SmallStream: oldPref = 3; break;          // RAMVolatile
				case FullStream: oldPref = 4; break;           // AGPVolatile
				default: oldPref = 0; break;
				}
				f.serial(oldPref);
			}
		}

		if (f.isReading())
		{
			restoreFromSerialVector(nonResidentIndexes);
		}
		// Read the old format
		if (ver == 1)
		{
			uint i;
			bool temp;
			for (i=0; i<5; i++) // Old PreferredCount was 5
				f.serial(temp);
		}
	}

	// Loaded ?
	if (f.isReading())
	{
		// Force non resident
		restoreNonResidentMemory();
	}
}

// ***************************************************************************

void CIndexBuffer::fillBuffer ()
{
	if (DrvInfos && _KeepLocalMemory)
	{
		// Copy the local memory in local memory
		nlassert ((_NbIndexes * getIndexNumBytes()) <=_NonResidentIndexes.size());
		void *dest = DrvInfos->lock (0, _NbIndexes, false);
		NLMISC::CFastMem::memcpy (dest, &(_NonResidentIndexes[0]), _NbIndexes*getIndexNumBytes());
		DrvInfos->unlock(0, _NbIndexes);
	}
}

// ***************************************************************************

} // namespace NL3D
