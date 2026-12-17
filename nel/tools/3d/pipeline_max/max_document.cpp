/**
 * \file max_document.cpp
 * \brief CMaxDocument
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>
#include "max_document.h"

// STL includes
#include <cstdio>
#include <cstring>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// NeL includes
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

// Project includes
#include "storage_ole.h"
#include "storage_stream.h"
#include "dll_directory.h"
#include "class_directory_3.h"
#include "config.h"
#include "scene.h"
#include "full_registry.h"
#include "tool_stamp.h"

// The files this class opens are not inherited by programs started meanwhile (by another thread
// of the process): a program holding the handle of a temporary file would keep it from being put
// in place.
#ifdef NL_OS_WINDOWS
#define MAXDOC_READ_MODE "rbN"
#define MAXDOC_WRITE_MODE "wbN"
#else
#define MAXDOC_READ_MODE "rb"
#define MAXDOC_WRITE_MODE "wb"
#endif

namespace PIPELINE {
namespace MAX {

bool readFileBytes(const std::string &path, std::vector<uint8> &out, std::string &err)
{
	out.clear();
	FILE *f = NLMISC::nlfopen(path, MAXDOC_READ_MODE);
	if (!f)
	{
		err = "cannot open '" + path + "' for reading";
		return false;
	}
	bool ok = fseek(f, 0, SEEK_END) == 0;
	long size = ok ? ftell(f) : -1;
	ok = ok && size >= 0 && fseek(f, 0, SEEK_SET) == 0;
	if (ok)
	{
		out.resize((size_t)size);
		ok = size == 0 || fread(&out[0], 1, (size_t)size, f) == (size_t)size;
	}
	fclose(f);
	if (!ok) err = "cannot read '" + path + "'";
	return ok;
}

namespace {

// For tests: called before the last comparison of a save's target and its replace
void (*s_BeforeReplaceHook)(const std::string &target) = nullptr;

// Write a file and flush its content to the disk before it is closed: a rename that puts it in
// place of another file must not reach the disk before its data.
bool writeFileDurable(const std::string &path, const std::vector<uint8> &data, std::string &err)
{
	FILE *f = NLMISC::nlfopen(path, MAXDOC_WRITE_MODE);
	if (!f)
	{
		err = "cannot create '" + path + "'";
		return false;
	}
	bool ok = data.empty() || fwrite(&data[0], 1, data.size(), f) == data.size();
	if (fflush(f) != 0) ok = false;
#ifdef NL_OS_WINDOWS
	if (ok && _commit(_fileno(f)) != 0) ok = false;
#else
	if (ok && fsync(fileno(f)) != 0) ok = false;
#endif
	if (fclose(f) != 0) ok = false;
	if (!ok) err = "cannot write '" + path + "' to the disk (disk full?)";
	return ok;
}

// The rename of a file into a folder reaches the disk with the folder's own flush (the systems
// that have one for folders).
void flushFolderOf(const std::string &path)
{
#ifndef NL_OS_WINDOWS
	std::string dir = NLMISC::CFile::getPath(path);
	if (dir.empty()) dir = ".";
	int fd = open(dir.c_str(), O_RDONLY);
	if (fd >= 0)
	{
		fsync(fd);
		close(fd);
	}
#else
	(void)path;
#endif
}

bool isReadOnlyFile(const std::string &path)
{
	if (!NLMISC::CFile::fileExists(path)) return false;
#ifdef NL_OS_WINDOWS
	const std::wstring wide = NLMISC::utf8ToWide(path);
	const DWORD attributes = GetFileAttributesW(wide.c_str());
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0;
#else
	// The mode bits as well: the super-user may write any file, and a rename replaces a file
	// whatever its mode
	struct stat st;
	if (stat(path.c_str(), &st) == 0 && (st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0) return true;
	return access(path.c_str(), W_OK) != 0;
#endif
}

std::string readOnlyError(const std::string &path)
{
	return "'" + path + "' is read-only (not checked out?): it is not replaced; make it writable, or save to another file";
}

std::string streamLabel(const std::string &name)
{
	return (!name.empty() && name[0] == '\05') ? name.substr(1) : name;
}

// Read every root-level stream of an OLE file image, in directory order (hasTimes: whether its
// directory holds times).
bool readStreams(const std::vector<uint8> &file, std::vector<CMaxDocument::TStream> &out, uint8 classId[16], bool &haveClassId, std::string &err,
    bool *hasTimes = nullptr)
{
	CStorageOleIn in;
	if (!in.openMemory(file))
	{
		err = "not an OLE compound file";
		return false;
	}
	if (!in.otherEntries().empty())
	{
		err = "the file holds OLE entries other than root-level streams with 8-bit names (" + streamLabel(in.otherEntries()[0]) + ", ...), which a save would not keep";
		return false;
	}
	out.clear();
	const std::vector<std::string> &names = in.streamNames();
	for (size_t i = 0; i < names.size(); ++i)
	{
		out.push_back(CMaxDocument::TStream(names[i], std::vector<uint8>()));
		if (!in.readStream(names[i], out.back().second))
		{
			err = "cannot read stream " + streamLabel(names[i]);
			return false;
		}
	}
	haveClassId = in.getClassId(classId);
	if (hasTimes) *hasTimes = in.hasEntryTimes();
	return true;
}

const std::vector<uint8> *findStream(const std::vector<CMaxDocument::TStream> &streams, const std::string &name)
{
	for (size_t i = 0; i < streams.size(); ++i)
		if (streams[i].first == name) return &streams[i].second;
	return nullptr;
}

// Parse the directories and the Scene of a set of streams into a scene of its own. The caller
// deletes the three objects (also when it fails: they are set as far as they were made).
bool parseScene(const std::vector<CMaxDocument::TStream> &streams, const CSceneClassRegistry *registry, CDllDirectory *&dll, CClassDirectory3 *&cd,
    CScene *&scene, std::string &err)
{
	dll = new CDllDirectory();
	cd = new CClassDirectory3(dll);
	scene = new CScene(registry, dll, cd);
	const char *step = "DllDirectory";
	try
	{
		const std::vector<uint8> *b = findStream(streams, "DllDirectory");
		if (!b) throw EStorage("no DllDirectory stream");
		{
			CStorageStream ss(*b);
			dll->serial(ss);
			dll->parse(VersionUnknown);
		}
		step = "ClassDirectory3";
		b = findStream(streams, "ClassDirectory3");
		if (!b) throw EStorage("no ClassDirectory3 stream");
		{
			CStorageStream ss(*b);
			cd->serial(ss);
			cd->parse(VersionUnknown);
		}
		step = "Scene";
		b = findStream(streams, "Scene");
		if (!b) throw EStorage("no Scene stream");
		{
			CStorageStream ss(*b);
			scene->serial(ss);
			scene->parse(VersionUnknown);
		}
	}
	catch (const std::exception &e)
	{
		err = std::string(step) + ": " + e.what();
		return false;
	}
	return true;
}

// The Scene of a parsed scene rebuilt from its objects; the scene is parsed again afterwards.
void rebuildScene(CScene &scene, std::vector<uint8> &out)
{
	scene.clean();
	scene.build(VersionUnknown);
	scene.disown();
	CStorageStream ss;
	scene.serial(ss);
	ss.swapBuffer(out);
	scene.parse(VersionUnknown);
}

// The ClassDirectory3 stream of a parsed class directory; the directory is parsed again afterwards.
void rebuildClassDirectory(CClassDirectory3 &cd, std::vector<uint8> &out)
{
	cd.clean();
	cd.build(VersionUnknown);
	cd.disown();
	CStorageStream ss;
	cd.serial(ss);
	ss.swapBuffer(out);
	cd.parse(VersionUnknown);
}

std::string firstDifference(const std::vector<uint8> &rebuilt, const std::vector<uint8> *stored)
{
	size_t at = 0;
	while (stored && at < rebuilt.size() && at < stored->size() && rebuilt[at] == (*stored)[at])
		++at;
	return "from byte " + NLMISC::toString((uint32)at) + " (" + NLMISC::toString((uint32)rebuilt.size()) + " bytes rebuilt, "
	    + NLMISC::toString((uint32)(stored ? stored->size() : 0)) + " stored)";
}

// The null rebuild of the two streams buildStreams writes from their parsed objects when an edit added a class
// entry or a definition: each parsed from its stored bytes on its own and written the way buildStreams writes it.
// False with why when a stream does not come back byte for byte
bool directoriesComeBack(const std::vector<CMaxDocument::TStream> &streams, bool withConfig, std::string &why)
{
	const char *step = "ClassDirectory3";
	try
	{
		const std::vector<uint8> *dllBytes = findStream(streams, "DllDirectory");
		const std::vector<uint8> *cdBytes = findStream(streams, "ClassDirectory3");
		if (!dllBytes || !cdBytes) throw EStorage("no DllDirectory or ClassDirectory3 stream");
		CDllDirectory dll;
		{
			CStorageStream ss(*dllBytes);
			dll.serial(ss);
			dll.parse(VersionUnknown);
		}
		CClassDirectory3 cd(&dll);
		{
			CStorageStream ss(*cdBytes);
			cd.serial(ss);
			cd.parse(VersionUnknown);
		}
		std::vector<uint8> bytes;
		rebuildClassDirectory(cd, bytes);
		if (bytes != *cdBytes)
		{
			why = "this file's class directory is not written back as stored: it differs " + firstDifference(bytes, cdBytes);
			return false;
		}
		if (!withConfig) return true;
		step = "Config";
		const std::vector<uint8> *configBytes = findStream(streams, "Config");
		if (!configBytes) throw EStorage("no Config stream");
		CConfig config;
		{
			CStorageStream ss(*configBytes);
			config.serial(ss);
			config.parse(VersionUnknown);
		}
		CStorageStream ss;
		config.serial(ss);
		ss.swapBuffer(bytes);
		if (bytes != *configBytes)
		{
			why = "this file's definitions of scripted classes (its Config stream) are not written back as stored: they differ " + firstDifference(bytes, configBytes);
			return false;
		}
	}
	catch (const std::exception &e)
	{
		why = std::string("this file's ") + step + " stream is not written back as stored: " + e.what();
		return false;
	}
	return true;
}

// Whether a file holds exactly these bytes; why says what differs
bool holdsBytes(const std::string &path, const std::vector<uint8> &bytes, std::string &why)
{
	std::vector<uint8> now;
	if (!readFileBytes(path, now, why)) return false;
	if (now == bytes) return true;
	why = "the file content changed";
	return false;
}

// A file is a complete backup when it is a compound file whose every stream reads.
bool completeCompoundFile(const std::string &path)
{
	std::vector<uint8> bytes;
	std::string err;
	if (!readFileBytes(path, bytes, err)) return false;
	CStorageOleIn in;
	if (!in.openMemory(bytes)) return false;
	for (size_t i = 0; i < in.streamNames().size(); ++i)
	{
		std::vector<uint8> s;
		if (!in.readStream(in.streamNames()[i], s)) return false;
	}
	return true;
}

// Write bytes beside a target, flushed and read back, then put them in its place.
bool putInPlace(const std::string &target, const std::vector<uint8> &bytes, std::string &err, const std::vector<uint8> *expected = nullptr)
{
	std::string temp;
	NLMISC::CFile::getTemporaryOutputFilename(target, temp);
	if (!writeFileDurable(temp, bytes, err))
	{
		NLMISC::CFile::deleteFile(temp);
		return false;
	}
	std::vector<uint8> back;
	std::string rerr;
	if (!readFileBytes(temp, back, rerr) || back != bytes)
	{
		NLMISC::CFile::deleteFile(temp);
		err = "'" + temp + "' does not read back as written" + (rerr.empty() ? std::string() : ": " + rerr);
		return false;
	}
	std::string why;
	if (expected && !holdsBytes(target, *expected, why))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "'" + target + "' does not hold what it must before it is replaced (" + why + ")";
		return false;
	}
	if (!NLMISC::CFile::replaceFile(target, temp))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "cannot put '" + target + "' in place (in use, or a read-only folder?)";
		return false;
	}
	flushFolderOf(target);
	return true;
}

} /* anonymous namespace */

