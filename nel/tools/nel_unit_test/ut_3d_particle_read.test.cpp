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
#include <nel/misc/class_registry.h>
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
#include <nel/3d/ps_emitter.h>
#include <nel/3d/ps_face_look_at.h>
#include <nel/3d/ps_float.h>
#include <nel/3d/ps_force.h>
#include <nel/3d/ps_int.h>
#include <nel/3d/ps_light.h>
#include <nel/3d/ps_located.h>
#include <nel/3d/ps_sound.h>
#include <nel/3d/ps_zone.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_grouped.h>

#include <limits>
#include <memory>
#include <string>
#include <vector>

/// A dot read by its own class name, deleted with its located: the live ones are counted
class CUTCountedDot : public NL3D::CPSDot
{
public:
	static int Live;
	CUTCountedDot() { ++Live; }
	~CUTCountedDot() override { --Live; }
	NLMISC_DECLARE_CLASS(CUTCountedDot);
};
int CUTCountedDot::Live = 0;

namespace {

class CRegister : public testing::Environment
{
public:
	void SetUp() override
	{
		NLMISC::INelContext::getInstance();
		NL3D::registerSerial3d();
		NLMISC_REGISTER_CLASS(CUTCountedDot);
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

/// The bytes of a system of a located whose face particles take an animated texture of one texture twice: the second is
/// written as a reference to the first, which reference is given as by
std::string groupedTextureSystemBytes(std::string &reference)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	NL3D::CPSFaceLookAt *face = new NL3D::CPSFaceLookAt;
	located->bind(face);
	NLMISC::CSmartPtr<NL3D::ITexture> textures[2];
	textures[0] = textures[1] = new NL3D::CTextureFile("r27_grouped.tga");
	NL3D::CTextureGrouped *grouped = new NL3D::CTextureGrouped;
	grouped->setTextures(textures, 2, false);
	static_cast<NL3D::CPSTexturedParticle *>(face)->setTextureGroup(grouped);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	const std::string bytes((const char *)s.buffer(), s.length());
	// (the id of the texture is written before its class name, and alone where it is named again)
	const size_t name = bytes.find(stringBytes("CTextureFile"));
	EXPECT_NE(std::string::npos, name);
	EXPECT_GE(name, sizeof(uint64));
	reference = bytes.substr(name - sizeof(uint64), sizeof(uint64));
	return bytes;
}

/// The bytes of a system of a located whose dots live forever, or one second when finite, of the environment preset; or of no
/// preset with the values of that one
std::string presetSystemBytes(bool finite, bool preset)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	located->bind(new NL3D::CPSDot);
	if (finite)
		located->setInitialLife(1.f);
	system->activatePresetBehaviour(NL3D::CParticleSystem::EnvironmentFX);
	if (!preset)
		system->setAnimType(system->getAnimType()); // (any setter leaves the system of no preset)
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

/// A system of one particle that emits, as often as it can, into a located of 10 places: genNb particles at once, or, with a
/// scheme, the count of an attribute maker; the emitted particles inherit its speed
NL3D::CParticleSystem *emittingSystem(uint32 genNb, bool scheme)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *emitting = new NL3D::CPSLocated;
	NL3D::CPSLocated *emitted = new NL3D::CPSLocated;
	system->attach(emitting);
	system->attach(emitted);
	emitting->resize(1);
	emitted->resize(10);
	emitted->setInitialLife(0.1f);
	NL3D::CPSEmitterOmni *emitter = new NL3D::CPSEmitterOmni;
	emitting->bind(emitter);
	emitter->setEmittedType(emitted);
	emitter->setPeriod(0.01f);
	emitter->setSpeedInheritanceFactor(1.f);
	if (scheme)
		emitter->setGenNbScheme(new NL3D::CPSUIntBlender(genNb, genNb));
	else
		emitter->setGenNb(genNb);
	emitting->newElement(NLMISC::CVector::Null, NLMISC::CVector(0.f, 0.f, 1.f), nullptr, 0, NL3D::PSFXWorldMatrix);
	return system;
}

/// The particles of each located of a system after each of steps animation steps of 0.04 s, the system instanced in a
/// scene as a model of its shape (the source is deleted)
std::vector<std::vector<uint32> > stepSizes(NL3D::CParticleSystem *source, int steps)
{
	NL3D::CScene::registerBasics();
	NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape;
	shape->buildFromPS(*source);
	delete source;
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	NL3D::CShapeBank bank;
	scene.setShapeBank(&bank);
	bank.add("r27_steps.ps", shape);
	std::vector<std::vector<uint32> > sizes;
	NL3D::CParticleSystemModel *model = dynamic_cast<NL3D::CParticleSystemModel *>(scene.createInstance("r27_steps.ps"));
	EXPECT_TRUE(model);
	if (!model)
		return sizes;
	model->forceInstanciate();
	NL3D::CParticleSystem *system = model->getPS();
	EXPECT_TRUE(system);
	double time = 0.;
	for (int step = 0; system && step < steps; ++step)
	{
		time += 0.04;
		scene.animate(time, 0); // (a system steps once a frame)
		system->setSysMat(&NLMISC::CMatrix::Identity);
		system->setUserMatrix(&NLMISC::CMatrix::Identity);
		system->setViewMat(NLMISC::CMatrix::Identity);
		system->step(NL3D::CParticleSystem::Anim, 0.04f, *shape, *model);
		sizes.push_back(std::vector<uint32>());
		for (uint32 p = 0; p < system->getNbProcess(); ++p)
			if (const NL3D::CPSLocated *located = dynamic_cast<const NL3D::CPSLocated *>(system->getProcess(p)))
				sizes.back().push_back(located->getSize());
	}
	scene.deleteInstance(model);
	return sizes;
}

/// A system of one particle that emits, at its first step, five particles at once into a located of 20 places, each of which
/// emits once (emitOnce) or when the trigger of its extern id is pulled (externEmit), as many particles as its count scheme
/// gives, 3, into a third located of 100 places (the counts read as a batch); the first located's particle dies at the first
/// step and pulls the trigger of the id 'R27T'
NL3D::CParticleSystem *batchEmittingSystem(NL3D::CPSEmitter::TEmissionType type)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *root = new NL3D::CPSLocated;
	NL3D::CPSLocated *batch = new NL3D::CPSLocated;
	NL3D::CPSLocated *emitted = new NL3D::CPSLocated;
	system->attach(root);
	system->attach(batch);
	system->attach(emitted);
	root->resize(1);
	batch->resize(20);
	emitted->resize(100);
	batch->setInitialLife(10.f);
	emitted->setInitialLife(10.f);
	NL3D::CPSEmitterOmni *first = new NL3D::CPSEmitterOmni;
	root->bind(first);
	first->setEmittedType(batch);
	first->setEmissionType(NL3D::CPSEmitter::once);
	first->setGenNb(5);
	NL3D::CPSEmitterOmni *second = new NL3D::CPSEmitterOmni;
	batch->bind(second);
	second->setEmittedType(emitted);
	second->setEmissionType(type);
	second->setGenNbScheme(new NL3D::CPSUIntBlender(3, 3));
	if (type == NL3D::CPSEmitter::externEmit)
	{
		second->setExternID(NELID("R27T"));
		root->setInitialLife(0.02f);
		root->enableTriggerOnDeath(true);
		root->setTriggerEmitterID(NELID("R27T"));
	}
	root->newElement(NLMISC::CVector::Null, NLMISC::CVector::Null, nullptr, 0, NL3D::PSFXWorldMatrix);
	return system;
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

/// The copy of a bound object as the particle editors make one (DupPSLocatedBindable of the object viewer and of Studio):
/// one of a located is unbound from a copy of its system, one without a located (a copy, pasted) is written and read alone.
/// NULL with the stream error when it does not read.
NL3D::CPSLocatedBindable *editorCopy(NL3D::CPSLocatedBindable *in, std::string &error)
{
	try
	{
		NLMISC::CMemStream ms(false);
		NL3D::CParticleSystem *source = in->getOwner() ? in->getOwner()->getOwner() : nullptr;
		if (!source)
			ms.serialPolyPtr(in);
		else
			ms.serialPtr(source);
		std::vector<uint8> datas(ms.buffer(), ms.buffer() + ms.length());
		ms.resetPtrTable();
		ms.invert();
		ms.fill(&datas[0], (uint32)datas.size());
		if (!source)
		{
			NL3D::CPSLocatedBindable *copy = nullptr;
			ms.serialPolyPtr(copy);
			return copy;
		}
		NL3D::CParticleSystem *system = nullptr;
		ms.serialPtr(system);
		std::unique_ptr<NL3D::CParticleSystem> copied(system);
		// (the scene is not written; unbinding a mesh particle takes it)
		copied->setScene(source->getScene());
		NL3D::CPSLocated *located = NLMISC::safe_cast<NL3D::CPSLocated *>(copied->getProcess(source->getIndexOf(*in->getOwner())));
		return located->unbind(in->getOwner()->getIndexOf(in));
	}
	catch (const NLMISC::EStream &e)
	{
		error = e.what();
	}
	return nullptr;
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

// The spell preset bypasses the limit of the integration steps of a system, which one that cannot finish does not take
// (CParticleSystem::setBypassMaxNumIntegrationSteps)
TEST(CUTParticleRead, TheSpellPresetForASystemThatCannotFinishIsAStreamError)
{
	for (int finite = 0; finite < 2; ++finite)
	{
		// (the preset: the one byte where the systems of the environment preset and of none differ)
		const std::string environment = presetSystemBytes(finite != 0, true), none = presetSystemBytes(finite != 0, false);
		ASSERT_EQ(environment.size(), none.size());
		std::vector<size_t> differ;
		for (size_t k = 0; k < environment.size(); ++k)
			if (environment[k] != none[k])
				differ.push_back(k);
		ASSERT_EQ(1u, differ.size());
		EXPECT_EQ(std::string(), readError(environment));
		std::string spell = environment;
		spell[differ[0]] = (char)NL3D::CParticleSystem::SpellFX;
		if (finite)
			EXPECT_EQ(std::string(), readError(spell)) << "a system that finishes";
		else
			EXPECT_NE(std::string::npos, readError(spell).find("a system that cannot finish and bypasses the limit of its integration steps")) << readError(spell);
	}
}

// Emitters made in one step that emit once take, each, the count their scheme gives it
TEST(CUTParticleRead, EmittersMadeTogetherThatEmitOnceEachTakeTheirSchemesCount)
{
	const std::vector<std::vector<uint32> > sizes = stepSizes(batchEmittingSystem(NL3D::CPSEmitter::once), 3);
	ASSERT_EQ(3u, sizes.size());
	for (size_t k = 0; k < sizes.size(); ++k)
	{
		SCOPED_TRACE(k);
		ASSERT_EQ(3u, sizes[k].size());
		EXPECT_EQ(5u, sizes[k][1]);
		EXPECT_EQ(15u, sizes[k][2]) << "five emitters of three particles each";
	}
}

// Emitters with a count scheme whose trigger is pulled (a located that triggers them when its particle dies) each emit the
// count their scheme gives them, and the step ends
TEST(CUTParticleRead, TriggeredEmittersWithACountSchemeEachEmitTheirSchemesCount)
{
	const std::vector<std::vector<uint32> > sizes = stepSizes(batchEmittingSystem(NL3D::CPSEmitter::externEmit), 3);
	ASSERT_EQ(3u, sizes.size());
	ASSERT_EQ(3u, sizes.back().size());
	EXPECT_EQ(0u, sizes.back()[0]) << "the particle that pulls the trigger is gone";
	EXPECT_EQ(5u, sizes.back()[1]);
	EXPECT_EQ(15u, sizes.back()[2]) << "five emitters of three particles each";
}

// A number of cycles of an attribute maker that is not finite is a stream error; a negative one, which valid systems hold,
// reads
TEST(CUTParticleRead, ANumberOfCyclesThatIsNotFiniteIsAStreamError)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	NL3D::CPSDot *dot = new NL3D::CPSDot;
	located->bind(dot);
	NL3D::CPSColorBlender *color = new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White);
	color->setNbCycles(7.5f);
	dot->setColorScheme(color);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	const std::string bytes((const char *)s.buffer(), s.length());
	EXPECT_EQ(std::string(), readError(bytes));
	EXPECT_EQ(std::string(), readError(replaced(bytes, rawBytes(7.5f), rawBytes(-10.f)))) << "a negative count";
	const float cycles[] = { std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() };
	for (int k = 0; k < 3; ++k)
	{
		const std::string error = readError(replaced(bytes, rawBytes(7.5f), rawBytes(cycles[k])));
		EXPECT_NE(std::string::npos, error.find("that is not finite")) << error;
	}
}

