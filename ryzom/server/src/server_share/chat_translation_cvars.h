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

#ifndef RY_CHAT_TRANSLATION_CVARS_H
#define RY_CHAT_TRANSLATION_CVARS_H

#include "nel/misc/types_nl.h"
#include "nel/misc/variable.h"

#include <string>

// Provider cvars, defined in chat_translation_provider.cpp. One declaration header so every
// consumer automagically matches the definitions (name, category and type are checked here).
extern NLMISC::CVariable<std::string> ChatTranslationProvider;
extern NLMISC::CVariable<std::string> ChatTranslationBaseUrl;
extern NLMISC::CVariable<std::string> ChatTranslationModel;
extern NLMISC::CVariable<std::string> ChatTranslationApiKey;
extern NLMISC::CVariable<std::string> ChatTranslationExtraHeader;
extern NLMISC::CVariable<std::string> ChatTranslationKeepFile;
extern NLMISC::CVariable<uint32> ChatTranslationTimeoutMs;

#endif // RY_CHAT_TRANSLATION_CVARS_H

/* End of chat_translation_cvars.h */
