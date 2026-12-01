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

#include <cstdio>

namespace Localize {

// ***************************************************************************

namespace {

bool s_Headless = false;

/// The text key of each control that has one
std::map<HWND, std::string> s_Keys;

/// The texts the buttons of the message box that opens get
HHOOK s_MessageBoxHook = NULL;
std::wstring s_ButtonOK;
std::wstring s_ButtonYes;
std::wstring s_ButtonNo;

bool isGroupBox(HWND window)
{
	wchar_t className[64];
	if (!::GetClassNameW(window, className, 64) || _wcsicmp(className, L"Button") != 0)
		return false;
	return (::GetWindowLongW(window, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX;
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

/// The message box of the system has the button texts of the system, in its language. The texts of the game go
/// on its buttons when it appears.
LRESULT CALLBACK messageBoxProc(int code, WPARAM wParam, LPARAM lParam)
{
	if (code == HCBT_ACTIVATE)
	{
		HWND box = (HWND)wParam;
		if (!s_ButtonOK.empty() && ::GetDlgItem(box, IDOK))
			::SetDlgItemTextW(box, IDOK, s_ButtonOK.c_str());
		if (!s_ButtonYes.empty() && ::GetDlgItem(box, IDYES))
			::SetDlgItemTextW(box, IDYES, s_ButtonYes.c_str());
		if (!s_ButtonNo.empty() && ::GetDlgItem(box, IDNO))
			::SetDlgItemTextW(box, IDNO, s_ButtonNo.c_str());
	}
	return ::CallNextHookEx(s_MessageBoxHook, code, wParam, lParam);
}

int messageBox(CWnd *parent, const std::wstring &message, const std::wstring &title, UINT type)
{
	s_MessageBoxHook = ::SetWindowsHookExW(WH_CBT, messageBoxProc, NULL, ::GetCurrentThreadId());
	int result = ::MessageBoxW(parent ? parent->GetSafeHwnd() : NULL, message.c_str(), title.c_str(), type);
	if (s_MessageBoxHook)
	{
		::UnhookWindowsHookEx(s_MessageBoxHook);
		s_MessageBoxHook = NULL;
	}
	return result;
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

bool question(CWnd *parent, const std::wstring &message)
{
	if (s_Headless)
	{
		nlinfo("Question answered with yes: %s", NLMISC::wideToUtf8(message).c_str());
		return true;
	}

	s_ButtonOK.clear();
	s_ButtonYes = text("uiYes");
	s_ButtonNo = text("uiNo");
	return messageBox(parent, message, plainText("uiConfigTitle"), MB_YESNO | MB_ICONQUESTION) == IDYES;
}

// ***************************************************************************

void error(CWnd *parent, const std::wstring &message, bool localized)
{
	nlwarning("%s", NLMISC::wideToUtf8(message).c_str());
	if (s_Headless)
	{
		// there may be no log file: the tool writes none while it only renders its pages
		fprintf(stderr, "%s\n", NLMISC::wideToUtf8(message).c_str());
		return;
	}

	// before the texts of the game are loaded, the message box is the one of the system as it is
	s_ButtonOK = localized ? text("uiConfigOK") : std::wstring();
	s_ButtonYes.clear();
	s_ButtonNo.clear();
	messageBox(parent, message, localized ? plainText("uiConfigTitle") : std::wstring(L"Ryzom Configuration"), MB_OK | MB_ICONWARNING);
}

// ***************************************************************************

} /* namespace Localize */