bool replaceFileBytes(const std::string &target, const std::vector<uint8> &bytes, std::string &err, const std::vector<uint8> *expected)
{
	if (isReadOnlyFile(target))
	{
		err = readOnlyError(target);
		return false;
	}
	if (!putInPlace(target, bytes, err, expected))
	{
		err += "; '" + target + "' is unchanged";
		return false;
	}
	std::vector<uint8> placed;
	std::string rerr;
	if (!readFileBytes(target, placed, rerr) || placed != bytes)
	{
		err = "'" + target + "' does not hold the written bytes after the replace" + (rerr.empty() ? std::string() : ": " + rerr);
		return false;
	}
	return true;
}

CMaxDocument::CMaxDocument(const CSceneClassRegistry *registry)
    : m_Registry(registry ? registry : fullSceneClassRegistry())
    , m_HaveClassId(false)
    , m_FileSize(0)
    , m_FileTime(0)
    , m_FileHasTimes(false)
    , m_StampSaver(false)
    , m_StampCreator(false)
    , m_StampLines(0)
    , m_Dll(nullptr)
    , m_ClassDirectory(nullptr)
    , m_Scene(nullptr)
    , m_Config(nullptr)
    , m_BackupDone(false)
    , m_LoadInterrupted(false)
    , m_Broken(false)
    , m_Rebuilds(false)
    , m_StoredClassEntries(0)
    , m_StoredScriptClasses(0)
{
	memset(m_ClassId, 0, sizeof(m_ClassId));
}

