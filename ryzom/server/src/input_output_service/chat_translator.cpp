// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2026  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

// pch
#include "stdpch.h"

#include "chat_translator.h"
#include "chat_client.h"
#include "server_share/chat_translation_cvars.h"

#include "nel/misc/thread.h"
#include "nel/misc/ucstring.h"
#include "nel/misc/variable.h"

#include "game_share/chat_group.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <memory>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <list>
#include <map>
#include <regex>
#include <utility>

using namespace std;
using namespace NLMISC;

//-----------------------------------------------
//	Runtime configuration (translator side; provider knobs live in chat_translation_provider.cpp)
//-----------------------------------------------

// clang-format off
CVariable<bool>		EnableChatTranslation("ios", "EnableChatTranslation", "Enable chat translation (default off: no behaviour change)", false, 0, true);
CVariable<uint32>	ChatTranslationQueueSize("ios", "ChatTranslationQueueSize", "Bounded translator queue size in jobs", 64, 0, true);
CVariable<uint32>	ChatTranslationMaxQueueAgeMs("ios", "ChatTranslationMaxQueueAgeMs", "A job older than this (ms) is dropped as Stale at dequeue", 20000, 0, true);
CVariable<uint32>	ChatTranslationCacheSize("ios", "ChatTranslationCacheSize", "LRU cache entries keyed on (masked text, target language), 0 disables", 1024, 0, true);
CVariable<uint32>	ChatTranslationMinLength("ios", "ChatTranslationMinLength", "Shorter lines are not translated (bytes of the trimmed UTF-8 line)", 2, 0, true);
CVariable<uint32>	ChatTranslationMaxJobsPerSender("ios", "ChatTranslationMaxJobsPerSender", "Max queued or running jobs per sender, 0 is no limit", 2, 0, true);
CVariable<uint32>	ChatTranslationMaxErrors("ios", "ChatTranslationMaxErrors", "Consecutive provider failures that open the breaker, 0 disables the breaker", 5, 0, true);
CVariable<uint32>	ChatTranslationCooldownSec("ios", "ChatTranslationCooldownSec", "Breaker cooldown in seconds before the next probe", 30, 0, true);
CVariable<uint32>	ChatTranslationMaxTargetLangs("ios", "ChatTranslationMaxTargetLangs", "Max distinct target languages translated for one line (most receivers win), 0 is no limit", 4, 0, true);
// clang-format on

// defined in server_share/chat_translation_provider.cpp
// provider cvars are declared in server_share/chat_translation_cvars.h (included above)

