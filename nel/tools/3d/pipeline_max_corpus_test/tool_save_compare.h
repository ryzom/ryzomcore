/**
 * \file tool_save_compare.h
 * \brief A file a tool saved, compared with the file it read
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * Every save of the document class (PIPELINE::MAX::CMaxDocument) has the step that writes the saver
 * records a tool writes into the Config stream and the document summary (PIPELINE::MAX::stampToolSave,
 * tool_stamp.h). A save that changes nothing therefore writes the input as read with that step applied:
 * a null save is compared with exactly that, the input with the same step applied in memory, "identical
 * to the input with the tool's saver records": every stream byte for byte, in its order, and the class
 * id of the file. The streams an edit must leave alone are compared the same way. A stream that differs
 * is named.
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

#ifndef PIPELINE_MAX_CORPUS_TEST_TOOL_SAVE_COMPARE_H
#define PIPELINE_MAX_CORPUS_TEST_TOOL_SAVE_COMPARE_H

#include <nel/misc/types_nl.h>

#include <string>
#include <utility>
#include <vector>

namespace TOOLSAVE {

typedef std::vector<std::pair<std::string, std::vector<uint8>>> TStreams;

/// What the comparisons say a null save or the streams left alone by an edit are compared with
extern const char *const AgainstToolSave;

/// A .max file as read: its root streams in the order of its directory, the names of its other entries, its class id
struct SFileStreams
{
	TStreams Streams;
	std::vector<std::string> Other;
	uint8 ClassId[16];
	bool HaveClassId;
	SFileStreams();
};

/// Read a file. False with err when it is no compound file or a stream of it does not read.
bool readFile(const std::string &path, SFileStreams &out, std::string &err);

/// The stream of that name, or nullptr
const std::vector<uint8> *findStream(const SFileStreams &file, const std::string &name);

/// The name of a stream as a message gives it (without the leading 0x05 of the property set streams)
std::string streamLabel(const std::string &name);

/// What a tool's save writes for a file read as read: the same streams, in the same order, the same other entries and
/// class id, with the saver records a tool writes (PIPELINE::MAX::stampToolSave). False with err when the step cannot
/// be applied (a Config that is no list of chunks, a document summary that is no property set the step reads).
bool asAToolSavesIt(const SFileStreams &read, SFileStreams &out, std::string &err);

/// A written file against what it must be: the same streams (each of expected written, none more), each byte for byte
/// but the Scene when sceneToo is false, in the same order, the same other entries and the same class id. against says
/// what expected is ("the input with the tool's saver records", AgainstToolSave; "the input"). False with err naming
/// every stream that differs ("stream Config differs from <against> (5662 -> 5669 bytes)"), that is not written or that
/// is written for none read, else the order, the other entries or the class id.
bool compare(const SFileStreams &expected, const SFileStreams &written, bool sceneToo, const std::string &against, std::string &err);

} /* namespace TOOLSAVE */

#endif /* PIPELINE_MAX_CORPUS_TEST_TOOL_SAVE_COMPARE_H */

/* end of file */
