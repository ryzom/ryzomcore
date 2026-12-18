// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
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

#include "tools.h"
#include "nel/misc/types_nl.h"
#ifdef NL_OS_WINDOWS
#	include <windows.h>
#else
#	include <errno.h>
#	include <string.h>
#	include <unistd.h>
#	include <sys/stat.h>
#	include <sys/types.h>
#endif

#include "nel/misc/common.h"
#include "nel/misc/path.h"

// ---------------------------------------------------------------------------

using namespace std;
using namespace NLMISC;

#ifdef NL_OS_WINDOWS

// ---------------------------------------------------------------------------
void CTools::mkdir (const string &dirName)
{
	if (dirName.empty())
		return;
	// Does the directory exist ?
	string newDir = pwd();
	if (SetCurrentDirectory (dirName.c_str()))
	{
		SetCurrentDirectory (newDir.c_str());
		return;
	}
	SetCurrentDirectory (newDir.c_str());
	// Create upper levels
	newDir.clear();
	string::size_type pos = dirName.rfind('\\');
	if (pos != string::npos)
	{
		for (uint i = 0; i < pos; ++i)
			newDir += dirName[i];
		mkdir (newDir);
	}
	// Create Directory
	if (!CreateDirectory(dirName.c_str(),NULL))
		throw Exception(string("Cannot create directory ")+dirName);
}

// ---------------------------------------------------------------------------
void CTools::chdir (const std::string &newDir)
{
	if (!SetCurrentDirectory (newDir.c_str()))
		throwError ((newDir+" : ").c_str ());
}

// ---------------------------------------------------------------------------
std::string CTools::pwd ()
{
	char sTmp[512];
	if (GetCurrentDirectory (512, sTmp) == 0)
	{
		throwError ("Get current directory : ");
	}
	string sTmp2 = sTmp;
	return sTmp2;
}

// ---------------------------------------------------------------------------
std::string CTools::normalizePath (const std::string &path)
{
	// Convert slash to anti-slash
	string retPath = path;
	for (uint32 i = 0; i < retPath.size(); ++i)
		if (retPath[i] == '/')
			retPath[i] = '\\';
	return retPath;
}

// ---------------------------------------------------------------------------
bool CTools::fileExist (const std::string &sFileName)
{
	HANDLE hFile = CreateFile (sFileName.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, 
				OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile == INVALID_HANDLE_VALUE)
		return false;
	CloseHandle (hFile);
	return true;
}

