/**
 * \file ut_3d_particle_read.test.cpp
 * \brief The particle system read from damaged bytes: a stream error with the reason, never an assertion that ends the
 * program nor an allocation of a size the stream does not hold; and a shape whose system does not read gives no system,
 * which the program is told once by an asset error, its model drawing none.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE.
 * RYZOM CORE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/stream.h>

#include <nel/3d/particle_system.h>
#include <nel/3d/particle_system_model.h>
#include <nel/3d/particle_system_shape.h>
#include <nel/3d/ps_color.h>
#include <nel/3d/ps_dot.h>
#include <nel/3d/ps_force.h>
#include <nel/3d/ps_located.h>
#include <nel/3d/ps_zone.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>

#include <string>
#include <vector>

namespace {

class CRegister : public testing::Environment
{
public:
	void SetUp() override
	{
		NLMISC::INelContext::getInstance();
		NL3D::registerSerial3d();
	}
};
testing::Environment *const s_Register = testing::AddGlobalTestEnvironment(new CRegister);

/// The bytes of a value as a stream of this machine writes them
template <class T>
std::string rawBytes(T value)
{
	NLMISC::CMemStream s(false);
	s.serial(value);
	return std::string((const char *)s.buffer(), s.length());
}

/// A string as a stream writes it: its length, then its bytes
std::string stringBytes(const std::string &text)
{
	return rawBytes((uint32)text.size()) + text;
}

/// The bytes with the only place of what replaced by by
std::string replaced(const std::string &bytes, const std::string &what, const std::string &by)
{
	const size_t at = bytes.find(what);
	EXPECT_NE(std::string::npos, at) << "the bytes to damage are not found";
	if (at == std::string::npos)
		return bytes;
	EXPECT_EQ(std::string::npos, bytes.find(what, at + 1)) << "the bytes to damage are found more than once";
	return bytes.substr(0, at) + by + bytes.substr(at + what.size());
}

/**
 * A system of two locateds: the particles of the first, of 77 at most, of the mass 1234.5 and named "R26_A", collide
 * with a plane of the second and are pushed by a force of the second that follows the global vector "R26WIND".
 * extraCollisions counts more zones that collide with the first than there are, as a damaged file would hold.
 */
NL3D::CParticleSystem *testSystem(NL3D::CPSLocated *&first)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *a = new NL3D::CPSLocated;
	NL3D::CPSLocated *b = new NL3D::CPSLocated;
	system->attach(a);
	system->attach(b);
	a->setName("R26_A");
	a->setInitialMass(1234.5f);
	a->resize(77);
	b->resize(5);
	NL3D::CPSZonePlane *zone = new NL3D::CPSZonePlane;
	b->bind(zone);
	zone->attachTarget(a);
	NL3D::CPSDirectionnalForce *wind = new NL3D::CPSDirectionnalForce;
	b->bind(wind);
	wind->attachTarget(a);
	wind->enableGlobalVectorValue("R26WIND");
	first = a;
	return system;
}

/// The bytes of the test's system; with extraCollisions more zones counted on its first located than collide with it
std::string systemBytes(uint extraCollisions = 0)
{
	NL3D::CPSLocated *first = nullptr;
	NL3D::CParticleSystem *system = testSystem(first);
	for (uint k = 0; k < extraCollisions; ++k)
		first->queryCollisionInfo();
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	for (uint k = 0; k < extraCollisions; ++k)
		first->releaseCollisionInfo();
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

/// The bytes of a system of a located whose dots take their color from the user parameter of the index userParam
std::string userParamSystemBytes(uint32 userParam)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	NL3D::CPSDot *dot = new NL3D::CPSDot;
	located->bind(dot);
	NL3D::CPSColorBlender *color = new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White);
	NL3D::CPSInputType input;
	input.InputType = NL3D::CPSInputType::attrUserParam;
	input.UserParamNum = userParam;
	color->setInput(input);
	dot->setColorScheme(color);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

/// The system read from bytes as CParticleSystemShape::instanciatePS reads it
NL3D::CParticleSystem *readSystem(const std::string &bytes)
{
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CParticleSystem *system = nullptr;
	s.serialPtr(system);
	return system;
}

/// The message of the stream error the bytes give
std::string readError(const std::string &bytes)
{
	try
	{
		delete readSystem(bytes);
	}
	catch (const NLMISC::EStream &e)
	{
		return e.what();
	}
	// (another exception fails the test)
	return std::string();
}

