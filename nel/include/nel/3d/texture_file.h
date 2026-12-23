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

#ifndef NL_TEXTURE_FILE_H
#define NL_TEXTURE_FILE_H

#include "nel/misc/types_nl.h"
#include "nel/3d/texture.h"


namespace NL3D
{


// ****************************************************************************
/**
 * CTextureFile
 * \author Stephane Coutelas
 * \author Nevrax France
 * \date 2000
 */
class CTextureFile : public ITexture
{
public:
	/* ***********************************************
	 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
	 *	It can be loaded/called through CAsyncFileManager for instance
	 * ***********************************************/


	/**
	 * Default constructor
	 * \author Stephane Coutelas
	 * \date 2000
	 */
	CTextureFile() { _AllowDegradation=true; _SupportSharing= true; _EnlargeCanvasNonPOW2Tex = false; _MipMapSkipAtLoad=0; m_UntrustedMaxSize = 0; m_AsyncShareGroup = false; }

	// copy ctor
	CTextureFile(const CTextureFile &other);

	// assignment operator
	CTextureFile &operator = (const CTextureFile &other);

	/**
	 * constructor
	 * \author Stephane Coutelas
	 * \date 2000
	 */
	CTextureFile(const std::string &s)
	{
		/* ***********************************************
		 *	WARNING: This Class/Method must be thread-safe (ctor/dtor/serial): no static access for instance
		 *	It can be loaded/called through CAsyncFileManager for instance
		 * ***********************************************/

		touch(); _FileName = s;
		_AllowDegradation=true;
		_SupportSharing= true;
		_EnlargeCanvasNonPOW2Tex = false;
		_MipMapSkipAtLoad=0;
		m_UntrustedMaxSize = 0;
		m_AsyncShareGroup = false;
	}


	/**
	 * Set the name of the file containing the texture
	 * \param name of the file
	 * \author Stephane Coutelas
	 * \date 2000
	 */
	void setFileName(const std::string &s)
	{
		touch();
		_FileName = s;
	}


	/**
	 * get the name of the file containing the texture
	 * \return name of the file
	 * \author Stephane Coutelas
	 * \date 2000
	 */
	const std::string		&getFileName() const { return _FileName; }


	/// texture file may allow the driver to degrade (default is true).
	virtual bool	allowDegradation() const NL_OVERRIDE { return _AllowDegradation; }
	/// Change the degradation mode. NB: this does not touch() the ITexture... This state is serialized.
	void			setAllowDegradation(bool allow);


	/**
	 * sharing system.
	 * \author Lionel Berenguier
	 * \date 2000
	 */
	virtual bool			supportSharing() const NL_OVERRIDE {return _SupportSharing;}

	virtual std::string		getShareName() const NL_OVERRIDE;
	// User can disable the sharing system. Default is to be enabled. Not serialized
	void					enableSharing(bool enable);

	/** Put the texture in the share group of the async texture manager (CAsyncTextureManager). It then shares its
	 *	driver texture only with the textures of the same file that are in this group too, and no longer with a
	 *	texture file used the normal way. The manager uploads a reduced version of the file and swaps other versions
	 *	in and out over time: the instances in async texture mode must get that driver texture, and a shape that
	 *	uses the same file without the manager must not.
	 *	Default is false. Not serialized. This does not touch() the texture: the driver looks the share name up
	 *	again at the next change of the file name.
	 */
	void					enableAsyncShareGroup(bool enable) { m_AsyncShareGroup = enable; }
	bool					isInAsyncShareGroup() const { return m_AsyncShareGroup; }


	/**
	 * Generate the texture, looking in CPath if necessary.
	 * \author Stephane Coutelas
	 * \date 2000
	 */
	void doGenerate(bool async = false) NL_OVERRIDE;

	/// Save the texture file name.
	virtual void	serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CTextureFile);


	/** Used to fill a bitmap by reading a file, looking in CPath if necessary, and using user_color.
	 *  \param untrustedMaxSize 0 for a file of the game data; otherwise the file is not trusted, see setUntrustedMaxSize()
	 */
	static void buildBitmapFromFile(NLMISC::CBitmap &dest, const std::string &fileName, bool asyncload, uint8 mipMapSkip=0, bool enlargeCanvasNonPOW2Tex = false, uint32 untrustedMaxSize = 0);

	/** The two steps of buildBitmapFromFile, for a texture that changes the picture between them: reading the file with
	 *  its user color, and the check of the size, which turns a picture whose sides are no powers of two into the dummy
	 *  texture or enlarges its canvas.
	 */
	static void loadBitmapFromFile(NLMISC::CBitmap &dest, const std::string &fileName, bool asyncload, uint8 mipMapSkip, uint32 untrustedMaxSize);
	static void checkBitmapPowerOf2(NLMISC::CBitmap &dest, const std::string &fileName, bool enlargeCanvasNonPOW2Tex);


	/// If the file is a DDS texture with mipmap, skip the first skipLod mipmaps (0 by default) at loading
	void			setMipMapSkipAtLoad(uint8 level);
	uint8			getMipMapSkipAtLoad() const {return _MipMapSkipAtLoad;}

	/** Flag that tell that textures that have dimension that are not power of 2 are snapped to the top-left corner of a power-of-2 sized texture
	 *	Default is false. Any texture that are non power of 2 are considered as a bug and thus a DummyTexture is displayed
	 *	NB: if true, CBitmap::getWidth() and CBitmap::getHeight() will return the new enlarged size
	 */
	void			setEnlargeCanvasNonPOW2Tex(bool enlarge) { _EnlargeCanvasNonPOW2Tex =  enlarge; }
	bool			getEnlargeCanvasNonPOW2Tex() const { return _EnlargeCanvasNonPOW2Tex; }

	/** The file is not trusted (a download of the web browser) when maxSize is not 0: it is read with
	 *  NLMISC::CBitmap::loadUntrusted, and an image of more than maxSize pixels a side, or that cannot be read, becomes the
	 *  dummy texture. 0 (the default) is a file of the game data. Not serialized.
	 */
	void			setUntrustedMaxSize(uint32 maxSize) { touch(); m_UntrustedMaxSize = maxSize; }
	uint32			getUntrustedMaxSize() const { return m_UntrustedMaxSize; }

	/** Flag that tell that 3d driver supports non-power of 2 textures
	 *	Default is false.
	 */
	static void setSupportNonPowerOfTwoTextures(bool support) { _SupportNonPowerOfTwoTextures = support; }
	static bool supportNonPowerOfTwoTextures() { return _SupportNonPowerOfTwoTextures; }

private:
	std::string _FileName;
	bool		_AllowDegradation;	// Default is true.
	bool		_SupportSharing;	// Default is true.
	bool        _EnlargeCanvasNonPOW2Tex;    // Non power of 2 textures are cropped. Default is false
	uint8		_MipMapSkipAtLoad;	// Default is 0.
	uint32		m_UntrustedMaxSize;	// Default is 0, a trusted file.
	bool		m_AsyncShareGroup;	// Default is false.
private:
	void		dupInfo(const CTextureFile &other);

	static bool _SupportNonPowerOfTwoTextures;
};






} // NL3D


#endif // NL_TEXTURE_FILE_H

/* End of texture_file.h */
