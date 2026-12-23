// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#include "s3tc_compressor.h"
#include <squish.h>
#include <nel/3d/hls_color_texture.h>

using namespace std;


// ***************************************************************************
static void		compressMipMap(uint8 *pixSrc, sint width, sint height, vector<uint8>	&compdata, CS3TCCompressor::DDS_HEADER &dest, sint algo)
{
	// Filling DDSURFACEDESC structure for output
	//===========================================
	memset(&dest, 0, sizeof(dest));
	dest.dwSize = sizeof(dest);
	dest.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_LINEARSIZE;
	dest.dwHeight = height;
	dest.dwWidth = width;
	dest.ddpf.dwSize = sizeof(CS3TCCompressor::DDS_PIXELFORMAT);
	dest.ddpf.dwFlags = DDPF_FOURCC;
	dest.dwCaps = DDSCAPS_TEXTURE;

	// Setting flags
	int flags = squish::kColourIterativeClusterFit; // for best quality
	switch(algo)
	{
		case DXT1:
		case DXT1A:
			flags |= squish::kDxt1;
			dest.ddpf.dwFourCC = MAKEFOURCC('D', 'X', 'T', '1');
			// TODO: add special headers flags for DXTC1a
			break;
		case DXT3:
			flags |= squish::kDxt3;
			dest.ddpf.dwFourCC = MAKEFOURCC('D', 'X', 'T', '3');
			break;
		case DXT5:
			flags |= squish::kDxt5;
			dest.ddpf.dwFourCC = MAKEFOURCC('D', 'X', 'T', '5');
			break;
	}

	// Encoding
	//===========
	// resize dest.
	dest.dwLinearSize = squish::GetStorageRequirements(width, height, flags);
	compdata.resize(dest.dwLinearSize);
	// Go!
#ifdef SQUISH_COMPRESS_HAS_METRIC
	float weight[3] = {0.3086f, 0.6094f, 0.0820f};
	squish::CompressImage(pixSrc, width, height, &(*compdata.begin()), flags, weight);
#else
	squish::CompressImage(pixSrc, width, height, &(*compdata.begin()), flags);
#endif

#if 0
	// This code was for the previous compression library, if I remember correctly.
	// It should no longer be relevant.
	/* S3TC is a very good compressor, but make BIG mistakes in some case with  DXTC5 and DXTC3
	*/
	if( algo==DXT5 || algo==DXT3 )
	{
		sint	wBlock= max(1, width/4);
		sint	hBlock= max(1, height/4);
		uint	numTotalBlock= wBlock*hBlock;
		uint	numFixedBlock= 0;
		
		NLMISC::CRGBA	*rgbaSrc= (NLMISC::CRGBA*)pixSrc;
		for(sint y=0;y<hBlock;y++)
		{
			for(sint x=0;x<wBlock;x++)
			{
				// get comp dest
				uint8	*pixDst= &(*(compdata.begin() + (y*wBlock + x) * 16));
				uint16	rgb0= *(uint16*)(pixDst+8);
				uint16	rgb1= *(uint16*)(pixDst+10);
				/* If S3TC decided to use "50% decode table" (case rgb0<=rgb1), this is an error
					compress this block with our own compressor
				*/
				if(rgb0<=rgb1)
				{
					numFixedBlock++;

					// copy color block
					NLMISC::CRGBA	col[16];
					sint	x0, y0;
					NLMISC::CRGBA	precColor= NLMISC::CRGBA::Black;
					for(y0=0;y0<4;y0++)
					{
						for(x0=0;x0<4;x0++)
						{
							// manage case where height or width are <4
							if(y*4+y0<height && x*4+x0<width)
							{
								precColor= rgbaSrc[(y*4+y0)*width + x*4+x0];
								col[y0*4+x0]= precColor;
							}
							else
							{
								// copy preceding color, to allow correct compression 
								col[y0*4+x0]= precColor;
							}
						}
					}
					
					// compress
					NL3D::CHLSColorTexture::compressBlockRGB(col, pixDst);
					// get correct image under photoshop (swap color if our compressor invert them)
					rgb0= *(uint16*)(pixDst+8);
					rgb1= *(uint16*)(pixDst+10);
					if(rgb0<=rgb1)
					{
						*(uint16*)(pixDst+8)= rgb1;
						*(uint16*)(pixDst+10)= rgb0;
						uint32	&bits= *(uint32*)(pixDst+12);
						for(uint i=0;i<16; i++)
						{
							static uint8	invertTable[]= {1,0,3,2};
							uint	pixVal= (bits>>(i*2))&3;
							pixVal= invertTable[pixVal];
							bits&= ~(3<<(i*2));
							bits|= (pixVal<<(i*2));
						}
					}

					// Test: 05 to 1323
					/*
					uint32	&bits= *(uint32*)(pixDst+12);
					for(uint i=0;i<16; i++)
					{
						uint	pixVal= (bits>>(i*2))&3;
						if(pixVal==2)
						{
							uint r= (rand()&0xFF)>>7;
							pixVal= r+2;
							bits&= ~(3<<(i*2));
							bits|= (pixVal<<(i*2));
						}
					}*/
				}
			}
		}

		if(numFixedBlock && numTotalBlock)
		{
			nlinfo("Fix %d blocks on %d total ", numFixedBlock, numTotalBlock);
		}
	}
#endif
	
}



