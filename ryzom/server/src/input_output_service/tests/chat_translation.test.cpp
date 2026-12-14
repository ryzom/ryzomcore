// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2026  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful, but
// WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

// The chat-translation provider: the two-line answer format of the model, the OpenAI-compatible
// envelope around it, and the factory. No network: the HTTP transport is faked.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/variable.h"

#include <algorithm>
#include <string>
#include <vector>

#include "server_share/chat_translation_provider.h"

using namespace TRANSLATION;

extern NLMISC::CVariable<std::string> ChatTranslationBaseUrl;
extern NLMISC::CVariable<std::string> ChatTranslationModel;
extern NLMISC::CVariable<std::string> ChatTranslationApiKey;
extern NLMISC::CVariable<std::string> ChatTranslationExtraHeader;
extern NLMISC::CVariable<std::string> ChatTranslationKeepFile;
extern NLMISC::CVariable<uint32> ChatTranslationTimeoutMs;

namespace /* anonymous */ {

class CFakeTransport : public CHttpTransport
{
public:
	CFakeTransport()
	    : Ok(true)
	    , Calls(0)
	{
		Response = R"({"choices":[{"message":{"role":"assistant","content":"DE\nComo se dice loot en espanol?\n"}}]})";
	}

	bool postJson(const std::string &url, const std::string &body, const std::vector<std::string> &headers, uint32 timeoutMs, std::string &response, std::string &error) NL_OVERRIDE
	{
		++Calls;
		Url = url;
		Body = body;
		Headers = headers;
		TimeoutMs = timeoutMs;
		response = Response;
		error = Error;
		return Ok;
	}

	bool Ok;
	std::string Response;
	std::string Error;
	std::string Url;
	std::string Body;
	std::vector<std::string> Headers;
	uint32 TimeoutMs;
	int Calls;
};

void setProviderConfig()
{
	ChatTranslationBaseUrl.set("http://127.0.0.1:1234/");
	ChatTranslationModel.set("test-model");
	ChatTranslationApiKey.set("");
	ChatTranslationExtraHeader.set("");
	ChatTranslationKeepFile.set("");
	ChatTranslationTimeoutMs.set(2000);
}

bool hasHeader(const CFakeTransport &transport, const std::string &header)
{
	return std::find(transport.Headers.begin(), transport.Headers.end(), header) != transport.Headers.end();
}

} // anonymous namespace

TEST(ChatTranslationParser, ValidTwoLineAnswer)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("DE\nComo se dice loot en espanol?", result));
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.Reason, CResult::None);
	EXPECT_EQ(result.SourceLanguage, "de");
	EXPECT_EQ(result.Text, "Como se dice loot en espanol?");
}

TEST(ChatTranslationParser, CrlfAndTrailingNewline)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("JA\r\nmixed line\r\n", result));
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.SourceLanguage, "ja");
	EXPECT_EQ(result.Text, "mixed line");
}

TEST(ChatTranslationParser, UnknownIsUndetected)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("UNKNOWN\nlol", result));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Undetected);
}

TEST(ChatTranslationParser, FillerIsUnparsed)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("Sure! Here is the translation:\nHola", result));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, QuoteIsUnparsed)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("\"Wie geht es?\"", result));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, CodeWithoutTextIsEmpty)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("FR\n", result));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Empty);
	EXPECT_EQ(result.SourceLanguage, "fr");
}

TEST(ChatTranslationParser, LowerCaseCodeIsUnparsed)
{
	CResult result;
	EXPECT_TRUE(parseTranslationContent("de\nHola", result));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationProvider, NullProviderSkips)
{
	IProvider *provider = createProvider("none");
	ASSERT_NE(provider, nullptr);
	EXPECT_EQ(std::string(provider->name()), "none");
	EXPECT_EQ(provider->capabilities().MaxTextLength, 0u);

	std::string error;
	EXPECT_TRUE(provider->init(error));
	CResult result = provider->translate(CRequest("Hallo", "en"));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Disabled);
	provider->release();
	delete provider;
}

TEST(ChatTranslationProvider, UnknownKindReturnsNull)
{
	IProvider *provider = createProvider("definitely-not-a-provider");
	EXPECT_EQ(provider, nullptr);
}

TEST(ChatTranslationProvider, OpenAIInitRefusesEmptyBaseUrl)
{
	setProviderConfig();
	ChatTranslationBaseUrl.set("");

	CFakeTransport transport;
	COpenAICompatProvider provider(&transport);
	std::string error;
	EXPECT_FALSE(provider.init(error));
	EXPECT_FALSE(error.empty());
}

