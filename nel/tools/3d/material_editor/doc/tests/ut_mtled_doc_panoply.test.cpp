/**
 * \file ut_mtled_doc_panoply.test.cpp
 * \brief The panoply of the build workspace: the reader of the configuration files against NeL's own
 * configuration reader on the real files and on written ones, hostile files, the textures each panoply
 * takes, the process.py that decides whether the map process builds it, and the variants the editor
 * calculates against the files panoply_maker writes for them.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

#include <gtest/gtest.h>

#include <nel/misc/bitmap.h>
#include <nel/misc/config_file.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/pipeline/asset_paths.h>

#include <algorithm>
#include <functional>
#include <cstring>
#include <iostream>

#include "doc/panoply.h"
#include "doc/workspace.h"

#include "doc_test_util.h"

using namespace NLMTLDOC;

namespace {

/// The project folder of the real panoply configurations (the test root's workspace).
QString realProjectFolder()
{
	const std::string graphics = MTLEDTEST::graphicsDir();
	if (graphics.empty())
		return QString();
	const QString root = QFileInfo(QDir::cleanPath(QString::fromStdString(graphics))).absolutePath();
	return workspaceFolderOfRoot(root) + "/common/characters_maps_hr";
}

QByteArray readAll(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return QByteArray();
	return file.readAll();
}

void writeFile(const QString &path, const QByteArray &bytes)
{
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile file(path);
	ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate)) << path.toStdString();
	file.write(bytes);
}

/// The configuration of a panoply, read by the reader of the editor.
bool readConfig(const QByteArray &a, const QByteArray &b, SPanoplyConfig &config, QString &error)
{
	std::vector<SPanoplyConfigFile> files(2);
	files[0].Name = "a.cfg";
	files[0].Text = a;
	files[1].Name = "b.cfg";
	files[1].Text = b;
	return parsePanoplyConfig(files, config, error);
}

/// The configuration as panoply_maker builds it from NLMISC::CConfigFile (BuildMasksFromConfigFile and its
/// bitmap_extensions and default_separator), from the text the map process writes: the reference.
bool configFileReference(const QString &scratch, const QByteArray &text, SPanoplyConfig &config, std::string &error)
{
	const QString path = scratch + "/current_panoply.cfg";
	QDir().mkpath(scratch);
	{
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			return false;
		file.write("\n// CURRENT PANOPLY CONFIGURATION\n\ninput_path = \"x\";\nadditionnal_paths = \"y\";\n\n");
		file.write(text);
	}
	try
	{
		NLMISC::CConfigFile cf;
		cf.load(path.toUtf8().constData());
		NLMISC::CConfigFile::CVar &extensions = cf.getVar("mask_extensions");
		config.Masks.resize(extensions.size());
		for (uint k = 0; k < (uint)extensions.size(); ++k)
		{
			NLPANOPLY::CColorMask &mask = config.Masks[k];
			mask.MaskExt = extensions.asString(k);
			NLMISC::CConfigFile::CVar &luminosities = cf.getVar(mask.MaskExt + "_luminosities");
			NLMISC::CConfigFile::CVar &contrasts = cf.getVar(mask.MaskExt + "_constrasts");
			NLMISC::CConfigFile::CVar &hues = cf.getVar(mask.MaskExt + "_hues");
			NLMISC::CConfigFile::CVar &lightness = cf.getVar(mask.MaskExt + "_lightness");
			NLMISC::CConfigFile::CVar &saturation = cf.getVar(mask.MaskExt + "_saturations");
			NLMISC::CConfigFile::CVar &ids = cf.getVar(mask.MaskExt + "_color_id");
			if (luminosities.size() != contrasts.size() || luminosities.size() != hues.size() || luminosities.size() != lightness.size()
			    || luminosities.size() != saturation.size() || luminosities.size() != ids.size())
			{
				error = "sizes";
				return false;
			}
			mask.CMs.resize(luminosities.size());
			for (uint l = 0; l < (uint)luminosities.size(); ++l)
			{
				mask.CMs[l].Contrast = contrasts.asFloat(l);
				mask.CMs[l].Luminosity = luminosities.asFloat(l);
				mask.CMs[l].Hue = hues.asFloat(l);
				mask.CMs[l].Lightness = lightness.asFloat(l);
				mask.CMs[l].Saturation = saturation.asFloat(l);
				mask.CMs[l].ColID = ids.asString(l);
			}
		}
		NLMISC::CConfigFile::CVar &bitmapExtensions = cf.getVar("bitmap_extensions");
		for (uint k = 0; k < (uint)bitmapExtensions.size(); ++k)
		{
			const std::string ext = "." + NLMISC::toLowerAscii(bitmapExtensions.asString(k));
			if (std::find(config.BitmapExtensions.begin(), config.BitmapExtensions.end(), ext) == config.BitmapExtensions.end())
				config.BitmapExtensions.push_back(ext);
		}
		if (NLMISC::CConfigFile::CVar *separator = cf.getVarPtr("default_separator"))
			config.Separator = separator->asString();
	}
	catch (const std::exception &e)
	{
		error = e.what();
		return false;
	}
	return true;
}

/// The two configurations hold the same masks, colors (the floats bit for bit), extensions and separator.
::testing::AssertionResult sameConfig(const SPanoplyConfig &a, const SPanoplyConfig &b)
{
	if (a.Masks.size() != b.Masks.size())
		return ::testing::AssertionFailure() << a.Masks.size() << " masks against " << b.Masks.size();
	for (size_t k = 0; k < a.Masks.size(); ++k)
	{
		const NLPANOPLY::CColorMask &x = a.Masks[k];
		const NLPANOPLY::CColorMask &y = b.Masks[k];
		if (x.MaskExt != y.MaskExt || x.CMs.size() != y.CMs.size())
			return ::testing::AssertionFailure() << "mask " << k << ": " << x.MaskExt << " (" << x.CMs.size() << ") against " << y.MaskExt << " (" << y.CMs.size() << ")";
		for (size_t l = 0; l < x.CMs.size(); ++l)
		{
			const NLPANOPLY::CColorModifier &p = x.CMs[l];
			const NLPANOPLY::CColorModifier &q = y.CMs[l];
			if (memcmp(&p.Hue, &q.Hue, sizeof(float)) != 0 || memcmp(&p.Lightness, &q.Lightness, sizeof(float)) != 0
			    || memcmp(&p.Saturation, &q.Saturation, sizeof(float)) != 0 || memcmp(&p.Luminosity, &q.Luminosity, sizeof(float)) != 0
			    || memcmp(&p.Contrast, &q.Contrast, sizeof(float)) != 0 || p.ColID != q.ColID)
				return ::testing::AssertionFailure() << x.MaskExt << " color " << l << ": " << p.ColID << " h " << p.Hue << " l " << p.Lightness << " s " << p.Saturation
				                                     << " lum " << p.Luminosity << " c " << p.Contrast << " against " << q.ColID << " h " << q.Hue << " l " << q.Lightness
				                                     << " s " << q.Saturation << " lum " << q.Luminosity << " c " << q.Contrast;
		}
	}
	if (a.BitmapExtensions != b.BitmapExtensions)
		return ::testing::AssertionFailure() << "bitmap extensions differ";
	if (a.Separator != b.Separator)
		return ::testing::AssertionFailure() << "separator '" << a.Separator << "' against '" << b.Separator << "'";
	return ::testing::AssertionSuccess();
}

const char *s_Entries[5][2] = {
	{ "panoply_common.cfg", "panoply_matis.cfg" },
	{ "panoply_common.cfg", "panoply_tryker.cfg" },
	{ "panoply_common.cfg", "panoply_fyros.cfg" },
	{ "panoply_common.cfg", "panoply_zorai.cfg" },
	{ "panoply_common.cfg", "panoply_generique.cfg" },
};

/// A configuration with one mask and its colors (for the cases written here).
QByteArray oneMask(const char *extra = "")
{
	return QByteArray("mask_extensions = { \"user\" };\nbitmap_extensions = { \"png\" };\n"
	                  "user_hues = { 10, 20 };\nuser_lightness = { 0.0, 0.1 };\nuser_saturations = { 0.0, 0.2 };\n"
	                  "user_luminosities = { 0, 5 };\nuser_constrasts = { 0, 10 };\nuser_color_id = { \"U1\", \"U2\" };\n")
	    + extra;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The reader of the configuration files

TEST(CUTMtledDocPanoply, theRealConfigurationsReadAsNeLReadsThem)
{
	const QString folder = realProjectFolder();
	if (folder.isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	if (!QFileInfo(folder + "/panoply_common.cfg").isFile())
		GTEST_SKIP() << "the test root has no panoply configuration: " << folder.toStdString();
	MTLEDTEST::CScratchDir scratch("mtled_panoply_real_cfg");
	for (const auto &entry : s_Entries)
	{
		const QByteArray a = readAll(folder + "/" + entry[0]);
		const QByteArray b = readAll(folder + "/" + entry[1]);
		SPanoplyConfig mine, reference;
		QString error;
		ASSERT_TRUE(readConfig(a, b, mine, error)) << entry[1] << ": " << error.toStdString();
		std::string referenceError;
		ASSERT_TRUE(configFileReference(QString::fromStdString(scratch.dir()), a + b, reference, referenceError)) << referenceError;
		EXPECT_TRUE(sameConfig(mine, reference)) << entry[1];
		EXPECT_EQ(mine.OutputFormat, std::string("tga"));
	}
	// what the files define: the four masks of the game's color slots, with the ids of its file names
	SPanoplyConfig fyros;
	QString error;
	ASSERT_TRUE(readConfig(readAll(folder + "/panoply_common.cfg"), readAll(folder + "/panoply_fyros.cfg"), fyros, error));
	ASSERT_EQ(fyros.Masks.size(), 4u);
	EXPECT_EQ(fyros.Masks[0].MaskExt, std::string("skin"));
	EXPECT_EQ(fyros.Masks[0].CMs.size(), 4u);
	EXPECT_EQ(fyros.Masks[0].CMs[0].ColID, std::string("FY"));
	EXPECT_EQ(fyros.Masks[0].CMs[3].ColID, std::string("ZO"));
	EXPECT_EQ(fyros.Masks[1].MaskExt, std::string("user"));
	EXPECT_EQ(fyros.Masks[1].CMs.size(), 8u);
	EXPECT_EQ(fyros.Masks[1].CMs[7].ColID, std::string("U8"));
	EXPECT_EQ(fyros.Masks[2].MaskExt, std::string("hair"));
	EXPECT_EQ(fyros.Masks[2].CMs.size(), 6u);
	EXPECT_EQ(fyros.Masks[3].MaskExt, std::string("eyes"));
	EXPECT_EQ(fyros.Masks[3].CMs.size(), 8u);
	EXPECT_EQ(fyros.BitmapExtensions, (std::vector<std::string> { ".tga", ".png" }));
}

TEST(CUTMtledDocPanoply, theTokensAreThoseOfNeLsReader)
{
	// comments of both kinds (a string or a // comment in a block comment hides its end, as for NeL's lexer),
	// trailing commas, signs, the kinds of numbers, a list taking the type of its first element, a scalar as a
	// list of one, the last assignment winning, += appending, carriage returns and characters the lexer skips
	MTLEDTEST::CScratchDir scratch("mtled_panoply_tokens");
	const QByteArray text = "// a comment with \"quotes\" and */\r\n"
	                        "/* a block with a string \"*/\" in it */ default_separator = \"-\";\r\n"
	                        "/* a block whose end is in a comment // */\r\n"
	                        "mask_extensions = { \"nothing\" };\r\n"
	                        "*/ mask_extensions = { \"user\", \"skin\", };\r\n"
	                        "bitmap_extensions = { \"TGA\", \"png\", \"Png\" };\r\n"
	                        "user_hues = { 10, 30.9, -5, 0x10, +7, };\n"
	                        "user_lightness = { 0.5, 1, -.25, 12., 1.5e1 };\n"
	                        "user_saturations = { +0.1, - 0.2, --0.3, 0, 1.E-2 };\n"
	                        "user_luminosities = { 1, 2 };\n"
	                        "user_luminosities += { 3, 4, 5 };\n"
	                        "user_constrasts = { 1.0, 2.0, 3.0, 4.0, 5.0 };\n"
	                        "user_color_id = { \"U1\", \"U2\", 3, \"U4\", \"U5\" };\n"
	                        "skin_hues = 23; skin_hues = 25;\n"
	                        "skin_lightness = 0.1; skin_saturations = -0.2; skin_luminosities = 3; skin_constrasts = 1.e1;\n"
	                        "skin_color_id = \"FY\";\n"
	                        "@ ` ' $ ? ! ~ \t\n";
	SPanoplyConfig mine, reference;
	QString error;
	std::vector<SPanoplyConfigFile> files(1);
	files[0].Name = "tokens.cfg";
	files[0].Text = text;
	ASSERT_TRUE(parsePanoplyConfig(files, mine, error)) << error.toStdString();
	std::string referenceError;
	ASSERT_TRUE(configFileReference(QString::fromStdString(scratch.dir()), text, reference, referenceError)) << referenceError;
	EXPECT_TRUE(sameConfig(mine, reference));
	ASSERT_EQ(mine.Masks.size(), 2u);
	ASSERT_EQ(mine.Masks[0].CMs.size(), 5u);
	// 30.9 in a list of whole numbers is 30, as NeL's reader converts it
	EXPECT_EQ(mine.Masks[0].CMs[1].Hue, 30.f);
	EXPECT_EQ(mine.Masks[0].CMs[3].Hue, 16.f);
	EXPECT_EQ(mine.Masks[0].CMs[2].ColID, std::string("3"));
	EXPECT_EQ(mine.Masks[1].CMs.size(), 1u);
	EXPECT_EQ(mine.Masks[1].CMs[0].Hue, 25.f);
	EXPECT_EQ(mine.Separator, std::string("-"));
	EXPECT_EQ(mine.BitmapExtensions, (std::vector<std::string> { ".tga", ".png" }));

	// two files joined as the map process joins them: a comment at the end of the first without a line end
	// takes the first line of the second
	SPanoplyConfig joined;
	ASSERT_TRUE(readConfig(oneMask("// the end"), "default_separator = \"+\";\nmask_extensions = { };\n", joined, error)) << error.toStdString();
	EXPECT_EQ(joined.Separator, std::string("_"));
	EXPECT_TRUE(joined.Masks.empty());
}

