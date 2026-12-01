// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

// The report of a 3D driver (NL3D::CDriverReport): its lines and its text form. What the drivers put into it is
// tested with the drivers (ut_3d_driver.it.cpp).

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include <nel/3d/driver_report.h>

using NL3D::CDriverReport;
using NL3D::CDriverReportEntry;

TEST(CUT3DDriverReport, lines)
{
	CDriverReport report;
	EXPECT_EQ(report.DisplayState, CDriverReport::DisplayNotSet);
	EXPECT_EQ(report.find("buffer_mode"), nullptr);
	EXPECT_EQ(report.getValue("buffer_mode"), "");
	EXPECT_FALSE(report.isYes("buffer_mode"));

	report.add(CDriverReportEntry::Decision, "buffer_mode", "Buffer mode", "stream", "the context has buffer storage");
	report.addYesNo(CDriverReportEntry::Feature, "bloom", "Bloom", true);
	report.addYesNo(CDriverReportEntry::Feature, "gpu_skinning", "GPU skinning", false, "no program inserts");
	report.addNumber(CDriverReportEntry::Limit, "texture_stages", "Texture stages of a material", 4);
	ASSERT_EQ(report.Entries.size(), 4u);
	ASSERT_NE(report.find("buffer_mode"), nullptr);
	EXPECT_EQ(report.find("buffer_mode")->Kind, CDriverReportEntry::Decision);
	EXPECT_EQ(report.find("buffer_mode")->Label, "Buffer mode");
	EXPECT_EQ(report.find("buffer_mode")->Reason, "the context has buffer storage");
	EXPECT_EQ(report.getValue("buffer_mode"), "stream");
	EXPECT_TRUE(report.isYes("bloom"));
	EXPECT_FALSE(report.isYes("gpu_skinning"));
	EXPECT_EQ(report.getValue("gpu_skinning"), "no");
	EXPECT_EQ(report.getValue("texture_stages"), "4");

	// a line added again under its key replaces the first one, where that one is
	report.add(CDriverReportEntry::Decision, "buffer_mode", "Buffer mode", "per-buffer", "a stream buffer could not be created");
	ASSERT_EQ(report.Entries.size(), 4u);
	EXPECT_EQ(report.Entries[0].Key, "buffer_mode");
	EXPECT_EQ(report.Entries[0].Value, "per-buffer");
	EXPECT_EQ(report.Entries[0].Reason, "a stream buffer could not be created");

	report.setReason("bloom", "why");
	EXPECT_EQ(report.find("bloom")->Reason, "why");
	report.setReason("no such line", "nothing happens");
	EXPECT_EQ(report.Entries.size(), 4u);

	report.clear();
	EXPECT_TRUE(report.Entries.empty());
	EXPECT_EQ(report.DisplayState, CDriverReport::DisplayNotSet);
}

TEST(CUT3DDriverReport, extensions)
{
	CDriverReport report;
	std::vector<std::string> lists;
	lists.push_back("GL_EXT_b GL_ARB_a  GL_EXT_c ");
	lists.push_back("WGL_ARB_a GL_ARB_a");
	lists.push_back("");
	report.setExtensions(lists);
	ASSERT_EQ(report.Extensions.size(), 4u);
	EXPECT_EQ(report.Extensions[0], "GL_ARB_a");
	EXPECT_EQ(report.Extensions[1], "GL_EXT_b");
	EXPECT_EQ(report.Extensions[2], "GL_EXT_c");
	EXPECT_EQ(report.Extensions[3], "WGL_ARB_a");
}

TEST(CUT3DDriverReport, textForm)
{
	CDriverReport report;
	report.DisplayState = CDriverReport::DisplayRefused;
	report.DisplayFailure = "first line\nsecond\tline with a \\ in it";
	report.add(CDriverReportEntry::Identity, "renderer", "Renderer", "A card");
	report.add(CDriverReportEntry::Decision, "choice", "A choice", "this", "because\nof that");
	report.addYesNo(CDriverReportEntry::Feature, "feature", "A feature", false, "why not");
	report.addNumber(CDriverReportEntry::Limit, "limit", "A limit", 42);
	std::vector<std::string> lists;
	lists.push_back("GL_B GL_A");
	report.setExtensions(lists);

	const std::string text = report.toText();
	EXPECT_EQ(text,
	    "display\trefused\tfirst line\\nsecond\\tline with a \\\\ in it\n"
	    "identity\trenderer\tRenderer\tA card\t\n"
	    "decision\tchoice\tA choice\tthis\tbecause\\nof that\n"
	    "feature\tfeature\tA feature\tno\twhy not\n"
	    "limit\tlimit\tA limit\t42\t\n"
	    "extension\tGL_A\n"
	    "extension\tGL_B\n");

	// read again, with line ends of another system and a line of a later version among them
	std::string other;
	for (size_t i = 0; i < text.size(); ++i)
	{
		if (text[i] == '\n')
			other += "\r";
		other += text[i];
	}
	CDriverReport read;
	EXPECT_TRUE(read.fromText(other + "something\tof a later version\r\n"));
	EXPECT_EQ(read.DisplayState, CDriverReport::DisplayRefused);
	EXPECT_EQ(read.DisplayFailure, report.DisplayFailure);
	ASSERT_EQ(read.Entries.size(), 4u);
	EXPECT_EQ(read.Entries[1].Key, "choice");
	EXPECT_EQ(read.Entries[1].Kind, CDriverReportEntry::Decision);
	EXPECT_EQ(read.Entries[1].Reason, "because\nof that");
	EXPECT_EQ(read.Extensions, report.Extensions);
	EXPECT_EQ(read.toText(), text);

	// every state of the display
	for (int state = 0; state < CDriverReport::DisplayStateCount; ++state)
	{
		CDriverReport one;
		one.DisplayState = (CDriverReport::TDisplayState)state;
		CDriverReport back;
		back.DisplayState = state == 0 ? CDriverReport::DisplayStarted : CDriverReport::DisplayNotSet;
		EXPECT_TRUE(back.fromText(one.toText()));
		EXPECT_EQ(back.DisplayState, one.DisplayState);
	}

	// what is no report, and lines that are none of one
	CDriverReport none;
	EXPECT_FALSE(none.fromText(""));
	EXPECT_FALSE(none.fromText("feature\tfeature\tA feature\tno\twhy not\n"));
	EXPECT_EQ(none.Entries.size(), 1u);
	EXPECT_FALSE(none.addTextLine("display\tsomething else"));
	EXPECT_FALSE(none.addTextLine("display"));
	EXPECT_FALSE(none.addTextLine("feature\t\tno key\tyes"));
	EXPECT_FALSE(none.addTextLine("feature\tkey\tno value"));
	EXPECT_FALSE(none.addTextLine("extension\t"));
	EXPECT_FALSE(none.addTextLine(""));
	EXPECT_EQ(none.Entries.size(), 1u);

	EXPECT_EQ(CDriverReport::unescapeField(CDriverReport::escapeField("a\tb\nc\\d\\n")), "a\tb\nc\\d\\n");
	EXPECT_EQ(CDriverReport::escapeField("line\r\nend"), "line\\nend");
}