/// The warnings logged while it lives
class CWarnings
{
public:
	CWarnings()
	    : m_Override((NLMISC::createDebug(), &m_Log))
	{
		m_Log.addDisplayer(&m_Displayer);
	}
	~CWarnings() { m_Log.removeDisplayer(&m_Displayer); }

	/// The asset errors among them
	std::vector<std::string> assetErrors()
	{
		std::vector<std::string> result;
		const std::deque<std::string> &strings = m_Displayer.lockStrings();
		for (size_t i = 0; i < strings.size(); ++i)
			if (strings[i].find("ASSET ERROR") != std::string::npos)
				result.push_back(strings[i]);
		m_Displayer.unlockStrings();
		return result;
	}

private:
	NLMISC::CLightMemDisplayer m_Displayer;
	NLMISC::CLog m_Log;
	NLMISC::CNLWarningOverride m_Override;
};

/// The names of a system are read (or skipped, as the release builds of the game skip them) while it lives
class CNamesRead
{
public:
	explicit CNamesRead(bool read)
	    : m_Was(NL3D::CParticleSystem::getSerializeIdentifierFlag())
	{
		NL3D::CParticleSystem::setSerializeIdentifierFlag(read);
	}
	~CNamesRead() { NL3D::CParticleSystem::setSerializeIdentifierFlag(m_Was); }

private:
	bool m_Was;
};

} // namespace

// The test's system reads back as it was written: the checks of the readers take what NeL writes
TEST(CUTParticleRead, TheSystemNeLWritesReadsAgain)
{
	CNamesRead names(true);
	const std::string bytes = systemBytes();
	NL3D::CParticleSystem *system = readSystem(bytes);
	ASSERT_TRUE(system);
	ASSERT_EQ(2u, system->getNbProcess());
	NLMISC::CMemStream again(false);
	again.serialPtr(system);
	EXPECT_EQ(bytes, std::string((const char *)again.buffer(), again.length()));
	delete system;
}

// A located whose mass is not positive (CPSLocated::setInitialMass takes a positive one)
TEST(CUTParticleRead, ALocatedWhoseMassIsNotPositiveIsAStreamError)
{
	const std::string bytes = replaced(systemBytes(), rawBytes(1234.5f), rawBytes(-1.f));
	EXPECT_NE(std::string::npos, readError(bytes).find("mass is not positive")) << readError(bytes);
}

// The capacity of an attribute beyond the limit of the containers is refused before anything is allocated for it
TEST(CUTParticleRead, AnAttributeOfAHugeCapacityIsAStreamErrorBeforeItIsAllocated)
{
	// (after the name of the first located: the version of its first attribute, then its capacity)
	const std::string bytes = replaced(systemBytes(), "R26_A\x05" + rawBytes((uint32)77), "R26_A\x05" + rawBytes((uint32)0xF0000000));
	EXPECT_NE(std::string::npos, readError(bytes).find("the capacity of an attribute: 4026531840")) << readError(bytes);
}

// An attribute of version 2, which no reader takes
TEST(CUTParticleRead, AnAttributeOfVersionTwoIsAStreamError)
{
	const std::string bytes = replaced(systemBytes(), "R26_A\x05" + rawBytes((uint32)77), "R26_A\x02" + rawBytes((uint32)77));
	EXPECT_NE(std::string::npos, readError(bytes).find("version 2")) << readError(bytes);
}

// A name the system skips whose length is more than the stream holds
TEST(CUTParticleRead, ANameLongerThanTheStreamIsAStreamError)
{
	CNamesRead skipped(false);
	const std::string bytes = replaced(systemBytes(), stringBytes("R26_A"), rawBytes((uint32)0x00ffffff) + "R26_A");
	EXPECT_NE(std::string::npos, readError(bytes).find("a name of 16777215 bytes")) << readError(bytes);
}

// The count of the zones that collide with a located, which its destructor checks, is that of the zones read
TEST(CUTParticleRead, ALocatedThatCountsOtherCollisionsThanItsZonesIsAStreamError)
{
	const std::string bytes = systemBytes(2);
	EXPECT_NE(std::string::npos, readError(bytes).find("zones that collide")) << readError(bytes);
}

// A force that follows a global vector of no name (enableGlobalVectorValue takes none)
TEST(CUTParticleRead, AForceThatFollowsAGlobalVectorOfNoNameIsAStreamError)
{
	const std::string bytes = replaced(systemBytes(), stringBytes("R26WIND"), rawBytes((uint32)0));
	EXPECT_NE(std::string::npos, readError(bytes).find("global vector of no name")) << readError(bytes);
}

