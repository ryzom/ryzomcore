// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#include <atomic>
#include <cstdio>
#include <deque>
#include <string>
#include <thread>

#include <nel/misc/big_file.h>
#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_displayer.h>
#include <nel/misc/path.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

using std::string;

// Commenting out the ifdef since the files are authored on Windows
// and therefore always have a Windows-style newline.
// #ifdef NL_OS_WINDOWS
const string NewLine("\r\n");
// #elif defined(NL_OS_UNIX)
// const string NewLine("\n");
// #else
// #error "Specify the new line format for text file";
// #endif

#ifndef NEL_UNIT_BASE
#define NEL_UNIT_BASE ""
#endif // NEL_UNIT_BASE

// Test suite for bnp and xml pack files
class CUTMiscPackFileTest : public testing::Test
{
protected:
	string _WorkingPath;
	string _OldPath;

	void SetUp() override
	{
		ASSERT_TRUE(NLMISC::INelContext::getInstance().isContextInitialised());
		_OldPath = NLMISC::CPath::getCurrentPath();
		NLMISC::CPath::setCurrentPath(_WorkingPath.c_str());
		string pathAfter = NLMISC::CPath::getCurrentPath();
	}

	void TearDown() override
	{
		NLMISC::CPath::setCurrentPath(_OldPath.c_str());
	}

	void loadFromBnp()
	{
		// lookup for the file
		string filename = NLMISC::CPath::lookup("file1_in_bnp.txt", true, true, false);
		ASSERT_TRUE(filename == "files.bnp@file1_in_bnp.txt");

		// read the first file content
		{
			NLMISC::CIFile file1(filename);
			string content1;
			content1.resize(file1.getFileSize());
			file1.serialBuffer((uint8 *)content1.data(), file1.getFileSize());

			// check the file content
			ASSERT_TRUE(content1 == "The content of the first file");
		}

		// lookup for the 2nd file
		filename = NLMISC::CPath::lookup("file2_in_bnp.txt", true, true, false);
		ASSERT_TRUE(filename == "files.bnp@file2_in_bnp.txt");

		{
			// read the second file content
			NLMISC::CIFile file2(filename);
			string content2;
			content2.resize(file2.getFileSize());
			file2.serialBuffer((uint8 *)content2.data(), file2.getFileSize());

			// check the file content
			ASSERT_TRUE(content2 == "Another content but for the second file");
		}
	}
	void loadFromXmlpack()
	{
		// lookup for the file
		string filename = NLMISC::CPath::lookup("file1_in_xml_pack.xml", true, true, false);
		ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/xml_files.xml_pack@@file1_in_xml_pack.xml");

		// read the first file content
		{
			NLMISC::CIFile file1(filename);
			string content1;
			content1.resize(file1.getFileSize());
			file1.serialBuffer((uint8 *)content1.data(), file1.getFileSize());

			// check the file content
			string refText = "<myxml><withSomethink name=\"foo\"/></myxml>" + NewLine;
			ASSERT_TRUE(content1 == refText);
		}

		// lookup for the 2nd file
		filename = NLMISC::CPath::lookup("file2_in_xml_pack.xml", true, true, false);
		ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/xml_files.xml_pack@@file2_in_xml_pack.xml");

		{
			// read the second file content
			NLMISC::CIFile file2(filename);
			string content2;
			content2.resize(file2.getFileSize());
			file2.serialBuffer((uint8 *)content2.data(), file2.getFileSize());

			// check the file content
			string refText = "<anotherxml><withSomethink name=\"bar\"/></anotherxml>" + NewLine;
			ASSERT_TRUE(content2 == refText);
		}
	}
};

TEST_F(CUTMiscPackFileTest, addBnp)
{
	// add bnp file in the path and access to file inside
	NLMISC::CPath::addSearchBigFile(NEL_UNIT_BASE "ut_misc_files/files.bnp", false, false);
}