TEST(CUTMtledDocPanoply, thePreprocessorAndTheLineEndsOfTheBuild)
{
	// CConfigFile reads through NeL's preprocessor: a line that starts with # is taken out (a #fileline in its place),
	// #define, #ifdef, #ifndef and #endif are followed; a # line is no comment for the lexer
	MTLEDTEST::CScratchDir scratch("mtled_panoply_preprocessor");
	const QByteArray text = oneMask() + "user_hues = { 1, 2 };\n"
	                                    "# user_hues = { 3, 4 };\n"
	                                    "  #define FAST\n"
	                                    "#ifdef FAST\n"
	                                    "user_lightness = { 0.5, 0.25 };\n"
	                                    "#endif\n"
	                                    "#ifndef FAST\n"
	                                    "user_lightness = { 1, 1 };\n"
	                                    "#ifdef OTHER\n"
	                                    "#endif\n"
	                                    "#endif\n"
	                                    "/* a block comment\n"
	                                    "# whose end */ is on a line the preprocessor takes out\n"
	                                    "user_saturations = { 9, 9 };\n"
	                                    "*/\n"
	                                    "#unknown command\n";
	SPanoplyConfig mine, reference;
	QString error;
	ASSERT_TRUE(readConfig(text, "", mine, error)) << error.toStdString();
	std::string referenceError;
	ASSERT_TRUE(configFileReference(QString::fromStdString(scratch.dir()), text, reference, referenceError)) << referenceError;
	EXPECT_TRUE(sameConfig(mine, reference));
	ASSERT_EQ(mine.Masks.size(), 1u);
	EXPECT_EQ(mine.Masks[0].CMs[1].Hue, 2.f);
	EXPECT_EQ(mine.Masks[0].CMs[0].Lightness, 0.5f);
	EXPECT_EQ(mine.Masks[0].CMs[1].Saturation, 0.2f);
	// a # line inside a list leaves a #fileline there, which NeL's grammar does not take
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 1,\n# 2,\n3 };\n", mine, error));
	EXPECT_TRUE(error.contains("a line that starts with #")) << error.toStdString();
	// a file the preprocessor would read is not read
	EXPECT_FALSE(readConfig(oneMask(), "\n#include \"C:/elsewhere.cfg\"\n", mine, error));
	EXPECT_TRUE(error.startsWith("b.cfg line 2:") && error.contains("#include reads another file")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "  #optional \"x.cfg\"\n", mine, error));
	EXPECT_TRUE(error.contains("#optional")) << error.toStdString();
	ASSERT_TRUE(readConfig(oneMask(), "#ifdef NOTHING\n#include \"x.cfg\"\n#endif\n", mine, error)) << error.toStdString();

	// the map process reads the files in Python's text mode: a lone carriage return ends a line, so a // comment ends
	// there, as CConfigFile reads the joined file the map process writes
	const QByteArray crOnly = "// a comment\rmask_extensions = { \"user\" };\rbitmap_extensions = { \"png\" };\r"
	                          "user_hues = { 10 };\ruser_lightness = { 0 };\ruser_saturations = { 0 };\ruser_luminosities = { 0 };\r"
	                          "user_constrasts = { 0 };\ruser_color_id = { \"U1\" };\r";
	ASSERT_TRUE(readConfig(crOnly, "", mine, error)) << error.toStdString();
	QByteArray written = crOnly;
	written.replace('\r', "\r\n");
	ASSERT_TRUE(configFileReference(QString::fromStdString(scratch.dir()), written, reference, referenceError)) << referenceError;
	EXPECT_TRUE(sameConfig(mine, reference));
	// and a line count that follows the files' own lines in the messages
	EXPECT_FALSE(readConfig(oneMask(), "x = 1;\r\ny = ;\r\n", mine, error));
	EXPECT_TRUE(error.startsWith("b.cfg line 2:")) << error.toStdString();
}

/// The name of a file is said as it is: one that holds "%2" is no place for the line or the bound (one QString::arg call with
/// every value).
TEST(CUTMtledDocPanoply, aFileNameWithAPercentSignIsSaidAsItIs)
{
	SPanoplyConfig config;
	QString error;
	std::vector<SPanoplyConfigFile> files(2);
	files[0].Name = "100%1 a.cfg";
	files[0].Text = oneMask();
	files[1].Name = "ma%2tis.cfg";
	files[1].Text = "x = 1;\ny = ;\n";
	EXPECT_FALSE(parsePanoplyConfig(files, config, error));
	EXPECT_TRUE(error.startsWith("ma%2tis.cfg line 2:")) << error.toStdString();
	files[1].Text = "\n#include \"x.cfg\"\n";
	EXPECT_FALSE(parsePanoplyConfig(files, config, error));
	EXPECT_TRUE(error.startsWith("ma%2tis.cfg line 2: #include reads another file")) << error.toStdString();
	files[1].Text = QByteArray((int)PanoplyFileBytes + 1, ' ');
	EXPECT_FALSE(parsePanoplyConfig(files, config, error));
	EXPECT_TRUE(error.startsWith(QString("ma%2tis.cfg is larger than %1 bytes").arg(PanoplyFileBytes))) << error.toStdString();
}

