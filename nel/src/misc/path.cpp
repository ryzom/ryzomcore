// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010-2020  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2012-2020  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
// Copyright (C) 2014-2015  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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

#include "nel/misc/path.h"
#include "nel/misc/big_file.h"
#include "nel/misc/hierarchical_timer.h"
#include "nel/misc/progress_callback.h"
#include "nel/misc/file.h"
#include "nel/misc/xml_pack.h"
#include "nel/misc/streamed_package_manager.h"

#ifdef NL_OS_WINDOWS
#	include <sys/types.h>
#	include <sys/stat.h>
#	include <direct.h>
#	include <io.h>
#	include <fcntl.h>
#	include <sys/types.h>
#	include <sys/stat.h>
#	include <shlobj.h>
#else
#   include <sys/types.h>
#   include <sys/stat.h>
#	include <dirent.h>
#	include <fcntl.h>
#   include <unistd.h>
#	include <cstdio>
#   include <cerrno>
#   include <sys/types.h>
#   include <utime.h>
#	ifdef NL_OS_MAC
#		include <limits.h>
#		include <stdint.h>
#		include <stdlib.h>
#		include <mach-o/dyld.h>
#	endif
#endif // NL_OS_WINDOWS

using namespace std;

#ifdef DEBUG_NEW
	#define new DEBUG_NEW
#endif

namespace NLMISC {

//
// Macros
//

// Use this define if you want to display info about the CPath.
//#define	NL_DEBUG_PATH

#ifdef	NL_DEBUG_PATH
#	define	NL_DISPLAY_PATH	nlinfo
#else
#	ifdef __GNUC__
#		define	NL_DISPLAY_PATH(format, args...)
#	else // __GNUC__
#		define	NL_DISPLAY_PATH if(false)
#	endif // __GNUC__
#endif


//
// Variables
//

NLMISC_SAFE_SINGLETON_IMPL(CPath);


//
// Functions
//

CFileContainer::~CFileContainer()
{
	if( _AllFileNames )
	{
		delete[] _AllFileNames;
		_AllFileNames = nullptr;
	}
}

void CPath::releaseInstance()
{
	if (_Instance)
	{
		NLMISC::INelContext::getInstance().releaseSingletonPointer("CPath", _Instance);
		delete _Instance;
		_Instance = nullptr;
	}
}


void CPath::getFileList(const std::string &extension, std::vector<std::string> &filenames)
{
	getInstance()->_FileContainer.getFileList(extension, filenames);
}

void CFileContainer::getFileList(const std::string &extension, std::vector<std::string> &filenames)
{
	if (!_MemoryCompressed)
	{
		TFiles::iterator first(_Files.begin()), last(_Files.end());

		if( !extension.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->second.idExt);
				if (ext == extension)
				{
					filenames.push_back(first->first);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
			{
				filenames.push_back(first->first);
			}
		}
	}
	else
	{
		// compressed memory version
		std::vector<CFileContainer::CMCFileEntry>::iterator first(_MCFiles.begin()), last(_MCFiles.end());

		if( !extension.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->idExt);
				if (ext == extension)
				{
					filenames.push_back(first->Name);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
			{
				filenames.push_back(first->Name);
			}
		}
	}
}

void CPath::getFileListByName(const std::string &extension, const std::string &name, std::vector<std::string> &filenames)
{
	getInstance()->_FileContainer.getFileListByName(extension, name, filenames);
}

void CFileContainer::getFileListByName(const std::string &extension, const std::string &name, std::vector<std::string> &filenames)
{
	if (!_MemoryCompressed)
	{
		TFiles::iterator first(_Files.begin()), last(_Files.end());

		if( !name.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->second.idExt);
				if (first->first.find(name) != string::npos && (ext == extension || extension.empty()))
				{
					filenames.push_back(first->first);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
			{
				filenames.push_back(first->first);
			}
		}
	}
	else
	{
		// compressed memory version
		std::vector<CFileContainer::CMCFileEntry>::iterator first(_MCFiles.begin()), last(_MCFiles.end());

		if( !name.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->idExt);
				if (strstr(first->Name, name.c_str()) != nullptr && (ext == extension || extension.empty()))
				{
					filenames.push_back(first->Name);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
		{
				filenames.push_back(first->Name);
			}
		}
	}
}

void CPath::getFileListByPath(const std::string &extension, const std::string &path, std::vector<std::string> &filenames)
{
	getInstance()->_FileContainer.getFileListByPath(extension, path, filenames);
}

void CFileContainer::getFileListByPath(const std::string &extension, const std::string &path, std::vector<std::string> &filenames)
{
	if (!_MemoryCompressed)
	{
		TFiles::iterator first(_Files.begin()), last(_Files.end());

		if( !path.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->second.idExt);
				string p = SSMpath.get(first->second.idPath);
				if (p.find(path) != string::npos && (ext == extension || extension.empty()))
				{
					filenames.push_back(first->first);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
			{
				filenames.push_back(first->first);
			}
		}
	}
	else
	{
		// compressed memory version
		std::vector<CFileContainer::CMCFileEntry>::iterator first(_MCFiles.begin()), last(_MCFiles.end());

		if( !path.empty() )
		{
			for (; first != last; ++ first)
			{
				string ext = SSMext.get(first->idExt);
				string p = SSMpath.get(first->idPath);

				if (strstr(p.c_str(), path.c_str()) != nullptr && (ext == extension || extension.empty()))
				{
					filenames.push_back(first->Name);
				}
			}
		}
		// if extension is empty we keep all files
		else
		{
			for (; first != last; ++ first)
		{
				filenames.push_back(first->Name);
			}
		}
	}
}

void CPath::clearMap ()
{
	getInstance()->_FileContainer.clearMap();
}

void CFileContainer::clearMap ()
{
	nlassert(!_MemoryCompressed);
	_Files.clear ();
	CBigFile::getInstance().removeAll ();
	CStreamedPackageManager::getInstance().unloadAll ();
	NL_DISPLAY_PATH("PATH: CPath::clearMap(): map directory cleared");
}

CFileContainer::CMCFileEntry *CFileContainer::MCfind (const std::string &filename)
{
	nlassert(_MemoryCompressed);
	vector<CMCFileEntry>::iterator it;
	CMCFileEntry temp_cmc_file;
	temp_cmc_file.Name = (char*)filename.c_str();
	it = lower_bound(_MCFiles.begin(), _MCFiles.end(), temp_cmc_file, CMCFileComp());
	if (it != _MCFiles.end())
	{
		CMCFileComp FileComp;
		if (FileComp.specialCompare(*it, filename.c_str()) == 0)
			return &(*it);
	}
	return nullptr;
}

sint CFileContainer::findExtension (const string &ext1, const string &ext2)
{
	for (uint i = 0; i < _Extensions.size (); i++)
	{
		if (_Extensions[i].first == ext1 && _Extensions[i].second == ext2)
		{
			return i;
		}
	}
	return -1;
}

void CPath::remapExtension (const string &ext1, const string &ext2, bool substitute)
{
	getInstance()->_FileContainer.remapExtension(ext1, ext2, substitute);
}

void CFileContainer::remapExtension (const string &ext1, const string &ext2, bool substitute)
{
	nlassert(!_MemoryCompressed);

	string ext1lwr = toLowerAscii(ext1);
	string ext2lwr = toLowerAscii(ext2);

	if (ext1lwr.empty() || ext2lwr.empty())
	{
		nlwarning ("PATH: CPath::remapExtension(%s, %s, %d): can't remap empty extension", ext1lwr.c_str(), ext2lwr.c_str(), substitute);
	}

	if (ext1lwr == "bnp" || ext2lwr == "bnp" || ext1lwr == "snp" || ext2lwr == "snp")
	{
		nlwarning ("PATH: CPath::remapExtension(%s, %s, %d): you can't remap a big file", ext1lwr.c_str(), ext2lwr.c_str(), substitute);
	}

	if (!substitute)
	{
		// remove the mapping from the mapping list
		sint n = findExtension (ext1lwr, ext2lwr);
		nlassert (n != -1);
		_Extensions.erase (_Extensions.begin() + n);

		// remove mapping in the map
		TFiles::iterator it = _Files.begin();
		TFiles::iterator nit = it;
		while (it != _Files.end ())
		{
			nit++;
			string ext = SSMext.get((*it).second.idExt);
			if ((*it).second.Remapped && ext == ext2lwr)
			{
				_Files.erase (it);
			}
			it = nit;
		}
		NL_DISPLAY_PATH("PATH: CPath::remapExtension(%s, %s, %d): extension removed", ext1lwr.c_str(), ext2lwr.c_str(), substitute);
	}
	else
	{
		sint n = findExtension (ext1lwr, ext2lwr);
		if (n != -1)
		{
			nlwarning ("PATH: CPath::remapExtension(%s, %s, %d): remapping already set", ext1lwr.c_str(), ext2lwr.c_str(), substitute);
			return;
		}

		// adding mapping into the mapping list
		_Extensions.push_back (make_pair (ext1lwr, ext2lwr));

		// adding mapping into the map
		vector<string> newFiles;
		TFiles::iterator it = _Files.begin();
		while (it != _Files.end ())
		{
			string ext = SSMext.get((*it).second.idExt);
			if (!(*it).second.Remapped && ext == ext1lwr)
			{
				// find if already exist
				string::size_type pos = (*it).first.find_last_of (".");
				if (pos != string::npos)
				{
					string file = (*it).first.substr (0, pos + 1);
					file += ext2lwr;

// TODO perhaps a problem because I insert in the current map that I process
					string path = SSMpath.get((*it).second.idPath);
					insertFileInMap (file, path+file, true, ext1lwr);
				}
			}
			it++;
		}
		NL_DISPLAY_PATH("PATH: CPath::remapExtension(%s, %s, %d): extension added", ext1lwr.c_str(), ext2lwr.c_str(), substitute);
	}
}

// ***************************************************************************
void CPath::remapFile (const std::string &file1, const std::string &file2)
{
	getInstance()->_FileContainer.remapFile(file1, file2);
}

void CFileContainer::remapFile (const std::string &file1, const std::string &file2)
{
	if (file1.empty()) return;
	if (file2.empty()) return;
	_RemappedFiles[toLowerAscii(file1)] = toLowerAscii(file2);
}

// ***************************************************************************
static void removeAllUnusedChar(string &str)
{
	uint32 i = 0;
	while (!str.empty() && (i != str.size()))
	{
		if ((str[i] == ' ' || str[i] == '\t' || str[i] == '\r' || str[i] == '\n'))
			str.erase(str.begin()+i);
		else
			i++;
	}
}

// ***************************************************************************
void CPath::loadRemappedFiles (const std::string &file)
{
	getInstance()->_FileContainer.loadRemappedFiles(file);
}

void CFileContainer::loadRemappedFiles (const std::string &file)
{
	string fullName = lookup(file, false, true, true);
	CIFile f;
	f.setCacheFileOnOpen (true);

	if (!f.open (fullName))
		return;

	char sTmp[514];
	string str;

	while (!f.eof())
	{
		f.getline(sTmp, 512);
		str = sTmp;
		std::string::size_type pos = str.find(',');
		if (pos != string::npos)
		{
			removeAllUnusedChar(str);
			if (!str.empty())
			{
				pos = str.find(',');
				remapFile( str.substr(0,pos), str.substr(pos+1, str.size()) );
			}
		}
	}
}


// ***************************************************************************
string CPath::lookup (const string &filename, bool throwException, bool displayWarning, bool lookupInLocalDirectory)
{
	return getInstance()->_FileContainer.lookup(filename, throwException, displayWarning, lookupInLocalDirectory);
}

string CFileContainer::lookup (const string &filenameArg, bool throwException, bool displayWarning, bool lookupInLocalDirectory)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/
	/*
		NB: CPath access static instance getInstance() of course, so user must ensure
		that no mutator is called while async loading
	*/


	// If the file already contains a @, it means that a lookup already proceed and returning a big file, do nothing
	if (filename.find ("@") != string::npos)
	{
		NL_DISPLAY_PATH("PATH: CPath::lookup(%s):	already found", filename.c_str());
		return filename;
	}

	// Try to find in the map directories

	// If filename contains a path, we get only the filename to look inside paths
	string str = CFile::getFilename(toLowerAscii(filename));

	// Remove end spaces
	while ((!str.empty()) && (str[str.size()-1] == ' '))
	{
		str.resize (str.size()-1);
	}

	map<string, string>::iterator itss = _RemappedFiles.find(str);
	if (itss != _RemappedFiles.end())
		str = itss->second;

	if (_MemoryCompressed)
	{
		CMCFileEntry *pMCFE = MCfind(str);
		// If found in the map, returns it
		if (pMCFE != nullptr)
		{
			string fname, path = SSMpath.get(pMCFE->idPath);
			if (pMCFE->Remapped)
				fname = CFile::getFilenameWithoutExtension(pMCFE->Name) + "." + SSMext.get(pMCFE->idExt);
			else
				fname = pMCFE->Name;

			NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the map directory: '%s'", fname.c_str(), path.c_str());
			return path + fname;
		}
	}
	else // NOT memory compressed
	{

		TFiles::iterator it = _Files.find (str);
		// If found in the map, returns it
		if (it != _Files.end())
		{
			string fname, path = SSMpath.get((*it).second.idPath);
			if (it->second.Remapped)
				fname = CFile::getFilenameWithoutExtension((*it).second.Name) + "." + SSMext.get((*it).second.idExt);
			else
				fname = (*it).second.Name;

			NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the map directory: '%s'", fname.c_str(), path.c_str());
			return path + fname;
		}
	}


	// Try to find in the alternative directories
	// str was lowercased for the indexed map; an alternative directory holds the real names, so the name as
	// given is probed too (a case-sensitive filesystem never matches an uppercase name through the lowercased one)
	string givenName = CFile::getFilename(filename);
	for (uint i = 0; i < _AlternativePaths.size(); i++)
	{
		string s = _AlternativePaths[i] + str;
		if ( CFile::fileExists(s) )
		{
			NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the alternative directory: '%s'", str.c_str(), s.c_str());
			return s;
		}
		if (givenName != str)
		{
			s = _AlternativePaths[i] + givenName;
			if ( CFile::fileExists(s) )
			{
				NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the alternative directory: '%s'", str.c_str(), s.c_str());
				return s;
			}
		}

		// try with the remapping
		for (uint j = 0; j < _Extensions.size(); j++)
		{
			if (toLowerAscii(CFile::getExtension (str)) == _Extensions[j].second)
			{
				string rs = _AlternativePaths[i] + CFile::getFilenameWithoutExtension (filename) + "." + _Extensions[j].first;
				if ( CFile::fileExists(rs) )
				{
					NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the alternative directory: '%s'", str.c_str(), rs.c_str());
					return rs;
				}
			}
		}
	}

