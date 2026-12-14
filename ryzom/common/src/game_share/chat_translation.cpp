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

bool isSupportedChatTranslationLanguage(const std::string &code)
{
	std::string clean;
	for (std::string::size_type i = 0; i < code.size(); ++i)
	{
		const unsigned char c = (unsigned char)code[i];
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
			continue;
		clean += (char)std::tolower(c);
	}
	return clean == "de" || clean == "en" || clean == "fr" || clean == "es" || clean == "ru" || clean == "ja";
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
	f.serial(Enabled);
	f.serial(TargetLanguage);

	// The opt-out count travels as one byte so the read side stays capped whatever a client
	// sends (IOS then refuses more than the whitelist size). Strings are read one by one.
	uint8 count = (uint8)std::min(OptOut.size(), (std::size_t)255);
	f.serial(count);
	if (f.isReading())
		OptOut.clear();
	for (uint8 i = 0; i < count; ++i)
	{
		std::string code;
		f.serial(code);
		if (f.isReading())
			OptOut.push_back(code);
	}
}

/* End of chat_translation.cpp */