TEST(CUTMtledDocPanoply, hostileFilesStayWithinTheBounds)
{
	SPanoplyConfig config;
	QString error;
	QElapsedTimer timer;
	timer.start();
	// a file larger than a configuration is
	EXPECT_FALSE(readConfig(QByteArray((int)PanoplyFileBytes + 1, ' '), oneMask(), config, error));
	EXPECT_TRUE(error.contains("larger than")) << error.toStdString();
	// signs and parentheses nested deeper than the bound (NeL's parser stops at the depth of its stack)
	EXPECT_FALSE(readConfig(oneMask() + "x = " + QByteArray(100000, '-') + "1;\n", "", config, error));
	EXPECT_TRUE(error.contains("nested more than")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask() + "x = " + QByteArray(100000, '(') + "1" + QByteArray(100000, ')') + ";\n", "", config, error));
	EXPECT_TRUE(error.contains("nested more than")) << error.toStdString();
	// braces in braces are no list of NeL's grammar
	EXPECT_FALSE(readConfig(oneMask() + "x = { { 1 } };\n", "", config, error));
	EXPECT_TRUE(error.contains("a list inside a list")) << error.toStdString();
	// a list longer than the bound (within the size of a file)
	QByteArray longList = "x = { 0";
	for (int i = 0; i < 50000; ++i)
		longList += ", 1";
	EXPECT_FALSE(readConfig(oneMask() + longList + " };\n", "", config, error));
	EXPECT_TRUE(error.contains("more than 256 entries")) << error.toStdString();
	QByteArray appended = oneMask();
	for (int i = 0; i < 300; ++i)
		appended += "user_hues += { 1 };\n";
	EXPECT_FALSE(readConfig(appended, "", config, error));
	EXPECT_TRUE(error.contains("more than 256 entries")) << error.toStdString();
	// more variables than the bound
	QByteArray manyNames;
	for (int i = 0; i < 2000; ++i)
		manyNames += "v" + QByteArray::number(i) + " = 1;\n";
	EXPECT_FALSE(readConfig(oneMask(), manyNames, config, error));
	EXPECT_TRUE(error.contains("more than 1000 variables")) << error.toStdString();
	// a string or a number longer than the bound makes its variable unknown
	EXPECT_FALSE(readConfig(oneMask(), "user_color_id = { \"" + QByteArray(5000, 'U') + "\", \"U2\" };\n", config, error));
	EXPECT_TRUE(error.contains("longer than 4096")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 99999999999999999999, 1 };\n", config, error));
	EXPECT_TRUE(error.contains("larger than the configuration files hold")) << error.toStdString();
	// more masks than the bound
	QByteArray masks = "mask_extensions = { \"m0\"";
	for (int i = 1; i < 20; ++i)
		masks += ", \"m" + QByteArray::number(i) + "\"";
	EXPECT_FALSE(readConfig(masks + " };\nbitmap_extensions = { \"png\" };\n", "", config, error));
	EXPECT_TRUE(error.contains("more than 16 masks")) << error.toStdString();
	// binary garbage: skipped as NeL's lexer skips it, then no assignment
	QByteArray garbage;
	for (int i = 0; i < 200000; ++i)
		garbage += (char)((i * 7919) & 0xff);
	EXPECT_FALSE(readConfig(garbage, "", config, error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_LT(timer.elapsed(), 5000) << "the hostile files took " << timer.elapsed() << " ms";
}

TEST(CUTMtledDocPanoply, wrongTypesAndMissingValuesAreRefusedWithTheReason)
{
	SPanoplyConfig config;
	QString error;
	ASSERT_TRUE(readConfig(oneMask(), "", config, error)) << error.toStdString();
	EXPECT_EQ(config.Masks.size(), 1u);

	// numbers where the configuration needs names, strings where it needs numbers
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { \"10\", \"20\" };\n", config, error));
	EXPECT_TRUE(error.contains("user_hues holds strings")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_color_id = { 1.5, 2.5 };\n", config, error));
	EXPECT_TRUE(error.contains("user_color_id holds numbers with a fraction")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 1, \"a\" };\n", config, error));
	EXPECT_TRUE(error.contains("a list of whole numbers holds a string")) << error.toStdString();
	// a mask without its colors, and colors of several sizes
	EXPECT_FALSE(readConfig(oneMask(), "mask_extensions = { \"user\", \"hair\" };\n", config, error));
	EXPECT_TRUE(error.contains("does not set hair_luminosities")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 10 };\n", config, error));
	EXPECT_TRUE(error.contains("do not have the same number of entries")) << error.toStdString();
	EXPECT_FALSE(readConfig("bitmap_extensions = { \"png\" };\n", "", config, error));
	EXPECT_TRUE(error.contains("does not set mask_extensions")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask().replace("bitmap_extensions", "other_extensions"), "", config, error));
	EXPECT_TRUE(error.contains("does not set bitmap_extensions")) << error.toStdString();
	// names that would leave the folder of the masks, a mask named twice
	EXPECT_FALSE(readConfig(oneMask(), "mask_extensions = { \"../user\" };\n", config, error));
	EXPECT_TRUE(error.contains("no part of a file name")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_color_id = { \"U1\", \"a/b\" };\n", config, error));
	EXPECT_TRUE(error.contains("no part of a file name")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "mask_extensions = { \"user\", \"user\" };\n", config, error));
	EXPECT_TRUE(error.contains("names user twice")) << error.toStdString();
	// what takes the panoply elsewhere
	EXPECT_FALSE(readConfig(oneMask(), "RootConfigFilename = \"C:/elsewhere.cfg\";\n", config, error));
	EXPECT_TRUE(error.contains("RootConfigFilename")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "input_path = \"W:/database\";\n", config, error));
	EXPECT_TRUE(error.contains("input_path")) << error.toStdString();
	// text that is no assignment stops the reader with the file and the line, as it stops panoply_maker
	EXPECT_FALSE(readConfig(oneMask(), "\n\nuser_hues = { 1, 2 }\nuser_lightness = { 0, 0 };\n", config, error));
	EXPECT_TRUE(error.startsWith("b.cfg line 4:")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 1 2 };\n", config, error));
	EXPECT_TRUE(error.contains("line 1")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = ;\n", config, error));
	EXPECT_FALSE(readConfig(oneMask(), "\"user_hues\" = 1;\n", config, error));
	EXPECT_TRUE(error.contains("where an assignment starts")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 1,", config, error));
	EXPECT_TRUE(error.contains("ends inside a value")) << error.toStdString();
}

TEST(CUTMtledDocPanoply, expressionsAreNotCalculated)
{
	SPanoplyConfig config;
	QString error;
	// an expression makes its variable unknown: a configuration that needs it is not used, one that does not is
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 10 + 1, 20 };\n", config, error));
	EXPECT_TRUE(error.contains("user_hues is not understood") && error.contains("an expression with +")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { 10 * 2, 20 };\n", config, error));
	EXPECT_TRUE(error.contains("an expression with *")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_hues = { (10), 20 };\n", config, error));
	EXPECT_TRUE(error.contains("parentheses")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "base = 10;\nuser_hues = { base, 20 };\n", config, error));
	EXPECT_TRUE(error.contains("the variable base")) << error.toStdString();
	EXPECT_FALSE(readConfig(oneMask(), "user_color_id = { -\"U1\", \"U2\" };\n", config, error));
	EXPECT_TRUE(error.contains("a minus sign before a string")) << error.toStdString();
	ASSERT_TRUE(readConfig(oneMask(), "unused = (1 + 2) * 3 / ({ 4, 5 });\nalso = other;\n", config, error)) << error.toStdString();
	// += of another type changes nothing, as for NeL's reader
	ASSERT_TRUE(readConfig(oneMask(), "user_color_id += { 1.5 };\n", config, error)) << error.toStdString();
	EXPECT_EQ(config.Masks[0].CMs.size(), 2u);
}

// ---------------------------------------------------------------------------------------------
// The textures of the panoplies of a workspace

namespace {

/// A project with a workspace of one panoply project.
struct SMappingProject
{
	MTLEDTEST::CScratchProject Project;
	QString Root, Graphics, Workspace;

	explicit SMappingProject(const char *name)
	    : Project(name)
	{
		Root = QString::fromStdString(Project.root());
		Graphics = QString::fromStdString(Project.graphics());
		Workspace = workspaceFolderOfRoot(Root);
		// the projects the build runs
		workspaceFile("projects.py", "from scripts import *\nProjectsToProcess = [ ]\nProjectsToProcess += [ \"common/chars\" ]\nProjectsToProcess += [ \"common/other\" ]\n");
	}
	void graphicsFile(const QString &relative) { writeFile(Graphics + "/" + relative, "x"); }
	void workspaceFile(const QString &relative, const QByteArray &text) { writeFile(Workspace + "/" + relative, text); }
	SPanoplySettings settings()
	{
		NLPIPELINE::CAssetPaths paths;
		std::string error;
		EXPECT_TRUE(paths.initFromRoot(Root.toUtf8().constData(), error)) << error;
		const SWorkspace workspace = readWorkspace(Workspace);
		EXPECT_TRUE(workspace.Errors.isEmpty()) << workspace.Errors.join("\n").toStdString();
		return readPanoplySettings(workspace, paths);
	}
};

const char *s_Process = "ProcessToComplete = [ ]\nProcessToComplete += [ \"map\" ]\nMapPanoplyFileList = \"panoply_files.txt\"\n";

} // namespace

TEST(CUTMtledDocPanoply, theFoldersOfThePanopliesGiveTheirTextures)
{
	SMappingProject p("mtled_panoply_mapping");
	for (const char *file : { "stuff/one/actors/a.png", "stuff/one/actors/b.PNG", "stuff/one/actors/c.tga", "stuff/one/actors/d.dds", "stuff/one/actors/sub/s.png",
	         "stuff/one/actors/d4/e.png", "stuff/one/actors/mask/a_user.png", "stuff/one/actors/mask/A_SKIN.png", "stuff/one/actors/mask/b_user.png",
	         "stuff/one/actors/mask/e_user.png", "stuff/one/actors/mask/s_user.png", "stuff/two/actors/f.png", "stuff/two/actors/mask/f_user.png" })
		p.graphicsFile(file);
	p.workspaceFile("common/chars/panoply_common.cfg", "bitmap_extensions = { \"png\" };\n");
	p.workspaceFile("common/chars/panoply_one.cfg",
	    "mask_extensions = { \"skin\", \"user\" };\n"
	    "skin_hues = { 23 }; skin_lightness = { 0 }; skin_saturations = { 0 }; skin_luminosities = { 0 }; skin_constrasts = { 0 }; skin_color_id = { \"FY\" };\n"
	    "user_hues = { 10, 30 }; user_lightness = { 0, 0 }; user_saturations = { 0, 0 }; user_luminosities = { 0, 0 }; user_constrasts = { 0, 0 };\n"
	    "user_color_id = { \"U1\", \"U2\" };\n");
	p.workspaceFile("common/chars/process.py", s_Process);
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ ]\n"
	    "MapPanoplySourceDirectories += [ [ \"panoply_common.cfg\" ] + [ \"panoply_one.cfg\" ] + [ \"stuff/one/actors\" ] + [ \"stuff/one/actors/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"panoply_common.cfg\", \"panoply_one.cfg\", \"stuff/two/actors\", \"stuff/two/actors/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"panoply_common.cfg\", \"../../../outside.cfg\", \"stuff/three\", \"stuff/three/mask\" ] ]\n");
	const SPanoplySettings settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 3u);
	EXPECT_EQ(settings.usableCount(), 2);
	EXPECT_EQ(settings.Entries[0]->Source, QString("common/chars/directories.py:2"));
	EXPECT_TRUE(settings.Entries[0]->Usable) << settings.Entries[0]->Reason.toStdString();
	// the folder in the case of the disk
	EXPECT_EQ(settings.Entries[0]->TextureFolder, p.Graphics + "/stuff/one/actors");
	EXPECT_FALSE(settings.Entries[2]->Usable);
	EXPECT_TRUE(settings.Entries[2]->Reason.contains("not in the workspace folder")) << settings.Entries[2]->Reason.toStdString();

	CPanoplyListings listings;
	// its masks in the order of mask_extensions; a name in another letter case only where the system finds it so
	STexturePanoply a = texturePanoply(settings, p.Graphics + "/stuff/one/actors/a.png", listings);
	ASSERT_TRUE(a.covered()) << a.Problem.toStdString();
	EXPECT_EQ(a.Entry, settings.Entries[0]);
	EXPECT_FALSE(a.DividedBy2);
#ifdef Q_OS_WIN
	ASSERT_EQ(a.Masks.size(), 2u);
	EXPECT_EQ(a.Masks[0].Index, 0);
	EXPECT_EQ(a.Masks[0].File, p.Graphics + "/stuff/one/actors/mask/A_SKIN.png");
	EXPECT_EQ(a.Masks[1].File, p.Graphics + "/stuff/one/actors/mask/a_user.png");
#else
	// CPath looks the mask up in lower case and as given: A_SKIN.png is neither
	ASSERT_EQ(a.Masks.size(), 1u);
	EXPECT_EQ(a.Masks[0].File, p.Graphics + "/stuff/one/actors/mask/a_user.png");
