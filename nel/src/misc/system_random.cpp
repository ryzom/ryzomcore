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

#include "stdmisc.h"

#include "nel/misc/system_random.h"

#include "nel/misc/debug.h"

#ifndef NL_OS_WINDOWS
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#endif

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NLMISC {

#ifndef NL_OS_WINDOWS
namespace {

/// Fills the buffer from /dev/urandom; false with the error when it cannot
bool readDevUrandom(uint8 *bytes, uint size, std::string &error)
{
	int flags = O_RDONLY;
#ifdef O_CLOEXEC
	flags |= O_CLOEXEC;
#endif
	int fd = open("/dev/urandom", flags);
	if (fd < 0)
	{
		error = "cannot open /dev/urandom, the random source of the system: " + formatErrorMessage(getLastError());
		return false;
	}
	uint got = 0;
	while (got < size)
	{
		ssize_t n = read(fd, bytes + got, size - got);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0)
		{
			if (n == 0)
				error = "/dev/urandom, the random source of the system, ended before it gave what was asked";
			else
				error = "cannot read /dev/urandom, the random source of the system: " + formatErrorMessage(getLastError());
			close(fd);
			return false;
		}
		got += (uint)n;
	}
	close(fd);
	return true;
}

} // namespace
#endif

bool readSystemRandom(void *buffer, uint size, std::string &error)
{
	if (size == 0)
		return true;
	uint8 *bytes = (uint8 *)buffer;
#ifdef NL_OS_WINDOWS
	// RtlGenRandom, which advapi32 exports as SystemFunction036, looked up at run time: no cryptographic context to
	// acquire for a few bytes
	typedef BOOLEAN(WINAPI * TRtlGenRandom)(PVOID randomBuffer, ULONG randomBufferLength);
	HMODULE advapi = LoadLibraryW(L"advapi32.dll");
	if (advapi == NULL)
	{
		error = "cannot load advapi32.dll, which has the random source of the system: " + formatErrorMessage(getLastError());
		return false;
	}
	TRtlGenRandom genRandom = (TRtlGenRandom)GetProcAddress(advapi, "SystemFunction036");
	if (genRandom == NULL)
	{
		error = "advapi32.dll has no SystemFunction036 (RtlGenRandom), the random source of the system: " + formatErrorMessage(getLastError());
		FreeLibrary(advapi);
		return false;
	}
	bool ok = genRandom(bytes, (ULONG)size) != FALSE;
	FreeLibrary(advapi);
	if (!ok)
	{
		error = "RtlGenRandom, the random source of the system, gave nothing";
		return false;
	}
	return true;
#elif defined(__linux__) && defined(SYS_getrandom)
	// the system call rather than /dev/urandom: it needs no file, so it works when the process has no descriptor left or
	// runs where /dev is not. A kernel older than 3.17, or a sandbox that does not let it through, does not have it:
	// /dev/urandom is the same source then.
	uint got = 0;
	while (got < size)
	{
		long n = syscall(SYS_getrandom, bytes + got, (size_t)(size - got), 0);
		if (n < 0 && errno == EINTR)
			continue;
		if (n < 0 && errno == ENOSYS && got == 0)
			return readDevUrandom(bytes, size, error);
		if (n <= 0)
		{
			if (n == 0)
				error = "getrandom, the random source of the system, gave nothing";
			else
				error = "getrandom, the random source of the system, failed: " + formatErrorMessage(getLastError());
			return false;
		}
		got += (uint)n;
	}
	return true;
#else
	return readDevUrandom(bytes, size, error);
#endif
}

} // NLMISC

/* End of system_random.cpp */
