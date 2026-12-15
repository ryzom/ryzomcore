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

// The chat-translation provider: the JSON answer format of the model, the OpenAI-compatible
// envelope around it, and the factory. No network: the HTTP transport is faked.

#include <gtest/gtest.h>

#include "nel/misc/types_nl.h"
#include "nel/misc/mem_stream.h"
#include "nel/misc/variable.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "server_share/chat_translation_provider.h"
#include "server_share/chat_translation_cvars.h"
#include "chat_translator.h"
#include "chat_client.h"
#include "game_share/chat_translation.h"

using namespace TRANSLATION;

// provider cvars are declared in server_share/chat_translation_cvars.h (included above)
extern NLMISC::CVariable<bool> EnableChatTranslation;
extern NLMISC::CVariable<uint32> ChatTranslationQueueSize;
extern NLMISC::CVariable<uint32> ChatTranslationMaxQueueAgeMs;
extern NLMISC::CVariable<uint32> ChatTranslationCacheSize;
extern NLMISC::CVariable<uint32> ChatTranslationMinLength;
extern NLMISC::CVariable<uint32> ChatTranslationMaxJobsPerSender;
extern NLMISC::CVariable<uint32> ChatTranslationMaxErrors;
extern NLMISC::CVariable<uint32> ChatTranslationCooldownSec;

namespace /* anonymous */ {

class CFakeTransport : public CHttpTransport
{
public:
	CFakeTransport()
	    : Ok(true)
	    , Calls(0)
	{
		Response = R"({"choices":[{"message":{"role":"assistant","content":"{\"source\":\"DE\",\"translation\":\"Como se dice loot en espanol?\"}"}}]})";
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

TEST(ChatTranslationParser, ValidJsonAnswer)
{
	CResult result;
	parseTranslationContent(R"({"source":"DE","translation":"Como se dice loot en espanol?"})", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.Reason, CResult::None);
	EXPECT_EQ(result.SourceLanguage, "de");
	EXPECT_EQ(result.Text, "Como se dice loot en espanol?");
}

TEST(ChatTranslationParser, WhitespaceAndCrlfAroundObject)
{
	CResult result;
	parseTranslationContent("  \r\n{\"source\":\"JA\",\"translation\":\"mixed line\"}\r\n ", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.SourceLanguage, "ja");
	EXPECT_EQ(result.Text, "mixed line");
}

TEST(ChatTranslationParser, LowerCaseSourceIsNormalised)
{
	CResult result;
	parseTranslationContent(R"({"source":"de","translation":"Hola"})", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.SourceLanguage, "de");
	EXPECT_EQ(result.Text, "Hola");
}

