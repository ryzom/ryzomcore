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

#ifndef NL_READER_WRITER_H
#define NL_READER_WRITER_H

#include "types_nl.h"
#include "mutex.h"

#ifdef NL_CPP17
#include <shared_mutex>
#endif

namespace NLMISC {

#ifdef NL_CPP17

class CReaderWriter
{
private:
	std::shared_mutex m_Mutex;

public:
	void enterReader()
	{
		m_Mutex.lock_shared();
	}

	void leaveReader()
	{
		m_Mutex.unlock_shared();
	}

	void enterWriter()
	{
		m_Mutex.lock();
	}

	void leaveWriter()
	{
		m_Mutex.unlock();
	}
};
	
#else

/**
 * This class allows a reader/writer ressource usage policy.
 * \author Benjamin Legros
 * \author Nevrax France
 * \date 2001
 */
class CReaderWriter
{
private:

	CMutex	_Fairness;
	CMutex	_ReadersMutex;
	CMutex	_RWMutex;
	sint	_ReadersLevel;

public:

	CReaderWriter();
	~CReaderWriter();

	void			enterReader()
	{
		const_cast<CMutex&>(_Fairness).enter();
		const_cast<CMutex&>(_ReadersMutex).enter();
		++_ReadersLevel;
		if (_ReadersLevel == 1)
			const_cast<CMutex&>(_RWMutex).enter();
		const_cast<CMutex&>(_ReadersMutex).leave();
		const_cast<CMutex&>(_Fairness).leave();
	}

	void			leaveReader()
	{
		const_cast<CMutex&>(_ReadersMutex).enter();
		--_ReadersLevel;
		if (_ReadersLevel == 0)
			const_cast<CMutex&>(_RWMutex).leave();
		const_cast<CMutex&>(_ReadersMutex).leave();
	}

	void			enterWriter()
	{
		const_cast<CMutex&>(_Fairness).enter();
		const_cast<CMutex&>(_RWMutex).enter();
		const_cast<CMutex&>(_Fairness).leave();
	}

	void			leaveWriter()
	{
		const_cast<CMutex&>(_RWMutex).leave();
	}
};

#endif

/**
 * This class uses a CReaderWriter object to implement a synchronized object (see mutex.h for standard CSynchronized.)
 * \author Benjamin Legros
 * \author Nevrax France
 * \date 2001
 */
template <class T>
class CRWSynchronized
{
public:

	class CReadAccessor
	{
		CRWSynchronized<T>		*_RWSynchronized;

	public:

		CReadAccessor(CRWSynchronized<T> *cs)
		{
			_RWSynchronized = cs;
			const_cast<CReaderWriter&>(_RWSynchronized->_RWSync).enterReader();
		}

		~CReadAccessor()
		{
			const_cast<CReaderWriter&>(_RWSynchronized->_RWSync).leaveReader();
		}

		const T		&value()
		{
			return const_cast<const T&>(_RWSynchronized->_Value);
		}
	};

	class CWriteAccessor
	{
		CRWSynchronized<T>		*_RWSynchronized;

	public:

		CWriteAccessor(CRWSynchronized<T> *cs)
		{
			_RWSynchronized = cs;
			const_cast<CReaderWriter&>(_RWSynchronized->_RWSync).enterWriter();
		}

		~CWriteAccessor()
		{
			const_cast<CReaderWriter&>(_RWSynchronized->_RWSync).leaveWriter();
		}

		T		&value()
		{
			return const_cast<T&>(_RWSynchronized->_Value);
		}
	};

private:
	friend class CRWSynchronized::CReadAccessor;
	friend class CRWSynchronized::CWriteAccessor;

	CReaderWriter		_RWSync;

	T					_Value;

};

/**
 * Holds a CReaderWriter as a reader for as long as it lives: any number of readers at a time, and no writer.
 * A thread that holds it must not ask for the writer side of the same object.
 */
class CAutoReadLock
{
public:
	explicit CAutoReadLock(CReaderWriter &readerWriter)
	    : m_ReaderWriter(readerWriter)
	{
		m_ReaderWriter.enterReader();
	}

	~CAutoReadLock()
	{
		m_ReaderWriter.leaveReader();
	}

private:
	CAutoReadLock(const CAutoReadLock &);
	CAutoReadLock &operator=(const CAutoReadLock &);

	CReaderWriter &m_ReaderWriter;
};

/**
 * Holds a CReaderWriter as the writer for as long as it lives: no reader and no other writer meanwhile.
 */
class CAutoWriteLock
{
public:
	explicit CAutoWriteLock(CReaderWriter &readerWriter)
	    : m_ReaderWriter(readerWriter)
	{
		m_ReaderWriter.enterWriter();
	}

	~CAutoWriteLock()
	{
		m_ReaderWriter.leaveWriter();
	}

private:
	CAutoWriteLock(const CAutoWriteLock &);
	CAutoWriteLock &operator=(const CAutoWriteLock &);

	CReaderWriter &m_ReaderWriter;
};

} // NLMISC


#endif // NL_READER_WRITER_H

/* End of reader_writer.h */