// The index of the table of an attribute maker: a time of [0, 1] its place, a time out of it (a negative number of cycles,
// which valid systems hold, with a clamped input; the fractional part of a very large input) the nearest end
TEST(CUTParticleRead, ATimeOutOfItsRangeTakesTheNearestEndOfATable)
{
	EXPECT_EQ(0u, NL3D::PSTableIndex(0.f, 4));
	EXPECT_EQ(2u, NL3D::PSTableIndex(0.5f, 4));
	EXPECT_EQ(4u, NL3D::PSTableIndex(1.f, 4));
	EXPECT_EQ(0u, NL3D::PSTableIndex(-5.f, 4));
	EXPECT_EQ(4u, NL3D::PSTableIndex(7.f, 4));
	EXPECT_EQ(4u, NL3D::PSTableIndex(4e18f, 4));
	EXPECT_EQ(0u, NL3D::PSTableIndex(std::numeric_limits<float>::quiet_NaN(), 4));
}

// An input of an attribute maker so large that its fractional part is out of [0, 1] (the speed of a particle here) takes the
// nearest end of the attribute's table
TEST(CUTParticleRead, AnInputOfAnAttributeMakerOutOfItsRangeTakesTheEndOfItsTable)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *emitting = new NL3D::CPSLocated;
	NL3D::CPSLocated *emitted = new NL3D::CPSLocated;
	system->attach(emitting);
	system->attach(emitted);
	emitting->resize(1);
	emitted->resize(10);
	emitted->setInitialLife(10.f);
	NL3D::CPSEmitterOmni *emitter = new NL3D::CPSEmitterOmni;
	emitting->bind(emitter);
	emitter->setEmittedType(emitted);
	emitter->setPeriod(0.01f);
	const float speeds[] = { 1.f, 2.f, 3.f };
	NL3D::CPSFloatGradient *speed = new NL3D::CPSFloatGradient(speeds, 3, 4);
	NL3D::CPSInputType input;
	input.InputType = NL3D::CPSInputType::attrSpeed;
	speed->setInput(input);
	emitter->setEmitteeSpeedScheme(speed);
	emitting->newElement(NLMISC::CVector::Null, NLMISC::CVector(0.f, 0.f, 1e12f), nullptr, 0, NL3D::PSFXWorldMatrix);
	const std::vector<std::vector<uint32> > sizes = stepSizes(system, 3);
	ASSERT_EQ(3u, sizes.size());
	ASSERT_EQ(2u, sizes.back().size());
	EXPECT_LT(0u, sizes.back()[1]) << "the emission goes on";
}