TEST(ChatTranslationParser, UnknownSourceStaysEmpty)
{
	// there is no UNKNOWN class any more: an unrecognised code is an absent source, which the
	// translator fills with the sender's login language
	CResult result;
	parseTranslationContent(R"({"source":"UNKNOWN","translation":"lol"})", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_TRUE(result.SourceLanguage.empty());
	EXPECT_EQ(result.Text, "lol");

	parseTranslationContent(R"({"source":"","translation":"Hola"})", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_TRUE(result.SourceLanguage.empty());
}

TEST(ChatTranslationParser, CodeFenceIsStripped)
{
	// an endpoint without grammar support may fence the object; the fence goes, prose does not
	CResult result;
	parseTranslationContent("```json\r\n{\"source\":\"FR\",\"translation\":\"Bonjour\"}\r\n```", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.SourceLanguage, "fr");
	EXPECT_EQ(result.Text, "Bonjour");
}

TEST(ChatTranslationParser, ProseAroundObjectIsUnparsed)
{
	CResult result;
	parseTranslationContent(R"(Sure! Here is the translation: {"source":"DE","translation":"Hola"})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, MissingFieldIsUnparsed)
{
	CResult result;
	parseTranslationContent(R"({"source":"DE"})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);

	parseTranslationContent(R"({"translation":"Hola"})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, NonStringFieldIsUnparsed)
{
	CResult result;
	parseTranslationContent(R"({"source":"DE","translation":5})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, BrokenJsonIsUnparsed)
{
	CResult result;
	parseTranslationContent(R"({"source":"DE","translation":"Hola")", result); // missing brace
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);

	parseTranslationContent("{\"source\":\"DE\",\"translation\":\"Hola\"} done", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
}

TEST(ChatTranslationParser, EscapedQuoteIsKept)
{
	CResult result;
	parseTranslationContent(R"({"source":"DE","translation":"Er sagte \"Hallo\""})", result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.Text, "Er sagte \"Hallo\"");
}

TEST(ChatTranslationParser, MultiLineTranslationIsUnparsed)
{
	// a chat line is one line; a remark the model appended must not become part of it
	// (the client widget only knows {break} as line-break token)
	CResult result;
	parseTranslationContent(R"({"source":"DE","translation":"Hola\nmundo"})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
	EXPECT_TRUE(result.Text.empty());
}

TEST(ChatTranslationParser, EmptyTranslationIsEmpty)
{
	CResult result;
	parseTranslationContent(R"({"source":"FR","translation":"   "})", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Empty);
	EXPECT_EQ(result.SourceLanguage, "fr");
}

TEST(ChatTranslationParser, HostileAnswersAreRefused)
{
	// an endpoint is not trusted: it may be a proxy, a patched model or an attacker on the local
	// network. None of these may crash the worker, and none may smuggle a second line or markup in.
	CResult result;

	// nesting far past the parser's depth limit: refused, not a stack exhaustion
	std::string nested = "{\"source\":\"DE\",\"translation\":";
	nested.append(400, '[');
	nested.append(400, ']');
	nested += "}";
	parseTranslationContent(nested, result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);

	// a NUL reached through an escape would travel as a length-prefixed wire string
	parseTranslationContent("{\"source\":\"DE\",\"translation\":\"a\\u0000b\"}", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);
	EXPECT_TRUE(result.Text.empty());

	// other control characters are no chat line either (an escape for vertical tab here)
	parseTranslationContent("{\"source\":\"DE\",\"translation\":\"a\\u000bb\"}", result);
	EXPECT_EQ(result.Status, CResult::Skipped);
	EXPECT_EQ(result.Reason, CResult::Unparsed);

	// bytes that are not UTF-8 are copied as they are here; the translator's UTF-8 round trip
	// refuses them one layer later, so the client never reads a ucstring built from them
	std::string invalid = "{\"source\":\"DE\",\"translation\":\"a";
	invalid += (char)0xFF;
	invalid += "b\"}";
	parseTranslationContent(invalid, result);
	EXPECT_EQ(result.Status, CResult::Ok);
	EXPECT_EQ(result.Text.size(), 3u);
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
	// the JSON grammar and the JSON instruction reach the server with every request
	EXPECT_NE(transport.Body.find("\"grammar\":"), std::string::npos);
	EXPECT_NE(transport.Body.find("Answer only"), std::string::npos);
	// the anti-echo rule that removed the measured echoes is part of every request
	EXPECT_NE(transport.Body.find("Do not copy the message"), std::string::npos);
	EXPECT_NE(transport.Body.find("\"chat_template_kwargs\":{\"enable_thinking\":false}"), std::string::npos);
	// the built-in v1 vocabulary reaches the prompt (the keep file is empty in this test)
	EXPECT_NE(transport.Body.find("player names, guild names, place names"), std::string::npos);
	EXPECT_NE(transport.Body.find("Ma-Duk"), std::string::npos);
	EXPECT_NE(transport.Body.find("Fairhaven"), std::string::npos);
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

TEST(ChatTranslationProvider, OpenAIInitRefusesHeaderInjection)
{
	// a CR/LF in the extra header would splice a header of its own into the request
	setProviderConfig();
	ChatTranslationExtraHeader.set("X-Internal: 1\r\nX-Evil: 1");

	CFakeTransport transport;
	COpenAICompatProvider provider(&transport);
	std::string error;
	EXPECT_FALSE(provider.init(error));
	EXPECT_FALSE(error.empty());
	EXPECT_EQ(transport.Calls, 0);

	ChatTranslationApiKey.set("token\r\nX-Evil: 1");
	EXPECT_FALSE(provider.init(error));
	EXPECT_EQ(transport.Calls, 0);

	ChatTranslationApiKey.set("");
	ChatTranslationExtraHeader.set("");
}

TEST(ChatTranslationProvider, TransportRefusesHeaderInjection)
{
	// The header cvars are re-read on every call, so a value changed after init() never passes the
	// init-time check: the transport validates the finished line at the boundary. Validation runs
	// before connect, so this test needs no listening socket.
	TRANSLATION::CCurlTransport transport;
	const std::string url = "http://127.0.0.1:1/v1/chat/completions";
	std::string response;
	std::string error;

	std::vector<std::string> headers;
	headers.push_back("X-Inject: 1\r\nX-Evil: 1");
	EXPECT_FALSE(transport.postJson(url, "{}", headers, 100, response, error));
	EXPECT_EQ(error, "invalid HTTP header");

	headers[0] = std::string("X-Nul: a\0b", 10); // a NUL cuts the line short for curl
	EXPECT_FALSE(transport.postJson(url, "{}", headers, 100, response, error));
	EXPECT_EQ(error, "invalid HTTP header");

	headers[0] = "Content-Type application/json"; // not a header line without the colon
	EXPECT_FALSE(transport.postJson(url, "{}", headers, 100, response, error));
	EXPECT_EQ(error, "invalid HTTP header");

	headers[0] = "";
	EXPECT_FALSE(transport.postJson(url, "{}", headers, 100, response, error));
	EXPECT_EQ(error, "invalid HTTP header");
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
	transport.Response = R"({"choices":[{"text":"{\"source\":\"EN\",\"translation\":\"Bonjour\"}"}]})";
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
	transport.Response = R"({"choices":[{"message":{"content":[{"type":"text","text":"{\"source\":\"DE\",\"translation\":\"Hola"},{"type":"text","text":" mundo\"}"}]}}]})";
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

//-----------------------------------------------
//	chatTextHash (game_share): frozen values, so a build host cannot drift the matching key
//-----------------------------------------------

TEST(ChatTranslationHash, FrozenValues)
{
	EXPECT_EQ(chatTextHash(std::string("")), 14695981039346656037ULL);
	EXPECT_EQ(chatTextHash(std::string("Hello, world!")), 4094109891673226228ULL);
	EXPECT_EQ(chatTextHash(std::string("WTS {no_bubble} now")), 5036306800652687051ULL);

	ucstring unicode;
	unicode.fromUtf8("Bonjour le monde");
	EXPECT_EQ(chatTextHash(unicode), 14538794171787802450ULL);
	EXPECT_EQ(chatTextHash(unicode), chatTextHash(std::string("Bonjour le monde")));
}

//-----------------------------------------------
//	Settings validation (untrusted client input)
//-----------------------------------------------

TEST(ChatTranslationSettings, ValidMessageIsNormalised)
{
	CChatTranslationSettingsMsg msg;
	msg.Enabled = true;
	msg.TargetLanguage = "FR";
	msg.OptOut = { "EN", "en", "xx", "d\xc3\xa9", "" }; // dup, unsupported, non-ASCII, empty are dropped

	CChatTranslationSettingsState out;
	std::string error;
	ASSERT_TRUE(validateChatTranslationSettings(msg, "de", out, error)) << error;
	EXPECT_TRUE(out.Enabled);
	EXPECT_EQ(out.TargetLanguage, "fr");
	ASSERT_EQ(out.OptOut.size(), 1u);
	EXPECT_EQ(out.OptOut[0], "en");
}

TEST(ChatTranslationSettings, EmptyTargetKeepsCurrent)
{
	CChatTranslationSettingsMsg msg;
	CChatTranslationSettingsState out;
	std::string error;

	msg.TargetLanguage = "";
	ASSERT_TRUE(validateChatTranslationSettings(msg, "de", out, error));
	EXPECT_EQ(out.TargetLanguage, "de");
}

TEST(ChatTranslationSettings, UnsupportedTargetIsRefused)
{
	// explicit unsupported targets are refused, never silently rewritten to en:
	// the client validates against the same game_share whitelist before sending
	CChatTranslationSettingsMsg msg;
	CChatTranslationSettingsState out;
	std::string error;

	msg.TargetLanguage = "it";
	EXPECT_FALSE(validateChatTranslationSettings(msg, "de", out, error));
	EXPECT_FALSE(error.empty());
}

TEST(ChatTranslationSettings, HostileStringLengthIsBoundedByStream)
{
	// A hand-written client can declare an absurd string length. NeL's bit stream refuses it
	// (length past stream size) before allocating; our handler catches that exception.
	NLMISC::CMemStream out;
	bool enabled = true;
	out.serial(enabled);
	uint32 hugeLength = 0xFFFFFF;
	out.serial(hugeLength);

	NLMISC::CMemStream in(true);
	in.fill(out.buffer(), out.length());

	CChatTranslationSettingsMsg msg;
	EXPECT_THROW(in.serial(msg), NLMISC::Exception);
}

TEST(ChatTranslationSettings, TooManyOrTooLongOptOutRefuses)
{
	CChatTranslationSettingsMsg msg;
	CChatTranslationSettingsState out;
	std::string error;

	msg.OptOut = { "de", "en", "fr", "es", "ru", "ja", "de" };
	EXPECT_FALSE(validateChatTranslationSettings(msg, "en", out, error));

	msg.OptOut = { "english" };
	EXPECT_FALSE(validateChatTranslationSettings(msg, "en", out, error));
}

// Which lines reach a receiver at all. The target language is the player's own, the ignore list adds
// further source languages; nothing is compared against the target.
TEST(ChatTranslationSettings, SkipsLinesInTheOwnOrAnIgnoredLanguage)
{
	const std::vector<std::string> none;

	// a line already in the target language (the player's own) arrives as it was written
	EXPECT_TRUE(chatTranslationSkipsSource("de", "de", none));
	EXPECT_TRUE(chatTranslationSkipsSource("DE", "de", none));

	const std::vector<std::string> optOut = { "en", "fr" };
	// the languages added with /translation ignore stay untranslated as well
	EXPECT_TRUE(chatTranslationSkipsSource("en", "de", optOut));
	EXPECT_TRUE(chatTranslationSkipsSource(" fr\r\n", "de", optOut));
	// every other source is translated into the target
	EXPECT_FALSE(chatTranslationSkipsSource("es", "de", optOut));
	// an unknown source is no skip: the translator's sender-language fallback fills it in
	EXPECT_FALSE(chatTranslationSkipsSource("", "de", optOut));
	EXPECT_FALSE(chatTranslationSkipsSource("xx", "de", optOut));

	// the ignore list names source languages, never the target: a player who lists his own target
	// language still gets every other language translated (the queue used to drop him entirely)
	const std::vector<std::string> ownTarget = { "de" };
	EXPECT_FALSE(chatTranslationSkipsSource("en", "de", ownTarget));
	EXPECT_FALSE(chatTranslationSkipsSource("fr", "de", ownTarget));
}

//-----------------------------------------------
//	Masking and the output guard (translator side)
//-----------------------------------------------

TEST(ChatTranslationMasking, TagsAndUrlsBecomePlaceholders)
{
	std::string masked;
	std::vector<std::string> tags;
	ASSERT_TRUE(maskTranslationTags("WTS {no_bubble} see https://example.com/item now", masked, tags));
	EXPECT_EQ(masked, "WTS __TAG_0__ see __TAG_1__ now");
	ASSERT_EQ(tags.size(), 2u);
	EXPECT_EQ(tags[0], "{no_bubble}");
	EXPECT_EQ(tags[1], "https://example.com/item");
}

TEST(ChatTranslationMasking, PlayerForgedPlaceholderIsMaskedToo)
{
	// a player literal must not reach the model, otherwise restore can splice a real tag where the
	// model moved the forged token
	std::string masked;
	std::vector<std::string> tags;
	ASSERT_TRUE(maskTranslationTags("sell __TAG_0__ {break} cheap", masked, tags));
	EXPECT_EQ(masked, "sell __TAG_0__ __TAG_1__ cheap");
	ASSERT_EQ(tags.size(), 2u);
	EXPECT_EQ(tags[0], "__TAG_0__");
}

TEST(ChatTranslationMasking, RestoreIsCaseAndSpaceTolerant)
{
	const std::vector<std::string> tags = { "{break}", "https://x.y" };
	std::string restored;
	ASSERT_TRUE(restoreTranslationTags("go __tag_1__ __ TAG_0 __ end", tags, restored));
	EXPECT_EQ(restored, "go https://x.y {break} end");
}

TEST(ChatTranslationMasking, LostOrInventedPlaceholderFails)
{
	const std::vector<std::string> tags = { "{break}" };
	std::string restored;
	EXPECT_FALSE(restoreTranslationTags("no placeholder here", tags, restored));
	EXPECT_FALSE(restoreTranslationTags("__TAG_0__ __TAG_1__", tags, restored));
	EXPECT_FALSE(restoreTranslationTags("__TAG_0__ __TAG_0__", tags, restored));
	// an absurd digit run must fail cleanly, not overflow the index parse
	EXPECT_FALSE(restoreTranslationTags("__TAG_999999999999999999999__", tags, restored));
}

TEST(ChatTranslationMasking, OutputGuard)
{
	EXPECT_TRUE(hasForbiddenTranslationMarkup("hello {break}"));
	EXPECT_TRUE(hasForbiddenTranslationMarkup("hello }"));
	EXPECT_TRUE(hasForbiddenTranslationMarkup("@{FF0000}red"));
	EXPECT_FALSE(hasForbiddenTranslationMarkup("mail me at home@example.org"));
	EXPECT_FALSE(hasForbiddenTranslationMarkup("plain text"));
}

//-----------------------------------------------
//	CChatTranslator (queue, cache, fairness, breaker)
//-----------------------------------------------

namespace /* anonymous */ {

std::vector<CTranslationResult> g_Results;

void collectResult(const CTranslationResult &result)
{
	g_Results.push_back(result);
}

/// A provider that always answers the same text, for the placeholder/markup failure paths.
class CStaticProvider : public TRANSLATION::IProvider
{
public:
	std::string AnswerText;
	const char *name() const NL_OVERRIDE { return "static"; }
	TRANSLATION::CCapabilities capabilities() const NL_OVERRIDE { return TRANSLATION::CCapabilities(4096); }
	bool init(std::string &error) NL_OVERRIDE
	{
		error.clear();
		return true;
	}
	TRANSLATION::CResult translate(const TRANSLATION::CRequest &) NL_OVERRIDE
	{
		TRANSLATION::CResult result;
		result.Status = TRANSLATION::CResult::Ok;
		result.Reason = TRANSLATION::CResult::None;
		result.SourceLanguage = "de";
		result.Text = AnswerText;
		return result;
	}
	void release() NL_OVERRIDE { }
};

struct CTranslatorScope
{
	CFakeProvider Fake;

	CTranslatorScope()
	{
		g_Results.clear();
		EnableChatTranslation.set(true);
		ChatTranslationQueueSize.set(64);
		ChatTranslationMaxQueueAgeMs.set(20000);
		ChatTranslationCacheSize.set(1024);
		ChatTranslationMinLength.set(2);
		ChatTranslationMaxJobsPerSender.set(2);
		ChatTranslationMaxErrors.set(5);
		ChatTranslationCooldownSec.set(30);
		CChatTranslator::setResultCallback(&collectResult);
		CChatTranslator::setProviderForTest(&Fake);
		EXPECT_TRUE(CChatTranslator::init());
	}

	~CTranslatorScope()
	{
		CChatTranslator::release();
	}

	bool waitResults(uint32 count)
	{
		for (int i = 0; i < 500; ++i)
		{
			CChatTranslator::update();
			if (g_Results.size() >= count)
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		CChatTranslator::update();
		return g_Results.size() >= count;
	}
};

} // anonymous namespace

TEST(ChatTranslator, BasicTranslationAndCacheHit)
{
	CTranslatorScope scope;
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("alice", "Hallo Welt", "en")));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Ok);
	EXPECT_EQ(g_Results[0].Text, "translated: Hallo Welt");
	EXPECT_EQ(g_Results[0].SourceLanguage, "de");
	EXPECT_EQ(scope.Fake.callCount(), 1u);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("alice", "Hallo Welt", "en")));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(g_Results[1].Status, CTranslationResult::Ok);
	EXPECT_EQ(scope.Fake.callCount(), 1u); // second time from the LRU cache
	EXPECT_GE(CChatTranslator::getStats().CacheHits, 1u);
}

