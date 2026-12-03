/**
 * \file ut_3d_shape_bank.test.cpp
 * \brief NL3D::CShapeBank and the shape stream with files that do not read: nothing of a refused file stays
 * allocated, a refused file is read once however often its shape is asked for, synchronously or not, and is read
 * again once it changes, the bank is reset or the program adds a shape of its name; the files of the shape classes
 * cut at many places are refused without a crash.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026  by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE.  If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/async_file_manager.h>
#include <nel/misc/class_registry.h>
#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/file.h>
#include <nel/misc/log.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/misc/smart_ptr.h>
#include <nel/misc/stream.h>

#include <nel/3d/async_file_manager_3d.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_multi_lod.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/texture_blend.h>
#include <nel/3d/water_pool_manager.h>
#include <nel/3d/water_shape.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#ifdef NL_OS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "ut_pipeline_scratch.h"

/// A part of the test's shape, read as a polymorphic object inside it: the live ones are counted
class CUTCountedPart : public NLMISC::IStreamable
{
public:
	static int Live;
	uint32 Value;
	CUTCountedPart()
	    : Value(0)
	{
		++Live;
	}
	~CUTCountedPart() override { --Live; }
	void serial(NLMISC::IStream &f) override { f.serial(Value); }
	NLMISC_DECLARE_CLASS(CUTCountedPart);
};
int CUTCountedPart::Live = 0;

/// The test's shape: its part (which it owns), then a value; the live ones are counted
class CUTCountedShape : public NL3D::IShape
{
public:
	static int Live;
	CUTCountedPart *Part;
	uint32 Value;
	CUTCountedShape()
	    : Part(nullptr)
	    , Value(0)
	{
		++Live;
	}
	~CUTCountedShape() override
	{
		delete Part;
		--Live;
	}
	void serial(NLMISC::IStream &f) override
	{
		f.serialPolyPtr(Part);
		f.serial(Value);
	}
	void render(NL3D::IDriver *, NL3D::CTransformShape *, bool) override { }
	void flushTextures(NL3D::IDriver &, uint) override { }
	float getNumTriangles(float) override { return 0.f; }
	NLMISC_DECLARE_CLASS(CUTCountedShape);
};
int CUTCountedShape::Live = 0;

namespace {

// An exception that ends a loading thread ends this process without the system's crash dialog
struct CNoCrashDialog
{
	CNoCrashDialog()
	{
#ifdef NL_OS_WINDOWS
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
	}
};
CNoCrashDialog s_NoCrashDialog;

class CRegister : public testing::Environment
{
public:
	void SetUp() override
	{
		// the search paths need the NeL context, which a test run alone has not made yet
		NLMISC::INelContext::getInstance();
		NL3D::registerSerial3d();
		NLMISC_REGISTER_CLASS(CUTCountedPart);
		NLMISC_REGISTER_CLASS(CUTCountedShape);
	}
};
testing::Environment *const s_Register = testing::AddGlobalTestEnvironment(new CRegister);

std::string shapeBytes(NL3D::IShape *shape)
{
	NLMISC::CMemStream s(false);
	NL3D::CShapeStream ss(shape);
	ss.serial(s);
	return std::string((const char *)s.buffer(), s.length());
}

/// The file of a test's shape with its part: whole, or without its last bytes
std::string countedShapeBytes(uint32 cut = 0)
{
	CUTCountedShape *shape = new CUTCountedShape();
	shape->Part = new CUTCountedPart();
	shape->Part->Value = 7;
	shape->Value = 9;
	const std::string bytes = shapeBytes(shape);
	delete shape;
	return bytes.substr(0, bytes.size() - cut);
}

/// A triangle, as the mesh builds take it
NL3D::CMesh::CMeshBuild triangleBuild()
{
	NL3D::CMesh::CMeshBuild triangle;
	triangle.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::TexCoord0Flag;
	triangle.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 0.f));
	triangle.Vertices.push_back(NLMISC::CVector(1.f, 0.f, 0.f));
	triangle.Vertices.push_back(NLMISC::CVector(0.f, 0.f, 1.f));
	triangle.Faces.resize(1);
	triangle.Faces[0].MaterialId = 0;
	for (uint k = 0; k < 3; ++k)
	{
		triangle.Faces[0].Corner[k].Vertex = (sint32)k;
		triangle.Faces[0].Corner[k].Normal = NLMISC::CVector(0.f, -1.f, 0.f);
		triangle.Faces[0].Corner[k].Uvws[0] = NLMISC::CUVW((float)k, 0.f, 0.f);
	}
	return triangle;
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

/// Waits for an asynchronous load of the bank to end; its last state
NL3D::CShapeBank::TShapeState waitAsync(NL3D::CShapeBank &bank, const std::string &name)
{
	NL3D::CShapeBank::TShapeState state = bank.getPresentState(name);
	for (uint wait = 0; wait < 1000 && state != NL3D::CShapeBank::AsyncLoad_Error && state != NL3D::CShapeBank::Present; ++wait)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
		bank.processWaitingShapes();
		state = bank.getPresentState(name);
	}
	return state;
}

/// A scratch folder on the search path while it lives
class CScratchPath : public NLUTPIPELINE::CScratchDir
{
public:
	explicit CScratchPath(const std::string &name)
	    : CScratchDir(name)
	{
		NLMISC::CPath::addSearchPath(dir(), false, false);
	}
	~CScratchPath() { NLMISC::CPath::clearMap(); }
	/// Writes a file that the search path finds
	void put(const std::string &name, const std::string &bytes)
	{
		write(name, bytes);
		NLMISC::CPath::addSearchFile(dir() + name);
	}
};

} // namespace

TEST(CUT3DShapeStream, nothingOfAShapeThatDoesNotReadStaysAllocated)
{
	ASSERT_EQ(0, CUTCountedShape::Live);
	ASSERT_EQ(0, CUTCountedPart::Live);
	// cut in its part (the part's serial throws), and after its part (the shape's serial throws, with its part held)
	const uint32 cuts[] = { 6, 2 };
	for (uint c = 0; c < 2; ++c)
	{
		SCOPED_TRACE(cuts[c]);
		const std::string bytes = countedShapeBytes(cuts[c]);
		NLMISC::CMemStream s(true);
		s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
		NL3D::CShapeStream ss;
		EXPECT_THROW(ss.serial(s), NLMISC::EStream);
		EXPECT_EQ(nullptr, ss.getShapePointer());
		EXPECT_EQ(0, CUTCountedShape::Live);
		EXPECT_EQ(0, CUTCountedPart::Live);
	}
	// whole, it reads
	const std::string bytes = countedShapeBytes();
	NLMISC::CMemStream s(true);
	s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
	NL3D::CShapeStream ss;
	ss.serial(s);
	NLMISC::CSmartPtr<NL3D::IShape> read = ss.getShapePointer();
	ASSERT_TRUE(read);
	EXPECT_EQ(9u, static_cast<CUTCountedShape *>((NL3D::IShape *)read)->Value);
	EXPECT_EQ(1, CUTCountedShape::Live);
	EXPECT_EQ(1, CUTCountedPart::Live);
	read = nullptr;
	EXPECT_EQ(0, CUTCountedShape::Live);
	EXPECT_EQ(0, CUTCountedPart::Live);
}

TEST(CUT3DShapeStream, theShapeClassesCutAnywhereAreRefusedWithoutACrash)
{
	// a mesh, a mesh of two lods (its geometries read as polymorphic objects) and a skeleton
	std::vector<std::pair<std::string, std::string>> files;
	{
		NL3D::CMeshBase::CMeshBaseBuild base;
		base.Materials.resize(1);
		NL3D::CMesh::CMeshBuild build = triangleBuild();
		NLMISC::CSmartPtr<NL3D::CMesh> mesh = new NL3D::CMesh();
		mesh->build(base, build);
		files.push_back(std::make_pair(std::string("mesh"), shapeBytes(mesh)));
	}
	{
		NL3D::CMeshMultiLod::CMeshMultiLodBuild build;
		build.BaseMesh.Materials.resize(1);
		build.LodMeshes.resize(2);
		for (uint l = 0; l < 2; ++l)
		{
			NL3D::CMesh::CMeshBuild triangle = triangleBuild();
			NL3D::CMeshGeom *geom = new NL3D::CMeshGeom();
			geom->build(triangle, 1);
			build.LodMeshes[l].MeshGeom = geom;
			build.LodMeshes[l].DistMax = 10.f * (float)(l + 1);
		}
		NLMISC::CSmartPtr<NL3D::CMeshMultiLod> mesh = new NL3D::CMeshMultiLod();
		mesh->build(build);
		files.push_back(std::make_pair(std::string("multi lod mesh"), shapeBytes(mesh)));
	}
	{
		std::vector<NL3D::CBoneBase> bones(2);
		bones[0].Name = "root";
		bones[1].Name = "arm";
		bones[1].FatherId = 0;
		bones[1].LodDisableDistance = 10.f;
		NLMISC::CSmartPtr<NL3D::CSkeletonShape> skeleton = new NL3D::CSkeletonShape();
		skeleton->build(bones);
		files.push_back(std::make_pair(std::string("skeleton"), shapeBytes(skeleton)));
	}
	CWarnings quiet;
	for (size_t f = 0; f < files.size(); ++f)
	{
		SCOPED_TRACE(files[f].first);
		const std::string &bytes = files[f].second;
		// every length from the class name on, the whole file excepted
		for (size_t length = 8; length < bytes.size(); ++length)
		{
			NLMISC::CMemStream s(true);
			s.fill((const uint8 *)bytes.data(), (uint32)length);
			NL3D::CShapeStream ss;
			bool refused = false;
			try
			{
				ss.serial(s);
			}
			catch (const NLMISC::EStream &)
			{
				refused = true;
			}
			EXPECT_TRUE(refused) << length << " of " << bytes.size();
			EXPECT_EQ(nullptr, ss.getShapePointer()) << length;
		}
	}
}

TEST(CUT3DShapeStream, aWaterShapeNoModelShowedTouchesNoGlobalWhenItGoes)
{
	// water whose environment maps are blend textures, as the game's water has: the shapes a model shows are in the
	// water pool manager's list, which the main thread changes; one deleted by the loading thread must not reach it
	NLMISC::CSmartPtr<NL3D::CWaterShape> water = new NL3D::CWaterShape();
	NLMISC::CPolygon2D square;
	square.Vertices.push_back(NLMISC::CVector2f(0.f, 0.f));
	square.Vertices.push_back(NLMISC::CVector2f(1.f, 0.f));
	square.Vertices.push_back(NLMISC::CVector2f(1.f, 1.f));
	square.Vertices.push_back(NLMISC::CVector2f(0.f, 1.f));
	water->setShape(square);
	water->setEnvMap(0, new NL3D::CTextureBlend());
	water->setEnvMap(1, new NL3D::CTextureBlend());
	const std::string bytes = shapeBytes(water);
	const uint32 unregistrations = NL3D::GetWaterPoolManager().getNumUnregistrations();
	// cut anywhere (also after its environment maps), the shape read so far is deleted
	CWarnings quiet;
	for (size_t length = 8; length < bytes.size(); ++length)
	{
		NLMISC::CMemStream s(true);
		s.fill((const uint8 *)bytes.data(), (uint32)length);
		NL3D::CShapeStream ss;
		EXPECT_THROW(ss.serial(s), NLMISC::EStream) << length;
	}
	// whole, read and let go without a model showing it
	{
		NLMISC::CMemStream s(true);
		s.fill((const uint8 *)bytes.data(), (uint32)bytes.size());
		NL3D::CShapeStream ss;
		ss.serial(s);
		NLMISC::CSmartPtr<NL3D::IShape> read = ss.getShapePointer();
		ASSERT_TRUE(dynamic_cast<NL3D::CWaterShape *>((NL3D::IShape *)read));
	}
	water = nullptr;
	EXPECT_EQ(unregistrations, NL3D::GetWaterPoolManager().getNumUnregistrations());
}

TEST(CUT3DShapeBank, aRefusedFileIsReadOnceAndSaysItsErrorOnce)
{
	CScratchPath scratch("shape_bank_refused");
	scratch.put("ut_bank_cut.shape", countedShapeBytes(2));
	NL3D::CShapeBank bank;
	CWarnings warnings;
	const uint32 opened = NLMISC::CIFile::getNumFileOpen();
	for (uint i = 0; i < 50; ++i)
	{
		bank.load("ut_bank_cut.shape");
		EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_bank_cut.shape"));
	}
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	const std::vector<std::string> errors = warnings.assetErrors();
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("ut_bank_cut.shape")) << errors[0];
	EXPECT_EQ(0, CUTCountedShape::Live);
	EXPECT_EQ(0, CUTCountedPart::Live);

	// asked for asynchronously, it gives no shape without being read
	bank.loadAsync("ut_bank_cut.shape", nullptr, NLMISC::CVector::Null, nullptr, 0);
	EXPECT_EQ(NL3D::CShapeBank::AsyncLoad_Error, waitAsync(bank, "ut_bank_cut.shape"));
	bank.cancelLoadAsync("ut_bank_cut.shape");
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	EXPECT_EQ(1u, warnings.assetErrors().size());
	NL3D::CAsyncFileManager3D::terminate();
	NLMISC::CAsyncFileManager::terminate();
}

TEST(CUT3DShapeBank, aFileRefusedByTheLoadingThreadIsNotReadAgain)
{
	CScratchPath scratch("shape_bank_refused_async");
	scratch.put("ut_bank_cut_async.shape", countedShapeBytes(6));
	NL3D::CShapeBank bank;
	CWarnings warnings;
	const uint32 opened = NLMISC::CIFile::getNumFileOpen();
	bank.loadAsync("ut_bank_cut_async.shape", nullptr, NLMISC::CVector::Null, nullptr, 0);
	EXPECT_EQ(NL3D::CShapeBank::AsyncLoad_Error, waitAsync(bank, "ut_bank_cut_async.shape"));
	bank.cancelLoadAsync("ut_bank_cut_async.shape");
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	EXPECT_EQ(0, CUTCountedShape::Live);
	EXPECT_EQ(0, CUTCountedPart::Live);
	for (uint i = 0; i < 10; ++i)
		bank.load("ut_bank_cut_async.shape");
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	EXPECT_EQ(1u, warnings.assetErrors().size());
	NL3D::CAsyncFileManager3D::terminate();
	NLMISC::CAsyncFileManager::terminate();
}

TEST(CUT3DShapeBank, aRefusedFileIsReadAgainWhenItMayHaveChanged)
{
	CScratchPath scratch("shape_bank_refused_again");
	scratch.put("ut_bank_again.shape", countedShapeBytes(2));
	NL3D::CShapeBank bank;
	CWarnings quiet;
	uint32 opened = NLMISC::CIFile::getNumFileOpen();
	bank.load("ut_bank_again.shape");
	bank.load("ut_bank_again.shape");
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());

	// after a reset of the bank
	bank.reset();
	bank.load("ut_bank_again.shape");
	EXPECT_EQ(opened + 2, NLMISC::CIFile::getNumFileOpen());
	EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_bank_again.shape"));

	// after the program gave a shape of that name (which the default cache lets go when it is released)
	bank.add("ut_bank_again.shape", new CUTCountedShape());
	EXPECT_EQ(NL3D::CShapeBank::Present, bank.getPresentState("ut_bank_again.shape"));
	bank.release(bank.addRef("ut_bank_again.shape"));
	EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_bank_again.shape"));
	bank.load("ut_bank_again.shape");
	EXPECT_EQ(opened + 3, NLMISC::CIFile::getNumFileOpen());

	// a new version of the file is read, and loads
	scratch.put("ut_bank_again.shape", countedShapeBytes());
	bank.load("ut_bank_again.shape");
	EXPECT_EQ(opened + 4, NLMISC::CIFile::getNumFileOpen());
	EXPECT_EQ(NL3D::CShapeBank::Present, bank.getPresentState("ut_bank_again.shape"));
	bank.reset();
}

namespace {

/// A shape file whose object is of the class given, with a value after its class name
std::string fileOfClass(const std::string &className)
{
	NLMISC::CMemStream s(false);
	s.serialCheck(NELID("PAHS"));
	uint64 id = 1;
	s.serial(id);
	std::string name = className;
	s.serial(name);
	uint32 value = 7;
	s.serial(value);
	return std::string((const char *)s.buffer(), s.length());
}

} // namespace

TEST(CUT3DShapeBank, aShapeOfAClassThisBuildDoesNotHaveIsLeftOut)
{
	CScratchPath scratch("shape_bank_unknown");
	scratch.put("ut_bank_unknown.shape", fileOfClass("CUTNoSuchShape"));
	NL3D::CShapeBank bank;
	CWarnings warnings;
	const uint32 opened = NLMISC::CIFile::getNumFileOpen();
	for (uint i = 0; i < 5; ++i)
	{
		EXPECT_NO_THROW(bank.load("ut_bank_unknown.shape"));
		EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_bank_unknown.shape"));
	}
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	const std::vector<std::string> errors = warnings.assetErrors();
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("ut_bank_unknown.shape")) << errors[0];
	EXPECT_NE(std::string::npos, errors[0].find("CUTNoSuchShape")) << errors[0];
}

TEST(CUT3DShapeBank, aShapeOfAClassThisBuildDoesNotHaveIsLeftOutByTheLoadingThread)
{
	CScratchPath scratch("shape_bank_unknown_async");
	scratch.put("ut_bank_unknown_async.shape", fileOfClass("CUTNoSuchShape"));
	NL3D::CShapeBank bank;
	CWarnings warnings;
	const uint32 opened = NLMISC::CIFile::getNumFileOpen();
	bank.loadAsync("ut_bank_unknown_async.shape", nullptr, NLMISC::CVector::Null, nullptr, 0);
	EXPECT_EQ(NL3D::CShapeBank::AsyncLoad_Error, waitAsync(bank, "ut_bank_unknown_async.shape"));
	bank.cancelLoadAsync("ut_bank_unknown_async.shape");
	bank.load("ut_bank_unknown_async.shape");
	EXPECT_EQ(opened + 1, NLMISC::CIFile::getNumFileOpen());
	const std::vector<std::string> errors = warnings.assetErrors();
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("CUTNoSuchShape")) << errors[0];
	NL3D::CAsyncFileManager3D::terminate();
	NLMISC::CAsyncFileManager::terminate();
}

TEST(CUT3DShapeBank, anObjectOfAnotherClassIsNoShape)
{
	// a class this build has that is not a shape (a damaged class name): refused, and deleted
	CScratchPath scratch("shape_bank_other_class");
	scratch.put("ut_bank_part.shape", fileOfClass("CUTCountedPart"));
	NL3D::CShapeBank bank;
	CWarnings warnings;
	EXPECT_NO_THROW(bank.load("ut_bank_part.shape"));
	EXPECT_EQ(NL3D::CShapeBank::NotPresent, bank.getPresentState("ut_bank_part.shape"));
	EXPECT_EQ(0, CUTCountedPart::Live);
	const std::vector<std::string> errors = warnings.assetErrors();
	ASSERT_EQ(1u, errors.size());
	EXPECT_NE(std::string::npos, errors[0].find("CUTCountedPart, which is not a shape")) << errors[0];
}

/* end of file */
