// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdmisc.h"

#include "nel/misc/file.h"
#include "nel/misc/big_file.h"
#include "nel/misc/path.h"

using namespace std;
using namespace NLMISC;

#ifdef DEBUG_NEW
	#define new DEBUG_NEW
#endif

namespace NLMISC {

//CBigFile *CBigFile::_Singleton = NULL;
NLMISC_SAFE_SINGLETON_IMPL(CBigFile);

// ***************************************************************************
void CBigFile::releaseInstance()
{
	if (_Instance)
	{
		NLMISC::INelContext::getInstance().releaseSingletonPointer("CBigFile", _Instance);
		delete _Instance;
		_Instance = nullptr;
	}
}
// ***************************************************************************
CBigFile::CThreadFileArray::CThreadFileArray()
{
	_CurrentId = 0;
}

// ***************************************************************************
CBigFile::CThreadFileArray::~CThreadFileArray()
{
	vector<CHandleFile>		*ptr = (vector<CHandleFile>*)_TDS.getPointer();
	if (ptr) delete ptr;
}

// ***************************************************************************
uint32						CBigFile::CThreadFileArray::allocate()
{
	return _CurrentId++;
}

// ***************************************************************************
CBigFile::CHandleFile		&CBigFile::CThreadFileArray::get(uint32 index)
{
	// If the thread struct ptr is NULL, must allocate it.
	vector<CHandleFile>		*ptr= (vector<CHandleFile>*)_TDS.getPointer();
	if(ptr == nullptr)
	{
		ptr= new vector<CHandleFile>;
		_TDS.setPointer(ptr);
	}

	// if the vector is not allocated, allocate it (empty entries filled with NULL => not opened FILE* in this thread)
	if(index>=ptr->size())
	{
		ptr->resize((ptrdiff_t)index + 1);
	}

	return (*ptr)[index];
}


// ***************************************************************************
void CBigFile::currentThreadFinished()
{
	_ThreadFileArray.currentThreadFinished();
}

// ***************************************************************************
void CBigFile::CThreadFileArray::currentThreadFinished()
{
	vector<CHandleFile>		*ptr= (vector<CHandleFile>*)_TDS.getPointer();
	if (ptr == nullptr) return;
	for (uint k = 0; k < ptr->size(); ++k)
	{
		if ((*ptr)[k].File)
		{
			fclose((*ptr)[k].File);
			(*ptr)[k].File = nullptr;
		}
	}
	delete ptr;
	_TDS.setPointer(nullptr);
}


// ***************************************************************************
//CBigFile::CBigFile ()
//{
//}
//
//// ***************************************************************************
//CBigFile &CBigFile::getInstance ()
//{
//	if (_Singleton == NULL)
//	{
//		_Singleton = new CBigFile();
//	}
//	return *_Singleton;
//}

// ***************************************************************************
bool CBigFile::add (const std::string &sBigFileName, uint32 nOptions)
{
	// Is already the same bigfile name ?
	string bigfilenamealone = toLowerAscii(CFile::getFilename (sBigFileName));
	bool alreadyAdded;
	uint32 threadFileId = 0;
	{
		CAutoMutex<CMutex> lock(m_BNPsMutex);
		alreadyAdded = _BNPs.find(bigfilenamealone) != _BNPs.end();
		// Allocate a new ThreadSafe FileId for this bnp.
		if (!alreadyAdded)
			threadFileId = _ThreadFileArray.allocate();
	}
	if (alreadyAdded)
	{
		nlwarning ("CBigFile::add : bigfile %s already added.", bigfilenamealone.c_str());
		return false;
	}

	// The new bnp entry. It is opened and its header is read before it enters the map, where other threads look
	// for files meanwhile.
	BNP bnp;

	bnp.BigFileName= sBigFileName;
	bnp.ThreadFileId = threadFileId;

	// Get a ThreadSafe handle on the file
	CHandleFile		&handle= _ThreadFileArray.get(bnp.ThreadFileId);

	// Open the big file. A file that can't be added leaves no entry, it may be added once it is repaired.
	handle.File = nlfopen (sBigFileName, "rb");
	if (handle.File == nullptr)
	{
		return false;
	}

	// Used internally by CBigFile, use optimizations and lower case of filenames
	bnp.InternalUse = true;

	// read BNP header
	if (!bnp.readHeader(handle.File))
	{
		fclose (handle.File);
		handle.File = nullptr;
		return false;
	}
	if (nOptions&BF_CACHE_FILE_ON_OPEN)
		bnp.CacheFileOnOpen = true;
	else
		bnp.CacheFileOnOpen = false;

	if (!(nOptions&BF_ALWAYS_OPENED))
	{
		fclose (handle.File);
		handle.File = nullptr;
		bnp.AlwaysOpened = false;
	}
	else
	{
		bnp.AlwaysOpened = true;
	}

	{
		CAutoMutex<CMutex> lock(m_BNPsMutex);
		if (_BNPs.find(bigfilenamealone) == _BNPs.end())
		{
			_BNPs[bigfilenamealone].swap(bnp);
			//nldebug("BigFile : added bnp '%s' to the collection", bigfilenamealone.c_str());
			return true;
		}
	}

	// another thread added a big file of this name meanwhile
	if (handle.File != nullptr)
	{
		fclose(handle.File);
		handle.File = nullptr;
	}
	nlwarning("CBigFile::add : bigfile %s already added.", bigfilenamealone.c_str());
	return false;
}

// ***************************************************************************
void CBigFile::remove (const std::string &sBigFileName)
{
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	map<string, BNP>::iterator it = _BNPs.find(sBigFileName);
	if (it != _BNPs.end())
	{
		BNP &rbnp = it->second;
		// Get a ThreadSafe handle on the file
		CHandleFile		&handle= _ThreadFileArray.get(rbnp.ThreadFileId);
		// close it if needed
		if (handle.File != nullptr)
		{
			fclose (handle.File);
			handle.File = nullptr;
		}

		_BNPs.erase (it);
	}
}

CBigFile::BNP::BNP() : FileNames(nullptr)
    , ThreadFileId(0), CacheFileOnOpen(false), AlwaysOpened(false), InternalUse(false), OffsetFromBeginning(0)
{
}

CBigFile::BNP::~BNP()
{
	if (FileNames)
	{
		delete[] FileNames;
		FileNames = nullptr;
	}
}

void CBigFile::BNP::swap(BNP &other)
{
	BigFileName.swap(other.BigFileName);
	std::swap(FileNames, other.FileNames);
	Files.swap(other.Files);
	SFiles.swap(other.SFiles);
	std::swap(ThreadFileId, other.ThreadFileId);
	std::swap(CacheFileOnOpen, other.CacheFileOnOpen);
	std::swap(AlwaysOpened, other.AlwaysOpened);
	std::swap(InternalUse, other.InternalUse);
	std::swap(OffsetFromBeginning, other.OffsetFromBeginning);
}

//// ***************************************************************************
bool CBigFile::BNP::readHeader()
{
	// Only external use
	if (InternalUse || BigFileName.empty()) return false;

	FILE *f = nlfopen (BigFileName, "rb");
	if (f == nullptr) return false;

	bool res = readHeader(f);
	fclose (f);

	return res;
}

//// ***************************************************************************
bool CBigFile::BNP::readHeader(FILE *file)
{
	if (file == nullptr) return false;

	uint32 nFileSize=CFile::getFileSize (file);

	// Result
	if (nlfseek64 (file, nFileSize-4, SEEK_SET) != 0)
	{
		return false;
	}

	if (fread (&OffsetFromBeginning, sizeof(uint32), 1, file) != 1)
	{
		return false;
	}

#ifdef NL_BIG_ENDIAN
	NLMISC_BSWAP32(OffsetFromBeginning);
#endif

	if (nlfseek64 (file, OffsetFromBeginning, SEEK_SET) != 0)
	{
		return false;
	}

	// Read the file count
	uint32 nNbFile;
	if (fread (&nNbFile, sizeof(uint32), 1, file) != 1)
	{
		return false;
	}

#ifdef NL_BIG_ENDIAN
	NLMISC_BSWAP32(nNbFile);
#endif

	map<string, BNPFile> tempMap;

	if (!InternalUse) SFiles.clear();

	for (uint32 i = 0; i < nNbFile; ++i)
	{
		uint8 nStringSize;
		if (fread (&nStringSize, 1, 1, file) != 1)
		{
			return false;
		}

		char sFileName[256];
		if (nStringSize)
		{
			if (fread(sFileName, 1, nStringSize, file) != nStringSize)
			{
				return false;
			}
		}
		sFileName[nStringSize] = 0;

		uint32 nFileSize2;
		if (fread (&nFileSize2, sizeof(uint32), 1, file) != 1)
		{
			return false;
		}

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nFileSize2);
#endif

		uint32 nFilePos;
		if (fread (&nFilePos, sizeof(uint32), 1, file) != 1)
		{
			return false;
		}

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nFilePos);
#endif