namespace /* anonymous */ {

uint64 nowMs()
{
	return (uint64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string trimText(const std::string &text)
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

bool isSupportedTargetLang(const std::string &targetLang)
{
	return isSupportedChatTranslationLanguage(targetLang);
}

std::string normaliseTargetLang(const std::string &targetLang)
{
	return toLowerAscii(trimText(targetLang));
}

bool hasLetter(const std::string &text)
{
	for (std::string::const_iterator it = text.begin(); it != text.end(); ++it)
	{
		const unsigned char c = (unsigned char)*it;
		if (c >= 128 || std::isalpha(c))
			return true;
	}
	return false;
}

bool isForgeryShape(const std::string &text)
{
	bool colonInFirstTwo = false;
	for (std::string::size_type i = 0; i < text.size() && i < 2; ++i)
	{
		if (text[i] == ':')
			colonInFirstTwo = true;
	}
	return colonInFirstTwo && (text.find('{') != std::string::npos || text.find('}') != std::string::npos);
}

bool isOnlyPlaceholders(const std::string &masked, const std::vector<std::string> &tags)
{
	std::string rest = masked;
	for (std::vector<std::string>::size_type i = 0; i < tags.size(); ++i)
	{
		const std::string placeholder = "__TAG_" + std::to_string((unsigned long long)i) + "__";
		const std::string::size_type pos = rest.find(placeholder);
		if (pos != std::string::npos)
			rest.erase(pos, placeholder.size());
	}
	return trimText(rest).empty();
}

CTranslationResult::TReason mapProviderReason(TRANSLATION::CResult::TReason reason)
{
	switch (reason)
	{
	case TRANSLATION::CResult::Unparsed: return CTranslationResult::Unparsed;
	case TRANSLATION::CResult::Empty: return CTranslationResult::Empty;
	case TRANSLATION::CResult::TooLong: return CTranslationResult::TooLong;
	case TRANSLATION::CResult::Unsupported: return CTranslationResult::Unsupported;
	case TRANSLATION::CResult::Disabled: return CTranslationResult::Disabled;
	default: return CTranslationResult::Unparsed;
	}
}

//-----------------------------------------------
//	Translator state (statics in this file, like the other IOS managers)
//-----------------------------------------------

struct CQueueEntry
{
	CTranslationJob Job;
	uint64 EnqueueMs;
};

std::shared_ptr<TRANSLATION::IProvider> _Provider; // copies keep a swapped-out provider alive until its last call ends
TRANSLATION::IProvider *_TestProvider = 0;
bool _TestProviderSet = false;
bool _ProviderFromTest = false; // a test provider stays owned by the test
bool _Initialised = false;
std::atomic<bool> _StopWorker { false }; // written by release() on the main thread, read by the worker loop
IThread *_WorkerThread = 0;
CChatTranslator::TResultCallback _ResultCallback = 0;

CMutex _Mutex;
CMutex _ProviderMutex; // guards only the _Provider shared_ptr assignment/copy, never held across translate()

// The current provider as a shared copy: callers use it without holding _ProviderMutex, so a swap
// on the main thread never waits for a running provider call (up to the provider timeout).
std::shared_ptr<TRANSLATION::IProvider> currentProvider()
{
	CAutoMutex<CMutex> lock(_ProviderMutex);
	return _Provider;
}
std::deque<CQueueEntry> _Queue;
std::deque<CTranslationResult> _Results;
std::map<std::string, uint32> _InFlightBySender;
CChatTranslatorStats _Stats;

// LRU cache and breaker are worker-thread state only (Step 4's direct calls included: they run on the
// caller's thread through the same processJob(), which is why the tests keep it single-threaded there).
struct CCacheEntry
{
	TRANSLATION::CResult::TStatus ProviderStatus;
	CTranslationResult::TReason Reason; // for a cached Skipped
	std::string SourceLanguage;
	std::string MaskedText; // masked translation for a cached Ok
};

typedef std::pair<std::string, std::string> CCacheKey; // (target language, masked text)
std::list<CCacheKey> _CacheOrder; // front: most recently used
std::map<CCacheKey, std::pair<CCacheEntry, std::list<CCacheKey>::iterator>> _Cache;

uint32 _ConsecutiveFailures = 0;
uint64 _BreakerOpenUntilMs = 0;

// provider configuration snapshot for the runtime swap (main thread, see update())
std::string _ProviderKindSnapshot;
std::string _ProviderBaseUrlSnapshot;
std::string _ProviderModelSnapshot;
std::string _ProviderKeepFileSnapshot;
bool _ProviderResetPending = false; // set at swap, consumed by the worker (cache + breaker are worker state)

void countReasonLocked(CTranslationResult::TReason reason)
{
	switch (reason)
	{
	case CTranslationResult::Disabled: ++_Stats.Disabled; break;
	case CTranslationResult::Guarded: ++_Stats.Guarded; break;
	case CTranslationResult::Throttled: ++_Stats.Throttled; break;
	case CTranslationResult::Stale: ++_Stats.Stale; break;
	case CTranslationResult::BreakerOpen: ++_Stats.BreakerOpen; break;
	case CTranslationResult::Unsupported: ++_Stats.Unsupported; break;
	case CTranslationResult::Unparsed: ++_Stats.Unparsed; break;
	case CTranslationResult::Empty: ++_Stats.Empty; break;
	case CTranslationResult::TooLong: ++_Stats.TooLong; break;
	case CTranslationResult::SameLanguage: ++_Stats.SameLanguage; break;
	case CTranslationResult::ProviderFailed: ++_Stats.Failed; break;
	case CTranslationResult::None: break;
	}
}

void incStat(uint32 &counter)
{
	CAutoMutex<CMutex> lock(_Mutex);
	++counter;
}

void cacheStore(const CCacheKey &key, const CCacheEntry &entry)
{
	const uint32 cacheSize = ChatTranslationCacheSize.get();
	if (cacheSize == 0)
		return;
	std::map<CCacheKey, std::pair<CCacheEntry, std::list<CCacheKey>::iterator>>::iterator it = _Cache.find(key);
	if (it != _Cache.end())
	{
		it->second.first = entry;
		_CacheOrder.splice(_CacheOrder.begin(), _CacheOrder, it->second.second);
		return;
	}
	_CacheOrder.push_front(key);
	_Cache[key] = std::make_pair(entry, _CacheOrder.begin());
	while (_Cache.size() > cacheSize)
	{
		const CCacheKey &victim = _CacheOrder.back();
		_Cache.erase(victim);
		_CacheOrder.pop_back();
	}
}

CTranslationResult processJob(const CTranslationJob &job, uint64 enqueueMs)
{
	const uint64 startMs = nowMs();
	CTranslationResult result;
	result.SenderKey = job.SenderKey;
	result.TargetLang = job.TargetLang;
	result.CompressedIndex = job.CompressedIndex;
	result.ChatMode = job.ChatMode;
	result.DynChatChanID = job.DynChatChanID;
	result.TextHash = job.TextHash;
	result.Receivers = job.Receivers;

	const std::string target = normaliseTargetLang(job.TargetLang);
	const std::string trimmed = trimText(job.Text);

	// queue age first: a late line is worthless, whoever would translate it
	const uint32 maxQueueAgeMs = ChatTranslationMaxQueueAgeMs.get();
	if (maxQueueAgeMs != 0 && enqueueMs != 0 && nowMs() > enqueueMs && nowMs() - enqueueMs > maxQueueAgeMs)
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Stale;
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}
	// own a copy of the current provider for the rest of this job: a swap on the main thread can
	// replace _Provider at any time without waiting for this call to finish (or freeing it under us)
	std::shared_ptr<TRANSLATION::IProvider> provider = currentProvider();
	if (!EnableChatTranslation.get() || !provider || dynamic_cast<TRANSLATION::CNullProvider *>(provider.get()))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Disabled;
		result.Error = "chat translation is not enabled";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}
	if (!isSupportedTargetLang(job.TargetLang))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Unsupported;
		result.Error = "unsupported target language";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}

