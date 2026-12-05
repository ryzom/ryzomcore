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

#include <cstring>
#include <new>
#include <vector>

#include <nel/misc/rgba.h>
#include <nel/misc/vector.h>

#include <nel/3d/light.h>
#include <nel/3d/point_light.h>

namespace {

// Writes a pattern over the stack where the locals of the next call of the caller are: a colour that a light
// setup leaves undefined would have the pattern
void dirtyStack(uint8 pattern)
{
	volatile uint8 bytes[4096];
	for (uint i = 0; i < sizeof(bytes); ++i)
		bytes[i] = pattern;
}

NL3D::CPointLight makeLight(NL3D::CPointLight::TType type)
{
	NL3D::CPointLight light;
	light.setType(type);
	light.setAmbient(NLMISC::CRGBA(90, 60, 30, 17));
	light.setDiffuse(NLMISC::CRGBA(255, 225, 170, 33));
	light.setSpecular(NLMISC::CRGBA(200, 200, 200, 99));
	light.setPosition(NLMISC::CVector(1.f, -2.f, 3.f));
	light.setupAttenuation(2.f, 8.f);
	return light;
}

void expectOpaque(const NL3D::CLight &light, const char *what)
{
	EXPECT_EQ(light.getAmbiant().A, 255) << what << ": the alpha of the ambient";
	EXPECT_EQ(light.getDiffuse().A, 255) << what << ": the alpha of the diffuse";
	EXPECT_EQ(light.getSpecular().A, 255) << what << ": the alpha of the specular";
}

} // namespace

// The driver lights that a point light sets up have opaque colours, whatever the memory their colours are built
// in held: the render traversal sums the alpha of the light colours to choose the strongest light of the per-pixel
// lighting (CRenderTrav::getStrongestLightIndex)
TEST(CUT3DPointLight, driverLightColoursAreOpaque)
{
	const NL3D::CPointLight::TType types[2] = { NL3D::CPointLight::PointLight, NL3D::CPointLight::SpotLight };
	const uint8 patterns[3] = { 0x00, 0x5a, 0xff };
	const uint8 factors[4] = { 0, 77, 128, 255 };
	for (uint t = 0; t < 2; ++t)
	{
		NL3D::CPointLight pointLight = makeLight(types[t]);
		for (uint p = 0; p < 3; ++p)
		{
			for (uint f = 0; f < 4; ++f)
			{
				SCOPED_TRACE(testing::Message() << "type " << t << ", stack pattern " << (uint)patterns[p] << ", factor " << (uint)factors[f]);
				NL3D::CLight local, userAttenuation;
				dirtyStack(patterns[p]);
				pointLight.setupDriverLight(local, factors[f]);
				dirtyStack(patterns[p]);
				pointLight.setupDriverLightUserAttenuation(userAttenuation, factors[f]);
				expectOpaque(local, "setupDriverLight");
				expectOpaque(userAttenuation, "setupDriverLightUserAttenuation");

				// the colours are those of the light times the factor, 0..255 expanded to 0..256
				const uint ufactor = factors[f] + (factors[f] >> 7);
				EXPECT_EQ(local.getDiffuse().R, (255 * ufactor) >> 8);
				EXPECT_EQ(local.getAmbiant().G, (60 * ufactor) >> 8);
				EXPECT_EQ(userAttenuation.getSpecular().B, (200 * ufactor) >> 8);
			}
		}
	}
}

// A light made as a copy of another is in no light table, whatever the memory it is made in held and the index of the
// light it copies: the render traversal takes a light with an index for one it put in its table, and lights the models
// with the entry of that index (CRenderTrav::changeLightSetupTable). The lights of the zones and of the instance groups
// are copies, made as their arrays are read and grown. An assignment leaves the index of the light it assigns to.
TEST(CUT3DPointLight, copyIsInNoLightTable)
{
	NL3D::CPointLight original = makeLight(NL3D::CPointLight::PointLight);
	original.setTableIndex(3);

	const uint8 patterns[3] = { 0x00, 0x5a, 0xff };
	for (uint p = 0; p < 3; ++p)
	{
		SCOPED_TRACE(testing::Message() << "memory pattern " << (uint)patterns[p]);
		union
		{
			double Align;
			void *AlignPointer;
			uint8 Bytes[sizeof(NL3D::CPointLight)];
		} storage;
		memset(storage.Bytes, patterns[p], sizeof(storage.Bytes));
		NL3D::CPointLight *copy = new (storage.Bytes) NL3D::CPointLight(original);
		EXPECT_EQ(copy->getTableIndex(), -1);
		EXPECT_EQ(copy->getDiffuse(), original.getDiffuse());
		copy->~CPointLight();
	}

	std::vector<NL3D::CPointLight> lights(4, original);
	lights.push_back(original);
	for (uint i = 0; i < lights.size(); ++i)
		EXPECT_EQ(lights[i].getTableIndex(), -1) << "light " << i << " of the array";

	NL3D::CPointLight assigned;
	assigned.setTableIndex(2);
	assigned = original;
	EXPECT_EQ(assigned.getTableIndex(), 2);
}