#endif
	// the extension is taken in lower case, the mask's extension is the texture's in lower case
	const STexturePanoply b = texturePanoply(settings, p.Graphics + "/stuff/one/actors/b.PNG", listings);
	ASSERT_TRUE(b.covered());
	ASSERT_EQ(b.Masks.size(), 1u);
	EXPECT_EQ(b.Masks[0].Index, 1);
	// not one of bitmap_extensions, not the folder (a subfolder other than d4)
	EXPECT_FALSE(texturePanoply(settings, p.Graphics + "/stuff/one/actors/c.tga", listings).covered());
	EXPECT_FALSE(texturePanoply(settings, p.Graphics + "/stuff/one/actors/d.dds", listings).covered());
	EXPECT_FALSE(texturePanoply(settings, p.Graphics + "/stuff/one/actors/sub/s.png", listings).covered());
	EXPECT_TRUE(texturePanoply(settings, p.Graphics + "/stuff/one/actors/sub/s.png", listings).Problem.isEmpty());
	// the d4 folder: written at half size, the masks in the folder of the masks
	const STexturePanoply e = texturePanoply(settings, p.Graphics + "/stuff/one/actors/d4/e.png", listings);
	ASSERT_TRUE(e.covered());
	EXPECT_TRUE(e.DividedBy2);
	ASSERT_EQ(e.Masks.size(), 1u);
	// the second panoply
	const STexturePanoply f = texturePanoply(settings, p.Graphics + "/stuff/two/actors/f.png", listings);
	ASSERT_TRUE(f.covered());
	EXPECT_EQ(f.Entry, settings.Entries[1]);
	// the panoply that cannot be used says why for its textures
	const STexturePanoply three = texturePanoply(settings, p.Graphics + "/stuff/three/g.png", listings);
	EXPECT_FALSE(three.covered());
	EXPECT_TRUE(three.Problem.contains("not in the workspace folder")) << three.Problem.toStdString();

	// the variant of a choice: a mask the choice does not name takes its first color; a color the panoply does
	// not define for a mask is refused
	SPanoplyVariantJob job;
	QString error;
	TPanoplyChoice choice;
	choice["user"] = "U2";
	ASSERT_TRUE(makePanoplyVariantJob(a, choice, job, error)) << error.toStdString();
#ifdef Q_OS_WIN
	EXPECT_EQ(job.FileName, QString("a_FY_U2.tga"));
	ASSERT_EQ(job.Modifiers.size(), 2u);
	EXPECT_EQ(job.Modifiers[1].Hue, 30.f);
#else
	EXPECT_EQ(job.FileName, QString("a_U2.tga"));
#endif
	ASSERT_TRUE(makePanoplyVariantJob(b, choice, job, error));
	EXPECT_EQ(job.FileName, QString("b_U2.tga"));
	choice["user"] = "U7";
	EXPECT_FALSE(makePanoplyVariantJob(a, choice, job, error));
	EXPECT_TRUE(error.contains("no color U7 of the mask user")) << error.toStdString();
}

TEST(CUTMtledDocPanoply, theLastPanoplyOfAFolderIsTheOneTheGameGets)
{
	SMappingProject p("mtled_panoply_last");
	p.graphicsFile("stuff/one/a.png");
	p.graphicsFile("stuff/one/mask/a_user.png");
	p.workspaceFile("common/chars/c.cfg", oneMask());
	p.workspaceFile("common/chars/bad.cfg", oneMask("user_hues = { 1 + 1, 2 };\n"));
	p.workspaceFile("common/chars/process.py", s_Process);
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n");
	CPanoplyListings listings;
	SPanoplySettings settings = p.settings();
	ASSERT_EQ(settings.usableCount(), 2);
	STexturePanoply a = texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings);
	ASSERT_TRUE(a.covered());
	EXPECT_EQ(a.Entry, settings.Entries[1]);
	EXPECT_TRUE(a.Note.contains("the last one, common/chars/directories.py:2")) << a.Note.toStdString();
	// the last one cannot be read: the colors of the folder are not shown, with its reason
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"bad.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n");
	settings = p.settings();
	a = texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings);
	EXPECT_FALSE(a.covered());
	EXPECT_TRUE(a.Problem.contains("an expression with +")) << a.Problem.toStdString();
}

TEST(CUTMtledDocPanoply, whatStopsTheMapProcessAndWhatItDoesNotBuild)
{
	SMappingProject p("mtled_panoply_stops");
	for (const char *file : { "stuff/one/a.png", "stuff/one/mask/a_user.png", "stuff/two/b.png", "stuff/two/mask/b_user.png", "stuff/three/c.png" })
		p.graphicsFile(file);
	p.workspaceFile("common/chars/c.cfg", oneMask());
	p.workspaceFile("common/chars/process.py", s_Process);
	// a project whose map process does not build the panoply does not hide the panoply of another of the same folder
	p.workspaceFile("common/other/process.py", "ProcessToComplete = [ \"shape\" ]\nMapPanoplyFileList = \"x.txt\"\n");
	p.workspaceFile("common/other/c.cfg", oneMask());
	p.workspaceFile("common/other/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/three\", \"stuff/three/mask\" ] ]\n");
	// a configuration file that does not exist stops the map process there: the panoplies before it are built
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"missing.cfg\", \"stuff/two\", \"stuff/two/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/two\", \"stuff/two/mask\" ] ]\n");
	SPanoplySettings settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 5u);
	CPanoplyListings listings;
	const STexturePanoply a = texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings);
	ASSERT_TRUE(a.covered()) << a.Problem.toStdString();
	EXPECT_EQ(a.Entry->Project, QString("common/chars"));
	const STexturePanoply b = texturePanoply(settings, p.Graphics + "/stuff/two/b.png", listings);
	EXPECT_FALSE(b.covered());
	EXPECT_TRUE(b.Problem.contains("the build stops before it, at common/chars/directories.py:2")) << b.Problem.toStdString();
	// only a panoply that is not built takes the folder: why, and no colors
	const STexturePanoply c = texturePanoply(settings, p.Graphics + "/stuff/three/c.png", listings);
	EXPECT_FALSE(c.covered());
	EXPECT_TRUE(c.Problem.contains("does not run the map process")) << c.Problem.toStdString();

	// an entry without a folder of masks stops the map process before it builds any panoply of the project
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/two\" ] ]\n");
	settings = p.settings();
	for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
	{
		if (entry->Project != QString("common/chars"))
			continue;
		EXPECT_FALSE(entry->Built) << entry->Source.toStdString();
		EXPECT_TRUE(entry->Reason.contains("directories.py:2 has fewer than four entries")) << entry->Reason.toStdString();
	}
	EXPECT_FALSE(texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings).covered());
}

TEST(CUTMtledDocPanoply, entriesTheWorkspaceReaderCannotTakeAreKept)
{
	SMappingProject p("mtled_panoply_unread");
	for (const char *file : { "stuff/one/a.png", "stuff/one/mask/a_user.png", "stuff/two/b.png", "stuff/two/mask/b_user.png" })
		p.graphicsFile(file);
	p.workspaceFile("common/chars/c.cfg", oneMask());
	p.workspaceFile("common/chars/process.py", s_Process);
	CPanoplyListings listings;

	// an entry of two strings after a good one: the map process stops on it before it builds any panoply of the project
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\" ] ]\n");
	SPanoplySettings settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 2u);
	for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
	{
		EXPECT_FALSE(entry->Built) << entry->Source.toStdString();
		EXPECT_TRUE(entry->Reason.contains("directories.py:2 has fewer than four entries")) << entry->Reason.toStdString();
	}
	STexturePanoply a = texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings);
	EXPECT_FALSE(a.covered());
	EXPECT_TRUE(a.Problem.contains("fewer than four entries")) << a.Problem.toStdString();

	// an entry the reader cannot evaluate: the panoply of the project is not known; the folder it names does not show the
	// colors of an earlier entry, and the other folders of the project are not shown in colors either
	p.workspaceFile("common/chars/directories.py",
	    "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/two\", \"stuff/two/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n"
	    "MapPanoplySourceDirectories += [ [ \"c.cfg\", config(), \"stuff/two\", \"stuff/two/mask\" ] ]\n");
	settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 3u);
	EXPECT_EQ(settings.usableCount(), 0);
	EXPECT_FALSE(settings.Entries[2]->Known);
	EXPECT_EQ(settings.Entries[2]->TextureFolderWritten, QString("stuff/two"));
	const STexturePanoply b = texturePanoply(settings, p.Graphics + "/stuff/two/b.png", listings);
	EXPECT_FALSE(b.covered());
	EXPECT_TRUE(b.Problem.contains("cannot all be read") && b.Problem.contains("directories.py:3")) << b.Problem.toStdString();
	EXPECT_TRUE(b.Problem.contains("common/chars/directories.py:3")) << b.Problem.toStdString();
	a = texturePanoply(settings, p.Graphics + "/stuff/one/a.png", listings);
	EXPECT_FALSE(a.covered());
	EXPECT_TRUE(a.Problem.contains("cannot all be read")) << a.Problem.toStdString();

	// a change of the list the reader does not follow: no folder is known, and the settings say so
	p.workspaceFile("common/chars/directories.py", "MapPanoplySourceDirectories = make_list()\n");
	settings = p.settings();
	EXPECT_TRUE(settings.Entries.empty());
	ASSERT_EQ(settings.Unknown.size(), 1);
	EXPECT_TRUE(settings.Unknown[0].contains("common/chars") && settings.Unknown[0].contains("directories.py:1")) << settings.Unknown[0].toStdString();

	// a directories.py that is not read at all
	p.workspaceFile("common/chars/directories.py", QByteArray(WorkspaceFileBytes + 1, ' '));
	settings = p.settings();
	ASSERT_EQ(settings.Unknown.size(), 1);
	EXPECT_TRUE(settings.Unknown[0].contains("is not read")) << settings.Unknown[0].toStdString();
}