TEST(ChatTranslator, TagsSurviveTheRoundTrip)
{
	CTranslatorScope scope;
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "WTS {no_bubble} now", "fr")));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Ok) << g_Results[0].Error;
	EXPECT_EQ(g_Results[0].Text, "translated: WTS {no_bubble} now");
}

TEST(ChatTranslator, GuardsSkipShortAndDigitLines)
{
	CTranslatorScope scope;
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "x", "en")));
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "12345", "en")));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Guarded);
	EXPECT_EQ(g_Results[1].Reason, CTranslationResult::Guarded);
	EXPECT_EQ(scope.Fake.callCount(), 0u);
}

TEST(ChatTranslator, SameLanguageIsSkipped)
{
	CTranslatorScope scope;
	scope.Fake.setSourceLanguage("en");
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "Hello there", "en")));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::SameLanguage);
}

TEST(ChatTranslator, MissingSourceFallsBackToSenderLanguage)
{
	CTranslatorScope scope;
	scope.Fake.setSourceLanguage(""); // one-line model: reports no source

	CTranslationJob job("bob", "Hallo Welt", "en");
	job.SenderLanguage = "fr";
	ASSERT_TRUE(CChatTranslator::enqueue(job));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Ok);
	EXPECT_EQ(g_Results[0].SourceLanguage, "fr");

	// same masked text, different sender: cache hit, fallback applied per job, no new provider call
	CTranslationJob job2("alice", "Hallo Welt", "en");
	job2.SenderLanguage = "de";
	ASSERT_TRUE(CChatTranslator::enqueue(job2));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(g_Results[1].Status, CTranslationResult::Ok);
	EXPECT_EQ(g_Results[1].SourceLanguage, "de");
	EXPECT_EQ(scope.Fake.callCount(), 1u);
}