		// The readers of an entry seek to its position and allocate its size: both must be within the file
		if ((uint64)nFilePos + nFileSize2 > nFileSize)
		{
			nlwarning("BNP '%s': entry '%s' of %u bytes at %u goes past the end of the file (%u bytes), the file is damaged and not read", BigFileName.c_str(), sFileName, nFileSize2, nFilePos, nFileSize);
			return false;
		}

		if (InternalUse)
		{
			BNPFile bnpfTmp;
			bnpfTmp.Pos = nFilePos;
			bnpfTmp.Size = nFileSize2;
			tempMap.insert (make_pair(toLowerAscii(string(sFileName)), bnpfTmp));
		}
		else
		{
			SBNPFile bnpfTmp;
			bnpfTmp.Name = sFileName;
			bnpfTmp.Pos = nFilePos;
			bnpfTmp.Size = nFileSize2;
			SFiles.push_back(bnpfTmp);
		}
	}

	if (nlfseek64 (file, 0, SEEK_SET) != 0)
	{
		return false;
	}

	// Convert temp map
	if (InternalUse && nNbFile > 0)
	{
		uint nSize = 0, nNb = 0;
		map<string,BNPFile>::iterator it = tempMap.begin();
		while (it != tempMap.end())
		{
			nSize += (uint)it->first.size() + 1;
			nNb++;
			it++;
		}

		if (FileNames)
			delete[] FileNames;

		FileNames = new char[nSize];
		memset(FileNames, 0, nSize);
		Files.resize(nNb);

		it = tempMap.begin();
		nSize = 0;
		nNb = 0;
		while (it != tempMap.end())
		{
			strcpy(FileNames+nSize, it->first.c_str());

			Files[nNb].Name = FileNames+nSize;
			Files[nNb].Size = it->second.Size;
			Files[nNb].Pos = it->second.Pos;

			nSize += (uint)it->first.size() + 1;
			nNb++;
			it++;
		}
	}
	// End of temp map conversion

	return true;
}

