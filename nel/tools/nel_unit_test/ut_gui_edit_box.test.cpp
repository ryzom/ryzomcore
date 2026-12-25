// NeL - MMORPG Framework <https://wiki.ryzom.dev/>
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

#include <gtest/gtest.h>

#include <string>

#include <nel/misc/types_nl.h>
#include <nel/gui/group_editbox.h>
#include <nel/gui/widget_manager.h>

using NLGUI::CGroupEditBox;

// The edit boxes of these tests are never set up: they have a text, a cursor and a selection, and no view to show them
class CUTGuiEditBox : public testing::Test
{
protected:
	void SetUp() NL_OVERRIDE
	{
		// never released: the widget manager is made once in a process, an edit box asks it who has the keyboard
		NLGUI::CWidgetManager::getInstance();
	}
};

TEST_F(CUTGuiEditBox, cutSelection)
{
	CGroupEditBox box((NLGUI::CViewBase::TCtorParam()));
	box.setInputString("abcdef");
	box.setSelectionAll();
	box.setCursorPos(2);
	// the selection is from its start, 0, to the cursor
	box.cutSelection();
	EXPECT_EQ("cdef", box.getInputString());
	EXPECT_EQ(0, box.getCursorPos());
	EXPECT_TRUE(CGroupEditBox::getCurrSelection() == NULL);
}

// A text set while the box holds a selection can end before the selection does
TEST_F(CUTGuiEditBox, cutSelectionAfterShorterText)
{
	CGroupEditBox box((NLGUI::CViewBase::TCtorParam()));
	box.setInputString("abcdef");
	box.setSelectionAll();
	CGroupEditBox::setSelectCursorPos(6);
	box.setCursorPos(2);
	// the selection is "cdef"; the cursor is inside the new text, the other end of the selection is past it
	box.setInputString("abc");
	box.cutSelection();
	EXPECT_EQ("ab", box.getInputString());
	EXPECT_EQ(2, box.getCursorPos());
	EXPECT_TRUE(CGroupEditBox::getCurrSelection() == NULL);
}

// The selection another box holds is no selection of this text
TEST_F(CUTGuiEditBox, cutSelectionOfAnotherBox)
{
	CGroupEditBox box((NLGUI::CViewBase::TCtorParam()));
	CGroupEditBox other((NLGUI::CViewBase::TCtorParam()));
	box.setInputString("abcdef");
	box.setCursorPos(4);
	other.setInputString("0123456789");
	other.setSelectionAll();
	ASSERT_TRUE(CGroupEditBox::getCurrSelection() == &other);

	box.cutSelection();
	EXPECT_EQ("abcdef", box.getInputString());
	EXPECT_EQ(4, box.getCursorPos());
	EXPECT_EQ("0123456789", other.getInputString());
	// and it ends, as it does when the box that holds it cuts it
	EXPECT_TRUE(CGroupEditBox::getCurrSelection() == NULL);
}

// A box that holds no selection, or an empty one, copies nothing: the clipboard is the driver's, and there is no driver
// here, so a copy that went on to the clipboard would end the test program
TEST_F(CUTGuiEditBox, copyWithoutSelection)
{
	CGroupEditBox box((NLGUI::CViewBase::TCtorParam()));
	CGroupEditBox other((NLGUI::CViewBase::TCtorParam()));
	box.setInputString("abcdef");
	box.setCursorPos(4);

	// no box holds a selection
	ASSERT_TRUE(CGroupEditBox::getCurrSelection() == NULL);
	box.copy();

	// another box holds it
	other.setInputString("0123456789");
	other.setSelectionAll();
	box.copy();

	// this box holds an empty one, as the box that has the focus does
	box.setSelectionAll();
	CGroupEditBox::setSelectCursorPos(4);
	box.setCursorPos(4);
	ASSERT_TRUE(CGroupEditBox::getCurrSelection() == &box);
	box.copy();

	// and one that a shorter text has left empty
	CGroupEditBox::setSelectCursorPos(6);
	box.setInputString("abcd");
	box.copy();

	EXPECT_EQ("abcd", box.getInputString());
}