	const TRANSLATION::CCapabilities capabilities = provider->capabilities();
	if (capabilities.MaxTextLength != 0 && job.Text.size() > capabilities.MaxTextLength)
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::TooLong;
		result.Error = "line over provider limit";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}
	if (trimmed.size() < ChatTranslationMinLength.get() || !hasLetter(trimmed) || isForgeryShape(job.Text))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Guarded;
		result.Error = "line is guarded";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}

	std::string masked;
	std::vector<std::string> tags;
	if (!maskTranslationTags(job.Text, masked, tags) || isOnlyPlaceholders(masked, tags))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Guarded;
		result.Error = "line is markup only";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}

	// a provider swap since the last job: drop cache and breaker state from the old provider
	{
		bool resetPending = false;
		{
			CAutoMutex<CMutex> lock(_Mutex);
			resetPending = _ProviderResetPending;
			_ProviderResetPending = false;
		}
		if (resetPending)
		{
			_Cache.clear();
			_CacheOrder.clear();
			_ConsecutiveFailures = 0;
			_BreakerOpenUntilMs = 0;
		}
	}

	const CCacheKey cacheKey = std::make_pair(target, masked);
	std::string maskedTranslation;
	std::string sourceLanguage;
	bool haveTemplate = false;

	std::map<CCacheKey, std::pair<CCacheEntry, std::list<CCacheKey>::iterator>>::iterator cacheIt = _Cache.find(cacheKey);
	if (cacheIt != _Cache.end() && ChatTranslationCacheSize.get() != 0)
	{
		incStat(_Stats.CacheHits);
		_CacheOrder.splice(_CacheOrder.begin(), _CacheOrder, cacheIt->second.second);
		const CCacheEntry &entry = cacheIt->second.first;
		if (entry.ProviderStatus == TRANSLATION::CResult::Skipped)
		{
			result.Status = CTranslationResult::Skipped;
			result.Reason = entry.Reason;
			result.SourceLanguage = entry.SourceLanguage;
			result.Error = "cached provider skip";
			result.ElapsedMs = nowMs() - startMs;
			return result;
		}
		maskedTranslation = entry.MaskedText;
		sourceLanguage = entry.SourceLanguage;
		haveTemplate = true;
	}
	else
	{
		incStat(_Stats.CacheMisses);
	}

	if (!haveTemplate)
	{
		if (_BreakerOpenUntilMs != 0 && nowMs() < _BreakerOpenUntilMs)
		{
			result.Status = CTranslationResult::Skipped;
			result.Reason = CTranslationResult::BreakerOpen;
			result.Error = "provider breaker is open";
			result.ElapsedMs = nowMs() - startMs;
			return result;
		}

		// reaching here with a past open-until means this call is the half-open probe:
		// its failure reopens immediately, its success (below) closes the breaker again
		const bool probing = _BreakerOpenUntilMs != 0;
		incStat(_Stats.ProviderCalls);
		const TRANSLATION::CResult providerResult = provider->translate(TRANSLATION::CRequest(masked, target));

		if (providerResult.Status == TRANSLATION::CResult::Failed)
		{
			incStat(_Stats.ProviderFailures);
			if (probing)
			{
				_BreakerOpenUntilMs = nowMs() + (uint64)ChatTranslationCooldownSec.get() * 1000;
				_ConsecutiveFailures = 0;
				incStat(_Stats.BreakerOpens);
			}
			else if (ChatTranslationMaxErrors.get() != 0)
			{
				++_ConsecutiveFailures;
				if (_ConsecutiveFailures >= ChatTranslationMaxErrors.get())
				{
					_BreakerOpenUntilMs = nowMs() + (uint64)ChatTranslationCooldownSec.get() * 1000;
					_ConsecutiveFailures = 0;
					incStat(_Stats.BreakerOpens);
				}
			}
			result.Status = CTranslationResult::Failed;
			result.Reason = CTranslationResult::ProviderFailed;
			result.Error = providerResult.Error;
			result.ElapsedMs = nowMs() - startMs;
			return result;
		}

		_ConsecutiveFailures = 0;
		_BreakerOpenUntilMs = 0; // an answered probe (Ok or Skipped) closes the breaker

		if (providerResult.Status == TRANSLATION::CResult::Skipped)
		{
			CCacheEntry entry;
			entry.ProviderStatus = TRANSLATION::CResult::Skipped;
			entry.Reason = mapProviderReason(providerResult.Reason);
			entry.SourceLanguage = providerResult.SourceLanguage;
			cacheStore(cacheKey, entry);
			result.Status = CTranslationResult::Skipped;
			result.Reason = entry.Reason;
			result.SourceLanguage = providerResult.SourceLanguage;
			result.Error = providerResult.Error;
			result.ElapsedMs = nowMs() - startMs;
			return result;
		}

		// provider Ok: output guard on the masked answer before it may enter cache or screen
		if (hasForbiddenTranslationMarkup(providerResult.Text))
		{
			CCacheEntry entry;
			entry.ProviderStatus = TRANSLATION::CResult::Skipped;
			entry.Reason = CTranslationResult::Unparsed;
			entry.SourceLanguage = providerResult.SourceLanguage;
			cacheStore(cacheKey, entry);
			result.Status = CTranslationResult::Skipped;
			result.Reason = CTranslationResult::Unparsed;
			result.SourceLanguage = providerResult.SourceLanguage;
			result.Error = "model answer carries markup";
			result.ElapsedMs = nowMs() - startMs;
			return result;
		}

		{
			CCacheEntry entry;
			entry.ProviderStatus = TRANSLATION::CResult::Ok;
			entry.Reason = CTranslationResult::None;
			entry.SourceLanguage = providerResult.SourceLanguage;
			entry.MaskedText = providerResult.Text;
			cacheStore(cacheKey, entry);
		}
		maskedTranslation = providerResult.Text;
		sourceLanguage = providerResult.SourceLanguage;
	}

	// Source fallback: a model that reports no source (one-line models) gets the sender's login
	// language as effective source. The cache stores the reported source (possibly empty), so the
	// fallback is applied per job here and identical texts from different senders cannot mix it.
	if (sourceLanguage.empty())
		sourceLanguage = isSupportedTargetLang(job.SenderLanguage) ? normaliseTargetLang(job.SenderLanguage) : "en";

	std::string restored;
	if (!restoreTranslationTags(maskedTranslation, tags, restored))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Unparsed;
		result.SourceLanguage = sourceLanguage;
		result.Error = "placeholder lost or invented";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}
	result.SourceLanguage = sourceLanguage;

	if (sourceLanguage == target || toLowerAscii(trimText(restored)) == toLowerAscii(trimmed))
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::SameLanguage;
		result.Error = "source equals target or original";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}

	ucstring unicode;
	unicode.fromUtf8(restored);
	if (unicode.toUtf8() != restored)
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::Empty;
		result.Error = "translation is not valid UTF-8";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}
	if (unicode.size() > CChatGroup::MaxClientTextLength)
	{
		result.Status = CTranslationResult::Skipped;
		result.Reason = CTranslationResult::TooLong;
		result.Error = "translation over 255 UTF-16 units";
		result.ElapsedMs = nowMs() - startMs;
		return result;
	}

	result.Status = CTranslationResult::Ok;
	result.Reason = CTranslationResult::None;
	result.Text = restored;
	result.ElapsedMs = nowMs() - startMs;
	return result;
}