bool CBigFile::BNP::appendHeader()
{
	// Only external use
	if (InternalUse || BigFileName.empty()) return false;

	FILE *f = nlfopen (BigFileName, "ab");
	if (f == nullptr) return false;

	uint32 nNbFile = (uint32)SFiles.size();

	// value to be serialized
	uint32 nNbFile2 = nNbFile;

#ifdef NL_BIG_ENDIAN
	NLMISC_BSWAP32(nNbFile2);
#endif

	if (fwrite (&nNbFile2, sizeof(uint32), 1, f) != 1)
	{
		fclose(f);
		return false;
	}

	for (uint32 i = 0; i < nNbFile; ++i)
	{
		uint8 nStringSize = (uint8)SFiles[i].Name.length();
		if (fwrite (&nStringSize, 1, 1, f) != 1)
		{
			fclose(f);
			return false;
		}

		if (fwrite (SFiles[i].Name.c_str(), 1, nStringSize, f) != nStringSize)
		{
			fclose(f);
			return false;
		}

		uint32 nFileSize = SFiles[i].Size;

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nFileSize);
#endif

		if (fwrite (&nFileSize, sizeof(uint32), 1, f) != 1)
		{
			fclose(f);
			return false;
		}

		uint32 nFilePos = SFiles[i].Pos;

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nFilePos);
#endif

		if (fwrite (&nFilePos, sizeof(uint32), 1, f) != 1)
		{
			fclose(f);
			return false;
		}
	}

	uint32 nOffsetFromBeginning = OffsetFromBeginning;

#ifdef NL_BIG_ENDIAN
	NLMISC_BSWAP32(nOffsetFromBeginning);
#endif

	if (fwrite (&nOffsetFromBeginning, sizeof(uint32), 1, f) != 1)
	{
		fclose(f);
		return false;
	}

	fclose (f);
	return true;
}

