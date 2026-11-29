/**
 * \file max_document.cpp
 * \brief See max_document.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>
#include "max_document.h"

#include <cstdio>
#include <cstring>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/storage_stream.h"
#include "../pipeline_max/dll_directory.h"
#include "../pipeline_max/class_directory_3.h"
#include "../pipeline_max/config.h"
#include "../pipeline_max/scene.h"
#include "max_load.h"

using namespace PIPELINE::MAX;

namespace PMAXDOC {

bool readFileBytes(const std::string &path, std::vector<uint8> &out, std::string &err)
{
	out.clear();
	FILE *f = NLMISC::nlfopen(path, "rb");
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

bool writeFileBytes(const std::string &path, const std::vector<uint8> &data, std::string &err)
{
	FILE *f = NLMISC::nlfopen(path, "wb");
	if (!f)
	{
		err = "cannot create '" + path + "'";
		return false;
	}
	bool ok = data.empty() || fwrite(&data[0], 1, data.size(), f) == data.size();
	if (fflush(f) != 0) ok = false;
	if (fclose(f) != 0) ok = false;
	if (!ok) err = "cannot write '" + path + "' (disk full?)";
	return ok;
}

std::string streamLabel(const std::string &name)
{
	return (!name.empty() && name[0] == '\05') ? name.substr(1) : name;
}

// Read every root-level stream of an OLE file image, in directory order.
bool readStreams(const std::vector<uint8> &file, std::vector<CMaxDocument::TStream> &out, uint8 classId[16], bool &haveClassId, std::string &err)
{
	CStorageOleIn in;
	if (!in.openMemory(file))
	{
		err = "not an OLE compound file";
		return false;
	}
	if (!in.otherEntries().empty())
	{
		err = "the file holds OLE entries other than root-level streams (" + streamLabel(in.otherEntries()[0]) + ", ...), which this tool would not keep";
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
	return true;
}

} /* anonymous namespace */

bool replaceFileBytes(const std::string &target, const std::vector<uint8> &bytes, std::string &err)
{
	std::string temp;
	NLMISC::CFile::getTemporaryOutputFilename(target, temp);
	if (!writeFileBytes(temp, bytes, err))
	{
		NLMISC::CFile::deleteFile(temp);
		return false;
	}
	std::vector<uint8> back;
	std::string rerr;
	if (!readFileBytes(temp, back, rerr) || back != bytes)
	{
		NLMISC::CFile::deleteFile(temp);
		err = "'" + temp + "' does not read back as written" + (rerr.empty() ? std::string() : ": " + rerr) + "; '" + target + "' is unchanged";
		return false;
	}
	if (!NLMISC::CFile::replaceFile(target, temp))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "cannot replace '" + target + "' (in use or read-only directory?); it is unchanged";
		return false;
	}
	std::vector<uint8> placed;
	if (!readFileBytes(target, placed, rerr) || placed != bytes)
	{
		err = "'" + target + "' does not hold the written bytes after the replace" + (rerr.empty() ? std::string() : ": " + rerr);
		return false;
	}
	return true;
}

CMaxDocument::CMaxDocument()
    : m_HaveClassId(false)
    , m_FileSize(0)
    , m_FileTime(0)
    , m_Dll(nullptr)
    , m_ClassDirectory(nullptr)
    , m_Scene(nullptr)
    , m_Config(nullptr)
    , m_BackupDone(false)
    , m_Broken(false)
    , m_Rebuilds(false)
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
	m_BackupDone = false;
	m_Broken = false;
	m_Rebuilds = false;
	m_RebuildError.clear();
}

