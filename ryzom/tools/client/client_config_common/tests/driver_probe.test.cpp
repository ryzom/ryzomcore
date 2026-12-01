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

#include <gtest/gtest.h>

#include "client_config_common/driver_probe.h"
#include "client_config_common/pages.h"

#include "nel/misc/common.h"
#include "nel/misc/time_nl.h"

using namespace CLIENT_CONFIG;

namespace /* anonymous */ {

std::vector<std::string> makeArguments(const char *first, const char *second = nullptr, const char *third = nullptr)
{
	std::vector<std::string> arguments;
	arguments.push_back("tool");
	if (first) arguments.push_back(first);
	if (second) arguments.push_back(second);
	if (third) arguments.push_back(third);
	return arguments;
}

/// The lines of a probe whose driver starts
void readStartedProbe(CDriverProbeResult &result)
{
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL3");
	readDriverProbeLine(result, "log\tINF\t3D: Buffer mode: stream");
	readDriverProbeLine(result, "log\tWRN\t3D: something to know\r");
	readDriverProbeLine(result, "display\tstarted\t");
	readDriverProbeLine(result, "identity\tvendor\tVendor\tSome vendor\t");
	readDriverProbeLine(result, "identity\trenderer\tRenderer\tSome renderer\t");
	readDriverProbeLine(result, "identity\tversion\tVersion\t4.6\t");
	readDriverProbeLine(result, "feature\tbloom\tBloom\tyes\t");
	readDriverProbeLine(result, "feature\tgpu_skinning\tGPU skinning\tno\tthe characters are skinned on the processor");
	readDriverProbeLine(result, "capability\tocclusion_queries\tOcclusion queries\tyes\t");
	readDriverProbeLine(result, "limit\ttexture_stages\tTexture stages of a material\t4\t");
	readDriverProbeLine(result, "decision\tbuffer_mode\tBuffer mode\tstream\twritten into stream buffers");
	readDriverProbeLine(result, "extension\tGL_B");
	readDriverProbeLine(result, "extension\tGL_A");
}

#ifdef CLIENT_CONFIG_TEST_PROBE_STUB
/// Has the stub write what a test asks for, as the probe of a driver, and waits for the result
CDriverProbeResult runStub(const char *what, uint timeout = 20000, TDriver3D driver = Driver3DOpenGL3)
{
	CDriverProbes probes;
	std::vector<std::string> arguments;
	arguments.push_back(std::string("--stub=") + what);
	probes.startOne(driver, CLIENT_CONFIG_TEST_PROBE_STUB, arguments, timeout);
	EXPECT_EQ(probes.getResult(driver).State, CDriverProbeResult::Checking) << probes.getResult(driver).Failure;
	EXPECT_FALSE(probes.isFinished());
	probes.wait();
	EXPECT_TRUE(probes.isFinished());
	return probes.getResult(driver);
}
#endif

} /* anonymous namespace */

TEST(DriverProbe, ArgumentOfTheProbe)
{
	std::string driver = "?";
	EXPECT_FALSE(findDriverProbeArg(makeArguments(nullptr), driver));
	EXPECT_FALSE(findDriverProbeArg(makeArguments("-p", "profile"), driver));
	EXPECT_FALSE(findDriverProbeArg(makeArguments("--desktop=2", "--probe-drivers=OpenGL"), driver));
	EXPECT_EQ(driver, "?");

	EXPECT_TRUE(findDriverProbeArg(makeArguments("--probe-driver=OpenGL3"), driver));
	EXPECT_EQ(driver, "OpenGL3");
	EXPECT_TRUE(findDriverProbeArg(makeArguments("--desktop=2", "--probe-driver=Direct3D"), driver));
	EXPECT_EQ(driver, "Direct3D");
	EXPECT_TRUE(findDriverProbeArg(makeArguments("--probe-driver", "OpenGL"), driver));
	EXPECT_EQ(driver, "OpenGL");
	// no driver is one that the probe refuses
	EXPECT_TRUE(findDriverProbeArg(makeArguments("--probe-driver="), driver));
	EXPECT_EQ(driver, "");
	EXPECT_TRUE(findDriverProbeArg(makeArguments("--probe-driver"), driver));
	EXPECT_EQ(driver, "");

	// the first argument is the program
	std::vector<std::string> program;
	program.push_back("--probe-driver=OpenGL");
	EXPECT_FALSE(findDriverProbeArg(program, driver));
}

