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

#include <gtest/gtest.h>

#include <string>

#include <curl/curl.h>

#include <nel/misc/types_nl.h>
#include <nel/gui/url_parser.h>

using NLGUI::CUrlParser;

class CUTGuiUrlParser : public testing::Test
{
};

// A url without blanks or control characters is the url of its request
TEST_F(CUTGuiUrlParser, requestUrlUnchanged)
{
	EXPECT_EQ("", CUrlParser::escapeForRequest(""));
	EXPECT_EQ("https://example.com/", CUrlParser::escapeForRequest("https://example.com/"));
	EXPECT_EQ("https://user:pass@example.com:8443/a/b.png?x=1&y=%7E#top",
	    CUrlParser::escapeForRequest("https://user:pass@example.com:8443/a/b.png?x=1&y=%7E#top"));
	// the characters a browser would escape and an HTTP library takes as they are
	EXPECT_EQ("https://example.com/a\"<>`{}|^[]b", CUrlParser::escapeForRequest("https://example.com/a\"<>`{}|^[]b"));
}

TEST_F(CUTGuiUrlParser, requestUrlSpace)
{
	EXPECT_EQ("https://example.com/my%20image.png", CUrlParser::escapeForRequest("https://example.com/my image.png"));
	EXPECT_EQ("https://example.com/a?name=two%20words&b=%20c", CUrlParser::escapeForRequest("https://example.com/a?name=two words&b= c"));
	EXPECT_EQ("https://example.com/a%20%20b", CUrlParser::escapeForRequest("https://example.com/a  b"));
}

// What is escaped already stays as it is
TEST_F(CUTGuiUrlParser, requestUrlNotEscapedTwice)
{
	EXPECT_EQ("https://example.com/my%20image%20one.png", CUrlParser::escapeForRequest("https://example.com/my%20image one.png"));
	EXPECT_EQ("https://example.com/100%25%20done", CUrlParser::escapeForRequest("https://example.com/100%25 done"));
	std::string once = CUrlParser::escapeForRequest("https://example.com/a b\001c");
	EXPECT_EQ("https://example.com/a%20b%01c", once);
	EXPECT_EQ(once, CUrlParser::escapeForRequest(once));
}

// The blanks and control characters around a url are dropped
TEST_F(CUTGuiUrlParser, requestUrlEnds)
{
	EXPECT_EQ("https://example.com/a.png", CUrlParser::escapeForRequest("  https://example.com/a.png \r\n"));
	EXPECT_EQ("https://example.com/a.png", CUrlParser::escapeForRequest("\t\001https://example.com/a.png\037"));
	EXPECT_EQ("", CUrlParser::escapeForRequest(" \t\r\n "));
	EXPECT_EQ("a", CUrlParser::escapeForRequest(" a "));
}

// The tabs and line ends of an attribute written over several lines are dropped, wherever they are
TEST_F(CUTGuiUrlParser, requestUrlTabsAndLineEnds)
{
	EXPECT_EQ("https://example.com/a/b.png?x=1", CUrlParser::escapeForRequest("https://example.com/a/\r\n\tb.png?x\n=1"));
	// the space between them stays a character of the url
	EXPECT_EQ("https://example.com/a%20b", CUrlParser::escapeForRequest("https://example.com/a\n \tb"));
}

TEST_F(CUTGuiUrlParser, requestUrlControlCharacters)
{
	EXPECT_EQ("https://example.com/a%01b%1Fc%7Fd", CUrlParser::escapeForRequest("https://example.com/a\001b\037c\177d"));
	EXPECT_EQ("https://example.com/a%0Bb%0Cc", CUrlParser::escapeForRequest("https://example.com/a\013b\014c"));
	// a zero byte inside the string
	std::string zero = "https://example.com/a";
	zero += '\0';
	zero += "b";
	EXPECT_EQ("https://example.com/a%00b", CUrlParser::escapeForRequest(zero));
	// 0x7F at the end is no blank
	EXPECT_EQ("https://example.com/a%7F", CUrlParser::escapeForRequest("https://example.com/a\177"));
}

// The bytes of UTF-8 are sent as they are
TEST_F(CUTGuiUrlParser, requestUrlHighBytes)
{
	EXPECT_EQ("https://example.com/caf\xc3\xa9%20\xe2\x82\xac", CUrlParser::escapeForRequest("https://example.com/caf\xc3\xa9 \xe2\x82\xac"));
	EXPECT_EQ("\x80\xff", CUrlParser::escapeForRequest("\x80\xff"));
}

// Whatever byte a url has in its path or in its query, the HTTP library of the build takes the url of the request
TEST_F(CUTGuiUrlParser, requestUrlTakenByCurl)
{
	CURLU *handle = curl_url();
	ASSERT_TRUE(handle != NULL);

#ifdef CURLU_ALLOW_SPACE
	// a library that has this flag refuses a url with a space when the flag is not given, and a transfer does not give it
	EXPECT_NE(CURLUE_OK, curl_url_set(handle, CURLUPART_URL, "https://example.com/my image.png", 0));
#endif

	for (uint b = 1; b <= 0xFF; ++b)
	{
		// not the characters that end the path or the query, or that start an escape
		if (b == '#' || b == '?' || b == '%')
			continue;

		std::string url = "https://example.com/dir/a";
		url += (char)b;
		url += "b.png?x=1";
		url += (char)b;
		url += "2";
		std::string escaped = CUrlParser::escapeForRequest(url);
		CURLUcode res = curl_url_set(handle, CURLUPART_URL, escaped.c_str(), 0);
		EXPECT_EQ(CURLUE_OK, res) << "byte " << b << ", url of the request '" << escaped << "'";

		// and the host is the one of the url
		if (res == CURLUE_OK)
		{
			char *host = NULL;
			ASSERT_EQ(CURLUE_OK, curl_url_get(handle, CURLUPART_HOST, &host, 0));
			EXPECT_STREQ("example.com", host) << "byte " << b;
			curl_free(host);
		}
	}
	curl_url_cleanup(handle);
}