// An emitter emits at once no more particles than a located holds, PSMaxEmission, the bound of the count field of the particle
// editors
TEST(CUTParticleRead, AnEmitterThatEmitsMoreParticlesAtOnceThanALocatedHoldsIsAStreamError)
{
	EXPECT_EQ(65535u, NL3D::PSMaxEmission);
	NL3D::CParticleSystem *system = emittingSystem(4243, false);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	const std::string bytes((const char *)s.buffer(), s.length());
	EXPECT_EQ(std::string(), readError(bytes));
	EXPECT_EQ(std::string(), readError(replaced(bytes, rawBytes((uint32)4243), rawBytes(NL3D::PSMaxEmission)))) << "the most a located holds";
	std::string error = readError(replaced(bytes, rawBytes((uint32)4243), rawBytes(NL3D::PSMaxEmission + 1)));
	EXPECT_NE(std::string::npos, error.find("the particles an emitter emits at once: 65536, more than 65535")) << error;
	error = readError(replaced(bytes, rawBytes((uint32)4243), rawBytes((uint32)0xFF000001)));
	EXPECT_NE(std::string::npos, error.find("the particles an emitter emits at once: 4278190081, more than 65535")) << error;
}

// A count of particles to emit at once that an attribute maker gives beyond what a located holds, or that is not positive as an
// int, makes no more particles than the emitted located takes: the steps of the system end
TEST(CUTParticleRead, AnEmissionOfAnAttributeMakersCountBeyondALocatedMakesWhatTheLocatedTakes)
{
	NL3D::CScene::registerBasics();
	const uint32 counts[] = { 0x40000000u, 0x80000000u };
	for (int k = 0; k < 2; ++k)
	{
		SCOPED_TRACE(counts[k]);
		NL3D::CParticleSystem *source = emittingSystem(counts[k], true);
		NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape;
		shape->buildFromPS(*source);
		delete source;
		NL3D::CScene scene(false);
		scene.initDefaultRoots();
		NL3D::CShapeBank bank;
		scene.setShapeBank(&bank);
		bank.add("r27_emission.ps", shape);
		NL3D::CParticleSystemModel *model = dynamic_cast<NL3D::CParticleSystemModel *>(scene.createInstance("r27_emission.ps"));
		ASSERT_TRUE(model);
		model->forceInstanciate();
		NL3D::CParticleSystem *system = model->getPS();
		ASSERT_TRUE(system);
		double time = 0.;
		for (int step = 0; step < 3; ++step)
		{
			time += 0.04;
			scene.animate(time, 0); // (a system steps once a frame)
			system->setSysMat(&NLMISC::CMatrix::Identity);
			system->setUserMatrix(&NLMISC::CMatrix::Identity);
			system->setViewMat(NLMISC::CMatrix::Identity);
			system->step(NL3D::CParticleSystem::Anim, 0.04f, *shape, *model);
		}
		const NL3D::CPSLocated *emitted = NLMISC::safe_cast<const NL3D::CPSLocated *>(system->getProcess(1));
		EXPECT_EQ(k == 0 ? 10u : 0u, emitted->getSize());
		scene.deleteInstance(model);
	}
}

// A time threshold of the integration below the smallest the particle editors take (PSMinTimeThreshold, a tenth of the smallest of
// the game data), or a limit of no integration step, is a stream error (a step makes a pass for each time threshold of the time it
// is given, and no fewer than one pass at its limit)
TEST(CUTParticleRead, AnIntegrationOfNoStepIsAStreamError)
{
	const float threshold = 0.0123f;
	const uint32 most = 7;
	NL3D::CPSLocated *first = nullptr;
	NL3D::CParticleSystem *system = testSystem(first);
	system->enableAccurateIntegration(true);
	system->setAccurateIntegrationParams(threshold, most, false, false);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	const std::string bytes((const char *)s.buffer(), s.length());
	const std::string both = rawBytes(threshold) + rawBytes(most);
	EXPECT_EQ(std::string(), readError(bytes));
	const float taken[] = { NL3D::PSMinTimeThreshold, 0.001f, 1.f };
	for (int k = 0; k < 3; ++k)
		EXPECT_EQ(std::string(), readError(replaced(bytes, both, rawBytes(taken[k]) + rawBytes(most)))) << taken[k];
	// (1e-17 is the threshold of a damaged file whose step did not end)
	const float thresholds[] = { 0.f, -0.0123f, 0.00009f, 1e-17f, std::numeric_limits<float>::quiet_NaN() };
	for (int k = 0; k < 5; ++k)
	{
		const std::string error = readError(replaced(bytes, both, rawBytes(thresholds[k]) + rawBytes(most)));
		EXPECT_NE(std::string::npos, error.find("a time threshold of the integration below 0.0001 s")) << error;
	}
	const std::string error = readError(replaced(bytes, both, rawBytes(threshold) + rawBytes((uint32)0)));
	EXPECT_NE(std::string::npos, error.find("a limit of no integration step")) << error;
}

// The integration passes of a step: one for each time threshold of the time it is given, and PSMaxIntegrationPasses at most, with
// the bypass of the limit of integration steps or with a limit beyond it (a threshold and a limit set in code, which a read refuses
// or no editor gives, and the time of a long frame)
TEST(CUTParticleRead, TheIntegrationPassesOfAStepAreBounded)
{
	NL3D::CScene::registerBasics();
	NL3D::CParticleSystem *source = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	source->attach(located);
	located->setInitialLife(1.f);
	located->bind(new NL3D::CPSDot);
	source->enableAccurateIntegration(true);
	source->setAccurateIntegrationParams(0.01f, 2, false, false);
	NL3D::CParticleSystemShape *shape = new NL3D::CParticleSystemShape;
	shape->buildFromPS(*source);
	delete source;
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	NL3D::CShapeBank bank;
	scene.setShapeBank(&bank);
	bank.add("r28_passes.ps", shape);
	NL3D::CParticleSystemModel *model = dynamic_cast<NL3D::CParticleSystemModel *>(scene.createInstance("r28_passes.ps"));
	ASSERT_TRUE(model);
	model->forceInstanciate();
	NL3D::CParticleSystem *system = model->getPS();
	ASSERT_TRUE(system);
	const struct
	{
		bool Bypass;
		float Threshold;
		uint32 Limit;
		float Time;
		uint32 Passes;
	} cases[] = {
		{ true, 0.01f, 2, 0.04f, 4 },
		{ true, 0.001f, 2, 1.f, 1000 },
		{ true, 0.000244140625f, 2, 0.5f, 2048 },
		{ true, 1e-6f, 2, 1.f, NL3D::PSMaxIntegrationPasses },
		{ true, 1e-20f, 2, 1.f, NL3D::PSMaxIntegrationPasses },
		{ true, 0.001f, 2, 1e30f, NL3D::PSMaxIntegrationPasses },
		{ false, 0.01f, 2, 0.04f, 2 },
		{ false, 1e-6f, 0xffffffffu, 1.f, NL3D::PSMaxIntegrationPasses },
	};
	double time = 0.;
	for (size_t k = 0; k < sizeof(cases) / sizeof(cases[0]); ++k)
	{
		SCOPED_TRACE(k);
		system->setBypassMaxNumIntegrationSteps(cases[k].Bypass);
		system->setAccurateIntegrationParams(cases[k].Threshold, cases[k].Limit, false, false);
		time += 1.;
		scene.animate(time, 0); // (a system steps once a frame)
		system->setSysMat(&NLMISC::CMatrix::Identity);
		system->setUserMatrix(&NLMISC::CMatrix::Identity);
		system->setViewMat(NLMISC::CMatrix::Identity);
		system->step(NL3D::CParticleSystem::Anim, cases[k].Time, *shape, *model);
		// (the time of one pass: the time given shared among the passes)
		const double passes = (double)cases[k].Time / (double)NL3D::CParticleSystem::EllapsedTime;
		ASSERT_EQ(cases[k].Passes, (uint32)(passes + 0.5));
	}
	scene.deleteInstance(model);
}