void workerLoop()
{
	for (;;)
	{
		CQueueEntry entry;
		bool haveJob = false;
		{
			CAutoMutex<CMutex> lock(_Mutex);
			if (!_Queue.empty())
			{
				entry = _Queue.front();
				_Queue.pop_front();
				haveJob = true;
			}
		}
		if (!haveJob)
		{
			if (_StopWorker)
				return;
			nlSleep(10);
			continue;
		}

		CTranslationResult result;
		try
		{
			result = processJob(entry.Job, entry.EnqueueMs);
		}
		catch (...)
		{
			// one bad job must never take the worker (and test/release waits) down with it
			result = CTranslationResult();
			result.SenderKey = entry.Job.SenderKey;
			result.TargetLang = entry.Job.TargetLang;
			result.CompressedIndex = entry.Job.CompressedIndex;
			result.ChatMode = entry.Job.ChatMode;
			result.DynChatChanID = entry.Job.DynChatChanID;
			result.TextHash = entry.Job.TextHash;
			result.Receivers = entry.Job.Receivers;
			result.Status = CTranslationResult::Failed;
			result.Reason = CTranslationResult::ProviderFailed;
			result.Error = "internal translator error";
			incStat(_Stats.ProviderFailures);
		}

		{
			CAutoMutex<CMutex> lock(_Mutex);
			std::map<std::string, uint32>::iterator it = _InFlightBySender.find(entry.Job.SenderKey);
			if (it != _InFlightBySender.end())
			{
				if (it->second > 0)
					--it->second;
				if (it->second == 0)
					_InFlightBySender.erase(it);
			}
			++_Stats.CompletedJobs;
			countReasonLocked(result.Reason);
			_Results.push_back(result);
		}
	}
}

