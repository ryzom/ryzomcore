/**
 * \file ut_3d_shadow_skin.test.cpp
 * \brief The shadow skin of a plain skinned mesh (NL3D::CMesh): the vertices it gives the shadow map of its skeleton,
 * and a mesh of more vertices than the shadow map takes refused with one warning per shape.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 */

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
#include <string>
#include <vector>

#include <nel/misc/debug.h>
#include <nel/misc/displayer.h>
#include <nel/misc/log.h>
#include <nel/misc/vector.h>

#include <nel/3d/bone.h>
#include <nel/3d/mesh.h>
#include <nel/3d/mesh_instance.h>
#include <nel/3d/render_trav.h>
#include <nel/3d/scene.h>
#include <nel/3d/shape_bank.h>
#include <nel/3d/skeleton_model.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/transform_shape.h>
#include <nel/3d/vertex_buffer.h>

namespace {

// How far the bone "arm" of armSkeleton() stands above its father
const float ArmHeight = 5.f;

// A strip of faces along x, one unit wide, over the vertices of its two rows. The vertices from x = 2 on are bound
// to the bone "arm", the others to the bone "root". The mesh names "arm" first, the skeleton "root": the ids of the
// mesh are not those of the skeleton.
NL3D::CMesh::CMeshBuild skinnedStrip(uint faces)
{
	NL3D::CMesh::CMeshBuild mb;
	mb.VertexFlags = NL3D::CVertexBuffer::PositionFlag | NL3D::CVertexBuffer::NormalFlag | NL3D::CVertexBuffer::PaletteSkinFlag;
	const uint columns = (faces + 1) / 2 + 1;
	for (uint i = 0; i < columns; ++i)
	{
		mb.Vertices.push_back(NLMISC::CVector((float)i, 0.f, 0.f));
		mb.Vertices.push_back(NLMISC::CVector((float)i, 1.f, 0.f));
	}
	mb.BonesNames.push_back("arm");
	mb.BonesNames.push_back("root");
	mb.SkinWeights.resize(mb.Vertices.size());
	for (size_t v = 0; v < mb.Vertices.size(); ++v)
	{
		mb.SkinWeights[v].MatrixId[0] = mb.Vertices[v].x >= 2.f ? 0 : 1;
		mb.SkinWeights[v].Weights[0] = 1.f;
	}
	for (uint f = 0; f < faces; ++f)
	{
		const uint c = f / 2;
		const sint32 corners[3] = { (sint32)(f % 2 ? 2 * c + 1 : 2 * c), (sint32)(2 * c + 2), (sint32)(f % 2 ? 2 * c + 3 : 2 * c + 1) };
		NL3D::CMesh::CFace face;
		face.MaterialId = 0;
		face.SmoothGroup = 1;
		for (uint k = 0; k < 3; ++k)
		{
			face.Corner[k].Vertex = corners[k];
			face.Corner[k].Normal = NLMISC::CVector(0.f, 0.f, 1.f);
		}
		mb.Faces.push_back(face);
	}
	return mb;
}

// A root and its arm, which stands ArmHeight above it
NL3D::CSkeletonShape *armSkeleton()
{
	std::vector<NL3D::CBoneBase> bones(2);
	bones[0].Name = "root";
	bones[0].FatherId = -1;
	bones[1].Name = "arm";
	bones[1].FatherId = 0;
	bones[1].DefaultPos.setDefaultValue(NLMISC::CVector(0.f, 0.f, ArmHeight));
	NL3D::CSkeletonShape *skeleton = new NL3D::CSkeletonShape();
	skeleton->build(bones);
	return skeleton;
}

// Counts the warnings that contain a text, while it exists
class CShadowSkinTestWarnings : public NLMISC::IDisplayer
{
public:
	explicit CShadowSkinTestWarnings(const std::string &text)
	    : m_Text(text)
	    , m_Count(0)
	{
		NLMISC::createDebug();
		NLMISC::WarningLog->addDisplayer(this);
	}

	~CShadowSkinTestWarnings() override
	{
		NLMISC::WarningLog->removeDisplayer(this);
	}

	uint count() const { return m_Count; }

protected:
	void doDisplay(const NLMISC::CLog::TDisplayInfo & /* args */, const char *message) override
	{
		if (strstr(message, m_Text.c_str()) != NULL)
			++m_Count;
	}

private:
	std::string m_Text;
	uint m_Count;
};

// What a skeleton asks of its skins when it generates its shadow map
class CShadowSkinAccess : public NL3D::CMeshInstance
{
public:
	static bool supportsGrouping(const NL3D::CMeshInstance &instance)
	{
		return (instance.*(&CShadowSkinAccess::supportShadowSkinGrouping))();
	}
	static sint renderGeom(NL3D::CMeshInstance &instance, uint remainingVertices, uint8 *vbDest)
	{
		return (instance.*(&CShadowSkinAccess::renderShadowSkinGeom))(remainingVertices, vbDest);
	}
};

// A scene without a driver that holds a skeleton and an instance of a plain skinned mesh bound to it, the bones
// computed as the scene computes them before a render
class CBoundSkin
{
public:
	CBoundSkin(const char *shapeName, uint faces)
	    : Instance(nullptr)
	    , Skeleton(nullptr)
	{
		NL3D::CScene::registerBasics();
		NL3D::CMesh::CMeshBuild mb = skinnedStrip(faces);
		NL3D::CMeshBase::CMeshBaseBuild base;
		base.Materials.resize(1);
		Shape = new NL3D::CMesh();
		Shape->build(base, mb);
		m_Bank.add(shapeName, Shape);
		m_Bank.add("ut_shadow_skin.skel", armSkeleton());
		m_Scene = new NL3D::CScene(false);
		m_Scene->initDefaultRoots();
		m_Scene->setShapeBank(&m_Bank);
		Instance = dynamic_cast<NL3D::CMeshInstance *>(m_Scene->createInstance(shapeName));
		Skeleton = dynamic_cast<NL3D::CSkeletonModel *>(m_Scene->createInstance("ut_shadow_skin.skel"));
		Bound = Instance && Skeleton && Skeleton->bindSkin(Instance);
		if (Bound)
			Skeleton->traverseAnimDetail();
	}

