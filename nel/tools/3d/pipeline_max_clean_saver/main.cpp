/**
 * \file main.cpp
 * \brief pipeline_max_clean_saver: writes a tool as the last saver of .max files, and nothing else
 *
 *   pipeline_max_clean_saver [--check] [--out <folder>] <file.max>...
 *
 * A file the modelling program saved names who saved it last: the Windows user and computer names and
 * the program's licence in the saver record of its Config stream, the user and computer names again in
 * the contents list of its document summary, and the time of the save in its directory. This writes the
 * file again with the saver record and the two lines naming ToolSaverUserName on ToolSaverComputerName and
 * no licence (tool_stamp.h), and no times; every stream stays as it was, byte for byte, but for those
 * entries and lines, and the class id too (the container is laid out again by this library's writer). The
 * record of the file's creator is kept when it names no licence, and written as the generic record too
 * when it names one. Meant for a file saved by hand in the modelling program before it is committed.
 *
 * Each file is written in place (through a temporary file next to it, read back and compared before the
 * replace), or with --out into that folder under its own name. With --check nothing is written: each file
 * is reported as CLEAN, NAMES-A-LICENCE or NAMES-ANOTHER-SAVER (usage() says what each means). A file
 * that does not read, holds storages, or whose saver record this library does not write (an older layout,
 * another scene version) is refused with the reason and left as it is. Exit code 0 when every file was
 * written (or, with --check, is clean), 1 when a file was refused (or is not clean), 2 for a wrong command
 * line.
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
#include <nel/misc/app_context.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>

#include "../pipeline_max/max_document.h"
#include "../pipeline_max/storage_ole.h"
#include "../pipeline_max/tool_stamp.h"
#include "../pipeline_max_export_common/tool_args.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace PIPELINE::MAX;

namespace {

typedef std::vector<std::pair<std::string, std::vector<uint8> > > TStreams;

const char *const s_Tool = "pipeline_max_clean_saver";
// The options of the tool that take a value (an option given without it is a usage error that names it)
const char *const s_ValueOptions[] = { "--out", NULL };

void usage(FILE *f)
{
	fprintf(f,
	    "usage: pipeline_max_clean_saver [--check] [--out <folder>] <file.max>...\n"
	    "       pipeline_max_clean_saver --help\n"
	    "  Writes \"%s\" on \"%s\", with no licence, as the last saver of each file (the saver record of\n"
	    "  its Config stream and the User Name= and Computer Name= lines of its document summary), and no\n"
	    "  times into its directory; the record of its creator too when that names a licence. Every other\n"
	    "  byte of its streams stays. In place, or into <folder>.\n"
	    "  --check: write nothing; say of each file:\n"
	    "    CLEAN                the file is as this tool writes it\n"
	    "    NAMES-A-LICENCE      the record of its creator names a licence\n"
	    "    NAMES-ANOTHER-SAVER  its last saver, its summary lines or the times of its directory are not\n"
	    "                         those this tool writes (its creator names no licence)\n"
	    "    REFUSED              the file is not one this tool writes, with the reason\n",
	    ToolSaverUserName, ToolSaverComputerName);
	fprintf(f, "exit codes: 0 every file written or clean, 1 a file refused or not clean, 2 usage error (nothing read or written)\n");
}

bool readStreams(const std::vector<uint8> &image, TStreams &streams, uint8 classId[16], bool &haveClassId, bool &hasTimes, std::string &err)
{
	CStorageOleIn in;
	if (!in.openMemory(image))
	{
		err = "not an OLE compound file";
		return false;
	}
	if (!in.otherEntries().empty())
	{
		err = "the file holds entries other than root-level streams, which this tool would not keep";
		return false;
	}
	streams.clear();
	for (size_t i = 0; i < in.streamNames().size(); ++i)
	{
		streams.push_back(std::make_pair(in.streamNames()[i], std::vector<uint8>()));
		if (!in.readStream(in.streamNames()[i], streams.back().second))
		{
			err = "a stream does not read";
			return false;
		}
	}
	haveClassId = in.getClassId(classId);
	hasTimes = in.hasEntryTimes();
	return true;
}

// 0: written or clean, 1: refused or not clean
int cleanOne(const std::string &path, const std::string &outFolder, bool check)
{
	std::vector<uint8> image;
	std::string err;
	if (!readFileBytes(path, image, err))
	{
		fprintf(stderr, "REFUSED %s: %s\n", path.c_str(), err.c_str());
		return 1;
	}
	TStreams streams;
	uint8 classId[16];
	bool haveClassId = false, hasTimes = false;
	if (!readStreams(image, streams, classId, haveClassId, hasTimes, err))
	{
		fprintf(stderr, "REFUSED %s: %s\n", path.c_str(), err.c_str());
		return 1;
	}
	TStreams stamped = streams;
	SToolStampReport report;
	if (!stampToolSave(stamped, report, err))
	{
		fprintf(stderr, "REFUSED %s: %s\n", path.c_str(), err.c_str());
		return 1;
	}
	if (report.SaverRecord != SaverRecordWritten)
	{
		fprintf(stderr, "REFUSED %s: %s\n", path.c_str(), report.Note.c_str());
		return 1;
	}
	if (check)
	{
		const TToolStampState state = toolStampState(streams, stamped, report, hasTimes);
		printf("%s %s\n", state == ToolStampClean ? "CLEAN" : (state == ToolStampNamesALicence ? "NAMES-A-LICENCE" : "NAMES-ANOTHER-SAVER"), path.c_str());
		return state == ToolStampClean ? 0 : 1;
	}

	// The container of the stamped streams, read back before it is written
	CStorageOleOut out;
	for (size_t i = 0; i < stamped.size(); ++i)
		out.addStream(stamped[i].first, stamped[i].second);
	if (haveClassId) out.setClassId(classId);
	std::vector<uint8> written;
	if (!out.assemble(written))
	{
		fprintf(stderr, "REFUSED %s: the container could not be assembled\n", path.c_str());
		return 1;
	}
	{
		TStreams back;
		uint8 backId[16];
		bool backHaveId = false, backTimes = true;
		if (!readStreams(written, back, backId, backHaveId, backTimes, err) || back != stamped || backHaveId != haveClassId
		    || (haveClassId && memcmp(backId, classId, 16) != 0) || backTimes)
		{
			fprintf(stderr, "REFUSED %s: the file written does not read back as it was written%s\n", path.c_str(), err.empty() ? "" : (": " + err).c_str());
			return 1;
		}
	}
	const std::string target = outFolder.empty() ? path
	                                             : NLMISC::CPath::standardizePath(outFolder) + NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(path, false));
	if (target == path && written == image)
	{
		printf("CLEAN %s\n", path.c_str());
		return 0;
	}
	if (!replaceFileBytes(target, written, err, target == path ? &image : nullptr))
	{
		fprintf(stderr, "REFUSED %s: %s\n", path.c_str(), err.c_str());
		return 1;
	}
	printf("WRITTEN %s: saver record, %s%u summary line(s), no times\n", target.c_str(), report.CreatorWritten ? "creator record, " : "", report.SummaryLines);
	return 0;
}

} /* anonymous namespace */

