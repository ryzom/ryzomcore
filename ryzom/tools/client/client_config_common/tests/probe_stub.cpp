// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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

// A program that stands for a tool started with --probe-driver in the tests of CDriverProbes: it has no driver, and
// writes what the test asks for with --stub=<what>, the first of its arguments.
//
//     report    the output of a driver that starts, whole
//     refused   the output of a driver that refuses its display, whole
//     slow      the output of report in pieces that are no whole lines, with a moment between them
//     exit      some lines of the log, then the program ends with the exit code 7
//     crash     some lines of the log, then the program crashes
//     hang      some lines of the log, then the program never ends
//     noise     lines that are none of a probe, and no end line

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace {

void pause(unsigned milliseconds)
{
#ifdef _WIN32
	Sleep(milliseconds);
#else
	usleep(milliseconds * 1000);
#endif
}

void put(const std::string &text)
{
	fwrite(text.data(), 1, text.size(), stdout);
	fflush(stdout);
}

const char *const s_Log = "log\tINF\t3D: the stub starts its display\n"
                          "log\tWRN\t3D: a warning with a tab\\tand a backslash \\\\ in it\n";

const char *const s_Report = "display\tstarted\t\n"
                             "identity\tdriver\tNeL driver\tStub driver\t\n"
                             "identity\tvendor\tVendor\tStub vendor\t\n"
                             "identity\trenderer\tRenderer\tStub renderer\t\n"
                             "identity\tversion\tVersion\t4.6 stub\t\n"
                             "feature\tbloom\tBloom\tyes\t\n"
                             "feature\tgpu_skinning\tGPU skinning\tno\tthe characters are skinned on the processor\n"
                             "capability\tocclusion_queries\tOcclusion queries\tyes\t\n"
                             "limit\ttexture_stages\tTexture stages of a material\t4\t\n"
                             "decision\tbuffer_mode\tBuffer mode\tper-buffer\tthe context has no buffer storage\n"
                             "extension\tGL_STUB_second\n"
                             "extension\tGL_STUB_first\n"
                             "end\n";

} /* anonymous namespace */

int main(int argc, char **argv)
{
	std::string what;
	std::string driver;
	for (int i = 1; i < argc; ++i)
	{
		if (strncmp(argv[i], "--stub=", 7) == 0)
			what = argv[i] + 7;
		else if (strncmp(argv[i], "--probe-driver=", 15) == 0)
			driver = argv[i] + 15;
	}
	if (driver.empty())
	{
		fprintf(stderr, "the stub was not started as a probe\n");
		return 2;
	}

	put("ryzom_driver_probe\t1\t" + driver + "\n");
	if (what == "report")
	{
		put(s_Log);
		put(s_Report);
		return 0;
	}
	if (what == "refused")
	{
		put(s_Log);
		put("display\trefused\t3D: The display is refused: the stub has nothing to draw with\\nMissing required stub\n"
		    "identity\tdriver\tNeL driver\tStub driver\t\n"
		    "decision\tseparable_programs\tSeparable programs\tnot used\tas the diagnostics ask\n"
		    "end\n");
		return 0;
	}
	if (what == "slow")
	{
		std::string all = std::string(s_Log) + s_Report;
		for (size_t i = 0; i < all.size(); i += 37)
		{
			put(all.substr(i, 37));
			pause(15);
		}
		return 0;
	}
	if (what == "exit")
	{
		put(s_Log);
		// and something without a line end, on the other output
		fputs("the stub gives up", stderr);
		fflush(stderr);
		return 7;
	}
	if (what == "crash")
	{
		put(s_Log);
#ifdef _WIN32
		SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
		volatile int *nowhere = nullptr;
		*nowhere = 1;
#else
		signal(SIGSEGV, SIG_DFL);
		raise(SIGSEGV);
#endif
		return 3;
	}
	if (what == "hang")
	{
		put(s_Log);
		for (;;)
			pause(1000);
	}
	if (what == "noise")
	{
		put("Loading the stub library 1.0\n\nidentity\tbroken\n");
		return 0;
	}
	fprintf(stderr, "the stub does not know '%s'\n", what.c_str());
	return 2;
}

/* end of file */
