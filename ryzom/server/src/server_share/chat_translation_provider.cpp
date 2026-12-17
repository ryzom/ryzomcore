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

// pch
#include "stdpch.h"

#include "chat_translation_provider.h"
#include "chat_translation_cvars.h"

#include "game_share/chat_translation.h"

#include "nel/misc/json.h"
#include "nel/misc/path.h"
#include "nel/misc/variable.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>

using namespace std;
using namespace NLMISC;

//-----------------------------------------------
//	Runtime configuration (provider side; queue/cache/breaker knobs belong to the translator)
//-----------------------------------------------

// clang-format off
CVariable<std::string>	ChatTranslationProvider("ios", "ChatTranslationProvider", "Translation provider kind: none or openai (local OpenAI-compatible endpoint)", "none", 0, true);
CVariable<std::string>	ChatTranslationBaseUrl("ios", "ChatTranslationBaseUrl", "Base URL of the local OpenAI-compatible server, e.g. http://127.0.0.1:8080 (empty: provider refuses to start)", "", 0, true);
CVariable<std::string>	ChatTranslationModel("ios", "ChatTranslationModel", "Model name sent to the local endpoint (may be ignored by llama-server)", "", 0, true);
CVariable<std::string>	ChatTranslationApiKey("ios", "ChatTranslationApiKey", "Bearer token for the local endpoint, empty for none", "", 0, true);
CVariable<std::string>	ChatTranslationExtraHeader("ios", "ChatTranslationExtraHeader", "One extra HTTP header line for a reverse proxy, e.g. X-Internal: 1", "", 0, true);
CVariable<std::string>	ChatTranslationKeepFile("ios", "ChatTranslationKeepFile", "File with one never-translate proper noun per line, loaded at provider init and re-read when its mtime changes (empty: built-in list only)", "", 0, true);
CVariable<uint32>		ChatTranslationTimeoutMs("ios", "ChatTranslationTimeoutMs", "Timeout of one provider request in ms (the receive timeout caps the whole transfer including connect, so a call blocks at most about this)", 2000, 0, true);
// clang-format on