int main(int argc, char **argv)
{
	NLMISC::CApplicationContext appContext;
	bool check = false;
	std::string outFolder;
	std::vector<std::string> files;
	for (int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		if (TOOLARGS::isHelp(a))
		{
			usage(stdout);
			return TOOLARGS::ExitOk;
		}
		if (a == "--check") check = true;
		else if (a == "--out" && i + 1 < argc) outFolder = argv[++i];
		else if (!a.empty() && a[0] == '-')
		{
			// every argument that starts with '-' is an option of the tool
			if (!TOOLARGS::refused(s_Tool, a, s_ValueOptions))
				TOOLARGS::sayUnknown(s_Tool, a);
			return TOOLARGS::ExitUsage;
		}
		else files.push_back(a);
	}
	if (files.empty())
	{
		usage(stderr);
		return TOOLARGS::ExitUsage;
	}
	if (check && !outFolder.empty())
	{
		fprintf(stderr, "ERROR: --check writes nothing, and --out names the folder of what is written: give one (%s --help lists what it takes)\n", s_Tool);
		return TOOLARGS::ExitUsage;
	}
	if (!outFolder.empty() && !NLMISC::CFile::isDirectory(outFolder))
	{
		fprintf(stderr, "ERROR: --out %s is not a folder\n", outFolder.c_str());
		return TOOLARGS::ExitUsage;
	}
	int result = 0;
	for (size_t i = 0; i < files.size(); ++i)
		if (cleanOne(files[i], outFolder, check)) result = 1;
	return result;
}
