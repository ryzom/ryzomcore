/**
 * \file stored_text.h
 * \brief The text of the strings a .max file stores as 8-bit characters.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 *
 * A .max file of the versions up to 0x2012 stores a part of its text as 8-bit characters in the
 * code page of the machine that saved it, and does not record which code page that was: the
 * application data values of the scripts (an instance group name, the names of a LOD list, a file
 * path) and the string and file name parameters of a ParamBlock2 (the file of a particle system,
 * the textures of a flare, the legacy file name of a bitmap). The names of nodes, materials and
 * maps and the path of a bitmap are stored as UTF-16 and are not concerned.
 *
 * The rule, as the maintainer set it: the code page is always taken to be the French one,
 * Windows-1252. Nothing is detected from the bytes: every byte reads as its Windows-1252
 * character, so the text a string gives never depends on what else happens to be in it. What does
 * not fit gets one safe replacement, the underscore, in both directions: a byte Windows-1252 does
 * not define (0x81, 0x8D, 0x8F, 0x90, 0x9D) reads as an underscore, and a character Windows-1252
 * cannot hold is written as an underscore. The underscore can stand in a file name, which matters
 * because this text names instance groups, textures and particle systems in the exports.
 *
 * Reading changes no stored byte: a string that is not edited keeps its bytes in a save whatever
 * they are. Text that is written (a name typed in an editor) is stored as Windows-1252 and reads
 * back the same here and in the modelling program on a machine of that code page. A caller that
 * writes text shows the user the text as it was stored (storedTextToUtf8 of the bytes written)
 * and says so when a character was replaced.
 *
 * Later versions of the modelling program store this text as UTF-16, in forms the library has no
 * reader for. Nothing here guesses from the bytes: the file's version is what tells them apart.
 * The typed writes refuse a file of another version than 0x200e and 0x2012
 * (CSceneClass::layoutVersionKnown); the reads have no such guard, so a file of a later version
 * is read by this rule as well, which is only right for its ASCII text if it is right at all.
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef PIPELINE_STORED_TEXT_H
#define PIPELINE_STORED_TEXT_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>

namespace PIPELINE {
namespace MAX {

/// The character that stands for what does not fit, in both directions.
const char StoredTextReplacement = '_';

/// The text of a string stored as 8-bit characters, as UTF-8: every byte is its Windows-1252
/// character, and a byte Windows-1252 does not define is the replacement. Pure ASCII comes back
/// as it is. \a replaced, when given, receives the number of bytes that were replaced.
std::string storedTextToUtf8(const std::string &bytes, uint *replaced = NULL);

/// Whether every byte of a stored string is 7-bit ASCII (the text is then the bytes).
bool storedTextIsAscii(const std::string &bytes);

/// The bytes to store for a text: its Windows-1252 form. A character Windows-1252 cannot hold,
/// and a byte that is no well-formed UTF-8, is stored as the replacement. \a replaced, when given,
/// receives the number of characters that were replaced: when it is not 0, storedTextToUtf8 of the
/// result is another text than the one given, and the caller shows that text and says so.
std::string utf8ToStoredText(const std::string &utf8, uint *replaced = NULL);

} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_STORED_TEXT_H */

/* end of file */
