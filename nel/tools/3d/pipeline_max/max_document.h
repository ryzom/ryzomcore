/**
 * \file max_document.h
 * \brief CMaxDocument
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * A .max file loaded whole, edited through its parsed scene and saved back.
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

#ifndef PIPELINE_MAX_DOCUMENT_H
#define PIPELINE_MAX_DOCUMENT_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

// NeL includes

// Project includes

namespace PIPELINE {
namespace MAX {

class CDllDirectory;
class CClassDirectory3;
class CConfig;
class CScene;
class CSceneClassRegistry;

/// Read a whole file (UTF-8 path). False with err set when it cannot be read.
bool readFileBytes(const std::string &path, std::vector<uint8> &out, std::string &err);
/// Put bytes in place of a file the way a document save does: a temporary file in the target's
/// folder, flushed to the disk, read back and compared, then CFile::replaceFile, then the file in
/// place compared again. A read-only target is refused, and with expected one that does not hold
/// those bytes just before the replace. False with err set when any step fails (the target is then
/// as it was, unless the last comparison failed, which err says).
bool replaceFileBytes(const std::string &target, const std::vector<uint8> &bytes, std::string &err, const std::vector<uint8> *expected = nullptr);

/**
 * \brief CMaxDocument
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Loads every root-level stream of a .max file (an OLE compound file of streams; a file with
 * storages or with stream names this library cannot keep is refused), parses DllDirectory,
 * ClassDirectory3 and Scene (and optionally Config), and saves the file back: the Scene rebuilt
 * from the parsed scene (clean, build, disown, serial, then parsed again so editing goes on on
 * the same objects), every other stream as it was loaded. Two streams more are written from
 * their parsed objects, when an edit that adds an object of a class the file did not have
 * changed them and only then: ClassDirectory3 with the class entry added (CClassDirectory3::
 * getOrCreateIndex) and Config with the definition of a scripted class added (CConfig::
 * addScriptClass).
 *
 * What makes a file writable is the library alone: the load rebuilds the untouched Scene once,
 * and a file whose Scene does not come back byte for byte is not saved (isWritable says from
 * which byte). Any version of the file format: the edits check their own layouts.
 *
 * A save:
 * - refuses a target that is read-only, and over the loaded file one that changed on disk since
 *   the load or the last save (checked again just before the replace);
 * - writes a tool as the file's last saver (stampToolSave, tool_stamp.h): the saver record of the
 *   Config stream and the "User Name=" and "Computer Name=" lines of the document summary name
 *   ToolSaverUserName and ToolSaverComputerName and no licence, and so does the creator record when it
 *   names a licence (SSaveReport::CreatorWritten); a saver record this library does
 *   not write (an older layout, another scene version) is kept and SSaveReport::StampNote says so;
 *   a file whose Config or document summary stream cannot be read is not saved;
 * - writes the file as it was loaded, byte for byte, when no stream changed and its directory
 *   holds no times (unless SSaveOptions::Assemble), else assembles the container with this
 *   library's writer, which writes no times;
 * - writes it to a temporary file in the target's folder, flushed to the disk, reads it back and
 *   requires every stream and the class id to be what was written, and the written Scene,
 *   parsed again in a scene of its own, to rebuild to its bytes;
 * - with KeepBackup, before the first replace of a target: <target>.bak, a copy of the file being
 *   replaced, written through a temporary file and flushed; a <target>.bak that exists is kept
 *   when it is a complete compound file whose streams read, else written again;
 * - replaces the target in one step (CFile::replaceFile) and compares the file in place with
 *   what was verified.
 * The bytes verified become the document's reference for the next save of its own file.
 */
class CMaxDocument
{
public:
	typedef std::pair<std::string, std::vector<uint8> > TStream;