TEST(DriverProbe, PagesOfTheDrivers)
{
	EXPECT_EQ(getDriverPage(Driver3DAuto), PageNone);
	EXPECT_EQ(getDriverPage(Driver3DOther), PageNone);
	EXPECT_EQ(getDriverPage(Driver3DOpenGL), PageOpenGLInfo);
	EXPECT_EQ(getDriverPage(Driver3DOpenGL3), PageOpenGL3Info);
	EXPECT_EQ(getDriverPage(Driver3DDirect3D), PageDirect3DInfo);
	EXPECT_EQ(getDriverPage(Driver3DOpenGLES3), PageOpenGLES3Info);
	for (sint i = 0; i < PageCount; ++i)
	{
		EXPECT_EQ(Pages[i].Id, (TPage)i);
		if (Pages[i].Driver != Driver3DOther)
		{
			EXPECT_EQ(Pages[i].Parent, PageSystemInfo);
			EXPECT_EQ(getDriverPage(Pages[i].Driver), Pages[i].Id);
		}
	}
}

TEST(DriverProbe, DriverThatStarts)
{
	CDriverProbeResult result;
	readStartedProbe(result);
	EXPECT_FALSE(result.Complete);
	readDriverProbeLine(result, "end");
	EXPECT_TRUE(result.Complete);
	endDriverProbe(result, true, 0, false, 60);

	EXPECT_EQ(result.State, CDriverProbeResult::Started);
	EXPECT_TRUE(result.Failure.empty());
	EXPECT_EQ(result.Report.DisplayState, NL3D::CDriverReport::DisplayStarted);
	ASSERT_EQ(result.Report.Entries.size(), 8u);
	EXPECT_EQ(result.Report.getValue("buffer_mode"), "stream");
	ASSERT_NE(result.Report.find("gpu_skinning"), nullptr);
	EXPECT_EQ(result.Report.find("gpu_skinning")->Kind, NL3D::CDriverReportEntry::Feature);
	EXPECT_EQ(result.Report.find("gpu_skinning")->Reason, "the characters are skinned on the processor");
	EXPECT_TRUE(result.Report.isYes("bloom"));
	EXPECT_FALSE(result.Report.isYes("gpu_skinning"));
	// sorted, as the report has them
	ASSERT_EQ(result.Report.Extensions.size(), 2u);
	EXPECT_EQ(result.Report.Extensions[0], "GL_A");
	EXPECT_EQ(result.Report.Extensions[1], "GL_B");
	// the lines of the log, the warning with its kind
	ASSERT_EQ(result.LastLines.size(), 2u);
	EXPECT_EQ(result.LastLines[0], "3D: Buffer mode: stream");
	EXPECT_EQ(result.LastLines[1], "WRN 3D: something to know");

	EXPECT_EQ(getDriverStateText(result), "Starts on this computer");
	EXPECT_EQ(getDriverPageRowValue(Driver3DOpenGL3, result, 0), "Some vendor");
	EXPECT_EQ(getDriverPageRowValue(Driver3DOpenGL3, result, 1), "Some renderer");
	EXPECT_EQ(getDriverPageRowValue(Driver3DOpenGL3, result, 2), "4.6");
	EXPECT_STREQ(getDriverPageRowKey(Driver3DOpenGL3, 0), "uiConfigVendor");
	EXPECT_STREQ(getDriverPageRowKey(Driver3DDirect3D, 0), "uiConfigDescription");

	EXPECT_EQ(getDriverReportText(result),
	    "Driver and device\n"
	    "  Vendor: Some vendor\n"
	    "  Renderer: Some renderer\n"
	    "  Version: 4.6\n"
	    "\n"
	    "Game features\n"
	    "  Bloom: yes\n"
	    "  GPU skinning: no\n"
	    "      the characters are skinned on the processor\n"
	    "\n"
	    "Capabilities\n"
	    "  Occlusion queries: yes\n"
	    "\n"
	    "Limits\n"
	    "  Texture stages of a material: 4\n"
	    "\n"
	    "Decisions and quirks\n"
	    "  Buffer mode: stream\n"
	    "      written into stream buffers\n"
	    "\n"
	    "Extensions\n"
	    "  GL_A\n"
	    "  GL_B");
}

