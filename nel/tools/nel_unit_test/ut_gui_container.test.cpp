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

#include <nel/misc/types_nl.h>
#include <nel/gui/group_container.h>
#include <nel/gui/widget_manager.h>

using namespace NLGUI;

namespace {

const THotSpot ResizerPositions[] = { Hotspot_BL, Hotspot_BM, Hotspot_BR, Hotspot_ML, Hotspot_MR, Hotspot_TL, Hotspot_TM, Hotspot_TR };
const uint NumResizerPositions = sizeof(ResizerPositions) / sizeof(ResizerPositions[0]);

}

// A container that is never set up, with the sizes its window can take, and one resizer on it
class CUTGuiContainer : public testing::Test
{
protected:
	CUTGuiContainer()
	    : m_Container(NULL)
	    , m_Resizer(NULL)
	{
	}

	void SetUp() NL_OVERRIDE
	{
		// never released: the widget manager is made once in a process
		CWidgetManager::getInstance();
		m_Container = new CGroupContainer(CViewBase::TCtorParam());
		m_Resizer = new CCtrlResizer(CViewBase::TCtorParam());
		m_Resizer->setParent(m_Container);
	}

	void TearDown() NL_OVERRIDE
	{
		delete m_Resizer;
		delete m_Container;
	}

	void setSizes(sint32 minW, sint32 maxW, sint32 minH, sint32 maxH)
	{
		m_Container->setPopupMinW(minW);
		m_Container->setPopupMaxW(maxW);
		m_Container->setPopupMinH(minH);
		m_Container->setPopupMaxH(maxH);
	}

	THotSpot realPos(THotSpot pos)
	{
		m_Resizer->setResizerPos(pos);
		return m_Resizer->getRealResizerPos();
	}

	CGroupContainer *m_Container;
	CCtrlResizer *m_Resizer;
};

TEST_F(CUTGuiContainer, resizerOfBothDirections)
{
	setSizes(100, 400, 50, 300);
	for (uint i = 0; i < NumResizerPositions; ++i)
		EXPECT_EQ(ResizerPositions[i], realPos(ResizerPositions[i]));
}

// A window of one height is resized by its left and right edges and corners, as by the middle of those edges: the pointer
// takes its cursor from this position, and knows the corners and the middles of the edges only
TEST_F(CUTGuiContainer, resizerOfFixedHeight)
{
	setSizes(100, 400, 200, 200);
	EXPECT_EQ(Hotspot_ML, realPos(Hotspot_BL));
	EXPECT_EQ(Hotspot_ML, realPos(Hotspot_ML));
	EXPECT_EQ(Hotspot_ML, realPos(Hotspot_TL));
	EXPECT_EQ(Hotspot_MR, realPos(Hotspot_BR));
	EXPECT_EQ(Hotspot_MR, realPos(Hotspot_MR));
	EXPECT_EQ(Hotspot_MR, realPos(Hotspot_TR));
	// the top and bottom edges resize nothing
	EXPECT_EQ(Hotspot_MM, realPos(Hotspot_BM));
	EXPECT_EQ(Hotspot_MM, realPos(Hotspot_TM));
}

TEST_F(CUTGuiContainer, resizerOfFixedWidth)
{
	setSizes(250, 250, 50, 300);
	EXPECT_EQ(Hotspot_BM, realPos(Hotspot_BL));
	EXPECT_EQ(Hotspot_BM, realPos(Hotspot_BM));
	EXPECT_EQ(Hotspot_BM, realPos(Hotspot_BR));
	EXPECT_EQ(Hotspot_TM, realPos(Hotspot_TL));
	EXPECT_EQ(Hotspot_TM, realPos(Hotspot_TM));
	EXPECT_EQ(Hotspot_TM, realPos(Hotspot_TR));
	// the left and right edges resize nothing
	EXPECT_EQ(Hotspot_MM, realPos(Hotspot_ML));
	EXPECT_EQ(Hotspot_MM, realPos(Hotspot_MR));
}

TEST_F(CUTGuiContainer, resizerOfFixedSize)
{
	setSizes(250, 250, 200, 200);
	for (uint i = 0; i < NumResizerPositions; ++i)
		EXPECT_EQ(Hotspot_MM, realPos(ResizerPositions[i]));
}

// The resizer of the maximum height of a container is not one of the height of its window
TEST_F(CUTGuiContainer, resizerOfMaxHeight)
{
	setSizes(100, 400, 200, 200);
	m_Resizer->IsMaxH = true;
	EXPECT_EQ(Hotspot_BM, realPos(Hotspot_BM));
	EXPECT_EQ(Hotspot_TR, realPos(Hotspot_TR));
}