TEST_F(CUTMiscPackFileTest, loadFromBnp)
{
	loadFromBnp();
}

TEST_F(CUTMiscPackFileTest, addXmlpack)
{
	// add xml_pack file in the path and access to file inside
	NLMISC::CPath::addSearchXmlpackFile(NEL_UNIT_BASE "ut_misc_files/xml_files/xml_files.xml_pack", false, false);
}

TEST_F(CUTMiscPackFileTest, loadFromXmlpack)
{
	loadFromXmlpack();
}

TEST_F(CUTMiscPackFileTest, compressMemory)
{
	// #ifdef WIN32
	//_CrtCheckMemory();
	// #endif
	NLMISC::CPath::memoryCompress();
	// #ifdef WIN32
	//_CrtCheckMemory();
	// #endif
}

TEST_F(CUTMiscPackFileTest, loadFromBnpCompressed)
{
	// simply recall loadFromBnp
	loadFromBnp();
}

TEST_F(CUTMiscPackFileTest, loadFromXmlpackCompressed)
{
	// simply recall loadFromXmlpack
	loadFromXmlpack();
}

TEST_F(CUTMiscPackFileTest, decompressMemory)
{
	NLMISC::CPath::memoryUncompress();
}

TEST_F(CUTMiscPackFileTest, loadFromBnpUncompressed)
{
	// simply recall loadFromBnp
	loadFromBnp();
}

TEST_F(CUTMiscPackFileTest, loadFromXmlpackUncompressed)
{
	// simply recall loadFromXmlpack
	loadFromXmlpack();
}

TEST_F(CUTMiscPackFileTest, loadXmlpackWithSameName)
{
	// we support xml_pack file in subfolder that have the same name
	// but the 'addSearchPath' or add xml pack must be done
	// at a higher discriminant directory

	//		NLMISC::CPath::addSearchXmlpackFile(NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_1/samename/samename.xml_pack", true, false, NULL);
	//		NLMISC::CPath::addSearchXmlpackFile(NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_2/samename/samename.xml_pack", true, false, NULL);
	NLMISC::CPath::addSearchPath(NEL_UNIT_BASE "ut_misc_files/xml_files", true, false);

	// lookup for the files in first subdirectory
	string filename = NLMISC::CPath::lookup("file1_in_sub_1.xml", true, true, false);
	ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_1/samename/samename.xml_pack@@file1_in_sub_1.xml");
	filename = NLMISC::CPath::lookup("file2_in_sub_1.xml", true, true, false);
	ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_1/samename/samename.xml_pack@@file2_in_sub_1.xml");

	// lookup for the files in the second subdirectory
	filename = NLMISC::CPath::lookup("file1_in_sub_2.xml", true, true, false);
	ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_2/samename/samename.xml_pack@@file1_in_sub_2.xml");
	filename = NLMISC::CPath::lookup("file2_in_sub_2.xml", true, true, false);
	ASSERT_TRUE(filename == NEL_UNIT_BASE "ut_misc_files/xml_files/same_subfolder_2/samename/samename.xml_pack@@file2_in_sub_2.xml");

	// read the file content of the first file in first pack
	filename = NLMISC::CPath::lookup("file1_in_sub_1.xml", true, true, false);

	// check that we can read the file modif date
	uint32 d = NLMISC::CFile::getFileModificationDate(filename);
	ASSERT_TRUE(d != 0);
	{
		NLMISC::CIFile file1(filename);
		string content1;
		content1.resize(file1.getFileSize());
		file1.serialBuffer((uint8 *)content1.data(), file1.getFileSize());

		// check the file content
		string refText = "<myxml><withSomethink name=\"foo\"/></myxml>" + NewLine;
		ASSERT_TRUE(content1 == refText);
	}

	// read the file content of the second file in the second pack
	filename = NLMISC::CPath::lookup("file2_in_sub_2.xml", true, true, false);
	{
		// read the second file content
		NLMISC::CIFile file2(filename);
		string content2;
		content2.resize(file2.getFileSize());
		file2.serialBuffer((uint8 *)content2.data(), file2.getFileSize());

		// check the file content
		string refText = "<anotherxml><withSomethink name=\"bar\"/></anotherxml>" + NewLine;
		ASSERT_TRUE(content2 == refText);
	}
}

