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

/// The result of a program that wrote its first line: it is a probe, of the driver that is asked for
CDriverProbeResult answered()
{
	CDriverProbeResult result;
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL3");
	return result;
}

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
	CDriverProbeResult result = answered();
	readStartedProbe(result);
	EXPECT_FALSE(result.Complete);
	readDriverProbeLine(result, "driver_report_end");
	EXPECT_TRUE(result.Complete);
	endDriverProbe(result, true, 0, false, 60000);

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
	CDriverProbeResult result = answered();
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL3");
	readDriverProbeLine(result, "log\tWRN\t3D: The display is refused: no programs");
	readDriverProbeLine(result, "display\trefused\t3D: The display is refused: no programs\\nUpdate the driver");
	readDriverProbeLine(result, "decision\tseparable_programs\tSeparable programs\tno\tthe context has none");
	readDriverProbeLine(result, "driver_report_end");
	// what the program did after its report does not matter
	endDriverProbe(result, true, 3, false, 60000);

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
	CDriverProbeResult silent = answered();
	readDriverProbeLine(silent, "display\trefused\t");
	readDriverProbeLine(silent, "driver_report_end");
	endDriverProbe(silent, true, 0, false, 60000);
	EXPECT_EQ(silent.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(silent.Failure, "The driver refused its display and gave no reason");
}

