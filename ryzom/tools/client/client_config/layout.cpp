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

#include "StdAfx.h"
#include "layout.h"

#include <uxtheme.h>

// ***************************************************************************

CFormMetrics FormMetrics;

std::map<HWND, CRect> CFormLayout::s_Cells;

// ***************************************************************************

namespace {

/// The parts of the theme of a button (vssym32.h, which the oldest compiler of the tools does not have)
const int s_ThemePartRadioButton = 2;
const int s_ThemePartCheckBox = 3;
const int s_ThemeStateUncheckedNormal = 1;

/// What a slider of the system needs above and under its thumb, in units
const int s_SliderAround = 4;

/// How much wider than its room a text may be, in units, when that keeps it on as many lines as in the Qt tool
const int s_WrapSlack = 4;

/// The size of the font the design of a text is measured at: large enough for the rounding to pixels not to count
const int s_DesignFontSize = 2048;

/**
 * Fills lines with a text word by word, as the system fills them when it draws the text: a line ends at a space,
 * and between two characters of a script that is written without spaces. A word wider than the limit has a line of
 * its own. The widths are those of the font of the device context times a scale. Returns the number of lines, and
 * the width of the widest one.
 */
int wrapLines(HDC dc, const CString &text, double scale, double limit, double &widest)
{
	widest = 0;
	int lines = 0;
	int length = text.GetLength();
	int lineStart = 0;
	while (lineStart < length)
	{
		int lineEnd = lineStart; // what fits so far, without the spaces after it
		double lineWidth = 0;
		int pos = lineStart;
		bool newLine = false;
		while (pos < length)
		{
			// the next word, with the spaces before it
			int wordEnd = pos;
			while (wordEnd < length && text[wordEnd] == L' ')
				++wordEnd;
			if (wordEnd < length && text[wordEnd] == L'\n')
			{
				newLine = true;
				pos = wordEnd + 1;
				break;
			}
			int wordStart = wordEnd;
			while (wordEnd < length && text[wordEnd] != L' ' && text[wordEnd] != L'\n')
			{
				++wordEnd;
				// Chinese, Japanese and Korean characters, and the wide forms of the others
				if (text[wordEnd - 1] >= 0x2E80 || (wordEnd < length && text[wordEnd] >= 0x2E80))
					break;
			}
			if (wordEnd == wordStart)
			{
				// spaces at the end of the text
				pos = wordEnd;
				break;
			}

			SIZE extent;
			extent.cx = 0;
			::GetTextExtentPoint32W(dc, (LPCWSTR)text + lineStart, wordEnd - lineStart, &extent);
			double width = extent.cx * scale;
			if (width > limit && lineEnd > lineStart)
				break;
			lineEnd = wordEnd;
			lineWidth = width;
			pos = wordEnd;
		}
		widest = std::max(widest, lineWidth);
		++lines;

		// the next line starts at its first word
		lineStart = pos;
		while (!newLine && lineStart < length && text[lineStart] == L' ')
			++lineStart;
	}
	return std::max(lines, 1);
}

/// The class of a window, and its kind of button (BS_CHECKBOX...) when it is one
bool isClass(CWnd *window, const wchar_t *name)
{
	wchar_t className[64];
	if (!::GetClassNameW(window->GetSafeHwnd(), className, 64))
		return false;
	return _wcsicmp(className, name) == 0;
}

/// The text of a control as its room is measured: without the spaces at its end, which take no room in the Qt tool
CString getMeasuredText(CWnd *control)
{
	CString text;
	control->GetWindowText(text);
	text.TrimRight();
	return text;
}

} /* anonymous namespace */

// ***************************************************************************
// CFormMetrics
// ***************************************************************************

CFormMetrics::CFormMetrics()
    : m_Dpi(96)
{
}

// ***************************************************************************

void CFormMetrics::init()
{
	HDC screen = ::GetDC(nullptr);
	m_Dpi = ::GetDeviceCaps(screen, LOGPIXELSY);
	::ReleaseDC(nullptr, screen);

	// The font of the system for messages and dialogs, which the Qt tool has for every text
	NONCLIENTMETRICSW metrics;
	memset(&metrics, 0, sizeof(metrics));
	metrics.cbSize = sizeof(metrics);
	BOOL ok = ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, metrics.cbSize, &metrics, 0);
#if (WINVER >= 0x0600)
	if (!ok)
	{
		// a system older than the structure
		metrics.cbSize = sizeof(metrics) - sizeof(metrics.iPaddedBorderWidth);
		ok = ::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, metrics.cbSize, &metrics, 0);
	}
