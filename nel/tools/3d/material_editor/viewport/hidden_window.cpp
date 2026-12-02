/**
 * \file hidden_window.cpp
 * \brief See hidden_window.h.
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

#include "viewport/hidden_window.h"

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

CHiddenWindow::CHiddenWindow(int width, int height)
    : m_TopLevel(EmptyWindow)
    , m_Child(EmptyWindow)
{
#ifdef NL_OS_WINDOWS
	WNDCLASSEXW windowClass = {};
	windowClass.cbSize = sizeof(windowClass);
	// the plain kind of class Qt gives a native widget (no CS_OWNDC)
	windowClass.style = CS_DBLCLKS;
	windowClass.lpfnWndProc = DefWindowProcW;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = L"nl_material_editor_hidden_window";
	RegisterClassExW(&windowClass);
	// no WS_VISIBLE on the top level window, and nothing ever shows it
	HWND topLevel = CreateWindowExW(WS_EX_NOACTIVATE, windowClass.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, width + 64, height + 64,
	    nullptr, nullptr, windowClass.hInstance, nullptr);
	m_TopLevel = topLevel;
	if (topLevel)
		m_Child = CreateWindowExW(0, windowClass.lpszClassName, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, width, height,
		    topLevel, nullptr, windowClass.hInstance, nullptr);
	if (!m_Child)
		m_Error = NLMISC::toString("The hidden window of the view could not be made (error %u).", (uint)GetLastError());
#else
	(void)width;
	(void)height;
	m_Error = "A hidden native window for the view is made on Windows only: this platform shows the view in the editor's window only.";
#endif
}

CHiddenWindow::~CHiddenWindow()
{
#ifdef NL_OS_WINDOWS
	if (m_TopLevel)
		DestroyWindow((HWND)m_TopLevel);
#endif
}

bool CHiddenWindow::isValid() const
{
#ifdef NL_OS_WINDOWS
	return m_Child != nullptr && !IsWindowVisible((HWND)m_TopLevel);
#else
	return false;
#endif
}

void CHiddenWindow::resize(int width, int height)
{
#ifdef NL_OS_WINDOWS
	if (!m_Child)
		return;
	SetWindowPos((HWND)m_TopLevel, nullptr, 0, 0, width + 64, height + 64, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos((HWND)m_Child, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#else
	(void)width;
	(void)height;
#endif
}
