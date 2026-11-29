/**
 * \file max_document.h
 * \brief A .max file opened for editing: every stream kept as read, the Scene parsed, saved back
 * through a temporary file with a verify pass.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Load keeps the bytes of every root-level stream, the root class id, and the size, modification
 * time and bytes of the file. The DllDirectory, ClassDirectory3 and Scene streams are parsed
 * (and Config when asked, for the stored scripted plugin definitions). Save writes the Scene
 * rebuilt from the parsed graph and every other stream verbatim, in the stream order of the
 * source, unknown streams included; when every stream is the one loaded (or last saved), the
 * bytes of that file are written as they were, container layout included. A file with directory
 * entries other than root-level streams (storages) is refused, as those would be lost. The file
 * is written to a temporary file in the
 * target directory, verified (read back, stream by stream against what was meant to be
 * written), then put in place of the target with NLMISC::CFile::replaceFile; the first save over
 * the loaded file can keep a one-time <name>.max.bak. Overwriting a file that changed on disk
 * since load is refused unless the caller says so. After a save the Scene is parsed again, so
 * editing continues on the same objects (typed views such as CParamBlock2::SParam pointers are
 * rebuilt and must be looked up again). All paths are UTF-8.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_DOCUMENT_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_DOCUMENT_H

#include <nel/misc/types_nl.h>

#include <string>
#include <utility>
#include <vector>

namespace PIPELINE {
namespace MAX {
class CDllDirectory;
class CClassDirectory3;
class CConfig;
class CScene;
}
}

namespace PMAXDOC {

/// Read a whole file (UTF-8 path). False with err set when it cannot be read.
bool readFileBytes(const std::string &path, std::vector<uint8> &out, std::string &err);
/// Put bytes in place of a file the way CMaxDocument::save does: a temporary file in the target
/// directory, read back and compared, then CFile::replaceFile, then the file in place compared
/// again. False with err set when any step fails (the target is then as it was, unless the last
/// comparison failed, which err says).
bool replaceFileBytes(const std::string &target, const std::vector<uint8> &bytes, std::string &err);

class CMaxDocument
{
public:
	typedef std::pair<std::string, std::vector<uint8> > TStream;

	struct SSaveOptions
	{
		/// Keep <target>.bak, a copy of the file being replaced, when no such file exists yet
		bool KeepBackup;
		/// Overwrite the loaded file even when it changed on disk since load (or the last save)
		bool OverwriteChanged;
		SSaveOptions()
		    : KeepBackup(true)
		    , OverwriteChanged(false)
		{
		}
	};

	CMaxDocument();
	~CMaxDocument();

	/// Load a .max file. With loadConfig the Config stream is parsed too (a Config that cannot
	/// be decoded is not an error of the load: config() is then NULL and configError() says
	/// why). Returns false with err set when the file cannot be read or parsed.
	bool load(const std::string &path, std::string &err, bool loadConfig = true);
	/// Load the image of a .max file held in memory as the file at path (path() is path, a save
	/// writes there). The image counts as what was loaded: changedOnDisk compares the file at path
	/// with it, so saving over a file that holds other bytes needs OverwriteChanged.
	bool loadImage(const std::string &path, const std::vector<uint8> &image, std::string &err, bool loadConfig = true);
	/// The bytes of the file as loaded or last saved
	inline const std::vector<uint8> &fileBytes() const { return m_FileBytes; }
	/// True after a successful load, until a failed save leaves the scene unusable.
	inline bool isLoaded() const { return m_Scene != nullptr && !m_Broken; }

	inline const std::string &path() const { return m_Path; }
	inline PIPELINE::MAX::CScene *scene() const { return m_Scene; }
	inline PIPELINE::MAX::CDllDirectory *dllDirectory() const { return m_Dll; }
	inline PIPELINE::MAX::CClassDirectory3 *classDirectory() const { return m_ClassDirectory; }
	inline PIPELINE::MAX::CConfig *config() const { return m_Config; }
	inline const std::string &configError() const { return m_ConfigError; }
	/// The Scene stream version (its root chunk id)
	uint16 sceneVersion() const;
	/// Whether save() is allowed for this file, and why not: the load rebuilds the Scene from its
	/// parsed objects once, and a file whose Scene does not come back byte for byte is not saved
	/// (whatever its version).
	bool isWritable(std::string &why) const;

	/// The streams as last read or written, in source order
	inline const std::vector<TStream> &streams() const { return m_Streams; }
	const std::vector<uint8> *stream(const std::string &name) const;

	/// True when the file at path() differs from what was loaded or last saved (size,
	/// modification time or content); why says what differs. A missing file counts as changed.
	bool changedOnDisk(std::string &why) const;

	/// The streams a save would write now: the rebuilt Scene and every other stream verbatim.
	/// Rebuilding parses the scene again afterwards.
	bool buildStreams(std::vector<TStream> &out, std::string &err);

	/// Save over path(). Refused when the file is not writable, when it changed on disk (unless
	/// OverwriteChanged), or when the write or the verify fails (the file in place is then the
	/// old one, err says what happened).
	bool save(std::string &err, const SSaveOptions &options = SSaveOptions());
	/// Save to another path (no backup is made, nothing is compared with the disk). The document
	/// keeps its own path.
	bool saveCopy(const std::string &path, std::string &err);

private:
	CMaxDocument(const CMaxDocument &);
	CMaxDocument &operator=(const CMaxDocument &);

	void clear();
	bool writeVerified(const std::string &target, const std::vector<TStream> &streams, std::string &err, bool keepBackup);

	std::string m_Path;
	std::vector<TStream> m_Streams;
	uint8 m_ClassId[16];
	bool m_HaveClassId;

	// The file as loaded or last saved
	uint32 m_FileSize;
	uint32 m_FileTime;
	std::vector<uint8> m_FileBytes;

	PIPELINE::MAX::CDllDirectory *m_Dll;
	PIPELINE::MAX::CClassDirectory3 *m_ClassDirectory;
	PIPELINE::MAX::CScene *m_Scene;
	PIPELINE::MAX::CConfig *m_Config;
	std::string m_ConfigError;
	bool m_BackupDone;
	bool m_Broken;
	/// The null rebuild of the load gave the stored Scene back
	bool m_Rebuilds;
	std::string m_RebuildError;
};

} /* namespace PMAXDOC */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_DOCUMENT_H */

/* end of file */