// ***************************************************************************
bool CBigFile::BNP::appendFile(const std::string &filename)
{
	// Only external use
	if (InternalUse || BigFileName.empty()) return false;

	// Check if we can read the source file
	if (!CFile::fileExists(filename)) return false;

	SBNPFile ftmp;
	ftmp.Name = CFile::getFilename(filename);
	ftmp.Size = CFile::getFileSize(filename);
	ftmp.Pos = OffsetFromBeginning;
	SFiles.push_back(ftmp);
	OffsetFromBeginning += ftmp.Size;

	FILE *f1 = nlfopen(BigFileName, "ab");
	if (f1 == nullptr) return false;

	FILE *f2 = nlfopen(filename, "rb");
	if (f2 == nullptr)
	{
		fclose(f1);
		return false;
	}
	
	uint8 *ptr = new uint8[ftmp.Size];

	// An empty file has an entry and no data: fread and fwrite of 0 bytes return 0 items, which is no error
	if (ftmp.Size != 0 && fread(ptr, ftmp.Size, 1, f2) != 1)
	{
		nlwarning("%s read error", filename.c_str());
	}
	else if (ftmp.Size != 0 && fwrite(ptr, ftmp.Size, 1, f1) != 1)
	{
		nlwarning("%s write error", BigFileName.c_str());
	}

	delete [] ptr;
	
	fclose(f2);
	fclose(f1);

	return true;
}

// ***************************************************************************
bool CBigFile::BNP::unpack(const std::string &sDestDir, TUnpackProgressCallback *callback)
{
	// Only external use
	if (InternalUse || BigFileName.empty()) return false;

	FILE *bnp = nlfopen (BigFileName, "rb");
	if (bnp == nullptr)
		return false;

	// only read header is not already read
	if (SFiles.empty() && !readHeader(bnp))
	{
		fclose (bnp);
		return false;
	}

	// The entry names come from the file, which may be a download: each must be a bare file name,
	// or the write below would leave the destination directory. The data of each must be within the
	// file, as its size is allocated below. Nothing is unpacked otherwise.
	const uint32 bnpSize = CFile::getFileSize(bnp);
	for (uint32 i = 0; i < SFiles.size(); ++i)
	{
		if (!CFile::isSafeFilename(SFiles[i].Name, false))
		{
			nlwarning("BNP '%s': entry %u has the unsafe name '%s', nothing unpacked", BigFileName.c_str(), i, SFiles[i].Name.c_str());
			fclose(bnp);
			return false;
		}
		if ((uint64)SFiles[i].Pos + SFiles[i].Size > bnpSize)
		{
			nlwarning("BNP '%s': entry '%s' of %u bytes at %u goes past the end of the file (%u bytes), nothing unpacked", BigFileName.c_str(), SFiles[i].Name.c_str(), SFiles[i].Size, SFiles[i].Pos, bnpSize);
			fclose(bnp);
			return false;
		}
	}

	CFile::createDirectory(sDestDir);

	uint32 totalUncompressed = 0, total = 0;

	for (uint32 i = 0; i < SFiles.size(); ++i)
	{
		total += SFiles[i].Size;
	}

	FILE *out = nullptr;

	for (uint32 i = 0; i < SFiles.size(); ++i)
	{
		const SBNPFile &rBNPFile = SFiles[i];
		string filename = CPath::standardizePath(sDestDir) + rBNPFile.Name;

		if (callback && !(*callback)(filename, totalUncompressed, total))
		{
			fclose (bnp);
			return false;
		}

		out = nlfopen (filename, "wb");
		if (out != nullptr)
		{
			nlfseek64 (bnp, rBNPFile.Pos, SEEK_SET);
			uint8 *ptr = new uint8[rBNPFile.Size];
			// An empty entry is only created: fread and fwrite of 0 bytes return 0 items, which is no error
			bool readError = rBNPFile.Size != 0 && fread(ptr, rBNPFile.Size, 1, bnp) != 1;
			if (readError)
			{
				nlwarning("%s read error errno = %d: %s", filename.c_str(), errno, strerror(errno));
			}
			bool writeError = rBNPFile.Size != 0 && fwrite(ptr, rBNPFile.Size, 1, out) != 1;
			if (writeError)
			{
				nlwarning("%s write error errno = %d: %s", filename.c_str(), errno, strerror(errno));
			}
			bool diskFull = ferror(out) && errno == 28 /* ENOSPC*/;
			fclose (out);
			delete [] ptr;
			if (diskFull)
			{
				fclose (bnp);
				throw NLMISC::EDiskFullError(filename);
			}
			if (writeError)
			{
				fclose (bnp);
				throw NLMISC::EWriteError(filename);
			}
			if (readError)
			{
				fclose (bnp);
				throw NLMISC::EReadError(filename);
			}
		}

		totalUncompressed += rBNPFile.Size;

		if (callback && !(*callback)(filename, totalUncompressed, total))
		{
			fclose (bnp);
			return false;
		}
	}

	fclose (bnp);
	return true;
}