// A reference of the stream to an object read before that is not a texture, where an animated texture reads its textures:
// the system (which the stream reads first), or a located
TEST(CUTParticleRead, ATextureThatNamesAnObjectOfAnotherClassIsAStreamError)
{
	std::string reference;
	const std::string bytes = groupedTextureSystemBytes(reference);
	ASSERT_EQ(sizeof(uint64), reference.size());
	const size_t name = bytes.find(stringBytes("CTextureFile"));
	const size_t again = bytes.find(reference, name + stringBytes("CTextureFile").size());
	ASSERT_NE(std::string::npos, again);
	EXPECT_EQ(std::string(), readError(bytes)) << "the texture named again";
	const size_t locatedName = bytes.find(stringBytes("CPSLocated"));
	ASSERT_NE(std::string::npos, locatedName);
	const std::string others[] = { rawBytes((uint64)1), bytes.substr(locatedName - sizeof(uint64), sizeof(uint64)) };
	const char *const classes[] = { "CParticleSystem", "CPSLocated" };
	for (int k = 0; k < 2; ++k)
	{
		std::string damaged = bytes;
		damaged.replace(again, sizeof(uint64), others[k]);
		const std::string error = readError(damaged);
		EXPECT_NE(std::string::npos, error.find("which is not the class its reader takes")) << error;
		EXPECT_NE(std::string::npos, error.find(classes[k])) << error;
	}
}

// A bound object of each class, copied and pasted as the particle editors do it: the copy is unbound from a copy of its
// system, the paste writes and reads the copy alone, without a located; the located that takes the paste is its owner
TEST(CUTParticleRead, ABoundObjectCopiedAndPastedAsTheParticleEditorsDoItReadsAgain)
{
	// the particles, forces, emitters, zones, the sound and the light (CPSUtil::registerSerialParticleSystem); the sound last
	static const char *const classes[] = { "CPSFanLight", "CPSTailDot", "CPSRibbon", "CPSRibbonLookAt", "CPSShockWave", "CPSFace", "CPSMesh",
		"CPSConstraintMesh", "CPSDot", "CPSFaceLookAt", "CPSSpring", "CPSDirectionnalForce", "CPSGravity", "CPSBrownianForce", "CPSCentralGravity",
		"CPSFluidFriction", "CPSTurbul", "CPSCylindricVortex", "CPSMagneticForce", "CPSEmitterOmni", "CPSEmitterDirectionnal", "CPSEmitterRectangle",
		"CPSEmitterConic", "CPSSphericalEmitter", "CPSRadialEmitter", "CPSZonePlane", "CPSZoneSphere", "CPSZoneDisc", "CPSZoneRectangle",
		"CPSZoneCylinder", "CPSLight", "CPSSound" };
	NL3D::CScene::registerBasics();
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	for (size_t k = 0; k < sizeof(classes) / sizeof(classes[0]); ++k)
	{
		SCOPED_TRACE(classes[k]);
		NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
		system->setScene(&scene);
		NL3D::CPSLocated *a = new NL3D::CPSLocated;
		NL3D::CPSLocated *b = new NL3D::CPSLocated;
		system->attach(a);
		system->attach(b);
		NLMISC::IClassable *created = NLMISC::CClassRegistry::create(classes[k]);
		NL3D::CPSLocatedBindable *bound = dynamic_cast<NL3D::CPSLocatedBindable *>(created);
		ASSERT_TRUE(bound);
		ASSERT_TRUE(a->bind(bound));
		// a force or a zone acts on the other located, an emitter emits it
		if (NL3D::CPSTargetLocatedBindable *target = dynamic_cast<NL3D::CPSTargetLocatedBindable *>(bound))
			target->attachTarget(b);
		if (NL3D::CPSEmitter *emitter = dynamic_cast<NL3D::CPSEmitter *>(bound))
			emitter->setEmittedType(b);
		a->resize(10);
		b->resize(10);

		std::string error;
		NL3D::CPSLocatedBindable *copy = editorCopy(bound, error);
		ASSERT_TRUE(copy) << error;
		EXPECT_EQ(nullptr, copy->getOwner());
		NL3D::CPSLocatedBindable *pasted = editorCopy(copy, error);
		EXPECT_EQ(std::string(), error);
		ASSERT_TRUE(pasted);
		EXPECT_EQ(std::string(classes[k]), pasted->getClassName());
		EXPECT_EQ(nullptr, pasted->getOwner());
		EXPECT_TRUE(b->bind(pasted));
		EXPECT_EQ(b, pasted->getOwner());
		delete copy;
		delete system;
	}
}

namespace {

/// A bound object of the class T that can be written as if it had no located
template <class T>
struct COwnerless : public T
{
	NL3D::CPSLocated *forgetOwner()
	{
		NL3D::CPSLocated *owner = this->_Owner;
		this->_Owner = nullptr;
		return owner;
	}
	void restoreOwner(NL3D::CPSLocated *owner) { this->_Owner = owner; }
};

/// The bytes of a system of two locateds, the first holding a bound object of the class T that acts on the second (act), written
/// as if the bound object had no located
template <class T, class TAct>
std::string ownerlessActingBytes(TAct act)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *a = new NL3D::CPSLocated;
	NL3D::CPSLocated *b = new NL3D::CPSLocated;
	system->attach(a);
	system->attach(b);
	COwnerless<T> *bound = new COwnerless<T>;
	a->bind(bound);
	act(*bound, b);
	NL3D::CPSLocated *owner = bound->forgetOwner();
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	bound->restoreOwner(owner);
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

} // namespace

// A bound object that names no located and acts on one (a force or a zone on its targets, an emitter on the located it emits) is
// a stream error: read alone, as the particle editors paste one, a bound object acts on none
TEST(CUTParticleRead, ABoundObjectWithoutItsLocatedThatActsOnALocatedIsAStreamError)
{
	const std::string force = ownerlessActingBytes<NL3D::CPSGravity>([](NL3D::CPSGravity &g, NL3D::CPSLocated *b) { g.attachTarget(b); });
	EXPECT_NE(std::string::npos, readError(force).find("a bound object without its located that acts on a located")) << readError(force);
	const std::string zone = ownerlessActingBytes<NL3D::CPSZonePlane>([](NL3D::CPSZonePlane &z, NL3D::CPSLocated *b) { z.attachTarget(b); });
	EXPECT_NE(std::string::npos, readError(zone).find("a bound object without its located that acts on a located")) << readError(zone);
	const std::string emitter = ownerlessActingBytes<NL3D::CPSEmitterOmni>([](NL3D::CPSEmitterOmni &e, NL3D::CPSLocated *b) { e.setEmittedType(b); });
	EXPECT_NE(std::string::npos, readError(emitter).find("a bound object without its located that emits a located")) << readError(emitter);
}