// Runtime provider swap (called from update() on the main thread when a provider cvar changed):
// build and init the new one first; on any failure the current provider stays active.
void swapProvider(const std::string &kind)
{
	std::shared_ptr<TRANSLATION::IProvider> newProvider(TRANSLATION::createProvider(kind));
	if (!newProvider)
	{
		std::shared_ptr<TRANSLATION::IProvider> current = currentProvider();
		nlwarning("ChatTranslator: unknown provider kind '%s', keeping current provider '%s'", kind.c_str(), current ? current->name() : "none");
		return;
	}
	std::string error;
	if (!newProvider->init(error))
	{
		nlwarning("ChatTranslator: provider '%s' init failed: %s (keeping current provider)", kind.c_str(), error.c_str());
		return; // local shared_ptr deletes the failed candidate
	}

	{
		CAutoMutex<CMutex> lock(_ProviderMutex);
		_Provider = newProvider; // the old provider dies with its last shared copy (running call), never under a lock
	}
	{
		CAutoMutex<CMutex> lock(_Mutex);
		_ProviderResetPending = true; // cache + breaker are worker state: the worker resets them
	}
	nlinfo("ChatTranslator: provider switched to '%s'", newProvider->name());
}

class CWorkerRunnable : public IRunnable
{
public:
	void getName(std::string &result) const NL_OVERRIDE
	{
		result = "ChatTranslator";
	}
	void run() NL_OVERRIDE
	{
		workerLoop();
	}
};

} // anonymous namespace

//-----------------------------------------------
//	Tag masking (free functions for the translator and its tests)
//-----------------------------------------------

bool maskTranslationTags(const std::string &text, std::string &masked, std::vector<std::string> &tags)
{
	masked.clear();
	tags.clear();
	try
	{
		// {braces} and URLs are markup the model must not rewrite; a placeholder-shaped literal typed by
		// a player ("__TAG_0__") is masked the same way, so restore can never splice a real tag where
		// the model moved a player-forged token.
		static const std::regex zone("\\{[^}]*\\}|https?://\\S+|__\\s*tag\\s*_?\\s*[0-9]+\\s*__", std::regex::icase);
		std::string::size_type pos = 0;
		std::sregex_iterator it(text.begin(), text.end(), zone);
		const std::sregex_iterator end;
		for (; it != end; ++it)
		{
			const std::smatch &match = *it;
			masked.append(text, pos, match.position() - (std::string::difference_type)pos);
			tags.push_back(match.str());
			masked += "__TAG_" + std::to_string((unsigned long long)tags.size() - 1) + "__";
			pos = match.position() + match.length();
		}
		masked.append(text, pos, std::string::npos);
		return true;
	}
	catch (const std::regex_error &)
	{
		masked = text;
		tags.clear();
		return false;
	}
}