// ***************************************************************************
/** The pixels the end colours of the blocks on the outer lines of a landscape tile are made from.
 *
 *  The variations of a tile meet on their outer lines, which are the same in all of them, and the outer lines of a
 *  256 are those of the 128 tiles twice. Each picture is compressed by itself, so the blocks on these lines take their
 *  end colours from the outer lines alone: from the pixels of the line within one block to each side of the block,
 *  and at a corner from both lines round it. The other pixels of these blocks choose among the colours this gives.
 *  A block in the middle of a side of a 256 lies where the corners of two 128 tiles meet, and takes the end colours
 *  of the corner.
 *
 *  For the levels whose bands are narrower than a block. Wider bands fill whole blocks, which come out equal in
 *  every picture by themselves.
 */
class CTileOuterLines : public CDxtcEqualPixels::IEndColorSource
{
public:
	CTileOuterLines(uint size, uint band)
	    : m_Size(size)
	    , m_Band(band)
	    , m_Line(128 * band)
	{
	}

	virtual bool getEndColorPixels(uint blockX, uint blockY, std::vector<uint32> &pixels) const NL_OVERRIDE
	{
		const uint x = blockX * 4, y = blockY * 4;
		// on the first or last lines, on the first or last columns
		const bool onRows = y < m_Band || y + 4 > m_Size - m_Band;
		const bool onColumns = x < m_Band || x + 4 > m_Size - m_Band;
		if (!onRows && !onColumns)
			return false;

		// where the block lies along the outer line of a 128, which a 256 has twice
		const uint alongRows = x % m_Line, alongColumns = y % m_Line;
		const bool corner = (onRows && (alongRows < m_Band || alongRows + 4 > m_Line - m_Band))
		    || (onColumns && (alongColumns < m_Band || alongColumns + 4 > m_Line - m_Band));

		pixels.clear();
		const sint window = 4;
		if (corner)
		{
			// both lines, a block and the window to each side of the corner
			for (sint along = -4 - window; along < 4 + window; ++along)
			{
				const uint at = (uint)((along + (sint)m_Line) % (sint)m_Line);
				for (uint across = 0; across < m_Band; ++across)
				{
					pixels.push_back(across * m_Size + at);
					pixels.push_back(at * m_Size + across);
				}
			}
		}
		else
		{
			const sint start = (sint)(onRows ? alongRows : alongColumns);
			for (sint along = start - window; along < start + 4 + window; ++along)
			{
				const uint at = (uint)((along + (sint)m_Line) % (sint)m_Line);
				for (uint across = 0; across < m_Band; ++across)
					pixels.push_back(onRows ? across * m_Size + at : at * m_Size + across);
			}
		}
		return true;
	}

private:
	uint m_Size;
	uint m_Band;
	// the length of the outer line of a 128 at this scale
	uint m_Line;
};


// ***************************************************************************
CS3TCCompressor::CS3TCCompressor()
{
}


// ***************************************************************************
void		CS3TCCompressor::compress(const NLMISC::CBitmap &bmpSrc, bool optMipMap, uint algo, NLMISC::IStream &output)
{
	NLMISC::CBitmap		picSrc= bmpSrc;
	if(optMipMap)
	{
		// Build the mipmaps.
		picSrc.buildMipMaps();
	}
	compressLevels(picSrc, algo, nullptr, false, output, nullptr);
}