namespace {

/// A dot that can be written as if it had no located
struct COwnerlessDot : public NL3D::CPSDot
{
	NL3D::CPSLocated *forgetOwner()
	{
		NL3D::CPSLocated *owner = _Owner;
		_Owner = nullptr;
		return owner;
	}
	void restoreOwner(NL3D::CPSLocated *owner) { _Owner = owner; }
};

} // namespace

// A bound object that a located holds and that names no located is refused by the located
TEST(CUTParticleRead, ABoundObjectOfALocatedThatNamesNoLocatedIsAStreamError)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	COwnerlessDot *dot = new COwnerlessDot;
	located->bind(dot);
	NL3D::CPSLocated *owner = dot->forgetOwner();
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	dot->restoreOwner(owner);
	delete system;
	const std::string bytes((const char *)s.buffer(), s.length());
	EXPECT_NE(std::string::npos, readError(bytes).find("a bound object of a located that is not its owner")) << readError(bytes);
}

// The particle editors load a system in edition mode (CParticleWorkspace::CNode::setup of the object viewer,
// CWorkspaceNode::setup of Studio), which throws nothing: a system that does not read gives none, and its shape says why,
// which the editors report
TEST(CUTParticleRead, AShapeWhoseSystemDoesNotReadSaysWhyToTheParticleEditors)
{
	NL3D::CParticleSystem *source = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	source->attach(located);
	located->bind(new NL3D::CPSDot);
	NL3D::CParticleSystemShape *built = new NL3D::CParticleSystemShape;
	built->buildFromPS(*source);
	delete source;
	NLMISC::CMemStream written(false);
	NL3D::CShapeStream(built).serial(written);
	delete built;
	// (a class the registry does not know)
	const std::string bytes = replaced(std::string((const char *)written.buffer(), written.length()), "CPSDot", "CPSDox");

	NL3D::CScene::registerBasics();
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	NL3D::CShapeBank bank;
	scene.setShapeBank(&bank);
	NLMISC::CMemStream read(true);
	read.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream stream;
	stream.serial(read);
	bank.add("r27_editor.ps", stream.getShapePointer());
	CWarnings warnings;
	NL3D::CParticleSystemModel *model = dynamic_cast<NL3D::CParticleSystemModel *>(scene.createInstance("r27_editor.ps"));
	ASSERT_TRUE(model);
	model->setEditionMode(true);
	EXPECT_EQ(nullptr, model->getPS());
	const NL3D::CParticleSystemShape *shape = NLMISC::safe_cast<NL3D::CParticleSystemShape *>((NL3D::IShape *)model->Shape);
	EXPECT_TRUE(shape->isSystemRefused());
	EXPECT_NE(std::string::npos, shape->getSystemRefusal().find("CPSDox")) << shape->getSystemRefusal();
	EXPECT_EQ(1u, warnings.assetErrors().size());
	scene.deleteInstance(model);
}

namespace {

/// A dot whose color scheme can be set to another's, as a damaged file names one
struct CSharingDot : public NL3D::CPSDot
{
	void setSchemeOnly(NL3D::CPSAttribMaker<NLMISC::CRGBA> *scheme) { _ColorScheme = scheme; }
};

/// A located that can hold a bound object twice, as a damaged file names one
struct CTwiceLocated : public NL3D::CPSLocated
{
	void holdAgain(NL3D::CPSLocatedBindable *bound) { _LocatedBoundCont.push_back(bound); }
	void forgetLast() { _LocatedBoundCont.pop_back(); }
};

} // namespace

// An attribute maker that a second object names, which would hold it as well, is a stream error
TEST(CUTParticleRead, AnAttributeMakerTwoObjectsHoldIsAStreamError)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	CSharingDot *first = new CSharingDot;
	CSharingDot *second = new CSharingDot;
	located->bind(first);
	located->bind(second);
	first->setColorScheme(new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White));
	second->setSchemeOnly(first->getColorScheme());
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	second->setSchemeOnly(nullptr);
	delete system;
	const std::string error = readError(std::string((const char *)s.buffer(), s.length()));
	EXPECT_NE(std::string::npos, error.find("names again is held by the reader of its first place")) << error;
}

// A bound object a located holds twice is a stream error
TEST(CUTParticleRead, ABoundObjectALocatedHoldsTwiceIsAStreamError)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	CTwiceLocated *located = new CTwiceLocated;
	system->attach(located);
	NL3D::CPSDot *dot = new NL3D::CPSDot;
	located->bind(dot);
	located->holdAgain(dot);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	located->forgetLast();
	delete system;
	const std::string error = readError(std::string((const char *)s.buffer(), s.length()));
	EXPECT_NE(std::string::npos, error.find("a bound object a located holds twice")) << error;
}

// A process a system holds twice is a stream error
TEST(CUTParticleRead, AProcessASystemHoldsTwiceIsAStreamError)
{
	CNamesRead names(true);
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	system->setName("R27_SYS");
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	located->bind(new NL3D::CPSDot);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	std::string bytes((const char *)s.buffer(), s.length());
	EXPECT_EQ(std::string(), readError(bytes));
	// (the processes: their count, then the first written whole, its id before its class name; the name of the system after them)
	const size_t className = bytes.find(stringBytes("CPSLocated"));
	ASSERT_NE(std::string::npos, className);
	ASSERT_GE(className, sizeof(uint64) + sizeof(uint32));
	const std::string id = bytes.substr(className - sizeof(uint64), sizeof(uint64));
	ASSERT_EQ(rawBytes((uint32)1), bytes.substr(className - sizeof(uint64) - sizeof(uint32), sizeof(uint32)));
	bytes.replace(className - sizeof(uint64) - sizeof(uint32), sizeof(uint32), rawBytes((uint32)2));
	const size_t name = bytes.find(stringBytes("R27_SYS"));
	ASSERT_NE(std::string::npos, name);
	bytes.insert(name, id);
	const std::string error = readError(bytes);
	EXPECT_NE(std::string::npos, error.find("a process a system holds twice")) << error;
}