TEST(DriverProbe, DriverThatRefusesItsDisplay)
{
	CDriverProbeResult result;
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL3");
	readDriverProbeLine(result, "log\tWRN\t3D: The display is refused: no programs");
	readDriverProbeLine(result, "display\trefused\t3D: The display is refused: no programs\\nUpdate the driver");
	readDriverProbeLine(result, "decision\tseparable_programs\tSeparable programs\tno\tthe context has none");
	readDriverProbeLine(result, "end");
	// what the program did after its report does not matter
	endDriverProbe(result, true, 3, false, 60);

	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(result.Failure, "3D: The display is refused: no programs\nUpdate the driver");
	EXPECT_EQ(getDriverStateText(result), "Does not start on this computer");
	EXPECT_EQ(getDriverReportText(result),
	    "Why the driver does not start\n"
	    "  3D: The display is refused: no programs\n"
	    "  Update the driver\n"
	    "\n"
	    "Decisions and quirks\n"
	    "  Separable programs: no\n"
	    "      the context has none");

	// a driver that refuses and says nothing
	CDriverProbeResult silent;
	readDriverProbeLine(silent, "display\trefused\t");
	readDriverProbeLine(silent, "end");
	endDriverProbe(silent, true, 0, false, 60);
	EXPECT_EQ(silent.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(silent.Failure, "The driver refused its display and gave no reason");
}

TEST(DriverProbe, ProgramThatDoesNotGetToItsEnd)
{
	// a crash while the display starts: no end line
	CDriverProbeResult crashed;
	readDriverProbeLine(crashed, "ryzom_driver_probe\t1\tDirect3D");
	readDriverProbeLine(crashed, "log\tINF\t3D: Vertex processing: hardware, pure device");
	readDriverProbeLine(crashed, "Loading something 1.0");
	endDriverProbe(crashed, true, 0xC0000005, false, 60);
	EXPECT_EQ(crashed.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(crashed.Failure, "The program that checks the driver ended before the driver had started, with the exit code 3221225477 (0xC0000005): access violation: the driver crashed");
	EXPECT_EQ(getDriverReportText(crashed),
	    "Why the driver does not start\n"
	    "  The program that checks the driver ended before\n"
	    "      the driver had started, with the exit code\n"
	    "      3221225477 (0xC0000005): access violation: the\n"
	    "      driver crashed\n"
	    "\n"
	    "Last lines of the driver\n"
	    "  3D: Vertex processing: hardware, pure device\n"
	    "  Loading something 1.0");

	// an exit code that tells nothing more
	CDriverProbeResult exited;
	endDriverProbe(exited, true, 7, false, 60);
	EXPECT_EQ(exited.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(exited.Failure, "The program that checks the driver ended before the driver had started, with the exit code 7 (0x00000007)");

	// stopped after its time
	CDriverProbeResult hung;
	readDriverProbeLine(hung, "log\tINF\t3D: Context: OpenGL 3.3 core profile");
	endDriverProbe(hung, true, 1, true, 60);
	EXPECT_EQ(hung.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(hung.Failure, "The check of the driver did not end within 60 seconds and was stopped: the driver hangs when it starts its display, or takes that long");

	// a report that is not whole is no report of a driver that starts
	CDriverProbeResult cut;
	readStartedProbe(cut);
	endDriverProbe(cut, true, 0, false, 60);
	EXPECT_EQ(cut.State, CDriverProbeResult::DoesNotStart);
}

TEST(DriverProbe, ReportTextLines)
{
	// the lines of the text are broken between words, a word that is too long has a line of its own, and no line
	// is longer than the box of the pages takes
	CDriverProbeResult result;
	readDriverProbeLine(result, "display\tstarted\t");
	readDriverProbeLine(result, "decision\ta\tA label of several words that goes on and on\ta value that does so as well, on and on\t"
	                            "a reason with aWordThatIsLongerThanALineOfTheTextOfTheReportCanEverBe in it, and with two\\nlines");
	readDriverProbeLine(result, "decision\tb\tAccents\t\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 "
	                            "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\t");
	readDriverProbeLine(result, "end");
	endDriverProbe(result, true, 0, false, 60);
	EXPECT_EQ(getDriverReportText(result),
	    "Decisions and quirks\n"
	    "  A label of several words that goes on and on: a\n"
	    "      value that does so as well, on and on\n"
	    "      a reason with\n"
	    "      aWordThatIsLongerThanALineOfTheTextOfTheReportCanEverBe\n"
	    "      in it, and with two\n"
	    "      lines\n"
	    // characters are counted, not bytes: three words of ten fit the line after the label, not two
	    "  Accents: \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 "
	    "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\n"
	    "      \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9");
	std::vector<std::string> lines;
	NLMISC::explode(getDriverReportText(result), std::string("\n"), lines);
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (lines[i].find("aWordThatIsLonger") == std::string::npos)
			EXPECT_LE(lines[i].size(), (size_t)DriverReportLineLength + 30) << lines[i];
	}
}

TEST(DriverProbe, LastLinesAreTheLastOnes)
{
	CDriverProbeResult result;
	for (uint i = 0; i < 40; ++i)
		readDriverProbeLine(result, NLMISC::toString("log\tINF\tline %u", i));
	ASSERT_EQ(result.LastLines.size(), 12u);
	EXPECT_EQ(result.LastLines.front(), "line 28");
	EXPECT_EQ(result.LastLines.back(), "line 39");
}

TEST(DriverProbe, Direct3DDriverVersionOfThePage)
{
	CDriverProbeResult result;
	readDriverProbeLine(result, "display\tstarted\t");
	readDriverProbeLine(result, "identity\tadapter\tAdapter\tNVIDIA GeForce GTX 660\t");
	readDriverProbeLine(result, "identity\tadapter_driver\tDriver of the adapter\tnvldumdx.dll\t");
	readDriverProbeLine(result, "identity\tadapter_driver_version\tVersion of the driver of the adapter\t9.18.13.2018\t");
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 0), "NVIDIA GeForce GTX 660");
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 1), "nvldumdx.dll");
	// the version NVIDIA gives its driver, as the system information page has it
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 2), "320.18");

	CDriverProbeResult other;
	readDriverProbeLine(other, "identity\tadapter\tAdapter\tAMD Radeon(TM) Graphics\t");
	readDriverProbeLine(other, "identity\tadapter_driver_version\tVersion of the driver of the adapter\t32.0.21025.1024\t");
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, other, 2), "32.0.21025.1024");

	// nothing known yet
	CDriverProbeResult checking;
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, checking, 2), "");
	EXPECT_EQ(getDriverReportText(checking), "");
	EXPECT_EQ(getDriverStateText(checking), "Not checked");
	checking.State = CDriverProbeResult::Checking;
	EXPECT_EQ(getDriverStateText(checking), "Checking...");
	EXPECT_EQ(getDriverReportText(checking), "");
}

