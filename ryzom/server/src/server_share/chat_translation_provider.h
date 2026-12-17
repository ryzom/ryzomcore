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

#ifndef RY_CHAT_TRANSLATION_PROVIDER_H
#define RY_CHAT_TRANSLATION_PROVIDER_H

#include "nel/misc/mutex.h"
#include "nel/misc/types_nl.h"
#include "nel/web/http_client_curl.h"

#include <string>
#include <vector>

namespace TRANSLATION {

/// One translation request. The text is the (already masked, see CChatTranslator) chat line in UTF-8.
struct CRequest
{
	std::string Text;
	std::string TargetLang; // lower-case whitelist code, e.g. "de"

	CRequest() { }
	CRequest(const std::string &text, const std::string &targetLang)
	    : Text(text)
	    , TargetLang(targetLang)
	{
	}
};

/// The outcome of one provider call. Guards, cache and queueing stay in CChatTranslator; a provider
/// only turns one request into one model answer. Player text never ends up in Error.
struct CResult
{
	enum TStatus
	{
		Ok,
		Skipped,
		Failed
	};

	enum TReason
	{
		None,
		Disabled, // CNullProvider
		NotInitialised,
		Unsupported, // target language outside the whitelist
		Unparsed, // answer is not one JSON object with both strings, or the source is not a whitelist code
		Empty, // empty request, or an empty translation in the JSON answer
		TooLong, // over capabilities().MaxTextLength
		Transport, // connect/send/receive failed
		HttpError, // non-2xx answer
		BadEnvelope // answer is not the expected chat-completions shape
	};

	TStatus Status;
	TReason Reason;
	std::string SourceLanguage; // lower-case whitelist code from the JSON reply, empty when it named none or an unknown one
	std::string Text; // the translation from the JSON reply, UTF-8
	std::string Error; // plain reason, no message text
	uint64 ElapsedMs;

	CResult()
	    : Status(Failed)
	    , Reason(None)
	    , ElapsedMs(0)
	{
	}
};

/// What a provider can be asked to translate. MaxTextLength is in UTF-8 bytes, not UTF-16 units.
struct CCapabilities
{
	uint32 MaxTextLength; // 0: provider takes nothing (CNullProvider)

	CCapabilities()
	    : MaxTextLength(0)
	{
	}
	explicit CCapabilities(uint32 maxTextLength)
	    : MaxTextLength(maxTextLength)
	{
	}
};

/**
 * A translation backend. translate() blocks and runs on the translator worker thread only; a
 * provider never touches the chat manager, the net layer or shared singletons.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class IProvider
{
public:
	virtual ~IProvider() { }
	virtual const char *name() const = 0;
	virtual CCapabilities capabilities() const = 0;
	virtual bool init(std::string &error) = 0;
	virtual CResult translate(const CRequest &request) = 0; // blocks: worker only
	virtual void release() = 0;
};

/**
 * CNullProvider
 * The provider that does nothing: every request is Skipped/Disabled. The default while the feature is off.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CNullProvider : public IProvider
{
public:
	const char *name() const NL_OVERRIDE;
	CCapabilities capabilities() const NL_OVERRIDE;
	bool init(std::string &error) NL_OVERRIDE;
	CResult translate(const CRequest &request) NL_OVERRIDE;
	void release() NL_OVERRIDE;
};

/**
 * CHttpTransport
 * One JSON POST. Shared by every HTTP provider kind so URL, headers, timeout and the
 * connect/receive cycle exist once; a kind only builds the body and reads its envelope.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CHttpTransport
{
public:
	virtual ~CHttpTransport();
	/// Sends body to url with the given "Name: value" headers; response is the raw answer (headers included
	/// when the transport keeps them). Returns false with a plain error on any transport failure.
	virtual bool postJson(const std::string &url, const std::string &body, const std::vector<std::string> &headers, uint32 timeoutMs, std::string &response, std::string &error) = 0;
};

/**
 * CCurlTransport
 * CHttpTransport on NLWEB::CCurlHttpClient, stateless per call (one client per post) so the worker
 * and translateDirect can use the same provider concurrently. The global NLWEB::CurlHttpClient is
 * never touched.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CCurlTransport : public CHttpTransport
{
public:
	bool postJson(const std::string &url, const std::string &body, const std::vector<std::string> &headers, uint32 timeoutMs, std::string &response, std::string &error) NL_OVERRIDE;
};

/**
 * OpenAI-compatible chat-completions provider: POST {BaseUrl}/v1/chat/completions against a local
 * llama-server, vLLM, Ollama or LM Studio. No other kind exists on purpose: player chat never leaves
 * the machine, so there is no cloud endpoint to configure.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class COpenAICompatProvider : public IProvider
{
public:
	COpenAICompatProvider(); // owns a CCurlTransport
	explicit COpenAICompatProvider(CHttpTransport *transport); // does not own it (tests)
	~COpenAICompatProvider() NL_OVERRIDE;

	const char *name() const NL_OVERRIDE;
	CCapabilities capabilities() const NL_OVERRIDE;
	bool init(std::string &error) NL_OVERRIDE;
	CResult translate(const CRequest &request) NL_OVERRIDE;
	void release() NL_OVERRIDE;

private:
	std::string buildSystemPrompt(const std::string &targetLang) const;
	std::string buildRequestBody(const CRequest &request) const;
	bool extractContent(const std::string &response, std::string &content, CResult &result) const;
	void refreshKeepList(); // re-reads the keep file when its mtime changed; worker thread only

	CHttpTransport *_Transport;
	bool _OwnsTransport;
	bool _Initialised;
	std::string _BaseUrl;
	std::string _Model;
	// The keep list is the one provider state that changes at runtime (refreshKeepList), and the
	// provider is called from the worker while translateDirect reads it on the main thread.
	mutable NLMISC::CMutex _KeepListMutex;
	std::string _KeepList; // ", "-joined never-translate list for the system prompt
	std::string _KeepFilePath; // empty: no file configured, _KeepList stays the built-in words
	uint32 _KeepFileMtime; // 0 when the path is empty or unknown
};

/// kind: "none" | "openai". Unknown kind returns 0 and the caller keeps its current provider.
IProvider *createProvider(const std::string &kind);

/// True when code (trimmed, case-insensitive) is one of the supported chat languages: de en fr es ru ja.
bool isSupportedLanguageCode(const std::string &code);

/// Parses the JSON model answer ({"source":"DE","translation":"..."}) into result: Ok with
/// SourceLanguage/Text, or Skipped with Unparsed/Empty. Anything that is not exactly one object
/// with both string fields is Unparsed; the text is never repaired, quoted or guessed at. An
/// empty or unknown source stays empty, so the translator can apply the sender-language fallback.
void parseTranslationContent(const std::string &content, CResult &result);

} // namespace TRANSLATION

#endif // RY_CHAT_TRANSLATION_PROVIDER_H

/* End of chat_translation_provider.h */