TEST(ChatTranslationProvider, OpenAINormalRoundTrip)
{
	setProviderConfig();
	ChatTranslationApiKey.set("secret");

	CFakeTransport transport;
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;
	EXPECT_EQ(std::string(provider.name()), "openai");
	EXPECT_EQ(provider.capabilities().MaxTextLength, 4096u);

	CResult result = provider.translate(CRequest("Wie sagt man loot auf Spanisch?", "es"));
	EXPECT_EQ(result.Status, CResult::Ok) << result.Error;
	EXPECT_EQ(result.Reason, CResult::None);
	EXPECT_EQ(result.SourceLanguage, "de");
	EXPECT_EQ(result.Text, "Como se dice loot en espanol?");

	EXPECT_EQ(transport.Calls, 1);
	EXPECT_EQ(transport.Url, "http://127.0.0.1:1234/v1/chat/completions");
	EXPECT_EQ(transport.TimeoutMs, 2000u);
	EXPECT_TRUE(hasHeader(transport, "Content-Type: application/json"));
	EXPECT_TRUE(hasHeader(transport, "Authorization: Bearer secret"));
	// the model name, the bounded sampling and the user text (JSON-escaped) reach the server
	EXPECT_NE(transport.Body.find("\"model\":\"test-model\""), std::string::npos);
	EXPECT_NE(transport.Body.find("\"temperature\":0"), std::string::npos);
	EXPECT_NE(transport.Body.find("Wie sagt man loot auf Spanisch?"), std::string::npos);
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIExtraHeaderIsSent)
{
	setProviderConfig();
	ChatTranslationExtraHeader.set("X-Internal: shard");

	CFakeTransport transport;
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;
	provider.translate(CRequest("Hallo", "en"));
	EXPECT_TRUE(hasHeader(transport, "X-Internal: shard"));
	provider.release();
}

TEST(ChatTranslationProvider, OpenAITransportFailureIsFailed)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Ok = false;
	transport.Error = "could not connect";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Hallo", "en"));
	EXPECT_EQ(result.Status, CResult::Failed);
	EXPECT_EQ(result.Reason, CResult::Transport);
	EXPECT_EQ(result.Error, "could not connect");
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIHttpErrorIsFailed)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = "HTTP/1.1 500 Internal Server Error\r\nContent-Type: application/json\r\n\r\n{}";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Hallo", "en"));
	EXPECT_EQ(result.Status, CResult::Failed);
	EXPECT_EQ(result.Reason, CResult::HttpError);
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIHeaderBlockIsStripped)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n" + transport.Response;
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Wie sagt man loot auf Spanisch?", "es"));
	EXPECT_EQ(result.Status, CResult::Ok) << result.Error;
	provider.release();
}

TEST(ChatTranslationProvider, OpenAILegacyTextChoice)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = R"({"choices":[{"text":"EN\nBonjour\n"}]})";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Hallo", "fr"));
	EXPECT_EQ(result.Status, CResult::Ok) << result.Error;
	EXPECT_EQ(result.SourceLanguage, "en");
	EXPECT_EQ(result.Text, "Bonjour");
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIContentParts)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = R"({"choices":[{"message":{"content":[{"type":"text","text":"DE\nHola"},{"type":"text","text":" mundo"}]}}]})";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Wie geht es?", "es"));
	EXPECT_EQ(result.Status, CResult::Ok) << result.Error;
	EXPECT_EQ(result.Text, "Hola mundo");
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIBadEnvelopeIsFailed)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = R"({"not_choices":true})";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Hallo", "en"));
	EXPECT_EQ(result.Status, CResult::Failed);
	EXPECT_EQ(result.Reason, CResult::BadEnvelope);
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIUnparsedModelAnswerIsSkipped)
{
	setProviderConfig();

	CFakeTransport transport;
	transport.Response = R"({"choices":[{"message":{"content":"Of course! DE\nHola"}}]})";
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	// a model that does not follow the format is Skipped/Unparsed, never Failed: it must not feed the breaker
	CResult result = provider.translate(CRequest("Hallo", "es"));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
	provider.release();
}

TEST(ChatTranslationProvider, OpenAIUnsupportedTargetIsSkipped)
{
	setProviderConfig();

	CFakeTransport transport;
	COpenAICompatProvider provider(&transport);
	std::string error;
	ASSERT_TRUE(provider.init(error)) << error;

	CResult result = provider.translate(CRequest("Hallo", "xx"));
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unsupported);
	EXPECT_EQ(transport.Calls, 0);
	provider.release();
}