TEST(CUTMtledDocPanoply, theReadingOfTheSettingsIsBounded)
{
	SMappingProject p("mtled_panoply_work");
	p.graphicsFile("stuff/one/a.png");
	p.graphicsFile("stuff/one/mask/a_user.png");
	p.workspaceFile("common/chars/process.py", s_Process);
	// lines of '#', which the preprocessor turns each into a line of its own: the most work per byte of a file
	QByteArray hashes;
	while (hashes.size() + 2 <= 262000)
		hashes += "#\n";
	const auto entries = [](int count, const std::function<QString(int)> &first, const std::function<QString(int)> &second) {
		QByteArray text = "MapPanoplySourceDirectories = [ ]\n";
		for (int i = 0; i < count; ++i)
			text += QString("MapPanoplySourceDirectories += [ [ \"%1\", \"%2\", \"stuff/one\", \"stuff/one/mask\" ] ]\n").arg(first(i), second(i)).toUtf8();
		return text;
	};
	QElapsedTimer timer;

	// the reviewer's workspace: two files of 262000 bytes named by 200 entries, read and parsed once
	p.workspaceFile("common/chars/a.cfg", hashes);
	p.workspaceFile("common/chars/b.cfg", hashes);
	p.workspaceFile("common/chars/directories.py", entries(200, [](int) { return QString("a.cfg"); }, [](int) { return QString("b.cfg"); }));
	timer.start();
	SPanoplySettings settings = p.settings();
	const qint64 sameFiles = timer.elapsed();
	ASSERT_EQ(settings.Entries.size(), 200u);
	EXPECT_TRUE(settings.Entries[199]->Reason.contains("does not set mask_extensions")) << settings.Entries[199]->Reason.toStdString();

	// more entries than the bound: the rest are not read, and they say so
	p.workspaceFile("common/chars/directories.py", entries(300, [](int) { return QString("a.cfg"); }, [](int) { return QString("b.cfg"); }));
	settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 300u);
	EXPECT_FALSE(settings.Entries[256]->Known);
	EXPECT_TRUE(settings.Entries[256]->Reason.contains("more than 256 panoply entries")) << settings.Entries[256]->Reason.toStdString();

	// sixteen distinct files of 262000 bytes: those past 1 MiB in all are not read
	for (int i = 0; i < 16; ++i)
		p.workspaceFile(QString("common/chars/f%1.cfg").arg(i), hashes);
	p.workspaceFile("common/chars/directories.py",
	    entries(8, [](int i) { return QString("f%1.cfg").arg(2 * i); }, [](int i) { return QString("f%1.cfg").arg(2 * i + 1); }));
	timer.restart();
	settings = p.settings();
	const qint64 manyFiles = timer.elapsed();
	ASSERT_EQ(settings.Entries.size(), 8u);
	EXPECT_TRUE(settings.Entries[7]->Reason.contains("more than 1048576 bytes in all, and the editor reads no more")) << settings.Entries[7]->Reason.toStdString();

	// four files read, every pair of them parsed: those past 1 MiB of configurations are not parsed
	p.workspaceFile("common/chars/directories.py", entries(16, [](int i) { return QString("f%1.cfg").arg(i / 4); }, [](int i) { return QString("f%1.cfg").arg(i % 4); }));
	timer.restart();
	settings = p.settings();
	const qint64 manyPairs = timer.elapsed();
	ASSERT_EQ(settings.Entries.size(), 16u);
	EXPECT_TRUE(settings.Entries[15]->Reason.contains("configurations of the build workspace hold more than 1048576 bytes")) << settings.Entries[15]->Reason.toStdString();

	// the densest assignments, one token a byte, up to the bound of the configurations parsed
	QByteArray assignments;
	while (assignments.size() + 4 <= 262000)
		assignments += "x=1;";
	for (int i = 0; i < 4; ++i)
		p.workspaceFile(QString("common/chars/f%1.cfg").arg(i), assignments);
	timer.restart();
	settings = p.settings();
	const qint64 manyTokens = timer.elapsed();

	std::cout << "panoply settings read in " << sameFiles << " ms (200 entries, 2 files of # lines), " << manyFiles << " ms (16 files, 1 MiB read), "
	          << manyPairs << " ms (16 pairs of 4 files of # lines, 1 MiB parsed), " << manyTokens << " ms (16 pairs of 4 files of assignments, 1 MiB parsed)"
	          << std::endl;
	EXPECT_LT(qMax(qMax(sameFiles, manyFiles), qMax(manyPairs, manyTokens)), 2000);
}

TEST(CUTMtledDocPanoply, theSessionReadsThePanoplyAgainAtEachLoadAndWithTheWorkspace)
{
	MTLEDTEST::CScratchProject project("mtled_panoply_session");
	NLMTLDOC::CSession session;
	ASSERT_TRUE(project.initSession(session));
	const std::shared_ptr<const SPanoplySettings> first = session.panoplySettings();
	ASSERT_TRUE(first);
	EXPECT_EQ(session.panoplySettings(), first);
	// before every load
	session.forgetListings();
	const std::shared_ptr<const SPanoplySettings> second = session.panoplySettings();
	EXPECT_NE(second, first);
	// with the workspace, read again by the Select Texture dialog's Refresh
	session.reloadTextureFolders();
	EXPECT_NE(session.panoplySettings(), second);
}

TEST(CUTMtledDocPanoply, theProjectsTheBuildRunsAreThoseOfProjectsPy)
{
	SMappingProject p("mtled_panoply_projects");
	p.graphicsFile("stuff/one/actors/a.png");
	p.graphicsFile("stuff/one/actors/mask/a_user.png");
	for (const char *project : { "common/chars", "common/other" })
	{
		p.workspaceFile(QString("%1/c.cfg").arg(project), oneMask());
		p.workspaceFile(QString("%1/process.py").arg(project), s_Process);
		p.workspaceFile(QString("%1/directories.py").arg(project), "MapPanoplySourceDirectories = [ ]\n"
		                                                           "MapPanoplySourceDirectories += [ [ \"c.cfg\", \"c.cfg\", \"stuff/one/actors\", \"stuff/one/actors/mask\" ] ]\n");
	}
	const QString texture = p.Graphics + "/stuff/one/actors/a.png";
	CPanoplyListings listings;
	// both run: the one projects.py lists last is the one whose files the game gets
	p.workspaceFile("projects.py", "ProjectsToProcess = [ \"common/other\" ]\nProjectsToProcess += [ \"common/chars\" ]\n");
	{
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 2u);
		EXPECT_TRUE(settings.Entries[0]->Usable) << settings.Entries[0]->Reason.toStdString();
		EXPECT_TRUE(settings.Entries[1]->Usable) << settings.Entries[1]->Reason.toStdString();
		const STexturePanoply panoply = texturePanoply(settings, texture, listings);
		ASSERT_TRUE(panoply.covered()) << panoply.Problem.toStdString();
		EXPECT_EQ(panoply.Entry->Source, QString("common/chars/directories.py:2"));
	}
	// a project left out is not built, and an earlier one does not stand in for its folder
	p.workspaceFile("projects.py", "ProjectsToProcess = [ \"common/other\" ]\n");
	{
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 2u);
		const SPanoplyEntry &chars = settings.Entries[1]->Project == "common/chars" ? *settings.Entries[1] : *settings.Entries[0];
		EXPECT_FALSE(chars.Built);
		EXPECT_EQ(chars.Reason, QString("The panoply of common/chars/directories.py:2 is not built: the projects.py of the build workspace does not list common/chars in "
		                                "ProjectsToProcess, so the build does not run it."));
		const STexturePanoply panoply = texturePanoply(settings, texture, listings);
		ASSERT_TRUE(panoply.covered()) << panoply.Problem.toStdString();
		EXPECT_EQ(panoply.Entry->Source, QString("common/other/directories.py:2"));
	}
	// a list the editor follows to a point (a change in a block, a file of the build machine's configuration imported
	// as Ryzom's projects.py does at its end): the projects it lists to there are run, whether the others are cannot be
	// told, and their panoplies take their folders without colors
	for (const char *tail : { "if x:\n\tProjectsToProcess += [ \"common/chars\" ]\n", "if NeLConfigDir:\n\tfrom projects_exedll import *\n" })
	{
		p.workspaceFile("projects.py", QByteArray("ProjectsToProcess = [ \"common/other\" ]\n") + tail);
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 2u);
		EXPECT_EQ(settings.Entries[0]->Project, QString("common/other"));
		EXPECT_TRUE(settings.Entries[0]->Usable) << settings.Entries[0]->Reason.toStdString();
		EXPECT_FALSE(settings.Entries[1]->Known);
		EXPECT_TRUE(settings.Entries[1]->Reason.contains("does not list common/chars in ProjectsToProcess as far as the editor follows it")) << settings.Entries[1]->Reason.toStdString();
		const STexturePanoply panoply = texturePanoply(settings, texture, listings);
		EXPECT_FALSE(panoply.covered());
		EXPECT_TRUE(panoply.Problem.contains("projects.py")) << panoply.Problem.toStdString();
	}
	// a list it does not follow at all: what the build makes cannot be told
	p.workspaceFile("projects.py", "from elsewhere import ProjectsToProcess\n");
	{
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 2u);
		for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
		{
			EXPECT_FALSE(entry->Known);
			EXPECT_TRUE(entry->Reason.contains("the projects.py of the build workspace does not say which projects the build runs")) << entry->Reason.toStdString();
		}
	}
	// no projects.py: the build runs nothing
	QFile::remove(p.Workspace + "/projects.py");
	{
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 2u);
		for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
		{
			EXPECT_FALSE(entry->Built);
			EXPECT_TRUE(entry->Reason.contains("the build workspace has no projects.py")) << entry->Reason.toStdString();
		}
	}
}

TEST(CUTMtledDocPanoply, aConfigurationNamedWithABackslash)
{
	SMappingProject p("mtled_panoply_backslash");
	p.graphicsFile("stuff/one/actors/a.png");
	p.graphicsFile("stuff/one/actors/mask/a_user.png");
	p.workspaceFile("common/chars/sub/c.cfg", oneMask());
	p.workspaceFile("common/chars/process.py", s_Process);
	p.workspaceFile("common/chars/directories.py", "MapPanoplySourceDirectories = [ ]\n"
	                                               "MapPanoplySourceDirectories += [ [ \"sub\\\\c.cfg\", \"sub\\\\c.cfg\", \"stuff/one/actors\", \"stuff/one/actors/mask\" ] ]\n");
	const SPanoplySettings settings = p.settings();
	ASSERT_EQ(settings.Entries.size(), 1u);
#ifdef NL_OS_WINDOWS
	// a folder on Windows, where the map process runs
	EXPECT_TRUE(settings.Entries[0]->Usable) << settings.Entries[0]->Reason.toStdString();
#else
	// a file of that name elsewhere, which is not there
	EXPECT_FALSE(settings.Entries[0]->Usable);
	EXPECT_TRUE(settings.Entries[0]->Reason.contains("does not exist")) << settings.Entries[0]->Reason.toStdString();
#endif
	// out of the workspace with backslashes all the same
	p.workspaceFile("common/chars/directories.py", "MapPanoplySourceDirectories = [ ]\n"
	                                               "MapPanoplySourceDirectories += [ [ \"..\\\\..\\\\..\\\\c.cfg\", \"c.cfg\", \"stuff/one/actors\", \"stuff/one/actors/mask\" ] ]\n");
	const SPanoplySettings outside = p.settings();
	ASSERT_EQ(outside.Entries.size(), 1u);
	EXPECT_FALSE(outside.Entries[0]->Usable);
#ifdef NL_OS_WINDOWS
	EXPECT_TRUE(outside.Entries[0]->Reason.contains("which is not in the workspace folder")) << outside.Entries[0]->Reason.toStdString();
#endif
}

TEST(CUTMtledDocPanoply, aSessionInNoProjectHasNoPanoplySettings)
{
	NLMTLDOC::CSession session;
	EXPECT_FALSE(session.panoplySettings());
}