bool restoreTranslationTags(const std::string &maskedTranslation, const std::vector<std::string> &tags, std::string &restored)
{
	restored.clear();
	try
	{
		static const std::regex placeholder("__\\s*tag\\s*_?\\s*([0-9]+)\\s*__", std::regex::icase);
		std::vector<uint32> used(tags.size(), 0);
		std::string::size_type pos = 0;
		std::sregex_iterator it(maskedTranslation.begin(), maskedTranslation.end(), placeholder);
		const std::sregex_iterator end;
		for (; it != end; ++it)
		{
			const std::smatch &match = *it;
			restored.append(maskedTranslation, pos, match.position() - (std::string::difference_type)pos);
			// checked index parse: atol() on an absurd digit run is undefined behaviour
			const std::string digits = match[1].str();
			std::vector<std::string>::size_type index = 0;
			bool indexValid = true;
			for (std::string::size_type d = 0; d < digits.size(); ++d)
			{
				if (index > 1000000)
				{
					indexValid = false;
					break;
				}
				index = index * 10 + (digits[d] - '0');
			}
			if (!indexValid || index >= tags.size())
				return false;
			++used[(std::vector<std::string>::size_type)index];
			restored += tags[(std::vector<std::string>::size_type)index];
			pos = match.position() + match.length();
		}
		restored.append(maskedTranslation, pos, std::string::npos);
		for (std::vector<uint32>::size_type i = 0; i < used.size(); ++i)
		{
			if (used[i] != 1)
				return false;
		}
		return true;
	}
	catch (const std::regex_error &)
	{
		return false;
	}
}

bool hasForbiddenTranslationMarkup(const std::string &maskedTranslation)
{
	// the colour opener "@{" is covered by the '{' test; a bare '@' (names, addresses) is allowed
	return maskedTranslation.find('{') != std::string::npos || maskedTranslation.find('}') != std::string::npos;
}

//-----------------------------------------------
//	CFakeProvider
//-----------------------------------------------

CFakeProvider::CFakeProvider()
    : _DelayMs(0)
    , _FailEvery(0)
    , _Calls(0)
    , _SourceLanguage("de")
    , _Prefix("translated: ")
{
}

void CFakeProvider::setDelayMs(uint32 delayMs)
{
	CAutoMutex<CMutex> lock(_Mutex);
	_DelayMs = delayMs;
}

void CFakeProvider::setFailEvery(uint32 calls)
{
	CAutoMutex<CMutex> lock(_Mutex);
	_FailEvery = calls;
}

void CFakeProvider::setSourceLanguage(const std::string &code)
{
	CAutoMutex<CMutex> lock(_Mutex);
	_SourceLanguage = code;
}

void CFakeProvider::setTransformPrefix(const std::string &prefix)
{
	CAutoMutex<CMutex> lock(_Mutex);
	_Prefix = prefix;
}

uint32 CFakeProvider::callCount() const
{
	CAutoMutex<CMutex> lock(_Mutex);
	return _Calls;
}

const char *CFakeProvider::name() const
{
	return "fake";
}

TRANSLATION::CCapabilities CFakeProvider::capabilities() const
{
	return TRANSLATION::CCapabilities(4096);
}

bool CFakeProvider::init(std::string &error)
{
	error.clear();
	return true;
}

TRANSLATION::CResult CFakeProvider::translate(const TRANSLATION::CRequest &request)
{
	bool fail = false;
	uint32 delayMs = 0;
	std::string sourceLanguage;
	std::string prefix;
	{
		CAutoMutex<CMutex> lock(_Mutex);
		++_Calls;
		fail = _FailEvery != 0 && (_Calls % _FailEvery) == 0;
		delayMs = _DelayMs;
		sourceLanguage = _SourceLanguage;
		prefix = _Prefix;
	}
	if (delayMs != 0)
		nlSleep(delayMs);

	TRANSLATION::CResult result;
	if (fail)
	{
		result.Status = TRANSLATION::CResult::Failed;
		result.Reason = TRANSLATION::CResult::Transport;
		result.Error = "fake transport failure";
		return result;
	}
	result.Status = TRANSLATION::CResult::Ok;
	result.Reason = TRANSLATION::CResult::None;
	result.SourceLanguage = sourceLanguage;
	result.Text = prefix + request.Text;
	result.ElapsedMs = delayMs;
	return result;
}

void CFakeProvider::release()
{
}

//-----------------------------------------------
//	CChatTranslator (static manager)
//-----------------------------------------------