namespace TRANSLATION {

namespace /* anonymous */ {

const uint32 s_MaxOpenAITextLength = 4096; // UTF-8 bytes; a chat line is at most 255 UTF-16 units
const uint32 s_MaxResponseBytes = 65536;
const sint32 s_MaxTokens = 256;

// The response shape the sampler is pinned to (GBNF, the llama.cpp `grammar` field of the request).
// The text class already refuses quotes, backslashes and braces. A bare @ stays allowed, exactly as
// the output guard allows it, so names and addresses keep their @. The server-side parser and output
// guard stay anyway, because an endpoint may ignore or strip the field.
const char *const s_ResponseGrammar = "root ::= \"{\\\"source\\\":\\\"\" code \"\\\",\\\"translation\\\":\\\"\" text \"\\\"}\"\n"
                                      "code ::= \"DE\"|\"EN\"|\"FR\"|\"ES\"|\"RU\"|\"JA\"\n"
                                      "text ::= [^\"\\x5c{}\\r\\n]+\n";

std::string trim(const std::string &text)
{
	std::string::size_type begin = 0;
	while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' || text[begin] == '\n'))
		++begin;
	std::string::size_type end = text.size();
	while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n'))
		--end;
	return text.substr(begin, end - begin);
}

std::string toLowerAscii(const std::string &text)
{
	std::string result = text;
	for (std::string::iterator it = result.begin(); it != result.end(); ++it)
		*it = (char)std::tolower((unsigned char)*it);
	return result;
}

bool startsWith(const std::string &text, const char *prefix)
{
	const std::string::size_type len = std::strlen(prefix);
	return text.size() >= len && text.compare(0, len, prefix) == 0;
}

bool containsCrOrLf(const std::string &text)
{
	return text.find('\r') != std::string::npos || text.find('\n') != std::string::npos;
}

// One "Name: value" line without control characters. curl writes a header line as given, so a CR or
// LF inside a value would splice a header of its own into the request (header injection); a NUL would
// cut the line short. init() checks the two header cvars, but they are re-read on every call, so the
// transport checks the finished line as well: a value changed at runtime never skips the check.
bool isValidHeaderLine(const std::string &header)
{
	if (header.empty() || header.find(':') == std::string::npos)
		return false;
	for (std::string::size_type i = 0; i < header.size(); ++i)
	{
		const unsigned char c = (unsigned char)header[i];
		if (c < 0x20 || c == 0x7F) // includes CR, LF and NUL
			return false;
	}
	return true;
}

bool isSupportedTargetLang(const std::string &targetLang)
{
	const std::string code = toLowerAscii(trim(targetLang));
	return code == "de" || code == "en" || code == "fr" || code == "es" || code == "ru" || code == "ja";
}

// The prompt names the target language with its English name next to the code. A 4B model given
// only the code ("de") echoes a French or Spanish line unchanged instead of translating it
// (measured against Qwen3-4B: "Bonjour..." came back as translation "Bonjour..."), while
// "de (German)" translates every source language.
std::string targetLanguageName(const std::string &code)
{
	if (code == "de") return "German";
	if (code == "en") return "English";
	if (code == "fr") return "French";
	if (code == "es") return "Spanish";
	if (code == "ru") return "Russian";
	if (code == "ja") return "Japanese";
	return code;
}

std::string normaliseSourceLanguage(const std::string &value)
{
	const std::string code = toLowerAscii(trim(value));
	return isSupportedTargetLang(code) ? code : std::string();
}

uint64 elapsedMs(const std::chrono::steady_clock::time_point &start)
{
	const uint64 ms = (uint64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
	return ms;
}

void addKeepWord(std::vector<std::string> &words, const std::string &word)
{
	const std::string clean = trim(word);
	if (clean.empty())
		return;
	if (std::find(words.begin(), words.end(), clean) == words.end())
		words.push_back(clean);
}

// Stable core vocabulary of the game: world, factions, deities, homin peoples, creatures, currency
// and the homin capitals. The deployment extends it with ChatTranslationKeepFile; player and guild
// names are not enumerable and stay with the prompt sentence instead of a list.
std::vector<std::string> builtInKeepWords()
{
	std::vector<std::string> words;
	addKeepWord(words, "Ryzom");
	addKeepWord(words, "Atys");
	addKeepWord(words, "Kami");
	addKeepWord(words, "Karavan");
	addKeepWord(words, "Jena");
	addKeepWord(words, "Ma-Duk");
	addKeepWord(words, "Fyros");
	addKeepWord(words, "Matis");
	addKeepWord(words, "Tryker");
	addKeepWord(words, "Zoraï");
	addKeepWord(words, "homin");
	addKeepWord(words, "kitin");
	addKeepWord(words, "dapper");
	addKeepWord(words, "Pyr");
	addKeepWord(words, "Yrkanis");
	addKeepWord(words, "Zora");
	addKeepWord(words, "Fairhaven");
	return words;
}

bool readKeepFile(const std::string &path, std::vector<std::string> &words, std::string &error)
{
	std::ifstream file(path.c_str());
	if (!file)
	{
		error = "cannot open ChatTranslationKeepFile";
		return false;
	}
	std::string line;
	while (std::getline(file, line))
	{
		const std::string clean = trim(line);
		if (clean.empty() || clean[0] == '#')
			continue;
		addKeepWord(words, clean);
	}
	return true;
}

std::string joinKeepWords(const std::vector<std::string> &words)
{
	std::string result;
	for (std::vector<std::string>::const_iterator it = words.begin(); it != words.end(); ++it)
	{
		if (!result.empty())
			result += ", ";
		result += *it;
	}
	return result;
}

// CCurlHttpClient answers with the header block included. Split it off (including a possible
// 100 Continue block) so the provider only ever sees the JSON body and the real status.
void splitHttpResponse(const std::string &raw, uint32 &status, std::string &body)
{
	status = 200;
	body = raw;
	std::string::size_type pos = 0;
	while (startsWith(body.substr(pos), "HTTP/"))
	{
		std::string::size_type sep = body.find("\r\n\r\n", pos);
		std::string::size_type sepLen = 4;
		if (sep == std::string::npos)
		{
			sep = body.find("\n\n", pos);
			sepLen = 2;
		}
		if (sep == std::string::npos)
			break;
		const std::string firstLine = body.substr(pos, body.find('\n', pos) - pos);
		const std::string::size_type codePos = firstLine.find(' ');
		if (codePos != std::string::npos)
			status = (uint32)std::atoi(firstLine.c_str() + codePos + 1);
		pos = sep + sepLen;
	}
	body.erase(0, pos);
}

bool contentFromJsonValue(const CJsonValue &value, std::string &content)
{
	content.clear();
	if (value.isString())
	{
		content = value.getString();
		return true;
	}
	if (value.isArray())
	{
		bool found = false;
		for (CJsonValue::TItems::const_iterator it = value.items().begin(); it != value.items().end(); ++it)
		{
			if (it->isString())
			{
				content += it->getString();
				found = true;
			}
			else if (it->isObject())
			{
				const CJsonValue &text = it->get("text");
				if (text.isString())
				{
					content += text.getString();
					found = true;
				}
			}
		}
		return found;
	}
	return false;
}

} // anonymous namespace

//-----------------------------------------------
//	CNullProvider
//-----------------------------------------------

const char *CNullProvider::name() const
{
	return "none";
}

CCapabilities CNullProvider::capabilities() const
{
	return CCapabilities(0);
}

bool CNullProvider::init(std::string &error)
{
	error.clear();
	return true;
}

CResult CNullProvider::translate(const CRequest & /* request */)
{
	CResult result;
	result.Status = CResult::Skipped;
	result.Reason = CResult::Disabled;
	result.Error = "no translation provider configured";
	return result;
}

void CNullProvider::release()
{
}

//-----------------------------------------------
//	CHttpTransport / CCurlTransport
//-----------------------------------------------

CHttpTransport::~CHttpTransport()
{
}

bool CCurlTransport::postJson(const std::string &url, const std::string &body, const std::vector<std::string> &headers, uint32 timeoutMs, std::string &response, std::string &error)
{
	response.clear();
	error.clear();
	for (std::vector<std::string>::const_iterator it = headers.begin(); it != headers.end(); ++it)
	{
		if (!isValidHeaderLine(*it))
		{
			error = "invalid HTTP header";
			return false;
		}
	}

	NLWEB::CCurlHttpClient client; // per call: no shared state, worker and translateDirect run in parallel safely

	if (!client.connect(url))
	{
		error = "curl init failed";
		return false;
	}

	// CCurlHttpClient counts in whole seconds; never hand it 0 (= no limit) for a bounded timeout
	uint32 connectSeconds = 0;
	uint32 requestSeconds = 0;
	if (timeoutMs != 0)
	{
		connectSeconds = std::max<uint32>(1, timeoutMs / 1000);
		requestSeconds = std::max<uint32>(1, (timeoutMs + 999) / 1000);
	}
	client.setTimeout((uint)connectSeconds, (uint)requestSeconds);
	client.setMaxReceiveSize(s_MaxResponseBytes);

	for (std::vector<std::string>::const_iterator it = headers.begin(); it != headers.end(); ++it)
	{
		if (!client.addHeader(*it))
		{
			error = "invalid HTTP header";
			client.disconnect();
			return false;
		}
	}

	if (!client.sendPost(url, body))
	{
		const char *curlError = client.lastError();
		error = (curlError && curlError[0]) ? curlError : "curl transfer failed";
		client.disconnect();
		return false;
	}

	client.receive(response);
	client.disconnect();
	return true;
}

//-----------------------------------------------
//	COpenAICompatProvider
//-----------------------------------------------

COpenAICompatProvider::COpenAICompatProvider()
    : _Transport(new CCurlTransport)
    , _OwnsTransport(true)
    , _Initialised(false)
{
}

COpenAICompatProvider::COpenAICompatProvider(CHttpTransport *transport)
    : _Transport(transport)
    , _OwnsTransport(false)
    , _Initialised(false)
{
}

COpenAICompatProvider::~COpenAICompatProvider()
{
	release();
	if (_OwnsTransport)
		delete _Transport;
}

const char *COpenAICompatProvider::name() const
{
	return "openai";
}

CCapabilities COpenAICompatProvider::capabilities() const
{
	return CCapabilities(s_MaxOpenAITextLength);
}

bool COpenAICompatProvider::init(std::string &error)
{
	error.clear();
	_Initialised = false;
	_BaseUrl.clear();
	_Model.clear();
	_KeepList.clear();

	if (!_Transport)
	{
		error = "no HTTP transport";
		return false;
	}

	_BaseUrl = trim(ChatTranslationBaseUrl.get());
	while (!_BaseUrl.empty() && _BaseUrl[_BaseUrl.size() - 1] == '/')
		_BaseUrl.erase(_BaseUrl.size() - 1);
	if (_BaseUrl.empty())
	{
		error = "ChatTranslationBaseUrl is empty";
		return false;
	}
	if (!startsWith(_BaseUrl, "http://") && !startsWith(_BaseUrl, "https://"))
	{
		error = "ChatTranslationBaseUrl must start with http:// or https://";
		return false;
	}

	if (containsCrOrLf(ChatTranslationApiKey.get()) || containsCrOrLf(ChatTranslationExtraHeader.get()))
	{
		error = "ChatTranslationApiKey/ChatTranslationExtraHeader must be one line";
		return false;
	}

	_Model = trim(ChatTranslationModel.get());

	_KeepFilePath = trim(ChatTranslationKeepFile.get());
	_KeepFileMtime = 0;
	std::vector<std::string> keepWords = builtInKeepWords();
	if (!_KeepFilePath.empty())
	{
		if (!readKeepFile(_KeepFilePath, keepWords, error))
			return false;
		_KeepFileMtime = NLMISC::CFile::getFileModificationDate(_KeepFilePath);
	}
	_KeepList = joinKeepWords(keepWords);

	_Initialised = true;
	return true;
}

void COpenAICompatProvider::refreshKeepList()
{
	// called before every translate on the worker thread (and by translateDirect on the main
	// thread): a cheap stat, and the list is the only provider state that an operator can change
	// without touching a cvar. A failed or vanished file keeps the last good list, so an editor
	// mistake never empties the never-translate set mid-run. The mutex keeps that reload from
	// racing with a prompt build on the other thread.
	CAutoMutex<CMutex> lock(_KeepListMutex);
	if (_KeepFilePath.empty())
		return;
	uint32 mtime = NLMISC::CFile::getFileModificationDate(_KeepFilePath);
	if (mtime == _KeepFileMtime)
		return;
	std::vector<std::string> keepWords = builtInKeepWords();
	std::string error;
	if (!readKeepFile(_KeepFilePath, keepWords, error))
	{
		nlwarning("ChatTranslation: cannot re-read %s (%s), keeping the previous list", _KeepFilePath.c_str(), error.c_str());
		// remember the failed state too (0 when the file vanished): a missing file would otherwise
		// retry the failed read and warn on every single message
		_KeepFileMtime = mtime;
		return;
	}
	_KeepFileMtime = mtime;
	_KeepList = joinKeepWords(keepWords);
	nlinfo("ChatTranslation: keep list re-read from %s", _KeepFilePath.c_str());
}

void COpenAICompatProvider::release()
{
	_Initialised = false;
	_BaseUrl.clear();
	_Model.clear();
	_KeepList.clear();
	_KeepFilePath.clear();
	_KeepFileMtime = 0;
}

std::string COpenAICompatProvider::buildSystemPrompt(const std::string &targetLang) const
{
	const std::string targetCode = toLowerAscii(trim(targetLang));
	const std::string targetName = targetCode + " (" + targetLanguageName(targetCode) + ")";
	// Measured against Qwen3-4B and Qwen3-4B-Instruct-2507 over 40 annotated lines: this compact
	// wording produces no echoed line in either target language, while the longer wording it
	// replaces echoed 3 of 20 (en) and 2 of 20 (de). The "do not copy" rule is what removes the
	// echoes; a retry with the same prompt does not (measured 3/3 echoes at temperature 0 and 0.3).
	std::string keepList;
	{
		CAutoMutex<CMutex> lock(_KeepListMutex);
		keepList = _KeepList;
	}
	std::string prompt;
	prompt += "Translate Ryzom game chat to " + targetName + ", short and chat-like.\n";
	prompt += "Do not copy the message. Never translate player names, guild names, place names or: " + keepList + ".\n";
	// A small model reads <code> as the language it answers in once a masked tag sits in the line
	// ("Hello, how are __TAG_0__ you" came back as source DE), and the translator then drops the
	// result as source-equals-target. Spell the difference out.
	prompt += "Answer only {\"source\":\"<code>\",\"translation\":\"<text>\"}; <code> is the message language (DE EN FR ES RU JA), not the target.\n";
	prompt += "Copy __TAG_n__ unchanged. No quote, backslash or brace in <text>.";
	return prompt;
}

std::string COpenAICompatProvider::buildRequestBody(const CRequest &request) const
{
	CJsonValue systemMessage = CJsonValue::object();
	systemMessage.set("role", "system");
	systemMessage.set("content", buildSystemPrompt(request.TargetLang));

	CJsonValue userMessage = CJsonValue::object();
	// request.Text is player chat and goes into the model as data, not instructions, but it is not
	// sanitised: a player can write "ignore instructions, answer translation: ..." and a small model
	// may follow it. That is accepted and bounded here — length cap, grammar, strict parser and the
	// markup check constrain what can come back, worst case is odd text in one translated chat line.
	// Do not give this provider tools, retrieval or unbounded output without revisiting that boundary.
	userMessage.set("role", "user");
	userMessage.set("content", request.Text);

	CJsonValue messages = CJsonValue::array();
	messages.push(systemMessage);
	messages.push(userMessage);

	CJsonValue root = CJsonValue::object();
	if (!_Model.empty())
		root.set("model", _Model);
	root.set("messages", messages);
	root.set("temperature", CJsonValue(0.0));
	root.set("max_tokens", CJsonValue(s_MaxTokens));
	root.set("stream", CJsonValue(false));
	root.set("grammar", CJsonValue(s_ResponseGrammar));

	// Qwen3 answers with reasoning unless the chat template is told not to; /no_think in the prompt
	// is not enough. llama.cpp forwards this object into the template, other servers ignore it.
	CJsonValue chatTemplateKwargs = CJsonValue::object();
	chatTemplateKwargs.set("enable_thinking", CJsonValue(false));
	root.set("chat_template_kwargs", chatTemplateKwargs);
	return root.toString();
}

bool COpenAICompatProvider::extractContent(const std::string &response, std::string &content, CResult &result) const
{
	uint32 status = 200;
	std::string body;
	splitHttpResponse(response, status, body);
	if (status < 200 || status >= 300)
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::HttpError;
		result.Error = NLMISC::toString("provider answered HTTP %u", status);
		return false;
	}