CMaxDocument::~CMaxDocument()
{
	clear();
}

void CMaxDocument::clear()
{
	delete m_Scene;
	m_Scene = nullptr;
	delete m_ClassDirectory;
	m_ClassDirectory = nullptr;
	delete m_Dll;
	m_Dll = nullptr;
	delete m_Config;
	m_Config = nullptr;
	m_ConfigError.clear();
	m_Streams.clear();
	m_FileBytes.clear();
	m_Path.clear();
	m_HaveClassId = false;
	m_FileSize = 0;
	m_FileTime = 0;
	m_FileHasTimes = false;
	m_StampSaver = false;
	m_StampCreator = false;
	m_StampLines = 0;
	m_StampNote.clear();
	m_BackupDone = false;
	m_LoadInterrupted = false;
	m_Broken = false;
	m_Rebuilds = false;
	m_RebuildError.clear();
	m_StoredClassEntries = 0;
	m_StoredScriptClasses = 0;
	m_LastSave = SSaveReport();
}

const std::vector<uint8> *CMaxDocument::stream(const std::string &name) const
{
	return findStream(m_Streams, name);
}

bool CMaxDocument::readFileStreams(const std::string &path, std::vector<TStream> &out, std::string &err)
{
	std::vector<uint8> bytes;
	uint8 classId[16];
	bool haveClassId = false;
	if (!readFileBytes(path, bytes, err)) return false;
	if (!readStreams(bytes, out, classId, haveClassId, err))
	{
		err = "'" + path + "': " + err;
		return false;
	}
	return true;
}

