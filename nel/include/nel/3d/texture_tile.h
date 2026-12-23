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

#ifndef NL_TEXTURE_TILE_H
#define NL_TEXTURE_TILE_H

#include "nel/misc/types_nl.h"
#include "nel/misc/smart_ptr.h"
#include "nel/misc/mutex.h"
#include "nel/3d/texture_file.h"
#include "nel/3d/tile_bands.h"

namespace NL3D {

/**
 * How the landscape maps its 256 tiles, told by the tiles it loads.
 *
 * A 256 is mapped as four 128 pictures, each from the middle of its first pixel to the middle of its last one, so
 * the two middle lines of the picture are equal (see CTileBands). The engine used to map a 256 as one picture
 * instead, its middle between the two middle lines, and the tiles built for it do not have their middle doubled:
 * mapped the right way they show a step in the middle, mapped the old way they are up to half a pixel off beside
 * a 128.
 *
 * So the landscape looks at each 256 it loads. While the last tiles loaded all have their middle doubled, or none
 * was loaded yet, a 256 is mapped the right way; when one of them does not, the old way.
 */
class CTile256Layout : public NLMISC::CRefCount
{
public:
	/// The number of tiles loaded last that decide
	enum
	{
		NumTiles = 12
	};

	CTile256Layout();

	/// A 256 was loaded. Called by the textures of the tiles, from any thread
	void tileLoaded(bool middleDoubled);

	/// Forgets the tiles: those of another tile bank come
	void reset();

	/// True when the tiles loaded last want a 256 mapped the old way
	bool isOldMapping() const;

private:
	mutable NLMISC::CMutex m_Mutex;
	bool m_MiddleDoubled[NumTiles];
	uint m_Count;
	uint m_Next;
};

/**
 * The texture of a diffuse or additive bitmap of a landscape tile.
 *
 * A texture file that knows what its picture covers. A picture that comes as it is authored, without its repeated
 * lines (see CTileBands), gets them when it is read: the tools show the tiles from their source files. The built
 * tiles have them already.
 *
 * Shared with the driver under the name of the file as any CTextureFile. It is made by the landscape and never
 * saved: it has no class name of its own.
 */
class CTextureTile : public CTextureFile
{
public:
	/** \param layout the 256 layout of the landscape to tell what this tile is like once it is read, or NULL: the
	 * additive bitmaps and the 128 tiles tell nothing */
	CTextureTile(const std::string &fileName, CTileBands::TKind kind, CTile256Layout *layout);

	CTileBands::TKind getKind() const { return m_Kind; }

	/// Tells the layout again what this tile was like when it was read, if it was read: the tile is loaded once more
	void tileLoadedAgain();

	/** Reads the file to tell the layout what this tile is like, when the texture was set up without being read: the
	 * driver shares the texture of a file between the textures that name it, and reads it for the first of them only.
	 * The picture is released again. Does nothing for a texture that was read or that has nothing to tell. */
	void tellIfNotRead();

	virtual void doGenerate(bool async = false) NL_OVERRIDE;

private:
	CTileBands::TKind m_Kind;
	NLMISC::CSmartPtr<CTile256Layout> m_Layout;
	// what isMiddleDoubled said at the last generate
	bool m_MiddleKnown;
	bool m_MiddleDoubled;
};

} // NL3D

#endif // NL_TEXTURE_TILE_H

/* End of texture_tile.h */
