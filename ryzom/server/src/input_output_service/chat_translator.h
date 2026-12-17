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

#ifndef RY_CHAT_TRANSLATOR_H
#define RY_CHAT_TRANSLATOR_H

#include "nel/misc/types_nl.h"
#include "nel/misc/entity_id.h"
#include "nel/misc/mutex.h"
#include "nel/misc/variable.h"

#include "game_share/base_types.h"

#include <string>
#include <vector>

#include "server_share/chat_translation_provider.h"

// Translator cvars defined in chat_translator.cpp (declared here for the IOS files that read them)
extern NLMISC::CVariable<bool> EnableChatTranslation;
extern NLMISC::CVariable<uint32> ChatTranslationMaxTargetLangs;

/// One unit of translation work for CChatTranslator. Text is the original line in UTF-8 (unmasked;
/// masking, cache and guards happen inside the translator). SenderKey is the fairness identity
/// (the sender entity id as text); it never reaches the provider or the logs.
struct CTranslationJob
{
	std::string SenderKey;
	std::string Text;
	std::string TargetLang; // lower-case whitelist code
	std::string SenderLanguage; // sender's login language code; fallback source when the model reports none

	// Matching and delivery context, filled by the chat hooks: the result carries them back
	// unchanged so the client can attach the translation to its displayed line by hash.
	TDataSetIndex CompressedIndex;
	uint8 ChatMode;
	NLMISC::CEntityId DynChatChanID;
	uint64 TextHash;
	std::vector<TDataSetRow> Receivers; // snapshot taken at enqueue time, one job per target language

	CTranslationJob()
	    : CompressedIndex(INVALID_DATASET_INDEX)
	    , ChatMode(0)
	    , DynChatChanID(NLMISC::CEntityId::Unknown)
	    , TextHash(0)
	{
	}
	CTranslationJob(const std::string &senderKey, const std::string &text, const std::string &targetLang)
	    : SenderKey(senderKey)
	    , Text(text)
	    , TargetLang(targetLang)
	    , CompressedIndex(INVALID_DATASET_INDEX)
	    , ChatMode(0)
	    , DynChatChanID(NLMISC::CEntityId::Unknown)
	    , TextHash(0)
	{
	}
};

/// The outcome of one job, delivered on the main thread by CChatTranslator::update().
/// Text is the finished line (tags restored); it is only set when Status is Ok.
/// Player text can be in Text, never in Error.
struct CTranslationResult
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
		Disabled, // feature off, or no provider
		Guarded, // too short, digits/punctuation only, markup only, forgery shape
		Throttled, // per-sender fairness cap, or queue full (counted at enqueue, no result emitted)
		Stale, // waited in the queue past ChatTranslationMaxQueueAgeMs
		BreakerOpen, // circuit breaker is cooling down
		Unsupported, // target language outside the whitelist
		Unparsed, // not one JSON object with both strings, lost/invented placeholder, forbidden markup
		Empty, // empty translation, or failed UTF-8 round trip
		TooLong, // over the provider limit, or over 255 UTF-16 units after translation
		SameLanguage, // model source equals the target, or the answer echoes the original
		ProviderFailed // provider transport/HTTP/envelope failure (feeds the breaker)
	};

	TStatus Status;
	TReason Reason;
	std::string SenderKey;
	std::string TargetLang;
	std::string SourceLanguage; // lower-case whitelist code the model named
	std::string Text; // restored translation, UTF-8 (Ok only)
	std::string Error; // plain reason, no message text
	uint64 ElapsedMs;

	// carried back from the job for the delivery callback (see CTranslationJob)
	TDataSetIndex CompressedIndex;
	uint8 ChatMode;
	NLMISC::CEntityId DynChatChanID;
	uint64 TextHash;
	std::vector<TDataSetRow> Receivers;

	CTranslationResult()
	    : Status(Failed)
	    , Reason(None)
	    , ElapsedMs(0)
	    , CompressedIndex(INVALID_DATASET_INDEX)
	    , ChatMode(0)
	    , DynChatChanID(NLMISC::CEntityId::Unknown)
	    , TextHash(0)
	{
	}
};