// ***************************************************************************
bool CBigFile::isBigFileAdded(const std::string &sBigFileName) const
{
	// Is already the same bigfile name ?
	string bigfilenamealone = CFile::getFilename (sBigFileName);
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	return _BNPs.find(bigfilenamealone) != _BNPs.end();
}

// ***************************************************************************
std::string CBigFile::getBigFileName(const std::string &sBigFileName) const
{
	string bigfilenamealone = CFile::getFilename (sBigFileName);
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	map<string, BNP>::const_iterator it = _BNPs.find(bigfilenamealone);
	if (it != _BNPs.end())
		return it->second.BigFileName;
	else
		return "";
}


// ***************************************************************************
void CBigFile::list (const std::string &sBigFileName, std::vector<std::string> &vAllFiles)
{
	string lwrFileName = toLowerAscii(sBigFileName);
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	if (_BNPs.find (lwrFileName) == _BNPs.end())
		return;
	vAllFiles.clear ();
	BNP &rbnp = _BNPs.find (lwrFileName)->second;
	vector<BNPFile>::iterator it = rbnp.Files.begin();
	while (it != rbnp.Files.end())
	{
		vAllFiles.push_back (string(it->Name)); // Add the name of the file to the return vector
		++it;
	}
}

// ***************************************************************************
void CBigFile::removeAll ()
{
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	for (map<string, BNP>::iterator it = _BNPs.begin(); it != _BNPs.end(); ++it)
	{
		// close the handle of this thread if needed, as remove() does
		CHandleFile &handle = _ThreadFileArray.get(it->second.ThreadFileId);
		if (handle.File != nullptr)
		{
			fclose(handle.File);
			handle.File = nullptr;
		}
	}
	_BNPs.clear();
}

struct CBNPFileComp
{
	bool operator()(const CBigFile::BNPFile &f, const CBigFile::BNPFile &s )
	{
		return strcmp( f.Name, s.Name ) < 0;
	}
};

// ***************************************************************************
bool CBigFile::getFileInternal (const std::string &sFileName, BNP *&zeBnp, BNPFile *&zeBnpFile)
{
	string zeFileName, zeBigFileName, lwrFileName = toLowerAscii(sFileName);
	string::size_type i, nPos = sFileName.find ('@');
	if (nPos == string::npos)
	{
		return false;
	}

	for (i = 0; i < nPos; ++i)
		zeBigFileName += lwrFileName[i];
	++i; // Skip @
	for (; i < lwrFileName.size(); ++i)
		zeFileName += lwrFileName[i];

	if (_BNPs.find (zeBigFileName) == _BNPs.end())
	{
		return false;
	}

	BNP &rbnp = _BNPs.find (zeBigFileName)->second;
	if (rbnp.Files.empty())
	{
		return false;
	}

	vector<BNPFile>::iterator itNBPFile;

	BNPFile temp_bnp_file;
	temp_bnp_file.Name = (char*)zeFileName.c_str();
	itNBPFile = lower_bound(rbnp.Files.begin(), rbnp.Files.end(), temp_bnp_file, CBNPFileComp());

	if (itNBPFile != rbnp.Files.end())
	{
		if (strcmp(itNBPFile->Name, zeFileName.c_str()) != 0)
		{
			return false;
		}
	}
	else
	{
		return false;
	}

	BNPFile &rbnpfile = *itNBPFile;

	// set ptr on found bnp/bnpFile
	zeBnp= &rbnp;
	zeBnpFile= &rbnpfile;

	return true;
}