// ***************************************************************************
void		CS3TCCompressor::compressTile(const NLMISC::CBitmap &bmpSrc, bool optMipMap, uint algo, NL3D::CTileBands::TKind kind, bool smallMipBands, NLMISC::IStream &output, std::vector<CTileLevel> &levels)
{
	nlassert(algo == DXT1 || algo == DXT3 || algo == DXT5);
	nlassert(bmpSrc.getPixelFormat() == NLMISC::CBitmap::RGBA);
	nlassert(bmpSrc.getWidth() == bmpSrc.getHeight());

	NLMISC::CBitmap		picSrc= bmpSrc;
	if(optMipMap)
	{
		// The mipmaps of a picture with bands have the bands down to the plain size: a pixel of a band is the mean
		// of pixels of the band.
		picSrc.buildMipMaps();
	}
	levels.clear();
	compressLevels(picSrc, algo, &kind, smallMipBands, output, &levels);
}


// ***************************************************************************
void		CS3TCCompressor::compressLevels(NLMISC::CBitmap &picSrc, uint algo, const NL3D::CTileBands::TKind *tileKind, bool smallMipBands, NLMISC::IStream &output, std::vector<CTileLevel> *levels)
{
	vector<uint8>		CompressedMipMaps;
	DDS_HEADER			dest;

	// initialize DDS_HEADER
	memset(&dest, 0, sizeof(dest));

	// For all mipmaps, compress.
	for(sint mp= 0;mp<(sint)picSrc.getMipMapCount();mp++)
	{
		uint8	*pixDest;
		uint8	*pixSrc= picSrc.getPixels(mp).getPtr();
		sint	w= picSrc.getWidth(mp);
		sint	h= picSrc.getHeight(mp);
		vector<uint8>	compdata;
		DDS_HEADER	temp;

		// The bands of this level of a landscape tile.
		uint	band= 0;
		bool	outerLinesShared= false;
		if(tileKind && w==h && (w%4)==0)
		{
			const uint plain= NL3D::CTileBands::getSizeWithBands(*tileKind, 1);
			if((uint)w>=plain)
			{
				band= (uint)w/plain;
				// The variations of the tile have the same outer lines at these levels.
				outerLinesShared= true;
			}
			else if(smallMipBands)
			{
				// The experiment: bands of one pixel in the smaller levels.
				band= 1;
				NL3D::CTileBands::averageBands(picSrc, *tileKind, band, mp);
			}
		}

		compressMipMap(pixSrc, w, h, compdata, temp, algo);

		if(tileKind)
		{
			CTileLevel	level;
			level.Size= (uint)w;
			level.Band= band;
			if(band)
			{
				// The pixels the bands make equal, see CTileBands::averageBands.
				vector<uint32>	first(w);
				for(sint i= 0;i<w;i++)
					first[i]= NL3D::CTileBands::getFirstEqualLine(*tileKind, (uint)w, band, (uint)i);
				vector<uint32>	firstEqualPixel(w*h);
				for(sint y= 0;y<h;y++)
				{
					for(sint x= 0;x<w;x++)
						firstEqualPixel[y*w+x]= first[y]*w + first[x];
				}
				// Bands of a whole block or more come out equal in every variation by themselves.
				CTileOuterLines	outerLines((uint)w, band);
				const bool	useOuterLines= outerLinesShared && band<4;
				CDxtcEqualPixels::process(&compdata[0], algo, pixSrc, (uint)w, (uint)h, firstEqualPixel, useOuterLines ? &outerLines : nullptr, level.Stats);
			}
			if(levels)
				levels->push_back(level);
		}
		// Copy the result of the base dds in the dest.
		if(mp==0)
			dest= temp;

		// Append this data to the global data.
		uint	delta= (uint)CompressedMipMaps.size();
		CompressedMipMaps.resize(CompressedMipMaps.size()+compdata.size());
		pixDest= &(*CompressedMipMaps.begin())+ delta;
		memcpy( pixDest, &(*compdata.begin()), compdata.size());
	}


	// Setting Nb MipMap.
	dest.dwFlags |= DDSD_MIPMAPCOUNT;
	dest.dwCaps |= DDSCAPS_MIPMAP;
	dest.dwMipMapCount = picSrc.getMipMapCount();


	// Saving DDS file
	//=================
	output.serialBuffer((uint8*)std::string("DDS ").c_str(),4);
	output.serialBuffer((uint8*) &dest, sizeof(dest));
	output.serialBuffer(&(*CompressedMipMaps.begin()), (uint)CompressedMipMaps.size());
}
