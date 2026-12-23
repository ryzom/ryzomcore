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

#include "std3d.h"
#include "nel/3d/texture_tile.h"

using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {

// ***************************************************************************
CTile256Layout::CTile256Layout()
    : m_Count(0)
    , m_Next(0)
{
	for (uint i = 0; i < NumTiles; ++i)
		m_MiddleDoubled[i] = true;
}

// ***************************************************************************
void CTile256Layout::tileLoaded(bool middleDoubled)
{
	CAutoMutex<CMutex> lock(m_Mutex);
	m_MiddleDoubled[m_Next] = middleDoubled;
	m_Next = (m_Next + 1) % NumTiles;
	if (m_Count < NumTiles)
		++m_Count;
}

// ***************************************************************************
void CTile256Layout::reset()
{
	CAutoMutex<CMutex> lock(m_Mutex);
	m_Count = 0;
	m_Next = 0;
}

// ***************************************************************************
bool CTile256Layout::isOldMapping() const
{
	CAutoMutex<CMutex> lock(m_Mutex);
	for (uint i = 0; i < m_Count; ++i)
	{
		if (!m_MiddleDoubled[i])
			return true;
	}
	return false;
}

// ***************************************************************************
CTextureTile::CTextureTile(const std::string &fileName, CTileBands::TKind kind, CTile256Layout *layout)
    : CTextureFile(fileName)
    , m_Kind(kind)
    , m_Layout(layout)
    , m_MiddleKnown(false)
    , m_MiddleDoubled(false)
{
}

// ***************************************************************************
void CTextureTile::tileLoadedAgain()
{
	if (m_Layout && m_MiddleKnown)
		m_Layout->tileLoaded(m_MiddleDoubled);
}

// ***************************************************************************
void CTextureTile::tellIfNotRead()
{
	if (m_Kind != CTileBands::Tile256 || !m_Layout || m_MiddleKnown)
		return;
	doGenerate(false);
	release();
}

// ***************************************************************************
void CTextureTile::doGenerate(bool async)
{
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/

	// as CTextureFile, with the bands added before the size is checked
	loadBitmapFromFile(*this, getFileName(), async, getMipMapSkipAtLoad(), getUntrustedMaxSize());

	// a source file as it is authored: add its repeated lines
	if (getPixelFormat() == CBitmap::RGBA && getMipMapCount() == 1)
	{
		uint scale;
		bool withBands;
		if (CTileBands::getLayout(m_Kind, getWidth(), getHeight(), scale, withBands) && !withBands)
			CTileBands::addBands(*this, m_Kind, scale);
	}

	checkBitmapPowerOf2(*this, getFileName(), getEnlargeCanvasNonPOW2Tex());

	// tell the landscape what this 256 is like
	m_MiddleKnown = false;
	if (m_Kind == CTileBands::Tile256 && m_Layout)
	{
		m_MiddleKnown = CTileBands::isMiddleDoubled(*this, m_MiddleDoubled);
		if (m_MiddleKnown)
			m_Layout->tileLoaded(m_MiddleDoubled);
	}
}

} // NL3D
