/**
 * \file hidden_window.h
 * \brief A native window that is never shown, for the tests that draw with a driver.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#ifndef NL_MATERIAL_EDITOR_HIDDEN_WINDOW_H
#define NL_MATERIAL_EDITOR_HIDDEN_WINDOW_H

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

/// A top level window that is never shown, with a child window the driver draws into: the shape of
/// the native widget of the view inside the editor's window. The class is the plain kind Qt gives a
/// native widget (no CS_OWNDC).
class CHiddenWindow
{
public:
	CHiddenWindow(int width, int height)
	{
		WNDCLASSEXW windowClass = {};
		windowClass.cbSize = sizeof(windowClass);
		windowClass.style = CS_DBLCLKS;
		windowClass.lpfnWndProc = DefWindowProcW;
		windowClass.hInstance = GetModuleHandleW(nullptr);
		windowClass.lpszClassName = L"nl_material_editor_test_window";
		RegisterClassExW(&windowClass);
		// no WS_VISIBLE on the top level window, and nothing ever shows it
		m_TopLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
		    nullptr, nullptr, windowClass.hInstance, nullptr);
		if (m_TopLevel)
			m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width,
			    height, m_TopLevel, nullptr, windowClass.hInstance, nullptr);
	}
	~CHiddenWindow()
	{
		if (m_TopLevel)
			DestroyWindow(m_TopLevel);
	}
	bool isValid() const { return m_Child != nullptr && !IsWindowVisible(m_TopLevel); }
	nlWindow child() const { return m_Child; }

private:
	HWND m_TopLevel = nullptr;
	HWND m_Child = nullptr;
};

#endif

#endif // NL_MATERIAL_EDITOR_HIDDEN_WINDOW_H