// ---------------------------------------------------------------------------
int CTools::fileDateCmp (const std::string &file1, const std::string &file2)
{
	HANDLE hFile1 = CreateFile (file1.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, 
				OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	HANDLE hFile2 = CreateFile (file2.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, 
				OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if ((hFile1 == INVALID_HANDLE_VALUE) && (hFile2 == INVALID_HANDLE_VALUE))
		return 0;
	if (hFile1 == INVALID_HANDLE_VALUE)
	{
		CloseHandle(hFile2);
		return -1;
	}
	if (hFile2 == INVALID_HANDLE_VALUE)
	{
		CloseHandle(hFile1);
		return 1;
	}

	FILETIME CreationTime1, LastAccessTime1, LastWrite1;
	GetFileTime (hFile1, &CreationTime1, &LastAccessTime1, &LastWrite1);
	FILETIME CreationTime2, LastAccessTime2, LastWrite2;
	GetFileTime (hFile2, &CreationTime2, &LastAccessTime2, &LastWrite2);

	LONG nRet = CompareFileTime (&LastWrite1, &LastWrite2);

	CloseHandle(hFile1);
	CloseHandle(hFile2);

	return nRet;
}

// ---------------------------------------------------------------------------
int CTools::fileDateCmp (const std::string &file1, uint32 nDateLow, uint32 nDateHigh)
{
	HANDLE hFile1 = CreateFile (file1.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE, NULL, 
				OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hFile1 == INVALID_HANDLE_VALUE)
	{
		return -1;
	}
	FILETIME CreationTime1, LastAccessTime1, LastWrite1;
	GetFileTime (hFile1, &CreationTime1, &LastAccessTime1, &LastWrite1);
	FILETIME Date;
	Date.dwLowDateTime = nDateLow;
	Date.dwHighDateTime = nDateHigh;
	LONG nRet = CompareFileTime (&LastWrite1, &Date);

	CloseHandle(hFile1);
	return nRet;
}

// ---------------------------------------------------------------------------
void CTools::dir (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	WIN32_FIND_DATA findData;
	HANDLE hFind;
	char sCurDir[MAX_PATH];
	sAllFiles.clear ();
	GetCurrentDirectory (MAX_PATH, sCurDir);
	hFind = FindFirstFile (sFilter.c_str(), &findData);	
	while (hFind != INVALID_HANDLE_VALUE)
	{
		if (!(GetFileAttributes(findData.cFileName)&FILE_ATTRIBUTE_DIRECTORY))
		{
			if (bFullPath)
				sAllFiles.push_back(string(sCurDir) + "\\" + findData.cFileName);
			else
				sAllFiles.push_back(findData.cFileName);
		}
		if (FindNextFile (hFind, &findData) == 0)
			break;
	}
	FindClose (hFind);
}

// ---------------------------------------------------------------------------
void CTools::dirSub (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	sAllFiles.clear();
	string sTmp;
	for (uint32 i = 0; i < sFilter.size(); ++i)
	if (sFilter[i] != '*')
		sTmp += sFilter[i];
	dirSubRecurse (sTmp, sAllFiles, bFullPath);
}

// ---------------------------------------------------------------------------
void CTools::copy (const std::string &DstFile, const std::string &SrcFile)
{
	if (!CopyFile (SrcFile.c_str(), DstFile.c_str(), false))
	{
		throw Exception(string("Cannot copy ")+SrcFile+" to "+DstFile);
	}
}

// *******
// PRIVATE
// *******

// ---------------------------------------------------------------------------
void CTools::throwError (const char *message)
{
	LPVOID lpMsgBuf;
	FormatMessage (	FORMAT_MESSAGE_ALLOCATE_BUFFER |
					FORMAT_MESSAGE_FROM_SYSTEM | 
					FORMAT_MESSAGE_IGNORE_INSERTS,
					NULL,
					GetLastError(),
					MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // Default language
					(LPTSTR) &lpMsgBuf,
					0,
					NULL );
	string sTmp = (char*)lpMsgBuf;
	sTmp = message + sTmp;
	LocalFree (lpMsgBuf);
	throw Exception (sTmp);
}

// ---------------------------------------------------------------------------
void CTools::dirSubRecurse (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	WIN32_FIND_DATA findData;
	HANDLE hFind;
	char sCurDir[MAX_PATH];

	GetCurrentDirectory (MAX_PATH, sCurDir);
	hFind = FindFirstFile ("*.*", &findData);	
	while (hFind != INVALID_HANDLE_VALUE)
	{
		if (!(GetFileAttributes(findData.cFileName)&FILE_ATTRIBUTE_DIRECTORY))
		{
			string sTmp = findData.cFileName;
			if (sTmp.size() > sFilter.size())
			if (strcmp(sTmp.c_str()+sTmp.size()-sFilter.size(), sFilter.c_str()) == 0)
			{
				if (bFullPath)
					sAllFiles.push_back(string(sCurDir) + "\\" + findData.cFileName);
				else
					sAllFiles.push_back(findData.cFileName);
			}
		}
		else if ((strcmp(findData.cFileName, ".") != 0) && (strcmp(findData.cFileName, "..") != 0))
		{
			SetCurrentDirectory (findData.cFileName);
			dirSubRecurse (sFilter, sAllFiles, bFullPath);
			SetCurrentDirectory (sCurDir);
		}
		if (FindNextFile (hFind, &findData) == 0)
			break;
	}
	FindClose (hFind);
}

#else // NL_OS_WINDOWS

// ---------------------------------------------------------------------------
void CTools::mkdir (const string &dirName)
{
	if (dirName.empty())
		return;
	if (!CFile::createDirectoryTree(dirName))
		throw Exception(string("Cannot create directory ")+dirName);
}

// ---------------------------------------------------------------------------
void CTools::chdir (const std::string &newDir)
{
	if (::chdir(CPath::mapProjectDrive(newDir).c_str()) != 0)
		throwError ((newDir+" : ").c_str ());
}

// ---------------------------------------------------------------------------
std::string CTools::pwd ()
{
	char sTmp[4096];
	if (getcwd (sTmp, sizeof(sTmp)) == NULL)
	{
		throwError ("Get current directory : ");
	}
	return string(sTmp);
}

// ---------------------------------------------------------------------------
std::string CTools::normalizePath (const std::string &path)
{
	// Convert anti-slash to slash
	string retPath = path;
	for (uint32 i = 0; i < retPath.size(); ++i)
		if (retPath[i] == '\\')
			retPath[i] = '/';
	return retPath;
}

// ---------------------------------------------------------------------------
bool CTools::fileExist (const std::string &sFileName)
{
	return CFile::fileExists(sFileName);
}

// ---------------------------------------------------------------------------
// Modification time in seconds, false if the file cannot be read
static bool getModTime (const std::string &fileName, uint64 &modTime)
{
	struct stat st;
	if (stat (CPath::mapProjectDrive(fileName).c_str(), &st) != 0)
		return false;
	modTime = (uint64)st.st_mtime;
	return true;
}

// ---------------------------------------------------------------------------
int CTools::fileDateCmp (const std::string &file1, const std::string &file2)
{
	uint64 t1, t2;
	bool ok1 = getModTime (file1, t1);
	bool ok2 = getModTime (file2, t2);
	if (!ok1 && !ok2)
		return 0;
	if (!ok1)
		return -1;
	if (!ok2)
		return 1;
	return (t1 < t2) ? -1 : ((t1 > t2) ? 1 : 0);
}

// ---------------------------------------------------------------------------
// The date is a Windows FILETIME, 100 ns ticks since 1601-01-01
int CTools::fileDateCmp (const std::string &file1, uint32 nDateLow, uint32 nDateHigh)
{
	uint64 t1;
	if (!getModTime (file1, t1))
		return -1;
	uint64 date = (uint64)nDateLow + ((uint64)nDateHigh << 32);
	// Seconds since 1601 -> since 1970
	uint64 date1970 = date / 10000000ULL;
	const uint64 epochDiff = 11644473600ULL;
	date1970 = (date1970 >= epochDiff) ? (date1970 - epochDiff) : 0;
	return (t1 < date1970) ? -1 : ((t1 > date1970) ? 1 : 0);
}

// ---------------------------------------------------------------------------
// The filter is a wildcard pattern such as *.zone, matched in the current directory
static bool wildMatch (const char *pattern, const char *name)
{
	if (*pattern == 0)
		return *name == 0;
	if (*pattern == '*')
		return wildMatch (pattern + 1, name) || (*name != 0 && wildMatch (pattern, name + 1));
	if (*name != 0 && (*pattern == '?' || *pattern == *name))
		return wildMatch (pattern + 1, name + 1);
	return false;
}

// ---------------------------------------------------------------------------
void CTools::dir (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	sAllFiles.clear ();
	string curDir = pwd();
	vector<string> content;
	CPath::getPathContent (".", false, false, true, content);
	for (uint32 i = 0; i < content.size(); ++i)
	{
		string name = CFile::getFilename(content[i]);
		if (!wildMatch (sFilter.c_str(), name.c_str()))
			continue;
		if (bFullPath)
			sAllFiles.push_back(curDir + "/" + name);
		else
			sAllFiles.push_back(name);
	}
}

// ---------------------------------------------------------------------------
void CTools::dirSub (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	sAllFiles.clear();
	string sTmp;
	for (uint32 i = 0; i < sFilter.size(); ++i)
	if (sFilter[i] != '*')
		sTmp += sFilter[i];
	dirSubRecurse (sTmp, sAllFiles, bFullPath);
}

// ---------------------------------------------------------------------------
void CTools::copy (const std::string &DstFile, const std::string &SrcFile)
{
	if (!CFile::copyFile(DstFile, SrcFile, false))
	{
		throw Exception(string("Cannot copy ")+SrcFile+" to "+DstFile);
	}
}

// *******
// PRIVATE
// *******

// ---------------------------------------------------------------------------
void CTools::throwError (const char *message)
{
	throw Exception (string(message) + strerror(errno));
}

// ---------------------------------------------------------------------------
void CTools::dirSubRecurse (const std::string &sFilter, std::vector<std::string> &sAllFiles, bool bFullPath)
{
	string curDir = pwd();
	vector<string> files;
	CPath::getPathContent (".", true, false, true, files);
	for (uint32 i = 0; i < files.size(); ++i)
	{
		string sTmp = CFile::getFilename(files[i]);
		if (sTmp.size() <= sFilter.size())
			continue;
		if (strcmp(sTmp.c_str()+sTmp.size()-sFilter.size(), sFilter.c_str()) != 0)
			continue;
		if (bFullPath)
			{
			string rel = files[i];
			if (rel.compare(0, 2, "./") == 0)
				rel = rel.substr(2);
			sAllFiles.push_back(CPath::standardizePath(curDir) + rel);
		}
		else
			sAllFiles.push_back(sTmp);
	}
}

#endif // NL_OS_WINDOWS