	struct SSaveOptions
	{
		/// Keep <target>.bak, a copy of the file being replaced (see the class comment)
		bool KeepBackup;
		/// Overwrite the loaded file even when it changed on disk since load (or the last save)
		bool OverwriteChanged;
		/// Assemble the container with this library's writer even when no stream changed (the
		/// default writes the file as loaded then): every file a tool writes then has the same
		/// layout, so two saves differ only in the bytes of what changed
		bool Assemble;
		/// Streams written in place of the stored ones of that name (added after the others when
		/// the file has none of that name), for this save
		std::vector<TStream> ReplaceStreams;
		/// When not NULL: the bytes the target must hold, checked when the save starts and again
		/// just before the replace, in place of the comparison with what the document loaded (for a
		/// caller that keeps the file's state itself)
		const std::vector<uint8> *ExpectedBytes;
		SSaveOptions()
		    : KeepBackup(true)
		    , OverwriteChanged(false)
		    , Assemble(false)
		    , ExpectedBytes(nullptr)
		{
		}
	};

	/// What the last save did
	struct SSaveReport
	{
		enum TBackup
		{
			/// No backup was asked for, or the target did not exist
			BackupNone,
			/// A backup of the target was written
			BackupWritten,
			/// The backup that existed was kept
			BackupKept,
			/// The backup that existed was not complete and was written again
			BackupReplaced
		};
		std::string Target;
		std::string BackupPath;
		TBackup Backup;
		/// The container was assembled (false: the file as loaded was written)
		bool Assembled;
		/// The target was replaced by the written file. A save that failed with this false left the
		/// target as it was; one that failed with it true found other bytes in place after the
		/// replace (the error says so)
		bool Replaced;
		/// The tool was written as the last saver: the saver record of the Config stream (false: the
		/// file has none or one this library does not write, StampNote says which) and the lines of
		/// the document summary
		bool SaverWritten;
		/// The creator record named a licence and was written as the generic record too
		bool CreatorWritten;
		uint SummaryLines;
		std::string StampNote;
		SSaveReport()
		    : Backup(BackupNone)
		    , Assembled(false)
		    , Replaced(false)
		    , SaverWritten(false)
		    , CreatorWritten(false)
		    , SummaryLines(0)
		{
		}
	};

	/// With the registry the scene is parsed against (NULL: fullSceneClassRegistry)
	explicit CMaxDocument(const CSceneClassRegistry *registry = nullptr);
	~CMaxDocument();

	/// Load a .max file. With loadConfig the Config stream is parsed too (a Config that cannot be
	/// decoded is not an error of the load: config() is then NULL and configError() says why).
	/// Returns false with err set when the file cannot be read or parsed.
	bool load(const std::string &path, std::string &err, bool loadConfig = true);
	/// Load the image of a .max file held in memory as the file at path (path() is path, a save
	/// writes there). The image counts as what was loaded: changedOnDisk compares the file at path
	/// with it, so saving over a file that holds other bytes needs OverwriteChanged.
	bool loadImage(const std::string &path, const std::vector<uint8> &image, std::string &err, bool loadConfig = true);
	/// After a failed load: the file changed while it was read (another program writing it); a load
	/// again may succeed
	inline bool loadInterrupted() const { return m_LoadInterrupted; }
	/// The bytes of the file as loaded or last saved
	inline const std::vector<uint8> &fileBytes() const { return m_FileBytes; }
	/// True after a successful load, until a failed save leaves the scene unusable.
	inline bool isLoaded() const { return m_Scene != nullptr && !m_Broken; }

	inline const std::string &path() const { return m_Path; }
	inline CScene *scene() const { return m_Scene; }
	inline CDllDirectory *dllDirectory() const { return m_Dll; }
	inline CClassDirectory3 *classDirectory() const { return m_ClassDirectory; }
	inline CConfig *config() const { return m_Config; }
	inline const std::string &configError() const { return m_ConfigError; }
	/// The Scene stream version (its root chunk id)
	uint16 sceneVersion() const;
	/// Whether a save is allowed for this file, and why not: the load rebuilds the Scene from its
	/// parsed objects once, and a file whose Scene does not come back byte for byte is not saved.
	bool isWritable(std::string &why) const;

	/// The streams as last read or written, in source order
	inline const std::vector<TStream> &streams() const { return m_Streams; }
	const std::vector<uint8> *stream(const std::string &name) const;
	/// Every root-level stream of a compound file, in directory order, and its class id (false
	/// when it has none); false with err when the file cannot be read or holds other entries
	static bool readFileStreams(const std::string &path, std::vector<TStream> &out, std::string &err);

	/// True when the file at path() differs from what was loaded or last saved (size,
	/// modification time or content); why says what differs. A missing file counts as changed.
	bool changedOnDisk(std::string &why) const;

