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

#include <vector>

#include <nel/misc/mem_stream.h>
#include <nel/misc/rgba.h>
#include <nel/misc/stream.h>

#include <nel/3d/material.h>

// The stream of a material in its versions and dialects: what this build writes, and that it reads the streams of
// Ryzom Core (version 9, version 11 dialect 0) and of the game's branch (version 10, version 11 dialect 1) alike

namespace {

const uint8 DialectCore = 0;
const uint8 DialectForge = 1;

#ifdef RYZOM_FORGE
const uint8 DialectOfBuild = DialectForge;
#else
const uint8 DialectOfBuild = DialectCore;
#endif

// The bytes from the shader type to the shininess, after which the game's branch has its smoothing angle: three
// enums and the flags (4 each), the z function (4), the z bias (4), five colours (4 each) and the shininess (4)
const size_t BytesToShininessEnd = 48;

const float StoredAngle = 30.0f;

NL3D::CMaterial makeMaterial()
{
	NL3D::CMaterial mat;
	mat.initLighted();
	mat.setBlend(true);
	mat.setBlendFunc(NL3D::CMaterial::one, NL3D::CMaterial::invsrccolor);
	mat.setZFunc(NL3D::CMaterial::less);
	mat.setZBias(0.125f);
	mat.setColor(NLMISC::CRGBA(11, 22, 33, 44));
	mat.setLighting(true, NLMISC::CRGBA(1, 2, 3, 4), NLMISC::CRGBA(5, 6, 7, 8), NLMISC::CRGBA(9, 10, 11, 12), NLMISC::CRGBA(13, 14, 15, 16), 7.5f);
	mat.setAlphaTest(true);
	mat.setAlphaTestThreshold(0.25f);
#ifdef RYZOM_FORGE
	mat.setSmoothingAngle(StoredAngle);
#endif
	return mat;
}

std::vector<uint8> write(const NL3D::CMaterial &mat)
{
	NLMISC::CMemStream stream;
	NL3D::CMaterial copy = mat;
	copy.serial(stream);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

std::vector<uint8> floatBytes(float value)
{
	NLMISC::CMemStream stream;
	stream.serial(value);
	return std::vector<uint8>(stream.buffer(), stream.buffer() + stream.length());
}

// What follows the version and the dialect in a stream of Ryzom Core, made from what this build wrote
std::vector<uint8> coreBody(const std::vector<uint8> &written)
{
	std::vector<uint8> body(written.begin() + 2, written.end());
	if (written[1] == DialectForge)
		body.erase(body.begin() + BytesToShininessEnd, body.begin() + BytesToShininessEnd + sizeof(float));
	return body;
}

// The same with the smoothing angle of the game's branch
std::vector<uint8> forgeBody(const std::vector<uint8> &written)
{
	std::vector<uint8> body = coreBody(written);
	const std::vector<uint8> angle = floatBytes(StoredAngle);
	body.insert(body.begin() + BytesToShininessEnd, angle.begin(), angle.end());
	return body;
}

std::vector<uint8> withHead(uint8 version, sint dialect, const std::vector<uint8> &body)
{
	std::vector<uint8> bytes;
	bytes.push_back(version);
	if (dialect >= 0)
		bytes.push_back((uint8)dialect);
	bytes.insert(bytes.end(), body.begin(), body.end());
	return bytes;
}

// Reads the bytes into a material; true when the read took all of them
bool read(const std::vector<uint8> &bytes, NL3D::CMaterial &mat)
{
	NLMISC::CMemStream stream(true);
	stream.fill(&bytes[0], (uint32)bytes.size());
	mat.serial(stream);
	return (uint32)stream.getPos() == (uint32)bytes.size();
}

void expectSame(const NL3D::CMaterial &read, const NL3D::CMaterial &written, const char *what)
{
	EXPECT_EQ(read.getShader(), written.getShader()) << what;
	EXPECT_EQ(read.getBlend(), written.getBlend()) << what;
	EXPECT_EQ(read.getAlphaTest(), written.getAlphaTest()) << what;
	EXPECT_EQ(read.isLighted(), written.isLighted()) << what;
	EXPECT_EQ(read.getSrcBlend(), written.getSrcBlend()) << what;
	EXPECT_EQ(read.getDstBlend(), written.getDstBlend()) << what;
	EXPECT_EQ(read.getZFunc(), written.getZFunc()) << what;
	EXPECT_EQ(read.getZBias(), written.getZBias()) << what;
	EXPECT_EQ(read.getColor(), written.getColor()) << what;
	EXPECT_EQ(read.getEmissive(), written.getEmissive()) << what;
	EXPECT_EQ(read.getAmbient(), written.getAmbient()) << what;
	EXPECT_EQ(read.getDiffuse(), written.getDiffuse()) << what;
	EXPECT_EQ(read.getSpecular(), written.getSpecular()) << what;
	EXPECT_EQ(read.getShininess(), written.getShininess()) << what;
	// the first value after the place of the smoothing angle: wrong when the angle was not stepped over
	EXPECT_EQ(read.getAlphaTestThreshold(), written.getAlphaTestThreshold()) << what;
}

} // namespace

TEST(CUT3DMaterialSerial, writesVersion11WithTheDialectOfTheBuild)
{
	const std::vector<uint8> written = write(makeMaterial());
	ASSERT_GE(written.size(), 2 + BytesToShininessEnd);
	EXPECT_EQ(written[0], 11);
	EXPECT_EQ(written[1], DialectOfBuild);

	NL3D::CMaterial back;
	EXPECT_TRUE(read(written, back));
	expectSame(back, makeMaterial(), "what this build wrote");
#ifdef RYZOM_FORGE
	EXPECT_EQ(back.getSmoothingAngle(), StoredAngle);
#endif
}

TEST(CUT3DMaterialSerial, readsVersion9)
{
	const std::vector<uint8> bytes = withHead(9, -1, coreBody(write(makeMaterial())));
	NL3D::CMaterial back;
	EXPECT_TRUE(read(bytes, back));
	expectSame(back, makeMaterial(), "version 9");
#ifdef RYZOM_FORGE
	EXPECT_EQ(back.getSmoothingAngle(), -1.0f);
#endif
}

TEST(CUT3DMaterialSerial, readsVersion10OfTheGameBranch)
{
	const std::vector<uint8> bytes = withHead(10, -1, forgeBody(write(makeMaterial())));
	NL3D::CMaterial back;
	EXPECT_TRUE(read(bytes, back));
	expectSame(back, makeMaterial(), "version 10");
#ifdef RYZOM_FORGE
	EXPECT_EQ(back.getSmoothingAngle(), StoredAngle);
#endif
}

TEST(CUT3DMaterialSerial, readsVersion11OfBothDialects)
{
	const std::vector<uint8> written = write(makeMaterial());
	{
		NL3D::CMaterial back;
		EXPECT_TRUE(read(withHead(11, DialectCore, coreBody(written)), back));
		expectSame(back, makeMaterial(), "version 11 of Ryzom Core");
#ifdef RYZOM_FORGE
		EXPECT_EQ(back.getSmoothingAngle(), -1.0f);
#endif
	}
	{
		NL3D::CMaterial back;
		EXPECT_TRUE(read(withHead(11, DialectForge, forgeBody(written)), back));
		expectSame(back, makeMaterial(), "version 11 of the game's branch");
#ifdef RYZOM_FORGE
		EXPECT_EQ(back.getSmoothingAngle(), StoredAngle);
#endif
	}
}

TEST(CUT3DMaterialSerial, refusesADialectItDoesNotKnow)
{
	const std::vector<uint8> bytes = withHead(11, 2, coreBody(write(makeMaterial())));
	NL3D::CMaterial back;
	EXPECT_THROW(read(bytes, back), NLMISC::EInvalidDataStream);
}

TEST(CUT3DMaterialSerial, refusesAVersionAfterItsOwn)
{
	const std::vector<uint8> bytes = withHead(12, DialectCore, coreBody(write(makeMaterial())));
	NL3D::CMaterial back;
	EXPECT_THROW(read(bytes, back), NLMISC::ENewerStream);
}