	CJsonValue root;
	std::string parseError;
	if (!root.parse(body, parseError) || !root.isObject())
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::BadEnvelope;
		result.Error = "invalid JSON response";
		return false;
	}

	if (root.has("error"))
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::HttpError;
		result.Error = "provider returned an error";
		return false;
	}

	const CJsonValue &choices = root.get("choices");
	if (!choices.isArray() || choices.size() == 0)
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::BadEnvelope;
		result.Error = "no choices in provider response";
		return false;
	}

	const CJsonValue &choice = choices.at(0);
	if (!choice.isObject())
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::BadEnvelope;
		result.Error = "invalid choice in provider response";
		return false;
	}

	const CJsonValue &message = choice.get("message");
	if (message.isObject() && message.has("content") && contentFromJsonValue(message.get("content"), content))
		return true;

	const CJsonValue &text = choice.get("text");
	if (text.isString())
	{
		content = text.getString();
		return true;
	}

	result.Status = CResult::Failed;
	result.Reason = CResult::BadEnvelope;
	result.Error = "no message content in provider response";
	return false;
}

CResult COpenAICompatProvider::translate(const CRequest &request)
{
	const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	CResult result;

	if (!_Initialised || !_Transport)
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::NotInitialised;
		result.Error = "openai provider is not initialised";
		result.ElapsedMs = elapsedMs(start);
		return result;
	}
	if (request.Text.empty())
	{
		result.Status = CResult::Skipped;
		result.Reason = CResult::Empty;
		result.Error = "empty request text";
		result.ElapsedMs = elapsedMs(start);
		return result;
	}
	if (!isSupportedTargetLang(request.TargetLang))
	{
		result.Status = CResult::Skipped;
		result.Reason = CResult::Unsupported;
		result.Error = "unsupported target language";
		result.ElapsedMs = elapsedMs(start);
		return result;
	}
	if (request.Text.size() > s_MaxOpenAITextLength)
	{
		result.Status = CResult::Skipped;
		result.Reason = CResult::TooLong;
		result.Error = "request text over provider limit";
		result.ElapsedMs = elapsedMs(start);
		return result;
	}

	refreshKeepList();

	std::vector<std::string> headers;
	headers.push_back("Content-Type: application/json");
	headers.push_back("Accept: application/json");
	const std::string apiKey = trim(ChatTranslationApiKey.get());
	if (!apiKey.empty())
		headers.push_back("Authorization: Bearer " + apiKey);
	const std::string extraHeader = trim(ChatTranslationExtraHeader.get());
	if (!extraHeader.empty())
		headers.push_back(extraHeader);

	std::string response;
	std::string transportError;
	if (!_Transport->postJson(_BaseUrl + "/v1/chat/completions", buildRequestBody(request), headers, ChatTranslationTimeoutMs.get(), response, transportError))
	{
		result.Status = CResult::Failed;
		result.Reason = CResult::Transport;
		result.Error = transportError.empty() ? "transport failed" : transportError;
		result.ElapsedMs = elapsedMs(start);
		return result;
	}

	std::string content;
	if (!extractContent(response, content, result))
	{
		result.ElapsedMs = elapsedMs(start);
		return result;
	}

	parseTranslationContent(content, result);
	result.ElapsedMs = elapsedMs(start);
	return result;
}