TEST(ChatTranslator, FallbackSourceEqualTargetSkips)
{
	CTranslatorScope scope;
	scope.Fake.setSourceLanguage("");

	CTranslationJob job("bob", "Hello there", "en");
	job.SenderLanguage = "en";
	ASSERT_TRUE(CChatTranslator::enqueue(job));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::SameLanguage);
}

TEST(ChatTranslator, DisabledFeatureSkips)
{
	CTranslatorScope scope;
	EnableChatTranslation.set(false);
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "Hallo Welt", "en")));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Disabled);
	EXPECT_EQ(scope.Fake.callCount(), 0u);
}

TEST(ChatTranslator, PerSenderFairnessThrottles)
{
	CTranslatorScope scope;
	scope.Fake.setDelayMs(300);
	ChatTranslationMaxJobsPerSender.set(2);
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("spam", "first line here", "en")));
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("spam", "second line here", "en")));
	EXPECT_FALSE(CChatTranslator::enqueue(CTranslationJob("spam", "third line here", "en")));
	EXPECT_EQ(CChatTranslator::getStats().Throttled, 1u);
	ASSERT_TRUE(scope.waitResults(2));
}

TEST(ChatTranslator, ZeroQueueSizeThrottlesEverything)
{
	CTranslatorScope scope;
	ChatTranslationQueueSize.set(0);
	EXPECT_FALSE(CChatTranslator::enqueue(CTranslationJob("bob", "Hallo Welt", "en")));
	EXPECT_EQ(CChatTranslator::getStats().Throttled, 1u);
}