const std::vector<uint8> *CMaxDocument::stream(const std::string &name) const
{
	for (size_t i = 0; i < m_Streams.size(); ++i)
		if (m_Streams[i].first == name) return &m_Streams[i].second;
	return nullptr;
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
	if (!readStreams(file, streams, classId, haveClassId, err))
	{
		err = "'" + path + "': " + err;
		return false;
	}

	CDllDirectory *dll = new CDllDirectory();
	CClassDirectory3 *cd = new CClassDirectory3(dll);
	CScene *scene = new CScene(PMAXLOAD::sceneRegistry(), dll, cd);
	const char *step = "DllDirectory";
	try
	{
		const std::vector<uint8> *b = nullptr;
		for (size_t i = 0; i < streams.size(); ++i)
			if (streams[i].first == "DllDirectory") b = &streams[i].second;
		if (!b) throw EStorage("no DllDirectory stream");
		{
			CStorageStream ss(*b);
			dll->serial(ss);
			dll->parse(VersionUnknown);
		}
		step = "ClassDirectory3";
		b = nullptr;
		for (size_t i = 0; i < streams.size(); ++i)
			if (streams[i].first == "ClassDirectory3") b = &streams[i].second;
		if (!b) throw EStorage("no ClassDirectory3 stream");
		{
			CStorageStream ss(*b);
			cd->serial(ss);
			cd->parse(VersionUnknown);
		}
		step = "Scene";
		b = nullptr;
		for (size_t i = 0; i < streams.size(); ++i)
			if (streams[i].first == "Scene") b = &streams[i].second;
		if (!b) throw EStorage("no Scene stream");
		{
			CStorageStream ss(*b);
			scene->serial(ss);
			scene->parse(VersionUnknown);
		}
	}
	catch (const std::exception &e)
	{
		err = "'" + path + "': " + step + ": " + e.what();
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
	m_Dll = dll;
	m_ClassDirectory = cd;
	m_Scene = scene;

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
			}
			catch (const std::exception &e)
			{
				m_ConfigError = std::string("the Config stream cannot be read: ") + e.what();
				delete config;
			}
		}
	}

	// A save of this file writes the Scene rebuilt from the parsed graph: it must give the stored
	// bytes back before an edit can be saved
	{
		std::vector<uint8> rebuilt;
		try
		{
			m_Scene->clean();
			m_Scene->build(VersionUnknown);
			m_Scene->disown();
			CStorageStream ss;
			m_Scene->serial(ss);
			ss.swapBuffer(rebuilt);
			m_Scene->parse(VersionUnknown);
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
		{
			size_t at = 0;
			while (stored && at < rebuilt.size() && at < stored->size() && rebuilt[at] == (*stored)[at])
				++at;
			m_RebuildError = "a save would not give this file's Scene stream back: rebuilt from its parsed objects it differs from byte "
			    + NLMISC::toString((uint32)at) + " (" + NLMISC::toString((uint32)rebuilt.size()) + " bytes rebuilt, " + NLMISC::toString((uint32)(stored ? stored->size() : 0)) + " stored)";
		}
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

bool CMaxDocument::buildStreams(std::vector<TStream> &out, std::string &err)
{
	if (!isWritable(err)) return false;
	std::vector<uint8> scene;
	try
	{
		m_Scene->clean();
		m_Scene->build(VersionUnknown);
		m_Scene->disown();
		CStorageStream ss;
		m_Scene->serial(ss);
		ss.swapBuffer(scene);
		// Back to the parsed state so editing continues on the same objects.
		m_Scene->parse(VersionUnknown);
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
	return true;
}

bool CMaxDocument::writeVerified(const std::string &target, const std::vector<TStream> &streams, std::string &err, bool keepBackup)
{
	std::vector<uint8> image;
	if (streams == m_Streams && !m_FileBytes.empty())
	{
		// Nothing changed: the file as loaded or last saved, byte for byte (the container this
		// library assembles lays the streams out in other sectors than the modelling program)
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
	}
	// A temporary file next to the target, so the replace is a rename on the same volume.
	std::string temp;
	NLMISC::CFile::getTemporaryOutputFilename(target, temp);
	if (!writeFileBytes(temp, image, err))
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
		if (ok && backStreams.size() != streams.size())
		{
			verr = "stream count " + NLMISC::toString((uint32)backStreams.size()) + " instead of " + NLMISC::toString((uint32)streams.size());
			ok = false;
		}
		for (size_t i = 0; ok && i < streams.size(); ++i)
		{
			const std::vector<uint8> *b = nullptr;
			for (size_t j = 0; j < backStreams.size(); ++j)
				if (backStreams[j].first == streams[i].first) b = &backStreams[j].second;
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
		if (!ok)
		{
			NLMISC::CFile::deleteFile(temp);
			err = "verify of the written file failed: " + verr + "; '" + target + "' is unchanged";
			return false;
		}
	}
	if (keepBackup && !m_BackupDone && NLMISC::CFile::fileExists(target))
	{
		std::string bak = target + ".bak";
		if (!NLMISC::CFile::fileExists(bak))
		{
			if (!NLMISC::CFile::copyFile(bak, target, true))
			{
				NLMISC::CFile::deleteFile(temp);
				err = "cannot create the backup '" + bak + "'; '" + target + "' is unchanged";
				return false;
			}
		}
		m_BackupDone = true;
	}
	if (!NLMISC::CFile::replaceFile(target, temp))
	{
		NLMISC::CFile::deleteFile(temp);
		err = "cannot replace '" + target + "' (in use or read-only directory?); it is unchanged";
		return false;
	}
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

bool CMaxDocument::save(std::string &err, const SSaveOptions &options)
{
	if (!isWritable(err)) return false;
	std::string why;
	if (!options.OverwriteChanged && changedOnDisk(why))
	{
		err = "'" + m_Path + "' changed on disk since it was loaded (" + why + "): reload it, or save over it explicitly";
		return false;
	}
	std::vector<TStream> streams;
	if (!buildStreams(streams, err)) return false;
	if (!writeVerified(m_Path, streams, err, options.KeepBackup)) return false;
	// The written file is now the reference for the next save.
	m_Streams.swap(streams);
	std::string rerr;
	readFileBytes(m_Path, m_FileBytes, rerr);
	m_FileSize = (uint32)m_FileBytes.size();
	m_FileTime = NLMISC::CFile::getFileModificationDate(m_Path);
	return true;
}

bool CMaxDocument::saveCopy(const std::string &path, std::string &err)
{
	if (!isWritable(err)) return false;
	if (NLMISC::CPath::standardizePath(path, false) == NLMISC::CPath::standardizePath(m_Path, false))
	{
		err = "saveCopy writes to another file; use save for the loaded one";
		return false;
	}
	std::vector<TStream> streams;
	if (!buildStreams(streams, err)) return false;
	return writeVerified(path, streams, err, false);
}

} /* namespace PMAXDOC */

/* end of file */
