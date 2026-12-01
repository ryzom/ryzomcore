// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#ifndef NL_LOCALIZE_H
#define NL_LOCALIZE_H

#include <string>

/**
 * The texts of the tool, which are those of the game (see client_config_common/localization.h).
 *
 * A control of a dialog template names its text in the text the template gives it: the key of an entry of the
 * texts of the game (uiConfig...). The keys are remembered when the dialog is created, and the controls get their
 * texts each time the player chooses another language.
 */
namespace Localize {

/// A text of the language that is loaded
std::wstring text(const char *key);

/// The same text for a place where '&' does not mark a shortcut (a title, a group box, the tree)
std::wstring plainText(const char *key);

/// Remembers the text key of the window and of every window in it
void registerKeys(CWnd *root);

/// Forgets the keys of a window that goes, and of every window in it
void unregisterKeys(CWnd *root);

/// Gives the window and every window in it the text of its key
void apply(CWnd *root);

/// No message is shown from here on: a question is logged and answered with yes, an error goes to the log and
/// to the standard error output. For the tool rendering its pages into pictures.
void setHeadless(bool headless);
bool isHeadless();

/// The tool is on another virtual desktop than the one shown (--desktop): a message or a question that has no
/// window of the tool to belong to would show on the desktop shown. It goes to the log, and the question is
/// answered with no, as the client does there.
void setOtherDesktop(bool otherDesktop);

/// A question with the buttons Yes and No, in the language that is loaded
bool question(CWnd *parent, const std::wstring &message);

/// An error. The title and the button are in the language that is loaded once there is one (localized).
void error(CWnd *parent, const std::wstring &message, bool localized = true);

} /* namespace Localize */

#endif // NL_LOCALIZE_H

/* End of localize.h */
