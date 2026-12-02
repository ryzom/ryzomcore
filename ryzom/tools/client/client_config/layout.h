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

#ifndef NL_LAYOUT_H
#define NL_LAYOUT_H

#include "nel/misc/types_nl.h"

#include <map>
#include <string>
#include <vector>

/**
 * The form of the tool is the one of the Qt tool (client_config_qt/ui): the same places, sizes and fonts. The
 * measures are in the units of that form, which are pixels on a display of 96 DPI, and are scaled with the display
 * as the Qt tool scales them.
 *
 * The forms of the Qt tool are layouts: a text that takes two lines in a language pushes down what is under it, a
 * button is as wide as its text needs. The dialog templates of this tool only hold the controls. Each dialog
 * places them when it is created and each time a text changes, by the rules the layouts of Qt have for that form,
 * with the functions of CFormLayout.
 */
namespace FORM {

/// The client area of the dialog, the same in every language
const int DialogWidth = 941;
const int DialogHeight = 558;

/// The margins of the dialog, and of a page in its place
const int DialogMargin = 11;
const int PageMargin = 9;
/// Between two controls of a layout
const int Spacing = 6;

/// The picture at the left
const int PictureX = 11;
const int PictureY = 11;
const int PictureWidth = 256;
const int PictureHeight = 512;

/// The picture of the page
const int IconX = 273;
const int IconY = 11;
const int IconSize = 64;

/// The bar with the name of the page
const int TitleX = 479;
const int TitleY = 11;
const int TitleWidth = 451;
const int TitleHeight = 64;

const int TreeX = 273;
const int TreeY = 81;
const int TreeWidth = 252;
const int TreeHeight = 436;
/// A row of the tree, and what a page under another one is indented by
const int TreeRowHeight = 18;
const int TreeIndent = 20;

/// The place of the pages
const int PageX = 531;
const int PageY = 81;
const int PageWidth = 399;
const int PageHeight = 436;

/// The buttons at the bottom: as wide as their text with this margin, and no narrower than ButtonWidth
const int ButtonY = 523;
const int ButtonWidth = 75;
const int ButtonHeight = 24;
const int ButtonTextMargin = 8;

/// From the border of a group box to what it holds
const int GroupLeft = 10;
const int GroupTop = 26;
const int GroupRight = 10;
const int GroupBottom = 10;

/// A line of text, the field of a list or of a number, a slider
const int LineHeight = 16;
const int FieldHeight = 21;
const int SliderHeight = 18;

/// From the left of a check box or radio button to its text
const int CheckTextIndent = 19;

/// The page name in the title bar is the font of the dialog at 12/9 of its size
const int TitleFontNumerator = 12;
const int TitleFontDenominator = 9;

} /* namespace FORM */

/**
 * The scale of the display and the fonts of the tool: the message font of the system for every control (Segoe UI
 * of 9 points), and the same font at 12 points for the name of the page.
 */
class CFormMetrics
{
public:
	CFormMetrics();

	/// Reads the scale of the display and makes the fonts
	void init();

	int getDpi() const { return m_Dpi; }
	/// From the units of the form to pixels, to the nearest
	int toPixels(int units) const;
	/// From pixels to the units of the form, rounded up: what it takes to hold that many pixels
	int toUnits(int pixels) const;

	CFont &getFont() { return m_Font; }
	CFont &getTitleFont() { return m_TitleFont; }

	/// Gives a window and all the windows in it the font of the tool
	void setFont(CWnd *window);

	/// "Segoe UI 9 pt", with what makes a font stand out
	std::string describeFont(HFONT font) const;

private:
	int m_Dpi;
	CFont m_Font;
	CFont m_TitleFont;
};

extern CFormMetrics FormMetrics;

/**
 * Places the controls of a window. The places are in the units of the form and relative to the window, whose own
 * place in the dialog is given, so that every border falls on the pixel it has in the Qt tool.
 *
 * A text that takes several lines is broken here, where the Qt tool breaks it (at its spaces, between the characters
 * of a script that is written without spaces, never before a mark that closes), and the control is given the lines:
 * the system breaks some scripts inside a word when it fills the lines itself. The text of such a control has line
 * breaks, and getText tells it without them.
 */
class CFormLayout
{
public:
	CFormLayout(CWnd *parent, int originX = 0, int originY = 0);