namespace {

/// The copy of a located as the particle editors make one (DupPSLocated of the object viewer and of Studio): one of a system is
/// detached from a copy of its system, one without a system (a copy, pasted) is written and read alone. NULL with the stream error
/// when it does not read.
NL3D::CParticleSystemProcess *editorLocatedCopy(NL3D::CParticleSystemProcess *in, std::string &error)
{
	try
	{
		NLMISC::CMemStream ms(false);
		NL3D::CParticleSystem *source = in->getOwner();
		if (!source)
			ms.serialPolyPtr(in);
		else
			ms.serialPtr(source);
		std::vector<uint8> datas(ms.buffer(), ms.buffer() + ms.length());
		ms.resetPtrTable();
		ms.invert();
		ms.fill(&datas[0], (uint32)datas.size());
		if (!source)
		{
			NL3D::CParticleSystemProcess *copy = nullptr;
			ms.serialPolyPtr(copy);
			return copy;
		}
		NL3D::CParticleSystem *system = nullptr;
		ms.serialPtr(system);
		std::unique_ptr<NL3D::CParticleSystem> copied(system);
		copied->setScene(source->getScene());
		return copied->detach(source->getIndexOf(*in));
	}
	catch (const NLMISC::EStream &e)
	{
		error = e.what();
	}
	return nullptr;
}

/// The bytes of a system of two locateds, the first holding an emitter of the extern id 'R28X' that emits the second
std::string externIDSystemBytes()
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *a = new NL3D::CPSLocated;
	NL3D::CPSLocated *b = new NL3D::CPSLocated;
	system->attach(a);
	system->attach(b);
	NL3D::CPSEmitterOmni *emitter = new NL3D::CPSEmitterOmni;
	a->bind(emitter);
	emitter->setEmittedType(b);
	emitter->setEmissionType(NL3D::CPSEmitter::externEmit);
	emitter->setExternID(NELID("R28X"));
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

} // namespace

// A located whose bound object has an extern id, copied and pasted into a system as the particle editors do it: the system that
// takes it registers the id of the pasted object (a trigger finds it) and unregisters it when the located leaves, by its removal
// or when the system is deleted; a located detached from a system takes its ids along
TEST(CUTParticleRead, ALocatedPastedWithAnExternIDIsRegisteredInTheSystemThatTakesIt)
{
	const uint32 id = NELID("R28X");
	const std::string bytes = externIDSystemBytes();
	NL3D::CParticleSystem *source = readSystem(bytes);
	ASSERT_TRUE(source);
	EXPECT_EQ(1u, source->getNumLocatedBindableByExternID(id));
	std::string error;
	NL3D::CParticleSystemProcess *copy = editorLocatedCopy(source->getProcess(0), error);
	ASSERT_TRUE(copy) << error;
	EXPECT_EQ(nullptr, copy->getOwner());
	NL3D::CParticleSystemProcess *pasted = editorLocatedCopy(copy, error);
	ASSERT_TRUE(pasted) << error;
	delete copy;
	NL3D::CParticleSystem *target = readSystem(bytes);
	ASSERT_TRUE(target);
	ASSERT_TRUE(target->attach(pasted));
	ASSERT_EQ(2u, target->getNumLocatedBindableByExternID(id));
	const NL3D::CPSLocated *pastedLocated = NLMISC::safe_cast<NL3D::CPSLocated *>(pasted);
	const NL3D::CPSLocatedBindable *found[] = { target->getLocatedBindableByExternID(id, 0), target->getLocatedBindableByExternID(id, 1) };
	EXPECT_TRUE(found[0] == pastedLocated->getBoundObject(0) || found[1] == pastedLocated->getBoundObject(0)) << "a trigger finds the pasted emitter";
	// the located leaves by its removal: its id goes with it
	target->remove(pasted);
	EXPECT_EQ(1u, target->getNumLocatedBindableByExternID(id));
	// a located detached takes its ids along, and the system it joins registers them
	NL3D::CParticleSystemProcess *detached = target->detach(0);
	EXPECT_EQ(0u, target->getNumLocatedBindableByExternID(id));
	ASSERT_TRUE(source->attach(detached));
	EXPECT_EQ(2u, source->getNumLocatedBindableByExternID(id));
	// (each system deleted unregisters the ids it holds once)
	delete target;
	delete source;
}

// A merge that cannot be done, as a system that must finish takes one whose particles last forever: the system keeps its processes
// as they were, the ids of the processes that joined it before leave with them, and nothing the merge read is left; the shape
// merges again
TEST(CUTParticleRead, AMergeThatCannotBeDoneLeavesTheSystemAsItWas)
{
	// the system merged, each located with a counted dot: a located of particles that finish, one that emits the first (by the
	// extern id 'R29M') and pushes it by a force, one whose particles last forever, and one after it that finishes
	NL3D::CParticleSystem *source = new NL3D::CParticleSystem;
	NL3D::CPSLocated *finishing = new NL3D::CPSLocated;
	NL3D::CPSLocated *pushing = new NL3D::CPSLocated;
	NL3D::CPSLocated *forever = new NL3D::CPSLocated;
	NL3D::CPSLocated *after = new NL3D::CPSLocated;
	source->attach(finishing);
	source->attach(pushing);
	source->attach(forever);
	source->attach(after);
	after->setInitialLife(1.f);
	after->bind(new CUTCountedDot);
	finishing->setInitialLife(1.f);
	finishing->bind(new CUTCountedDot);
	pushing->setInitialLife(1.f);
	pushing->bind(new CUTCountedDot);
	NL3D::CPSEmitterOmni *emitter = new NL3D::CPSEmitterOmni;
	pushing->bind(emitter);
	emitter->setEmittedType(finishing);
	emitter->setExternID(NELID("R29M"));
	NL3D::CPSDirectionnalForce *force = new NL3D::CPSDirectionnalForce;
	pushing->bind(force);
	force->attachTarget(finishing);
	forever->bind(new CUTCountedDot);
	std::unique_ptr<NL3D::CParticleSystemShape> shape(new NL3D::CParticleSystemShape);
	shape->buildFromPS(*source);
	delete source;
	ASSERT_EQ(0, CUTCountedDot::Live);

	NL3D::CScene::registerBasics();
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	// the system that must finish: a located of particles of a second, whose dot has the extern id 'R29O'
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	system->setScene(&scene);
	NL3D::CPSLocated *own = new NL3D::CPSLocated;
	system->attach(own);
	own->setInitialLife(1.f);
	NL3D::CPSDot *dot = new NL3D::CPSDot;
	own->bind(dot);
	dot->setExternID(NELID("R29O"));
	system->setBypassMaxNumIntegrationSteps(true);
	ASSERT_EQ(1u, system->getNumLocatedBindableByExternID(NELID("R29O")));

	EXPECT_FALSE(system->merge(shape.get()));
	ASSERT_EQ(1u, system->getNbProcess());
	EXPECT_EQ(own, system->getProcess(0));
	EXPECT_EQ(system, own->getOwner());
	EXPECT_EQ(0u, system->getIndexOf(*own));
	EXPECT_EQ(1u, system->getNumLocatedBindableByExternID(NELID("R29O")));
	EXPECT_EQ(0u, system->getNumLocatedBindableByExternID(NELID("R29M"))) << "the id of the located that joined leaves with it";
	EXPECT_TRUE(system->canFinish());
	EXPECT_EQ(0, CUTCountedDot::Live) << "the locateds the merge read are deleted";

	// the shape merges into a system that need not finish, its four locateds after the one of the system
	NL3D::CParticleSystem *open = new NL3D::CParticleSystem;
	open->setScene(&scene);
	NL3D::CPSLocated *openOwn = new NL3D::CPSLocated;
	open->attach(openOwn);
	ASSERT_TRUE(open->merge(shape.get()));
	ASSERT_EQ(5u, open->getNbProcess());
	EXPECT_EQ(4, CUTCountedDot::Live);
	EXPECT_EQ(openOwn, open->getProcess(0));
	for (uint32 k = 0; k < open->getNbProcess(); ++k)
		EXPECT_EQ(k, open->getIndexOf(*open->getProcess(k)));
	EXPECT_EQ(1u, open->getNumLocatedBindableByExternID(NELID("R29M")));
	delete open;
	EXPECT_EQ(0, CUTCountedDot::Live);
	delete system;
}

