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

#ifndef LOCALIZE_H
#define LOCALIZE_H

#include <QString>

class QWidget;

/**
 @brief The texts of the tool, which are those of the game (see client_config_common/localization.h)
 @details A label, button or group box of a form names its text in the dynamic property "uxtKey". The text the
          form itself has is what Qt Designer shows, and is replaced when the form is localized, which happens
          again each time the player chooses another language.
*/
namespace Localize {
/// The name of the dynamic property
extern const char *const KeyProperty;

/// A text of the language that is loaded
QString text(const char *key);

/// The same text for a place where '&' does not mark a shortcut (a title, a label)
QString plainText(const char *key);

/// Gives every widget under the root, and the root, the text of its key
void apply(QWidget *root);

/// Puts the texts of Qt itself (the context menu of an edit field) in the language of the game that is loaded:
/// the qtbase translation of Qt for that language, which the tool has in its resources. To call each time the
/// language of the game is loaded.
void loadQtTranslation();

/// No message is shown from here on: a question is logged and answered with yes, an error goes to the log and
/// to the standard error output. For the tool rendering its pages into pictures.
void setHeadless(bool headless);
bool isHeadless();

/// The tool is on another virtual desktop than the one shown (--desktop): its boxes are shown without being
/// activated, and a message or a question that has no window of the tool to belong to, which would show on the
/// desktop shown, goes to the log; the question is answered with no, as the client does there.
void setOtherDesktop(bool otherDesktop);
bool isOtherDesktop();

/// A question with the buttons Yes and No, in the language that is loaded
bool question(QWidget *parent, const QString &message);

/// An error. The title and the button are in the language that is loaded once there is one (localized).
void error(QWidget *parent, const QString &message, bool localized = true);
}

#endif // LOCALIZE_H