#endif
	if (!ok)
	{
		nlwarning("Can't read the message font of the system (%s), the dialog has the font of its template", NLMISC::formatErrorMessage(NLMISC::getLastError()).c_str());
		return;
	}

	m_Font.CreateFontIndirect(&metrics.lfMessageFont);

	LOGFONTW title = metrics.lfMessageFont;
	title.lfHeight = MulDiv(title.lfHeight, FORM::TitleFontNumerator, FORM::TitleFontDenominator);
	title.lfWeight = FW_NORMAL;
	title.lfItalic = FALSE;
	m_TitleFont.CreateFontIndirect(&title);
}

// ***************************************************************************

int CFormMetrics::toPixels(int units) const
{
	return MulDiv(units, m_Dpi, 96);
}

// ***************************************************************************

int CFormMetrics::toUnits(int pixels) const
{
	return (pixels * 96 + m_Dpi - 1) / m_Dpi;
}

// ***************************************************************************

void CFormMetrics::setFont(CWnd *window)
{
	if (m_Font.GetSafeHandle() == nullptr)
		return;
	window->SendMessage(WM_SETFONT, (WPARAM)m_Font.GetSafeHandle(), FALSE);
	window->SendMessageToDescendants(WM_SETFONT, (WPARAM)m_Font.GetSafeHandle(), FALSE, TRUE, FALSE);
}

// ***************************************************************************

std::string CFormMetrics::describeFont(HFONT font) const
{
	if (font == nullptr)
		font = (HFONT)::GetStockObject(SYSTEM_FONT);

	// what the system makes of the font
	HDC dc = ::CreateCompatibleDC(nullptr);
	HGDIOBJ old = ::SelectObject(dc, font);
	wchar_t face[LF_FACESIZE];
	face[0] = 0;
	::GetTextFaceW(dc, LF_FACESIZE, face);
	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);
	::SelectObject(dc, old);
	::DeleteDC(dc);

	double points = (double)(tm.tmHeight - tm.tmInternalLeading) * 72.0 / (double)m_Dpi;
	std::string description = NLMISC::toString("%s %g pt", NLMISC::wideToUtf8(face).c_str(), floor(points * 10.0 + 0.5) / 10.0);
	if (tm.tmWeight >= FW_SEMIBOLD)
		description += " bold";
	if (tm.tmItalic)
		description += " italic";
	return description;
}

// ***************************************************************************
// CFormLayout
// ***************************************************************************

CFormLayout::CFormLayout(CWnd *parent, int originX, int originY)
    : m_Parent(parent)
    , m_OriginX(originX)
    , m_OriginY(originY)
{
}

// ***************************************************************************

CSize CFormLayout::measure(CWnd *control, TMeasure how, int widthPixels) const
{
	CString text = getMeasuredText(control);

	HDC dc = ::CreateCompatibleDC(nullptr);
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	HGDIOBJ old = ::SelectObject(dc, font ? (HGDIOBJ)font : ::GetStockObject(SYSTEM_FONT));

	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);

	// a label with SS_NOPREFIX shows its '&', every other control takes it for the mark of a shortcut
	UINT format = DT_CALCRECT | DT_LEFT | DT_TOP;
	if (isClass(control, L"Static") && (control->GetStyle() & SS_NOPREFIX))
		format |= DT_NOPREFIX;

	CRect rect(0, 0, 0, 0);
	if (how == MeasureLine)
	{
		format |= DT_SINGLELINE;
	}
	else
	{
		format |= DT_WORDBREAK;
		rect.right = std::max(widthPixels, 1);
	}
	if (!text.IsEmpty())
		::DrawTextW(dc, text, text.GetLength(), &rect, format);

	::SelectObject(dc, old);
	::DeleteDC(dc);

	// no text takes one line and no width
	return CSize(text.IsEmpty() ? 0 : rect.Width(), std::max((int)rect.Height(), (int)tm.tmHeight));
}

// ***************************************************************************

int CFormLayout::spanPixels(int x, int width) const
{
	return FormMetrics.toPixels(m_OriginX + x + width) - FormMetrics.toPixels(m_OriginX + x);
}

// ***************************************************************************

int CFormLayout::textWidth(CWnd *control) const
{
	return FormMetrics.toUnits(measureLines(control, INT_MAX).cx);
}

// ***************************************************************************

int CFormLayout::textHeight(CWnd *control, int x, int width) const
{
	return FormMetrics.toUnits(measure(control, MeasureWrapped, spanPixels(x, width)).cy);
}

