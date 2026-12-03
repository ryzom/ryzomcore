// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2019  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdweb.h"
#include <nel/web/http_package_provider.h>
#include <nel/web/curl_certificates.h>

// Project includes
#include <nel/misc/streamed_package.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/misc/seven_zip.h>
#include <nel/misc/sha1.h>

using namespace std;
using namespace NLMISC;
using namespace NLWEB;

namespace NLWEB
{

CHttpPackageProvider::CHttpPackageProvider()
{
	// init
}

CHttpPackageProvider::~CHttpPackageProvider()
{
	// release
}

// A failed download is asked again, from a host taken at random each time, until this many attempts failed
static const uint s_DownloadAttempts = 5;

bool CHttpPackageProvider::getFile(std::string &filePath, const CHashKey &hash, uint32 size, const std::string &name)
{
	CStreamedPackage::makePath(filePath, hash);
	std::string downloadUrlFile = filePath + ".lzma";
	filePath = Path + filePath;
	std::string downloadPath = filePath + ".download." + toString(rand() * rand());

	std::string storageDirectory = CFile::getPath(downloadPath);
	CFile::createDirectoryTree(storageDirectory);
	/*if (!CFile::isDirectory(storageDirectory) || !CFile::createDirectoryTree(storageDirectory))
	{
		nldebug("Unable to create directory '%s'", storageDirectory.c_str());
		return false;
	}*/

	// the archive of a file of this size is never larger: a server that sends more is not sending it
	const uint64 maxDownloadSize = getMaxPackedLZMASize(size);

	// download
	for (uint attempt = 1;; ++attempt)
	{
		if (CFile::fileExists(filePath))
			return true;

		std::string downloadUrl = Hosts[rand() % Hosts.size()] + downloadUrlFile;
		nldebug("Download streamed package '%s' from '%s'", name.c_str(), downloadUrl.c_str());

		FILE *fp = nlfopen(downloadPath, "wb");
		if (fp == nullptr)
		{
			nldebug("Unable to create file '%s' for '%s'", downloadPath.c_str(), name.c_str());
			return false;
		}

		CURL *curl;
		CURLcode res;
		curl = curl_easy_init();
		if (curl)
		{
			curl_easy_setopt(curl, CURLOPT_URL, downloadUrl.c_str());

			// The hash is checked after the download, the server is verified before it, as for the patch, with
			// the certificates the application loaded (CCurlCertificates::addCertificateFile). They also serve
			// an https address that an http host redirects to.
			CCurlCertificates::useCertificates(curl);
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
			curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

			// A redirect never leaves an https host. From an http host it may go to http or https, the hash is
			// checked either way.
			const bool httpsHost = startsWithCaseInsensitiveAscii(downloadUrl, "https://");
			curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
			curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, httpsHost ? "https" : "http,https");
#else
			curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, httpsHost ? (long)CURLPROTO_HTTPS : (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif

			// A host that does not answer is given up after 15 seconds, and a transfer that stays below 1 KB/s
			// for 30 seconds has stalled: either is a failed attempt. The call may run on a loading thread,
			// libcurl must not time out name lookups with a signal.
			curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
			curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
			curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
			curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);

			// curl ends a transfer that goes past the size, announced or not (before curl 8.4.0, announced only)
			curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)maxDownloadSize);

			curl_easy_setopt(curl, CURLOPT_FILE, fp);
			res = curl_easy_perform(curl);
			long r = 0;
			curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &r);
			curl_easy_cleanup(curl);

			bool diskFull = ferror(fp) && errno == 28 /*ENOSPC*/;
			fclose(fp);

			if (diskFull)
			{
				CFile::deleteFile(downloadPath);
				throw EDiskFullError(downloadPath);
			}

			if (res != CURLE_OK || r < 200 || r >= 300)
			{
				CFile::deleteFile(downloadPath);
				if (attempt >= s_DownloadAttempts)
				{
					nlwarning("Streamed package '%s' is not available: %u downloads failed, the last from '%s' with '%s' (HTTP status %ld)", name.c_str(), attempt, downloadUrl.c_str(), curl_easy_strerror(res), r);
					return false;
				}
				nldebug("Download failed '%s' with '%s' (HTTP status %ld), retry in 1s", downloadUrl.c_str(), curl_easy_strerror(res), r);
				nlSleep(1000);
				continue;
			}
		}
		else
		{
			nldebug("Curl initialize failed");
			fclose(fp);
			CFile::deleteFile(downloadPath);
			return false;
		}

		// ok!
		break;
	}

	// extract into file
	std::string unpackPath = filePath + ".extract." + toString(rand() * rand());

	CHashKey outHash;
	if (!unpackLZMA(downloadPath, unpackPath, outHash, size))
	{
		CFile::deleteFile(downloadPath);
		return false;
	}
	CFile::deleteFile(downloadPath);

	if (!(outHash == hash))
	{
		std::string wantHashS = hash.toString();
		std::string outHashS = outHash.toString();
		nlwarning("Invalid SHA1 hash for file '%s', download has hash '%s'", wantHashS.c_str(), outHashS.c_str());
		CFile::deleteFile(unpackPath);
		return false;
	}

	if (!CFile::moveFile(filePath.c_str(), unpackPath.c_str()))
	{
		nldebug("Failed moving '%s' to '%s'", unpackPath.c_str(), filePath.c_str());
		CFile::deleteFile(unpackPath);
		// in case downloaded from another thread
		return CFile::fileExists(filePath);
	}

	return true;
}

} /* namespace NLMISC */

/* end of file */