TEST(DriverProbe, ReportTextForm)
{
	NL3D::CDriverReport report;
	report.DisplayState = NL3D::CDriverReport::DisplayRefused;
	report.DisplayFailure = "first line\nsecond\tline with a \\ in it";
	report.add(NL3D::CDriverReportEntry::Decision, "choice", "A choice", "this", "because\nof that");
	report.addYesNo(NL3D::CDriverReportEntry::Feature, "feature", "A feature", false, "why not");
	report.addNumber(NL3D::CDriverReportEntry::Limit, "limit", "A limit", 42);
	// a line of a key that is there already is replaced where it is
	report.add(NL3D::CDriverReportEntry::Decision, "choice", "A choice", "that", "after all");
	std::vector<std::string> lists;
	lists.push_back("GL_B GL_A  GL_C");
	lists.push_back("WGL_A GL_A");
	report.setExtensions(lists);
	ASSERT_EQ(report.Entries.size(), 3u);
	ASSERT_EQ(report.Extensions.size(), 4u);

	std::string text = report.toText();
	EXPECT_EQ(text,
	    "display\trefused\tfirst line\\nsecond\\tline with a \\\\ in it\n"
	    "decision\tchoice\tA choice\tthat\tafter all\n"
	    "feature\tfeature\tA feature\tno\twhy not\n"
	    "limit\tlimit\tA limit\t42\t\n"
	    "extension\tGL_A\n"
	    "extension\tGL_B\n"
	    "extension\tGL_C\n"
	    "extension\tWGL_A\n"
	    "driver_report_end\n");

	NL3D::CDriverReport read;
	EXPECT_TRUE(read.fromText("something\tof a later version\n" + text));
	EXPECT_EQ(read.DisplayState, NL3D::CDriverReport::DisplayRefused);
	EXPECT_EQ(read.DisplayFailure, report.DisplayFailure);
	ASSERT_EQ(read.Entries.size(), 3u);
	EXPECT_EQ(read.Entries[0].Key, "choice");
	EXPECT_EQ(read.Entries[0].Kind, NL3D::CDriverReportEntry::Decision);
	EXPECT_EQ(read.Entries[0].Value, "that");
	EXPECT_EQ(read.Entries[0].Reason, "after all");
	EXPECT_EQ(read.Entries[2].Value, "42");
	EXPECT_EQ(read.Extensions, report.Extensions);
	EXPECT_EQ(read.toText(), text);

	// a text without the line of the display is no report
	NL3D::CDriverReport none;
	EXPECT_FALSE(none.fromText("feature\tfeature\tA feature\tno\twhy not\ndriver_report_end\n"));
	// nor is one that was cut
	EXPECT_FALSE(none.fromText(text.substr(0, text.size() - 4)));
	EXPECT_FALSE(none.fromText(""));
	EXPECT_FALSE(none.addTextLine("display\tsomething else"));
	EXPECT_FALSE(none.addTextLine("feature\t\tno key\tyes"));
}