namespace {

std::string absoluteFilePath(const std::string &path)
{
	std::string s = NLMISC::CPath::standardizePath(NLMISC::CPath::makePathAbsolute(path, NLMISC::CPath::getCurrentPath(), true), false);
	while (s.size() > 1 && s[s.size() - 1] == '/')
		s.resize(s.size() - 1);
	return s;
}

// The same name, absolute and standardized (case-insensitively on Windows)
bool sameName(const std::string &a, const std::string &b)
{
#ifdef NL_OS_WINDOWS
	return NLMISC::nlstricmp(absoluteFilePath(a), absoluteFilePath(b)) == 0;
#else
	return absoluteFilePath(a) == absoluteFilePath(b);
#endif
}

} /* anonymous namespace */

bool CMaxDocument::samePath(const std::string &a, const std::string &b)
{
	if (sameName(a, b)) return true;
	const std::string sa = absoluteFilePath(a);
	const std::string sb = absoluteFilePath(b);
#ifdef NL_OS_WINDOWS
	// Two existing names of one file (letters outside ASCII in another case, short names, links):
	// the same volume and file index
	BY_HANDLE_FILE_INFORMATION ia, ib;
	bool haveA = false, haveB = false;
	HANDLE ha = CreateFileW(NLMISC::utf8ToWide(sa).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
	    FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (ha != INVALID_HANDLE_VALUE)
	{
		haveA = GetFileInformationByHandle(ha, &ia) != 0;
		CloseHandle(ha);
	}
	HANDLE hb = CreateFileW(NLMISC::utf8ToWide(sb).c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
	    FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (hb != INVALID_HANDLE_VALUE)
	{
		haveB = GetFileInformationByHandle(hb, &ib) != 0;
		CloseHandle(hb);
	}
	return haveA && haveB && ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber && ia.nFileIndexHigh == ib.nFileIndexHigh
	    && ia.nFileIndexLow == ib.nFileIndexLow;
#else
	// Two existing names of one file (links, a case-insensitive file system)
	struct stat st_a, st_b;
	return stat(sa.c_str(), &st_a) == 0 && stat(sb.c_str(), &st_b) == 0 && st_a.st_dev == st_b.st_dev && st_a.st_ino == st_b.st_ino;
#endif
}

bool CMaxDocument::load(const std::string &path, std::string &err, bool loadConfig)
{
	clear();
	// The size and time around the read must agree, or the file was being written meanwhile.
	uint32 time0 = NLMISC::CFile::getFileModificationDate(path);
	std::vector<uint8> file;
	if (!readFileBytes(path, file, err)) return false;
	uint32 time1 = NLMISC::CFile::getFileModificationDate(path);
	if (time0 != time1 || NLMISC::CFile::getFileSize(path) != file.size())
	{
		m_LoadInterrupted = true;
		err = "'" + path + "' changed while it was read; load it again";
		return false;
	}
	return loadImage(path, file, err, loadConfig);
}

bool CMaxDocument::loadImage(const std::string &path, const std::vector<uint8> &file, std::string &err, bool loadConfig)
{
	clear();
	const uint32 time1 = NLMISC::CFile::fileExists(path) ? NLMISC::CFile::getFileModificationDate(path) : 0;
	std::vector<TStream> streams;
	uint8 classId[16];
	bool haveClassId = false;
	bool hasTimes = false;
	if (!readStreams(file, streams, classId, haveClassId, err, &hasTimes))
	{
		err = "'" + path + "': " + err;
		return false;
	}

	CDllDirectory *dll = nullptr;
	CClassDirectory3 *cd = nullptr;
	CScene *scene = nullptr;
	if (!parseScene(streams, m_Registry, dll, cd, scene, err))
	{
		err = "'" + path + "': " + err;
		delete scene;
		delete cd;
		delete dll;
		return false;
	}

	m_Path = path;
	m_Streams.swap(streams);
	memcpy(m_ClassId, classId, sizeof(m_ClassId));
	m_HaveClassId = haveClassId;
	m_FileSize = (uint32)file.size();
	m_FileTime = time1;
	m_FileBytes = file;
	m_FileHasTimes = hasTimes;
	m_Dll = dll;
	m_ClassDirectory = cd;
	m_Scene = scene;
	m_StoredClassEntries = cd->entryCount();

	if (loadConfig)
	{
		const std::vector<uint8> *b = stream("Config");
		if (!b) m_ConfigError = "the file has no Config stream";
		else
		{
			CConfig *config = new CConfig();
			try
			{
				CStorageStream ss(*b);
				config->serial(ss);
				config->parse(VersionUnknown);
				m_Config = config;
				m_StoredScriptClasses = config->scriptClassCount();
			}
			catch (const std::exception &e)
			{
				m_ConfigError = std::string("the Config stream cannot be read: ") + e.what();
				delete config;
			}
		}
	}
	// The time the file was saved at, which every reader of the scene asks it for
	if (m_Config)
		m_Scene->readFileTime(*m_Config);
	else
		m_Scene->readFileTime(stream("Config"));

	// A save of this file writes the Scene rebuilt from the parsed graph: it must give the stored
	// bytes back before an edit can be saved
	{
		std::vector<uint8> rebuilt;
		try
		{
			rebuildScene(*m_Scene, rebuilt);
		}
		catch (const std::exception &e)
		{
			err = "'" + path + "': the Scene cannot be rebuilt from its parsed objects: " + e.what();
			clear();
			return false;
		}
		const std::vector<uint8> *stored = stream("Scene");
		m_Rebuilds = stored && rebuilt == *stored;
		if (!m_Rebuilds)
			m_RebuildError = "a save would not give this file's Scene stream back: rebuilt from its parsed objects it differs " + firstDifference(rebuilt, stored);
	}
	return true;
}

uint16 CMaxDocument::sceneVersion() const
{
	return m_Scene ? m_Scene->version() : 0;
}

bool CMaxDocument::isWritable(std::string &why) const
{
	if (!m_Scene)
	{
		why = "no file is loaded";
		return false;
	}
	if (m_Broken)
	{
		why = "a failed save left the document unusable; load the file again";
		return false;
	}
	if (!m_Rebuilds)
	{
		why = m_RebuildError;
		return false;
	}
	return true;
}

bool CMaxDocument::changedOnDisk(std::string &why) const
{
	if (!NLMISC::CFile::fileExists(m_Path))
	{
		why = "the file no longer exists";
		return true;
	}
	if (NLMISC::CFile::getFileSize(m_Path) != m_FileSize)
	{
		why = "the file size changed";
		return true;
	}
	if (NLMISC::CFile::getFileModificationDate(m_Path) != m_FileTime)
	{
		why = "the file modification time changed";
		return true;
	}
	std::vector<uint8> now;
	std::string err;
	if (!readFileBytes(m_Path, now, err))
	{
		why = err;
		return true;
	}
	if (now != m_FileBytes)
	{
		why = "the file content changed";
		return true;
	}
	return false;
}

bool CMaxDocument::directoriesWriteBack(std::string &why) const
{
	if (!m_Scene)
	{
		why = "no file is loaded";
		return false;
	}
	return directoriesComeBack(m_Streams, m_Config != NULL, why);
}

bool CMaxDocument::buildStreams(std::vector<TStream> &out, std::string &err)
{
	if (!isWritable(err)) return false;
	std::vector<uint8> scene;
	try
	{
		// Back to the parsed state afterwards, so editing continues on the same objects.
		rebuildScene(*m_Scene, scene);
	}
	catch (const std::exception &e)
	{
		m_Broken = true;
		err = std::string("the Scene could not be rebuilt: ") + e.what();
		return false;
	}
	out = m_Streams;
	for (size_t i = 0; i < out.size(); ++i)
		if (out[i].first == "Scene") out[i].second.swap(scene);
	// The two directories an edit that adds an object of a class the file did not have changes: written from
	// their parsed objects when they hold another number of entries than the stored streams, and only then (a
	// file without such an edit keeps both streams byte for byte; entries are added and taken out at the end,
	// so the same number is the same entries)
	if (m_ClassDirectory->entryCount() != m_StoredClassEntries)
	{
		std::vector<uint8> bytes;
		try
		{
			rebuildClassDirectory(*m_ClassDirectory, bytes);
		}
		catch (const std::exception &e)
		{
			m_Broken = true;
			err = std::string("the class directory could not be rebuilt: ") + e.what();
			return false;
		}
		bool found = false;
		for (size_t i = 0; i < out.size(); ++i)
		{
			if (out[i].first != "ClassDirectory3") continue;
			out[i].second.swap(bytes);
			found = true;
		}
		if (!found)
		{
			err = "the file has no ClassDirectory3 stream to write the changed class directory to";
			return false;
		}
	}
	if (m_Config && m_Config->scriptClassCount() != m_StoredScriptClasses)
	{
		std::vector<uint8> bytes;
		CStorageStream ss;
		m_Config->serial(ss);
		ss.swapBuffer(bytes);
		bool found = false;
		for (size_t i = 0; i < out.size(); ++i)
		{
			if (out[i].first != "Config") continue;
			out[i].second.swap(bytes);
			found = true;
		}
		if (!found)
		{
			err = "the file has no Config stream to write the changed definitions of its scripted classes to";
			return false;
		}
	}
	return true;
}

bool CMaxDocument::streamsForSave(const SSaveOptions &options, std::vector<TStream> &streams, std::string &err)
{
	if (!buildStreams(streams, err)) return false;
	for (size_t r = 0; r < options.ReplaceStreams.size(); ++r)
	{
		const TStream &rs = options.ReplaceStreams[r];
		if (rs.first == "Scene" || rs.first == "DllDirectory" || rs.first == "ClassDirectory3")
		{
			err = "the stream " + streamLabel(rs.first) + " is written from the parsed scene, it cannot be replaced";
			return false;
		}
		bool found = false;
		for (size_t i = 0; i < streams.size() && !found; ++i)
		{
			if (streams[i].first == rs.first)
			{
				streams[i].second = rs.second;
				found = true;
			}
		}
		if (!found) streams.push_back(rs);
	}
	// A tool saves the file: it is written as the last saver
	SToolStampReport stamp;
	if (!stampToolSave(streams, stamp, err))
	{
		err = "the file's last saver cannot be written: " + err;
		return false;
	}
	m_StampSaver = stamp.SaverRecord == SaverRecordWritten;
	m_StampCreator = stamp.CreatorWritten;
	m_StampLines = stamp.SummaryLines;
	m_StampNote = stamp.Note;
	if (stamp.SaverRecord == SaverRecordOther)
		nlwarning("MAXDOC: '%s' keeps the last saver it names: %s", m_Path.c_str(), stamp.Note.c_str());
	return true;
}

bool CMaxDocument::checkRebuilds(const std::vector<TStream> &written, std::string &err) const
{
	const std::vector<uint8> *scene = findStream(written, "Scene");
	const std::vector<uint8> *loaded = stream("Scene");
	// The Scene of the load: its rebuild was checked when it was loaded
	if (scene && loaded && *scene == *loaded) return true;
	CDllDirectory *dll = nullptr;
	CClassDirectory3 *cd = nullptr;
	CScene *parsed = nullptr;
	bool ok = parseScene(written, m_Registry, dll, cd, parsed, err);
	if (ok)
	{
		std::vector<uint8> rebuilt;
		try
		{
			rebuildScene(*parsed, rebuilt);
			ok = scene && rebuilt == *scene;
			if (!ok) err = "the written Scene, parsed again, does not rebuild to its bytes: it differs " + firstDifference(rebuilt, scene);
		}
		catch (const std::exception &e)
		{
			ok = false;
			err = std::string("the written Scene, parsed again, cannot be rebuilt: ") + e.what();
		}
	}
	else
	{
		err = "the written file does not parse again: " + err;
	}
	delete parsed;
	delete cd;
	delete dll;
	return ok;
}

bool CMaxDocument::isCompleteBackup(const std::string &path)
{
	return completeCompoundFile(path);
}

bool CMaxDocument::ensureBackup(const std::string &target, std::string &err)
{
	const std::string bak = target + ".bak";
	m_LastSave.BackupPath = bak;
	const bool exists = NLMISC::CFile::fileExists(bak);
	if (exists && completeCompoundFile(bak))
	{
		m_LastSave.Backup = SSaveReport::BackupKept;
		return true;
	}
	if (exists && isReadOnlyFile(bak))
	{
		err = "the backup '" + bak + "' is not a complete file and is read-only: it cannot be written again";
		return false;
	}
	std::vector<uint8> current;
	if (!readFileBytes(target, current, err) || !putInPlace(bak, current, err))
	{
		err = "cannot create the backup '" + bak + "': " + err;
		return false;
	}
	m_LastSave.Backup = exists ? SSaveReport::BackupReplaced : SSaveReport::BackupWritten;
	if (exists) nlwarning("MAXDOC: the backup '%s' was not a complete file: it was written again from '%s'", bak.c_str(), target.c_str());
	return true;
}

bool CMaxDocument::writeVerified(const std::string &target, const std::vector<TStream> &streams, const SSaveOptions &options, bool ownFile,
    std::vector<uint8> &image, std::string &err)
{
	m_LastSave = SSaveReport();
	m_LastSave.Target = target;
	m_LastSave.SaverWritten = m_StampSaver;
	m_LastSave.CreatorWritten = m_StampCreator;
	m_LastSave.SummaryLines = m_StampLines;
	m_LastSave.StampNote = m_StampNote;
	if (isReadOnlyFile(target))
	{
		err = readOnlyError(target);
		return false;
	}
	image.clear();
	if (!options.Assemble && streams == m_Streams && !m_FileBytes.empty() && !m_FileHasTimes)
	{
		// Nothing changed: the file as loaded or last saved, byte for byte (this library lays the
		// streams out in other sectors than the modelling program; a file whose directory holds the
		// time of its save is assembled again, without)
		image = m_FileBytes;
	}
	else
	{
		CStorageOleOut out;
		for (size_t i = 0; i < streams.size(); ++i)
			out.addStream(streams[i].first, streams[i].second);
		if (m_HaveClassId) out.setClassId(m_ClassId);
		if (!out.assemble(image))
		{
			err = "the OLE container could not be assembled";
			return false;
		}
		m_LastSave.Assembled = true;
	}
	// A temporary file next to the target, so the replace is a rename on the same volume.
	std::string temp;
	NLMISC::CFile::getTemporaryOutputFilename(target, temp);
	if (!writeFileDurable(temp, image, err))
	{
		NLMISC::CFile::deleteFile(temp);
		return false;
	}
	// Verify what is on disk before it takes the place of the target.
	{
		std::vector<uint8> back;
		std::vector<TStream> backStreams;
		uint8 classId[16];
		bool haveClassId = false;
		std::string verr;
		bool ok = readFileBytes(temp, back, verr) && readStreams(back, backStreams, classId, haveClassId, verr);
		if (ok && back != image)
		{
			verr = "the file does not read back as written";
			ok = false;
		}
		// (the directory gives the streams in its own order)
		if (ok && backStreams.size() != streams.size())
		{
			verr = "stream count " + NLMISC::toString((uint32)backStreams.size()) + " instead of " + NLMISC::toString((uint32)streams.size());
			ok = false;
		}
		for (size_t i = 0; ok && i < streams.size(); ++i)
		{
			const std::vector<uint8> *b = findStream(backStreams, streams[i].first);
			if (!b || *b != streams[i].second)
			{
				verr = "stream " + streamLabel(streams[i].first) + " does not read back as written";
				ok = false;
			}
		}
		if (ok && (haveClassId != m_HaveClassId || (haveClassId && memcmp(classId, m_ClassId, 16) != 0)))
		{
			verr = "the class id does not read back as written";
			ok = false;
		}
		if (ok) ok = checkRebuilds(backStreams, verr);
		if (!ok)
		{
			NLMISC::CFile::deleteFile(temp);
			err = "verify of the written file failed: " + verr + "; '" + target + "' is unchanged";
			return false;
		}
	}
	// The loaded file is compared with the disk before the backup (a backup of another program's
	// version is not taken) and again just before it is replaced: a save by another program while
	// this one was written is not replaced
	std::string why;
	const bool checkTarget = options.ExpectedBytes || (ownFile && !options.OverwriteChanged);
	if (checkTarget && (options.ExpectedBytes ? !holdsBytes(target, *options.ExpectedBytes, why) : changedOnDisk(why)))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "'" + target + "' changed on disk while it was saved (" + why + "): it is not replaced; reload it, or save over it explicitly";
		return false;
	}
	bool backupTaken = false;
	if (options.KeepBackup && (!ownFile || !m_BackupDone) && NLMISC::CFile::fileExists(target))
	{
		if (!ensureBackup(target, err))
		{
			NLMISC::CFile::deleteFile(temp);
			err += "; '" + target + "' is unchanged";
			return false;
		}
		backupTaken = true;
	}
	if (s_BeforeReplaceHook) s_BeforeReplaceHook(target);
	if (checkTarget && (options.ExpectedBytes ? !holdsBytes(target, *options.ExpectedBytes, why) : changedOnDisk(why)))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "'" + target + "' changed on disk while it was saved (" + why + "): it is not replaced; reload it, or save over it explicitly";
		return false;
	}
	if (!NLMISC::CFile::replaceFile(target, temp))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "cannot replace '" + target + "' (in use, or a read-only folder?); it is unchanged";
		return false;
	}
	m_LastSave.Replaced = true;
	// The backup of the loaded file is taken once, by the first save that replaced it
	if (ownFile && backupTaken) m_BackupDone = true;
	flushFolderOf(target);
	// The file in place must be the one verified.
	std::vector<uint8> placed;
	std::string rerr;
	if (!readFileBytes(target, placed, rerr) || placed != image)
	{
		err = "'" + target + "' does not hold the written file after the replace" + (rerr.empty() ? std::string() : ": " + rerr);
		return false;
	}
	return true;
}