bool CChatTranslator::init()
{
	if (_Initialised)
		return true;

	// remember what configuration this attempt used, success or not: update() retries init()
	// only when a provider cvar actually changes afterwards
	_ProviderKindSnapshot = ChatTranslationProvider.get();
	_ProviderBaseUrlSnapshot = ChatTranslationBaseUrl.get();
	_ProviderModelSnapshot = ChatTranslationModel.get();
	_ProviderKeepFileSnapshot = ChatTranslationKeepFile.get();

	{
		CAutoMutex<CMutex> lock(_Mutex);
		_Queue.clear();
		_Results.clear();
		_InFlightBySender.clear();
		_Stats = CChatTranslatorStats();
	}
	_Cache.clear();
	_CacheOrder.clear();
	_ConsecutiveFailures = 0;
	_BreakerOpenUntilMs = 0;
	_StopWorker = false;

	TRANSLATION::IProvider *provider = 0;
	_ProviderFromTest = false;
	if (_TestProviderSet)
	{
		provider = _TestProvider;
		_TestProvider = 0;
		_TestProviderSet = false;
		_ProviderFromTest = true;
	}
	else
	{
		provider = TRANSLATION::createProvider(ChatTranslationProvider.get());
	}
	if (!provider)
	{
		nlwarning("ChatTranslator: unknown provider kind '%s', translation stays off", ChatTranslationProvider.get().c_str());
		return false;
	}

	std::string error;
	if (!provider->init(error))
	{
		nlwarning("ChatTranslator: provider init failed: %s", error.c_str());
		if (!_ProviderFromTest)
			delete provider;
		return false;
	}

	// owned providers are deleted by the deleter; a test provider stays owned by the test
	const bool fromTest = _ProviderFromTest;
	_Provider = std::shared_ptr<TRANSLATION::IProvider>(provider, [fromTest](TRANSLATION::IProvider *p) {
		if (!fromTest)
			delete p;
	});
	CWorkerRunnable *runnable = new CWorkerRunnable();
	_WorkerThread = IThread::create(runnable);
	if (!_WorkerThread)
	{
		delete runnable;
		{
			CAutoMutex<CMutex> lock(_ProviderMutex);
			_Provider.reset();
		}
		return false;
	}
	_WorkerThread->start();
	_ProviderKindSnapshot = ChatTranslationProvider.get();
	_ProviderBaseUrlSnapshot = ChatTranslationBaseUrl.get();
	_ProviderModelSnapshot = ChatTranslationModel.get();
	_ProviderKeepFileSnapshot = ChatTranslationKeepFile.get();
	_Initialised = true;
	return true;
}

void CChatTranslator::release()
{
	_StopWorker = true;
	if (_WorkerThread)
	{
		IRunnable *runnable = _WorkerThread->getRunnable();
		_WorkerThread->wait();
		delete _WorkerThread;
		_WorkerThread = 0;
		delete runnable;
	}
	{
		CAutoMutex<CMutex> lock(_ProviderMutex);
		if (_Provider)
			_Provider->release(); // explicit teardown per the interface; the destructor (owned case) releases again idempotently
		_Provider.reset(); // owned provider is deleted here; a test provider stays owned by the test
	}
	_ProviderFromTest = false;
	// a pending test provider stays owned by the test (see setProviderForTest): never deleted here
	_TestProvider = 0;
	_TestProviderSet = false;
	{
		CAutoMutex<CMutex> lock(_Mutex);
		_Queue.clear();
		_Results.clear();
		_InFlightBySender.clear();
	}
	_Cache.clear();
	_CacheOrder.clear();
	_Initialised = false;
	_StopWorker = false;
}

void CChatTranslator::update()
{
	// runtime provider swap: poll the provider cvars (a changed base URL/model/keep file snapshots
	// into the provider at init, so it needs the same swap as a changed kind). A failed init() at
	// startup is retried the same way once a cvar actually changes — not every tick, so a bad
	// configuration cannot spam provider construction and warnings.
	if (!_ProviderFromTest)
	{
		const std::string kind = ChatTranslationProvider.get();
		const std::string baseUrl = ChatTranslationBaseUrl.get();
		const std::string model = ChatTranslationModel.get();
		const std::string keepFile = ChatTranslationKeepFile.get();
		const bool configChanged = kind != _ProviderKindSnapshot || baseUrl != _ProviderBaseUrlSnapshot || model != _ProviderModelSnapshot || keepFile != _ProviderKeepFileSnapshot;
		if (configChanged)
		{
			_ProviderKindSnapshot = kind;
			_ProviderBaseUrlSnapshot = baseUrl;
			_ProviderModelSnapshot = model;
			_ProviderKeepFileSnapshot = keepFile;
			if (_Initialised)
				swapProvider(kind);
			else
				init(); // failed startup init: retry with the corrected configuration (init() re-snapshots)
		}
	}

	std::vector<CTranslationResult> drained;
	{
		CAutoMutex<CMutex> lock(_Mutex);
		drained.assign(_Results.begin(), _Results.end());
		_Results.clear();
	}
	if (_ResultCallback)
	{
		for (std::vector<CTranslationResult>::const_iterator it = drained.begin(); it != drained.end(); ++it)
			_ResultCallback(*it);
	}
}