#ifdef CLIENT_CONFIG_TEST_PROBE_STUB

TEST(DriverProbe, ProgramWithItsReport)
{
	CDriverProbeResult result = runStub("report");
	EXPECT_EQ(result.State, CDriverProbeResult::Started) << result.Failure;
	EXPECT_TRUE(result.Complete);
	EXPECT_EQ(result.Report.getValue("vendor"), "Stub vendor");
	EXPECT_EQ(result.Report.getValue("buffer_mode"), "per-buffer");
	ASSERT_EQ(result.Report.Extensions.size(), 2u);
	EXPECT_EQ(result.Report.Extensions[0], "GL_STUB_first");
	ASSERT_EQ(result.LastLines.size(), 2u);
	EXPECT_EQ(result.LastLines[1], "WRN 3D: a warning with a tab\tand a backslash \\ in it");

	// read in pieces that are no whole lines
	CDriverProbeResult slow = runStub("slow");
	EXPECT_EQ(slow.State, CDriverProbeResult::Started) << slow.Failure;
	EXPECT_EQ(slow.Report.toText(), result.Report.toText());
	EXPECT_EQ(slow.LastLines, result.LastLines);
}

TEST(DriverProbe, ProgramWhoseDriverRefuses)
{
	CDriverProbeResult result = runStub("refused");
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_TRUE(result.Complete);
	EXPECT_EQ(result.Failure, "3D: The display is refused: the stub has nothing to draw with\nMissing required stub");
	EXPECT_EQ(result.Report.getValue("separable_programs"), "not used");
}