void CMaxDocument::setBeforeReplaceHookForTests(void (*hook)(const std::string &target))
{
	s_BeforeReplaceHook = hook;
}

bool CMaxDocument::save(std::string &err, const SSaveOptions &options)
{
	m_LastSave = SSaveReport();
	if (!isWritable(err)) return false;
	std::string why;
	if (options.ExpectedBytes ? !holdsBytes(m_Path, *options.ExpectedBytes, why) : (!options.OverwriteChanged && changedOnDisk(why)))
	{
		err = "'" + m_Path + "' changed on disk since it was loaded (" + why + "): reload it, or save over it explicitly";
		return false;
	}
	std::vector<TStream> streams;
	if (!streamsForSave(options, streams, err)) return false;
	std::vector<uint8> image;
	if (!writeVerified(m_Path, streams, options, true, image, err)) return false;
	// The bytes verified on disk are the reference for the next save.
	m_Streams.swap(streams);
	m_StoredClassEntries = m_ClassDirectory->entryCount();
	if (m_Config) m_StoredScriptClasses = m_Config->scriptClassCount();
	m_FileBytes.swap(image);
	if (m_LastSave.Assembled) m_FileHasTimes = false;
	m_FileSize = (uint32)m_FileBytes.size();
	m_FileTime = NLMISC::CFile::getFileModificationDate(m_Path);
	return true;
}

bool CMaxDocument::saveTo(const std::string &target, std::string &err, const SSaveOptions &options)
{
	m_LastSave = SSaveReport();
	if (sameName(target, m_Path)) return save(err, options);
	// Another name of the loaded file (a link): a replace under that name would not change the
	// file under the loaded one, or the other way round
	if (samePath(target, m_Path))
	{
		err = "'" + target + "' is another name of the loaded file '" + m_Path + "': save it under the name it was loaded from";
		return false;
	}
	if (!isWritable(err)) return false;
	std::vector<TStream> streams;
	if (!streamsForSave(options, streams, err)) return false;
	std::vector<uint8> image;
	return writeVerified(target, streams, options, false, image, err);
}

bool CMaxDocument::saveCopy(const std::string &path, std::string &err, const SSaveOptions &options)
{
	if (samePath(path, m_Path))
	{
		err = "saveCopy writes to another file; use save for the loaded one";
		return false;
	}
	SSaveOptions copyOptions = options;
	copyOptions.KeepBackup = false;
	return saveTo(path, err, copyOptions);
}

} /* namespace MAX */
} /* namespace PIPELINE */

/* end of file */