	// Try to find in the current directory
	if ( lookupInLocalDirectory && CFile::fileExists(filename) )
	{
		NL_DISPLAY_PATH("PATH: CPath::lookup(%s): found in the current directory: '%s'", str.c_str(), filename.c_str());
		return filename;
	}

	// Not found
	if (displayWarning)
	{
		if(filename.empty())
			nlwarning ("PATH: Try to lookup for an empty filename. TODO: check why.");
		else
			nlwarning ("PATH: File (%s) not found (%s)", str.c_str(), filename.c_str());
	}

	if (throwException)
		throw EPathNotFound (filename);

	return "";
}

bool CPath::exists (const std::string &filename)
{
	return getInstance()->_FileContainer.exists(filename);
}

bool CFileContainer::exists (const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	// Try to find in the map directories
	string str = toLowerAscii(filename);

	// Remove end spaces
	while ((!str.empty()) && (str[str.size()-1] == ' '))
	{
		str.resize (str.size()-1);
	}

	if (_MemoryCompressed)
	{
		CMCFileEntry *pMCFE = MCfind(str);
		// If found in the vector, returns it
		if (pMCFE != nullptr)
			return true;
	}
	else
	{
		TFiles::iterator it = _Files.find (str);
		// If found in the map, returns it
		if (it != _Files.end())
			return true;
	}

	return false;
}

string CPath::standardizePath (const string &path, bool addFinalSlash)
{
	return getInstance()->_FileContainer.standardizePath(path, addFinalSlash);
}

string CFileContainer::standardizePath (const string &path, bool addFinalSlash)
{
	// check empty path
	if (path.empty())
		return "";

	string newPath(path);

	for (uint i = 0; i < path.size(); i++)
	{
		// don't transform the first \\ for windows network path
		if (path[i] == '\\')
			newPath[i] = '/';
	}

	// add terminal slash
	if (addFinalSlash && newPath[path.size()-1] != '/')
		newPath += '/';

	return newPath;
}

// replace / with backslash
std::string	CPath::standardizeDosPath (const std::string &path)
{
	return getInstance()->_FileContainer.standardizeDosPath(path);
}

std::string	CFileContainer::standardizeDosPath (const std::string &path)
{
	string newPath;

	for (uint i = 0; i < path.size(); i++)
	{
		if (path[i] == '/')
			newPath += '\\';
		// Yoyo: supress toLower. Not useful!?!
		/*else if (isupper(path[i]))
			newPath += tolower(path[i]);*/
		else
			newPath += path[i];
	}

	if (CFile::isExists(path) && CFile::isDirectory(path) && newPath[newPath.size()-1] != '\\')
		newPath += '\\';

	return newPath;
}


std::string CPath::getCurrentPath ()
{
	return getInstance()->_FileContainer.getCurrentPath();
}

std::string CFileContainer::getCurrentPath ()
{
#ifdef NL_OS_WINDOWS
	wchar_t buffer[1024];

	// no current directory: it was deleted, cannot be read, or its path is longer than the buffer
	if (_wgetcwd(buffer, 1024) == nullptr)
	{
		nlwarning("PATH: Can't get the current directory: (errno %d) %s", errno, strerror(errno));
		return std::string();
	}

	return standardizePath(wideToUtf8(buffer), false);
#else
	char buffer [1024];

	// no current directory: it was deleted, cannot be read, or its path is longer than the buffer
	if (getcwd(buffer, 1024) == nullptr)
	{
		nlwarning("PATH: Can't get the current directory: (errno %d) %s", errno, strerror(errno));
		return std::string();
	}

	return standardizePath(buffer, false);
#endif
}

bool CPath::setCurrentPath (const std::string &path)
{
	return getInstance()->_FileContainer.setCurrentPath(path);
}

bool CFileContainer::setCurrentPath (const std::string &path)
{
	int res;
	//nldebug("Change current path to '%s' (current path is '%s')", path.c_str(), getCurrentPath().c_str());
#ifdef NL_OS_WINDOWS
	res = _wchdir(nlUtf8ToWide(path));
#else
	res = chdir(path.c_str());
#endif
	if(res != 0) nlwarning("Cannot change current path to '%s' (current path is '%s') res: %d errno: %d (%s)", path.c_str(), getCurrentPath().c_str(), res, errno, strerror(errno));
	return res == 0;
}

std::string CPath::getFullPath (const std::string &path, bool addFinalSlash)
{
	return getInstance()->_FileContainer.getFullPath(path, addFinalSlash);
}

std::string CFileContainer::getFullPath (const std::string &pathArg, bool addFinalSlash)
{
	std::string path(CPath::mapProjectDrive(pathArg));
	string currentPath = standardizePath (getCurrentPath ());
	string sPath = standardizePath (path, addFinalSlash);

	// current path
	if (path.empty() || sPath == "." || sPath == "./")
	{
		return currentPath;
	}

	// windows full path
	if (path.size() >= 2 && path[1] == ':')
	{
		return sPath;
	}

	if (path.size() >= 2 && (path[0] == '/' || path[0] == '\\') && (path[1] == '/' || path[1] == '\\'))
	{
		return sPath;
	}


	// from root
	if (path [0] == '/' || path[0] == '\\')
	{
		if (currentPath.size() > 2 && currentPath[1] == ':')
		{
			return currentPath.substr(0,3) + sPath.substr(1);
		}
		else
		{
			return sPath;
		}
	}

	// default case
	return currentPath + sPath;
}



#ifdef NL_OS_WINDOWS
#	define dirent	WIN32_FIND_DATAW
#	define DIR		void

static string sDir;
static WIN32_FIND_DATAW findData;
static HANDLE hFind;

DIR *opendir (const char *path)
{
	nlassert (path != NULL);
	nlassert (path[0] != '\0');

	if (!CFile::isDirectory(path))
		return NULL;

	sDir = path;

	hFind = NULL;

	return (void *)1;
}

int closedir (DIR *dir)
{
	FindClose(hFind);
	return 0;
}

dirent *readdir (DIR *dir)
{
	// FIX : call to SetCurrentDirectory() and SetCurrentDirectory() removed to improve speed
	nlassert (!sDir.empty());

	// first visit in this directory : FindFirstFile()
	if (hFind == NULL)
	{
		hFind = FindFirstFileW(nlUtf8ToWide(CPath::standardizePath(sDir) + "*"), &findData);
	}
	// directory already visited : FindNextFile()
	else
	{
		if (!FindNextFileW (hFind, &findData))
			return NULL;
	}

	return &findData;
}


#endif // NL_OS_WINDOWS

#ifndef NL_OS_WINDOWS
string BasePathgetPathContent;
#endif

bool isdirectory (dirent *de)
{
	nlassert (de != NULL);
#ifdef NL_OS_WINDOWS
	return ((de->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) && ((de->dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) == 0);
#else
	//nlinfo ("isdirectory filename %s -> 0x%08x", de->d_name, de->d_type);
	// we can't use "de->d_type & DT_DIR" because it s always NULL on libc2.1
	//return (de->d_type & DT_DIR) != 0;

	return CFile::isDirectory (BasePathgetPathContent + de->d_name);

#endif // NL_OS_WINDOWS
}

bool isfile (dirent *de)
{
	nlassert (de != NULL);
#ifdef NL_OS_WINDOWS
	return ((de->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) && ((de->dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) == 0);
#else
	// we can't use "de->d_type & DT_DIR" because it s always NULL on libc2.1
	//return (de->d_type & DT_DIR) == 0;

	return !CFile::isDirectory (BasePathgetPathContent + de->d_name);

#endif // NL_OS_WINDOWS
}

string getname (dirent *de)
{
	nlassert (de != NULL);
#ifdef NL_OS_WINDOWS
	return wideToUtf8(de->cFileName);
#else
	return de->d_name;
#endif // NL_OS_WINDOWS
}

void CPath::getPathContent (const string &path, bool recurse, bool wantDir, bool wantFile, vector<string> &result, class IProgressCallback *progressCallBack, bool showEverything)
{
	getInstance()->_FileContainer.getPathContent(path, recurse, wantDir, wantFile, result, progressCallBack, showEverything);

	sort(result.begin(), result.end());
}

void CFileContainer::getPathContent (const string &pathArg, bool recurse, bool wantDir, bool wantFile, vector<string> &result, class IProgressCallback *progressCallBack, bool showEverything)
{
	std::string path(CPath::mapProjectDrive(pathArg));
	if(	path.empty() )
	{
		NL_DISPLAY_PATH("PATH: CPath::getPathContent(): Empty input Path");
		return;
	}

#ifndef NL_OS_WINDOWS
	BasePathgetPathContent = CPath::standardizePath (path);
#endif

	DIR *dir = opendir (path.c_str());

	if (dir == nullptr)
	{
		NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): could not open the directory", path.c_str(), recurse, wantDir, wantFile);
		return;
	}

	// contains path that we have to recurs into
	vector<string> recursPath;

	for(;;)
	{
		dirent *de = readdir(dir);
		if (de == nullptr)
		{
			NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): end of directory", path.c_str(), recurse, wantDir, wantFile);
			break;
		}

		string fn = getname (de);

		// skip . and ..
		if (fn == "." || fn == "..")
			continue;

		if (isdirectory(de))
		{
			// skip CVS, .svn and .hg directory
			if ((!showEverything) && (fn == "CVS" || fn == ".svn" || fn == ".hg" || fn == ".git"))
			{
				NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): skip '%s' directory", path.c_str(), recurse, wantDir, wantFile, fn.c_str());
				continue;
			}

			string stdName = standardizePath(standardizePath(path) + fn);
			if (recurse)
			{
				NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): need to recurse into '%s'", path.c_str(), recurse, wantDir, wantFile, stdName.c_str());
				recursPath.push_back (stdName);
			}

			if (wantDir)
			{
				NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): adding path '%s'", path.c_str(), recurse, wantDir, wantFile, stdName.c_str());
				result.push_back (stdName);
			}
		}

		if (wantFile && isfile(de))
		{
			if ( (!showEverything) && (fn.size() >= 4 && fn.substr (fn.size()-4) == ".log"))
			{
				NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): skip *.log files (%s)", path.c_str(), recurse, wantDir, wantFile, fn.c_str());
				continue;
			}

			string stdName = standardizePath(path) + getname(de);

			NL_DISPLAY_PATH("PATH: CPath::getPathContent(%s, %d, %d, %d): adding file '%s'", path.c_str(), recurse, wantDir, wantFile, stdName.c_str());
			result.push_back (stdName);
		}
	}

	closedir (dir);

#ifndef NL_OS_WINDOWS
	BasePathgetPathContent.clear();
#endif

	// let's recurse
	for (uint i = 0; i < recursPath.size (); i++)
	{
		// Progress bar
		if (progressCallBack)
		{
			progressCallBack->progress ((float)i/(float)recursPath.size ());
			progressCallBack->pushCropedValues ((float)i/(float)recursPath.size (), (float)(i+1)/(float)recursPath.size ());
		}

		getPathContent (recursPath[i], recurse, wantDir, wantFile, result, progressCallBack, showEverything);

		// Progress bar
		if (progressCallBack)
		{
			progressCallBack->popCropedValues ();
		}
	}
}

void CPath::removeAllAlternativeSearchPath ()
{
	getInstance()->_FileContainer.removeAllAlternativeSearchPath();
}

void CFileContainer::removeAllAlternativeSearchPath ()
{
	_AlternativePaths.clear ();
	NL_DISPLAY_PATH("PATH: CPath::RemoveAllAternativeSearchPath(): removed");
}

bool CPath::isAlternativeSearchPath(const std::string &path)
{
	return getInstance()->_FileContainer.isAlternativeSearchPath(path);
}

bool CFileContainer::isAlternativeSearchPath(const std::string &path)
{
	std::string newPath = standardizePath(path);
	return std::find(_AlternativePaths.begin(), _AlternativePaths.end(), newPath) != _AlternativePaths.end();
}

bool CPath::removeAlternativeSearchPath(const std::string &path)
{
	return getInstance()->_FileContainer.removeAlternativeSearchPath(path);
}

bool CFileContainer::removeAlternativeSearchPath(const std::string &path)
{
	std::string newPath = standardizePath(path);
	std::vector<std::string>::iterator it = std::find(_AlternativePaths.begin(), _AlternativePaths.end(), newPath);
	if (it == _AlternativePaths.end())
		return false;
	_AlternativePaths.erase(it);
	NL_DISPLAY_PATH("PATH: CPath::removeAlternativeSearchPath(%s): removed", newPath.c_str());
	return true;
}


void CPath::addSearchPath (const string &path, bool recurse, bool alternative, class IProgressCallback *progressCallBack)
{
	getInstance()->_FileContainer.addSearchPath(path, recurse, alternative, progressCallBack);
}