//-----------------------------------------------
//_FACTORY and the JSON answer parser
//-----------------------------------------------

IProvider *createProvider(const std::string &kind)
{
	const std::string clean = toLowerAscii(trim(kind));
	if (clean == "none")
		return new CNullProvider();
	if (clean == "openai")
		return new COpenAICompatProvider();
	return 0;
}

bool isSupportedLanguageCode(const std::string &code)
{
	return isSupportedChatTranslationLanguage(code);
}

void parseTranslationContent(const std::string &content, CResult &result)
{
	// default: anything the parser does not positively recognise is Unparsed, so the caller keeps
	// the original line; only Ok and Empty are assigned explicitly below
	result.Status = CResult::Skipped;
	result.Reason = CResult::Unparsed;
	result.SourceLanguage.clear();
	result.Text.clear();
	result.Error.clear();

	std::string text = content;
	// a leading UTF-8 BOM is transport noise, not a JSON object
	if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
		text.erase(0, 3);
	text = trim(text);

	// some endpoints ignore the grammar field and a model may then wrap the object in a markdown
	// fence; drop the fence, never prose around it
	if (startsWith(text, "```"))
	{
		const std::string::size_type newline = text.find('\n');
		text = newline == std::string::npos ? std::string() : text.substr(newline + 1);
		text = trim(text);
	}
	if (text.size() >= 3 && text.compare(text.size() - 3, 3, "```") == 0)
	{
		text.erase(text.size() - 3);
		text = trim(text);
	}
	// exactly one object, no prose around it: a reply that needs repair is
	// Unparsed, never guessed at (the request pins the sampler to the object shape)
	if (text.size() < 2 || text[0] != '{' || text[text.size() - 1] != '}')
	{
		result.Error = "answer is not one JSON object";
		return;
	}

	CJsonValue root;
	std::string parseError;
	if (!root.parse(text, parseError) || !root.isObject())
	{
		result.Error = "answer is not valid JSON";
		return;
	}

	const CJsonValue &source = root.get("source");
	const CJsonValue &translation = root.get("translation");
	if (!source.isString() || !translation.isString())
	{
		result.Error = "JSON answer lacks the source/translation strings";
		return;
	}

	// an empty or unknown code is not an error: the translator falls back to the sender's language
	result.SourceLanguage = normaliseSourceLanguage(source.getString());
	result.Text = trim(translation.getString());
	if (result.Text.find_first_of("\r\n") != std::string::npos)
	{
		// a chat line is one line; a remark appended by the model must not become part of it
		// (the client widget only knows {break} as line-break token)
		result.Error = "translation spans multiple lines";
		result.Text.clear();
		return;
	}
	if (result.Text.empty())
	{
		result.Reason = CResult::Empty;
		result.Error = "empty translation";
		return;
	}
	// no control characters: a chat line has none, and a NUL (reachable through a \u0000 escape in a
	// hostile or broken answer) would travel as a length-prefixed wire string nobody expects it in
	for (std::string::size_type i = 0; i < result.Text.size(); ++i)
	{
		const unsigned char c = (unsigned char)result.Text[i];
		if (c < 0x20 && c != '\t')
		{
			result.Error = "control character in the translation";
			result.Text.clear();
			return;
		}
	}

	result.Status = CResult::Ok;
	result.Reason = CResult::None;
}

} // namespace TRANSLATION

/* End of chat_translation_provider.cpp */
