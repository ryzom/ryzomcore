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

#ifndef RY_CHAT_TRANSLATION_H
#define RY_CHAT_TRANSLATION_H

#include "nel/misc/types_nl.h"
#include "nel/misc/bit_mem_stream.h"
#include "nel/misc/entity_id.h"
#include "nel/misc/ucstring.h"

#include "game_share/base_types.h"

#include <string>
#include <vector>

/// FNV-1a 64 over the UTF-8 bytes of a chat line: no trim, no casefold, no tag stripping, no locale.
/// One implementation for server and client so the two cannot drift apart (CI18N::makeHash hashes the
/// UTF-16 buffer bytewise and would depend on the host byte order). The value is the matching key of
/// a translation, never the line itself.
uint64 chatTextHash(const std::string &utf8);
uint64 chatTextHash(const ucstring &text);

/// Language code as the translation compares it: surrounding whitespace dropped, lower case.
/// Interior characters are kept, so "d e" stays an invalid code instead of becoming "de". Every
/// place that reads a code (client, cvar, model answer, login language) uses this one rule.
std::string normaliseChatTranslationLanguageCode(const std::string &code);

/// The one supported-language whitelist for chat translation (de en fr es ru ja), shared by client
/// and server so the two cannot disagree about what a valid target/opt-out code is. Case-insensitive;
/// surrounding whitespace is ignored.
bool isSupportedChatTranslationLanguage(const std::string &code);

/// True when a line written in \a source needs no translation for a receiver with \a target as his
/// target language and \a optOut as his ignore list: the line is already in the target (the player's
/// own language) or in one of the languages he added with /translation ignore, so it is delivered as
/// it was written. Both cases are source languages; the target is never compared with the ignore
/// list, because that list says which languages stay untranslated, not which one to translate into.
/// Case-insensitive, surrounding whitespace is ignored; an empty source is not a skip.
bool chatTranslationSkipsSource(const std::string &source, const std::string &target, const std::vector<std::string> &optOut);

/**
 * CChatTranslationMsg
 * The translation of one chat line, sent by IOS to one client (STRING:CHAT_TRANSLATION).
 * Matched client-side by (CompressedIndex, ChatMode, DynChatChanID, TextHash). The original line
 * never travels in this message; TextHash is its identity.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CChatTranslationMsg
{
public:
	TDataSetIndex CompressedIndex; // sender, same keying as CChatMsg
	uint8 ChatMode; // CChatGroup::TGroupType of the original line
	std::string TargetLanguage; // target of this translation
	std::string SourceLanguage; // effective source: model-reported, or the sender-language fallback when none reported; always a whitelist code on the wire
	NLMISC::CEntityId DynChatChanID; // serialised only for a dyn_chat line, exactly as CChatMsg
	uint64 TextHash; // chatTextHash of the original line content
	ucstring Translated;

	CChatTranslationMsg()
	    : CompressedIndex(INVALID_DATASET_INDEX)
	    , ChatMode(0)
	    , DynChatChanID(NLMISC::CEntityId::Unknown)
	    , TextHash(0)
	{
	}

	void serial(NLMISC::IStream &f);
};

/**
 * CChatTranslationSettingsMsg
 * The complete per-player translation settings, sent by the client (STRING:CHAT_TRANSLATION_SETTINGS,
 * written by the /translation command today and by a settings GUI later). IOS treats it as untrusted
 * input and validates it before storing anything in CChatClient.
 *
 * \author bierdosenhalter
 * \date 2026
 */
class CChatTranslationSettingsMsg
{
public:
	bool Enabled; // /translation on|off
	std::string TargetLanguage; // empty: keep the current target; at most 3 chars on the wire
	std::vector<std::string> OptOut; // languages the player reads already (wire cap 255, IOS cap 6)

	CChatTranslationSettingsMsg()
	    : Enabled(false)
	{
	}

	void serial(NLMISC::IStream &f);
};

#endif // RY_CHAT_TRANSLATION_H

/* End of chat_translation.h */