void CFileContainer::addSearchPath (const string &pathArg, bool recurse, bool alternative, class IProgressCallback *progressCallBack)
{
	std::string path(CPath::mapProjectDrive(pathArg));
	//H_AUTO_INST(addSearchPath);

	nlassert(!_MemoryCompressed);

	// check empty directory
	if (path.empty())
	{
		nlwarning ("PATH: CPath::addSearchPath(%s, %s, %s): can't add empty directory, skip it",
			path.c_str(),
			recurse ? "recursive" : "not recursive",
			alternative ? "alternative" : "not alternative");
		return;
	}

	// check if it s a directory
	if (!CFile::isDirectory (path))
	{
		nlinfo ("PATH: CPath::addSearchPath(%s, %s, %s): '%s' is not a directory, I'll call addSearchFile()",
			path.c_str(),
			recurse ? "recursive" : "not recursive",
			alternative ? "alternative" : "not alternative",
			path.c_str());
		addSearchFile (path, false, "", progressCallBack);
		return;
	}

	string newPath = standardizePath(path);

	// check if it s a directory
	if (!CFile::isExists (newPath))
	{
		nlwarning ("PATH: CPath::addSearchPath(%s, %s, %s): '%s' is not found, skip it",
			path.c_str(),
			recurse ? "recursive" : "not recursive",
			alternative ? "alternative" : "not alternative",
			newPath.c_str());
		return;
	}

	nlinfo ("PATH: CPath::addSearchPath(%s, %d, %d): adding the path '%s'", path.c_str(), recurse, alternative, newPath.c_str());

	NL_DISPLAY_PATH("PATH: CPath::addSearchPath(%s, %d, %d): try to add '%s'", path.c_str(), recurse, alternative, newPath.c_str());

	if (alternative)
	{
		vector<string> pathsToProcess;

		// add the current path
		pathsToProcess.push_back (newPath);

		if (recurse)
		{
			// find all path and subpath
			getPathContent (newPath, recurse, true, false, pathsToProcess, progressCallBack);

			// sort files
			sort(pathsToProcess.begin(), pathsToProcess.end());
		}

		for (uint p = 0; p < pathsToProcess.size(); p++)
		{
			// check if the path not already in the vector
			uint i;
			for (i = 0; i < _AlternativePaths.size(); i++)
			{
				if (_AlternativePaths[i] == pathsToProcess[p])
					break;
			}
			if (i == _AlternativePaths.size())
			{
				// add them in the alternative directory
				_AlternativePaths.push_back (pathsToProcess[p]);
				NL_DISPLAY_PATH("PATH: CPath::addSearchPath(%s, %s, %s): path '%s' added",
					newPath.c_str(),
					recurse ? "recursive" : "not recursive",
					alternative ? "alternative" : "not alternative",
					pathsToProcess[p].c_str());
			}
			else
			{
				nlwarning ("PATH: CPath::addSearchPath(%s, %s, %s): path '%s' already added",
					newPath.c_str(),
					recurse ? "recursive" : "not recursive",
					alternative ? "alternative" : "not alternative",
					pathsToProcess[p].c_str());
			}
		}
	}
	else
	{
		vector<string> filesToProcess;

		// Progress bar
		if (progressCallBack)
		{
			progressCallBack->progress (0);
			progressCallBack->pushCropedValues (0, 0.5f);
		}

		// find all files in the path and subpaths
		getPathContent (newPath, recurse, false, true, filesToProcess, progressCallBack);

		// sort files
		sort(filesToProcess.begin(), filesToProcess.end());

		// Progress bar
		if (progressCallBack)
		{
			progressCallBack->popCropedValues ();
			progressCallBack->progress (0.5);
			progressCallBack->pushCropedValues (0.5f, 1);
		}

		// add them in the map
		for (uint f = 0; f < filesToProcess.size(); f++)
		{
			// Progree bar
			if (progressCallBack)
			{
				progressCallBack->progress ((float)f/(float)filesToProcess.size());
				progressCallBack->pushCropedValues ((float)f/(float)filesToProcess.size(), (float)(f+1)/(float)filesToProcess.size());
			}

			string filename = CFile::getFilename (filesToProcess[f]);
			string filepath = CFile::getPath (filesToProcess[f]);
//			insertFileInMap (filename, filepath, false, CFile::getExtension(filename));
			addSearchFile (filesToProcess[f], false, "", progressCallBack);

			// Progress bar
			if (progressCallBack)
			{
				progressCallBack->popCropedValues ();
			}
		}

		// Progress bar
		if (progressCallBack)
		{
			progressCallBack->popCropedValues ();
		}
	}
}

void CPath::addSearchFile (const string &file, bool remap, const string &virtual_ext, NLMISC::IProgressCallback *progressCallBack)
{
	getInstance()->_FileContainer.addSearchFile(file, remap, virtual_ext, progressCallBack);
}

void CFileContainer::addSearchFile (const string &fileArg, bool remap, const string &virtual_ext, NLMISC::IProgressCallback *progressCallBack)
{
	std::string file(CPath::mapProjectDrive(fileArg));
	nlassert(!_MemoryCompressed);

	string newFile = standardizePath(file, false);

	// check empty file
	if (newFile.empty())
	{
		nlwarning ("PATH: CPath::addSearchFile(%s, %d, '%s'): can't add empty file, skip it", file.c_str(), remap, virtual_ext.c_str());
		return;
	}

	// check if the file exists
	if (!CFile::isExists (newFile))
	{
		nlwarning ("PATH: CPath::addSearchFile(%s, %d, '%s'): '%s' is not found, skip it (current dir is '%s'",
			file.c_str(),
			remap,
			virtual_ext.c_str(),
			newFile.c_str(),
			CPath::getCurrentPath().c_str());
		return;
	}

	// check if it s a file
	if (CFile::isDirectory (newFile))
	{
		nlwarning ("PATH: CPath::addSearchFile(%s, %d, '%s'): '%s' is not a file, skip it",
			file.c_str(),
			remap,
			virtual_ext.c_str(),
			newFile.c_str());
		return;
	}

	std::string fileExtension = CFile::getExtension(newFile);

	// check if it s a big file
	if (fileExtension == "bnp")
	{
		NL_DISPLAY_PATH ("PATH: CPath::addSearchFile(%s, %d, '%s'): '%s' is a big file, add it", file.c_str(), remap, virtual_ext.c_str(), newFile.c_str());
		addSearchBigFile(file, false, false, progressCallBack);
		return;
	}

	// check if it s a streamed package
	if (fileExtension == "snp")
	{
		NL_DISPLAY_PATH ("PATH: CPath::addSearchStreamedPackage(%s, %d, '%s'): '%s' is a streamed package, add it", file.c_str(), remap, virtual_ext.c_str(), newFile.c_str());
		addSearchStreamedPackage(file, false, false, progressCallBack);
		return;
	}

	// check if it s an xml pack file
	if (fileExtension == "xml_pack")
	{
		NL_DISPLAY_PATH ("PATH: CPath::addSearchFile(%s, %d, '%s'): '%s' is an xml pack file, add it", file.c_str(), remap, virtual_ext.c_str(), newFile.c_str());
		addSearchXmlpackFile(file, false, false, progressCallBack);
		return;
	}

	string filenamewoext = CFile::getFilenameWithoutExtension (newFile);
	string filename, ext;

	if (virtual_ext.empty())
	{
		filename = CFile::getFilename (newFile);
		ext = CFile::getExtension (filename);
	}
	else
	{
		filename = filenamewoext + "." + virtual_ext;
		ext = CFile::getExtension (newFile);
	}

	insertFileInMap (filename, newFile, remap, ext);

	if (!remap && !ext.empty())
	{
		// now, we have to see extension and insert in the map the remapped files
		for (uint i = 0; i < _Extensions.size (); i++)
		{
			if (_Extensions[i].first == toLowerAscii(ext))
			{
				// need to remap
				addSearchFile (newFile, true, _Extensions[i].second, progressCallBack);
			}
		}
	}
}

void CPath::addSearchListFile (const string &filename, bool recurse, bool alternative)
{
	getInstance()->_FileContainer.addSearchListFile(filename, recurse, alternative);
}

void CFileContainer::addSearchListFile (const string &filenameArg, bool recurse, bool alternative)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	// check empty file
	if (filename.empty())
	{
		nlwarning ("PATH: CPath::addSearchListFile(%s, %d, %d): can't add empty file, skip it", filename.c_str(), recurse, alternative);
		return;
	}

	// check if the file exists
	if (!CFile::isExists (filename))
	{
		nlwarning ("PATH: CPath::addSearchListFile(%s, %d, %d): '%s' is not found, skip it", filename.c_str(), recurse, alternative, filename.c_str());
		return;
	}

	// check if it s a file
	if (CFile::isDirectory (filename))
	{
		nlwarning ("PATH: CPath::addSearchListFile(%s, %d, %d): '%s' is not a file, skip it", filename.c_str(), recurse, alternative, filename.c_str());
		return;
	}

	// TODO read the file and add files that are inside
}

// WARNING : recurse is not used
void CPath::addSearchBigFile (const string &sBigFilename, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	getInstance()->_FileContainer.addSearchBigFile(sBigFilename, recurse, alternative, progressCallBack);
}

void CFileContainer::addSearchBigFile (const string &sBigFilenameArg, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	std::string sBigFilename(CPath::mapProjectDrive(sBigFilenameArg));
	// Check if filename is not empty
	if (sBigFilename.empty())
	{
		nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): can't add empty file, skip it", sBigFilename.c_str(), recurse, alternative);
		return;
	}
	// Check if the file exists
	if (!CFile::isExists (sBigFilename))
	{
		nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): '%s' is not found, skip it", sBigFilename.c_str(), recurse, alternative, sBigFilename.c_str());
		return;
	}
	// Check if it s a file
	if (CFile::isDirectory (sBigFilename))
	{
		nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): '%s' is not a file, skip it", sBigFilename.c_str(), recurse, alternative, sBigFilename.c_str());
		return;
	}
	// Open and read the big file header
	nlassert(!_MemoryCompressed);

	FILE *Handle = nlfopen (sBigFilename, "rb");
	if (Handle == nullptr)
	{
		nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): can't open file, skip it", sBigFilename.c_str(), recurse, alternative);
		return;
	}

	// add the link with the CBigFile singleton
	if (CBigFile::getInstance().add (sBigFilename, BF_ALWAYS_OPENED | BF_CACHE_FILE_ON_OPEN))
	{
		// also add the bigfile name in the map to retrieve the full path of a .bnp when we want modification date of the bnp for example
		insertFileInMap (CFile::getFilename (sBigFilename), sBigFilename, false, CFile::getExtension(sBigFilename));

		// parse the big file to add file in the map
		uint32 nFileSize=CFile::getFileSize (Handle);
		//nlfseek64 (Handle, 0, SEEK_END);
		//uint32 nFileSize = ftell (Handle);
		nlfseek64 (Handle, nFileSize-4, SEEK_SET);
		uint32 nOffsetFromBeginning;
		if (fread (&nOffsetFromBeginning, sizeof(uint32), 1, Handle) != 1)
		{
			fclose(Handle);
			return;
		}

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nOffsetFromBeginning);
#endif

		nlfseek64 (Handle, nOffsetFromBeginning, SEEK_SET);
		uint32 nNbFile;
		if (fread (&nNbFile, sizeof(uint32), 1, Handle) != 1)
		{
			fclose(Handle);
			return;
		}

#ifdef NL_BIG_ENDIAN
		NLMISC_BSWAP32(nNbFile);
#endif

		for (uint32 i = 0; i < nNbFile; ++i)
		{
			// Progress bar
			if (progressCallBack)
			{
				progressCallBack->progress ((float)i/(float)nNbFile);
				progressCallBack->pushCropedValues ((float)i/(float)nNbFile, (float)(i+1)/(float)nNbFile);
			}

			char FileName[256];
			uint8 nStringSize;
			if (fread (&nStringSize, 1, 1, Handle) != 1)
			{
				fclose(Handle);
				return;
			}
			if (nStringSize)
			{
				if (fread(FileName, 1, nStringSize, Handle) != nStringSize)
				{
					fclose(Handle);
					return;
				}
			}
			FileName[nStringSize] = 0;
			uint32 nFileSize2;
			if (fread (&nFileSize2, sizeof(uint32), 1, Handle) != 1)
			{
				fclose(Handle);
				return;
			}

#ifdef NL_BIG_ENDIAN
			NLMISC_BSWAP32(nFileSize2);
#endif

			uint32 nFilePos;
			if (fread (&nFilePos, sizeof(uint32), 1, Handle) != 1)
			{
				fclose(Handle);
				return;
			}

#ifdef NL_BIG_ENDIAN
			NLMISC_BSWAP32(nFilePos);
#endif

			string sTmp = toLowerAscii(string(FileName));
			if (sTmp.empty())
			{
				nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): can't add empty file, skip it", sBigFilename.c_str(), recurse, alternative);
				continue;
			}
			string bigfilenamealone = CFile::getFilename (sBigFilename);
			string filenamewoext = CFile::getFilenameWithoutExtension (sTmp);
			string ext = toLowerAscii(CFile::getExtension(sTmp));

			insertFileInMap (sTmp, bigfilenamealone + "@" + sTmp, false, ext);

			for (uint j = 0; j < _Extensions.size (); j++)
			{
				if (_Extensions[j].first == ext)
				{
					// need to remap
					insertFileInMap (filenamewoext+"."+_Extensions[j].second,
									bigfilenamealone + "@" + sTmp,
									true,
									_Extensions[j].first);
				}
			}

			// Progress bar
			if (progressCallBack)
			{
				progressCallBack->popCropedValues ();
			}
		}
	}
	else
	{
		nlwarning ("PATH: CPath::addSearchBigFile(%s, %d, %d): can't add the big file", sBigFilename.c_str(), recurse, alternative);
	}

	fclose (Handle);
}

void CPath::addSearchStreamedPackage (const string &filename, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	getInstance()->_FileContainer.addSearchBigFile(filename, recurse, alternative, progressCallBack);
}

void CFileContainer::addSearchStreamedPackage (const string &filenameArg, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	// Check if filename is not empty
	if (filename.empty())
	{
		nlwarning ("PATH: CPath::addSearchStreamedPackage(%s, %d, %d): can't add empty file, skip it", filename.c_str(), recurse, alternative);
		return;
	}
	// Check if the file exists
	if (!CFile::isExists(filename))
	{
		nlwarning ("PATH: CPath::addSearchStreamedPackage(%s, %d, %d): '%s' is not found, skip it", filename.c_str(), recurse, alternative, filename.c_str());
		return;
	}
	// Check if it s a file
	if (CFile::isDirectory(filename))
	{
		nlwarning ("PATH: CPath::addSearchStreamedPackage(%s, %d, %d): '%s' is not a file, skip it", filename.c_str(), recurse, alternative, filename.c_str());
		return;
	}

	// Add the file itself
	std::string packname = NLMISC::toLowerAscii(CFile::getFilename(filename));
	insertFileInMap(packname, filename, false, CFile::getExtension(filename));

	// Add the package to the package manager
	if (CStreamedPackageManager::getInstance().loadPackage(filename))
	{
		std::vector<std::string> fileNames;
		CStreamedPackageManager::getInstance().list(fileNames, packname);

		for (std::vector<std::string>::iterator it(fileNames.begin()), end(fileNames.end()); it != end; ++it)
		{
			// Add the file to the lookup
			std::string filePackageName = packname + "@" + (*it);
			// nldebug("Insert '%s'", filePackageName.c_str());
			insertFileInMap((*it), filePackageName, false, CFile::getExtension(*it));

			// Remapped extensions
			std::string ext = CFile::getExtension(*it);
			for (uint j = 0; j < _Extensions.size (); j++)
			{
				if (_Extensions[j].first == ext)
				{
					// Need to remap
					insertFileInMap(CFile::getFilenameWithoutExtension(*it) + "." + _Extensions[j].second,
						filePackageName, true, _Extensions[j].first);
				}
			}
		}
	}
}

