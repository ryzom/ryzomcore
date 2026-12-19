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

#include <nel/misc/smart_ptr.h>
#include <nel/3d/texture_cube.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>

using NL3D::CTextureCube;
using NL3D::CTextureFile;
using NL3D::CTextureMultiFile;
using NL3D::ITexture;
using NLMISC::CSmartPtr;

namespace {

/// A texture of two files, a set to select from
CTextureMultiFile *makeSet(const std::string &name)
{
	CTextureMultiFile *set = new CTextureMultiFile(2);
	set->setFileName(0, (name + "_a.tga").c_str());
	set->setFileName(1, (name + "_b.tga").c_str());
	return set;
}

} // namespace

// The texture of a set chosen from a cube: each face that is there becomes the texture of its file at the index, and a
// face that is not there stays so, to be the first face that is when the cube is generated (CTextureCube::doGenerate)
TEST(CUTTextureCube, theSetOfACubeWithAFaceUnsetIsChosenFaceByFace)
{
	CSmartPtr<CTextureCube> cube = new CTextureCube();
	cube->setTexture(CTextureCube::positive_x, makeSet("face0"));
	cube->setTexture(CTextureCube::negative_x, new CTextureFile("face1.tga"));
	cube->setTexture(CTextureCube::positive_y, makeSet("face2"));
	// negative_y, positive_z and negative_z not set
	ASSERT_TRUE(cube->isSelectable());

	CSmartPtr<ITexture> chosen = cube->buildNonSelectableVersion(1);
	ASSERT_TRUE(chosen != NULL);
	ASSERT_TRUE((ITexture *)chosen != (ITexture *)cube) << "a cube with a set among its faces gives a cube of its own";
	ASSERT_TRUE(chosen->isTextureCube());
	CTextureCube *chosenCube = static_cast<CTextureCube *>((ITexture *)chosen);
	EXPECT_FALSE(chosenCube->isSelectable());

	const char *names[3] = { "face0_b.tga", "face1.tga", "face2_b.tga" };
	for (uint f = 0; f < 3; ++f)
	{
		CTextureFile *face = dynamic_cast<CTextureFile *>(chosenCube->getTexture((CTextureCube::TFace)f));
		ASSERT_TRUE(face != NULL) << "face " << f << " is not a file texture";
		EXPECT_EQ(face->getFileName(), names[f]) << "face " << f;
	}
	for (uint f = 3; f < 6; ++f)
		EXPECT_TRUE(chosenCube->getTexture((CTextureCube::TFace)f) == NULL) << "face " << f << " is set in the chosen cube";
}

// A cube without faces has no set: it is its own choice
TEST(CUTTextureCube, aCubeWithoutFacesIsItsOwnChoice)
{
	CSmartPtr<CTextureCube> cube = new CTextureCube();
	EXPECT_FALSE(cube->isSelectable());
	EXPECT_TRUE(cube->buildNonSelectableVersion(1) == (ITexture *)cube);
}