// ***************************************************************************

CSize CFormLayout::labelSizeHint(CWnd *control) const
{
	// What a line and an average character of the font take, in units
	HDC dc = ::CreateCompatibleDC(nullptr);
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	HGDIOBJ old = ::SelectObject(dc, font ? (HGDIOBJ)font : ::GetStockObject(SYSTEM_FONT));
	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);
	::SelectObject(dc, old);
	::DeleteDC(dc);
	int line = FormMetrics.toUnits(tm.tmHeight);
	int tryWidth = 80 * ((tm.tmAveCharWidth * 96) / FormMetrics.getDpi());

	// The rule of a QLabel that wraps its words (QLabelPrivate::sizeForWidth): the text at 80 average characters;
	// when that is fewer than 4 lines and wider than half of it, the text at half of it; when that is one line and
	// wider than a quarter of it, the text at a quarter of it
	CSize pixels = measureLines(control, FormMetrics.toPixels(tryWidth));
	CSize size(FormMetrics.toUnits(pixels.cx), FormMetrics.toUnits(pixels.cy));
	if (size.cy < 4 * line && size.cx > tryWidth / 2)
	{
		pixels = measureLines(control, FormMetrics.toPixels(tryWidth / 2));
		size = CSize(FormMetrics.toUnits(pixels.cx), FormMetrics.toUnits(pixels.cy));
	}
	if (size.cy < 2 * line && size.cx > tryWidth / 4)
	{
		pixels = measureLines(control, FormMetrics.toPixels(tryWidth / 4));
		size = CSize(FormMetrics.toUnits(pixels.cx), FormMetrics.toUnits(pixels.cy));
	}
	return size;
}

// ***************************************************************************

CSize CFormLayout::measureLines(CWnd *control, int widthPixels) const
{
	CString text = getMeasuredText(control);

	// the mark of a shortcut takes no room
	if (!(isClass(control, L"Static") && (control->GetStyle() & SS_NOPREFIX)))
		text.Remove(L'&');

	HDC dc = ::CreateCompatibleDC(nullptr);
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	HGDIOBJ old = ::SelectObject(dc, font ? (HGDIOBJ)font : ::GetStockObject(SYSTEM_FONT));
	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);

	double widest = 0;
	int lines = wrapLines(dc, text, 1.0, widthPixels, widest);

	::SelectObject(dc, old);
	::DeleteDC(dc);
	return CSize((int)widest, lines * tm.tmHeight);
}

// ***************************************************************************

int CFormLayout::designLines(CWnd *control, int width) const
{
	CString text = getMeasuredText(control);
	if (!(isClass(control, L"Static") && (control->GetStyle() & SS_NOPREFIX)))
		text.Remove(L'&');

	// the font of the control, at a size where a pixel is next to nothing
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	LOGFONTW logFont;
	if (font == nullptr || ::GetObjectW(font, sizeof(logFont), &logFont) != sizeof(logFont))
		return measure(control, MeasureWrapped, FormMetrics.toPixels(width)).cy / linePixels(control);

	HDC dc = ::CreateCompatibleDC(nullptr);
	HGDIOBJ old = ::SelectObject(dc, font);
	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);
	int fontPixels = tm.tmHeight - tm.tmInternalLeading;

	logFont.lfHeight = -s_DesignFontSize;
	logFont.lfWidth = 0;
	HFONT designFont = ::CreateFontIndirectW(&logFont);
	::SelectObject(dc, designFont);

	// from the pixels of that size to the units of the form
	double scale = ((double)fontPixels * 96.0 / (double)FormMetrics.getDpi()) / (double)s_DesignFontSize;
	double widest = 0;
	int lines = wrapLines(dc, text, scale, width, widest);

	::SelectObject(dc, old);
	::DeleteDC(dc);
	::DeleteObject(designFont);
	return lines;
}

// ***************************************************************************

int CFormLayout::linePixels(CWnd *control) const
{
	HDC dc = ::CreateCompatibleDC(nullptr);
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	HGDIOBJ old = ::SelectObject(dc, font ? (HGDIOBJ)font : ::GetStockObject(SYSTEM_FONT));
	TEXTMETRICW tm;
	memset(&tm, 0, sizeof(tm));
	::GetTextMetricsW(dc, &tm);
	::SelectObject(dc, old);
	::DeleteDC(dc);
	return std::max((int)tm.tmHeight, 1);
}

// ***************************************************************************

