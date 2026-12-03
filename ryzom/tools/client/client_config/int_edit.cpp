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
#include "int_edit.h"

// ***************************************************************************

// clang-format off
BEGIN_MESSAGE_MAP(CIntEdit, CEdit)
	ON_WM_CHAR()
	ON_MESSAGE(WM_PASTE, OnPaste)
END_MESSAGE_MAP()
// clang-format on

// ***************************************************************************

CIntEdit::CIntEdit()
    : m_MaxDigits(5)
    , m_AllowNegative(false)
{
}

// ***************************************************************************

void CIntEdit::setRange(uint maxDigits, bool allowNegative)
{
	m_MaxDigits = maxDigits;
	m_AllowNegative = allowNegative;
}

// ***************************************************************************

sint32 CIntEdit::getValue() const
{
	CString text;
	GetWindowText(text);
	sint32 value = 0;
	if (!NLMISC::fromString(NLMISC::wideToUtf8((LPCWSTR)text), value))
		value = 0;
	return value;
}

// ***************************************************************************

void CIntEdit::setValue(sint32 value)
{
	CString text;
	text.Format(L"%d", value);
	SetWindowText(text);
}

// ***************************************************************************

bool CIntEdit::isValid(const CString &text) const
{
	int i = 0;
	if (m_AllowNegative && text.GetLength() > 0 && text[0] == L'-')
		++i;
	if (text.GetLength() - i > (int)m_MaxDigits)
		return false;
	for (; i < text.GetLength(); ++i)
	{
		if (text[i] < L'0' || text[i] > L'9')
			return false;
	}
	return true;
}

// ***************************************************************************

void CIntEdit::OnChar(UINT nChar, UINT nRepCnt, UINT nFlags)
{
	// the keys that are no characters (backspace, copy, paste...) are for the field
	if (nChar >= 0x20)
	{
		// the text as it would be with the character
		CString text;
		GetWindowText(text);
		int start, end;
		GetSel(start, end);
		CString candidate = text.Left(start) + (wchar_t)nChar + text.Mid(end);
		if (!isValid(candidate))
			return;
	}
	CEdit::OnChar(nChar, nRepCnt, nFlags);
}

// ***************************************************************************

LRESULT CIntEdit::OnPaste(WPARAM /* wParam */, LPARAM /* lParam */)
{
	// the text of the clipboard goes in when the field is a number with it
	CString pasted;
	if (::OpenClipboard(m_hWnd))
	{
		HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
		if (data)
		{
			const wchar_t *clipboardText = (const wchar_t *)::GlobalLock(data);
			if (clipboardText)
			{
				pasted = clipboardText;
				::GlobalUnlock(data);
			}
		}
		::CloseClipboard();
	}
	pasted.Trim();
	if (pasted.IsEmpty())
		return 0;

	CString text;
	GetWindowText(text);
	int start, end;
	GetSel(start, end);
	if (isValid(text.Left(start) + pasted + text.Mid(end)))
		ReplaceSel(pasted, TRUE);
	return 0;
}

// ***************************************************************************