TEST(CUTMtledDocPanoply, theProcessDecidesWhetherThePanoplyIsBuilt)
{
	SMappingProject p("mtled_panoply_process");
	p.graphicsFile("stuff/one/a.png");
	p.graphicsFile("stuff/one/mask/a_user.png");
	p.workspaceFile("common/chars/c.cfg", oneMask());
	p.workspaceFile("common/chars/directories.py", "MapPanoplySourceDirectories = [ [ \"c.cfg\", \"c.cfg\", \"stuff/one\", \"stuff/one/mask\" ] ]\n");
	struct SCase
	{
		const char *Process;
		const char *Reason;
	};
	const SCase cases[] = {
		{ nullptr, "process.py cannot be read" },
		{ "ProcessToComplete = [ \"shape\" ]\nMapPanoplyFileList = \"files.txt\"\n", "does not run the map process" },
		{ "ProcessToComplete = [ \"map\" ]\nMapPanoplyFileList = None\n", "sets MapPanoplyFileList to None" },
		{ "ProcessToComplete = [ \"map\" ]\n", "does not set MapPanoplyFileList" },
		{ "ProcessToComplete = [ \"map\" ]\nMapPanoplyFileList = name()\n", "MapPanoplyFileList is not understood" },
		{ "ProcessToComplete = list()\nMapPanoplyFileList = \"files.txt\"\n", "ProcessToComplete" },
		{ "ProcessToComplete = [ ]\nProcessToComplete += [ \"map\" ]\nMapPanoplyFileList = \"files.txt\"\n", nullptr },
	};
	for (const SCase &c : cases)
	{
		QFile::remove(p.Workspace + "/common/chars/process.py");
		if (c.Process)
			p.workspaceFile("common/chars/process.py", c.Process);
		const SPanoplySettings settings = p.settings();
		ASSERT_EQ(settings.Entries.size(), 1u);
		if (!c.Reason)
		{
			EXPECT_TRUE(settings.Entries[0]->Usable) << settings.Entries[0]->Reason.toStdString();
			continue;
		}
		EXPECT_FALSE(settings.Entries[0]->Usable) << (c.Process ? c.Process : "no process.py");
		EXPECT_TRUE(settings.Entries[0]->Reason.contains(c.Reason)) << settings.Entries[0]->Reason.toStdString();
	}
}

// ---------------------------------------------------------------------------------------------
// The variants against panoply_maker

TEST(CUTMtledDocPanoply, theVariantsAreThePicturesPanoplyMakerWrites)
{
#ifndef MTLED_PANOPLY_MAKER_EXE
	GTEST_SKIP() << "panoply_maker is not built (it needs squish)";
#else
	const QString project = realProjectFolder();
	if (project.isEmpty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const QString source = QDir::cleanPath(QString::fromStdString(MTLEDTEST::graphicsDir())) + "/stuff/fyros/agents/_textures/actors";
	if (!QFileInfo(source + "/fy_hom_armor01_hand_c1.png").isFile() || !QFileInfo(project + "/panoply_fyros.cfg").isFile())
		GTEST_SKIP() << "the test root has no fyros character textures or panoply configuration";
	MTLEDTEST::CScratchDir scratch("mtled_panoply_maker");
	const QString work = QString::fromStdString(scratch.dir());
	const QString textures = work + "textures", masks = work + "masks", out = work + "out";
	for (const QString &dir : { textures + "/d4", masks, out + "/map", out + "/hls", out + "/cache" })
		QDir().mkpath(dir);
	// skin and user, user, hair and skin, eyes and skin; skin and user again in the d4 folder
	const QStringList names = QStringList() << "fy_hom_armor01_hand_c1" << "fy_hom_armor01_torse_c1" << "fy_hom_cheveux_medium01" << "fy_hom_visage_c1";
	for (const QString &name : names)
	{
		ASSERT_TRUE(QFile::copy(source + "/" + name + ".png", textures + "/" + name + ".png")) << name.toStdString();
		for (const char *mask : { "skin", "user", "hair", "eyes" })
		{
			const QString file = name + "_" + mask + ".png";
			if (QFileInfo(source + "/mask/" + file).isFile())
				ASSERT_TRUE(QFile::copy(source + "/mask/" + file, masks + "/" + file));
		}
	}
	ASSERT_TRUE(QFile::copy(source + "/fy_hom_armor01_hand_c1.png", textures + "/d4/d4_hand.png"));
	ASSERT_TRUE(QFile::copy(source + "/mask/fy_hom_armor01_hand_c1_skin.png", masks + "/d4_hand_skin.png"));
	ASSERT_TRUE(QFile::copy(source + "/mask/fy_hom_armor01_hand_c1_user.png", masks + "/d4_hand_user.png"));

	// the configuration as the map process writes it, run by panoply_maker
	const QByteArray common = readAll(project + "/panoply_common.cfg"), fyros = readAll(project + "/panoply_fyros.cfg");
	QByteArray cfg = "\n// CURRENT PANOPLY CONFIGURATION\n\n";
	cfg += "input_path = \"" + textures.toUtf8() + "\";\nadditionnal_paths = \"" + masks.toUtf8() + "\";\noutput_path = \"" + (out + "/map").toUtf8()
	    + "\";\nhls_info_path = \"" + (out + "/hls").toUtf8() + "\";\ncache_path = \"" + (out + "/cache").toUtf8() + "\";\n\n";
	cfg += common + fyros;
	writeFile(out + "/current_panoply.cfg", cfg);
	// in a folder of its own: what NeL writes beside a program stays in the scratch folder
	QProcess maker;
	maker.setWorkingDirectory(out);
	maker.setProcessChannelMode(QProcess::MergedChannels);
	maker.start(QString::fromUtf8(MTLED_PANOPLY_MAKER_EXE), QStringList() << out + "/current_panoply.cfg");
	ASSERT_TRUE(maker.waitForStarted(30000));
	ASSERT_TRUE(maker.waitForFinished(300000));
	ASSERT_EQ(maker.exitCode(), 0) << QString::fromUtf8(maker.readAll()).toStdString();
	const QStringList written = QDir(out + "/map").entryList(QDir::Files);

	// the editor's panoply of those folders
	std::vector<SPanoplyConfigFile> files(2);
	files[0].Name = "panoply_common.cfg";
	files[0].Text = common;
	files[1].Name = "panoply_fyros.cfg";
	files[1].Text = fyros;
	std::shared_ptr<SPanoplyEntry> entry(new SPanoplyEntry());
	QString error;
	ASSERT_TRUE(parsePanoplyConfig(files, entry->Config, error)) << error.toStdString();
	entry->Source = "test";
	entry->TextureFolder = QDir::cleanPath(textures);
	entry->MaskFolder = QDir::cleanPath(masks);
	entry->Usable = true;
	SPanoplySettings settings;
	settings.Entries.push_back(entry);
	CPanoplyListings listings;

	int variants = 0, compared = 0;
	QElapsedTimer timer;
	timer.start();
	QStringList all = names;
	all << "d4/d4_hand";
	for (const QString &name : all)
	{
		const STexturePanoply texture = texturePanoply(settings, QDir::cleanPath(textures + "/" + name + ".png"), listings);
		ASSERT_TRUE(texture.covered()) << name.toStdString() << ": " << texture.Problem.toStdString();
		ASSERT_FALSE(texture.Masks.empty()) << name.toStdString();
		EXPECT_EQ(texture.DividedBy2, name.startsWith("d4/"));
		// every combination of the colors of its masks, as panoply_maker goes through them
		std::vector<size_t> counter(texture.Masks.size(), 0);
		for (;;)
		{
			TPanoplyChoice choice;
			for (size_t m = 0; m < texture.Masks.size(); ++m)
			{
				const NLPANOPLY::CColorMask &mask = entry->Config.Masks[texture.Masks[m].Index];
				choice[mask.MaskExt] = mask.CMs[counter[m]].ColID;
			}
			SPanoplyVariantJob job;
			ASSERT_TRUE(makePanoplyVariantJob(texture, choice, job, error)) << error.toStdString();
			++variants;
			NLMISC::CBitmap mine;
			ASSERT_TRUE(computePanoplyVariant(job, mine, error)) << error.toStdString();
			const QString file = out + "/map/" + job.FileName;
			ASSERT_TRUE(written.contains(job.FileName)) << job.FileName.toStdString();
			NLMISC::CIFile stream;
			ASSERT_TRUE(stream.open(file.toUtf8().constData()));
			NLMISC::CBitmap theirs;
			ASSERT_NE(theirs.load(stream), 0);
			theirs.convertToType(NLMISC::CBitmap::RGBA);
			ASSERT_EQ(mine.getWidth(), theirs.getWidth()) << job.FileName.toStdString();
			ASSERT_EQ(mine.getHeight(), theirs.getHeight()) << job.FileName.toStdString();
			// the same pixels: no tolerance (the map process compresses the file afterwards, which the preview does not do)
			const NLMISC::CObjectVector<uint8> &a = mine.getPixels(), &b = theirs.getPixels();
			ASSERT_EQ(a.size(), b.size());
			int differing = 0;
			for (size_t i = 0; i < a.size(); i += 4)
				differing += memcmp(&a[i], &b[i], 4) != 0 ? 1 : 0;
			EXPECT_EQ(differing, 0) << job.FileName.toStdString();
			++compared;
			size_t m = 0;
			for (; m < counter.size(); ++m)
			{
				if (++counter[m] < entry->Config.Masks[texture.Masks[m].Index].CMs.size())
					break;
				counter[m] = 0;
			}
			if (m == counter.size())
				break;
		}
	}
	std::cout << variants << " variants of " << all.size() << " textures compared with panoply_maker's " << written.size() << " files in " << timer.elapsed() << " ms"
	          << std::endl;
	// skin x user 32 twice, user 8, skin x hair 24, skin x eyes 32
	EXPECT_EQ(variants, 128);
	EXPECT_EQ(compared, written.size());
#endif
}

namespace {

/// A TGA of size x size pixels of a pattern: true color at 16, 24 or 32 bits or grey at 8, in packets of runs and
/// raw pixels when rle is set.
QByteArray tgaPicture(int size, int depth, bool rle, int seed)
{
	const bool grey = depth == 8;
	QByteArray file(18, '\0');
	file[2] = (char)(grey ? (rle ? 11 : 3) : (rle ? 10 : 2));
	file[12] = (char)(size & 0xff);
	file[13] = (char)(size >> 8);
	file[14] = (char)(size & 0xff);
	file[15] = (char)(size >> 8);
	file[16] = (char)depth;
	file[17] = (char)(depth == 32 ? 8 : 0);
	const auto pixel = [&](int x, int y) {
		QByteArray bytes;
		const int r = (x * 7 + seed * 31) & 0xff, g = (y * 9 + seed * 17) & 0xff, b = ((x ^ y) * 5 + seed) & 0xff, a = (x * y + seed * 3) & 0xff;
		if (grey)
			bytes += (char)((r + g + b) / 3);
		else if (depth == 16)
		{
			const int v = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3) | 0x8000;
			bytes += (char)(v & 0xff);
			bytes += (char)(v >> 8);
		}
		else
		{
			bytes += (char)b;
			bytes += (char)g;
			bytes += (char)r;
			if (depth == 32)
				bytes += (char)a;
		}
		return bytes;
	};
	for (int y = 0; y < size; ++y)
	{
		if (!rle)
		{
			for (int x = 0; x < size; ++x)
				file += pixel(x, y);
			continue;
		}
		// a run of four pixels of the first, then the others raw
		file += (char)(0x80 | 3);
		file += pixel(0, y);
		file += (char)(size - 4 - 1);
		for (int x = 4; x < size; ++x)
			file += pixel(x, y);
	}
	return file;
}

/// A DDS of size x size pixels in DXT1 or DXT5 blocks of a pattern, with mip levels.
QByteArray ddsPicture(int size, bool dxt5, int mips, int seed)
{
	QByteArray file("DDS ");
	quint32 header[31] = {};
	header[0] = 124;
	header[1] = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000;
	header[2] = (quint32)size;
	header[3] = (quint32)size;
	header[4] = (quint32)(size * size / (dxt5 ? 1 : 2));
	header[6] = (quint32)mips;
	header[18] = 32;
	header[19] = 0x4;
	header[20] = dxt5 ? 0x35545844 : 0x31545844;
	header[26] = 0x1000 | 0x400000 | 0x8;
	for (quint32 v : header)
		for (int i = 0; i < 4; ++i)
			file += (char)((v >> (8 * i)) & 0xff);
	int side = size;
	for (int m = 0; m < mips; ++m)
	{
		const int blocks = std::max(1, side / 4);
		for (int i = 0; i < blocks * blocks; ++i)
		{
			const int v = i * 37 + seed * 101 + m * 13;
			if (dxt5)
			{
				file += (char)((v * 3) & 0xff);
				file += (char)((v * 7 + 64) & 0xff);
				for (int k = 0; k < 6; ++k)
					file += (char)((v * (k + 5)) & 0xff);
			}
			const quint16 c0 = (quint16)(v * 2311 + 7), c1 = (quint16)(v * 977 + 3);
			file += (char)(c0 & 0xff);
			file += (char)(c0 >> 8);
			file += (char)(c1 & 0xff);
			file += (char)(c1 >> 8);
			for (int k = 0; k < 4; ++k)
				file += (char)((v * (k + 3) + k * 85) & 0xff);
		}
		side = std::max(1, side / 2);
	}
	return file;
}

/// A PNG of the pattern at a depth (8 grey, 16 grey and alpha, 24, 32), as CBitmap writes it.
QByteArray pngPicture(int size, int depth, int seed)
{
	NLMISC::CBitmap bitmap;
	bitmap.resize(size, size, NLMISC::CBitmap::RGBA);
	NLMISC::CRGBA *pixels = (NLMISC::CRGBA *)&bitmap.getPixels()[0];
	for (int y = 0; y < size; ++y)
		for (int x = 0; x < size; ++x)
			pixels[y * size + x] = NLMISC::CRGBA((uint8)(x * 7 + seed * 31), (uint8)(y * 9 + seed * 17), (uint8)((x ^ y) * 5 + seed), (uint8)(x * y + seed * 3));
	NLMISC::CMemStream stream(false);
	bitmap.writePNG(stream, depth);
	return QByteArray((const char *)stream.buffer(), (int)stream.length());
}

} // namespace