int CFormLayout::fitLines(CWnd *control, int x, int width, int &pixelWidth) const
{
	int line = linePixels(control);
	int wanted = designLines(control, width);
	pixelWidth = spanPixels(x, width);
	int actual = measure(control, MeasureWrapped, pixelWidth).cy / line;
	if (actual < wanted)
	{
		// the Qt tool has a line more: narrower, until the system breaks the text as well
		for (int narrower = pixelWidth - 1; narrower >= pixelWidth - pixelWidth / 16; --narrower)
		{
			int lines = measure(control, MeasureWrapped, narrower).cy / line;
			if (lines >= wanted)
			{
				pixelWidth = narrower;
				return lines;
			}
		}
	}
	else if (actual > wanted)
	{
		// the Qt tool has a line less: wider, as far as the text may go beyond its room
		for (int wider = pixelWidth + 1; wider <= pixelWidth + FormMetrics.toPixels(s_WrapSlack); ++wider)
		{
			int lines = measure(control, MeasureWrapped, wider).cy / line;
			if (lines <= wanted)
			{
				pixelWidth = wider;
				return lines;
			}
		}
	}
	return actual;
}

// ***************************************************************************

int CFormLayout::checkTextIndentPixels(CWnd *control) const
{
	HDC dc = ::CreateCompatibleDC(nullptr);
	HFONT font = (HFONT)control->SendMessage(WM_GETFONT);
	HGDIOBJ old = ::SelectObject(dc, font ? (HGDIOBJ)font : ::GetStockObject(SYSTEM_FONT));

	// the box of the classic look, or the one of the theme
	int box = MulDiv(12, FormMetrics.getDpi(), 96) + 1;
	HTHEME theme = ::OpenThemeData(control->GetSafeHwnd(), L"BUTTON");
	if (theme)
	{
		UINT type = control->GetStyle() & BS_TYPEMASK;
		bool radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
		SIZE size;
		if (SUCCEEDED(::GetThemePartSize(theme, dc, radio ? s_ThemePartRadioButton : s_ThemePartCheckBox, s_ThemeStateUncheckedNormal, nullptr, TS_DRAW, &size)))
			box = size.cx;
		::CloseThemeData(theme);
	}

	// the system leaves half the width of a '0' between the box and the text
	int zero = 0;
	::GetCharWidth32W(dc, L'0', L'0', &zero);

	::SelectObject(dc, old);
	::DeleteDC(dc);
	return box + zero / 2;
}

// ***************************************************************************

int CFormLayout::checkHeight(CWnd *control, int x, int width) const
{
	// the text wraps in the room the Qt tool has for it
	int pixelWidth;
	return FormMetrics.toUnits(fitLines(control, x + FORM::CheckTextIndent, width - FORM::CheckTextIndent, pixelWidth) * linePixels(control));
}

// ***************************************************************************

int CFormLayout::buttonWidth(CWnd *control) const
{
	return std::max(FORM::ButtonWidth, textWidth(control) + FORM::ButtonTextMargin);
}

// ***************************************************************************

void CFormLayout::setCell(CWnd *control, int x, int y, int width, int height)
{
	s_Cells[control->GetSafeHwnd()] = CRect(m_OriginX + x, m_OriginY + y, m_OriginX + x + width, m_OriginY + y + height);
}

// ***************************************************************************