/// Counters for one translator run. Reason counters count results; Throttled is counted at enqueue
/// (a throttled job never becomes a result). Only Failed feeds the breaker.
struct CChatTranslatorStats
{
	uint32 EnqueuedJobs; // accepted by enqueue()
	uint32 CompletedJobs; // processed by the worker (result queued)
	uint32 CacheHits;
	uint32 CacheMisses;
	uint32 ProviderCalls;
	uint32 ProviderFailures;
	uint32 BreakerOpens;
	uint32 Disabled;
	uint32 Guarded;
	uint32 Throttled;
	uint32 Stale;
	uint32 BreakerOpen;
	uint32 Unsupported;
	uint32 Unparsed;
	uint32 Empty;
	uint32 TooLong;
	uint32 SameLanguage;
	uint32 Failed;

	CChatTranslatorStats()
	    : EnqueuedJobs(0)
	    , CompletedJobs(0)
	    , CacheHits(0)
	    , CacheMisses(0)
	    , ProviderCalls(0)
	    , ProviderFailures(0)
	    , BreakerOpens(0)
	    , Disabled(0)
	    , Guarded(0)
	    , Throttled(0)
	    , Stale(0)
	    , BreakerOpen(0)
	    , Unsupported(0)
	    , Unparsed(0)
	    , Empty(0)
	    , TooLong(0)
	    , SameLanguage(0)
	    , Failed(0)
	{
	}
};

/// Replaces every `{...}` token and every http(s) URL by `__TAG_n__` and keeps the matches in tags.
/// This is all the markup that can survive filterClientInput: colour codes and a leading `&` are
/// already rewritten to `.` there, and core4 chat has no item-link form.
bool maskTranslationTags(const std::string &text, std::string &masked, std::vector<std::string> &tags);

/// Puts the tags back into a masked translation. Placeholders are recognised case-insensitively and
/// with optional whitespace (`__ tag_0 __` counts), but every index must appear exactly once:
/// a lost or invented placeholder fails (the caller then reports Unparsed).
bool restoreTranslationTags(const std::string &maskedTranslation, const std::vector<std::string> &tags, std::string &restored);

/// The output guard: a masked translation must not carry `{`, `}` or the colour opener `@{`.
/// A bare `@` (names, addresses) is fine.
bool hasForbiddenTranslationMarkup(const std::string &maskedTranslation);

/**
 * CFakeProvider
 * Deterministic provider for tests: configurable delay and failure cadence, no network.
 * Thread-safe counter/configuration; the configured delay itself runs outside the lock.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CFakeProvider : public TRANSLATION::IProvider
{
public:
	CFakeProvider();

	void setDelayMs(uint32 delayMs);
	void setFailEvery(uint32 calls); // 0: never fail; otherwise every n-th call fails
	void setSourceLanguage(const std::string &code); // lower-case, default "de"
	void setTransformPrefix(const std::string &prefix); // default "translated: "

	uint32 callCount() const;

	const char *name() const NL_OVERRIDE;
	TRANSLATION::CCapabilities capabilities() const NL_OVERRIDE;
	bool init(std::string &error) NL_OVERRIDE;
	TRANSLATION::CResult translate(const TRANSLATION::CRequest &request) NL_OVERRIDE;
	void release() NL_OVERRIDE;

private:
	uint32 _DelayMs;
	uint32 _FailEvery;
	uint32 _Calls;
	mutable NLMISC::CMutex _Mutex; // counter only; the delay itself runs unlocked
	std::string _SourceLanguage;
	std::string _Prefix;
};

/**
 * Static translator manager: bounded queue, one worker thread (NLMISC::IRunnable), LRU cache on the
 * masked text, circuit breaker, queue-age limit and per-sender fairness. enqueue() is called from the
 * main thread (Step 7 hooks), the worker blocks in the provider, update() drains results on the main
 * thread. Nothing here touches the chat manager; delivery is the caller's callback.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CChatTranslator
{
public:
	typedef void (*TResultCallback)(const CTranslationResult &result);

	static bool init();
	static void release();
	static void update(); // drains finished results into the callback

	static bool enqueue(const CTranslationJob &job); // false = throttled (counter only, no result)
	/// Calls the provider directly (no queue, cache or breaker) on the caller's thread and blocks up
	/// to the provider timeout. A provider turns one request into one answer and keeps no shared
	/// state, so this may run next to the worker call. For the translateTest admin command only.
	static TRANSLATION::CResult translateDirect(const TRANSLATION::CRequest &request);
	static void setResultCallback(TResultCallback callback);
	static void setProviderForTest(TRANSLATION::IProvider *provider); // not owned by the translator; call before init()
	static CChatTranslatorStats getStats();

private:
	CChatTranslator() { }
};

#endif // RY_CHAT_TRANSLATOR_H

/* End of chat_translator.h */
