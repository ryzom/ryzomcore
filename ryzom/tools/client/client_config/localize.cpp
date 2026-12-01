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
#include "localize.h"

#include "client_config_common/localization.h"

namespace Localize {

// ***************************************************************************

namespace {

bool s_Headless = false;
bool s_OtherDesktop = false;

/// The text key of each control that has one
std::map<HWND, std::string> s_Keys;

/// A message box of the system that is opening, with the texts of the game for its buttons
struct CMessageBoxTexts
{
	CMessageBoxTexts()
	    : Hook(nullptr)
	    , Owner(nullptr)
	{
	}
	HHOOK Hook;
	HWND Owner;
	std::wstring OK;
	std::wstring Yes;
	std::wstring No;
};

/// The box that is opening, nullptr once it is there: the hook of a thread has no argument of its own
CMessageBoxTexts *s_OpeningBox = nullptr;

bool isClass(HWND window, const wchar_t *name)
{
	wchar_t className[64];
	return ::GetClassNameW(window, className, 64) && _wcsicmp(className, name) == 0;
}

bool isGroupBox(HWND window)
{
	return isClass(window, L"Button") && (::GetWindowLongW(window, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
}

void registerKey(HWND window)
{
	// a key is a word that starts with "ui", as the entries of the texts of the game do
	wchar_t caption[128];
	int length = ::GetWindowTextW(window, caption, 128);
	if (length < 3 || caption[0] != L'u' || caption[1] != L'i')
		return;
	for (int i = 0; i < length; ++i)
	{
		if (caption[i] > 127 || !isalnum(caption[i]))
			return;
	}
	s_Keys[window] = NLMISC::wideToUtf8(caption);
}

BOOL CALLBACK registerKeyProc(HWND window, LPARAM /* lParam */)
{
	registerKey(window);
	return TRUE;
}

void applyTo(HWND window)
{
	std::map<HWND, std::string>::const_iterator it = s_Keys.find(window);
	if (it == s_Keys.end())
		return;

	// the title of a group box is no shortcut
	std::wstring value = isGroupBox(window) ? plainText(it->second.c_str()) : text(it->second.c_str());
	::SetWindowTextW(window, value.c_str());
}

BOOL CALLBACK applyProc(HWND window, LPARAM /* lParam */)
{
	applyTo(window);
	return TRUE;
}

/**
 * The message box of the system has the button texts of the system, in its language. The texts of the game go on
 * its buttons when it appears: it is the first dialog that is activated after MessageBox is called, and the hook
 * goes with it, so that no other window is ever taken for the box (the buttons of the tool have ids of their own,
 * but the dialog that gets the keyboard back when the box closes is a dialog as well).
 */
LRESULT CALLBACK messageBoxProc(int code, WPARAM wParam, LPARAM lParam)
{
	CMessageBoxTexts *box = s_OpeningBox;
	if (box == nullptr)
		return ::CallNextHookEx(nullptr, code, wParam, lParam);

	HHOOK hook = box->Hook;
	HWND window = (HWND)wParam;
	if (code != HCBT_ACTIVATE || window == box->Owner || !isClass(window, L"#32770"))
		return ::CallNextHookEx(hook, code, wParam, lParam);

	if (!box->OK.empty())
	{
		// the only button of a box is its OK button under the id of Cancel
		if (::GetDlgItem(window, IDOK))
			::SetDlgItemTextW(window, IDOK, box->OK.c_str());
		else if (::GetDlgItem(window, IDCANCEL))
			::SetDlgItemTextW(window, IDCANCEL, box->OK.c_str());
	}
	if (!box->Yes.empty() && ::GetDlgItem(window, IDYES))
		::SetDlgItemTextW(window, IDYES, box->Yes.c_str());
	if (!box->No.empty() && ::GetDlgItem(window, IDNO))
		::SetDlgItemTextW(window, IDNO, box->No.c_str());

	// the box is there
	s_OpeningBox = nullptr;
	box->Hook = nullptr;
	LRESULT result = ::CallNextHookEx(hook, code, wParam, lParam);
	::UnhookWindowsHookEx(hook);
	return result;
}

int messageBox(CWnd *parent, const std::wstring &message, const std::wstring &title, UINT type, CMessageBoxTexts &box)
{
	// a box that opens while another one is (a message of the tool while it asks something) has its own
	CMessageBoxTexts *previous = s_OpeningBox;
	box.Owner = parent ? parent->GetSafeHwnd() : nullptr;
	s_OpeningBox = &box;
	box.Hook = ::SetWindowsHookExW(WH_CBT, messageBoxProc, nullptr, ::GetCurrentThreadId());
	int result = ::MessageBoxW(box.Owner, message.c_str(), title.c_str(), type);
	if (box.Hook)
	{
		::UnhookWindowsHookEx(box.Hook);
		box.Hook = nullptr;
	}
	s_OpeningBox = previous;
	return result;
}

/// On another virtual desktop a box without a window of the tool to own it would show on the desktop shown
bool hasNoDesktop(CWnd *parent)
{
	return s_OtherDesktop && (parent == nullptr || parent->GetSafeHwnd() == nullptr || !parent->IsWindowVisible());
}

} /* anonymous namespace */

// ***************************************************************************

std::wstring text(const char *key)
{
	return NLMISC::utf8ToWide(CLIENT_CONFIG::getText(key));
}

// ***************************************************************************

std::wstring plainText(const char *key)
{
	// "OK(&O)" of the languages that do not write with the letters of the shortcuts, then the mark itself
	std::wstring result = text(key);
	std::wstring::size_type pos = 0;
	while ((pos = result.find(L"(&", pos)) != std::wstring::npos)
	{
		if (pos + 3 < result.size() && result[pos + 3] == L')')
			result.erase(pos, 4);
		else
			pos += 2;
	}
	pos = 0;
	while ((pos = result.find(L'&', pos)) != std::wstring::npos)
		result.erase(pos, 1);
	return result;
}

// ***************************************************************************

void registerKeys(CWnd *root)
{
	registerKey(root->GetSafeHwnd());
	::EnumChildWindows(root->GetSafeHwnd(), registerKeyProc, 0);
}

// ***************************************************************************

void unregisterKeys(CWnd *root)
{
	HWND hwnd = root->GetSafeHwnd();
	std::map<HWND, std::string>::iterator it = s_Keys.begin();
	while (it != s_Keys.end())
	{
		if (it->first == hwnd || ::IsChild(hwnd, it->first))
			s_Keys.erase(it++);
		else
			++it;
	}
}

// ***************************************************************************

void apply(CWnd *root)
{
	applyTo(root->GetSafeHwnd());
	::EnumChildWindows(root->GetSafeHwnd(), applyProc, 0);
}

// ***************************************************************************

void setHeadless(bool headless)
{
	s_Headless = headless;
}

// ***************************************************************************

bool isHeadless()
{
	return s_Headless;
}

// ***************************************************************************

void setOtherDesktop(bool otherDesktop)
{
	s_OtherDesktop = otherDesktop;
}

// ***************************************************************************

bool question(CWnd *parent, const std::wstring &message)
{
	if (s_Headless)
	{
		nlinfo("Question answered with yes: %s", NLMISC::wideToUtf8(message).c_str());
		return true;
	}
	if (hasNoDesktop(parent))
	{
		nlwarning("A question for the user, not shown on the desktop shown, answered no: %s", NLMISC::wideToUtf8(message).c_str());
		return false;
	}

	CMessageBoxTexts box;
	box.Yes = text("uiYes");
	box.No = text("uiNo");
	return messageBox(parent, message, plainText("uiConfigTitle"), MB_YESNO | MB_ICONQUESTION, box) == IDYES;
}

// ***************************************************************************

void error(CWnd *parent, const std::wstring &message, bool localized)
{
	nlwarning("%s", NLMISC::wideToUtf8(message).c_str());
	if (s_Headless || hasNoDesktop(parent))
	{
		// there may be no log file: the tool writes none while it only renders its pages
		fprintf(stderr, "%s\n", NLMISC::wideToUtf8(message).c_str());
		return;
	}

	// before the texts of the game are loaded, the message box is the one of the system as it is
	CMessageBoxTexts box;
	if (localized)
		box.OK = text("uiConfigOK");
	messageBox(parent, message, localized ? plainText("uiConfigTitle") : std::wstring(L"Ryzom Configuration"), MB_OK | MB_ICONWARNING, box);
}

// ***************************************************************************

} /* namespace Localize */