TEST(ChatTranslator, StaleJobIsDroppedAtDequeue)
{
	CTranslatorScope scope;
	scope.Fake.setDelayMs(250);
	ChatTranslationMaxQueueAgeMs.set(50);
	ChatTranslationMaxJobsPerSender.set(8);
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "first line here", "en")));
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "second line here", "en")));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Ok);
	EXPECT_EQ(g_Results[1].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[1].Reason, CTranslationResult::Stale);
}

TEST(ChatTranslator, BreakerOpensAfterMaxErrors)
{
	CTranslatorScope scope;
	scope.Fake.setFailEvery(1);
	ChatTranslationMaxErrors.set(2);
	ChatTranslationCooldownSec.set(60);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "first failing line", "en")));
	ASSERT_TRUE(scope.waitResults(1));
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Failed);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "second failing line", "en")));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(g_Results[1].Status, CTranslationResult::Failed);
	EXPECT_EQ(CChatTranslator::getStats().BreakerOpens, 1u);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "third line blocked", "en")));
	ASSERT_TRUE(scope.waitResults(3));
	EXPECT_EQ(g_Results[2].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[2].Reason, CTranslationResult::BreakerOpen);
	EXPECT_EQ(scope.Fake.callCount(), 2u); // the third line never reached the provider
}