TEST(DriverProbe, ProgramThatDoesNotGetToItsEnd)
{
	// a crash while the display starts: no end line
	CDriverProbeResult crashed = answered();
	readDriverProbeLine(crashed, "ryzom_driver_probe\t1\tDirect3D");
	readDriverProbeLine(crashed, "log\tINF\t3D: Vertex processing: hardware, pure device");
	readDriverProbeLine(crashed, "Loading something 1.0");
	endDriverProbe(crashed, true, 0xC0000005, false, 60000);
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
	CDriverProbeResult exited = answered();
	endDriverProbe(exited, true, 7, false, 60000);
	EXPECT_EQ(exited.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(exited.Failure, "The program that checks the driver ended before the driver had started, with the exit code 7 (0x00000007)");

	// stopped after its time
	CDriverProbeResult hung = answered();
	readDriverProbeLine(hung, "log\tINF\t3D: Context: OpenGL 3.3 core profile");
	endDriverProbe(hung, true, 1, true, 60000);
	EXPECT_EQ(hung.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(hung.Failure, "The check of the driver did not end within 60 seconds and was stopped: the driver hangs when it starts its display, or takes that long");
	// the time as it is
	CDriverProbeResult second = answered(), half = answered();
	endDriverProbe(second, true, 1, true, 1000);
	EXPECT_NE(second.Failure.find("within 1 second and"), std::string::npos) << second.Failure;
	endDriverProbe(half, true, 1, true, 1500);
	EXPECT_NE(half.Failure.find("within 1.5 seconds and"), std::string::npos) << half.Failure;

	// the program ended itself: an error it could not go on from
	CDriverProbeResult aborted = answered();
	readDriverProbeLine(aborted, "ryzom_driver_probe\t1\tOpenGL");
	readDriverProbeLine(aborted, "log\tERR\tsomething that cannot be");
	endDriverProbe(aborted, true, 3, false, 60000);
	EXPECT_EQ(aborted.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(aborted.Failure, "The program that checks the driver ended before the driver had started, with the exit code 3 (0x00000003): the program ended itself on an error it could not go on from");
}

TEST(DriverProbe, ReportThatIsNotWhole)
{
	// A report without its last line is no report of a driver that starts, and tells nothing of a driver that does
	// not: the driver had its display, and what it told is cut somewhere
	CDriverProbeResult cut = answered();
	readStartedProbe(cut);
	endDriverProbe(cut, true, 0, false, 60000);
	EXPECT_EQ(cut.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(cut.Failure, "Not checked: the program that checks the driver ended before its report was whole, with the exit code 0 (0x00000000)");
	EXPECT_EQ(getDriverStateText(cut), "Not checked");
	EXPECT_EQ(getDriverReportText(cut),
	    "Not checked: the program that checks the driver\n"
	    "  ended before its report was whole, with the exit\n"
	    "  code 0 (0x00000000)\n"
	    "\n"
	    "Last lines of the driver\n"
	    "  3D: Buffer mode: stream\n"
	    "  WRN 3D: something to know");

	CDriverProbeResult stopped = answered();
	readStartedProbe(stopped);
	endDriverProbe(stopped, true, 1, true, 60000);
	EXPECT_EQ(stopped.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(stopped.Failure, "Not checked: the program that checks the driver was stopped after 60 seconds, before its report was whole");

	// a driver that refused its display did, whatever is missing after that
	CDriverProbeResult refused = answered();
	readDriverProbeLine(refused, "display\trefused\tno programs");
	endDriverProbe(refused, false, 9, false, 60000);
	EXPECT_EQ(refused.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(refused.Failure, "no programs");

	// the last line counts only where it is one
	CDriverProbeResult almost = answered();
	readStartedProbe(almost);
	readDriverProbeLine(almost, "driver_report_en");
	EXPECT_FALSE(almost.Complete);
	readDriverProbeLine(almost, "driver_report_end\tand more");
	EXPECT_FALSE(almost.Complete);
	readDriverProbeLine(almost, "driver_report_end\r");
	EXPECT_TRUE(almost.Complete);
	// and what comes after it is not read
	readDriverProbeLine(almost, "display\trefused\ttoo late");
	endDriverProbe(almost, true, 0xC0000005, false, 60000);
	EXPECT_EQ(almost.State, CDriverProbeResult::Started);
}

TEST(DriverProbe, ProgramThatIsNotOneOfThisTool)
{
	// another version of the format
	CDriverProbeResult version = answered();
	version.Driver = "OpenGL3";
	readDriverProbeLine(version, "ryzom_driver_probe\t2\tOpenGL3");
	readDriverProbeLine(version, "mode\t1024\t768\t60");
	readDriverProbeLine(version, "modes\t1");
	readDriverProbeLine(version, "display\tstarted\t");
	readDriverProbeLine(version, "driver_report_end");
	EXPECT_FALSE(version.Complete);
	EXPECT_FALSE(version.HasVideoModes);
	endDriverProbe(version, true, 0, false, 60000);
	EXPECT_EQ(version.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(version.Failure, "Not checked: the program that checks the driver writes the format '2', and this tool reads the format 1");

	// another driver than the one that was asked for
	CDriverProbeResult other = answered();
	other.Driver = "OpenGL3";
	readDriverProbeLine(other, "ryzom_driver_probe\t1\tDirect3D");
	readDriverProbeLine(other, "display\tstarted\t");
	readDriverProbeLine(other, "driver_report_end");
	endDriverProbe(other, true, 0, false, 60000);
	EXPECT_EQ(other.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(other.Failure, "Not checked: the program that checks the driver answers for the driver 'Direct3D'");

	// the name of the driver in any case
	CDriverProbeResult same = answered();
	same.Driver = "OpenGL3";
	readDriverProbeLine(same, "ryzom_driver_probe\t1\topengl3");
	readDriverProbeLine(same, "display\tstarted\t");
	readDriverProbeLine(same, "driver_report_end");
	endDriverProbe(same, true, 0, false, 60000);
	EXPECT_EQ(same.State, CDriverProbeResult::Started);

	// a program that does not say it is a probe is not read as one, whatever it writes
	CDriverProbeResult silentProgram;
	readDriverProbeLine(silentProgram, "display\tstarted\t");
	readDriverProbeLine(silentProgram, "mode\t1024\t768\t60");
	readDriverProbeLine(silentProgram, "modes\t1");
	readDriverProbeLine(silentProgram, "driver_report_end");
	EXPECT_FALSE(silentProgram.Complete);
	EXPECT_FALSE(silentProgram.HasVideoModes);
	endDriverProbe(silentProgram, true, 0, false, 60000);
	EXPECT_EQ(silentProgram.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(silentProgram.Failure, "Not checked: the program that checks the driver did not answer as one: it ended with the exit code 0 (0x00000000)");
	// (what it wrote is there to read)
	ASSERT_EQ(silentProgram.LastLines.size(), 4u);
	EXPECT_EQ(silentProgram.LastLines[3], "driver_report_end");
	CDriverProbeResult stoppedProgram;
	endDriverProbe(stoppedProgram, true, 1, true, 60000);
	EXPECT_EQ(stoppedProgram.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(stoppedProgram.Failure, "Not checked: the program that checks the driver did not answer within 60 seconds, and was stopped");

	// a program that could not be run, where the system starts it from a copy of the tool
	CDriverProbeResult missing;
	missing.Driver = "OpenGL3";
	endDriverProbe(missing, true, 127, false, 60000);
	EXPECT_EQ(missing.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(missing.Failure, "Not checked: the program that checks the driver did not start, with the exit code 127 (0x0000007F): the program of the tool was not found, or could not be run");
}

TEST(DriverProbe, DisplayThatIsNotStartedOnThisSystem)
{
	CDriverProbeResult result = answered();
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL");
	readDriverProbeLine(result, "mode\t1280\t720\t60");
	readDriverProbeLine(result, "modes\t1");
	readDriverProbeLine(result, "not_checked\ta driver shows its window here");
	readDriverProbeLine(result, "driver_report_end");
	endDriverProbe(result, true, 0, false, 60000);
	// neither a driver that starts nor one that does not
	EXPECT_EQ(result.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(result.Failure, "Not checked: a driver shows its window here");
	EXPECT_EQ(getDriverStateText(result), "Not checked");
	EXPECT_EQ(getDriverReportText(result), "Not checked: a driver shows its window here");
	EXPECT_TRUE(result.HasVideoModes);
	EXPECT_EQ(result.VideoModes.size(), 2u);
}

TEST(DriverProbe, VideoModesComeFirst)
{
	CDriverProbeResult result = answered();
	result.State = CDriverProbeResult::Checking;
	readDriverProbeLine(result, "ryzom_driver_probe\t1\tOpenGL3");
	readDriverProbeLine(result, "log\tINF\tthe driver reaches the window system");
	readDriverProbeLine(result, "mode\t1920\t1080\t60");
	readDriverProbeLine(result, "mode\t1024\t768\t75");
	EXPECT_FALSE(result.HasVideoModes);
	readDriverProbeLine(result, "mode\t1920\t1080\t60");
	readDriverProbeLine(result, "mode\t1024\t768\t0");
	readDriverProbeLine(result, "modes\t4");

	// known while the display is not started yet: the mode the client chooses, then each mode once, in order
	EXPECT_TRUE(result.HasVideoModes);
	EXPECT_EQ(result.State, CDriverProbeResult::Checking);
	ASSERT_EQ(result.VideoModes.size(), 4u);
	EXPECT_TRUE(result.VideoModes[0].isAuto());
	EXPECT_EQ(result.VideoModes[1], CVideoMode(1024, 768, 0));
	EXPECT_EQ(result.VideoModes[2], CVideoMode(1024, 768, 75));
	EXPECT_EQ(result.VideoModes[3], CVideoMode(1920, 1080, 60));

	// the modes are told once
	readDriverProbeLine(result, "mode\t640\t480\t60");
	readDriverProbeLine(result, "modes\t1");
	EXPECT_EQ(result.VideoModes.size(), 4u);

	// and stay when the driver then does not start
	endDriverProbe(result, true, 0xC0000005, false, 60000);
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_TRUE(result.HasVideoModes);
	EXPECT_EQ(result.VideoModes.size(), 4u);

	// a driver without a mode has the mode the client chooses alone
	CDriverProbeResult none = answered();
	readDriverProbeLine(none, "modes\t0");
	EXPECT_TRUE(none.HasVideoModes);
	ASSERT_EQ(none.VideoModes.size(), 1u);
	EXPECT_TRUE(none.VideoModes[0].isAuto());

	// a list with a line missing, or with a line that is none, is not the list of the driver
	CDriverProbeResult incomplete = answered();
	readDriverProbeLine(incomplete, "mode\t1920\t1080\t60");
	readDriverProbeLine(incomplete, "modes\t2");
	EXPECT_FALSE(incomplete.HasVideoModes);
	CDriverProbeResult broken = answered();
	readDriverProbeLine(broken, "mode\t1920\t1080\t60");
	readDriverProbeLine(broken, "mode\t1920\tsomething\t60");
	readDriverProbeLine(broken, "mode\t0\t0\t60");
	readDriverProbeLine(broken, "mode\t1920");
	readDriverProbeLine(broken, "modes\t4");
	EXPECT_FALSE(broken.HasVideoModes);
	CDriverProbeResult unfinished = answered();
	readDriverProbeLine(unfinished, "mode\t1920\t1080\t60");
	endDriverProbe(unfinished, true, 7, false, 60000);
	EXPECT_FALSE(unfinished.HasVideoModes);
	EXPECT_TRUE(unfinished.VideoModes.empty());

	// no more modes are read than a driver can have
	CDriverProbeResult many = answered();
	for (uint i = 0; i < 6000; ++i)
		readDriverProbeLine(many, NLMISC::toString("mode\t%u\t600\t60", 800 + i));
	readDriverProbeLine(many, "modes\t6000");
	EXPECT_FALSE(many.HasVideoModes);
}

TEST(DriverProbe, VideoModeListOfTheDisplayPage)
{
	const CVideoMode configured(1920, 1080, 60);
	const CVideoMode unlisted(1234, 567, 89);
	CVideoModeList list;

	// while the driver is checked: the mode the client chooses, and the mode of the settings, selected
	CDriverProbeResult result = answered();
	result.State = CDriverProbeResult::Checking;
	buildVideoModeList(result, configured, list);
	EXPECT_TRUE(list.Pending);
	ASSERT_EQ(list.Modes.size(), 2u);
	EXPECT_TRUE(list.Modes[0].isAuto());
	EXPECT_EQ(list.Modes[1], configured);
	EXPECT_EQ(list.Selected, 1);
	buildVideoModeList(result, CVideoMode(), list);
	EXPECT_TRUE(list.Pending);
	ASSERT_EQ(list.Modes.size(), 1u);
	EXPECT_EQ(list.Selected, 0);
	// (a mode without a height is the one the client chooses)
	buildVideoModeList(result, CVideoMode(1920, 0, 60), list);
	EXPECT_EQ(list.Modes.size(), 1u);
	EXPECT_EQ(list.Selected, 0);

	// once the driver told its modes: its modes, the mode of the settings selected when it is one of them
	readDriverProbeLine(result, "mode\t1024\t768\t60");
	readDriverProbeLine(result, "mode\t1920\t1080\t60");
	readDriverProbeLine(result, "modes\t2");
	buildVideoModeList(result, configured, list);
	EXPECT_FALSE(list.Pending);
	ASSERT_EQ(list.Modes.size(), 3u);
	EXPECT_EQ(list.Selected, 2);
	buildVideoModeList(result, unlisted, list);
	EXPECT_EQ(list.Modes.size(), 3u);
	EXPECT_EQ(list.Selected, -1);
	buildVideoModeList(result, CVideoMode(), list);
	EXPECT_EQ(list.Selected, 0);
	// whatever becomes of the driver after that
	endDriverProbe(result, true, 1, true, 60000);
	buildVideoModeList(result, configured, list);
	EXPECT_FALSE(list.Pending);
	EXPECT_EQ(list.Modes.size(), 3u);
	EXPECT_EQ(list.Selected, 2);

	// a driver that does not get to tell its modes has the mode the client chooses alone, and the mode of the
	// settings is not selected: it stays as it is
	CDriverProbeResult failed = answered();
	failed.State = CDriverProbeResult::Checking;
	endDriverProbe(failed, true, 1, false, 60000);
	buildVideoModeList(failed, configured, list);
	EXPECT_FALSE(list.Pending);
	ASSERT_EQ(list.Modes.size(), 1u);
	EXPECT_TRUE(list.Modes[0].isAuto());
	EXPECT_EQ(list.Selected, -1);
	buildVideoModeList(failed, CVideoMode(), list);
	EXPECT_EQ(list.Selected, 0);

	// as has a driver that nothing was started for
	CDriverProbeResult notProbed;
	buildVideoModeList(notProbed, configured, list);
	EXPECT_FALSE(list.Pending);
	EXPECT_EQ(list.Modes.size(), 1u);
	EXPECT_EQ(list.Selected, -1);

	// Auto, and a driver of the file that is not installed, have the list of the driver the client takes for Auto;
	// without any driver, none
	CDriverProbes probes;
	CHardware hardware;
	EXPECT_EQ(probes.getVideoModeResult(Driver3DAuto, hardware).State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(probes.getVideoModeResult(Driver3DOther, hardware).State, CDriverProbeResult::NotProbed);
	EXPECT_FALSE(probes.getVideoModeResult(Driver3DOpenGL, hardware).HasVideoModes);
	EXPECT_TRUE(probes.isFinished());
	EXPECT_TRUE(probes.isIdle());
}

namespace /* anonymous */ {

/// A probe whose driver starts on a device
CDriverProbeResult startedOn(TDriver3D driver, const char *device, const char *version)
{
	CDriverProbeResult result = answered();
	readDriverProbeLine(result, "display\tstarted\t");
	if (driver == Driver3DDirect3D)
	{
		readDriverProbeLine(result, std::string("identity\tadapter\tAdapter\t") + device + "\t");
		readDriverProbeLine(result, std::string("identity\tadapter_driver_version\tVersion of the driver of the adapter\t") + version + "\t");
	}
	else
	{
		readDriverProbeLine(result, std::string("identity\trenderer\tRenderer\t") + device + "\t");
		readDriverProbeLine(result, std::string("identity\tversion\tVersion\t") + version + "\t");
	}
	readDriverProbeLine(result, "driver_report_end");
	endDriverProbe(result, true, 0, false, 60000);
	return result;
}

typedef std::vector<std::pair<TDriver3D, const CDriverProbeResult *> > TResults;

} /* anonymous namespace */

TEST(DriverProbe, GraphicsCardOfTheGame)
{
	EXPECT_TRUE(isSameVideoDevice("NVIDIA GeForce RTX 5070 Laptop GPU", "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2"));
	EXPECT_TRUE(isSameVideoDevice("nvidia  geforce RTX 5070 laptop gpu ", "NVIDIA GeForce RTX 5070 Laptop GPU"));
	EXPECT_TRUE(isSameVideoDevice("NVIDIA GeForce RTX 3060", "NVIDIA GeForce RTX 3060 (0x2503)"));
	EXPECT_TRUE(isSameVideoDevice("NVIDIA GeForce RTX 3060, PCIe", "NVIDIA GeForce RTX 3060"));
	// more of a name is another name
	EXPECT_FALSE(isSameVideoDevice("NVIDIA GeForce RTX 3060", "NVIDIA GeForce RTX 3060 Ti"));
	EXPECT_FALSE(isSameVideoDevice("NVIDIA GeForce RTX 3060 Ti/PCIe/SSE2", "NVIDIA GeForce RTX 3060"));
	// of a renderer of ANGLE, the adapter it names
	EXPECT_TRUE(isSameVideoDevice("ANGLE (AMD, AMD Radeon(TM) 610M Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.21045.29003)", "AMD Radeon(TM) 610M"));
	EXPECT_TRUE(isSameVideoDevice("NVIDIA GeForce RTX 5070 Laptop GPU", "ANGLE (NVIDIA, NVIDIA GeForce RTX 5070 Laptop GPU (0x00002F18) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.15.8205)"));
	EXPECT_FALSE(isSameVideoDevice("ANGLE (NVIDIA, NVIDIA GeForce RTX 3060 Ti Direct3D11 vs_5_0 ps_5_0, D3D11)", "NVIDIA GeForce RTX 3060"));
	EXPECT_FALSE(isSameVideoDevice("ANGLE (AMD, AMD Radeon(TM) 610M Direct3D11 vs_5_0 ps_5_0, D3D11)", "NVIDIA GeForce RTX 5070 Laptop GPU"));
	EXPECT_TRUE(isSoftwareRenderer("GDI Generic"));
	EXPECT_TRUE(isSoftwareRenderer("llvmpipe (LLVM 20.1.2, 256 bits)"));
	EXPECT_TRUE(isSoftwareRenderer("Microsoft Basic Display Adapter"));
	EXPECT_FALSE(isSoftwareRenderer("NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2"));
	EXPECT_FALSE(isSameVideoDevice("AMD Radeon(TM) 610M", "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2"));
	EXPECT_FALSE(isSameVideoDevice("", "NVIDIA GeForce RTX 5070 Laptop GPU"));
	EXPECT_FALSE(isSameVideoDevice("", ""));

	// a computer with two graphics cards: the primary display adapter is the small one, the game renders on the other
	CHardware::CSystemInfo system;
	system.VideoDevice = "AMD Radeon(TM) 610M";
	system.VideoDriverVersion = "32.0.21045.29003";
	CDriverProbeResult opengl3 = startedOn(Driver3DOpenGL3, "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2", "3.3.0 NVIDIA 582.05");
	CDriverProbeResult direct3D = startedOn(Driver3DDirect3D, "NVIDIA GeForce RTX 5070 Laptop GPU", "32.0.15.8205");
	CDriverProbeResult opengl = startedOn(Driver3DOpenGL, "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2", "4.6.0 NVIDIA 582.05");
	CDriverProbeResult checking;
	checking.State = CDriverProbeResult::Checking;
	CDriverProbeResult failed = answered();
	endDriverProbe(failed, true, 0xC0000005, false, 60000);
	CGameVideoDevice device;

	// Auto is OpenGL 3: its renderer, with the version of the driver as Direct3D has it for the same device
	TResults results;
	results.push_back(std::make_pair(Driver3DOpenGL3, &opengl3));
	results.push_back(std::make_pair(Driver3DDirect3D, &direct3D));
	results.push_back(std::make_pair(Driver3DOpenGL, &opengl));
	buildGameVideoDevice(system, results, device);
	EXPECT_FALSE(device.Checking);
	EXPECT_EQ(device.Device, "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2");
	EXPECT_EQ(device.DriverVersion, "582.05");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");

	// while the probe of the driver of Auto runs, nothing is told of another one
	results[0].second = &checking;
	buildGameVideoDevice(system, results, device);
	EXPECT_TRUE(device.Checking);
	EXPECT_EQ(device.Device, "Checking...");
	EXPECT_EQ(device.DriverVersion, "");
	EXPECT_EQ(device.PrimaryAdapter, "");

	// a driver of Auto that does not start: the next probe that names a card, in the order they are given
	results[0].second = &failed;
	buildGameVideoDevice(system, results, device);
	EXPECT_FALSE(device.Checking);
	EXPECT_EQ(device.Device, "NVIDIA GeForce RTX 5070 Laptop GPU");
	EXPECT_EQ(device.DriverVersion, "582.05");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");
	// which may run still
	results[1].second = &checking;
	buildGameVideoDevice(system, results, device);
	EXPECT_TRUE(device.Checking);

	// a renderer that draws on the processor is told as one
	CDriverProbeResult software = startedOn(Driver3DOpenGL3, "llvmpipe (LLVM 20.1.2, 256 bits)", "4.5 (Core Profile) Mesa 25.2.8");
	results[0].second = &software;
	results[1].second = &failed;
	buildGameVideoDevice(system, results, device);
	EXPECT_EQ(device.Device, "llvmpipe (LLVM 20.1.2, 256 bits) (software renderer)");
	EXPECT_EQ(device.DriverVersion, "4.5 (Core Profile) Mesa 25.2.8");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");

	// Direct3D on another device than the OpenGL driver, or not back yet: the version the OpenGL driver tells
	CDriverProbeResult otherDirect3D = startedOn(Driver3DDirect3D, "AMD Radeon(TM) 610M", "32.0.21045.29003");
	results[0].second = &opengl3;
	results[1].second = &otherDirect3D;
	buildGameVideoDevice(system, results, device);
	EXPECT_EQ(device.Device, "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2");
	EXPECT_EQ(device.DriverVersion, "3.3.0 NVIDIA 582.05");
	results[1].second = &checking;
	buildGameVideoDevice(system, results, device);
	EXPECT_FALSE(device.Checking);
	EXPECT_EQ(device.DriverVersion, "3.3.0 NVIDIA 582.05");

	// Auto is Direct3D: its adapter and the version of its driver
	TResults direct3DFirst;
	direct3DFirst.push_back(std::make_pair(Driver3DDirect3D, &direct3D));
	direct3DFirst.push_back(std::make_pair(Driver3DOpenGL3, &opengl3));
	buildGameVideoDevice(system, direct3DFirst, device);
	EXPECT_EQ(device.Device, "NVIDIA GeForce RTX 5070 Laptop GPU");
	EXPECT_EQ(device.DriverVersion, "582.05");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");

	// one graphics card: the primary display adapter is the card of the game, and has no row of its own
	CHardware::CSystemInfo one;
	one.VideoDevice = "NVIDIA GeForce RTX 5070 Laptop GPU";
	one.VideoDriverVersion = "582.05";
	results[0].second = &opengl3;
	results[1].second = &direct3D;
	buildGameVideoDevice(one, results, device);
	EXPECT_EQ(device.Device, "NVIDIA GeForce RTX 5070 Laptop GPU/PCIe/SSE2");
	EXPECT_EQ(device.PrimaryAdapter, "");

	// No probe tells, as no driver started: the card of the game is not known, and what the system has is told as
	// its primary display adapter, not as the card of the game
	results[0].second = &failed;
	results[1].second = &failed;
	results[2].second = &failed;
	buildGameVideoDevice(system, results, device);
	EXPECT_FALSE(device.Checking);
	EXPECT_EQ(device.Device, "Not known: no 3D driver started");
	EXPECT_EQ(device.DriverVersion, "");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");

	// nothing was tried (no driver is installed, or the display is not started on this system): not checked
	buildGameVideoDevice(system, TResults(), device);
	EXPECT_EQ(device.Device, "Not checked");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");
	CDriverProbeResult unchecked = answered();
	readDriverProbeLine(unchecked, "not_checked\ta driver shows its window here");
	readDriverProbeLine(unchecked, "driver_report_end");
	endDriverProbe(unchecked, true, 0, false, 60000);
	results[0].second = &unchecked;
	results[1].second = &unchecked;
	results[2].second = &unchecked;
	buildGameVideoDevice(system, results, device);
	EXPECT_EQ(device.Device, "Not checked");
	EXPECT_EQ(device.PrimaryAdapter, "AMD Radeon(TM) 610M");

	// the renderer of ANGLE names the adapter: the version of the driver as Direct3D has it, and no row for a
	// primary display adapter that is the same card
	CDriverProbeResult angle = startedOn(Driver3DOpenGLES3, "ANGLE (NVIDIA, NVIDIA GeForce RTX 5070 Laptop GPU (0x00002F18) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.15.8205)", "OpenGL ES 3.0.0 (ANGLE 2.1)");
	TResults angleFirst;
	angleFirst.push_back(std::make_pair(Driver3DOpenGLES3, &angle));
	angleFirst.push_back(std::make_pair(Driver3DDirect3D, &direct3D));
	buildGameVideoDevice(one, angleFirst, device);
	EXPECT_EQ(device.Device, "ANGLE (NVIDIA, NVIDIA GeForce RTX 5070 Laptop GPU (0x00002F18) Direct3D11 vs_5_0 ps_5_0, D3D11-32.0.15.8205)");
	EXPECT_EQ(device.DriverVersion, "582.05");
	EXPECT_EQ(device.PrimaryAdapter, "");

	// with the probes themselves: nothing is installed before the computer is looked at
	CDriverProbes probes;
	CHardware hardware;
	probes.getGameVideoDevice(hardware, device);
	EXPECT_FALSE(device.Checking);
	EXPECT_EQ(device.Device, "Not checked");
	EXPECT_EQ(device.PrimaryAdapter, "");
}

TEST(DriverProbe, LibraryOfASoundDriver)
{
	EXPECT_EQ(getSoundProbeName(SoundDriverXAudio2), "sound:XAudio2");

	// its library loads, as the display of a 3D driver starts
	CDriverProbeResult loads;
	loads.Driver = "sound:OpenAL";
	readDriverProbeLine(loads, "ryzom_driver_probe\t1\tsound:OpenAL");
	readDriverProbeLine(loads, "library\tloads");
	readDriverProbeLine(loads, "driver_report_end");
	endDriverProbe(loads, true, 0, false, 60000);
	EXPECT_EQ(loads.State, CDriverProbeResult::Started);
	EXPECT_EQ(getSoundDriverLabel(SoundDriverOpenAL, loads), "OpenAL");

	// it does not, with what the system says of it
	CDriverProbeResult fails;
	fails.Driver = "sound:XAudio2";
	readDriverProbeLine(fails, "ryzom_driver_probe\t1\tsound:XAudio2");
	readDriverProbeLine(fails, "log\tWRN\tLoad library 'nel_drv_xaudio2_win_r.dll' failed: The specified module could not be found.");
	readDriverProbeLine(fails, "library\tdoes_not_load\tThe library of the driver is found at 'C:\\\\game\\\\nel_drv_xaudio2_win_r.dll', and does not load: The specified module could not be found. (a library it needs is missing)");
	readDriverProbeLine(fails, "driver_report_end");
	endDriverProbe(fails, true, 0, false, 60000);
	EXPECT_EQ(fails.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(fails.Failure, "The library of the driver is found at 'C:\\game\\nel_drv_xaudio2_win_r.dll', and does not load: The specified module could not be found. (a library it needs is missing)");
	EXPECT_EQ(getSoundDriverLabel(SoundDriverXAudio2, fails), "XAudio2 (does not load)");

	// the program crashes while the library loads, or does not come back: it does not load either, and the reason
	// is said of a library, not of a display
	CDriverProbeResult crashed;
	crashed.Driver = "sound:FMod";
	readDriverProbeLine(crashed, "ryzom_driver_probe\t1\tsound:FMod");
	endDriverProbe(crashed, true, 0xC0000005, false, 60000);
	EXPECT_EQ(crashed.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(crashed.Failure, "The program that checks the driver ended before the library of the driver was loaded, with the exit code 3221225477 (0xC0000005): access violation: the driver crashed");
	EXPECT_EQ(getSoundDriverLabel(SoundDriverFMod, crashed), "FMod (does not load)");
	CDriverProbeResult hung;
	hung.Driver = "sound:FMod";
	readDriverProbeLine(hung, "ryzom_driver_probe\t1\tsound:FMod");
	endDriverProbe(hung, true, 1, true, 60000);
	EXPECT_EQ(hung.State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(hung.Failure, "The check of the driver did not end within 60 seconds and was stopped: the library of the driver hangs when it is loaded, or takes that long");

	// not checked, or not back yet: the name alone
	CDriverProbeResult none;
	EXPECT_EQ(getSoundDriverLabel(SoundDriverFMod, none), "FMod");
	none.State = CDriverProbeResult::Checking;
	EXPECT_EQ(getSoundDriverLabel(SoundDriverFMod, none), "FMod");
	EXPECT_EQ(getSoundDriverLabel(SoundDriverAuto, none), "Auto");

	CDriverProbes probes;
	EXPECT_EQ(probes.getSoundResult(SoundDriverAuto).State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(probes.getSoundResult(SoundDriverOther).State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(probes.getSoundResult(SoundDriverOpenAL).State, CDriverProbeResult::NotProbed);
}

TEST(DriverProbe, ReportTextLines)
{
	// the lines of the text are broken between words, a word that is too long for a line is cut, and no line is
	// longer than the box of the pages takes
	CDriverProbeResult result = answered();
	readDriverProbeLine(result, "display\tstarted\t");
	readDriverProbeLine(result, "decision\ta\tA label of several words that goes on and on\ta value that does so as well, on and on\t"
	                            "a reason with aWordThatIsLongerThanALineOfTheTextOfTheReportCanEverBe in it, and with two\\nlines");
	readDriverProbeLine(result, "decision\tb\tAccents\t\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 "
	                            "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\t");
	readDriverProbeLine(result, "driver_report_end");
	endDriverProbe(result, true, 0, false, 60000);
	EXPECT_EQ(getDriverReportText(result),
	    "Decisions and quirks\n"
	    "  A label of several words that goes on and on: a\n"
	    "      value that does so as well, on and on\n"
	    // (cut, from the room that is left on the line it comes on)
	    "      a reason with aWordThatIsLongerThanALineOfTheT\n"
	    "      extOfTheReportCanEverBe in it, and with two\n"
	    "      lines\n"
	    // characters are counted, not bytes: three words of ten fit the line after the label, not two
	    "  Accents: \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 "
	    "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\n"
	    "      \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9");
	std::vector<std::string> lines;
	NLMISC::explode(getDriverReportText(result), std::string("\n"), lines);
	for (size_t i = 0; i < lines.size(); ++i)
		EXPECT_LE(lines[i].size(), (size_t)DriverReportLineLength + 30) << lines[i];

	// the path of a file is cut after a separator, and where it has none in a line, where the line is full
	CDriverProbeResult path = answered();
	readDriverProbeLine(path, "display\trefused\tThe library of the driver is found at "
	                          "'C:\\\\Program Files (x86)\\\\Some publisher\\\\A game with a long name\\\\and_a_folder_whose_name_goes_on_without_any_space_for_a_while\\\\nel_drv_opengl_win_r.dll', and does not load: it is damaged");
	readDriverProbeLine(path, "driver_report_end");
	endDriverProbe(path, true, 0, false, 60000);
	EXPECT_EQ(getDriverReportText(path),
	    "Why the driver does not start\n"
	    "  The library of the driver is found at 'C:\\Program\n"
	    "      Files (x86)\\Some publisher\\A game with a long\n"
	    "      name\\\n"
	    "      and_a_folder_whose_name_goes_on_without_any_sp\n"
	    "      ace_for_a_while\\nel_drv_opengl_win_r.dll', and\n"
	    "      does not load: it is damaged");
	lines.clear();
	NLMISC::explode(getDriverReportText(path), std::string("\n"), lines);
	for (size_t i = 0; i < lines.size(); ++i)
		EXPECT_LE(lines[i].size(), (size_t)DriverReportLineLength) << lines[i];

	// A wide character of East Asia takes the room of two: a line of them has half as many, and a word of them that
	// is too long is cut by that count (here a word of 30, which take 60 columns: 22 of them fit after "  Path:" and
	// its space, the 8 others are on the next line)
	std::string wide;
	for (uint i = 0; i < 30; ++i)
		wide += "\xE3\x82\xB2";
	CDriverProbeResult japanese = answered();
	readDriverProbeLine(japanese, "display\tstarted\t");
	readDriverProbeLine(japanese, "identity\tpath\tPath\t" + wide + "\t");
	readDriverProbeLine(japanese, "driver_report_end");
	endDriverProbe(japanese, true, 0, false, 60000);
	lines.clear();
	NLMISC::explode(getDriverReportText(japanese), std::string("\n"), lines);
	ASSERT_EQ(lines.size(), 3u);
	EXPECT_EQ(lines[1], "  Path: " + wide.substr(0, 22 * 3));
	EXPECT_EQ(lines[2], "      " + wide.substr(22 * 3));
}

TEST(DriverProbe, LastLinesAreTheLastOnes)
{
	CDriverProbeResult result = answered();
	for (uint i = 0; i < 40; ++i)
		readDriverProbeLine(result, NLMISC::toString("log\tINF\tline %u", i));
	ASSERT_EQ(result.LastLines.size(), 12u);
	EXPECT_EQ(result.LastLines.front(), "line 28");
	EXPECT_EQ(result.LastLines.back(), "line 39");
}

TEST(DriverProbe, Direct3DDriverVersionOfThePage)
{
	CDriverProbeResult result = answered();
	readDriverProbeLine(result, "display\tstarted\t");
	readDriverProbeLine(result, "identity\tadapter\tAdapter\tNVIDIA GeForce GTX 660\t");
	readDriverProbeLine(result, "identity\tadapter_driver\tDriver of the adapter\tnvldumdx.dll\t");
	readDriverProbeLine(result, "identity\tadapter_driver_version\tVersion of the driver of the adapter\t9.18.13.2018\t");
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 0), "NVIDIA GeForce GTX 660");
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 1), "nvldumdx.dll");
	// the version NVIDIA gives its driver, as the system information page has it
	EXPECT_EQ(getDriverPageRowValue(Driver3DDirect3D, result, 2), "320.18");

	CDriverProbeResult other = answered();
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
	EXPECT_TRUE(result.HasVideoModes);
	ASSERT_EQ(result.VideoModes.size(), 5u);
	EXPECT_EQ(result.VideoModes[1], CVideoMode(800, 600, 60));
	EXPECT_EQ(result.VideoModes[4], CVideoMode(1920, 1080, 144));

	// read in pieces that are no whole lines
	CDriverProbeResult slow = runStub("slow");
	EXPECT_EQ(slow.State, CDriverProbeResult::Started) << slow.Failure;
	EXPECT_EQ(slow.Report.toText(), result.Report.toText());
	EXPECT_EQ(slow.LastLines, result.LastLines);
	EXPECT_EQ(slow.VideoModes, result.VideoModes);
}

TEST(DriverProbe, ResultIsThereWithTheLastLine)
{
	// the program stays for half a minute after its report: the result does not wait for it, and neither does
	// the end of the probes
	NLMISC::TTime before = NLMISC::CTime::getLocalTime();
	CDriverProbeResult result = runStub("after");
	EXPECT_EQ(result.State, CDriverProbeResult::Started) << result.Failure;
	EXPECT_TRUE(result.Complete);
	EXPECT_LT(NLMISC::CTime::getLocalTime() - before, 10000);

	// the program is looked after until it is gone, and is not waited for
	CDriverProbes probes;
	std::vector<std::string> arguments;
	arguments.push_back("--stub=after");
	probes.startOne(Driver3DOpenGL, CLIENT_CONFIG_TEST_PROBE_STUB, arguments, 60000);
	probes.wait();
	EXPECT_TRUE(probes.isFinished());
	EXPECT_FALSE(probes.isIdle());
	probes.stop();
	EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::Started);
	EXPECT_LT(NLMISC::CTime::getLocalTime() - before, 10000);
}

TEST(DriverProbe, VideoModesWhileTheDisplayStarts)
{
	CDriverProbes probes;
	std::vector<std::string> arguments;
	arguments.push_back("--stub=modes_hang");
	probes.startOne(Driver3DOpenGL3, CLIENT_CONFIG_TEST_PROBE_STUB, arguments, 3000);
	const CDriverProbeResult &result = probes.getResult(Driver3DOpenGL3);
	CHardware hardware;
	EXPECT_EQ(&probes.getVideoModeResult(Driver3DOpenGL3, hardware), &result);

	// before the modes: the mode of the settings alone, selected
	CVideoModeList list;
	buildVideoModeList(result, CVideoMode(1920, 1080, 60), list);
	EXPECT_TRUE(list.Pending);
	EXPECT_EQ(list.Modes.size(), 2u);
	EXPECT_EQ(list.Selected, 1);

	// the modes are there while the program runs, and update() tells so
	bool changed = false;
	for (uint i = 0; i < 200 && !result.HasVideoModes; ++i)
	{
		changed = probes.update();
		NLMISC::nlSleep(10);
	}
	EXPECT_TRUE(changed);
	ASSERT_TRUE(result.HasVideoModes);
	EXPECT_EQ(result.State, CDriverProbeResult::Checking);
	EXPECT_FALSE(probes.isFinished());
	buildVideoModeList(result, CVideoMode(1920, 1080, 60), list);
	EXPECT_FALSE(list.Pending);
	ASSERT_EQ(list.Modes.size(), 5u);
	EXPECT_EQ(list.Selected, 3);

	// and stay when the program is stopped after its time
	probes.wait();
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_NE(result.Failure.find("within 3 seconds"), std::string::npos) << result.Failure;
	EXPECT_TRUE(result.HasVideoModes);
	EXPECT_EQ(result.VideoModes.size(), 5u);
}

TEST(DriverProbe, ProgramThatIsNotRead)
{
	CDriverProbeResult cut = runStub("cut");
	EXPECT_EQ(cut.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(cut.Failure, "Not checked: the program that checks the driver ended before its report was whole, with the exit code 0 (0x00000000)");
	EXPECT_TRUE(cut.HasVideoModes);

	// a last line that is not ended is not the last line of a report
	CDriverProbeResult noeol = runStub("noeol");
	EXPECT_EQ(noeol.State, CDriverProbeResult::NotProbed);
	EXPECT_FALSE(noeol.Complete);
	ASSERT_FALSE(noeol.LastLines.empty());
	EXPECT_EQ(noeol.LastLines.back(), "driver_report_end");

	CDriverProbeResult version = runStub("version");
	EXPECT_EQ(version.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(version.Failure, "Not checked: the program that checks the driver writes the format '2', and this tool reads the format 1");
	EXPECT_FALSE(version.HasVideoModes);

	CDriverProbeResult other = runStub("other");
	EXPECT_EQ(other.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(other.Failure, "Not checked: the program that checks the driver answers for the driver 'SomeOtherDriver'");

	CDriverProbeResult noHeader = runStub("noheader");
	EXPECT_EQ(noHeader.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(noHeader.Failure, "Not checked: the program that checks the driver did not answer as one: it ended with the exit code 0 (0x00000000)");
	EXPECT_FALSE(noHeader.HasVideoModes);

	CDriverProbeResult unchecked = runStub("unchecked");
	EXPECT_EQ(unchecked.State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(unchecked.Failure, "Not checked: the stub does not start a display on this system");
	EXPECT_TRUE(unchecked.HasVideoModes);
	EXPECT_EQ(unchecked.VideoModes.size(), 5u);
}

TEST(DriverProbe, ProgramThatWritesWithoutEnd)
{
	// it is stopped after its time as any other, and what is kept of its output is bounded
	NLMISC::TTime before = NLMISC::CTime::getLocalTime();
	CDriverProbeResult result = runStub("spam", 1500);
	NLMISC::TTime taken = NLMISC::CTime::getLocalTime() - before;
	EXPECT_EQ(result.State, CDriverProbeResult::DoesNotStart);
	EXPECT_NE(result.Failure.find("within 1.5 seconds"), std::string::npos) << result.Failure;
	EXPECT_GE(taken, 1400);
	EXPECT_LT(taken, 15000);
	ASSERT_EQ(result.LastLines.size(), 3u);
	EXPECT_LE(result.LastLines.back().size(), 64u * 1024u);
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
	EXPECT_EQ(result.Failure, "The check of the driver did not end within 1.5 seconds and was stopped: the driver hangs when it starts its display, or takes that long");
	EXPECT_EQ(result.LastLines.size(), 2u);
	// it died before its modes
	EXPECT_FALSE(result.HasVideoModes);
	CVideoModeList list;
	buildVideoModeList(result, CVideoMode(1920, 1080, 60), list);
	EXPECT_EQ(list.Modes.size(), 1u);
	EXPECT_EQ(list.Selected, -1);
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

TEST(DriverProbe, ProgramsOfTheSoundDrivers)
{
	// beside the program of a 3D driver, each with its own result
	CDriverProbes probes;
	std::vector<std::string> library, noLibrary, report;
	library.push_back("--stub=library");
	noLibrary.push_back("--stub=nolibrary");
	report.push_back("--stub=report");
	probes.startOneSound(SoundDriverOpenAL, CLIENT_CONFIG_TEST_PROBE_STUB, library, 20000);
	probes.startOneSound(SoundDriverXAudio2, CLIENT_CONFIG_TEST_PROBE_STUB, noLibrary, 20000);
	probes.startOne(Driver3DOpenGL, CLIENT_CONFIG_TEST_PROBE_STUB, report, 20000);
	EXPECT_EQ(probes.getSoundResult(SoundDriverOpenAL).State, CDriverProbeResult::Checking);
	EXPECT_FALSE(probes.isFinished());
	probes.wait();
	EXPECT_EQ(probes.getSoundResult(SoundDriverOpenAL).State, CDriverProbeResult::Started) << probes.getSoundResult(SoundDriverOpenAL).Failure;
	EXPECT_EQ(probes.getSoundResult(SoundDriverXAudio2).State, CDriverProbeResult::DoesNotStart);
	EXPECT_EQ(probes.getSoundResult(SoundDriverXAudio2).Failure, "The library of the driver is found at 'stub.dll', and does not load: it needs another one");
	EXPECT_EQ(probes.getSoundResult(SoundDriverFMod).State, CDriverProbeResult::NotProbed);
	EXPECT_EQ(probes.getResult(Driver3DOpenGL).State, CDriverProbeResult::Started);
	EXPECT_EQ(getSoundDriverLabel(SoundDriverXAudio2, probes.getSoundResult(SoundDriverXAudio2)), "XAudio2 (does not load)");
}

TEST(DriverProbe, ProgramThatIsNotThere)
{
	CDriverProbes probes;
	probes.startOne(Driver3DOpenGL, std::string(CLIENT_CONFIG_TEST_PROBE_STUB) + ".missing", std::vector<std::string>(), 1000);
	const CDriverProbeResult &result = probes.getResult(Driver3DOpenGL);
	// a driver that was not checked is not one that does not start
#ifdef NL_OS_WINDOWS
	EXPECT_TRUE(probes.isFinished());
	EXPECT_EQ(result.State, CDriverProbeResult::NotProbed);
	EXPECT_NE(result.Failure.find("Not checked: the program that checks the driver, '"), std::string::npos) << result.Failure;
	EXPECT_NE(result.Failure.find("does not start"), std::string::npos) << result.Failure;
#else
	// the program is started by a copy of this one, which ends when it can't
	probes.wait();
	EXPECT_EQ(result.State, CDriverProbeResult::NotProbed);
	EXPECT_NE(result.Failure.find("Not checked: the program that checks the driver did not start"), std::string::npos) << result.Failure;
#endif
	EXPECT_EQ(getDriverStateText(result), "Not checked");
	EXPECT_NE(getDriverReportText(result).find("Not checked: the program"), std::string::npos);
}

#endif /* CLIENT_CONFIG_TEST_PROBE_STUB */

/* end of file */