// The processes after one detached from a system take the indices of their places, as after a removal: of three locateds, the
// first detached, the other two are 0 and 1
TEST(CUTParticleRead, TheProcessesAfterADetachedOneAreNumberedByTheirPlaces)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located[3];
	for (uint32 k = 0; k < 3; ++k)
	{
		located[k] = new NL3D::CPSLocated;
		ASSERT_TRUE(system->attach(located[k]));
		EXPECT_EQ(k, system->getIndexOf(*located[k]));
	}
	NL3D::CParticleSystemProcess *detached = system->detach(0);
	EXPECT_EQ(located[0], detached);
	EXPECT_EQ(nullptr, detached->getOwner());
	ASSERT_EQ(2u, system->getNbProcess());
	for (uint32 k = 0; k < 2; ++k)
	{
		EXPECT_EQ(located[k + 1], system->getProcess(k));
		EXPECT_EQ(k, system->getIndexOf(*system->getProcess(k)));
	}
	delete detached;
	delete system;
}

// A shape whose models share one system merged into another system: the merge reads a system of its own, whose processes it
// takes, and the shared system keeps its own, which the models of the shape still draw
TEST(CUTParticleRead, AMergeOfASharingShapeLeavesItsSharedSystemAsItWas)
{
	NL3D::CParticleSystem *source = new NL3D::CParticleSystem;
	source->enableSharing(true);
	for (int k = 0; k < 2; ++k)
	{
		NL3D::CPSLocated *located = new NL3D::CPSLocated;
		source->attach(located);
		located->bind(new CUTCountedDot);
	}
	std::unique_ptr<NL3D::CParticleSystemShape> shape(new NL3D::CParticleSystemShape);
	shape->buildFromPS(*source);
	delete source;
	ASSERT_TRUE(shape->isShared());
	ASSERT_EQ(0, CUTCountedDot::Live);

	NL3D::CScene::registerBasics();
	NL3D::CScene scene(false);
	scene.initDefaultRoots();
	// the system the models of the shape share (a reference that the deletion of the system empties)
	NLMISC::CRefPtr<NL3D::CParticleSystem> shared = shape->instanciatePS(scene);
	ASSERT_TRUE((NL3D::CParticleSystem *)shared != nullptr);
	ASSERT_EQ((NL3D::CParticleSystem *)shared, shape->instanciatePS(scene));
	ASSERT_EQ(2u, shared->getNbProcess());
	const NL3D::CParticleSystemProcess *sharedProcesses[] = { shared->getProcess(0), shared->getProcess(1) };

	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	system->setScene(&scene);
	system->attach(new NL3D::CPSLocated);
	ASSERT_TRUE(system->merge(shape.get()));
	ASSERT_EQ(3u, system->getNbProcess());
	ASSERT_TRUE((NL3D::CParticleSystem *)shared != nullptr) << "the shared system is deleted";
	ASSERT_EQ(2u, shared->getNbProcess());
	for (uint32 k = 0; k < 2; ++k)
	{
		EXPECT_EQ(sharedProcesses[k], shared->getProcess(k));
		EXPECT_EQ((NL3D::CParticleSystem *)shared, shared->getProcess(k)->getOwner());
		EXPECT_EQ(k, shared->getIndexOf(*shared->getProcess(k)));
		EXPECT_EQ(system, system->getProcess(k + 1)->getOwner());
		EXPECT_NE(sharedProcesses[k], system->getProcess(k + 1)) << "the merged system took a process of the shared one";
	}
	EXPECT_EQ((NL3D::CParticleSystem *)shared, shape->instanciatePS(scene)) << "the models of the shape share another system";
	EXPECT_EQ(4, CUTCountedDot::Live);
	delete system;
	EXPECT_EQ(2, CUTCountedDot::Live);
	delete (NL3D::CParticleSystem *)shared;
	EXPECT_EQ(0, CUTCountedDot::Live);
}

// A bound object unbound from a located of a system takes its extern id along, as a located detached from it does: a trigger no
// longer finds it there, and bound again in the system it is registered once; a bind that a system that must finish refuses
// leaves no id
TEST(CUTParticleRead, ABoundObjectUnboundTakesItsExternIDAlong)
{
	const uint32 id = NELID("R30U");
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *first = new NL3D::CPSLocated;
	NL3D::CPSLocated *second = new NL3D::CPSLocated;
	system->attach(first);
	system->attach(second);
	first->setInitialLife(1.f);
	second->setInitialLife(1.f);
	NL3D::CPSEmitterOmni *emitter = new NL3D::CPSEmitterOmni;
	ASSERT_TRUE(first->bind(emitter));
	emitter->setEmittedType(second);
	emitter->setExternID(id);
	ASSERT_EQ(1u, system->getNumLocatedBindableByExternID(id));

	NL3D::CPSLocatedBindable *unbound = first->unbind(first->getIndexOf(emitter));
	ASSERT_EQ(emitter, unbound);
	EXPECT_EQ(nullptr, unbound->getOwner());
	EXPECT_EQ(id, unbound->getExternID());
	EXPECT_EQ(0u, system->getNumLocatedBindableByExternID(id));
	EXPECT_EQ(nullptr, system->getLocatedBindableByExternID(id, 0));

	// bound again in the same system, it is found once, and leaves again with its id
	ASSERT_TRUE(second->bind(unbound));
	EXPECT_EQ(1u, system->getNumLocatedBindableByExternID(id));
	EXPECT_EQ(unbound, system->getLocatedBindableByExternID(id, 0));
	unbound = second->unbind(second->getIndexOf(unbound));
	EXPECT_EQ(0u, system->getNumLocatedBindableByExternID(id));
	delete unbound;

	// a system that must finish refuses dots that last forever: the refused dot leaves no id
	system->setBypassMaxNumIntegrationSteps(true);
	NL3D::CPSLocated *forever = new NL3D::CPSLocated;
	ASSERT_TRUE(system->attach(forever));
	NL3D::CPSDot *dot = new NL3D::CPSDot;
	dot->setExternID(id);
	EXPECT_FALSE(forever->bind(dot));
	EXPECT_EQ(nullptr, dot->getOwner());
	EXPECT_EQ(0u, forever->getNbBoundObjects());
	EXPECT_EQ(0u, system->getNumLocatedBindableByExternID(id));
	delete dot;
	delete system;
}

// An attribute of a located with less room than the located's capacity is a stream error: a new particle finds no place in it
// (CPSLocated::newElement), or a particle that dies none to remove
TEST(CUTParticleRead, AnAttributeOfALocatedWithLessRoomThanItsCapacityIsAStreamError)
{
	const std::string bytes = systemBytes();
	EXPECT_EQ(std::string(), readError(bytes));
	// (after the name of the first located: the version of its first attribute, then its capacity)
	const std::string error = readError(replaced(bytes, "R26_A\x05" + rawBytes((uint32)77), "R26_A\x05" + rawBytes((uint32)76)));
	EXPECT_NE(std::string::npos, error.find("a located whose attributes have less room than its capacity")) << error;
}