TEST(ChatTranslator, BreakerProbeFailureReopensImmediately)
{
	CTranslatorScope scope;
	scope.Fake.setFailEvery(1);
	ChatTranslationMaxErrors.set(2);
	ChatTranslationCooldownSec.set(1);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "probe line one", "en")));
	ASSERT_TRUE(scope.waitResults(1));
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "probe line two", "en")));
	ASSERT_TRUE(scope.waitResults(2));
	EXPECT_EQ(CChatTranslator::getStats().BreakerOpens, 1u);

	// still cooling down: no provider call
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "probe line three", "en")));
	ASSERT_TRUE(scope.waitResults(3));
	EXPECT_EQ(g_Results[2].Reason, CTranslationResult::BreakerOpen);
	EXPECT_EQ(scope.Fake.callCount(), 2u);

	// after the cooldown the probe goes through, fails, and reopens at once
	std::this_thread::sleep_for(std::chrono::milliseconds(1100));
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "probe line four", "en")));
	ASSERT_TRUE(scope.waitResults(4));
	EXPECT_EQ(g_Results[3].Status, CTranslationResult::Failed);
	EXPECT_EQ(scope.Fake.callCount(), 3u);
	EXPECT_EQ(CChatTranslator::getStats().BreakerOpens, 2u);

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "probe line five", "en")));
	ASSERT_TRUE(scope.waitResults(5));
	EXPECT_EQ(g_Results[4].Reason, CTranslationResult::BreakerOpen);
	EXPECT_EQ(scope.Fake.callCount(), 3u);
}