// ***************************************************************************
FILE* CBigFile::getFile (const std::string &sFileName, uint32 &rFileSize,
						 uint32 &rBigFileOffset, bool &rCacheFileOnOpen, bool &rAlwaysOpened)
{
	// What is needed of the entry is copied with the mutex of the map held: another thread may remove the big file
	// once it is released
	bool found;
	bool entryValid = false;
	uint32 threadFileId = 0;
	bool cacheFileOnOpen = false, alwaysOpened = false;
	uint32 bigFileOffset = 0, fileSize = 0;
	CHandleFile *handle = nullptr;
	// the name of the big file, when this thread has to open it
	string bigFileName;
	{
		CAutoMutex<CMutex> lock(m_BNPsMutex);
		BNP		*bnp = nullptr;
		BNPFile	*bnpFile = nullptr;
		found = getFileInternal(sFileName, bnp, bnpFile);
		entryValid = bnp != nullptr && bnpFile != nullptr;
		if (found && entryValid)
		{
			threadFileId = bnp->ThreadFileId;
			cacheFileOnOpen = bnp->CacheFileOnOpen;
			alwaysOpened = bnp->AlwaysOpened;
			bigFileOffset = bnpFile->Pos;
			fileSize = bnpFile->Size;
			// Get a ThreadSafe handle on the file
			handle = &_ThreadFileArray.get(threadFileId);
			if (handle->File == nullptr)
				bigFileName = bnp->BigFileName;
		}
	}
	if (!found)
	{
		nlwarning ("BF: Couldn't load '%s'", sFileName.c_str());
		return nullptr;
	}
	nlassert(entryValid);

	/* If not opened, open it now. There is 2 reason for it to be not opened:
		rbnp.AlwaysOpened==false, or it is a new thread which use it for the first time.
	*/
	if (handle->File == nullptr)
	{
		handle->File = nlfopen(bigFileName, "rb");
		if (handle->File == nullptr)
		{
			nlwarning("bnp: can't fopen big file '%s' error %d '%s'", bigFileName.c_str(), errno, strerror(errno));
			return nullptr;
		}
	}

	rCacheFileOnOpen = cacheFileOnOpen;
	rAlwaysOpened = alwaysOpened;
	rBigFileOffset = bigFileOffset;
	rFileSize = fileSize;
	return handle->File;
}

// ***************************************************************************
bool CBigFile::getFileInfo (const std::string &sFileName, uint32 &rFileSize, uint32 &rBigFileOffset)
{
	bool found;
	bool entryValid = false;
	{
		CAutoMutex<CMutex> lock(m_BNPsMutex);
		BNP		*bnp = nullptr;
		BNPFile	*bnpFile = nullptr;
		found = getFileInternal(sFileName, bnp, bnpFile);
		entryValid = bnp != nullptr && bnpFile != nullptr;
		if (found && entryValid)
		{
			// get infos
			rBigFileOffset = bnpFile->Pos;
			rFileSize = bnpFile->Size;
		}
	}
	if (!found)
	{
		nlwarning ("BF: Couldn't find '%s' for info", sFileName.c_str());
		return false;
	}
	nlassert(entryValid);
	return true;
}

// ***************************************************************************
char *CBigFile::getFileNamePtr(const std::string &sFileName, const std::string &sBigFileName)
{
	string bigfilenamealone = CFile::getFilename (sBigFileName);
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	if (_BNPs.find(bigfilenamealone) != _BNPs.end())
	{
		BNP &rbnp = _BNPs.find (bigfilenamealone)->second;
		vector<BNPFile>::iterator itNBPFile;
		if (rbnp.Files.empty())
			return nullptr;
		string lwrFileName = toLowerAscii(sFileName);

		BNPFile temp_bnp_file;
		temp_bnp_file.Name = (char*)lwrFileName.c_str();
		itNBPFile = lower_bound(rbnp.Files.begin(), rbnp.Files.end(), temp_bnp_file, CBNPFileComp());

		if (itNBPFile != rbnp.Files.end())
		{
			if (strcmp(itNBPFile->Name, lwrFileName.c_str()) == 0)
			{
				return itNBPFile->Name;
			}
		}
	}

	return nullptr;
}

// ***************************************************************************
void CBigFile::getBigFilePaths(std::vector<std::string> &bigFilePaths)
{
	bigFilePaths.clear();
	CAutoMutex<CMutex> lock(m_BNPsMutex);
	for(std::map<std::string, BNP>::iterator it = _BNPs.begin(); it != _BNPs.end(); ++it)
	{
		bigFilePaths.push_back(it->second.BigFileName);
	}
}

// ***************************************************************************
bool CBigFile::unpack(const std::string &sBigFileName, const std::string &sDestDir, TUnpackProgressCallback *callback)
{
	BNP bnpFile;
	bnpFile.BigFileName = sBigFileName;
	return bnpFile.unpack(sDestDir, callback);
}

} // namespace NLMISC