namespace {

void writePackTestFile(const string &name, const string &content)
{
	FILE *fp = NLMISC::nlfopen(name, "wb");
	ASSERT_TRUE(fp != NULL) << name;
	if (!content.empty())
		ASSERT_EQ(fwrite(content.data(), 1, content.size(), fp), content.size());
	fclose(fp);
}

string readPackTestFile(const string &name)
{
	string content;
	FILE *fp = NLMISC::nlfopen(name, "rb");
	if (fp == NULL)
		return "<no file " + name + ">";
	char buffer[256];
	size_t read;
	while ((read = fread(buffer, 1, sizeof(buffer), fp)) > 0)
		content.append(buffer, read);
	fclose(fp);
	return content;
}

} // namespace

// A big file with an empty file between two others is made without a warning and unpacked whole: a read or a write
// of the 0 bytes of the empty entry is no error
TEST_F(CUTMiscPackFileTest, bnpWithAnEmptyEntry)
{
	NLMISC::createDebug();
#ifdef NL_OS_WINDOWS
	const uint processId = (uint)GetCurrentProcessId();
#else
	const uint processId = (uint)getpid();
#endif
	const string dir = NLMISC::CPath::getTemporaryDirectory() + NLMISC::toString("nel_ut_bnp_empty_entry_%u/", processId);
	const string outDir = dir + "unpacked/";
	const string bnpName = dir + "with_empty.bnp";
	const char *names[] = { "first.txt", "empty.txt", "last.txt" };
	const char *contents[] = { "the first file", "", "the file after the empty one" };
	// a run that was stopped may have left the files
	for (uint i = 0; i < 3; ++i)
	{
		if (NLMISC::CFile::fileExists(outDir + names[i]))
			NLMISC::CFile::deleteFile(outDir + names[i]);
	}
	if (NLMISC::CFile::fileExists(bnpName))
		NLMISC::CFile::deleteFile(bnpName);
	if (!NLMISC::CFile::isDirectory(outDir))
		NLMISC::CFile::createDirectoryTree(outDir);
	ASSERT_TRUE(NLMISC::CFile::isDirectory(outDir)) << outDir;

	{
		NLMISC::CLightMemDisplayer warnings;
		NLMISC::CLog logger;
		logger.addDisplayer(&warnings);
		NLMISC::CNLWarningOverride override(&logger);

		NLMISC::CBigFile::BNP bnp;
		bnp.BigFileName = bnpName;
		for (uint i = 0; i < 3; ++i)
		{
			writePackTestFile(dir + names[i], contents[i]);
			ASSERT_TRUE(bnp.appendFile(dir + names[i])) << names[i];
		}
		ASSERT_TRUE(bnp.appendHeader());

		const std::deque<string> &warningLines = warnings.lockStrings();
		EXPECT_TRUE(warningLines.empty()) << warningLines.front();
		warnings.unlockStrings();
	}

	bool unpacked = false;
	EXPECT_NO_THROW({ unpacked = NLMISC::CBigFile::unpack(bnpName, outDir); });
	EXPECT_TRUE(unpacked);
	for (uint i = 0; i < 3; ++i)
	{
		EXPECT_TRUE(NLMISC::CFile::fileExists(outDir + names[i])) << names[i];
		EXPECT_EQ(contents[i], readPackTestFile(outDir + names[i])) << names[i];
	}

	for (uint i = 0; i < 3; ++i)
	{
		NLMISC::CFile::deleteFile(dir + names[i]);
		NLMISC::CFile::deleteFile(outDir + names[i]);
	}
	NLMISC::CFile::deleteFile(bnpName);
	NLMISC::CFile::deleteDirectory(outDir);
	NLMISC::CFile::deleteDirectory(dir);
	EXPECT_FALSE(NLMISC::CFile::isExists(dir)) << dir;
}