// WARNING : recurse is not used
void CPath::addSearchXmlpackFile (const string &sXmlpackFilename, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	getInstance()->_FileContainer.addSearchXmlpackFile(sXmlpackFilename, recurse, alternative, progressCallBack);
}

void CFileContainer::addSearchXmlpackFile (const string &sXmlpackFilenameArg, bool recurse, bool alternative, NLMISC::IProgressCallback *progressCallBack)
{
	std::string sXmlpackFilename(CPath::mapProjectDrive(sXmlpackFilenameArg));
	// Check if filename is not empty
	if (sXmlpackFilename.empty())
	{
		nlwarning ("PATH: CPath::addSearchXmlpackFile(%s, %d, %d): can't add empty file, skip it", sXmlpackFilename.c_str(), recurse, alternative);
		return;
	}
	// Check if the file exists
	if (!CFile::isExists (sXmlpackFilename))
	{
		nlwarning ("PATH: CPath::addSearchXmlpackFile(%s, %d, %d): '%s' is not found, skip it", sXmlpackFilename.c_str(), recurse, alternative, sXmlpackFilename.c_str());
		return;
	}
	// Check if it s a file
	if (CFile::isDirectory (sXmlpackFilename))
	{
		nlwarning ("PATH: CPath::addSearchXmlpackFile(%s, %d, %d): '%s' is not a file, skip it", sXmlpackFilename.c_str(), recurse, alternative, sXmlpackFilename.c_str());
		return;
	}
	// Open and read the xmlpack file header

	FILE *Handle = nlfopen (sXmlpackFilename, "rb");
	if (Handle == nullptr)
	{
		nlwarning ("PATH: CPath::addSearchXmlpackFile(%s, %d, %d): can't open file, skip it", sXmlpackFilename.c_str(), recurse, alternative);
		return;
	}

	// add the link with the CXMLPack singleton
	if (CXMLPack::getInstance().add (sXmlpackFilename))
	{
		// also add the xmlpack file name in the map to retrieve the full path of a .xml_pack when we want modification date of the xml_pack for example
		insertFileInMap (sXmlpackFilename, sXmlpackFilename, false, CFile::getExtension(sXmlpackFilename));


		vector<string>	filenames;
		CXMLPack::getInstance().list(sXmlpackFilename, filenames);

		for (uint i=0; i<filenames.size(); ++i)
		{
			// Progress bar
			if (progressCallBack)
			{
				progressCallBack->progress ((float)i/(float)filenames.size());
				progressCallBack->pushCropedValues ((float)i/(float)filenames.size(), (float)(i+1)/(float)filenames.size());
			}

			string packfilenamealone = sXmlpackFilename;
			string filenamewoext = CFile::getFilenameWithoutExtension (filenames[i]);
			string ext = toLowerAscii(CFile::getExtension(filenames[i]));

			insertFileInMap (filenames[i], packfilenamealone + "@@" + filenames[i], false, ext);

			for (uint j = 0; j < _Extensions.size (); j++)
			{
				if (_Extensions[j].first == ext)
				{
					// need to remap
					insertFileInMap (filenamewoext+"."+_Extensions[j].second,
									packfilenamealone + "@@" + filenames[i],
									true,
									_Extensions[j].first);
				}
			}

			// Progress bar
			if (progressCallBack)
			{
				progressCallBack->popCropedValues ();
			}
		}
	}
	else
	{
		nlwarning ("PATH: CPath::addSearchXmlpackFile(%s, %d, %d): can't add the xml pack file", sXmlpackFilename.c_str(), recurse, alternative);
	}

	fclose (Handle);
}

void CPath::addIgnoredDoubleFile(const std::string &ignoredFile)
{
	getInstance()->_FileContainer.addIgnoredDoubleFile(ignoredFile);
}

void CFileContainer::addIgnoredDoubleFile(const std::string &ignoredFile)
{
	IgnoredFiles.push_back(ignoredFile);
}

void CFileContainer::insertFileInMap (const string &filename, const string &filepath, bool remap, const string &extension)
{
	nlassert(!_MemoryCompressed);
	// find if the file already exist
	TFiles::iterator it = _Files.find (toLowerAscii(filename));
	if (it != _Files.end ())
	{
		string path = SSMpath.get((*it).second.idPath);
		if (path.find("@") != string::npos && filepath.find("@") == string::npos)
		{
			// if there's a file in a big file and a file in a path, the file in path wins
			// replace with the new one
			nlinfo ("PATH: CPath::insertFileInMap(%s, %s, %d, %s): already inserted from '%s' but special case so override it", filename.c_str(), filepath.c_str(), remap, extension.c_str(), path.c_str());
			string sTmp = filepath.substr(0,filepath.rfind('/')+1);
			(*it).second.idPath = SSMpath.add(sTmp);
			(*it).second.Remapped = remap;
			(*it).second.idExt = SSMext.add(extension);
			(*it).second.Name = filename;
		}
		else
		{
			for(uint i = 0; i < IgnoredFiles.size(); i++)
			{
				// if we don't want to display a warning, skip it
				if(filename == IgnoredFiles[i])
					return;
			}
			// if the path is the same, don't warn
			string path2 = SSMpath.get((*it).second.idPath);
			string sPathOnly;
			if(filepath.rfind("@@") != string::npos)
				sPathOnly = filepath.substr(0,filepath.rfind("@@")+2);
			else if(filepath.rfind('@') != string::npos)
				sPathOnly = filepath.substr(0,filepath.rfind('@')+1);
			else
				sPathOnly = CFile::getPath(filepath);

			if (path2 == sPathOnly)
				return;
			nlwarning ("PATH: CPath::insertFileInMap(%s, %s, %d, %s): already inserted from '%s', skip it",
				filename.c_str(),
				filepath.c_str(),
				remap,
				extension.c_str(),
				path2.c_str());
		}
	}
	else
	{
		CFileEntry fe;
		fe.idExt = SSMext.add(extension);
		fe.Remapped = remap;
		string sTmp;
		if (filepath.find("@") == string::npos)
			sTmp = filepath.substr(0,filepath.rfind('/')+1);
		else if (filepath.find("@@") != string::npos)
			sTmp = filepath.substr(0,filepath.rfind("@@")+2);
		else
			sTmp = filepath.substr(0,filepath.rfind('@')+1);

		fe.idPath = SSMpath.add(sTmp);
		fe.Name = filename;

		_Files.insert (make_pair(toLowerAscii(filename), fe));
		NL_DISPLAY_PATH("PATH: CPath::insertFileInMap(%s, %s, %d, %s): added", toLowerAscii(filename).c_str(), filepath.c_str(), remap, toLowerAscii(extension).c_str());
	}
}

void CPath::display ()
{
	getInstance()->_FileContainer.display();
}

void CFileContainer::display ()
{
	nlinfo ("PATH: Contents of the map:");
	nlinfo ("PATH: %-25s %-5s %-5s %s", "filename", "ext", "remap", "full path");
	nlinfo ("PATH: ----------------------------------------------------");
	if (_MemoryCompressed)
	{
		for (uint i = 0; i < _MCFiles.size(); ++i)
		{
			const CMCFileEntry &fe = _MCFiles[i];
			string ext = SSMext.get(fe.idExt);
			string path = SSMpath.get(fe.idPath);
			nlinfo ("PATH: %-25s %-5s %-5d %s", fe.Name, ext.c_str(), fe.Remapped, path.c_str());
		}
	}
	else
	{
		for (TFiles::iterator it = _Files.begin(); it != _Files.end (); it++)
		{
			string ext = SSMext.get((*it).second.idExt);
			string path = SSMpath.get((*it).second.idPath);
			nlinfo ("PATH: %-25s %-5s %-5d %s", (*it).first.c_str(), ext.c_str(), (*it).second.Remapped, path.c_str());
		}
	}
	nlinfo ("PATH: ");
	nlinfo ("PATH: Contents of the alternative directory:");
	for (uint i = 0; i < _AlternativePaths.size(); i++)
	{
		nlinfo ("PATH: '%s'", _AlternativePaths[i].c_str ());
	}
	nlinfo ("PATH: ");
	nlinfo ("PATH: Contents of the remapped entension table:");
	for (uint j = 0; j < _Extensions.size(); j++)
	{
		nlinfo ("PATH: '%s' -> '%s'", _Extensions[j].first.c_str (), _Extensions[j].second.c_str ());
	}
	nlinfo ("PATH: End of display");
}

void CPath::removeBigFiles(const std::vector<std::string> &bnpFilenames)
{
	getInstance()->_FileContainer.removeBigFiles(bnpFilenames);
}

void CFileContainer::removeBigFiles(const std::vector<std::string> &bnpFilenames)
{
	nlassert(!isMemoryCompressed());
	CHashSet<TSStringId> bnpStrIds;
	TFiles::iterator fileIt, fileCurrIt;
	for (uint k = 0; k < bnpFilenames.size(); ++k)
	{
		std::string completeBNPName = toLowerAscii(bnpFilenames[k]) + "@";
		if (SSMpath.isAdded(completeBNPName))
		{
			bnpStrIds.insert(SSMpath.add(completeBNPName));
		}
		CBigFile::getInstance().remove(bnpFilenames[k]);
		fileIt = _Files.find(toLowerAscii(bnpFilenames[k]));
		if (fileIt != _Files.end())
		{
			_Files.erase(fileIt);
		}
	}
	if (bnpStrIds.empty()) return;
	//	remove remapped files
	std::map<std::string, std::string>::iterator remapIt, remapCurrIt;
	for(remapIt = _RemappedFiles.begin(); remapIt != _RemappedFiles.end();)
	{
		remapCurrIt = remapIt;
		++ remapIt;
		const std::string &filename = remapCurrIt->second;
		fileIt = _Files.find(filename);
		if (fileIt != _Files.end())
		{
			if (bnpStrIds.count(fileIt->second.idPath))
			{
				_Files.erase(fileIt);
				_RemappedFiles.erase(remapCurrIt);
			}
		}
	}
	//	remove file entries
	for(fileIt = _Files.begin(); fileIt != _Files.end();)
	{
		fileCurrIt = fileIt;
		++ fileIt;
		if (bnpStrIds.count(fileCurrIt->second.idPath))
		{
			_Files.erase(fileCurrIt);
		}
	}


}


void CPath::memoryCompress()
{
	getInstance()->_FileContainer.memoryCompress();
}

void CFileContainer::memoryCompress()
{

	SSMext.memoryCompress();
	SSMpath.memoryCompress();
	uint nDbg = (uint)_Files.size();
	uint nDbg2 = SSMext.getCount();
	uint nDbg3 = SSMpath.getCount();
	nlinfo ("PATH: Number of file: %d, extension: %d, path: %d", nDbg, nDbg2, nDbg3);

	// Convert from _Files to _MCFiles
	uint nSize = 0, nNb = 0;
	TFiles::iterator it = _Files.begin();
	while (it != _Files.end())
	{
		string sTmp = SSMpath.get(it->second.idPath);
		if ((sTmp.find("@@") == string::npos) && (sTmp.find('@') != string::npos) && (sTmp.find("snp@") == string::npos) && !it->second.Remapped)
		{
			// This is a file included in a bigfile (so the name is in the bigfile manager)
		}
		else
		{
			nSize += (uint)it->second.Name.size() + 1;
		}
		nNb++;
		it++;
	}

	_AllFileNames = new char[nSize];
	memset(_AllFileNames, 0, nSize);
	_MCFiles.resize(nNb);

	it = _Files.begin();
	nSize = 0;
	nNb = 0;
	while (it != _Files.end())
	{
		CFileEntry &rFE = it->second;
		string sTmp = SSMpath.get(rFE.idPath);
		if ((sTmp.find("@") == string::npos) || (sTmp.find("@@") != string::npos) || (sTmp.find("snp@") != string::npos) || rFE.Remapped)
		{
			strcpy(_AllFileNames+nSize, rFE.Name.c_str());
			_MCFiles[nNb].Name = _AllFileNames+nSize;
			nSize += (uint)rFE.Name.size() + 1;
		}
		else
		{
			// This is a file included in a bigfile (so the name is in the bigfile manager)
			sTmp = sTmp.substr(0, sTmp.size()-1);
			_MCFiles[nNb].Name = CBigFile::getInstance().getFileNamePtr(rFE.Name, sTmp);
			if (_MCFiles[nNb].Name == nullptr)
			{
				nlerror("memoryCompress: failed to find named file in big file: %s",SSMpath.get(rFE.idPath));
			}
		}

		_MCFiles[nNb].idExt = rFE.idExt;
		_MCFiles[nNb].idPath = rFE.idPath;
		_MCFiles[nNb].Remapped = rFE.Remapped;

		nNb++;
		it++;
	}

	contReset(_Files);
	_MemoryCompressed = true;
}

void CPath::memoryUncompress()
{
	getInstance()->_FileContainer.memoryUncompress();
}

void CFileContainer::memoryUncompress()
{
	SSMext.memoryUncompress();
	SSMpath.memoryUncompress();
	for(std::vector<CMCFileEntry>::iterator it = _MCFiles.begin(); it != _MCFiles.end(); ++it)
	{
		CFileEntry fe;
		fe.Name = it->Name;
		fe.idExt = it->idExt;
		fe.idPath = it->idPath;
		fe.Remapped = it->Remapped;

		_Files[toLowerAscii(CFile::getFilename(fe.Name))] = fe;
	}
	contReset(_MCFiles);
	delete[] _AllFileNames;
	_AllFileNames = nullptr;
	_MemoryCompressed = false;
}

std::string CPath::getWindowsDirectory()
{
	return getInstance()->_FileContainer.getWindowsDirectory();
}

std::string CFileContainer::getWindowsDirectory()
{
#ifndef NL_OS_WINDOWS
	nlwarning("not a ms windows platform");
	return "";
#else
	wchar_t winDir[MAX_PATH];
	UINT numChar = GetWindowsDirectoryW(winDir, MAX_PATH);
	if (numChar > MAX_PATH || numChar == 0)
	{
		nlwarning("Couldn't retrieve windows directory");
		return "";
	}
	return CPath::standardizePath(wideToUtf8(winDir));
#endif
}

std::string CPath::getApplicationDirectory(const std::string &appName, bool local)
{
	return getInstance()->_FileContainer.getApplicationDirectory(appName, local);
}