	~CBoundSkin()
	{
		if (Bound)
			Skeleton->detachSkeletonSon(Instance);
		if (Instance)
			m_Scene->deleteInstance(Instance);
		if (Skeleton)
			m_Scene->deleteInstance(Skeleton);
		m_Scene->release();
		delete m_Scene;
	}

	NL3D::CMesh *Shape;
	NL3D::CMeshInstance *Instance;
	NL3D::CSkeletonModel *Skeleton;
	bool Bound;

private:
	NL3D::CShapeBank m_Bank;
	NL3D::CScene *m_Scene;
};

} // namespace

// A plain mesh skinned to a skeleton goes into the shadow map of the skeleton: it supports the grouping of shadow
// skins, and gives every vertex of its vertex buffer where its bone carries it
TEST(CUT3DShadowSkin, aPlainSkinnedMeshGivesItsVerticesWhereTheBonesCarryThem)
{
	CShadowSkinTestWarnings warnings("ut_shadow_skin_small.shape");
	CBoundSkin skin("ut_shadow_skin_small.shape", 8);
	ASSERT_TRUE(skin.Bound) << "the skin is not bound to the skeleton";
	const NL3D::CMeshGeom &geom = skin.Shape->getMeshGeom();
	const uint numVertices = geom.getNumShadowSkinVertices();
	ASSERT_EQ(numVertices, geom.getVertexBuffer().getNumVertices()) << "the shadow skin of a plain mesh is its vertex buffer";
	ASSERT_GE(numVertices, 10u);
	EXPECT_TRUE(geom.supportShadowSkinGrouping());
	EXPECT_TRUE(CShadowSkinAccess::supportsGrouping(*skin.Instance)) << "the skeleton leaves the skin out of its shadow map";

	// no room: nothing is written
	const NLMISC::CVector untouched(-1.f, -1.f, -1.f);
	std::vector<NLMISC::CVector> dest(numVertices + 1, untouched);
	EXPECT_EQ(-1, CShadowSkinAccess::renderGeom(*skin.Instance, numVertices - 1, (uint8 *)&dest[0]));
	EXPECT_EQ(untouched, dest[0]);

	// room: every vertex, raised by the height of the arm from x = 2 on, and nothing behind them
	ASSERT_EQ((sint)numVertices, CShadowSkinAccess::renderGeom(*skin.Instance, numVertices, (uint8 *)&dest[0]));
	uint raised = 0;
	for (uint v = 0; v < numVertices; ++v)
	{
		SCOPED_TRACE(v);
		const bool arm = dest[v].x >= 2.f;
		EXPECT_EQ(arm ? ArmHeight : 0.f, dest[v].z);
		EXPECT_TRUE(dest[v].y == 0.f || dest[v].y == 1.f);
		EXPECT_TRUE(dest[v].x >= 0.f && dest[v].x <= 5.f);
		if (arm)
			++raised;
	}
	EXPECT_GE(raised, 6u) << "the precondition: three columns of the strip are bound to the arm";
	EXPECT_LE(raised, numVertices - 4) << "the precondition: two columns of the strip are bound to the root";
	EXPECT_EQ(untouched, dest[numVertices]);
	EXPECT_EQ(0u, warnings.count());
}

// A plain skinned mesh of more vertices than the shadow map of a skeleton takes for a skin casts no shadow: the
// skeleton is told so, and the log says it once for the shape, with its name
TEST(CUT3DShadowSkin, aPlainSkinnedMeshOverTheVertexLimitIsRefusedWithOneWarning)
{
	CShadowSkinTestWarnings warnings("ut_shadow_skin_big.shape");
	// two vertices per column: one column more than the limit holds
	CBoundSkin skin("ut_shadow_skin_big.shape", NL3D_SHADOW_MESH_SKIN_MANAGER_MAXVERTICES);
	ASSERT_TRUE(skin.Bound) << "the skin is not bound to the skeleton";
	const NL3D::CMeshGeom &geom = skin.Shape->getMeshGeom();
	ASSERT_GT(geom.getNumShadowSkinVertices(), (uint)NL3D_SHADOW_MESH_SKIN_MANAGER_MAXVERTICES) << "the precondition: the mesh is over the limit";
	EXPECT_FALSE(geom.supportShadowSkinGrouping());
	EXPECT_EQ(0u, warnings.count()) << "a mesh that no skeleton asks for its shadow is no matter for the log";
	EXPECT_FALSE(CShadowSkinAccess::supportsGrouping(*skin.Instance));
	EXPECT_EQ(1u, warnings.count()) << "the refusal is silent";
	EXPECT_FALSE(CShadowSkinAccess::supportsGrouping(*skin.Instance));
	EXPECT_EQ(1u, warnings.count()) << "the refusal is logged at every shadow map";
}