// A thread opens files of a big file while another thread adds and removes another big file: the map of the big
// files is theirs in turn
TEST_F(CUTMiscPackFileTest, bigFileReadWhileAnotherIsAddedAndRemoved)
{
#ifdef NL_OS_WINDOWS
	const uint processId = (uint)GetCurrentProcessId();
#else
	const uint processId = (uint)getpid();
#endif
	const string dir = NLMISC::CPath::getTemporaryDirectory() + NLMISC::toString("nel_ut_bnp_threads_%u/", processId);
	const string staysName = "nel_ut_stays.bnp";
	const string comesName = "nel_ut_comes_and_goes.bnp";
	const string content = "the content of the file that is read";
	if (!NLMISC::CFile::isDirectory(dir))
		NLMISC::CFile::createDirectoryTree(dir);
	ASSERT_TRUE(NLMISC::CFile::isDirectory(dir)) << dir;
	writePackTestFile(dir + "read.txt", content);
	writePackTestFile(dir + "other.txt", "another file");
	const char *bnpNames[] = { staysName.c_str(), comesName.c_str() };
	const char *fileNames[] = { "read.txt", "other.txt" };
	for (uint i = 0; i < 2; ++i)
	{
		if (NLMISC::CFile::fileExists(dir + bnpNames[i]))
			NLMISC::CFile::deleteFile(dir + bnpNames[i]);
		NLMISC::CBigFile::BNP bnp;
		bnp.BigFileName = dir + bnpNames[i];
		ASSERT_TRUE(bnp.appendFile(dir + fileNames[i]));
		ASSERT_TRUE(bnp.appendHeader());
	}

	NLMISC::CBigFile &bigFile = NLMISC::CBigFile::getInstance();
	const uint32 options = NLMISC::BF_ALWAYS_OPENED | NLMISC::BF_CACHE_FILE_ON_OPEN;
	ASSERT_TRUE(bigFile.add(dir + staysName, options));

	std::atomic<bool> stop(false);
	std::atomic<uint> reads(0);
	std::atomic<uint> badReads(0);
	std::thread reader([&]() {
		while (!stop)
		{
			NLMISC::CIFile file;
			string read;
			if (file.open(staysName + "@read.txt"))
			{
				read.resize(file.getFileSize());
				if (!read.empty())
					file.serialBuffer((uint8 *)&read[0], (uint)read.size());
				file.close();
			}
			if (read != content)
				++badReads;
			++reads;
		}
		// the handles this thread has on the big files
		NLMISC::CBigFile::getInstance().currentThreadFinished();
	});

	uint added = 0;
	for (uint i = 0; i < 300 || reads < 300; ++i)
	{
		if (bigFile.add(dir + comesName, options))
			++added;
		EXPECT_TRUE(bigFile.isBigFileAdded(comesName));
		bigFile.remove(comesName);
		EXPECT_FALSE(bigFile.isBigFileAdded(comesName));
	}
	stop = true;
	reader.join();
	EXPECT_LE(300u, added);
	EXPECT_EQ(0u, badReads);

	bigFile.remove(staysName);
	EXPECT_FALSE(bigFile.isBigFileAdded(staysName));
	for (uint i = 0; i < 2; ++i)
	{
		EXPECT_TRUE(NLMISC::CFile::deleteFile(dir + bnpNames[i]));
		NLMISC::CFile::deleteFile(dir + fileNames[i]);
	}
	NLMISC::CFile::deleteDirectory(dir);
	EXPECT_FALSE(NLMISC::CFile::isExists(dir)) << dir;
}