TEST(CUTMtledDocPanoply, theVariantsOfEveryFormatAreThoseOfTheBuild)
{
#ifndef MTLED_PANOPLY_MAKER_EXE
	GTEST_SKIP() << "panoply_maker is not built (it needs squish)";
#else
	MTLEDTEST::CScratchDir scratch("mtled_panoply_formats");
	const QString work = QString::fromStdString(scratch.dir());
	const QString textures = work + "textures", masks = work + "masks";
	// the sources, and a mask of another kind for each (RGB, RGBA, grey; TGA and PNG)
	struct SInput
	{
		const char *Name;
		QByteArray Source;
		const char *Mask;
		QByteArray MaskPicture;
	};
	const int size = 32;
	const SInput inputs[] = {
		{ "s16.tga", tgaPicture(size, 16, false, 1), "s16_user.tga", tgaPicture(size, 24, false, 11) },
		{ "s24.tga", tgaPicture(size, 24, false, 2), "s24_user.tga", tgaPicture(size, 32, false, 12) },
		{ "s32.tga", tgaPicture(size, 32, false, 3), "s32_user.tga", tgaPicture(size, 8, false, 13) },
		{ "s8.tga", tgaPicture(size, 8, false, 4), "s8_user.tga", tgaPicture(size, 8, true, 14) },
		{ "srle.tga", tgaPicture(size, 24, true, 5), "srle_user.tga", pngPicture(size, 8, 15) },
		{ "p8.png", pngPicture(size, 8, 6), "p8_user.png", pngPicture(size, 24, 16) },
		{ "p16.png", pngPicture(size, 16, 7), "p16_user.png", pngPicture(size, 32, 17) },
		{ "p24.png", pngPicture(size, 24, 8), "p24_user.png", tgaPicture(size, 32, true, 18) },
		{ "p32.png", pngPicture(size, 32, 9), "p32_user.png", pngPicture(size, 16, 19) },
		// compressed, with mip levels: the build writes the first level only, at 24 bits for DXT1 and 32 for DXT5; their
		// masks would be compressed pictures too, at which the build stops (below), so these have none
		{ "d1.dds", ddsPicture(size, false, 3, 10), nullptr, QByteArray() },
		{ "d5.dds", ddsPicture(size, true, 2, 30), nullptr, QByteArray() },
	};
	for (const SInput &input : inputs)
	{
		writeFile(textures + "/" + input.Name, input.Source);
		if (input.Mask)
			writeFile(masks + "/" + input.Mask, input.MaskPicture);
	}
	const QByteArray colors = "mask_extensions = { \"user\" };\nbitmap_extensions = { \"tga\", \"png\", \"dds\" };\n"
	                          "user_hues = { 30, 212 };\nuser_lightness = { 0.1, -0.1 };\nuser_saturations = { 0.2, 0.3 };\n"
	                          "user_luminosities = { -10, 5 };\nuser_constrasts = { 10, -5 };\nuser_color_id = { \"U1\", \"U2\" };\n";
	int compared = 0, unreadable = 0;
	for (const char *format : { "tga", "png" })
	{
		const QString out = work + "out_" + format;
		for (const QString &dir : { out + "/map", out + "/hls", out + "/cache" })
			QDir().mkpath(dir);
		const QByteArray config = colors + "output_format = \"" + format + "\";\n";
		QByteArray cfg = "\n// CURRENT PANOPLY CONFIGURATION\n\n";
		cfg += "input_path = \"" + textures.toUtf8() + "\";\nadditionnal_paths = \"" + masks.toUtf8() + "\";\noutput_path = \"" + (out + "/map").toUtf8()
		    + "\";\nhls_info_path = \"" + (out + "/hls").toUtf8() + "\";\ncache_path = \"" + (out + "/cache").toUtf8() + "\";\n\n";
		cfg += config;
		writeFile(out + "/current_panoply.cfg", cfg);
		QProcess maker;
		maker.setWorkingDirectory(out);
		maker.setProcessChannelMode(QProcess::MergedChannels);
		maker.start(QString::fromUtf8(MTLED_PANOPLY_MAKER_EXE), QStringList() << out + "/current_panoply.cfg");
		ASSERT_TRUE(maker.waitForStarted(30000));
		ASSERT_TRUE(maker.waitForFinished(300000));
		ASSERT_EQ(maker.exitCode(), 0) << QString::fromUtf8(maker.readAll().right(3000)).toStdString();

		std::vector<SPanoplyConfigFile> files(1);
		files[0].Name = "c.cfg";
		files[0].Text = config;
		std::shared_ptr<SPanoplyEntry> entry(new SPanoplyEntry());
		QString error;
		ASSERT_TRUE(parsePanoplyConfig(files, entry->Config, error)) << error.toStdString();
		entry->Source = "test";
		entry->TextureFolder = QDir::cleanPath(textures);
		entry->MaskFolder = QDir::cleanPath(masks);
		entry->Usable = true;
		SPanoplySettings settings;
		settings.Entries.push_back(entry);
		CPanoplyListings listings;
		for (const SInput &input : inputs)
		{
			const STexturePanoply texture = texturePanoply(settings, QDir::cleanPath(textures + "/" + input.Name), listings);
			ASSERT_TRUE(texture.covered()) << input.Name;
			ASSERT_EQ(texture.Masks.size(), input.Mask ? 1u : 0u) << input.Name;
			for (const char *color : { "U1", "U2" })
			{
				TPanoplyChoice choice;
				choice["user"] = color;
				SPanoplyVariantJob job;
				ASSERT_TRUE(makePanoplyVariantJob(texture, choice, job, error)) << error.toStdString();
				NLMISC::CBitmap mine;
				const bool mineOk = computePanoplyVariant(job, mine, error);
				// the file the build writes, read as the map process reads it to compress it
				NLMISC::CBitmap theirs;
				bool theirsOk = false;
				NLMISC::CIFile stream;
				if (stream.open((out + "/map/" + job.FileName).toUtf8().constData()))
				{
					try
					{
						theirsOk = theirs.load(stream) != 0 && theirs.getWidth() > 0;
					}
					catch (const std::exception &)
					{
						theirsOk = false;
					}
				}
				EXPECT_EQ(mineOk, theirsOk) << format << " " << input.Name << " " << color << ": " << error.toStdString();
				if (!mineOk || !theirsOk)
				{
					++unreadable;
					continue;
				}
				mine.convertToType(NLMISC::CBitmap::RGBA);
				theirs.convertToType(NLMISC::CBitmap::RGBA);
				ASSERT_EQ(mine.getWidth(), theirs.getWidth()) << format << " " << input.Name;
				ASSERT_EQ(mine.getHeight(), theirs.getHeight()) << format << " " << input.Name;
				int differing = 0;
				for (uint i = 0; i < mine.getPixels().size(); i += 4)
					differing += memcmp(&mine.getPixels()[i], &theirs.getPixels()[i], 4) != 0 ? 1 : 0;
				EXPECT_EQ(differing, 0) << format << " " << input.Name << " " << color;
				++compared;
			}
		}
	}
	std::cout << compared << " variants of 11 sources in two output formats equal to the build's files, " << unreadable << " the build cannot read back" << std::endl;
	EXPECT_GE(compared, 38);

	// a compressed mask: the build stops at it, the editor says so
	{
		const QString stop = work + "stop";
		writeFile(stop + "/textures/c.dds", ddsPicture(size, false, 1, 50));
		writeFile(stop + "/masks/c_user.dds", ddsPicture(size, true, 1, 60));
		for (const QString &dir : { stop + "/map", stop + "/hls", stop + "/cache" })
			QDir().mkpath(dir);
		const QByteArray config = colors + "output_format = \"tga\";\n";
		QByteArray cfg = "\n// CURRENT PANOPLY CONFIGURATION\n\n";
		cfg += "input_path = \"" + (stop + "/textures").toUtf8() + "\";\nadditionnal_paths = \"" + (stop + "/masks").toUtf8() + "\";\noutput_path = \""
		    + (stop + "/map").toUtf8() + "\";\nhls_info_path = \"" + (stop + "/hls").toUtf8() + "\";\ncache_path = \"" + (stop + "/cache").toUtf8() + "\";\n\n";
		cfg += config;
		writeFile(stop + "/current_panoply.cfg", cfg);
		QProcess maker;
		maker.setWorkingDirectory(stop);
		maker.setProcessChannelMode(QProcess::MergedChannels);
		maker.start(QString::fromUtf8(MTLED_PANOPLY_MAKER_EXE), QStringList() << stop + "/current_panoply.cfg");
		ASSERT_TRUE(maker.waitForStarted(30000));
		ASSERT_TRUE(maker.waitForFinished(300000));
		EXPECT_NE(maker.exitCode(), 0);
		EXPECT_FALSE(QFileInfo::exists(stop + "/map/c_U1.tga"));

		std::vector<SPanoplyConfigFile> files(1);
		files[0].Name = "c.cfg";
		files[0].Text = config;
		std::shared_ptr<SPanoplyEntry> entry(new SPanoplyEntry());
		QString error;
		ASSERT_TRUE(parsePanoplyConfig(files, entry->Config, error)) << error.toStdString();
		entry->Source = "test";
		entry->TextureFolder = QDir::cleanPath(stop + "/textures");
		entry->MaskFolder = QDir::cleanPath(stop + "/masks");
		entry->Usable = true;
		SPanoplySettings settings;
		settings.Entries.push_back(entry);
		CPanoplyListings listings;
		const STexturePanoply texture = texturePanoply(settings, QDir::cleanPath(stop + "/textures/c.dds"), listings);
		ASSERT_EQ(texture.Masks.size(), 1u);
		TPanoplyChoice choice;
		choice["user"] = "U1";
		SPanoplyVariantJob job;
		ASSERT_TRUE(makePanoplyVariantJob(texture, choice, job, error)) << error.toStdString();
		NLMISC::CBitmap mine;
		EXPECT_FALSE(computePanoplyVariant(job, mine, error));
		EXPECT_TRUE(error.contains("is a compressed picture, which cannot be read as a mask")) << error.toStdString();
	}
#endif
}

