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

#include "stdpch.h"

#include "chat_translation.h"

#include "game_share/chat_group.h"

#include <algorithm>
#include <cctype>

using namespace NLMISC;

//-----------------------------------------------
//	chatTextHash: FNV-1a 64 over UTF-8 bytes
//-----------------------------------------------

uint64 chatTextHash(const std::string &utf8)
{
	uint64 hash = 14695981039346656037ULL; // FNV offset basis
	for (std::string::size_type i = 0; i < utf8.size(); ++i)
	{
		hash ^= (uint64)(uint8)utf8[i];
		hash *= 1099511628211ULL; // FNV prime
	}
	return hash;
}

uint64 chatTextHash(const ucstring &text)
{
	return chatTextHash(text.toUtf8());
}

// a language code as it is compared: surrounding whitespace dropped, lower case. Interior
// characters are kept, so "d e" stays an invalid code instead of becoming "de".
std::string normaliseChatTranslationLanguageCode(const std::string &code)
{
	std::string::size_type begin = 0;
	while (begin < code.size() && (code[begin] == ' ' || code[begin] == '\t' || code[begin] == '\r' || code[begin] == '\n'))
		++begin;
	std::string::size_type end = code.size();
	while (end > begin && (code[end - 1] == ' ' || code[end - 1] == '\t' || code[end - 1] == '\r' || code[end - 1] == '\n'))
		--end;
	std::string clean;
	for (std::string::size_type i = begin; i < end; ++i)
		clean += (char)std::tolower((unsigned char)code[i]);
	return clean;
}

bool isSupportedChatTranslationLanguage(const std::string &code)
{
	const std::string clean = normaliseChatTranslationLanguageCode(code);
	return clean == "de" || clean == "en" || clean == "fr" || clean == "es" || clean == "ru" || clean == "ja";
}

bool chatTranslationSkipsSource(const std::string &source, const std::string &target, const std::vector<std::string> &optOut)
{
	const std::string code = normaliseChatTranslationLanguageCode(source);
	if (code.empty())
		return false;
	if (code == normaliseChatTranslationLanguageCode(target))
		return true;
	for (std::vector<std::string>::const_iterator it = optOut.begin(); it != optOut.end(); ++it)
	{
		if (normaliseChatTranslationLanguageCode(*it) == code)
			return true;
	}
	return false;
}

//-----------------------------------------------
//	CChatTranslationMsg
//-----------------------------------------------

void CChatTranslationMsg::serial(NLMISC::IStream &f)
{
	f.serial(CompressedIndex);
	f.serial(ChatMode);
	f.serial(TargetLanguage);
	f.serial(SourceLanguage);
	if (ChatMode == CChatGroup::dyn_chat)
		f.serial(DynChatChanID);
	f.serial(TextHash);
	f.serial(Translated);
}

//-----------------------------------------------
//	CChatTranslationSettingsMsg
//-----------------------------------------------

void CChatTranslationSettingsMsg::serial(NLMISC::IStream &f)
{
	// The layout is fixed by the format in msg.xml ("u8 s s"): the front end rewrites this
	// impulse field by field and drops every field it cannot describe, so there is no room for a
	// variable count. The flag is one byte rather than a bool, because a bool is a single bit in
	// the client's CBitMemStream but a whole byte in the CMessage the IOS reads.
	uint8 enabled = Enabled ? 1 : 0;
	f.serial(enabled);
	if (f.isReading())
		Enabled = (enabled != 0);
	f.serial(TargetLanguage);

	// The opt-out languages travel as one comma-separated string and the read side stays capped
	// whatever a client sends (IOS then refuses more than the whitelist size).
	std::string optOut;
	if (!f.isReading())
	{
		for (std::vector<std::string>::const_iterator it = OptOut.begin(); it != OptOut.end(); ++it)
		{
			if (it->empty())
				continue;
			if (!optOut.empty())
				optOut += ',';
			optOut += *it;
		}
	}
	f.serial(optOut);
	if (f.isReading())
	{
		OptOut.clear();
		std::string::size_type start = 0;
		while (OptOut.size() < 255)
		{
			const std::string::size_type comma = optOut.find(',', start);
			const std::string code = optOut.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
			if (!code.empty())
				OptOut.push_back(code);
			if (comma == std::string::npos)
				break;
			start = comma + 1;
		}
	}
}

/* End of chat_translation.cpp */
