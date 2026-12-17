/**
 * \file tool_stamp.h
 * \brief What a tool writes into a .max file as the one who saved it last
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The modelling program writes into every file it saves who saved it last: the Windows user and
 * computer names and its licence, in a record of the Config stream (chunk 0x2130), and the user
 * and computer names again in the contents list of the document summary ("User Name=",
 * "Computer Name="); the compound file's directory carries the time of the save. A file a tool
 * saves names a generic saver instead (ToolSaverUserName, ToolSaverComputerName, no licence): the
 * person and the machine that saved the file in the modelling program did not make the tool's
 * save, and the file would name them all the same. The record of the file's creator is kept when it
 * names no licence; one that names a licence is written as the generic record too.
 * CStorageOleOut writes no times into the directory.
 *
 * stampToolSave is one step of a tool's save: CMaxDocument's saves call it, and so does every
 * other tool that writes a .max file. Reading a file and writing its streams back unchanged
 * (CStorageOleIn, CStorageOleOut) does not call it.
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

#ifndef PIPELINE_TOOL_STAMP_H
#define PIPELINE_TOOL_STAMP_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

namespace PIPELINE {
namespace MAX {

/// The user name a tool writes as the last saver of a file
extern const char *const ToolSaverUserName;
/// The computer name a tool writes as the last saver of a file
extern const char *const ToolSaverComputerName;

/// The saver record of a Config stream
enum TSaverRecord
{
	/// The stream holds none (no chunk 0x2130)
	SaverRecordNone,
	/// The tool was written as the last saver
	SaverRecordWritten,
	/// The stream holds a record this library does not write (another layout: the program of an
	/// older version wrote one record only; or a file of another scene version), left as it was
	SaverRecordOther
};

/// What stampToolSave did
struct SToolStampReport
{
	TSaverRecord SaverRecord;
	/// The record of the file's creator named a licence and was written as the generic record too
	bool CreatorWritten;
	/// The "User Name=" and "Computer Name=" lines of the document summary that were written
	uint SummaryLines;
	/// What was left as it was and why (no Config stream, no saver record, a record of another
	/// layout or version)
	std::string Note;
	SToolStampReport()
	    : SaverRecord(SaverRecordNone)
	    , CreatorWritten(false)
	    , SummaryLines(0)
	{
	}
};

/// The bytes of the four entries of the last saver record a tool writes (user, computer and the
/// two entries of the licence, which name none), in the order the record holds them, as chunks
/// 0x0140, 0x0150, 0x0160 and 0x0170 of the Config chunk 0x2130/0x0110/0x0300
void toolSaverEntries(std::vector<std::vector<uint8> > &entries);

/// Write the generic last saver into the Config stream (the saver record, chunk
/// 0x2130/0x0110/0x0300, entries 0x0140 to 0x0170; every other byte as it was). The creator entries
/// 0x0100 to 0x0130 stay as they are, unless they name a licence (their licence entries are not
/// those of the generic record): then they are written as the generic record too, and
/// creatorWritten is set. record says what the stream held; with SaverRecordOther, note says which
/// layout it found and config is unchanged. False with err, and config unchanged, when the stream is
/// not a list of chunks or holds the chunk 0x2130 twice.
bool stampConfigSaver(std::vector<uint8> &config, TSaverRecord &record, bool &creatorWritten, std::string &note, std::string &err);

/// Write the generic names into the "User Name=" and "Computer Name=" lines of the contents list of
/// a document summary stream (property 13 of the section of the document summary, the strings
/// rewritten, the offsets that follow it moved; every other byte as it was). lines is the number of
/// lines written (0: none in the stream, which is then unchanged). False with err, and summary
/// unchanged, when the stream is not a property set this function reads.
bool stampSummaryNames(std::vector<uint8> &summary, uint &lines, std::string &err);

/// The step of a tool's save: stampConfigSaver on the Config stream and stampSummaryNames on the
/// document summary stream of a file's streams. The saver record is written in files of scene
/// version 0x200e (the version whose record this library writes); the record of a file of another
/// version is left as it is (SaverRecordOther, the note says why). False with err, and the streams
/// unchanged, when a stream cannot be read.
bool stampToolSave(std::vector<std::pair<std::string, std::vector<uint8> > > &streams, SToolStampReport &report, std::string &err);

/// What a file holds of what a tool's save writes (pipeline_max_clean_saver --check)
enum TToolStampState
{
	/// The file is as a tool writes it: stamping it changes nothing, its directory holds no times
	ToolStampClean,
	/// The record of its creator names a licence
	ToolStampNamesALicence,
	/// Its last saver, its summary lines or the times of its directory are not those a tool writes
	ToolStampNamesAnotherSaver
};

/// The state of a file from its streams, the same stamped by stampToolSave with its report, and
/// whether its directory holds times
TToolStampState toolStampState(const std::vector<std::pair<std::string, std::vector<uint8> > > &streams,
    const std::vector<std::pair<std::string, std::vector<uint8> > > &stamped, const SToolStampReport &report, bool hasTimes);

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_TOOL_STAMP_H */

/* end of file */
