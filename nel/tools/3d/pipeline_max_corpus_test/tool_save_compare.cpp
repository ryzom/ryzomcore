/**
 * \file tool_save_compare.cpp
 * \brief A file a tool saved, compared with the file it read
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
#include "tool_save_compare.h"

#include <cstring>

#include <nel/misc/common.h>

#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/tool_stamp.h"

namespace TOOLSAVE {

const char *const AgainstToolSave = "the input with the tool's saver records";

SFileStreams::SFileStreams()
    : HaveClassId(false)
{
	memset(ClassId, 0, sizeof(ClassId));
}

bool readFile(const std::string &path, SFileStreams &out, std::string &err)
{
	PIPELINE::MAX::CStorageOleIn in;
	if (!in.open(path))
	{
		err = "'" + path + "' is not a compound file";
		return false;
	}
	out = SFileStreams();
	const std::vector<std::string> &names = in.streamNames();
	for (size_t i = 0; i < names.size(); ++i)
	{
		out.Streams.push_back(std::make_pair(names[i], std::vector<uint8>()));
		if (!in.readStream(names[i], out.Streams.back().second))
		{
			err = "'" + path + "': the stream " + streamLabel(names[i]) + " does not read";
			return false;
		}
	}
	out.Other = in.otherEntries();
	out.HaveClassId = in.getClassId(out.ClassId);
	return true;
}

const std::vector<uint8> *findStream(const SFileStreams &file, const std::string &name)
{
	for (size_t i = 0; i < file.Streams.size(); ++i)
		if (file.Streams[i].first == name) return &file.Streams[i].second;
	return nullptr;
}

std::string streamLabel(const std::string &name)
{
	return (!name.empty() && name[0] == '\05') ? name.substr(1) : name;
}

bool asAToolSavesIt(const SFileStreams &read, SFileStreams &out, std::string &err)
{
	out = read;
	PIPELINE::MAX::SToolStampReport report;
	std::string why;
	if (!PIPELINE::MAX::stampToolSave(out.Streams, report, why))
	{
		out = read;
		err = "the saver records a tool writes cannot be written into the input: " + why;
		return false;
	}
	return true;
}

bool compare(const SFileStreams &expected, const SFileStreams &written, bool sceneToo, const std::string &against, std::string &err)
{
	std::vector<std::string> diffs;
	for (size_t i = 0; i < expected.Streams.size(); ++i)
	{
		const std::string &name = expected.Streams[i].first;
		const std::vector<uint8> *got = findStream(written, name);
		if (!got)
			diffs.push_back("stream " + streamLabel(name) + " is not written");
		else if ((sceneToo || name != "Scene") && *got != expected.Streams[i].second)
			diffs.push_back(NLMISC::toString("stream %s differs from %s (%u -> %u bytes)", streamLabel(name).c_str(), against.c_str(),
			    (uint32)expected.Streams[i].second.size(), (uint32)got->size()));
	}
	for (size_t i = 0; i < written.Streams.size(); ++i)
		if (!findStream(expected, written.Streams[i].first)) diffs.push_back("stream " + streamLabel(written.Streams[i].first) + " is written for none read");
	if (diffs.empty())
	{
		// the same names: the same order
		for (size_t i = 0; i < expected.Streams.size(); ++i)
		{
			if (written.Streams[i].first != expected.Streams[i].first)
			{
				diffs.push_back(NLMISC::toString("the streams are written in another order (stream %u is %s, %s has %s)", (uint32)i,
				    streamLabel(written.Streams[i].first).c_str(), against.c_str(), streamLabel(expected.Streams[i].first).c_str()));
				break;
			}
		}
	}
	if (written.Other != expected.Other)
		diffs.push_back(NLMISC::toString("the file holds %u entries other than root streams, %s %u", (uint32)written.Other.size(), against.c_str(),
		    (uint32)expected.Other.size()));
	if (written.HaveClassId != expected.HaveClassId || (expected.HaveClassId && memcmp(written.ClassId, expected.ClassId, 16) != 0))
		diffs.push_back("the class id of the file differs from that of " + against);
	if (diffs.empty()) return true;
	err.clear();
	for (size_t i = 0; i < diffs.size(); ++i)
		err += (i ? "; " : "") + diffs[i];
	return false;
}

} /* namespace TOOLSAVE */

/* end of file */