bool CChatTranslator::enqueue(const CTranslationJob &job)
{
	if (!_Initialised)
		return false;

	const uint32 queueSize = ChatTranslationQueueSize.get();
	const uint32 maxPerSender = ChatTranslationMaxJobsPerSender.get();

	CAutoMutex<CMutex> lock(_Mutex);
	bool throttled = false;
	if (queueSize == 0 || _Queue.size() >= queueSize)
		throttled = true;
	else if (maxPerSender != 0)
	{
		std::map<std::string, uint32>::const_iterator it = _InFlightBySender.find(job.SenderKey);
		if (it != _InFlightBySender.end() && it->second >= maxPerSender)
			throttled = true;
	}
	if (throttled)
	{
		++_Stats.Throttled;
		return false;
	}

	CQueueEntry entry;
	entry.Job = job;
	entry.EnqueueMs = nowMs();
	_Queue.push_back(entry);
	++_InFlightBySender[job.SenderKey];
	++_Stats.EnqueuedJobs;
	return true;
}

TRANSLATION::CResult CChatTranslator::translateDirect(const TRANSLATION::CRequest &request)
{
	TRANSLATION::CResult result;
	std::shared_ptr<TRANSLATION::IProvider> provider = currentProvider();
	if (!provider)
	{
		result.Status = TRANSLATION::CResult::Failed;
		result.Reason = TRANSLATION::CResult::NotInitialised;
		result.Error = "translator is not initialised";
		return result;
	}
	return provider->translate(request);
}

void CChatTranslator::setResultCallback(TResultCallback callback)
{
	_ResultCallback = callback;
}

void CChatTranslator::setProviderForTest(TRANSLATION::IProvider *provider)
{
	// not owned: a replaced pending pointer is simply forgotten (the caller still owns it)
	_TestProvider = provider;
	_TestProviderSet = provider != 0;
}

CChatTranslatorStats CChatTranslator::getStats()
{
	CAutoMutex<CMutex> lock(_Mutex);
	return _Stats;
}

//-----------------------------------------------
//	Settings validation (untrusted client input, see chat_client.h)
//-----------------------------------------------

bool validateChatTranslationSettings(const CChatTranslationSettingsMsg &msg, const std::string &currentTarget, CChatTranslationSettingsState &out, std::string &error)
{
	error.clear();
	out.Enabled = msg.Enabled;

	// local copies of the anonymous helpers above: the unqualified names would be ambiguous with NLMISC's
	const std::string targetIn = trimText(msg.TargetLanguage);
	std::string target = targetIn;
	for (std::string::iterator it = target.begin(); it != target.end(); ++it)
		*it = (char)std::tolower((unsigned char)*it);
	if (target.empty())
	{
		target = trimText(currentTarget);
		for (std::string::iterator it = target.begin(); it != target.end(); ++it)
			*it = (char)std::tolower((unsigned char)*it);
		out.TargetLanguage = isSupportedChatTranslationLanguage(target) ? target : "en";
	}
	else
	{
		// an explicit target outside the shared whitelist is refused, never silently rewritten:
		// the client validates with the same helper, so this only catches hand-written clients
		if (!isSupportedChatTranslationLanguage(target))
		{
			error = "unsupported target language";
			return false;
		}
		out.TargetLanguage = target;
	}

	if (msg.OptOut.size() > 6)
	{
		error = "too many opt-out languages";
		return false;
	}
	out.OptOut.clear();
	for (std::vector<std::string>::size_type i = 0; i < msg.OptOut.size(); ++i)
	{
		std::string code = trimText(msg.OptOut[i]);
		for (std::string::iterator it = code.begin(); it != code.end(); ++it)
			*it = (char)std::tolower((unsigned char)*it);
		if (code.size() > 3)
		{
			error = "opt-out language code too long";
			return false;
		}
		bool ascii = true;
		for (std::string::size_type j = 0; j < code.size(); ++j)
		{
			if ((unsigned char)code[j] >= 128)
				ascii = false;
		}
		if (code.empty() || !ascii || !isSupportedChatTranslationLanguage(code))
		{
			// deliberately not an error: an unknown extra code must not block the whole settings change,
			// but say so, or "why do I never get FR" stays undebuggable
			nldebug("ChatTranslation: dropping unsupported opt-out language '%s' from settings", code.c_str());
			continue;
		}
		if (std::find(out.OptOut.begin(), out.OptOut.end(), code) == out.OptOut.end())
			out.OptOut.push_back(code);
	}
	return true;
}

/* End of chat_translator.cpp */
