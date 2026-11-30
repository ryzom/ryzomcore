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