	/// The streams a save would write now: the rebuilt Scene, ClassDirectory3 and Config when an edit
	/// changed the number of their entries (see the class comment), and every other stream as stored.
	/// Rebuilding parses the scene again afterwards.
	bool buildStreams(std::vector<TStream> &out, std::string &err);
	/// Whether ClassDirectory3 and Config (when it was loaded), parsed from the stored streams and written as
	/// buildStreams writes them, give the stored bytes back: the null rebuild of the two streams an edit that
	/// adds a class entry or a definition makes a save write. Nothing of the document changes. An edit that adds
	/// objects is to be refused on a file where this is false: why says which stream differs and where
	/// ("this file's class directory is not written back as stored: ...").
	bool directoriesWriteBack(std::string &why) const;

	/// Save over path() (see the class comment). False with err when the file is not writable,
	/// changed on disk (unless OverwriteChanged), is read-only, or when the write or a check fails
	/// (the file in place is then the old one, err says what happened).
	bool save(std::string &err, const SSaveOptions &options = SSaveOptions());
	/// Save to another file, replacing it when it exists (with KeepBackup, after a backup of it);
	/// the document keeps its own path and reference. A target that names the loaded file is saved
	/// with save(); another name of it (a link) is refused.
	bool saveTo(const std::string &target, std::string &err, const SSaveOptions &options = SSaveOptions());
	/// Save to another file without a backup; refused for the loaded file (any spelling of it)
	bool saveCopy(const std::string &path, std::string &err, const SSaveOptions &options = SSaveOptions());
	/// What the last save did
	inline const SSaveReport &lastSaveReport() const { return m_LastSave; }

	/// Whether two paths name the same file: absolute and standardized (case-insensitively on
	/// Windows), or two existing names of one file
	static bool samePath(const std::string &a, const std::string &b);
	/// Whether a file is a complete backup: a compound file whose every stream reads. A save with
	/// KeepBackup keeps such a <target>.bak as it is and writes one that is not again.
	static bool isCompleteBackup(const std::string &path);
	/// For tests: called during a save after the backup, just before the target is compared with
	/// what it must hold for the last time and replaced (NULL: none)
	static void setBeforeReplaceHookForTests(void (*hook)(const std::string &target));

private:
	CMaxDocument(const CMaxDocument &);
	CMaxDocument &operator=(const CMaxDocument &);

	void clear();
	bool streamsForSave(const SSaveOptions &options, std::vector<TStream> &streams, std::string &err);
	bool writeVerified(const std::string &target, const std::vector<TStream> &streams, const SSaveOptions &options, bool ownFile,
	    std::vector<uint8> &image, std::string &err);
	bool checkRebuilds(const std::vector<TStream> &written, std::string &err) const;
	bool ensureBackup(const std::string &target, std::string &err);

	const CSceneClassRegistry *m_Registry;
	std::string m_Path;
	std::vector<TStream> m_Streams;
	uint8 m_ClassId[16];
	bool m_HaveClassId;

	// The file as loaded or last saved
	uint32 m_FileSize;
	uint32 m_FileTime;
	std::vector<uint8> m_FileBytes;
	/// Its directory holds times (a save then assembles the container even when no stream changed)
	bool m_FileHasTimes;
	/// What the stamp of the streams being saved did (copied into m_LastSave)
	bool m_StampSaver;
	bool m_StampCreator;
	uint m_StampLines;
	std::string m_StampNote;

	CDllDirectory *m_Dll;
	CClassDirectory3 *m_ClassDirectory;
	CScene *m_Scene;
	CConfig *m_Config;
	std::string m_ConfigError;
	bool m_BackupDone;
	bool m_LoadInterrupted;
	bool m_Broken;
	/// The null rebuild of the load gave the stored Scene back
	bool m_Rebuilds;
	std::string m_RebuildError;
	/// The entries the stored ClassDirectory3 stream holds and the definitions of scripted classes the stored
	/// Config stream holds: a save writes either stream from its parsed object when that holds another number
	uint16 m_StoredClassEntries;
	uint m_StoredScriptClasses;
	SSaveReport m_LastSave;
};

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* PIPELINE_MAX_DOCUMENT_H */

/* end of file */