std::string CFileContainer::getApplicationDirectory(const std::string &appName, bool local)
{
	static std::string appPaths[2];

	std::string &appPath = appPaths[local ? 1 : 0];

	if (appPath.empty())
	{
#ifdef NL_OS_WINDOWS
		wchar_t buffer[MAX_PATH];
#ifdef CSIDL_LOCAL_APPDATA
		if (local)
		{
			SHGetSpecialFolderPathW(NULL, buffer, CSIDL_LOCAL_APPDATA, TRUE);
		}
		else
#endif
		{
			SHGetSpecialFolderPathW(NULL, buffer, CSIDL_APPDATA, TRUE);
		}
		appPath = CPath::standardizePath(wideToUtf8(buffer));
#else
		// get user home directory from HOME environment variable
		const char* homePath = getenv("HOME");
		appPath = CPath::standardizePath(homePath ? homePath : ".");

#if defined(NL_OS_MAC)
		appPath += "Library/Application Support/";
#else
		// recommended for applications data that are owned by user
		appPath += ".local/share/";
#endif
#endif
	}

	return CPath::standardizePath(appPath + appName);
}

std::string CPath::getTemporaryDirectory()
{
	return getInstance()->_FileContainer.getTemporaryDirectory();
}

std::string CFileContainer::getTemporaryDirectory()
{
	static std::string path;
	if (path.empty())
	{
		std::string tempDir;

#ifdef NL_OS_WINDOWS
		// in UTF-8: getenv gives the variable in the code page of the system, without the letters that page lacks
		const wchar_t *temp = _wgetenv(L"TEMP");
		const wchar_t *tmp = _wgetenv(L"TMP");

		if (temp)
			tempDir = wideToUtf8(temp);

		if (tempDir.empty() && tmp)
			tempDir = wideToUtf8(tmp);
#else
		const char *temp = getenv("TEMP");
		const char *tmp = getenv("TMP");

		if (temp)
			tempDir = temp;

		if (tempDir.empty() && tmp)
			tempDir = tmp;
#endif

#ifdef NL_OS_UNIX
		if (tempDir.empty())
			tempDir = "/tmp";
#else
		if (tempDir.empty())
			tempDir = ".";
#endif

		path = CPath::standardizePath(tempDir);
	}

	return path;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////////////////////////////

std::string::size_type CFile::getLastSeparator (const string &filename)
{
	string::size_type pos = filename.find_last_of ('/');
	if (pos == string::npos)
	{
		pos = filename.find_last_of ('\\');
		if (pos == string::npos)
		{
			pos = filename.find_last_of ('@');
		}
	}
	return pos;
}

string CFile::getFilename (const string &filename)
{
	string::size_type pos = CFile::getLastSeparator(filename);
	if (pos != string::npos)
		return filename.substr (pos + 1);
	else
		return filename;
}

string CFile::normalizeRelativePath (const string &path)
{
	string result;
	result.reserve(path.size());

	bool leading = true;
	char prev = 0;
	for (string::size_type i = 0; i < path.size(); ++i)
	{
		char c = path[i];
		if (c == '\\')
			c = '/';
		if (leading)
		{
			if (c == '/')
				continue; // skip leading separators
			if (c == '.' && i + 1 < path.size() && (path[i + 1] == '/' || path[i + 1] == '\\'))
			{
				++i;
				continue; // skip leading "./" segments
			}
			leading = false;
		}
		if (prev == '/' && c == '/')
			continue; // skip duplicate separators
		prev = c;
		result += c;
	}

	return result;
}

// Strict UTF-8 decoding for isSafeFilename(): false for a truncated, malformed or overlong sequence,
// a surrogate or a code point above U+10FFFF. CUtfStringView is deliberately lenient and would
// decode an overlong "\xC0\xAF" as '/', which is exactly the kind of input this check exists for.
static bool decodeStrictUtf8 (const string &s, string::size_type &offset, uint32 &c)
{
	const uint8 b0 = (uint8)s[offset];
	uint len;
	uint32 minValue;
	if (b0 < 0x80)
	{
		c = b0;
		offset += 1;
		return true;
	}
	else if ((b0 & 0xE0) == 0xC0) { len = 2; c = b0 & 0x1F; minValue = 0x80; }
	else if ((b0 & 0xF0) == 0xE0) { len = 3; c = b0 & 0x0F; minValue = 0x800; }
	else if ((b0 & 0xF8) == 0xF0) { len = 4; c = b0 & 0x07; minValue = 0x10000; }
	else return false; // a continuation byte or a 0xF8+ lead byte
	if (offset + len > s.size())
		return false;
	for (uint i = 1; i < len; ++i)
	{
		const uint8 b = (uint8)s[offset + i];
		if ((b & 0xC0) != 0x80)
			return false;
		c = (c << 6) | (b & 0x3F);
	}
	if (c < minValue)
		return false; // overlong
	if (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
		return false;
	offset += len;
	return true;
}

bool CFile::isSafeFilename (const string &filename, bool allowSubdirs)
{
	if (filename.empty())
		return false;
	if (filename.size() > 255)
	{
		// Largest file name on common Linux file systems (per element; Windows limits the whole
		// absolute path to 260); anything longer is refused before further validation
		return false;
	}

	uint32 prev = 0;
	string::size_type offset = 0;
	while (offset < filename.size())
	{
		uint32 c;
		if (!decodeStrictUtf8(filename, offset, c))
			return false;

		// Forbidden code points: control characters, the Unicode equivalents of path characters
		// that legacy code pages map onto '/', '\\', ':' or '.', surrogates, the replacement
		// character, the byte order mark, and the characters Windows forbids in a name
		if (c <= 0x1F // control characters (C0)
			|| c == 0x7F // control character (DEL)
			|| (c >= 0x80 && c <= 0x9F) // control characters (C1)
			|| c == 0xFF0E // Fullwidth Full Stop (period equivalent)
			|| c == 0xFF0F // Fullwidth Solidus (forward slash equivalent, CP 874, 1250-1258)
			|| c == 0xFF3C // Fullwidth Reverse Solidus (backslash equivalent, CP 874, 1250-1258)
			|| c == 0xFF1A // Fullwidth Colon (colon equivalent, CP 874, 1250-1258)
			|| c == 0x2215 // Division Slash (forward slash equivalent, CP 1250, 1252, 1254)
			|| c == 0x2216 // Set Minus (backslash equivalent, CP 1250, 1252, 1254)
			|| c == 0x2044 // Fraction Slash (forward slash equivalent, CP 1250, 1252, 1254)
			|| c == 0x2236 // Ratio (colon equivalent, CP 1250, 1252, 1254)
			|| c == 0x0589 // Armenian Full Stop (colon equivalent, CP 1250, 1252, 1254)
			|| c == 0x00A5 // Yen Sign (backslash equivalent, CP 932 Japanese)
			|| c == 0x20A9 // Won Sign (backslash equivalent, CP 949, 1361 Korean)
			|| c == 0x00B4 // Acute Accent (forward slash equivalent, CP 1253 Greek)
			|| (c >= 0xD800 && c <= 0xDFFF) // UTF-16 surrogates
			|| c > 0x10FFFF // above the Unicode range
			|| c == 0xFFFD // Replacement Character
			|| c == 0xFEFF // Byte Order Mark
			|| c == ':' || c == '*' // illegal in a Windows file name
			|| c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
		{
			return false;
		}
		if (allowSubdirs)
		{
			if ((prev == '.' || prev == ' ') && (c == '/' || c == '\\'))
			{
				// A segment ending in a dot or a space: Windows strips those, and this also
				// catches the "." and ".." segments
				return false;
			}
			if ((prev == '/' || prev == '\\') && c == ' ')
			{
				// A segment starting with a space: Windows strips it
				return false;
			}
		}
		else if (c == '/' || c == '\\')
		{
			return false; // no subdirectories, so no separators
		}
		prev = c;
	}

	// A leading or trailing space or a trailing dot is stripped by Windows and gives a different
	// file name (only U+0020, other whitespace is kept). This also rejects "." and ".." themselves.
	if (filename[0] == ' ' || filename[filename.size() - 1] == ' ' || filename[filename.size() - 1] == '.')
		return false;

	// No leading separator
	if (filename[0] == '/' || filename[0] == '\\')
		return false;

	return true;
}

bool CFile::hasWindowsDeviceName(const string &path)
{
	string::size_type start = 0;
	for (;;)
	{
		// a colon ends a name too: Windows takes "COM1:" as the device, and "C:COM1" names COM1 after a drive
		string::size_type end = path.find_first_of("/\\:", start);
		if (end == string::npos)
			end = path.size();

		// the name before the first dot, without the spaces that end it
		string::size_type nameEnd = path.find('.', start);
		if (nameEnd == string::npos || nameEnd > end)
			nameEnd = end;
		while (nameEnd > start && path[nameEnd - 1] == ' ')
			--nameEnd;
		const string name = toUpperAscii(path.substr(start, nameEnd - start));

		if (name == "CON" || name == "PRN" || name == "AUX" || name == "NUL" || name == "CONIN$" || name == "CONOUT$")
			return true;
		if (name.size() >= 4 && (name.compare(0, 3, "COM") == 0 || name.compare(0, 3, "LPT") == 0))
		{
			// a digit, or a superscript one, two or three (U+00B9, U+00B2, U+00B3)
			const string number = name.substr(3);
			if ((number.size() == 1 && number[0] >= '0' && number[0] <= '9') || number == "\xC2\xB9" || number == "\xC2\xB2"
			    || number == "\xC2\xB3")
				return true;
		}

		if (end == path.size())
			return false;
		start = end + 1;
	}
}

bool CFile::isNetworkOrDevicePath(const string &path)
{
#ifdef NL_OS_WINDOWS
	if (path.size() < 2 || (path[0] != '/' && path[0] != '\\'))
		return false;

	// \\host\share, \\.\device, \\?\path, and the same with forward slashes
	if (path[1] == '/' || path[1] == '\\')
		return true;

	// \??\path, which Win32 passes on to the NT object namespace unchanged
	return path.size() >= 4 && path[1] == '?' && path[2] == '?' && (path[3] == '/' || path[3] == '\\');
#else
	nlunreferenced(path);
	return false;
#endif
}

string CFile::getFilenameAfterAnySeparator(const string &path)
{
	string::size_type pos = path.find_last_of("/\\@");
	if (pos == string::npos)
		return path;
	return path.substr(pos + 1);
}

string CFile::getFilenameWithoutExtension (const string &filename)
{
	string filename2 = getFilename (filename);
	string::size_type pos = filename2.find_last_of ('.');
	if (pos == string::npos)
		return filename2;
	else
		return filename2.substr (0, pos);
}

string CFile::getExtension (const string &filename)
{
	string::size_type pos = filename.find_last_of ('.');
	if (pos == string::npos)
		return "";
	else
		return filename.substr (pos + 1);
}

string CFile::getPath (const string &filename)
{
	string::size_type pos = CFile::getLastSeparator(filename);
	if (pos != string::npos)
		return filename.substr (0, pos + 1);
	else
		return "";
}

bool CFile::isDirectory (const string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
#ifdef NL_OS_WINDOWS
	DWORD res = GetFileAttributesW(nlUtf8ToWide(filename));
	if (res == INVALID_FILE_ATTRIBUTES)
	{
		// nlwarning ("PATH: '%s' is not a valid file or directory name", filename.c_str ());
		return false;
	}
	return (res & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else // NL_OS_WINDOWS
	struct stat buf;
	int res = stat (filename.c_str (), &buf);
	if (res == -1)
	{
		// There was previously a warning message here but that was incorrect as it is defined that isDirectory returns false if the directory doesn't exist
		// nlwarning ("PATH: can't stat '%s' error %d '%s'", filename.c_str(), errno, strerror(errno));
		return false;
	}
	return (buf.st_mode & S_IFDIR) != 0;
#endif // NL_OS_WINDOWS
}

bool CFile::isExists (const string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
#ifdef NL_OS_WINDOWS
	return GetFileAttributesW(nlUtf8ToWide(filename)) != INVALID_FILE_ATTRIBUTES;
#else // NL_OS_WINDOWS
	struct stat buf;
	return stat (filename.c_str (), &buf) == 0;
#endif // NL_OS_WINDOWS
}

bool CFile::createEmptyFile (const std::string& filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	FILE *file = nlfopen (filename, "wb");

	if (file)
	{
		fclose (file);
		return true;
	}

	return false;
}

bool CFile::fileExists (const string& filename)
{
	//H_AUTO(FileExists);
	FILE *file = nlfopen(filename, "rb");

	if (file)
	{
		fclose(file);
#ifndef NL_OS_WINDOWS
		// fopen succeeds on a directory on POSIX, but it is not a file
		if (CFile::isDirectory(filename))
			return false;
#endif
		return true;
	}

	return false;
}


string CFile::findNewFile (const string &filename)
{
	string::size_type pos = filename.find_last_of ('.');
	if (pos == string::npos)
		return filename;

	string start = filename.substr (0, pos);
	string end = filename.substr (pos);

	uint num = 0;
	char numchar[4];
	string npath;
	do
	{
		npath = start;
		smprintf(numchar,4,"%03d",num++);
		npath += numchar;
		npath += end;
		if (!CFile::fileExists(npath)) break;
	}
	while (num<999);
	return npath;
}

// \warning doesn't work with big file
uint32	CFile::getFileSize (const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	std::string::size_type pos;
	if (filename.find("@@") != string::npos)
	{
		uint32 fs = 0, bfo;
		bool c, d;
		CXMLPack::getInstance().getFile (filename, fs, bfo, c, d);
		return fs;
	}
	else if ((pos = filename.find('@')) != string::npos)
	{
		if (pos > 3 && filename[pos-3] == 's' && filename[pos-2] == 'n' && filename[pos-1] == 'p')
		{
			uint32 fs = 0;
			CStreamedPackageManager::getInstance().getFileSize (fs, filename.substr(pos+1));
			return fs;
		}
		else
		{
			uint32 fs = 0, bfo;
			bool c, d;
			CBigFile::getInstance().getFile (filename, fs, bfo, c, d);
			return fs;
		}
	}
	else
	{
#if defined (NL_OS_WINDOWS)
		struct _stat buf;
		int result = _wstat(nlUtf8ToWide(filename), &buf);
#elif defined (NL_OS_UNIX)
		struct stat buf;
		int result = stat (filename.c_str (), &buf);
#endif
		if (result != 0) return 0;
		else return buf.st_size;
	}
}

uint32	CFile::getFileSize (FILE *f)
{
#if defined (NL_OS_WINDOWS)
	struct _stat buf;
	int result = _fstat (fileno(f), &buf);
#elif defined (NL_OS_UNIX)
	struct stat buf;
	int result = fstat (fileno(f), &buf);
#endif
	if (result != 0) return 0;
	else return buf.st_size;
}

uint32	CFile::getFileModificationDate(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	string::size_type pos;
	string fn;
	if ((pos=filename.find("@@")) != string::npos)
	{
		fn = filename.substr (0, pos);
	}
	else if ((pos=filename.find('@')) != string::npos)
	{
		fn = CPath::lookup(filename.substr (0, pos));
	}
	else
	{
		fn = filename;
	}

#if defined (NL_OS_WINDOWS)
//	struct _stat buf;
//	int result = _stat (fn.c_str (), &buf);
	// Changed 06-06-2007 : boris : _stat have an incoherent and hard to reproduce
	// on windows : if the system clock is adjusted according to daylight saving
	// time, the file date reported by _stat may (not always!) be adjusted by 3600s
	// This is a bad behavior because file time should always be reported as UTC time value

	// Use the WIN32 API to read the file times in UTC

	// create a file handle (this does not open the file)
	HANDLE h = CreateFileW(nlUtf8ToWide(fn), 0, 0, NULL, OPEN_EXISTING, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
	{
		nlwarning("Can't get modification date on file '%s' : %s", fn.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return 0;
	}
	FILETIME creationTime;
	FILETIME accesstime;
	FILETIME modTime;

	// get the files times
	BOOL res = GetFileTime(h, &creationTime, &accesstime, &modTime);
	if (res == 0)
	{
		nlwarning("Can't get modification date on file '%s' : %s", fn.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		CloseHandle(h);
		return 0;
	}
	// close the handle
	CloseHandle(h);

	// win32 file times are in 10th of micro sec (100ns resolution), starting at jan 1, 1601
	// hey Mr Gates, why 1601 ?

	// first, convert it into second since jan1, 1601
	uint64 t = modTime.dwLowDateTime | (uint64(modTime.dwHighDateTime)<<32);

	// adjust time base to unix epoch base
	t -= CTime::getWindowsToUnixBaseTimeOffset();

	// convert the resulting time into seconds
	t /= 10;	// microsec
	t /= 1000;	// millisec
	t /= 1000;	// sec

	// return the resulting time
	return uint32(t);

#elif defined (NL_OS_UNIX)
	struct stat buf;
	int result = stat (fn.c_str (), &buf);
	if (result != 0)
	{
		nlwarning("Can't get modification date on file '%s' : %s", fn.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return 0;
	}
	else
		return (uint32)buf.st_mtime;
#endif

}

bool	CFile::setFileModificationDate(const std::string &filenameArg, uint32 modTime)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	string::size_type pos;
	string fn;
	if ((pos=filename.find('@')) != string::npos)
	{
		fn = CPath::lookup(filename.substr (0, pos));
	}
	else
	{
		fn = filename;
	}

#if defined (NL_OS_WINDOWS)

	// Use the WIN32 API to set the file times in UTC

	// create a file handle (this does not open the file)
	HANDLE h = CreateFileW(nlUtf8ToWide(fn), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, 0);
	if (h == INVALID_HANDLE_VALUE)
	{
		nlwarning("Can't set modification date on file '%s' (error accessing file) : %s", fn.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return false;
	}
	FILETIME creationFileTime;
	FILETIME accessFileTime;
	FILETIME modFileTime;

	// read the current file time
	if (GetFileTime(h, &creationFileTime, &accessFileTime, &modFileTime) == 0)
	{
		nlwarning("Can't set modification date on file '%s' : %s", fn.c_str(), formatErrorMessage(getLastError()).c_str());
		CloseHandle(h);
		return false;
	}

	// win32 file times are in 10th of micro sec (100ns resolution), starting at jan 1, 1601
	// hey Mr Gates, why 1601 ?

	// convert the unix time into a windows file time
	uint64 t = modTime;
	// convert to 10th of microsec
	t *= 1000;	// millisec
	t *= 1000;	// microsec
	t *= 10;	// 10th of micro sec (rez of windows file time is 100ns <=> 1/10 us

	// apply the windows to unix base time offset
	t += CTime::getWindowsToUnixBaseTimeOffset();

	// update the windows modTime structure
	modFileTime.dwLowDateTime = uint32(t & 0xffffffff);
	modFileTime.dwHighDateTime = uint32(t >> 32);

	// update the file time on disk
	BOOL rez = SetFileTime(h, &creationFileTime, &accessFileTime, &modFileTime);
	if (rez == 0)
	{
		nlwarning("Can't set modification date on file '%s': %s", fn.c_str(), formatErrorMessage(getLastError()).c_str());

		CloseHandle(h);
		return false;
	}

	// close the handle
	CloseHandle(h);

	return true;

#elif defined (NL_OS_UNIX)
	// first, read the current time of the file
	struct stat buf;
	int result = stat (fn.c_str (), &buf);
	if (result != 0)
		return false;

	// prepare the new time to apply
	utimbuf tb;
	tb.actime = buf.st_atime;
	tb.modtime = modTime;
	// set eh new time
	int res = utime(fn.c_str(), &tb);
	if (res == -1)
		nlwarning("Can't set modification date on file '%s': %s", fn.c_str(), formatErrorMessage(getLastError()).c_str());
	return res != -1;
#endif

}

uint32	CFile::getFileCreationDate(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	string::size_type pos;
	string fn;
	if ((pos=filename.find('@')) != string::npos)
	{
		fn = CPath::lookup(filename.substr (0, pos));
	}
	else
	{
		fn = filename;
	}

#if defined (NL_OS_WINDOWS)
	struct _stat buf;
	int result = _wstat(nlUtf8ToWide(fn), &buf);
#elif defined (NL_OS_UNIX)
	struct stat buf;
	int result = stat(fn.c_str (), &buf);
#endif

	if (result != 0) return 0;
	else return (uint32)buf.st_ctime;
}

struct CFileEntry
{
	CFileEntry (const string &filename, void (*callback)(const string &filename)) : FileName (filename), Callback (callback)
	{
		LastModified = CFile::getFileModificationDate(filename);
	}
	string FileName;
	void (*Callback)(const string &filename);
	uint32 LastModified;
};

static vector <CFileEntry> FileToCheck;

void CFile::removeFileChangeCallback (const std::string &filename)
{
	string fn = CPath::lookup(filename, false, false);
	if (fn.empty())
	{
		fn = filename;
	}
	for (uint i = 0; i < FileToCheck.size(); i++)
	{
		if(FileToCheck[i].FileName == fn)
		{
			nlinfo ("PATH: CFile::removeFileChangeCallback: '%s' is removed from checked files modification", fn.c_str());
			FileToCheck.erase(FileToCheck.begin()+i);
			return;
		}
	}
}

void CFile::addFileChangeCallback (const std::string &filename, void (*cb)(const string &filename))
{
	string fn = CPath::lookup(filename, false, false);
	if (fn.empty())
	{
		fn = filename;
	}
	nlinfo ("PATH: CFile::addFileChangeCallback: I'll check the modification date for this file '%s'", fn.c_str());
	FileToCheck.push_back(CFileEntry(fn, cb));
}

void CFile::checkFileChange (TTime frequency)
{
	static TTime lastChecked = CTime::getLocalTime();

	if (CTime::getLocalTime() > lastChecked + frequency)
	{
		for (uint i = 0; i < FileToCheck.size(); i++)
		{
			if(CFile::getFileModificationDate(FileToCheck[i].FileName) != FileToCheck[i].LastModified)
			{
				// need to reload it
				if(FileToCheck[i].Callback != nullptr)
					FileToCheck[i].Callback(FileToCheck[i].FileName);

				FileToCheck[i].LastModified = CFile::getFileModificationDate(FileToCheck[i].FileName);
			}
		}

		lastChecked = CTime::getLocalTime();
	}
}

static bool CopyMoveFile(const std::string &dest, const std::string &src, bool copyFile, bool failIfExists = false, IProgressCallback *progress = nullptr)
{
	if (dest.empty() || src.empty()) return false;
	std::string sdest = CPath::standardizePath(dest,false);
	std::string ssrc = CPath::standardizePath(src,false);

	if (progress) progress->progress(0.f);
	if(copyFile)
	{
		uint32 totalSize = 0;
		uint32 readSize = 0;
		if (progress)
		{
			totalSize = CFile::getFileSize(ssrc);
		}
		FILE *fp1 = nlfopen(ssrc, "rb");
		if (fp1 == nullptr)
		{
			nlwarning ("PATH: CopyMoveFile error: can't fopen in read mode '%s'", ssrc.c_str());
			return false;
		}
		FILE *fp2 = nlfopen(sdest, "wb");
		if (fp2 == nullptr)
		{
			nlwarning ("PATH: CopyMoveFile error: can't fopen in read write mode '%s'", sdest.c_str());
			// the source is not left open: on Windows an open file cannot be replaced or deleted
			fclose(fp1);
			return false;
		}
		static char buffer [1000];
		size_t s;

		s = fread(buffer, 1, sizeof(buffer), fp1);
		while (s != 0)
		{
			if (progress)
			{
				readSize += (uint32)s;
				progress->progress((float) readSize / totalSize);
			}
			size_t ws = fwrite(buffer, s, 1, fp2);
			if (ws != 1)
			{
				nlwarning("Error copying '%s' to '%s', trying to write %u bytes failed.",
					ssrc.c_str(),
					sdest.c_str(),
					s);
				fclose(fp1);
				fclose(fp2);
				nlwarning("Errno = %d", errno);
				return false;
			}
			s = fread(buffer, 1, sizeof(buffer), fp1);
		}

		// The copy is complete only if the source was read to its end and the destination is closed: what
		// is still buffered is written by the close, so a small file meets a full disk there.
		const bool readFailed = ferror(fp1) != 0;
		fclose(fp1);
		const bool closeFailed = fclose(fp2) != 0;
		const int closeErrno = closeFailed ? errno : 0;
		if (readFailed)
		{
			nlwarning("Error copying '%s' to '%s', reading failed.", ssrc.c_str(), sdest.c_str());
			return false;
		}
		if (closeFailed)
		{
			nlwarning("Error copying '%s' to '%s', closing the copy failed, error %d (%s).", ssrc.c_str(), sdest.c_str(), closeErrno, strerror(closeErrno));
			return false;
		}
		if (progress) progress->progress(1.f);
	}
	else
	{
#ifdef NL_OS_WINDOWS
		if (MoveFileW(nlUtf8ToWide(ssrc), nlUtf8ToWide(sdest)) == 0)
		{
			sint lastError = NLMISC::getLastError();
			nlwarning ("PATH: CopyMoveFile error: can't link/move '%s' into '%s', error %u (%s)",
				ssrc.c_str(),
				sdest.c_str(),
				lastError,
				NLMISC::formatErrorMessage(lastError).c_str());

			return false;
		}
#else
		if (rename (ssrc.c_str(), sdest.c_str()) == -1)
		{
			// unable to move because file systems are different
			if (errno == EXDEV)
			{
				// different file system, we need to copy and delete file manually
				if (!CopyMoveFile(dest, src, true, failIfExists, progress)) return false;

				// get modification time
				uint32 modificationTime = CFile::getFileModificationDate(src);

				// delete original file
				if (!CFile::deleteFile(src)) return false;

				// set same modification time
				if (!CFile::setFileModificationDate(dest, modificationTime))
				{
					nlwarning("Unable to set modification time %s (%u) for %s", timestampToHumanReadable(modificationTime).c_str(), modificationTime, dest.c_str());
				}
			}
			else
			{
				nlwarning("PATH: CopyMoveFile error: can't rename '%s' into '%s', error %u",
					ssrc.c_str(),
					sdest.c_str(),
					errno);

				return false;
			}
		}
#endif
	}
	if (progress) progress->progress(1.f);
	return true;
}

bool CFile::copyFile(const std::string &destArg, const std::string &srcArg, bool failIfExists /*=false*/, IProgressCallback *progress)
{
	std::string dest(CPath::mapProjectDrive(destArg));
	std::string src(CPath::mapProjectDrive(srcArg));
	return CopyMoveFile(dest, src, true, failIfExists, progress);
}

bool CFile::quickFileCompare(const std::string &fileName0Arg, const std::string &fileName1Arg)
{
	std::string fileName0(CPath::mapProjectDrive(fileName0Arg));
	std::string fileName1(CPath::mapProjectDrive(fileName1Arg));
	// make sure the files both exist
	if (!fileExists(fileName0) || !fileExists(fileName1))
		return false;

	// compare time stamps
	if (getFileModificationDate(fileName0) != getFileModificationDate(fileName1))
		return false;

	// compare file sizes
	if (getFileSize(fileName0) != getFileSize(fileName1))
		return false;

	// everything matched so return true
	return true;
}

bool CFile::thoroughFileCompare(const std::string &fileName0Arg, const std::string &fileName1Arg,uint32 maxBufSize)
{
	std::string fileName0(CPath::mapProjectDrive(fileName0Arg));
	std::string fileName1(CPath::mapProjectDrive(fileName1Arg));
	// make sure the files both exist
	if (!fileExists(fileName0) || !fileExists(fileName1))
		return false;

	// setup the size variable from file length of first file
	uint32 fileSize=getFileSize(fileName0);

	// compare file sizes
	if (fileSize != getFileSize(fileName1))
		return false;

	// allocate a couple of data buffers for our 2 files
	uint32 bufSize= maxBufSize/2;
	nlassert(sint32(bufSize)>0);
	std::vector<uint8> buf0(bufSize);
	std::vector<uint8> buf1(bufSize);

	// open the two files for input
	CIFile file0(fileName0);
	CIFile file1(fileName1);

	for (uint32 i=0;i<fileSize;i+=bufSize)
	{
		// for the last block in the file reduce buf size to represent the amount of data left in file
		if (i+bufSize>fileSize)
		{
			bufSize= fileSize-i;
			buf0.resize(bufSize);
			buf1.resize(bufSize);
		}

		// read in the next data block from disk
		file0.serialBuffer(&buf0[0], bufSize);
		file1.serialBuffer(&buf1[0], bufSize);

		// compare the contents of the 2 data buffers
		if (buf0!=buf1)
			return false;
	}

	// everything matched so return true
	return true;
}

bool CFile::moveFile(const std::string &destArg, const std::string &srcArg)
{
	std::string dest(CPath::mapProjectDrive(destArg));
	std::string src(CPath::mapProjectDrive(srcArg));
	return CopyMoveFile(dest, src, false);
}

#ifdef NL_OS_WINDOWS
// replaceFile: how long a move that another process blocks is tried again, in milliseconds. The callers
// include the main loop of a service, which cannot wait for seconds.
static const sint64 s_ReplaceFileRetryMs = 100;

// The rename with POSIX semantics. The SDK declares it (FileRenameInfoEx, the Flags member of FILE_RENAME_INFO
// and the two flags named below) only when the minimal system of the build is Windows 10 RS1 or later, which
// it is not here, so it is declared again. Whether the running system and the file system know it shows when
// the call is made: by a function that is missing, or by the error it gives.
struct CFileRenameInfoEx // FILE_RENAME_INFO
{
	DWORD Flags;
	HANDLE RootDirectory;
	DWORD FileNameLength;
	WCHAR FileName[1];
};
static const int s_FileRenameInfoEx = 22; // FileRenameInfoEx of FILE_INFO_BY_HANDLE_CLASS
static const DWORD s_FileRenameReplaceIfExists = 0x1; // FILE_RENAME_FLAG_REPLACE_IF_EXISTS
static const DWORD s_FileRenamePosixSemantics = 0x2; // FILE_RENAME_FLAG_POSIX_SEMANTICS
// Bit 0x40 of the same flags: a read-only destination is replaced as it is. The SDK headers have no name for
// this bit and do not say from which version of the system it is known.
static const DWORD s_FileRenameIgnoreReadOnly = 0x40;
typedef BOOL(WINAPI *TSetFileInformationByHandle)(HANDLE, int, LPVOID, DWORD);

/** Rename a file over another one with POSIX semantics, in one step of the file system.
 * A destination that other handles have open is replaced as long as they share it for deletion, which a plain
 * replacing move refuses: they keep the old file, which is gone when the last of them is closed. When this
 * fails nothing is changed.
 * \param ignoreReadOnly ask for a read-only destination to be replaced as it is, which not every version of
 * the system knows. Without it a read-only destination is refused.
 * \param unsupported set when the error says that the system, an emulation of it or the file system does not
 * know this rename: the caller then uses the next way to replace
 * \return 0 or the error of the system
 */
static DWORD posixReplaceFile(const std::wstring &wideSrc, const std::wstring &wideDest, bool ignoreReadOnly, bool &unsupported)
{
	unsupported = false;

	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	TSetFileInformationByHandle setFileInformationByHandle = NULL;
	if (kernel != NULL)
		setFileInformationByHandle = (TSetFileInformationByHandle)GetProcAddress(kernel, "SetFileInformationByHandle");
	if (setFileInformationByHandle == NULL)
	{
		unsupported = true;
		return ERROR_CALL_NOT_IMPLEMENTED;
	}

	// the new name is given as a full path
	const DWORD fullSize = GetFullPathNameW(wideDest.c_str(), 0, NULL, NULL);
	if (fullSize == 0)
		return GetLastError();
	std::vector<WCHAR> fullDest(fullSize);
	const DWORD fullLength = GetFullPathNameW(wideDest.c_str(), fullSize, &fullDest[0], NULL);
	if (fullLength == 0 || fullLength >= fullSize)
		return fullLength == 0 ? GetLastError() : ERROR_BUFFER_OVERFLOW;

	// a rename needs the right to delete the old name, and nothing else of the file
	HANDLE file = CreateFileW(wideSrc.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return GetLastError();

	const size_t nameBytes = fullLength * sizeof(WCHAR);
	std::vector<uint8> buffer(offsetof(CFileRenameInfoEx, FileName) + nameBytes + sizeof(WCHAR), 0);
	CFileRenameInfoEx *info = (CFileRenameInfoEx *)&buffer[0];
	info->Flags = s_FileRenameReplaceIfExists | s_FileRenamePosixSemantics;
	if (ignoreReadOnly)
		info->Flags |= s_FileRenameIgnoreReadOnly;
	info->RootDirectory = NULL;
	info->FileNameLength = (DWORD)nameBytes;
	memcpy(info->FileName, &fullDest[0], nameBytes);

	DWORD error = 0;
	if (setFileInformationByHandle(file, s_FileRenameInfoEx, info, (DWORD)buffer.size()) == 0)
	{
		error = GetLastError();
		unsupported = error == ERROR_INVALID_PARAMETER || error == ERROR_INVALID_FUNCTION
		    || error == ERROR_NOT_SUPPORTED || error == ERROR_CALL_NOT_IMPLEMENTED;
	}
	CloseHandle(file);
	return error;
}

/** Tell if waiting can cure a move that was refused: only when a handle of another process is in its way.
 * A sharing or lock violation says so. "Access is denied" does not say who denies, so the destination is
 * asked: if it can be opened for deletion, or is refused only because a handle that does not share deletion
 * holds it, its access rights are not what refused the move.
 */
static bool replaceBlockedByAHolder(DWORD error, const std::wstring &wideDest)
{
	if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION)
		return true;
	if (error != ERROR_ACCESS_DENIED)
		return false;

	HANDLE probe = CreateFileW(wideDest.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (probe != INVALID_HANDLE_VALUE)
	{
		CloseHandle(probe);
		return true;
	}
	return GetLastError() == ERROR_SHARING_VIOLATION;
}
#endif

bool CFile::replaceFile(const std::string &destArg, const std::string &srcArg)
{
	std::string dest(CPath::mapProjectDrive(destArg));
	std::string src(CPath::mapProjectDrive(srcArg));
	if (dest.empty() || src.empty()) return false;
	std::string sdest = CPath::standardizePath(dest, false);
	std::string ssrc = CPath::standardizePath(src, false);

#ifdef NL_OS_WINDOWS
	std::wstring wideDest = NLMISC::utf8ToWide(sdest);
	std::wstring wideSrc = NLMISC::utf8ToWide(ssrc);

	// a directory is never replaced by a file, and no waiting changes that
	const DWORD destAttributes = GetFileAttributesW(wideDest.c_str());
	if (destAttributes != INVALID_FILE_ATTRIBUTES && (destAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
	{
		nlwarning("PATH: replaceFile error: can't move '%s' over '%s', which is a directory", ssrc.c_str(), sdest.c_str());
		return false;
	}

	// Three ways to replace, each one rename by the file system without a copy, so the destination is never
	// seen missing or half written, and a failure changes nothing. The next one is used when the system, an
	// emulation of it or the file system says that it does not know the one before, or refuses a read-only
	// destination in the first:
	// 0. the rename with POSIX semantics that ignores the read-only flag. It also replaces a destination that
	//    scanners, indexers or sync agents hold open, as they share it for deletion, and a read-only one as
	//    it is;
	// 1. the same rename without the bit for the read-only flag, for a system that knows the rename and not
	//    that bit;
	// 2. the plain replacing move (no MOVEFILE_COPY_ALLOWED), which any other handle on the destination
	//    refuses.
	// The last two do not replace a read-only file: its flag is cleared first, as deleteFile() clears it
	// before it deletes, and is put back if the file is not replaced after all.
	// A move that a handle of another process blocks is tried again for a short time, with waits that double
	// from 1 ms: such a hold usually lasts milliseconds. The time is measured, as a wait lasts up to a timer
	// tick longer than asked; the waits asked for are counted too, so that a clock that steps cannot prolong
	// the tries. What waiting cannot cure (access rights, a missing file, another volume) fails at once.
	const bool destReadOnly = destAttributes != INVALID_FILE_ATTRIBUTES && (destAttributes & FILE_ATTRIBUTE_READONLY) != 0;
	uint way = 0;
	bool destFlagCleared = false;
	DWORD lastError = 0;
	const TTime startTime = CTime::getLocalTime();
	sint64 askedMs = 0;
	sint64 waitMs = 1;
	for (;;)
	{
		if (way < 2)
		{
			bool unsupported;
			lastError = posixReplaceFile(wideSrc, wideDest, way == 0, unsupported);
			// A system that does not know the bit for the read-only flag may ignore the bit instead of
			// refusing the call: the read-only destination is then what it refuses, with "access is denied".
			// That is taken as not knowing the bit. If the refusal has another cause the next way meets it
			// as well: it then fails with the same error, and the flag it cleared is put back.
			if (way == 0 && destReadOnly && lastError == ERROR_ACCESS_DENIED)
				unsupported = true;
			if (unsupported)
			{
				++way;
				if (!destFlagCleared && destReadOnly)
				{
					DWORD writableAttributes = destAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY;
					if (writableAttributes == 0)
						writableAttributes = FILE_ATTRIBUTE_NORMAL;
					// if this fails, so does the move, and that error is the one reported
					destFlagCleared = SetFileAttributesW(wideDest.c_str(), writableAttributes) != 0;
				}
				continue;
			}
		}
		else
		{
			lastError = MoveFileExW(wideSrc.c_str(), wideDest.c_str(), MOVEFILE_REPLACE_EXISTING) != 0 ? 0 : GetLastError();
		}
		if (lastError == 0)
			return true;

		if (!replaceBlockedByAHolder(lastError, wideDest))
			break;
		const sint64 elapsedMs = std::max((sint64)(CTime::getLocalTime() - startTime), askedMs);
		if (elapsedMs >= s_ReplaceFileRetryMs)
			break;
		const sint64 thisWaitMs = std::min(waitMs, s_ReplaceFileRetryMs - elapsedMs);
		nlSleep((uint32)thisWaitMs);
		askedMs += thisWaitMs;
		waitMs *= 2;
	}

	if (destFlagCleared)
		SetFileAttributesW(wideDest.c_str(), destAttributes);

	nlwarning("PATH: replaceFile error: can't move '%s' over '%s', error %u (%s)",
	    ssrc.c_str(),
	    sdest.c_str(),
	    (uint)lastError,
	    NLMISC::formatErrorMessage((sint)lastError).c_str());
	return false;
#else
	// rename replaces the destination in one step, whatever its access rights: the rights that count are
	// those of the directory
	if (rename(ssrc.c_str(), sdest.c_str()) == -1)
	{
		nlwarning("PATH: replaceFile error: can't rename '%s' over '%s', error %d (%s)",
		    ssrc.c_str(),
		    sdest.c_str(),
		    errno,
		    strerror(errno));
		return false;
	}
	return true;
#endif
}

bool CFile::createDirectory(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
#ifdef NL_OS_WINDOWS
	return _wmkdir(nlUtf8ToWide(filename)) == 0;
#else
	// set rwxrwxr-x permissions
	return mkdir(filename.c_str(), S_IRUSR|S_IWUSR|S_IXUSR|S_IRGRP|S_IWGRP|S_IXGRP|S_IROTH|S_IXOTH)==0;
#endif
}

bool CFile::createDirectoryTree(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	bool lastResult=true;
	uint32 i=0;

	// skip dos drive name eg "a:"
	if (filename.size()>1 && filename[1]==':')
		i=2;

	// iterate over the set of directories in the routine's argument
	while (i<filename.size())
	{
		// skip passed leading slashes
		for (;i<filename.size();++i)
			if (filename[i]!='\\' && filename[i]!='/')
				break;

		// if the file name ended with a '/' then there's no extra directory to create
		if (i==filename.size())
			break;

		// skip forwards to next slash
		for (;i<filename.size();++i)
			if (filename[i]=='\\' || filename[i]=='/')
				break;

		// try to create directory
		std::string s= filename.substr(0,i);
		lastResult= createDirectory(s);
	}

	return lastResult;
}

bool CFile::isDirectoryWritable(const std::string &dirnameArg)
{
	std::string dirname(CPath::mapProjectDrive(dirnameArg));
	if (!isDirectory(dirname))
		return false;

	// The probe is created as a new file: a file that exists is never opened, its name is skipped.
	// The process id keeps two processes that test the same directory apart.
#ifdef NL_OS_WINDOWS
	const uint processId = (uint)GetCurrentProcessId();
#else
	const uint processId = (uint)getpid();
#endif
	const std::string directory = CPath::standardizePath(dirname);
	const uint maxTries = 8;
	for (uint i = 0; i < maxTries; ++i)
	{
		const std::string probe = directory + toString("nl_wtest_%u_%u.tmp", processId, i);
#ifdef NL_OS_WINDOWS
		// The system deletes the file when the handle is closed, whatever happens to the process in between
		HANDLE h = CreateFileW(nlUtf8ToWide(probe), GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
		if (h != INVALID_HANDLE_VALUE)
		{
			CloseHandle(h);
			return true;
		}
		if (GetLastError() != ERROR_FILE_EXISTS)
			return false;
#else
		int fd = open(probe.c_str(), O_CREAT | O_EXCL | O_WRONLY, S_IRUSR | S_IWUSR);
		if (fd != -1)
		{
			close(fd);
			if (unlink(probe.c_str()) == -1)
			{
				// a directory that keeps what is written to it is not one to work in
				nlwarning("PATH: Can't delete the write test file '%s': (errno %d) %s", probe.c_str(), errno, strerror(errno));
				return false;
			}
			return true;
		}
		if (errno != EEXIST)
			return false;
#endif
	}

	nlwarning("PATH: Can't test if '%s' is writable, the %u write test file names of this process are in use", dirname.c_str(), maxTries);
	return false;
}

bool CPath::makePathRelative (const std::string &basePath, std::string &relativePath)
{
	// Standard path with final slash
	string tmp = standardizePath (basePath, true);
	string src = standardizePath (relativePath, true);
	string prefix;

	for(;;)
	{
		// Compare with relativePath
		if (strncmp (tmp.c_str (), src.c_str (), tmp.length ()) == 0)
		{
			// Truncate
			uint size = (uint)tmp.length ();

			// Same path ?
			if (size == src.length ())
			{
				relativePath = ".";
				return true;
			}

			relativePath = prefix+relativePath.substr (size, relativePath.length () - size);
			return true;
		}

		// Too small ?
		if (tmp.length ()<2)
			break;

		// Remove last directory
		string::size_type lastPos = tmp.rfind ('/', tmp.length ()-2);
		string::size_type previousPos = tmp.find ('/');
		if ((lastPos == previousPos) || (lastPos == string::npos))
			break;

		// Troncate
		tmp = tmp.substr (0, lastPos+1);

		// New prefix
		prefix += "../";
	}

	return false;
}

std::string CPath::makePathAbsolute( const std::string &relativePath, const std::string &directory, bool simplify )
{
	if( relativePath.empty() )
		return "";
	if( directory.empty() )
		return "";

	std::string absolutePath;
	const std::string mappedPath = mapProjectDrive(relativePath);

#ifdef NL_OS_WINDOWS
	// Windows network address. Eg.: \\someshare\path
	if ((relativePath[0] == '\\') && (relativePath[1] == '\\'))
	{
		absolutePath = relativePath;
	}

	// Normal Windows absolute path. Eg.: C:\something
	//
	else if (isalpha(relativePath[0]) && (relativePath[1] == ':') && ((relativePath[2] == '\\') || (relativePath[2] == '/')))
	{
		absolutePath = relativePath;
	}
	else
#endif
	// Path of the project drive, which is not mounted on other systems. Eg.: R:/graphics
	if (mappedPath != relativePath)
	{
		absolutePath = mappedPath;
	}
	// Unix filesystem absolute path (works also under Windows)
	else if (relativePath[0] == '/')
	{
		absolutePath = relativePath;
	}
	else
	{
		// Add a slash to the directory if necessary.
		// If the relative path starts with dots we need a slash.
		// If the relative path starts with a slash we don't.
		// If it starts with neither, we need a slash.
		bool needSlash = true;
		char c = relativePath[0];
		if ((c == '\\') || (c == '/'))
			needSlash = false;

		bool hasSlash = false;
		absolutePath = directory;
		c = absolutePath[absolutePath.size() - 1];
		if ((c == '\\') || (c == '/'))
			hasSlash = true;

		if (needSlash && !hasSlash)
			absolutePath += '/';
		else
		if (hasSlash && !needSlash)
			absolutePath.resize(absolutePath.size() - 1);

		// Now build the new absolute path
		absolutePath += relativePath;
	}

	absolutePath = standardizePath(absolutePath, true);

	if (simplify)
	{
		// split all components path to manage parent directories
		std::vector<std::string> tokens;
		explode(absolutePath, std::string("/"), tokens, false);

		std::vector<std::string> directoryParts;

		// process all components
		for(uint i = 0, len = tokens.size(); i < len; ++i)
		{
			std::string token = tokens[i];

			// current directory
			if (token != ".")
			{
				// parent directory
				if (token == "..")
				{
					// remove last directory, but not the root: a ".." above it stays at the root
					if (directoryParts.size() > 1)
						directoryParts.pop_back();
				}
				else
				{
					// append directory
					directoryParts.push_back(token);
				}
			}
		}

		if (!directoryParts.empty())
		{
			absolutePath = directoryParts[0];

			// rebuild the whole absolute path
			for(uint i = 1, len = directoryParts.size(); i < len; ++i)
			{
				if (!directoryParts[i].empty())
					absolutePath += "/" + directoryParts[i];
			}

			// add trailing slash
			absolutePath += "/";
		}
		else
		{
			// invalid path
			absolutePath.clear();
		}
	}

	return absolutePath;
}

namespace {

CFastMutex s_ProjectRootMutex;
std::string s_ProjectRoot;

bool hasNelFolder(const std::string &folder)
{
	std::string nel = folder;
	if (nel.empty() || nel[nel.size() - 1] != '/')
		nel += '/';
	nel += ".nel";
#ifdef NL_OS_WINDOWS
	DWORD attr = GetFileAttributesW(nlUtf8ToWide(nel));
	return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
	struct stat buf;
	return stat(nel.c_str(), &buf) == 0 && S_ISDIR(buf.st_mode);
#endif
}

// The nearest folder from start upward that holds .nel, forward slashes, no final slash (but at the top)
std::string findProjectRootFrom(std::string start)
{
	for (std::string::size_type i = 0; i < start.size(); ++i)
		if (start[i] == '\\')
			start[i] = '/';
	while (!start.empty())
	{
		if (hasNelFolder(start))
			return start;
		std::string::size_type slash = start.find_last_of('/');
		if (slash == std::string::npos)
			break;
		if (slash == 0 || (slash == 2 && start[1] == ':'))
		{
			// the top of the file system or of a drive
			start.resize(slash + 1);
			if (hasNelFolder(start))
				return start;
			break;
		}
		start.resize(slash);
	}
	return std::string();
}

std::string executableFolder()
{
#ifdef NL_OS_WINDOWS
	wchar_t buf[MAX_PATH * 2];
	DWORD n = GetModuleFileNameW(NULL, buf, MAX_PATH * 2);
	if (n == 0 || n >= MAX_PATH * 2)
		return std::string();
	std::string exe = nlWideToUtf8(buf);
#elif defined(NL_OS_MAC)
	// what macOS gives can be relative and can name a symbolic link
	char given[PATH_MAX];
	uint32_t givenSize = sizeof(given);
	char resolved[PATH_MAX];
	if (_NSGetExecutablePath(given, &givenSize) != 0 || realpath(given, resolved) == NULL)
		return std::string();
	std::string exe = resolved;
#elif defined(NL_OS_UNIX)
	char buf[4096];
	ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
	if (n <= 0)
		return std::string();
	buf[n] = 0;
	std::string exe = buf;
#else
	std::string exe; // not known on this system
#endif
	for (std::string::size_type i = 0; i < exe.size(); ++i)
		if (exe[i] == '\\')
			exe[i] = '/';
	std::string::size_type slash = exe.find_last_of('/');
	return slash == std::string::npos ? std::string() : exe.substr(0, slash);
}

} // namespace

std::string CPath::getProjectRoot()
{
	{
		CAutoMutex<CFastMutex> lock(s_ProjectRootMutex);
		if (!s_ProjectRoot.empty() && hasNelFolder(s_ProjectRoot))
			return s_ProjectRoot;
	}
	std::string root;
#ifdef NL_OS_WINDOWS
	wchar_t cwd[MAX_PATH * 2];
	DWORD n = GetCurrentDirectoryW(MAX_PATH * 2, cwd);
	if (n > 0 && n < MAX_PATH * 2)
		root = findProjectRootFrom(nlWideToUtf8(cwd));
#else
	char cwd[4096];
	if (getcwd(cwd, sizeof(cwd)))
		root = findProjectRootFrom(cwd);
#endif
	if (root.empty())
		root = findProjectRootFrom(executableFolder());
	CAutoMutex<CFastMutex> lock(s_ProjectRootMutex);
	s_ProjectRoot = root;
	return root;
}

std::string CPath::mapProjectDrive(const std::string &path)
{
	if (path.size() < 2 || (path[0] != 'R' && path[0] != 'r') || path[1] != ':')
		return path;
	if (path.size() > 2 && path[2] != '/' && path[2] != '\\')
		return path; // R:name is relative to the current directory of the drive, not to the project
	std::string root = getProjectRoot();
	if (root.empty())
		return path;
	std::string rest = path.substr(2);
	for (std::string::size_type i = 0; i < rest.size(); ++i)
		if (rest[i] == '\\')
			rest[i] = '/';
	// a root at the top of the file system or of a drive ends with its separator already
	if (!root.empty() && root[root.size() - 1] == '/' && !rest.empty() && rest[0] == '/')
		rest.erase(0, 1);
	return root + rest;
}

bool CPath::isAbsolutePath(const std::string &path)
{
	if (path.empty()) return false;

#ifdef NL_OS_WINDOWS
	// Windows root of current disk. Eg.: "\" or
	// Windows network address. Eg.: \\someshare\path
	if (path[0] == '\\') return true;

	// Normal Windows absolute path. Eg.: C:\something
	if (path.length() > 2 && isalpha(path[0]) && (path[1] == ':' ) && ((path[2] == '\\') || (path[2] == '/' ))) return true;
#endif

	// Unix filesystem absolute path (works also under Windows)
	if (path[0] == '/') return true;

	// Path of the project drive, which is not mounted on other systems. Eg.: R:/graphics
	return mapProjectDrive(path) != path;
}

bool CFile::setRWAccess(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
#ifdef NL_OS_WINDOWS
	std::wstring wideFile = NLMISC::utf8ToWide(filename);

	// if the file exists (the else below is for a file that does not exist, as on the other systems)
	if (_waccess (wideFile.c_str(), 00) == 0)
	{
		// and there's no write access, try to set the read/write access
		if (_waccess (wideFile.c_str(), 06) == -1 && _wchmod (wideFile.c_str(), _S_IREAD | _S_IWRITE) == -1)
		{
			if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
			{
				nlwarning ("PATH: Can't set RW access to file '%s': %d %s", filename.c_str(), errno, strerror(errno));
			}
			return false;
		}
	}
#else
	// if the file exists and there's no write access
	if (access (filename.c_str(), F_OK) == 0)
	{
		// try to set the read/write access
		// rw-rw-r--
		mode_t mode = S_IRUSR|S_IWUSR|S_IRGRP|S_IWGRP|S_IROTH;

		// set +x only for directory
		// rwxrwxr-x
		if (CFile::isDirectory(filename))
		{
			mode |= S_IXUSR|S_IXGRP|S_IXOTH;
		}

		if (chmod (filename.c_str(), mode) == -1)
		{
			if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
			{
				nlwarning ("PATH: Can't set RW access to file '%s': %d %s", filename.c_str(), errno, strerror(errno));
			}
			return false;
		}
	}
#endif
	else
	{
		if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
		{
			nlwarning("PATH: Can't access to file '%s'", filename.c_str());
		}
//		return false;
	}
	return true;
}

bool CFile::setExecutable(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
#ifndef NL_OS_WINDOWS
	struct stat buf;
	if (stat(filename.c_str (), &buf) == 0)
	{
		mode_t mode = buf.st_mode | S_IXUSR | S_IXGRP | S_IXOTH;
		if (chmod(filename.c_str(), mode) == -1)
		{
			if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
			{
				nlwarning ("PATH: Can't set +x flag on file '%s': %d %s", filename.c_str(), errno, strerror(errno));
			}
			return false;
		}
	}
	else
	{
		if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
		{
			nlwarning("PATH: Can't access file '%s': %d %s", filename.c_str(), errno, strerror(errno));
		}
		return false;
	}
#endif
	return true;
}

// Whether text is well-formed UTF-8: no overlong form, no surrogate, nothing past the last code point
static bool isWellFormedUtf8(const std::string &text)
{
	size_t i = 0;
	while (i < text.size())
	{
		const unsigned char c = (unsigned char)text[i];
		uint32 length;
		uint32 min;
		uint32 cp;
		if (c < 0x80)
		{
			++i;
			continue;
		}
		if ((c & 0xE0) == 0xC0)
		{
			length = 2;
			min = 0x80;
			cp = c & 0x1F;
		}
		else if ((c & 0xF0) == 0xE0)
		{
			length = 3;
			min = 0x800;
			cp = c & 0x0F;
		}
		else if ((c & 0xF8) == 0xF0)
		{
			length = 4;
			min = 0x10000;
			cp = c & 0x07;
		}
		else
		{
			return false;
		}
		if (text.size() - i < length)
			return false;
		for (uint32 k = 1; k < length; ++k)
		{
			const unsigned char t = (unsigned char)text[i + k];
			if ((t & 0xC0) != 0x80)
				return false;
			cp = (cp << 6) | (t & 0x3F);
		}
		if (cp < min || (cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF)
			return false;
		i += length;
	}
	return true;
}

bool CFile::isUsableFileName(const std::string &fileName, std::string *why)
{
	std::string reason;
	if (fileName.empty())
	{
		reason = "it is empty";
	}
	else if (!isWellFormedUtf8(fileName))
	{
		reason = "it is not valid UTF-8";
	}
	else
	{
		for (size_t i = 0; i < fileName.size() && reason.empty(); ++i)
		{
			const unsigned char c = (unsigned char)fileName[i];
			if (c < 0x20 || c == 0x7F)
				reason = "it holds a control character";
			else if (strchr("/\\:*?\"<>|", c))
				reason = toString("it holds '%c', which a file name cannot hold on every system", (char)c);
		}
	}
	if (reason.empty())
	{
		// Windows takes the part before the first dot, without the spaces that end it, for the device
		std::string base = fileName.substr(0, fileName.find('.'));
		while (!base.empty() && base[base.size() - 1] == ' ')
			base.erase(base.size() - 1);
		base = toLowerAscii(base);
		bool device = base == "con" || base == "prn" || base == "aux" || base == "nul";
		// COM and LPT with a digit, or with a superscript 1, 2 or 3
		if (base.size() >= 4 && (base.compare(0, 3, "com") == 0 || base.compare(0, 3, "lpt") == 0))
		{
			const std::string number = base.substr(3);
			device = device || (number.size() == 1 && number[0] >= '0' && number[0] <= '9') || number == "\xC2\xB9" || number == "\xC2\xB2"
			    || number == "\xC2\xB3";
		}
		if (device)
			reason = "it is the name of a device on Windows";
	}
	if (reason.empty())
		return true;
	if (why)
		*why = reason;
	return false;
}

bool CFile::deleteFile(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	setRWAccess(filename);
#ifdef NL_OS_WINDOWS
	sint res = _wunlink(nlUtf8ToWide(filename));
#else
	sint res = unlink(filename.c_str());
#endif
	if (res == -1)
	{
		if (INelContext::getInstance().getAlreadyCreateSharedAmongThreads())
		{
			nlwarning ("PATH: Can't delete file '%s': (errno %d) %s", filename.c_str(), errno, strerror(errno));
		}
		return false;
	}
	return true;
}

bool CFile::deleteDirectory(const std::string &filenameArg)
{
	std::string filename(CPath::mapProjectDrive(filenameArg));
	setRWAccess(filename);
#ifdef NL_OS_WINDOWS
	sint res = _wrmdir(nlUtf8ToWide(filename));
#else
	sint res = rmdir(filename.c_str());
#endif
	if (res == -1)
	{
		nlwarning ("PATH: Can't delete directory '%s': (errno %d) %s", filename.c_str(), errno, strerror(errno));
		return false;
	}
	return true;
}

void CFile::getTemporaryOutputFilename (const std::string &originalFilename, std::string &tempFilename)
{
	uint i = 0;
	do
		tempFilename = originalFilename+".tmp"+toString (i++);
	while (CFile::isExists(tempFilename));
}

bool CFile::isTemporaryOutputFilename(const std::string &filename)
{
	// ".tmp" and one or more digits, at the end of a name that has something before them
	std::string::size_type pos = filename.size();
	while (pos > 0 && filename[pos - 1] >= '0' && filename[pos - 1] <= '9')
		--pos;
	if (pos == filename.size() || pos < 5)
		return false;
	if (filename.compare(pos - 4, 4, ".tmp") != 0)
		return false;
	const char before = filename[pos - 5];
	return before != '/' && before != '\\';
}

} // NLMISC