TEST(ChatTranslator, LruEvictsLeastRecentlyUsed)
{
	CTranslatorScope scope;
	ChatTranslationCacheSize.set(2);
	ChatTranslationMaxJobsPerSender.set(16);

	const char *texts[5] = { "alpha line", "bravo line", "alpha line", "charlie line", "bravo line" };
	for (uint32 i = 0; i < 5; ++i)
	{
		ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", texts[i], "en")));
		ASSERT_TRUE(scope.waitResults(i + 1));
	}
	// alpha (miss, call 1), bravo (miss, call 2), alpha (hit), charlie (miss, call 3, evicts bravo), bravo (miss, call 4)
	EXPECT_EQ(scope.Fake.callCount(), 4u);
	EXPECT_EQ(CChatTranslator::getStats().CacheHits, 1u);
	EXPECT_EQ(CChatTranslator::getStats().CacheMisses, 4u);
}

TEST(ChatTranslator, LostPlaceholderIsUnparsed)
{
	CStaticProvider *provider = new CStaticProvider();
	provider->AnswerText = "nothing usable";

	g_Results.clear();
	EnableChatTranslation.set(true);
	CChatTranslator::setResultCallback(&collectResult);
	CChatTranslator::setProviderForTest(provider);
	ASSERT_TRUE(CChatTranslator::init());

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "look {no_bubble} here", "en")));
	bool drained = false;
	for (int i = 0; i < 200 && !drained; ++i)
	{
		CChatTranslator::update();
		drained = !g_Results.empty();
		if (!drained)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	ASSERT_TRUE(drained);
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Unparsed);
	CChatTranslator::release();
	delete provider;
}