TEST(DriverProbe, ProgramThatEndsEarly)
{
	CDriverProbeResult result = runStub("exit");
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_FALSE(result.Complete);
	EXPECT_EQ(result.Failure, "The program that checks the driver ended before the driver had started, with the exit code 7 (0x00000007)");
	// with what it wrote last, on both outputs, also the line that was not ended
	ASSERT_EQ(result.LastLines.size(), 3u);
	EXPECT_EQ(result.LastLines[0], "3D: the stub starts its display");
	EXPECT_EQ(result.LastLines[2], "the stub gives up");

	CDriverProbeResult noise = runStub("noise");
	EXPECT_EQ(noise.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(noise.Failure, "The program that checks the driver ended before the driver had started, with the exit code 0 (0x00000000)");
	ASSERT_EQ(noise.LastLines.size(), 2u);
	EXPECT_EQ(noise.LastLines[0], "Loading the stub library 1.0");
}

TEST(DriverProbe, ProgramThatCrashes)
{
	CDriverProbeResult result = runStub("crash");
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_FALSE(result.Complete);
#ifdef NL_OS_WINDOWS
	EXPECT_EQ(result.Failure, "The program that checks the driver ended before the driver had started, with the exit code 3221225477 (0xC0000005): access violation: the driver crashed");
#else
	EXPECT_NE(result.Failure.find("segmentation fault: the driver crashed"), std::string::npos) << result.Failure;
#endif
	EXPECT_EQ(result.LastLines.size(), 2u);
}

TEST(DriverProbe, ProgramThatHangsIsStopped)
{
	NLMISC::TTime before = NLMISC::CTime::getLocalTime();
	CDriverProbeResult result = runStub("hang", 1500);
	NLMISC::TTime taken = NLMISC::CTime::getLocalTime() - before;
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(result.Failure, "The check of the driver did not end within 1 seconds and was stopped: the driver hangs when it starts its display, or takes that long");
	EXPECT_EQ(result.LastLines.size(), 2u);
	EXPECT_GE(taken, 1400);
	EXPECT_LT(taken, 15000);
}

TEST(DriverProbe, ProgramsSideBySideAndStopped)
{
	NLMISC::TTime before = NLMISC::CTime::getLocalTime();
	{
		CDriverProbes probes;
		std::vector<std::string> hang, report, crash;
		hang.push_back("--stub=hang");
		report.push_back("--stub=report");
		crash.push_back("--stub=crash");
		probes.startOne(Driver3DOpenGL, CLIENT_CONFIG_TEST_PROBE_STUB, hang, 60000);
		probes.startOne(Driver3DOpenGL3, CLIENT_CONFIG_TEST_PROBE_STUB, report, 60000);
		probes.startOne(Driver3DDirect3D, CLIENT_CONFIG_TEST_PROBE_STUB, crash, 60000);
		EXPECT_EQ(probes.getResult(Driver3DOpenGLES3).State, CDriverProbeResult::NotProbed);
		EXPECT_EQ(probes.getResult(Driver3DAuto).State, CDriverProbeResult::NotProbed);

		// the two that end are back while the third one runs
		bool changed = false;
		for (uint i = 0; i < 1000 && (probes.getResult(Driver3DOpenGL3).State == CDriverProbeResult::Checking || probes.getResult(Driver3DDirect3D).State == CDriverProbeResult::Checking); ++i)
		{
			changed = probes.update() || changed;
			NLMISC::nlSleep(10);
		}
		EXPECT_TRUE(changed);
		EXPECT_EQ(probes.getResult(Driver3DOpenGL3).State, CDriverProbeResult::Started);
		EXPECT_EQ(probes.getResult(Driver3DDirect3D).State, CDriverProbeResult::DoesNotStart);
		EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::Checking);
		EXPECT_FALSE(probes.isFinished());
		EXPECT_FALSE(probes.update());

		// the one that runs is ended with the probes, here by hand
		probes.stop();
		EXPECT_TRUE(probes.isFinished());
		EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::NotProbed);
		EXPECT_EQ(probes.getResult(Driver3DOpenGL3).State, CDriverProbeResult::Started);

		// and by the destructor
		probes.startOne(Driver3DOpenGL, CLIENT_CONFIG_TEST_PROBE_STUB, hang, 60000);
		EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::Checking);
	}
	EXPECT_LT(NLMISC::CTime::getLocalTime() - before, 30000);
}

TEST(DriverProbe, ProgramThatIsNotThere)
{
	CDriverProbes probes;
	probes.startOne(Driver3DOpenGL, std::string(CLIENT_CONFIG_TEST_PROBE_STUB) + ".missing", std::vector<std::string>(), 1000);
	const CDriverProbeResult &result = probes.getResult(Driver3DOpenGL);
#ifdef NL_OS_WINDOWS
	EXPECT_TRUE(probes.isFinished());
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_NE(result.Failure.find("does not start"), std::string::npos) << result.Failure;
#else
	// the program is started by a copy of this one, which ends when it can't
	probes.wait();
	EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::DoesNotStart);
#endif
}

#endif /* CLIENT_CONFIG_TEST_PROBE_STUB */

/* end of file */
