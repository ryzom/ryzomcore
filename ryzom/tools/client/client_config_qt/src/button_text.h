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

#ifndef BUTTON_TEXT_H
#define BUTTON_TEXT_H

#include <QString>

class QAbstractButton;
class QLabel;
class QWidget;

/**
 @brief Check boxes and radio buttons whose text wraps
 @details The text of a check box or of a radio button of Qt is one line, however long: it makes its page wider, or
          is cut. The pages have one size in every language, so the text of each of these buttons is a label beside
          the button, which wraps as the labels of the page do (the buttons of the MFC tool wrap by themselves).
          A click on the label is a click on the button, and the label is enabled with the button.
*/
namespace ButtonText {
/// Gives every check box and radio button under the widget its label. The text and the text key (uxtKey) of
/// the button go to the label, whose object name is the one of the button followed by "Text". The order of
/// the Tab key stays the one of the form.
void wrapAll(QWidget *page);

/// The label of a button, nullptr for a button that has none
QLabel *label(const QAbstractButton *button);

/// Sets the text of a button: of its label when it has one
void setText(QAbstractButton *button, const QString &text);

/// Shows or hides a button, with its label
void setVisible(QAbstractButton *button, bool visible);
}

#endif // BUTTON_TEXT_H
