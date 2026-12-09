/**
 * \file ut_max_transform_reader.test.cpp
 * \brief The one reader of a node's transform controller (MAXSCENE::localPRS and the value readers under it): the
 * value of a key controller at tick 0 and its stored value, a scale with a turned axis system, the text that says what
 * the reader did not read, the stretch of a scale (MAXMATH::stretchM3) against the matrix composePRS makes of it, and
 * the nodes of the test scene of the .max tools that carry each kind of controller. Always run.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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
#include <nel/misc/file.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/zone.h>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "ut_pipeline_scratch.h"
#include "../3d/pipeline_max_export_common/biped_rig.h"
#include "../3d/pipeline_max_export_common/max_load.h"
#include "../3d/pipeline_max_export_common/max_math.h"
#include "../3d/pipeline_max_export_common/max_scene.h"
#include "../3d/pipeline_max_export_shape/scene_lib.h"
#include "../3d/pipeline_max/scene.h"
#include "../3d/pipeline_max/storage_object.h"
#include "../3d/pipeline_max/storage_stream.h"
#include "../3d/pipeline_max/builtin/control_keyframer.h"
#include "../3d/pipeline_max/builtin/i_node.h"
#include "../3d/pipeline_max/builtin/node_impl.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;

namespace {

typedef std::vector<uint8> TBytes;

float fromBits(uint32 bits)
{
	float f;
	memcpy(&f, &bits, sizeof(f));
	return f;
}

void put32(TBytes &b, uint32 v)
{
	for (int i = 0; i < 4; ++i)
		b.push_back((uint8)(v >> (8 * i)));
}

void putBits(TBytes &b, const uint32 *values, uint count)
{
	for (uint i = 0; i < count; ++i)
		put32(b, values[i]);
}

void putFloat(TBytes &b, float f)
{
	uint32 v;
	memcpy(&v, &f, 4);
	put32(b, v);
}

TBytes leaf(uint16 id, const TBytes &payload)
{
	TBytes b;
	b.push_back((uint8)id);
	b.push_back((uint8)(id >> 8));
	put32(b, (uint32)(payload.size() + 6));
	b.insert(b.end(), payload.begin(), payload.end());
	return b;
}

TBytes container(uint16 id)
{
	TBytes b;
	b.push_back((uint8)id);
	b.push_back((uint8)(id >> 8));
	put32(b, 6u | 0x80000000u);
	return b;
}

/// The chunks a key controller of the file holds: its default value, its range and its key table
TBytes keyframerObject(uint16 defaultId, const TBytes &defaultValue, uint16 keyId, const TBytes &keys)
{
	TBytes one, range, k3005;
	put32(one, 1);
	put32(range, 0);
	put32(range, 16000);
	put32(k3005, 0x186);
	TBytes b;
	const TBytes parts[] = { leaf(defaultId, defaultValue), leaf(0x2500, TBytes(8, 0)), leaf(0x3002, one), leaf(0x3003, range), container(0x2532), container(0x2533),
		container(0x2534), leaf(keyId, keys), leaf(0x3005, k3005) };
	for (const TBytes &p : parts)
		b.insert(b.end(), p.begin(), p.end());
	return b;
}

template <class T>
void readObject(T &obj, const TBytes &bytes)
{
	CStorageStream ss(bytes);
	obj.serial(ss);
	obj.parse(VersionUnknown);
}

void freeLoaded(PMAXLOAD::SLoadedMax &lm)
{
	delete lm.Scene;
	delete lm.Cd;
	delete lm.Dll;
	lm = PMAXLOAD::SLoadedMax();
}

INode *findNode(const PMAXLOAD::SLoadedMax &lm, const std::string &name)
{
	CSceneClassContainer *container = lm.Scene->container();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && SCENELIB::nodeName(*node) == name)
			return node;
	}
	return NULL;
}

class CCollectedGaps : public MAXSCENE::ITransformGapSink
{
public:
	std::vector<MAXSCENE::STransformGap> Gaps;
	virtual void transformGap(const MAXSCENE::STransformGap &gap) { Gaps.push_back(gap); }
};

} // namespace

// ---------------------------------------------------------------------------------------------
// The two values of a key controller

// A Linear Position with a key before tick 0 and one after it, and a stored value that is neither: the value at tick 0 is
// interpolated between the keys (the reference export evaluates the curve, whatever the node's export), the stored value is
// the one of the default-value chunk.
TEST(CUTMaxTransformReader, ALinearPositionBetweenTwoKeysIsInterpolatedAtTickZeroAndHoldsItsStoredValue)
{
	TBytes keys;
	put32(keys, (uint32)-10);
	put32(keys, 0);
	putFloat(keys, 0.0f);
	putFloat(keys, 0.0f);
	putFloat(keys, 0.0f);
	put32(keys, 10);
	put32(keys, 0);
	putFloat(keys, 10.0f);
	putFloat(keys, 20.0f);
	putFloat(keys, 30.0f);
	TBytes stored;
	putFloat(stored, 7.0f);
	putFloat(stored, 8.0f);
	putFloat(stored, 9.0f);
	CControlPosLinear ctrl(nullptr);
	readObject(ctrl, keyframerObject(0x2503, stored, 0x2513, keys));
	ASSERT_EQ(ctrl.keyCount(), 2u);

	std::vector<MAXSCENE::STransformGap> gaps;
	const MAXMATH::Point3M at0 = MAXSCENE::posValue(&ctrl, MAXSCENE::KeyValueAt0, gaps);
	EXPECT_EQ(at0.x, 5.0f);
	EXPECT_EQ(at0.y, 10.0f);
	EXPECT_EQ(at0.z, 15.0f);
	const MAXMATH::Point3M held = MAXSCENE::posValue(&ctrl, MAXSCENE::KeyValueStored, gaps);
	EXPECT_EQ(held.x, 7.0f);
	EXPECT_EQ(held.y, 8.0f);
	EXPECT_EQ(held.z, 9.0f);
	EXPECT_TRUE(gaps.empty());
	// the readers that hold no node give the value at tick 0 as they did
	const MAXMATH::Point3M plain = MAXSCENE::posValueAt0(&ctrl);
	EXPECT_EQ(plain.x, 5.0f);
}

// The breast bone of a skeleton file: one Bezier Scale key at tick 0 whose factors (-0.693, 0.693, 0.694) lie on an
// axis system turned about 62 degrees, and a stored value that is the uniform 0.69336 the shipped skeleton holds. The
// skeleton reads the stored value, the other exports the key.
TEST(CUTMaxTransformReader, ABezierScaleKeyHoldsOneValueAndItsStoredValueAnother)
{
	const uint32 key[7] = { 0xbf317c54, 0x3f315616, 0x3f31adad, 0xbeb05ef3, 0x3eb5ce0d, 0xbe121c41, 0x3f5b753f };
	const uint32 def[7] = { 0x3f31800a, 0x3f31800a, 0x3f31800a, 0x00000000, 0x00000000, 0x00000000, 0x3f800000 };
	TBytes keys;
	put32(keys, 0);
	put32(keys, 0);
	putBits(keys, key, 7);
	keys.resize(148, 0);
	TBytes stored;
	putBits(stored, def, 7);
	CControlScaleBezier ctrl(nullptr);
	readObject(ctrl, keyframerObject(0x2505, stored, 0x2528, keys));
	ASSERT_EQ(ctrl.keyCount(), 1u);

	std::vector<MAXSCENE::STransformGap> gaps;
	const MAXMATH::ScaleValueM held = MAXSCENE::scaleValue(&ctrl, MAXSCENE::KeyValueStored, gaps);
	EXPECT_EQ(held.s.x, fromBits(def[0]));
	EXPECT_EQ(held.s.y, fromBits(def[1]));
	EXPECT_EQ(held.s.z, fromBits(def[2]));
	EXPECT_EQ(held.q.x, 0.0f);
	EXPECT_EQ(held.q.w, 1.0f);
	const MAXMATH::ScaleValueM at0 = MAXSCENE::scaleValue(&ctrl, MAXSCENE::KeyValueAt0, gaps);
	EXPECT_EQ(at0.s.x, fromBits(key[0]));
	EXPECT_EQ(at0.s.y, fromBits(key[1]));
	EXPECT_EQ(at0.s.z, fromBits(key[2]));
	EXPECT_EQ(at0.q.x, fromBits(key[3]));
	EXPECT_EQ(at0.q.w, fromBits(key[6]));
	EXPECT_TRUE(gaps.empty());
}

// ---------------------------------------------------------------------------------------------
// What the reader says it did not read

TEST(CUTMaxTransformReader, EveryKindOfGapSaysWhatWasNotReadAndWhatWasUsed)
{
	MAXSCENE::STransformGap gap;
	gap.Node = "Rock 01";
	gap.ClassId = NLMISC::CClassId(0x87a6df25, 0);
	gap.ClassName = "Noise Position";

	gap.Kind = MAXSCENE::STransformGap::Position;
	EXPECT_EQ(MAXSCENE::transformGapText(gap), "node 'Rock 01': its position controller Noise Position (0x87a6df25, 0x00000000) is not read; no position used");
	gap.Kind = MAXSCENE::STransformGap::Rotation;
	gap.ClassName = "Noise Rotation";
	EXPECT_EQ(MAXSCENE::transformGapText(gap), "node 'Rock 01': its rotation controller Noise Rotation (0x87a6df25, 0x00000000) is not read; no rotation used");
	gap.Kind = MAXSCENE::STransformGap::Scale;
	gap.ClassName = "Noise Scale";
	EXPECT_EQ(MAXSCENE::transformGapText(gap), "node 'Rock 01': its scale controller Noise Scale (0x87a6df25, 0x00000000) is not read; scale 1 used");

	gap.Kind = MAXSCENE::STransformGap::Component;
	gap.Part = MAXSCENE::STransformGap::Position;
	gap.Index = 1;
	gap.ClassId = NLMISC::CClassId(0x118f7e02, 0xffee238a);
	gap.ClassName = "Position XYZ";
	gap.ComponentClassId = NLMISC::CClassId(0x87a6df24, 0);
	gap.ComponentClassName = "Noise Float";
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': component 1 of its position controller Position XYZ (0x118f7e02, 0xffee238a) is a Noise Float (0x87a6df24, 0x00000000), which is not "
	    "read; 0 used");
	gap.Part = MAXSCENE::STransformGap::Scale;
	EXPECT_NE(MAXSCENE::transformGapWhat(gap).find("; 1 used"), std::string::npos);

	gap.Kind = MAXSCENE::STransformGap::Transform;
	gap.ClassId = NLMISC::CClassId(0x873fe764, 0xaabe8601);
	gap.ClassName = "Link Constraint";
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its transform controller Link Constraint (0x873fe764, 0xaabe8601) is not read; no position, rotation or scale used");

	gap.Kind = MAXSCENE::STransformGap::EulerOrder;
	gap.ClassId = NLMISC::CClassId(0x2012, 0);
	gap.ClassName = "Euler XYZ";
	gap.AxisOrder = 42;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its rotation controller Euler XYZ (0x00002012, 0x00000000) has the axis order 42, which is not read; no rotation used");

	gap.Kind = MAXSCENE::STransformGap::LookAtRotation;
	EXPECT_EQ(MAXSCENE::transformGapText(gap), "node 'Rock 01': its rotation follows the target of its Look At controller and is not evaluated; no rotation used");
}

// ---------------------------------------------------------------------------------------------
// The stretch of a scale

// The stretch of a scale with its axis system is the 3x3 composePRS multiplies the rotation with: for the case of the
// modelling program's matrices with a turned axis system and a general one (the values of the node matrix test), and
// for the identity axis system, the factors on the diagonal as they are.
TEST(CUTMaxTransformReader, TheStretchOfAScaleIsWhatComposePRSComposes)
{
	struct SCase
	{
		uint32 Scale[3];
		uint32 Axis[4];
	};
	const SCase cases[] = {
		{ { 0x3f800000, 0x3f19999a, 0x3f800000 }, { 0xb215a900, 0xbeb3ff3c, 0xb2a4d41d, 0x3f6fa89d } },
		{ { 0x3f2dd2f2, 0x3f2e147b, 0x3f9f9db2 }, { 0xbd9544e5, 0xbcc70a25, 0x3edb8e09, 0x3f666e23 } },
		{ { 0x3f19999a, 0x3f800000, 0x40000000 }, { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 } },
	};
	for (const SCase &c : cases)
	{
		MAXMATH::ScaleValueM scale;
		scale.s.x = fromBits(c.Scale[0]);
		scale.s.y = fromBits(c.Scale[1]);
		scale.s.z = fromBits(c.Scale[2]);
		scale.q.x = fromBits(c.Axis[0]);
		scale.q.y = fromBits(c.Axis[1]);
		scale.q.z = fromBits(c.Axis[2]);
		scale.q.w = fromBits(c.Axis[3]);
		MAXMATH::Point3M origin = { 0.0f, 0.0f, 0.0f };
		MAXMATH::QuatM none = { 0.0f, 0.0f, 0.0f, 1.0f };
		const MAXMATH::Matrix3M composed = MAXMATH::composePRS(origin, none, scale);
		const MAXMATH::Matrix3M stretch = MAXMATH::stretchM3(scale);
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 3; ++j)
				EXPECT_EQ(composed.m[i][j], stretch.m[i][j]) << "row " << i << " column " << j << " of the case with the factor " << scale.s.y;
	}
	// no axis system turned: the factors, bit for bit
	MAXMATH::ScaleValueM plain;
	plain.s.x = fromBits(0x3f19999a);
	plain.s.y = fromBits(0x3f800000);
	plain.s.z = fromBits(0x40000000);
	plain.q.x = plain.q.y = plain.q.z = 0.0f;
	plain.q.w = 1.0f;
	const MAXMATH::Matrix3M diagonal = MAXMATH::stretchM3(plain);
	EXPECT_EQ(diagonal.m[0][0], plain.s.x);
	EXPECT_EQ(diagonal.m[1][1], plain.s.y);
	EXPECT_EQ(diagonal.m[2][2], plain.s.z);
	EXPECT_EQ(diagonal.m[0][1], 0.0f);
}

// ---------------------------------------------------------------------------------------------
// The scale of a bone

namespace {

MAXMATH::ScaleValueM scaleOf(const uint32 *factors, const uint32 *axis)
{
	MAXMATH::ScaleValueM s;
	s.s.x = fromBits(factors[0]);
	s.s.y = fromBits(factors[1]);
	s.s.z = fromBits(factors[2]);
	s.q.x = fromBits(axis[0]);
	s.q.y = fromBits(axis[1]);
	s.q.z = fromBits(axis[2]);
	s.q.w = fromBits(axis[3]);
	return s;
}

/// The local matrix of a bone the walk makes (the rotation inverted into the convention of a NeL quat) against the matrix
/// the modelling program composes of the same stored values: the basis vectors are the rows of the one and the columns of
/// the other
void expectBoneMatrixIsTheComposedOne(const uint32 *pos, const uint32 *rot, const MAXMATH::ScaleValueM &scale)
{
	MAXMATH::Point3M p;
	p.x = fromBits(pos[0]);
	p.y = fromBits(pos[1]);
	p.z = fromBits(pos[2]);
	MAXMATH::QuatM q;
	q.x = fromBits(rot[0]);
	q.y = fromBits(rot[1]);
	q.z = fromBits(rot[2]);
	q.w = fromBits(rot[3]);
	const MAXMATH::Matrix3M composed = MAXMATH::composePRS(p, q, scale);
	NLMISC::CQuat nelRot(q.x, q.y, q.z, q.w);
	nelRot.invert();
	const NLMISC::CMatrix local = PMAX_RIG::makeLocalTM(NLMISC::CVector(p.x, p.y, p.z), nelRot, scale);
	const NLMISC::CVector columns[4] = { local.getI(), local.getJ(), local.getK(), local.getPos() };
	for (int i = 0; i < 4; ++i)
	{
		EXPECT_NEAR(columns[i].x, composed.m[i][0], 1.0e-5) << "row " << i;
		EXPECT_NEAR(columns[i].y, composed.m[i][1], 1.0e-5) << "row " << i;
		EXPECT_NEAR(columns[i].z, composed.m[i][2], 1.0e-5) << "row " << i;
	}
}

} // namespace

// The Dummy02 bone of a skeleton file (a child of Box01): factors (2.53448, 7.60345, 2.42841) on an axis system turned
// about x by about 14 degrees, no keys. The reference export writes the diagonal of the turned stretch as its default
// scale, (2.53448, 7.27903, 2.75284), and holds the stretch itself in its bind matrix; the raw factors are off by 0.32 in y and z.
TEST(CUTMaxTransformReader, ABoneScaleIsComposedWithItsAxisSystemAsTheReferenceDoes)
{
	const uint32 factors[3] = { 0x402234f7, 0x40f34f76, 0x401b6b25 };
	const uint32 axis[4] = { 0xbe013a48, 0x80000000, 0x80000000, 0x3f7df40a };
	const uint32 position[3] = { 0xbb12edb2, 0x3d02dca5, 0x3e9506ac };
	const uint32 rotation[4] = { 0x3e013a49, 0x80000000, 0x80000000, 0x3f7df40a };
	const MAXMATH::ScaleValueM scale = scaleOf(factors, axis);
	ASSERT_TRUE(PMAX_RIG::isTurnedScale(scale));

	const NLMISC::CVector bone = PMAX_RIG::boneScale(scale);
	EXPECT_NEAR(bone.x, fromBits(0x402234f7), 1.0e-6);
	EXPECT_NEAR(bone.y, fromBits(0x40e8edc8), 1.0e-6);
	EXPECT_NEAR(bone.z, fromBits(0x40302e7e), 1.0e-6);
	EXPECT_GT(fabs(scale.s.y - fromBits(0x40e8edc8)), 0.1f) << "the factors as they are stored are not the scale of the reference";

	expectBoneMatrixIsTheComposedOne(position, rotation, scale);
}

// A scale that is no turned stretch stays what it was: the factors bit for bit (equal factors on a turned axis system, any
// factors on an identity one) and the matrix the walk made before
TEST(CUTMaxTransformReader, AScaleThatIsNoTurnedStretchKeepsItsFactors)
{
	// the stored values of the first node of the node matrix test: turned 120 degrees about (1, 1, 1), scaled (0.6, 1, 1)
	const uint32 position[3] = { 0x41200000, 0x00000000, 0x00000000 };
	const uint32 rotation[4] = { 0x3f000000, 0x3f000000, 0x3f000000, 0x3effffff };
	const uint32 factors[3] = { 0x3f19999a, 0x3f800000, 0x3f800000 };
	const uint32 identityAxis[4] = { 0x00000000, 0x00000000, 0x00000000, 0x3f800000 };
	MAXMATH::ScaleValueM scale = scaleOf(factors, identityAxis);
	EXPECT_FALSE(PMAX_RIG::isTurnedScale(scale));
	NLMISC::CVector bone = PMAX_RIG::boneScale(scale);
	EXPECT_EQ(bone.x, fromBits(factors[0]));
	EXPECT_EQ(bone.y, fromBits(factors[1]));
	EXPECT_EQ(bone.z, fromBits(factors[2]));
	expectBoneMatrixIsTheComposedOne(position, rotation, scale);

	const uint32 equal[3] = { 0x3f31800a, 0x3f31800a, 0x3f31800a };
	const uint32 turnedAxis[4] = { 0xbe013a48, 0x80000000, 0x80000000, 0x3f7df40a };
	scale = scaleOf(equal, turnedAxis);
	EXPECT_FALSE(PMAX_RIG::isTurnedScale(scale));
	bone = PMAX_RIG::boneScale(scale);
	EXPECT_EQ(bone.x, fromBits(equal[0]));
	EXPECT_EQ(bone.y, fromBits(equal[1]));
	EXPECT_EQ(bone.z, fromBits(equal[2]));
	NLMISC::CQuat nelRot(0.0f, 0.0f, 0.0f, 1.0f);
	const NLMISC::CMatrix walked = PMAX_RIG::makeLocalTM(NLMISC::CVector(1, 2, 3), nelRot, scale);
	const NLMISC::CMatrix before = PMAX_RIG::makeLocalTM(NLMISC::CVector(1, 2, 3), nelRot, bone);
	EXPECT_EQ(walked.getI().x, before.getI().x);
	EXPECT_EQ(walked.getJ().y, before.getJ().y);
	EXPECT_EQ(walked.getK().z, before.getK().z);
}

// ---------------------------------------------------------------------------------------------
// The test scene of the .max tools

// A node on the program's default controllers is read through its components in both modes, with no gap; the node
// of a Look At controller of a camera gives its position, its rotation as a gap of the reader and none of getNodeTM
// (the camera export takes the direction from the target); a node whose transform controller is a Link Constraint is
// placed at the origin and says so, once, to the sink of the cache.
TEST(CUTMaxTransformReader, TheTestSceneNodesAreReadAndTheGapsAreSaid)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";

	INode *building = findNode(lm, "building");
	ASSERT_TRUE(building);
	for (int mode = 0; mode < 2; ++mode)
	{
		MAXSCENE::SLocalPRS prs;
		std::vector<MAXSCENE::STransformGap> gaps;
		MAXSCENE::localPRS(building, mode ? MAXSCENE::KeyValueStored : MAXSCENE::KeyValueAt0, prs, gaps);
		EXPECT_TRUE(gaps.empty()) << MAXSCENE::transformGapText(gaps.front());
		EXPECT_EQ(prs.Pos.x, 120.0f);
		EXPECT_EQ(prs.Pos.y, 20.0f);
		EXPECT_EQ(prs.Pos.z, 0.0f);
		EXPECT_TRUE(prs.RotRead);
		EXPECT_FALSE(prs.LookAt);
		EXPECT_EQ(prs.Scale.s.x, 1.0f);
	}

	INode *camera = findNode(lm, "cam_target");
	ASSERT_TRUE(camera);
	{
		MAXSCENE::SLocalPRS prs;
		std::vector<MAXSCENE::STransformGap> gaps;
		MAXSCENE::localPRS(camera, MAXSCENE::KeyValueAt0, prs, gaps);
		EXPECT_TRUE(prs.LookAt);
		EXPECT_FALSE(prs.RotRead);
		EXPECT_EQ(prs.Pos.x, 67.0f);
		EXPECT_EQ(prs.Pos.y, 60.0f);
		EXPECT_EQ(prs.Pos.z, 2.0f);
		ASSERT_EQ(gaps.size(), 1u);
		EXPECT_EQ(gaps[0].Kind, MAXSCENE::STransformGap::LookAtRotation);
		EXPECT_EQ(gaps[0].Node, "cam_target");
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		EXPECT_EQ(tm.m[3][0], 67.0f);
		EXPECT_EQ(tm.m[0][0], 1.0f);
		EXPECT_EQ(tm.m[1][1], 1.0f);
		EXPECT_TRUE(sink.Gaps.empty()) << "a camera takes its direction from its target";
	}

	INode *link = findNode(lm, "dummy_link");
	ASSERT_TRUE(link);
	{
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M first = MAXSCENE::getNodeTM(link, cache);
		const MAXMATH::Matrix3M again = MAXSCENE::getNodeTM(link, cache);
		EXPECT_EQ(first.m[3][0], 0.0f);
		EXPECT_EQ(again.m[3][0], 0.0f);
		ASSERT_EQ(sink.Gaps.size(), 1u) << "once per node";
		EXPECT_EQ(sink.Gaps[0].Kind, MAXSCENE::STransformGap::Transform);
		EXPECT_EQ(MAXSCENE::transformGapText(sink.Gaps[0]),
		    "node 'dummy_link': its transform controller Link Constraint (0x873fe764, 0xaabe8601) is not read; no position, rotation or scale used");
		ASSERT_EQ(cache.Gaps.count(link), 1u);
	}
	freeLoaded(lm);
}

#ifdef PMB_ANIM_EXPORTER
// The animation tool says of the Euler XYZ rotation of anim_euler what it always said (the plugin samples it, the tool
// does not), and lists no other animated controller it gives no track: every animated controller of the test scene is
// one it builds a track from
TEST(CUTMaxTransformReader, TheAnimationToolListsNoControllerOfTheTestSceneItDoesNotSample)
{
	NLUTPIPELINE::CScratchDir scratch("transform_reader_anim");
	const std::string anim = scratch.dir() + "test_scene.anim";
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_ANIM_EXPORTER, "\"" + std::string(PIPELINE_MAX_TEST_SCENE) + "\" \"" + anim + "\"", output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(anim)) << output;
	EXPECT_NE(output.find("node anim_euler: its rotation controller (Euler XYZ) is animated"), std::string::npos) << output;
	EXPECT_EQ(output.find("animated controller the exporter does not read"), std::string::npos) << output;
}
#endif

#ifdef PMB_SKEL_EXPORTER
// The camera of an animation file hangs on the skeleton's tree with a Look At controller, whose rotation the reader does
// not evaluate: the skeleton tool says so for the node, once, and writes the skeleton
TEST(CUTMaxTransformReader, ALookAtNodeOfASkeletonIsSaidAndTheSkeletonIsWritten)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !*graphics)
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string source = std::string(graphics) + "/stuff/fyros/agents/actors/male/animation/anims/fy_hom_first_pioche_ramasse.max";
	if (!NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << source << " is not in the graphics folder";
	NLUTPIPELINE::CScratchDir scratch("transform_reader_skel");
	const std::string skel = scratch.dir() + "pioche.skel";
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SKEL_EXPORTER, "\"" + source + "\" \"" + skel + "\"", output)) << output;
	EXPECT_TRUE(NLMISC::CFile::fileExists(skel)) << output;
	const std::string said = "WARNING: node 'Camera01': its rotation follows the target of its Look At controller and is not evaluated; no rotation used";
	const size_t first = output.find(said);
	ASSERT_NE(first, std::string::npos) << output;
	EXPECT_EQ(output.find(said, first + 1), std::string::npos) << "once: " << output;
}
#endif

#ifdef PMB_ZONE_EXPORTER
// The brick of the test scene stands at (400, 400, 0) by the Position XYZ of its node: the zone the tool writes is
// there, where it was written at the origin when the zone export read its own copy of the transform
TEST(CUTMaxTransformReader, TheZoneOfTheTestSceneStandsWhereItsNodeIs)
{
	NLUTPIPELINE::CScratchDir scratch("transform_reader_zone");
	const std::string zone = scratch.dir() + "test_scene.zone";
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_ZONE_EXPORTER, "--zone \"" + zone + "\" \"" + PIPELINE_MAX_TEST_SCENE + "\"", output)) << output;
	ASSERT_TRUE(NLMISC::CFile::fileExists(zone)) << output;
	NL3D::registerSerial3d();
	NLMISC::CIFile file;
	ASSERT_TRUE(file.open(zone));
	NL3D::CZone built;
	built.serial(file);
	const NLMISC::CVector centre = built.getZoneBB().getCenter();
	EXPECT_NEAR(centre.x, 400.0f, 1.0f);
	EXPECT_NEAR(centre.y, 400.0f, 1.0f);
	EXPECT_EQ(output.find("WARNING"), std::string::npos) << output;
}
#endif