namespace {

/// An emitter that can drop the phase of its last particle, as a damaged file holds one
struct CShortPhaseEmitter : public NL3D::CPSEmitterOmni
{
	void dropLastPhase() { _Phase.remove(_Phase.getSize() - 1); }
};

/// A color memory that can drop the color of its last particle, as a damaged file holds one
struct CShortColorMemory : public NL3D::CPSColorMemory
{
	void dropLast() { _T.remove(_T.getSize() - 1); }
};

/// A system of a located of two particles, of 10 places, with a bound object made by bind, then changed by damage; its bytes
template <class T, class TDamage>
std::string twoParticleBytes(T *bound, TDamage damage)
{
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	system->attach(located);
	located->resize(10);
	located->bind(bound);
	located->newElement(NLMISC::CVector::Null, NLMISC::CVector::Null, nullptr, 0, NL3D::PSFXWorldMatrix);
	located->newElement(NLMISC::CVector::I, NLMISC::CVector::Null, nullptr, 0, NL3D::PSFXWorldMatrix);
	damage(*bound);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	return std::string((const char *)s.buffer(), s.length());
}

} // namespace

// What a bound object keeps for each particle of its located (an attribute, the memory of an attribute maker) that does not hold the
// particles of the located is a stream error, read with its system or alone as the particle editors paste a located; written as a
// system makes it, it reads
TEST(CUTParticleRead, ABoundObjectWhoseAttributesDoNotHoldTheParticlesOfItsLocatedIsAStreamError)
{
	const std::string fine = twoParticleBytes(new NL3D::CPSEmitterOmni, [](NL3D::CPSEmitterOmni &) {});
	EXPECT_EQ(std::string(), readError(fine));
	const std::string phase = twoParticleBytes(new CShortPhaseEmitter, [](CShortPhaseEmitter &e) { e.dropLastPhase(); });
	std::string error = readError(phase);
	EXPECT_NE(std::string::npos, error.find("a bound object of the class CPSEmitterOmni whose attributes for each particle do not hold the 2 particles of its located with room for 10"))
	    << error;
	CShortColorMemory *memory = new CShortColorMemory;
	memory->setScheme(new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White));
	const std::string color = twoParticleBytes(new NL3D::CPSDot, [memory](NL3D::CPSDot &d) {
		d.setColorScheme(memory);
		memory->dropLast();
	});
	error = readError(color);
	EXPECT_NE(std::string::npos, error.find("a bound object of the class CPSDot whose attributes for each particle do not hold the 2 particles")) << error;
	// the located alone, as the particle editors paste one
	NL3D::CParticleSystem *system = readSystem(fine);
	ASSERT_TRUE(system);
	NL3D::CPSLocated *located = NLMISC::safe_cast<NL3D::CPSLocated *>(system->getProcess(0));
	std::string copyError;
	NL3D::CParticleSystemProcess *copy = editorLocatedCopy(located, copyError);
	ASSERT_TRUE(copy) << copyError;
	NL3D::CParticleSystemProcess *pasted = editorLocatedCopy(copy, copyError);
	EXPECT_TRUE(pasted) << copyError;
	delete pasted;
	CShortPhaseEmitter *short_ = new CShortPhaseEmitter;
	NLMISC::safe_cast<NL3D::CPSLocated *>(copy)->bind(short_);
	short_->dropLastPhase();
	EXPECT_EQ(nullptr, editorLocatedCopy(copy, copyError));
	EXPECT_NE(std::string::npos, copyError.find("a bound object of the class CPSEmitterOmni whose attributes for each particle do not hold")) << copyError;
	delete copy;
	delete system;
}

// An attribute memory without the attribute maker of its values (it makes the value of each new particle with it), or a global color
// of a system made by an attribute maker with memory (it is taken at a distance), is a stream error
TEST(CUTParticleRead, AnAttributeMakerWithMemoryARunningSystemCannotUseIsAStreamError)
{
	const std::string empty = twoParticleBytes(new NL3D::CPSDot, [](NL3D::CPSDot &d) { d.setColorScheme(new NL3D::CPSColorMemory); });
	std::string error = readError(empty);
	EXPECT_NE(std::string::npos, error.find("an attribute memory without the attribute maker of its values")) << error;
	NL3D::CParticleSystem *system = new NL3D::CParticleSystem;
	system->attach(new NL3D::CPSLocated);
	NL3D::CPSColorMemory *memory = new NL3D::CPSColorMemory;
	memory->setScheme(new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White));
	system->setColorAttenuationScheme(memory);
	NLMISC::CMemStream s(false);
	s.serialPtr(system);
	delete system;
	error = readError(std::string((const char *)s.buffer(), s.length()));
	EXPECT_NE(std::string::npos, error.find("a global color made by an attribute maker with memory")) << error;
}

// Lights and sounds of a located that holds particles, whose attribute makers keep a value for each particle, read back as they were
// written: their readers add no value of their own for the particles read
TEST(CUTParticleRead, LightsAndSoundsOfALocatedWithParticlesReadBackAsWritten)
{
	NL3D::CPSLight *light = new NL3D::CPSLight;
	NL3D::CPSColorMemory *color = new NL3D::CPSColorMemory;
	color->setScheme(new NL3D::CPSColorBlender(NLMISC::CRGBA::Black, NLMISC::CRGBA::White));
	const std::string lights = twoParticleBytes(light, [color](NL3D::CPSLight &l) { l.setColorScheme(color); });
	NL3D::CPSSound *sound = new NL3D::CPSSound;
	NL3D::CPSFloatMemory *gain = new NL3D::CPSFloatMemory;
	gain->setScheme(new NL3D::CPSFloatBlender(0.f, 1.f));
	const std::string sounds = twoParticleBytes(sound, [gain](NL3D::CPSSound &s) { s.setGainScheme(gain); });
	for (const std::string &bytes : { lights, sounds })
	{
		NL3D::CParticleSystem *system = readSystem(bytes);
		ASSERT_TRUE(system);
		NLMISC::CMemStream again(false);
		again.serialPtr(system);
		EXPECT_EQ(bytes, std::string((const char *)again.buffer(), again.length()));
		delete system;
	}
}

// A located with parametric motion copied and pasted as the particle editors do it: the paste, read without a system, dates the
// motion of its particles at 0 as a system read with it does, and the system that takes it moves them
TEST(CUTParticleRead, ALocatedWithParametricMotionIsPastedAsTheParticleEditorsDoIt)
{
	NL3D::CParticleSystem *source = new NL3D::CParticleSystem;
	NL3D::CPSLocated *located = new NL3D::CPSLocated;
	source->attach(located);
	located->resize(10);
	located->bind(new NL3D::CPSDot);
	located->newElement(NLMISC::CVector::Null, NLMISC::CVector::I, nullptr, 0, NL3D::PSFXWorldMatrix);
	located->enableParametricMotion(true);
	ASSERT_TRUE(located->isParametricMotionEnabled());
	std::string error;
	NL3D::CParticleSystemProcess *copy = editorLocatedCopy(located, error);
	ASSERT_TRUE(copy) << error;
	NL3D::CParticleSystemProcess *pasted = editorLocatedCopy(copy, error);
	ASSERT_TRUE(pasted) << error;
	delete copy;
	NL3D::CPSLocated *pastedLocated = NLMISC::safe_cast<NL3D::CPSLocated *>(pasted);
	EXPECT_TRUE(pastedLocated->isParametricMotionEnabled());
	ASSERT_EQ(1u, pastedLocated->getSize());
	ASSERT_TRUE(source->attach(pasted));
	// one second after the date of its motion, the particle that left the origin at the speed I is at I
	pastedLocated->performParametricMotion(1.f);
	EXPECT_EQ(NLMISC::CVector::I, pastedLocated->getPos()[0]);
	delete source;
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