TEST(ChatTranslator, RuntimeProviderSwap)
{
	// real init path (no test provider): the cvar change alone must swap the provider
	g_Results.clear();
	EnableChatTranslation.set(true);
	ChatTranslationQueueSize.set(64);
	ChatTranslationMaxQueueAgeMs.set(20000);
	ChatTranslationCacheSize.set(1024);
	ChatTranslationMinLength.set(2);
	ChatTranslationMaxJobsPerSender.set(8);
	ChatTranslationMaxErrors.set(5);
	ChatTranslationCooldownSec.set(30);
	ChatTranslationApiKey.set("");
	ChatTranslationExtraHeader.set("");
	ChatTranslationKeepFile.set("");
	ChatTranslationBaseUrl.set("");
	ChatTranslationModel.set("");
	ChatTranslationProvider.set("none");
	CChatTranslator::setResultCallback(&collectResult);
	ASSERT_TRUE(CChatTranslator::init());

	const auto waitFor = [](uint32 count) {
		for (int i = 0; i < 500; ++i)
		{
			CChatTranslator::update();
			if (g_Results.size() >= count)
				return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return false;
	};

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "first line here", "en")));
	ASSERT_TRUE(waitFor(1));
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Disabled);

	// point the cvar at a dead local endpoint and let update() perform the swap
	ChatTranslationBaseUrl.set("http://127.0.0.1:9");
	ChatTranslationModel.set("x");
	ChatTranslationProvider.set("openai");
	CChatTranslator::update();
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "second line here", "en")));
	ASSERT_TRUE(waitFor(2));
	EXPECT_EQ(g_Results[1].Status, CTranslationResult::Failed); // connection refused, not Disabled anymore

	// an unknown kind is refused: the openai provider stays
	ChatTranslationProvider.set("bogus");
	CChatTranslator::update();
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "third line here", "en")));
	ASSERT_TRUE(waitFor(3));
	EXPECT_EQ(g_Results[2].Status, CTranslationResult::Failed);

	// and none stops translation again without a restart
	ChatTranslationProvider.set("none");
	CChatTranslator::update();
	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "fourth line here", "en")));
	ASSERT_TRUE(waitFor(4));
	EXPECT_EQ(g_Results[3].Reason, CTranslationResult::Disabled);

	CChatTranslator::release();
	ChatTranslationProvider.set("none");
	ChatTranslationBaseUrl.set("");
	ChatTranslationModel.set("");
}

TEST(ChatTranslator, MarkupInAnswerIsUnparsed)
{
	CStaticProvider *provider = new CStaticProvider();
	provider->AnswerText = "translated {break} text";

	g_Results.clear();
	EnableChatTranslation.set(true);
	CChatTranslator::setResultCallback(&collectResult);
	CChatTranslator::setProviderForTest(provider);
	ASSERT_TRUE(CChatTranslator::init());

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "Hallo Welt", "en")));
	bool drained = false;
	for (int i = 0; i < 200 && !drained; ++i)
	{
		CChatTranslator::update();
		drained = !g_Results.empty();
		if (!drained)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	ASSERT_TRUE(drained);
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Unparsed);
	CChatTranslator::release();
	delete provider;
}

TEST(ChatTranslator, InvalidUtf8AnswerIsDropped)
{
	// an answer that is not UTF-8 cannot be a ucstring; it is refused before it reaches the wire
	CStaticProvider *provider = new CStaticProvider();
	provider->AnswerText = "Hallo ";
	provider->AnswerText += (char)0xFF;
	provider->AnswerText += " Welt";

	g_Results.clear();
	EnableChatTranslation.set(true);
	CChatTranslator::setResultCallback(&collectResult);
	CChatTranslator::setProviderForTest(provider);
	ASSERT_TRUE(CChatTranslator::init());

	ASSERT_TRUE(CChatTranslator::enqueue(CTranslationJob("bob", "Hallo Welt", "en")));
	bool drained = false;
	for (int i = 0; i < 200 && !drained; ++i)
	{
		CChatTranslator::update();
		drained = !g_Results.empty();
		if (!drained)
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	ASSERT_TRUE(drained);
	EXPECT_EQ(g_Results[0].Status, CTranslationResult::Skipped);
	EXPECT_EQ(g_Results[0].Reason, CTranslationResult::Empty);
	CChatTranslator::release();
	delete provider;
}
