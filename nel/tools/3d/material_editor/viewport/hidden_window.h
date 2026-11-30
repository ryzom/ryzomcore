/**
 * \file hidden_window.h
 * \brief A native window that is never shown, for the 3D view on a Qt platform without native windows.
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

#include <string>

/**
 * A top level window that is never shown, with a child window a driver draws into: the shape of
 * the native widget of the view inside the editor's window. The tests and the --offscreen runs of
 * the editor draw with a real driver this way and read the frames back; nothing appears on the
 * desktop. Only Windows has it: elsewhere isValid() is false and error() says so.
 */
class CHiddenWindow
{
public:
	CHiddenWindow(int width, int height);
	~CHiddenWindow();

	/// The child window exists and its top level window is not visible.
	bool isValid() const;
	const std::string &error() const { return m_Error; }
	/// The window the driver draws into; null when not valid.
	nlWindow child() const { return m_Child; }
	/// The size of the child window in pixels.
	void resize(int width, int height);

private:
	nlWindow m_TopLevel;
	nlWindow m_Child;
	std::string m_Error;
};

#endif // NL_MATERIAL_EDITOR_HIDDEN_WINDOW_H