	/// \name The room a text takes, in units
	// @{
	/// The width of the text of a control on one line
	int textWidth(CWnd *control) const;
	/// The width of the widest word of the text of a control: what a label that wraps its words needs at least
	int widestWordWidth(CWnd *control) const;
	/// The height of the text of a control in a cell whose width its own text decides, at least one line. x is
	/// where the control is.
	int textHeight(CWnd *control, int x, int width) const;
	/// The size a label asks for when it has no width yet, which is the one of a QLabel that wraps its words: its
	/// text on one line, unless that is long, then on lines of half or of a quarter of 80 average characters
	CSize labelSizeHint(CWnd *control) const;
	/// The height of a check box or radio button of a width, whose text wraps
	int checkHeight(CWnd *control, int x, int width) const;
	/// The width of a push button: its text and the margin, at least ButtonWidth
	int buttonWidth(CWnd *control) const;
	// @}

	/// \name Placing
	// @{
	void place(CWnd *control, int x, int y, int width, int height);
	/// A label in a cell whose width its own text decides: the text wraps to the width and is in the middle of the
	/// height
	void placeLabel(CWnd *control, int x, int y, int width, int height);
	/// A label of a width the form gives, that takes the height its text needs: as many lines as in the Qt tool
	/// (see fitLines). Returns the height.
	int placeText(CWnd *control, int x, int y, int width);
	/// A check box or radio button of a width the form gives, that takes the height its text needs: as many lines
	/// as in the Qt tool. Returns the height.
	int placeCheck(CWnd *control, int x, int y, int width);
	/// A list that drops down: its field has the height
	void placeCombo(CWnd *control, int x, int y, int width, int height);
	/// A slider whose groove takes the width, in the middle of the height
	void placeSlider(CWnd *control, int x, int y, int width, int height);
	// @}

	/// The place a control was given, in the units of the form and relative to the dialog: its cell, which a text
	/// in the middle of it or a slider does not fill. False for a control that was never placed.
	static bool getCell(HWND control, CRect &cell);
	/// Forgets the controls of a window that goes
	static void forget(CWnd *window);

	/// The text of a control as it was set: without the line breaks its lines were given here, and without the
	/// spaces at its end
	static CString getText(CWnd *control);
	/// Tells if the system breaks a line of the text of a control once more when it draws it, in the width the
	/// control has: such a break may be inside a word. For the checks of the pages (--render-pages).
	static bool isBrokenAgain(CWnd *control);

private:
	/// The size of the text of a control in pixels when its lines are filled up to a width: as wide as its
	/// widest line
	CSize measureLines(CWnd *control, int widthPixels) const;
	/// The lines of a text, each from a character of the text to the one after its last
	struct CLines
	{
		CLines()
		    : Prefix(false)
		    , WidestPixels(0)
		{
		}

		/// The control marks its shortcut in its text ("&", and "&&" for an ampersand)
		bool Prefix;
		/// The text of the control, without the marks of shortcuts
		CString Text;
		/// Where each of its characters is in the text of the control
		std::vector<int> Places;
		std::vector<std::pair<int, int> > Lines;
		/// The width of the widest line as the system draws it
		int WidestPixels;
	};

	/// Breaks the text of a control into lines: at a width in units as the Qt tool breaks it, which measures a text
	/// by the design of its font, without the rounding to whole pixels that the size on the screen brings; or at a
	/// width in pixels by the font as it is on the screen
	void breakLines(CWnd *control, bool design, int width, CLines &lines) const;
	/// Gives a control the lines of its text
	void setLines(CWnd *control, const CLines &lines) const;
	/// The lines the text of a control takes in a room of the form, which are those it has in the Qt tool, and in
	/// pixelWidth the width they need on the screen. The two measure a text a little differently, so a line that
	/// just fits in the Qt tool may be some pixels wider than its room here: the control is then that much wider.
	int fitLines(CWnd *control, int x, int width, int &pixelWidth, CLines &lines) const;
	/// The height of a line of the text of a control, in pixels
	int linePixels(CWnd *control) const;
	/// The pixels between two places of the window
	int spanPixels(int x, int width) const;
	/// From the left of a check box or radio button to its text, in pixels, as the system draws it
	static int checkTextIndentPixels(CWnd *control);
	void setCell(CWnd *control, int x, int y, int width, int height);
	void move(CWnd *control, const CRect &pixels);

	CWnd *m_Parent;
	int m_OriginX;
	int m_OriginY;

	static std::map<HWND, CRect> s_Cells;

	/// The controls whose text was given its lines here: the text as it was set, and as it is with them
	struct CBrokenText
	{
		CString Original;
		CString Broken;
	};
	static std::map<HWND, CBrokenText> s_Texts;
};

#endif // NL_LAYOUT_H

/* End of layout.h */
