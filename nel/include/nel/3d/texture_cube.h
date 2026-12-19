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

#ifndef NL_TEXTURE_CUBE_H
#define NL_TEXTURE_CUBE_H

#include "nel/misc/types_nl.h"
#include "nel/3d/texture.h"


namespace NL3D
{


// ****************************************************************************
/**
 * CTextureCube
 * \author Matthieu Besson
 * \author Nevrax France
 * \date 2000
 */
class CTextureCube : public ITexture
{
public:

	enum TFace { positive_x=0, negative_x, positive_y, negative_y, positive_z, negative_z };

public:

	/**
	 * Default constructor
	 */
	CTextureCube();


	/**
	 * Accessors
	 */
	void setTexture(TFace f, ITexture *t);
	ITexture* getTexture(TFace f) { return _Textures[f]; }

	/// Whether a face is set. A cube without faces has no image: a stage of a material with it draws as a stage without
	/// a texture, in every driver (see drawnTexture; doGenerate says it)
	bool hasFaces() const
	{
		for (uint i = 0; i < 6; ++i)
		{
			if (_Textures[i] != nullptr)
				return true;
		}
		return false;
	}

	/// The texture a stage of a material draws with: the texture, or none for a cube texture without faces
	static ITexture *drawnTexture(ITexture *texture)
	{
		if (texture && texture->isTextureCube() && !static_cast<const CTextureCube *>(texture)->hasFaces())
			return nullptr;
		return texture;
	}

	/**
	 * Set the name of the file containing the texture
	 * \param name of the file
	 */
	//void setFileName(std::string s);


	/**
	 * sharing system.
	 */
	virtual bool			supportSharing() const NL_OVERRIDE {return true;}
	virtual std::string		getShareName() const NL_OVERRIDE;


	/**
	 * Generate the texture, looking in CPath if necessary.
	 */
	void doGenerate(bool async = false) NL_OVERRIDE;

	virtual void release() NL_OVERRIDE;
	/// Does this texture is a cube texture
	virtual bool isTextureCube() const NL_OVERRIDE { return true; }

	/// Save the texture file name.
	virtual void	serial(NLMISC::IStream &f) NL_OVERRIDE;
	NLMISC_DECLARE_CLASS(CTextureCube);

	/// If the face support multiple texture (such has CTextureMultiFile), this allow to select the active set
	virtual void selectTexture(uint index) NL_OVERRIDE;
	// from ITexture
	virtual bool isSelectable() const NL_OVERRIDE;
	// from ITexture
	virtual ITexture		*buildNonSelectableVersion(uint index) NL_OVERRIDE;


private:
	NLMISC::CSmartPtr<ITexture> _Textures[6];
};


} // NL3D


#endif // NL_TEXTURE_CUBE_H

/* End of texture_cube.h */