TEST(CUTMtledDocPanoply, theBuildStopsWherePanoplyMakerStops)
{
#ifndef MTLED_PANOPLY_MAKER_EXE
	GTEST_SKIP() << "panoply_maker is not built (it needs squish)";
#else
	MTLEDTEST::CScratchDir scratch("mtled_panoply_stop");
	const QString work = QString::fromStdString(scratch.dir());
	const QString textures = work + "textures", masks = work + "masks";
	const int size = 16;
	// in the order of their names' bytes (Z before a, which no file system's own order gives); then the d4 folder
	writeFile(textures + "/Z.tga", tgaPicture(size, 24, false, 1));
	writeFile(masks + "/Z_user.tga", tgaPicture(size, 24, false, 2));
	writeFile(textures + "/a.tga", tgaPicture(size, 24, false, 3));
	writeFile(masks + "/a_user.tga", tgaPicture(size, 24, false, 4));
	writeFile(textures + "/b.tga", tgaPicture(size, 24, false, 5));
	writeFile(masks + "/b_user.tga", tgaPicture(size * 2, 24, false, 6));
	writeFile(textures + "/c.tga", tgaPicture(size, 24, false, 7));
	writeFile(masks + "/c_user.tga", tgaPicture(size, 24, false, 8));
	writeFile(textures + "/d4/e.tga", tgaPicture(size, 24, false, 9));
	writeFile(textures + "/notes.txt", "x");
	const QByteArray config = "mask_extensions = { \"user\" };\nbitmap_extensions = { \"tga\" };\noutput_format = \"tga\";\n"
	                          "user_hues = { 30 };\nuser_lightness = { 0 };\nuser_saturations = { 0 };\nuser_luminosities = { 0 };\nuser_constrasts = { 0 };\n"
	                          "user_color_id = { \"U1\" };\n";
	std::vector<SPanoplyConfigFile> files(1);
	files[0].Name = "c.cfg";
	files[0].Text = config;
	std::shared_ptr<SPanoplyEntry> entry(new SPanoplyEntry());
	QString error;
	ASSERT_TRUE(parsePanoplyConfig(files, entry->Config, error)) << error.toStdString();
	entry->Source = "test";
	entry->TextureFolder = QDir::cleanPath(textures);
	entry->MaskFolder = QDir::cleanPath(masks);
	entry->Usable = true;

	bool more = false;
	const std::vector<SPanoplyBuildFile> order = panoplyBuildOrder(*entry, more);
	EXPECT_FALSE(more);
	QStringList names;
	for (const SPanoplyBuildFile &file : order)
		names << QFileInfo(file.File).fileName() + (file.DividedBy2 ? " (d4)" : "");
	EXPECT_EQ(names, QStringList() << "Z.tga" << "a.tga" << "b.tga" << "c.tga" << "e.tga (d4)");
	// the mask of b is twice its size: the build stops there, c and e get nothing
	const SPanoplyStop stop = findPanoplyStop(entry, order, (int)order.size());
	EXPECT_EQ(stop.StopAt, 2);
	EXPECT_TRUE(stop.Reason.contains("make the mask the size of the texture")) << stop.Reason.toStdString();
	EXPECT_EQ(stop.UnknownFrom, -1);
	// before b, nothing to tell
	EXPECT_EQ(findPanoplyStop(entry, order, 2).StopAt, -1);

	// what panoply_maker makes of the folder
	const QString out = work + "out";
	for (const QString &dir : { out + "/map", out + "/hls", out + "/cache" })
		QDir().mkpath(dir);
	QByteArray cfg = "\n// CURRENT PANOPLY CONFIGURATION\n\n";
	cfg += "input_path = \"" + textures.toUtf8() + "\";\nadditionnal_paths = \"" + masks.toUtf8() + "\";\noutput_path = \"" + (out + "/map").toUtf8()
	    + "\";\nhls_info_path = \"" + (out + "/hls").toUtf8() + "\";\ncache_path = \"" + (out + "/cache").toUtf8() + "\";\n\n";
	cfg += config;
	writeFile(out + "/current_panoply.cfg", cfg);
	QProcess maker;
	maker.setWorkingDirectory(out);
	maker.setProcessChannelMode(QProcess::MergedChannels);
	maker.start(QString::fromUtf8(MTLED_PANOPLY_MAKER_EXE), QStringList() << out + "/current_panoply.cfg");
	ASSERT_TRUE(maker.waitForStarted(30000));
	ASSERT_TRUE(maker.waitForFinished(300000));
	EXPECT_NE(maker.exitCode(), 0);
	EXPECT_TRUE(QFileInfo::exists(out + "/map/Z_U1.tga"));
	EXPECT_TRUE(QFileInfo::exists(out + "/map/a_U1.tga"));
	EXPECT_FALSE(QFileInfo::exists(out + "/map/b_U1.tga"));
	EXPECT_FALSE(QFileInfo::exists(out + "/map/c_U1.tga"));
	EXPECT_FALSE(QFileInfo::exists(out + "/map/e_U1.tga"));

	// a picture larger than the editor reads: whether the build gets past it cannot be told, the stop after it is
	// found all the same
	QByteArray large(18, '\0');
	large[2] = 2;
	large[12] = (char)(9000 & 0xff);
	large[13] = (char)(9000 >> 8);
	large[14] = 1;
	large[16] = 24;
	writeFile(textures + "/Y.tga", large);
	const std::vector<SPanoplyBuildFile> withLarge = panoplyBuildOrder(*entry, more);
	ASSERT_EQ(QFileInfo(withLarge[0].File).fileName(), QString("Y.tga"));
	const SPanoplyStop unknown = findPanoplyStop(entry, withLarge, (int)withLarge.size());
	EXPECT_EQ(unknown.UnknownFrom, 0);
	EXPECT_TRUE(unknown.UnknownReason.contains("larger than 8192 pixels a side")) << unknown.UnknownReason.toStdString();
	EXPECT_EQ(unknown.StopAt, 3);
#endif
}

TEST(CUTMtledDocPanoply, theRealWorkspace)
{
	const std::string graphicsDir = MTLEDTEST::graphicsDir();
	if (graphicsDir.empty())
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const QString graphics = QDir::cleanPath(QString::fromStdString(graphicsDir));
	const QString root = QFileInfo(graphics).absolutePath();
	if (!QFileInfo(workspaceFolderOfRoot(root)).isDir())
		GTEST_SKIP() << "the project of NEL_GRAPHICS_DIR has no build workspace";
	NLPIPELINE::CAssetPaths paths;
	std::string pathError;
	ASSERT_TRUE(paths.initFromRoot(root.toUtf8().constData(), pathError)) << pathError;
	const SWorkspace workspace = readWorkspace(workspaceFolderOfRoot(root));
	const SPanoplySettings settings = readPanoplySettings(workspace, paths);
	std::cout << settings.Entries.size() << " panoplies, " << settings.usableCount() << " usable, read in " << settings.ReadMs << " ms" << std::endl;
	ASSERT_EQ(settings.Entries.size(), 5u);
	for (const std::shared_ptr<const SPanoplyEntry> &entry : settings.Entries)
	{
		EXPECT_TRUE(entry->Usable) << entry->Source.toStdString() << ": " << entry->Reason.toStdString();
		std::cout << "  " << entry->Source.toStdString() << ": " << entry->TextureFolderWritten.toStdString() << ", " << entry->Config.Masks.size() << " masks" << std::endl;
	}
	// a texture of a fyros armor with a mask of the skin and one of the color
	CPanoplyListings listings;
	const STexturePanoply hand = texturePanoply(settings, graphics + "/stuff/fyros/agents/_textures/actors/fy_hom_armor01_hand_c1.png", listings);
	ASSERT_TRUE(hand.covered()) << hand.Problem.toStdString();
	EXPECT_EQ(hand.Entry->Source, QString("common/characters_maps_hr/directories.py:55"));
	ASSERT_EQ(hand.Masks.size(), 2u);
	EXPECT_EQ(hand.Entry->Config.Masks[hand.Masks[0].Index].MaskExt, std::string("skin"));
	EXPECT_EQ(hand.Entry->Config.Masks[hand.Masks[1].Index].MaskExt, std::string("user"));
	// a texture of the folder without masks is written as it is; one of another folder is no panoply texture
	EXPECT_TRUE(texturePanoply(settings, graphics + "/stuff/tryker/agents/_textures/actors/spec_base.png", listings).covered());
	EXPECT_FALSE(texturePanoply(settings, graphics + "/stuff/fyros/agents/_textures/actors/lead_maps/x.png", listings).covered());
	// where the build of the fyros panoply stops before the armor: the textures before it in its order read
	bool more = false;
	const std::vector<SPanoplyBuildFile> order = panoplyBuildOrder(*hand.Entry, more);
	int until = -1;
	for (size_t i = 0; i < order.size(); ++i)
	{
		if (QFileInfo(order[i].File).fileName() == "fy_hom_armor01_hand_c1.png")
			until = (int)i;
	}
	ASSERT_GE(until, 0);
	const SPanoplyStop stop = findPanoplyStop(hand.Entry, order, until);
	std::cout << order.size() << " textures in the order of the fyros panoply, " << until << " before the armor's hand read in " << stop.Ms << " ms: "
	          << (stop.StopAt < 0 ? std::string("the build goes on") : stop.Reason.toStdString()) << std::endl;
	EXPECT_EQ(stop.StopAt, -1) << stop.Reason.toStdString();
	EXPECT_EQ(stop.UnknownFrom, -1) << stop.UnknownReason.toStdString();
}