// An input of an attribute that reads a user parameter a system does not have (the running system reads the user parameter of
// the index, CParticleSystem::getUserParam)
TEST(CUTParticleRead, AnInputOfAUserParameterASystemDoesNotHaveIsAStreamError)
{
	// (the index: the one byte where the systems of two indices differ)
	const std::string one = userParamSystemBytes(1), two = userParamSystemBytes(2);
	ASSERT_EQ(one.size(), two.size());
	std::vector<size_t> differ;
	for (size_t k = 0; k < one.size(); ++k)
		if (one[k] != two[k])
			differ.push_back(k);
	ASSERT_EQ(1u, differ.size());
	std::string bytes = one;
	bytes[differ[0]] = (char)(NL3D::MaxPSUserParam - 1);
	EXPECT_EQ(std::string(), readError(bytes)) << "the last user parameter";
	bytes[differ[0]] = (char)NL3D::MaxPSUserParam;
	EXPECT_NE(std::string::npos, readError(bytes).find("the user parameter 4, and a system has 4")) << readError(bytes);
}

// A shape whose system does not read: its instanciation gives none, told once by an asset error with the name of the shape,
// and the model of an instance draws none, as a system that is gone
TEST(CUTParticleRead, AShapeWhoseSystemDoesNotReadGivesNoneAndSaysItOnce)
{
	NL3D::CPSLocated *first = nullptr;
	NL3D::CParticleSystem *source = testSystem(first);
	NL3D::CParticleSystemShape *built = new NL3D::CParticleSystemShape;
	built->buildFromPS(*source);
	delete source;
	NLMISC::CMemStream written(false);
	NL3D::CShapeStream(built).serial(written);
	delete built;
	const std::string good((const char *)written.buffer(), written.length());
	const std::string damaged = replaced(good, rawBytes(1234.5f), rawBytes(-1.f));

	NL3D::CScene::registerBasics();
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	NL3D::CShapeBank bank;
	scene.setShapeBank(&bank);
	for (int k = 0; k < 2; ++k)
	{
		const std::string &bytes = k == 0 ? good : damaged;
		NLMISC::CMemStream read(true);
		read.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
		NL3D::CShapeStream stream;
		stream.serial(read);
		ASSERT_TRUE(dynamic_cast<NL3D::CParticleSystemShape *>(stream.getShapePointer())) << "the outer shape reads either way";
		bank.add(k == 0 ? "r26_good.ps" : "r26_damaged.ps", stream.getShapePointer());
	}
	NL3D::CParticleSystemShape *good0 = static_cast<NL3D::CParticleSystemShape *>(bank.getShape("r26_good.ps"));
	NL3D::CParticleSystemShape *bad = static_cast<NL3D::CParticleSystemShape *>(bank.getShape("r26_damaged.ps"));

	CWarnings warnings;
	NL3D::CParticleSystem *system = good0->instanciatePS(scene);
	ASSERT_TRUE(system);
	delete system;
	EXPECT_FALSE(good0->isSystemRefused());
	EXPECT_TRUE(warnings.assetErrors().empty());

	EXPECT_EQ(nullptr, bad->instanciatePS(scene));
	EXPECT_TRUE(bad->isSystemRefused());
	ASSERT_EQ(1u, warnings.assetErrors().size());
	EXPECT_NE(std::string::npos, warnings.assetErrors()[0].find("'r26_damaged.ps'")) << warnings.assetErrors()[0];
	EXPECT_NE(std::string::npos, warnings.assetErrors()[0].find("mass is not positive")) << warnings.assetErrors()[0];

	// an instance of it, as an instance group places one: its model is invalid and holds no system, said no more
	NL3D::CTransformShape *instance = scene.createInstance("r26_damaged.ps");
	NL3D::CParticleSystemModel *model = dynamic_cast<NL3D::CParticleSystemModel *>(instance);
	ASSERT_TRUE(model);
	model->forceInstanciate();
	EXPECT_TRUE(model->isInvalid());
	EXPECT_EQ(nullptr, model->getPS());
	EXPECT_EQ(nullptr, bad->instanciatePS(scene));
	EXPECT_EQ(1u, warnings.assetErrors().size());
	scene.deleteInstance(instance);
}