void CFormLayout::move(CWnd *control, const CRect &pixels)
{
	control->SetWindowPos(nullptr, pixels.left, pixels.top, pixels.Width(), pixels.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
}

// ***************************************************************************

void CFormLayout::place(CWnd *control, int x, int y, int width, int height)
{
	setCell(control, x, y, width, height);

	// every border where the Qt tool has it: the place in the dialog is scaled, not the size
	CRect pixels;
	pixels.left = FormMetrics.toPixels(m_OriginX + x) - FormMetrics.toPixels(m_OriginX);
	pixels.top = FormMetrics.toPixels(m_OriginY + y) - FormMetrics.toPixels(m_OriginY);
	pixels.right = FormMetrics.toPixels(m_OriginX + x + width) - FormMetrics.toPixels(m_OriginX);
	pixels.bottom = FormMetrics.toPixels(m_OriginY + y + height) - FormMetrics.toPixels(m_OriginY);
	move(control, pixels);
}

// ***************************************************************************

void CFormLayout::placeLabel(CWnd *control, int x, int y, int width, int height)
{
	place(control, x, y, width, height);

	// a label of the system starts its text at its top: it gets the height of its text, in the middle of the cell
	CRect pixels;
	control->GetWindowRect(&pixels);
	m_Parent->ScreenToClient(&pixels);
	int textPixels = measure(control, MeasureWrapped, pixels.Width()).cy;
	if (textPixels < pixels.Height())
	{
		pixels.top += (pixels.Height() - textPixels) / 2;
		pixels.bottom = pixels.top + textPixels;
		move(control, pixels);
	}
}

// ***************************************************************************

int CFormLayout::placeText(CWnd *control, int x, int y, int width)
{
	int pixelWidth;
	int height = FormMetrics.toUnits(fitLines(control, x, width, pixelWidth) * linePixels(control));
	place(control, x, y, width, height);

	// the width at which the text takes the lines it has in the Qt tool
	CRect pixels;
	control->GetWindowRect(&pixels);
	m_Parent->ScreenToClient(&pixels);
	if (pixels.Width() != pixelWidth)
	{
		pixels.right = pixels.left + pixelWidth;
		move(control, pixels);
	}
	return height;
}

// ***************************************************************************

int CFormLayout::placeCheck(CWnd *control, int x, int y, int width)
{
	int pixelWidth;
	int height = FormMetrics.toUnits(fitLines(control, x + FORM::CheckTextIndent, width - FORM::CheckTextIndent, pixelWidth) * linePixels(control));
	place(control, x, y, width, height);

	// The system has the text nearer to the box than the Qt tool: the control is as wide as its box and the room
	// the Qt tool has for the text, so that the text wraps at the same words
	CRect pixels;
	control->GetWindowRect(&pixels);
	m_Parent->ScreenToClient(&pixels);
	pixels.right = pixels.left + checkTextIndentPixels(control) + pixelWidth;
	move(control, pixels);
	return height;
}

// ***************************************************************************

void CFormLayout::placeCombo(CWnd *control, int x, int y, int width, int height)
{
	place(control, x, y, width, height);

	CRect pixels;
	control->GetWindowRect(&pixels);
	m_Parent->ScreenToClient(&pixels);

	// The height of the field follows the height of its item. What the field has around its item is known once
	// it has one.
	// (the list keeps the height of its own when it is given another one: what it was given is not what it has)
	int wanted = FormMetrics.toPixels(m_OriginY + y + height) - FormMetrics.toPixels(m_OriginY + y);
	int itemHeight = (int)control->SendMessage(CB_GETITEMHEIGHT, (WPARAM)-1, 0);
	if (itemHeight != CB_ERR && pixels.Height() != wanted)
	{
		int frame = pixels.Height() - itemHeight;
		if (wanted > frame)
			control->SendMessage(CB_SETITEMHEIGHT, (WPARAM)-1, wanted - frame);
	}
}

// ***************************************************************************

void CFormLayout::placeSlider(CWnd *control, int x, int y, int width, int height)
{
	place(control, x, y, width, height);

	// The thumb is as long as the slider of the Qt tool is high. The control is higher than that, for the thumb
	// to be whole.
	CRect pixels;
	control->GetWindowRect(&pixels);
	m_Parent->ScreenToClient(&pixels);
	control->SendMessage(TBM_SETTHUMBLENGTH, pixels.Height(), 0);
	int around = FormMetrics.toPixels(s_SliderAround);
	pixels.InflateRect(0, around);
	move(control, pixels);

	// The groove of a slider of the system starts inside the control, the one of the Qt tool at its border: the
	// control is as much wider as it takes for its groove to be where the Qt tool has it
	CRect client;
	control->GetClientRect(&client);
	CRect channel(0, 0, 0, 0);
	control->SendMessage(TBM_GETCHANNELRECT, 0, (LPARAM)&channel);
	if (channel.Width() > 0)
	{
		pixels.left -= channel.left - client.left;
		pixels.right += client.right - channel.right;
		move(control, pixels);
	}
}

// ***************************************************************************

bool CFormLayout::getCell(HWND control, CRect &cell)
{
	std::map<HWND, CRect>::const_iterator it = s_Cells.find(control);
	if (it == s_Cells.end())
		return false;
	cell = it->second;
	return true;
}

// ***************************************************************************

void CFormLayout::forget(CWnd *window)
{
	HWND hwnd = window->GetSafeHwnd();
	std::map<HWND, CRect>::iterator it = s_Cells.begin();
	while (it != s_Cells.end())
	{
		if (it->first == hwnd || ::IsChild(hwnd, it->first))
			s_Cells.erase(it++);
		else
			++it;
	}
}

// ***************************************************************************
