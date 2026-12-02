// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2014-2019  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "nel/misc/dynloadlib.h"
#include "nel/misc/path.h"

using namespace std;

#ifdef DEBUG_NEW
	#define new DEBUG_NEW
#endif

namespace NLMISC
{

NL_LIB_HANDLE nlLoadLibrary(const std::string &libName)
{
	NL_LIB_HANDLE res = nullptr;
#ifdef NL_OS_WINDOWS
	res = LoadLibraryW(nlUtf8ToWide(libName));
#elif defined(NL_OS_UNIX)
	res = dlopen(libName.c_str(), RTLD_NOW);
#else
#	error "You must code nlLoadLibrary() for your platform"
#endif
	if(res == nullptr) nlwarning("Load library '%s' failed: %s", libName.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
	return res;
}

bool nlFreeLibrary(NL_LIB_HANDLE libHandle)
{
#ifdef NL_OS_WINDOWS
	return FreeLibrary(libHandle) > 0;
#elif defined(NL_OS_UNIX)
	return dlclose(libHandle) == 0;
#else
#	error "You must code nlFreeLibrary() for your platform"
#endif
}

void *nlGetSymbolAddress(NL_LIB_HANDLE libHandle, const std::string &procName)
{
	void *res = nullptr;
#ifdef NL_OS_WINDOWS
	res = (void *)GetProcAddress(libHandle, procName.c_str());
#elif defined(NL_OS_UNIX)
	res = dlsym(libHandle, procName.c_str());
#else
#	error "You must code nlGetProcAddress() for your platform"
#endif
	if(res == nullptr) nlwarning("Getting symbol address of '%s' failed: %s", procName.c_str(), NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
	return res;
}

// Again some OS specifics stuff
#ifdef NL_OS_WINDOWS
  const string	nlLibPrefix;	// empty
  const string	nlLibExt(".dll");
#elif defined(NL_OS_MAC)
  // the libraries loaded at run time, the drivers, are loadable modules (CMake MODULE, a Mach-O bundle), which CMake
  // names lib<name>.so on macOS as well; .dylib is the extension of the shared libraries a program is linked with
  const string	nlLibPrefix("lib");
  const string	nlLibExt(".so");
#elif defined(NL_OS_UNIX)
  const string	nlLibPrefix("lib");
  const string	nlLibExt(".so");
#else
#	error "You must define the default dynamic lib extention"
#endif

std::vector<std::string>	CLibrary::_LibPaths;


CLibrary::CLibrary (const CLibrary &/* other */)
{
	// Nothing to do has it is forbidden.
	// Allowing copy require to manage reference count from CLibrary to the module resource.
	nlassert(false);
}

CLibrary &CLibrary::operator =(const CLibrary &/* other */)
{
	// Nothing to do has it is forbidden.
	// Allowing assignment require to manage reference count from CLibrary to the module resource.
	nlassert(false);
	return *this;
}

std::string CLibrary::makeLibName(const std::string &baseName)
{
	return nlLibPrefix+baseName+nlLibSuffix+nlLibExt;
}

std::string CLibrary::cleanLibName(const std::string &decoratedName)
{
	// remove path and extension
	string ret = CFile::getFilenameWithoutExtension(decoratedName);

	if (!nlLibPrefix.empty())
	{
		// remove prefix
		if (ret.find(nlLibPrefix) == 0)
			ret = ret.substr(nlLibPrefix.size());
	}
	if (!nlLibSuffix.empty())
	{
		// remove suffix
		if (ret.substr(ret.size()-nlLibSuffix.size()) == nlLibSuffix)
			ret = ret.substr(0, ret.size() - nlLibSuffix.size());
	}

	return ret;
}

#ifdef NL_OS_WINDOWS

// (a flag of LoadLibraryEx that the headers of the oldest compilers do not have)
#ifndef LOAD_LIBRARY_AS_IMAGE_RESOURCE
#define LOAD_LIBRARY_AS_IMAGE_RESOURCE 0x00000020
#endif

/// The file a library that is mapped as data comes from, empty when the system does not tell
static std::string getMappedLibraryFile(HMODULE mapped)
{
	// (the handle of such a library is the address it is mapped at, with marks in its lowest bits)
	void *address = (void *)((ULONG_PTR)mapped & ~(ULONG_PTR)3);
	typedef DWORD(WINAPI * TGetMappedFileName)(HANDLE, LPVOID, LPWSTR, DWORD);
	TGetMappedFileName getMappedFileName = nullptr;
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	if (kernel)
		getMappedFileName = (TGetMappedFileName)GetProcAddress(kernel, "K32GetMappedFileNameW");
	HMODULE psapi = nullptr;
	if (!getMappedFileName)
	{
		// (where it was before Windows 7)
		psapi = LoadLibraryW(L"psapi.dll");
		if (psapi)
			getMappedFileName = (TGetMappedFileName)GetProcAddress(psapi, "GetMappedFileNameW");
	}
	wchar_t device[4096];
	DWORD length = getMappedFileName ? getMappedFileName(GetCurrentProcess(), address, device, 4096) : 0;
	if (psapi)
		FreeLibrary(psapi);
	if (length == 0 || length >= 4096)
		return std::string();

	// The system names the file by the device of its drive: the drive that is that device
	wchar_t drives[1024];
	DWORD drivesLength = GetLogicalDriveStringsW(1024, drives);
	if (drivesLength == 0 || drivesLength >= 1024)
		return std::string();
	for (const wchar_t *drive = drives; *drive; drive += wcslen(drive) + 1)
	{
		wchar_t name[3] = { drive[0], L':', 0 };
		wchar_t target[1024];
		if (!QueryDosDeviceW(name, target, 1024))
			continue;
		size_t targetLength = wcslen(target);
		if (targetLength > 0 && _wcsnicmp(device, target, targetLength) == 0 && device[targetLength] == L'\\')
			return wideToUtf8(std::wstring(name) + (device + targetLength));
	}
	return std::string();
}

#endif

#ifdef NL_OS_UNIX
/// The directories the system looks in for a library that this program loads by its name alone
static void getSystemLibPaths(std::vector<std::string> &paths)
{
	// (the C library of GNU has the request as a value, others as a macro; uClibc gives itself out as the one of
	// GNU and has none of it)
#if !defined(__UCLIBC__) && (defined(__GLIBC__) || defined(RTLD_DI_SERINFO))
	// As the loader has them for this program: the paths the program was linked with, those of the environment, and
	// those of the system
	void *program = dlopen(nullptr, RTLD_LAZY);
	if (program != nullptr)
	{
		Dl_serinfo size;
		if (dlinfo(program, RTLD_DI_SERINFOSIZE, &size) == 0)
		{
			Dl_serinfo *info = (Dl_serinfo *)malloc(size.dls_size);
			if (info != nullptr)
			{
				if (dlinfo(program, RTLD_DI_SERINFOSIZE, info) == 0 && dlinfo(program, RTLD_DI_SERINFO, info) == 0)
				{
					for (unsigned int i = 0; i < info->dls_cnt; ++i)
						paths.push_back(CPath::standardizePath(info->dls_serpath[i].dls_name));
				}
				free(info);
			}
		}
		dlclose(program);
	}
#else
	// Where the loader does not tell: the paths of the environment, and the usual ones of the system
#ifdef NL_OS_MAC
	const char *const variables[] = { "DYLD_LIBRARY_PATH", "DYLD_FALLBACK_LIBRARY_PATH" };
#else
	const char *const variables[] = { "LD_LIBRARY_PATH" };
#endif
	for (size_t i = 0; i < sizeof(variables) / sizeof(variables[0]); ++i)
	{
		const char *value = getenv(variables[i]);
		if (value == nullptr)
			continue;
		std::vector<std::string> directories;
		explode(std::string(value), std::string(":"), directories, true);
		for (size_t j = 0; j < directories.size(); ++j)
			paths.push_back(CPath::standardizePath(directories[j]));
	}
	paths.push_back("/usr/local/lib/");
	paths.push_back("/usr/lib/");
	paths.push_back("/lib/");
#endif
}
#endif

std::string CLibrary::findLibraryFile(const std::string &libName, bool addNelDecoration, bool tryLibPath)
{
	string libPath = libName;

	if (addNelDecoration)
		libPath = makeLibName(libPath);

	if (tryLibPath)
	{
		// remove any directory spec
		string filename = CFile::getFilename(libPath);

		for (uint i = 0; i < _LibPaths.size(); ++i)
		{
			string pathname = _LibPaths[i] + filename;
			if (CFile::isExists(pathname))
				return pathname;
		}
	}

	// a name with a directory is that file
	if (libPath.find('/') != string::npos || libPath.find('\\') != string::npos)
		return CFile::isExists(libPath) ? libPath : string();

#ifdef NL_OS_WINDOWS
	// The search of LoadLibrary itself: the file is mapped as data, so that nothing of it runs
	std::wstring wideName = utf8ToWide(libPath);
	HMODULE mapped = LoadLibraryExW(wideName.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	DWORD error = mapped ? ERROR_SUCCESS : GetLastError();
	if (mapped == nullptr && error == ERROR_INVALID_PARAMETER)
	{
		// (a system that does not know the second flag: before Windows Vista)
		mapped = LoadLibraryExW(wideName.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
		error = mapped ? ERROR_SUCCESS : GetLastError();
	}
	if (mapped != nullptr)
	{
		string file = getMappedLibraryFile(mapped);
		FreeLibrary(mapped);
		if (!file.empty())
			return file;
	}
	else if (error == ERROR_MOD_NOT_FOUND || error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
	{
		return string();
	}
	// The file is there. It is one the system does not map (damaged, empty), which is found all the same, as a file
	// in a path of the application is; or the system does not tell where it mapped it from: the directories of
	// that search are asked for the name.
	wchar_t found[4096];
	DWORD length = SearchPathW(nullptr, wideName.c_str(), nullptr, 4096, found, nullptr);
	if (length > 0 && length < 4096)
		return wideToUtf8(found);
	return libPath;
#elif defined(NL_OS_UNIX)
	std::vector<std::string> paths;
	getSystemLibPaths(paths);
	for (size_t i = 0; i < paths.size(); ++i)
	{
		string pathname = paths[i] + libPath;
		if (CFile::isExists(pathname))
			return pathname;
	}
#endif
	return string();
}

void CLibrary::addLibPaths(const std::vector<std::string> &paths)
{
	for (uint i=0; i<paths.size(); ++i)
	{
		string newPath = CPath::standardizePath(paths[i]);

		// only add new path
		if (std::find(_LibPaths.begin(), _LibPaths.end(), newPath) == _LibPaths.end())
		{
			_LibPaths.push_back(newPath);
		}
	}
}

void CLibrary::addLibPath(const std::string &path)
{
	string newPath = CPath::standardizePath(path);

	// only add new path
	if (std::find(_LibPaths.begin(), _LibPaths.end(), newPath) == _LibPaths.end())
	{
		_LibPaths.push_back(newPath);
	}
}

void CLibrary::removeLibPath(const std::string &path)
{
	string oldPath = CPath::standardizePath(path);
	std::vector<std::string>::iterator it = std::find(_LibPaths.begin(), _LibPaths.end(), oldPath);
	if (it != _LibPaths.end())
		_LibPaths.erase(it);
}

CLibrary::CLibrary()
:	_LibHandle(nullptr)
    ,
	_Ownership(true),
	_PureNelLibrary(nullptr)
{
}

CLibrary::CLibrary(NL_LIB_HANDLE libHandle, bool ownership)
: _PureNelLibrary(nullptr)
{
	_LibHandle = libHandle;
	_Ownership = ownership;
	_LibFileName = "unknown";
}

CLibrary::CLibrary(const std::string &libName, bool addNelDecoration, bool tryLibPath, bool ownership)
: _PureNelLibrary(nullptr)
{
	loadLibrary(libName, addNelDecoration, tryLibPath, ownership);
	// Assert here !
	nlassert(_LibHandle != NULL);
}


CLibrary::~CLibrary()
{
	if (_LibHandle != nullptr && _Ownership)
	{
		nlFreeLibrary(_LibHandle);
	}
}

bool CLibrary::loadLibrary(const std::string &libName, bool addNelDecoration, bool tryLibPath, bool ownership)
{
	_Ownership = ownership;
	string libPath = libName;

	if (addNelDecoration)
		libPath = makeLibName(libPath);

	if (tryLibPath)
	{
		// remove any directory spec
		string filename = CFile::getFilename(libPath);

		for (uint i=0; i<_LibPaths.size(); ++i)
		{
			string pathname = _LibPaths[i]+filename;
			if (CFile::isExists(pathname))
			{
				// we found it, replace libPath
				libPath = pathname;
				break;
			}
		}
	}

	nldebug("Loading dynamic library '%s'", libPath.c_str());
	// load the lib now
	_LibHandle = nlLoadLibrary(libPath);
	_LibFileName = libPath;
	// MTR: some new error handling. Just logs if it couldn't load the handle.
	if(_LibHandle == nullptr)
	{
#ifdef NL_OS_UNIX
		const char *errormsg = dlerror();
#else
		const char *errormsg = "Verify DLL existence";
#endif
		nlwarning("Loading library %s failed: %s", libPath.c_str(), errormsg);
	}
	else
	{
		// check for 'pure' NeL library
		void *entryPoint = getSymbolAddress(NL_MACRO_TO_STR(NLMISC_PURE_LIB_ENTRY_POINT));
		if (entryPoint != nullptr)
		{
			// rebuild the interface pointer
			_PureNelLibrary = *(reinterpret_cast<INelLibrary**>(entryPoint));
			// call the private initialization method.
			_PureNelLibrary->_onLibraryLoaded(INelContext::getInstance());
		}
	}

	return _LibHandle != nullptr;
}

void CLibrary::freeLibrary()
{
	if (_LibHandle)
	{
		nlassert(_Ownership);

		if (_PureNelLibrary)
		{
			// call the private finalization method.
			_PureNelLibrary->_onLibraryUnloaded();
		}

		nldebug("Freeing dynamic library '%s'", _LibFileName.c_str());
		nlFreeLibrary(_LibHandle);

		_PureNelLibrary = nullptr;
		_LibHandle = nullptr;
		_Ownership = false;
		_LibFileName.clear();
	}
}

void *CLibrary::getSymbolAddress(const std::string &symbolName)
{
	nlassert(_LibHandle != NULL);

	return nlGetSymbolAddress(_LibHandle, symbolName);
}

bool CLibrary::isLibraryLoaded()
{
	return _LibHandle != nullptr;
}

bool CLibrary::isLibraryPure()
{
	return _LibHandle != nullptr && _PureNelLibrary != nullptr;
}

INelLibrary *CLibrary::getNelLibraryInterface()
{
	if (!isLibraryPure())
		return nullptr;

	return _PureNelLibrary;
}

INelLibrary::~INelLibrary()
{
	// cleanup ram
	if (_LibContext != nullptr)
		delete _LibContext;
}

void INelLibrary::_onLibraryLoaded(INelContext &nelContext)
{
	++_LoadingCounter;

	if (_LoadingCounter == 1)
	{
		// Linux relocates all symbols, so this is unnecessary.
#ifdef NL_OS_WINDOWS
		// initialize NeL context
		nlassert(!NLMISC::INelContext::isContextInitialised());
#endif // NL_OS_WINDOWS

		_LibContext = new CLibraryContext(nelContext);
	}
	else
	{
		nlassert(NLMISC::INelContext::isContextInitialised());
	}

	onLibraryLoaded(_LoadingCounter==1);
}

void INelLibrary::_onLibraryUnloaded()
{
	nlassert(_LoadingCounter > 0);

	onLibraryUnloaded(_LoadingCounter == 1);

	--_LoadingCounter;
}

uint32	INelLibrary::getLoadingCounter()
{
	return _LoadingCounter;
}


}	// namespace NLMISC
