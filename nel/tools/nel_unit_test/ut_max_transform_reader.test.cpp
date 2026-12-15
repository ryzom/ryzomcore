/**
 * \file ut_max_transform_reader.test.cpp
 * \brief The one reader of a node's transform controller (MAXSCENE::localPRS and the value readers under it): the
 * value of a key controller at tick 0 and its stored value, a scale with a turned axis system, the text that says what
 * the reader did not read, the stretch of a scale (MAXMATH::stretchM3) against the matrix composePRS makes of it, the
 * nodes of the test scene of the .max tools that carry each kind of controller, and the rotation of a Look At node toward
 * its target (in getNodeTM and in the skeleton walk; the cases of the graphics folder are skipped without it). Always run.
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
#include <nel/misc/mem_stream.h>
#include <nel/misc/string_common.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/shape.h>
#include <nel/3d/skeleton_shape.h>
#include <nel/3d/zone.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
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
#include "../3d/pipeline_max/builtin/control_transform.h"
#include "../3d/pipeline_max/builtin/i_node.h"
#include "../3d/pipeline_max/builtin/node_impl.h"
#include "../3d/nel_gltf/json_value.h"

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
	const MAXMATH::Point3M at0 = MAXSCENE::posValue(&ctrl, MAXSCENE::KeyValueAtFileTime, gaps);
	EXPECT_EQ(at0.x, 5.0f);
	EXPECT_EQ(at0.y, 10.0f);
	EXPECT_EQ(at0.z, 15.0f);
	const MAXMATH::Point3M held = MAXSCENE::posValue(&ctrl, MAXSCENE::KeyValueStored, gaps);
	EXPECT_EQ(held.x, 7.0f);
	EXPECT_EQ(held.y, 8.0f);
	EXPECT_EQ(held.z, 9.0f);
	EXPECT_TRUE(gaps.empty());
	// the readers that hold no node give the value at tick 0 as they did
	const MAXMATH::Point3M plain = MAXSCENE::posValueAtFileTime(&ctrl);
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
	const MAXMATH::ScaleValueM at0 = MAXSCENE::scaleValue(&ctrl, MAXSCENE::KeyValueAtFileTime, gaps);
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
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its rotation follows the target of its Look At controller (the origin without one) and is not evaluated; no rotation used");

	gap.Kind = MAXSCENE::STransformGap::LookAtTarget;
	gap.ClassId = NLMISC::CClassId(0x118f7e02, 0xffee238a);
	gap.ClassName = "Position XYZ";
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the target of its Look At controller is a Position XYZ (0x118f7e02, 0xffee238a), which is not a node; no rotation used");
	gap.ClassName.clear();
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller has no target node, so it turns toward the origin, and its father is not at the origin of the world "
	    "(whether the origin of the world or that of its father is not confirmed); no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtSettings;
	gap.AxisOrder = 3;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller has the axis setting 3, which is not read (0, 1 and 2 are: the X, Y and Z axis); no rotation used");
	gap.AxisOrder = -1;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the axis settings of its Look At controller are not stored as the reader knows them; no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtFlippedY;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller turns its flipped Y axis toward the target, which is not read (how its X and Z axes turn then is not "
	    "confirmed); no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtAxisRoll;
	gap.AxisOrder = 0;
	gap.Index = 0;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller turns its X axis toward the target and has a roll or a scale, which are not read with that axis "
	    "(whether they come before or after the axis is turned is not confirmed); no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtAxisVertical;
	gap.AxisOrder = 2;
	gap.Index = 1;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller turns its flipped Z axis toward the target, which is straight above or below the node (how the node "
	    "is turned about that axis then is not confirmed); no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtUpNode;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller takes its target as the up node and has no target (what up axis it takes then is not confirmed); no "
	    "rotation used");
	gap.Target = "Rock 01.Target";
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller takes its target 'Rock 01.Target' as the up node, and the target is turned or scaled (whether the up "
	    "axis then follows the target is not confirmed); no rotation used");
	gap.Target.clear();
	gap.Kind = MAXSCENE::STransformGap::LookAtDirection;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': its Look At controller has no target node, so it turns toward the origin, and the node is at the origin, so it gives no "
	    "direction; no rotation used");
	gap.Target = "Rock 01.Target";
	gap.Kind = MAXSCENE::STransformGap::LookAtCycle;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the target 'Rock 01.Target' of its Look At controller is placed through the node itself; no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtDirection;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the target 'Rock 01.Target' of its Look At controller is where the node is, so it gives no direction; no rotation used");
	gap.Kind = MAXSCENE::STransformGap::LookAtRoll;
	gap.ClassId = NLMISC::CClassId(0x87a6df24, 0);
	gap.ClassName = "Noise Float";
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the roll controller Noise Float (0x87a6df24, 0x00000000) of its Look At controller is not read; roll 0 used");
	gap.Kind = MAXSCENE::STransformGap::LookAtTargetBiped;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': the target 'Rock 01.Target' of its Look At controller is a part of the biped that the skeleton walk places after this node, so its "
	    "place is not known when the node is read; no rotation used. Give the node a target the walk places before it: a node linked under the node's "
	    "own father, or under a node above it");
	gap.Kind = MAXSCENE::STransformGap::LookAtTargetLater;
	EXPECT_EQ(MAXSCENE::transformGapText(gap),
	    "node 'Rock 01': neither the target 'Rock 01.Target' of its Look At controller nor its father is placed when the skeleton walk reads this node "
	    "(the walk reaches them after it); no rotation used. Link the target under the node's own father, or under a node above it, which the walk "
	    "places first");
}

// ---------------------------------------------------------------------------------------------
// The stretch of a scale

// The stretch of a scale whose axis system is not turned is the 3x3 composePRS composes: the factors on the diagonal as
// they are. (A turned axis system is applied otherwise, by turning, scaling and turning back: MAXMATH::applyScale.)
TEST(CUTMaxTransformReader, TheStretchOfAScaleIsWhatComposePRSComposes)
{
	struct SCase
	{
		uint32 Scale[3];
		uint32 Axis[4];
	};
	const SCase cases[] = {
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
// of a Look At controller of a camera gives its position, its roll and its target, and no gap (its rotation is evaluated
// by getNodeTM, below); a node whose transform controller is a Link Constraint is placed at the origin and says so, once,
// to the sink of the cache.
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
		MAXSCENE::localPRS(building, mode ? MAXSCENE::KeyValueStored : MAXSCENE::KeyValueAtFileTime, prs, gaps);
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
		MAXSCENE::localPRS(camera, MAXSCENE::KeyValueAtFileTime, prs, gaps);
		EXPECT_TRUE(prs.LookAt);
		EXPECT_TRUE(prs.LookAtRead);
		EXPECT_FALSE(prs.RotRead);
		EXPECT_EQ(prs.Pos.x, 67.0f);
		EXPECT_EQ(prs.Pos.y, 60.0f);
		EXPECT_EQ(prs.Pos.z, 2.0f);
		EXPECT_EQ(prs.Roll, 0.0f);
		ASSERT_TRUE(prs.Target);
		EXPECT_EQ(SCENELIB::nodeName(*prs.Target), "cam_target.target");
		EXPECT_TRUE(gaps.empty()) << MAXSCENE::transformGapText(gaps.front());
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		EXPECT_EQ(tm.m[3][0], 67.0f);
		EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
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

// ---------------------------------------------------------------------------------------------
// The rotation of a Look At node

namespace {

uint32 bitsOf(float f)
{
	uint32 bits;
	memcpy(&bits, &f, sizeof(bits));
	return bits;
}

std::string matrixText(const MAXMATH::Matrix3M &m)
{
	std::string text;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 3; ++j)
			text += NLMISC::toString("%s%08x", (i || j) ? " " : "", bitsOf(m.m[i][j]));
	return text;
}

double dot3(const float *a, const float *b)
{
	return (double)a[0] * b[0] + (double)a[1] * b[1] + (double)a[2] * b[2];
}

/// The node of a Look At controller looks at its target: its -Z axis is the unit direction toward the target's place, its
/// X axis is level and turned from the level axis by the roll about Z (X toward Y), its axes are orthonormal
void expectLooksAt(const MAXMATH::Matrix3M &tm, const MAXMATH::Matrix3M &targetTM, float roll, const std::string &what)
{
	float dir[3] = { targetTM.m[3][0] - tm.m[3][0], targetTM.m[3][1] - tm.m[3][1], targetTM.m[3][2] - tm.m[3][2] };
	const double len = sqrt(dot3(dir, dir));
	ASSERT_GT(len, 0.0) << what;
	for (int i = 0; i < 3; ++i)
		dir[i] = (float)(dir[i] / len);
	const float minusZ[3] = { -tm.m[2][0], -tm.m[2][1], -tm.m[2][2] };
	EXPECT_NEAR(dot3(minusZ, dir), 1.0, 1.0e-6) << what << ": the -Z axis looks at the target";
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			EXPECT_NEAR(dot3(tm.m[i], tm.m[j]), i == j ? 1.0 : 0.0, 1.0e-6) << what << ": rows " << i << " and " << j;
	// the level axis (the world's Z axis crossed with Z) and the one above it
	const float *z = tm.m[2];
	float level[3] = { -z[1], z[0], 0.0f };
	const double levelLen = sqrt(dot3(level, level));
	ASSERT_GT(levelLen, 1.0e-3) << what << ": not looking straight up or down";
	for (int i = 0; i < 3; ++i)
		level[i] = (float)(level[i] / levelLen);
	const float above[3] = { z[1] * level[2] - z[2] * level[1], z[2] * level[0] - z[0] * level[2], z[0] * level[1] - z[1] * level[0] };
	EXPECT_NEAR(dot3(tm.m[0], level), cos(roll), 1.0e-5) << what << ": X turned by the roll";
	EXPECT_NEAR(dot3(tm.m[0], above), sin(roll), 1.0e-5) << what << ": X turned toward Y";
}

} // namespace

// The four Look At nodes of the test scene (a target camera looking down at its target, a target spot looking down at 45
// degrees, a target directional light and a target spot each straight above its target, none rolled) are placed as the
// modelling program placed them when the scene was made: the node matrices its listing of the scene gives, bit for bit,
// and no gap. Before, getNodeTM placed them unturned.
TEST(CUTMaxTransformReader, TheLookAtNodesOfTheTestSceneArePlacedAsTheProgramPlacesThem)
{
	struct SProgramMatrix
	{
		const char *Node;
		uint32 Bits[12];
	};
	// the program's listing, "nodeTM hex": the rows X, Y, Z and the position
	const SProgramMatrix nodes[] = {
		{ "cam_target", { 0x3f800000, 0x00000000, 0x80000000, 0x00000000, 0x3f0e00d5, 0x3f550140, 0x00000000, 0xbf550140, 0x3f0e00d5, 0x42860000, 0x42700000, 0x40000000 } },
		{ "light_spot", { 0x00000000, 0x3f800000, 0x00000000, 0xbf3504f3, 0x00000000, 0x3f3504f3, 0x3f3504f3, 0x00000000, 0x3f3504f3, 0x431c0000, 0x00000000, 0x40c00000 } },
		{ "light_tdir", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x43160000, 0x40c00000, 0x41000000 } },
		{ "light_excl", { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x43160000, 0x40a00000, 0x40c00000 } },
	};
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	for (const SProgramMatrix &n : nodes)
	{
		INode *node = findNode(lm, n.Node);
		ASSERT_TRUE(node) << n.Node;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(node, cache);
		MAXMATH::Matrix3M program;
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 3; ++j)
				program.m[i][j] = fromBits(n.Bits[i * 3 + j]);
		EXPECT_EQ(matrixText(tm), matrixText(program)) << n.Node;
	}
	EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());

	// a target at the node's own place gives no direction
	MAXMATH::Matrix3M untouched = MAXMATH::Matrix3M::identity();
	const MAXMATH::Point3M at = { 1.0f, 2.0f, 3.0f };
	MAXMATH::ScaleValueM unit;
	unit.s.x = unit.s.y = unit.s.z = 1.0f;
	unit.q.x = unit.q.y = unit.q.z = 0.0f;
	unit.q.w = 1.0f;
	MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
	EXPECT_FALSE(MAXSCENE::lookAtMatrix(at, at, 2, false, 0.0f, unit, untouched, why));
	EXPECT_EQ(why, MAXSCENE::STransformGap::LookAtDirection);
	freeLoaded(lm);
}

namespace {

/// A Look At node of the probe P_lookat, each float as its bits: the position of its controller, the place of its target, its
/// roll (radians, as its roll controller stores it), its scale, and the node matrix the modelling program listed (the rows X,
/// Y, Z and the position)
struct SProbeNode
{
	const char *Node;
	uint32 Pos[3];
	uint32 Target[3];
	uint32 Roll;
	uint32 Scale[3];
	uint32 Program[12];
};

MAXMATH::Point3M pointOf(const uint32 *bits)
{
	const MAXMATH::Point3M p = { fromBits(bits[0]), fromBits(bits[1]), fromBits(bits[2]) };
	return p;
}

MAXMATH::ScaleValueM scaleOf(const uint32 *bits)
{
	MAXMATH::ScaleValueM s;
	s.s = pointOf(bits);
	s.q.x = s.q.y = s.q.z = 0.0f;
	s.q.w = 1.0f;
	return s;
}

MAXMATH::Matrix3M matrixOf(const uint32 *bits)
{
	MAXMATH::Matrix3M m;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 3; ++j)
			m.m[i][j] = fromBits(bits[i * 3 + j]);
	return m;
}

} // namespace

// The Look At nodes without a father of the probe P_lookat, which asked the modelling program for the matrices of target
// cameras rolled (0.5, -0.5 and 2 degrees), scaled (2, 1, 0.5) and both, looking straight up and down, 1.1e-5 and 5.4e-4 of
// the length off the vertical both ways, rolled while looking straight up, of a tape measure, of nodes looking at a target
// under a turned father, and of the axis Z of a Look At given to a teapot (A_upNode takes its target, unturned, as the up
// node): bit for bit as it listed them. Before, Y was the cross product of Z and X in float, a float step off in 18 floats of
// 11 of these nodes (the roll carries it into X).
TEST(CUTMaxTransformReader, TheLookAtNodesOfTheProbeArePlacedAsTheProgramPlacesThem)
{
	const SProbeNode nodes[] = {
		{ "R_roll0", { 0x00000000, 0x00000000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee4f92e, 0xbf64f92e, 0x00000000, 0x3e9a43a8, 0x3e1a43a8, 0x3f7109b7, 0xbf579745, 0xbed79745, 0x3eac7904, 0x00000000, 0x00000000, 0x40a00000 } },
		{ "R_rollP", { 0x41a00000, 0x00000000, 0x40a00000 }, { 0x41f00000, 0x40a00000, 0x3f800000 }, 0x3c0efa35, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee64f92, 0xbf64a0ca, 0x3c069e89, 0x3e9842a1, 0x3e224040, 0x3f71075d, 0xbf579745, 0xbed79745, 0x3eac7904, 0x41a00000, 0x00000000, 0x40a00000 } },
		{ "R_rollN", { 0x42200000, 0x00000000, 0x40a00000 }, { 0x42480000, 0x40a00000, 0x3f800000 }, 0xbc0efa35, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee39e52, 0xbf654d1a, 0xbc069e89, 0x3e9c41ad, 0x3e12440e, 0x3f71075d, 0xbf579745, 0xbed79745, 0x3eac7904, 0x42200000, 0x00000000, 0x40a00000 } },
		{ "R_roll2", { 0x42700000, 0x00000000, 0x40a00000 }, { 0x428c0000, 0x40a00000, 0x3f800000 }, 0x3d0efa35, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3eea37b6, 0xbf637cea, 0x3d0697f9, 0x3e922de3, 0x3e3a2270, 0x3f70e420, 0xbf579745, 0xbed79745, 0x3eac7904, 0x42700000, 0x00000000, 0x40a00000 } },
		{ "S_scale", { 0x00000000, 0x00000000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x40000000, 0x3f800000, 0x3f000000 },
		    { 0x3f64f92e, 0xbfe4f92e, 0x00000000, 0x3e9a43a8, 0x3e1a43a8, 0x3f7109b7, 0xbed79745, 0xbe579745, 0x3e2c7904, 0x00000000, 0x00000000, 0x40a00000 } },
		{ "S_scaleRoll", { 0x41a00000, 0x00000000, 0x40a00000 }, { 0x41f00000, 0x40a00000, 0x3f800000 }, 0x3c0efa35, { 0x40000000, 0x3f800000, 0x3f000000 },
		    { 0x3f664f92, 0xbfe4a0ca, 0x3c869e89, 0x3e9842a1, 0x3e224040, 0x3f71075d, 0xbed79745, 0xbe579745, 0x3e2c7904, 0x41a00000, 0x00000000, 0x40a00000 } },
		{ "P_targetUnder", { 0x42c80000, 0x00000000, 0x40a00000 }, { 0x42dc0001, 0x40a00004, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee4f929, 0xbf64f92f, 0x00000000, 0x3e9a43a3, 0x3e1a439f, 0x3f7109b8, 0xbf579747, 0xbed79741, 0x3eac78fd, 0x42c80000, 0x00000000, 0x40a00000 } },
		{ "U_up", { 0x00000000, 0x00000000, 0x00000000 }, { 0x00000000, 0x00000000, 0x41200000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0xbf800000, 0x00000000, 0x00000000, 0x00000000, 0xbf800000, 0x00000000, 0x00000000, 0x00000000 } },
		{ "U_down", { 0x41200000, 0x00000000, 0x41200000 }, { 0x41200000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0x3f800000, 0x41200000, 0x00000000, 0x41200000 } },
		{ "U_nearDown", { 0x41a00000, 0x00000000, 0x41200000 }, { 0x41a00034, 0x3851b717, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee67aeb, 0xbf649859, 0x00000000, 0x3f649859, 0x3ee67aeb, 0x373a5943, 0xb7266666, 0xb6a7c5ac, 0x3f800000, 0x41a00000, 0x00000000, 0x41200000 } },
		{ "U_nearUp", { 0x41f00000, 0x00000000, 0x00000000 }, { 0x41f00034, 0x3851b717, 0x41200000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee67aeb, 0xbf649859, 0x00000000, 0xbf649859, 0xbee67aeb, 0x373a5943, 0xb7266666, 0xb6a7c5ac, 0xbf800000, 0x41f00000, 0x00000000, 0x00000000 } },
		{ "U_upRoll", { 0x42200000, 0x00000000, 0x00000000 }, { 0x42200000, 0x00000000, 0x41200000 }, 0x3c0efa35, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3f7ffd81, 0xbc0ef9be, 0x00000000, 0xbc0ef9be, 0xbf7ffd81, 0x00000000, 0x00000000, 0x00000000, 0xbf800000, 0x42200000, 0x00000000, 0x00000000 } },
		{ "U_nearDown2", { 0x42480000, 0x00000000, 0x41200000 }, { 0x4248051f, 0x3b03126f, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ebe1df6, 0xbf6db271, 0x00000000, 0x3f6db26e, 0x3ebe1df4, 0x3a0d31e1, 0xba031998, 0xb951b716, 0x3f7ffffe, 0x42480000, 0x00000000, 0x41200000 } },
		{ "U_nearUp2", { 0x42700000, 0x00000000, 0x00000000 }, { 0x4270051f, 0x3b03126f, 0x41200000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ebe1df6, 0xbf6db271, 0x00000000, 0xbf6db26e, 0xbebe1df4, 0x3a0d31e1, 0xba031998, 0xb951b716, 0xbf7ffffe, 0x42700000, 0x00000000, 0x00000000 } },
		{ "A_default", { 0x00000000, 0x41a00000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0xbf550140, 0xbf0e00d5, 0x00000000, 0x3df613b7, 0xbe388eca, 0x3f79ec07, 0xbf0aa1bc, 0x3f4ff29a, 0x3e5dcf93, 0x00000000, 0x41a00000, 0x40a00000 } },
		{ "A_z", { 0x00000000, 0x42a00000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0xbf7dc11d, 0xbe0755ed, 0x00000000, 0x3be4a0a2, 0xbd565698, 0x3f7fa49d, 0xbe07259d, 0x3f7d6687, 0x3d583c2f, 0x00000000, 0x42a00000, 0x40a00000 } },
		{ "A_upNode", { 0x00000000, 0x430c0000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0xbf7f4cf1, 0xbd974a0a, 0x00000000, 0x3b0efd81, 0xbcf14bca, 0x3f7fe368, 0xbd973924, 0x3f7f306d, 0x3cf1f507, 0x00000000, 0x430c0000, 0x40a00000 } },
		{ "T_tape", { 0x00000000, 0x00000000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		    { 0x3ee4f92e, 0xbf64f92e, 0x00000000, 0x3e9a43a8, 0x3e1a43a8, 0x3f7109b7, 0xbf579745, 0xbed79745, 0x3eac7904, 0x00000000, 0x00000000, 0x40a00000 } },
	};
	for (const SProbeNode &n : nodes)
	{
		MAXMATH::Matrix3M tm = MAXMATH::Matrix3M::identity();
		MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
		ASSERT_TRUE(MAXSCENE::lookAtMatrix(pointOf(n.Pos), pointOf(n.Target), 2, false, fromBits(n.Roll), scaleOf(n.Scale), tm, why)) << n.Node;
		EXPECT_EQ(matrixText(tm), matrixText(matrixOf(n.Program))) << n.Node;
	}
}

// The two nodes of the probe P_lookat under a father, a Dummy turned 40 degrees about (1, 0.3, 0.2) and one turned 25 degrees
// about (0.2, 1, 0) and scaled (1, 2, 0.5), their scale controllers holding 0.9999998 after the link: the eye placed by the
// father (as getNodeTM places it) and the rule of the nodes without a father give the program's matrices within 1.5e-7 in the
// rows and 2e-6 in the position (a few float steps: the arithmetic of the program's evaluation under a father is not known)
TEST(CUTMaxTransformReader, TheLookAtNodesOfTheProbeUnderAFatherArePlacedWithinAFewFloatSteps)
{
	struct SFathered
	{
		SProbeNode Node;
		uint32 Father[12];
	};
	const SFathered nodes[] = {
		{ { "P_underTurned", { 0x402576a4, 0x408f4f28, 0x4056c145 }, { 0x41400000, 0x40c00000, 0x3f800000 }, 0x00000000, { 0x3f7ffffd, 0x3f7ffffc, 0x3f7fffff },
		      { 0x3ecff160, 0xbf69ef8b, 0xb2800000, 0x3eb00df6, 0x3e1c7e2f, 0x3f6d2f44, 0xbf58bdf8, 0xbec0a8dc, 0x3ec0a8d8, 0x403ffffe, 0x40000001, 0x409ffffe } },
		    { 0x3f791c15, 0x3e3b712a, 0xbe0f5b66, 0xbd70f21c, 0x3f48e0a8, 0x3f1dfaac, 0x3e642926, 0xbf179e6f, 0x3f463a3b, 0x00000000, 0x00000000, 0x00000000 } },
		{ { "P_underScaled", { 0xc073e2e0, 0x3fd72d64, 0x4252a2f8 }, { 0x42780000, 0x40c00000, 0x3f800000 }, 0x00000000, { 0x3f7fffff, 0x3f7fffff, 0x3f7fffff },
		      { 0x3ecff15d, 0xbf69ef8e, 0x00000000, 0x3eb00dfa, 0x3e1c7e30, 0x3f6d2f45, 0xbf58bdf9, 0xbec0a8d9, 0x3ec0a8dd, 0x42540000, 0x40000006, 0x40a00000 } },
		    { 0x3f68eff3, 0x3c9399ee, 0xbed42db8, 0x3d1399ee, 0x3fff13d7, 0x3e29be2d, 0x3e542db7, 0xbd29be2d, 0x3ee803c8, 0x4235fb76, 0x3f66a084, 0xc1a5c3b8 } },
	};
	for (const SFathered &f : nodes)
	{
		const SProbeNode &n = f.Node;
		const MAXMATH::Point3M eye = MAXMATH::transformPoint(pointOf(n.Pos), matrixOf(f.Father));
		MAXMATH::Matrix3M tm = MAXMATH::Matrix3M::identity();
		MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
		ASSERT_TRUE(MAXSCENE::lookAtMatrix(eye, pointOf(n.Target), 2, false, fromBits(n.Roll), scaleOf(n.Scale), tm, why)) << n.Node;
		const MAXMATH::Matrix3M program = matrixOf(n.Program);
		for (int i = 0; i < 4; ++i)
			for (int j = 0; j < 3; ++j)
				EXPECT_NEAR(tm.m[i][j], program.m[i][j], i < 3 ? 1.5e-7 : 2.0e-6) << n.Node << " row " << i << " column " << j;
	}
}

// The teapots of the probe P_lookat given a Look At controller with the axis X, Y, Z, the flipped X and the flipped Z, looking at a
// Point (run 2) and, without a target, at the origin (run 1): bit for bit as the program listed them, the signs of the zeros
// included. The settings the probe did not ask for are not evaluated, each with why: the flipped Y axis, a roll or a scale with
// any setting but Z not flipped, such a setting looking straight up or down, an axis setting the reader does not know. Before,
// every node was turned as for the axis Z, not flipped.
TEST(CUTMaxTransformReader, TheAxisSettingsOfTheProbeTurnTheNodeAsTheProgramDoes)
{
	struct SAxisNode
	{
		SProbeNode Node;
		uint32 Axis;
		bool Flip;
	};
	const SAxisNode nodes[] = {
		// run 2
		{ { "A_x", { 0x00000000, 0x42200000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0xbe8bd0ca, 0x3f74ad61, 0x3ddfb476, 0x3cf5d36e, 0xbdd718ff, 0x3f7e77dc, 0x3f76266f, 0x3e8ca840, 0x80000000, 0x00000000, 0x42200000, 0x40a00000 } },
		    0, false },
		{ { "A_y", { 0x00000000, 0x42700000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0xbf7bdee6, 0xbe372dbf, 0x00000000, 0xbe36b628, 0x3f7b3a77, 0x3d922b53, 0xbc512e2e, 0x3d8fcfbf, 0xbf7f58df, 0x00000000, 0x42700000, 0x40a00000 } },
		    1, false },
		{ { "A_xFlip", { 0x00000000, 0x42c80000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0x3dd634ec, 0xbf7e5ed8, 0xbd2b5d89, 0x3b8f83c8, 0xbd2a6c7e, 0x3f7fc69f, 0xbf7e97e9, 0xbdd664fa, 0x00000000, 0x00000000, 0x42c80000, 0x40a00000 } },
		    0, true },
		{ { "A_zFlip", { 0x00000000, 0x42f00000, 0x40a00000 }, { 0x41200000, 0x40a00000, 0x3f800000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0x3f7f09a0, 0x3db16ade, 0x80000000, 0x3b449cea, 0xbd0d50c9, 0x3f7fd8b0, 0x3db14fa0, 0xbf7ee276, 0xbd0dd94d, 0x00000000, 0x42f00000, 0x40a00000 } },
		    2, true },
		// run 1: no target, the origin
		{ { "A_default", { 0x00000000, 0x41a00000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0xbf800000, 0x00000000, 0x00000000, 0x00000000, 0xbe785b42, 0x3f785b42, 0x00000000, 0x3f785b42, 0x3e785b42, 0x00000000, 0x41a00000, 0x40a00000 } },
		    2, false },
		{ { "A_x", { 0x00000000, 0x42200000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0x00000000, 0x3f7e05ec, 0x3dfe05ec, 0x00000000, 0xbdfe05ec, 0x3f7e05ec, 0x3f800000, 0x80000000, 0x80000000, 0x00000000, 0x42200000, 0x40a00000 } },
		    0, false },
		{ { "A_y", { 0x00000000, 0x42700000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0xbf800000, 0x00000000, 0x00000000, 0x00000000, 0x3f7f1d9f, 0x3daa13c0, 0x80000000, 0x3daa13c0, 0xbf7f1d9f, 0x00000000, 0x42700000, 0x40a00000 } },
		    1, false },
		{ { "A_z", { 0x00000000, 0x42a00000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0xbf800000, 0x00000000, 0x00000000, 0x00000000, 0xbd7f8060, 0x3f7f8060, 0x00000000, 0x3f7f8060, 0x3d7f8060, 0x00000000, 0x42a00000, 0x40a00000 } },
		    2, false },
		{ { "A_xFlip", { 0x00000000, 0x42c80000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0x80000000, 0xbf7fae3c, 0xbd4c8b63, 0x00000000, 0xbd4c8b63, 0x3f7fae3c, 0xbf800000, 0x80000000, 0x80000000, 0x00000000, 0x42c80000, 0x40a00000 } },
		    0, true },
		{ { "A_zFlip", { 0x00000000, 0x42f00000, 0x40a00000 }, { 0x00000000, 0x00000000, 0x00000000 }, 0x00000000, { 0x3f800000, 0x3f800000, 0x3f800000 },
		      { 0x3f800000, 0x00000000, 0x00000000, 0x00000000, 0xbd2a84ca, 0x3f7fc72f, 0x80000000, 0xbf7fc72f, 0xbd2a84ca, 0x00000000, 0x42f00000, 0x40a00000 } },
		    2, true },
	};
	for (const SAxisNode &a : nodes)
	{
		const SProbeNode &n = a.Node;
		MAXMATH::Matrix3M tm = MAXMATH::Matrix3M::identity();
		MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
		ASSERT_TRUE(MAXSCENE::lookAtMatrix(pointOf(n.Pos), pointOf(n.Target), a.Axis, a.Flip, fromBits(n.Roll), scaleOf(n.Scale), tm, why)) << n.Node;
		EXPECT_EQ(matrixText(tm), matrixText(matrixOf(n.Program))) << n.Node << " axis " << a.Axis << (a.Flip ? " flipped" : "");
	}

	// what is not evaluated: out untouched, and why
	const MAXMATH::Point3M eye = { 0.0f, 60.0f, 5.0f }, target = { 10.0f, 5.0f, 1.0f }, above = { 0.0f, 60.0f, 15.0f };
	const uint32 unitBits[3] = { 0x3f800000, 0x3f800000, 0x3f800000 }, stretchedBits[3] = { 0x40000000, 0x3f800000, 0x3f800000 };
	const MAXMATH::ScaleValueM unit = scaleOf(unitBits), stretched = scaleOf(stretchedBits);
	struct SRefused
	{
		const char *What;
		MAXMATH::Point3M Target;
		uint32 Axis;
		bool Flip;
		float Roll;
		const MAXMATH::ScaleValueM *Scale;
		MAXSCENE::STransformGap::TKind Why;
	};
	const SRefused refused[] = {
		{ "the flipped Y axis", target, 1, true, 0.0f, &unit, MAXSCENE::STransformGap::LookAtFlippedY },
		{ "the axis setting 3", target, 3, false, 0.0f, &unit, MAXSCENE::STransformGap::LookAtSettings },
		{ "the X axis rolled", target, 0, false, 0.1f, &unit, MAXSCENE::STransformGap::LookAtAxisRoll },
		{ "the Y axis scaled", target, 1, false, 0.0f, &stretched, MAXSCENE::STransformGap::LookAtAxisRoll },
		{ "the flipped Z axis rolled", target, 2, true, 0.1f, &unit, MAXSCENE::STransformGap::LookAtAxisRoll },
		{ "the X axis looking straight up", above, 0, false, 0.0f, &unit, MAXSCENE::STransformGap::LookAtAxisVertical },
		{ "the flipped Z axis looking straight up", above, 2, true, 0.0f, &unit, MAXSCENE::STransformGap::LookAtAxisVertical },
	};
	for (const SRefused &r : refused)
	{
		MAXMATH::Matrix3M tm = MAXMATH::Matrix3M::identity();
		MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
		EXPECT_FALSE(MAXSCENE::lookAtMatrix(eye, r.Target, r.Axis, r.Flip, r.Roll, *r.Scale, tm, why)) << r.What;
		EXPECT_EQ(why, r.Why) << r.What;
		EXPECT_EQ(matrixText(tm), matrixText(MAXMATH::Matrix3M::identity())) << r.What;
	}
	// the axis Z, not flipped, rolled, scaled and straight up is evaluated
	MAXMATH::Matrix3M tm;
	MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
	EXPECT_TRUE(MAXSCENE::lookAtMatrix(eye, above, 2, false, 0.1f, stretched, tm, why));
}

namespace {

/// The chunks of its own a Look At controller holds for its settings, as the probe P_lookat's file has them (A_axes.max): 0x7230
/// and 0x7231, the axis (0x0100), the target as the up node (0x0201), the empty chunk 0x0110 when the axis is flipped, then the
/// chunks given
TBytes lookAtChunks(uint32 axis, bool flip, uint8 upNode, const TBytes &after = TBytes())
{
	TBytes c0, a, u;
	put32(c0, 0x1c0);
	put32(a, axis);
	u.push_back(upNode);
	TBytes b;
	const TBytes parts[] = { leaf(0x7230, c0), leaf(0x7231, c0), leaf(0x0100, a), leaf(0x0201, u) };
	for (const TBytes &p : parts)
		b.insert(b.end(), p.begin(), p.end());
	if (flip)
	{
		const TBytes f = leaf(0x0110, TBytes());
		b.insert(b.end(), f.begin(), f.end());
	}
	b.insert(b.end(), after.begin(), after.end());
	return b;
}

/// A Look At controller read from such chunks, put on a node of a loaded scene in place of its transform controller with the
/// target, position, roll and scale controllers of the Look At controller of that node or of another (the roll and the scale
/// left out when asked: roll 0, scale 1); the node's own controller is put back when it goes
class CSplicedLookAt
{
public:
	CSplicedLookAt(INode *node, const TBytes &chunks, bool rollAndScale = true, INode *from = nullptr)
	    : m_Node(node)
	    , m_Original(node->getReference(0))
	    , m_LookAt(new CControlLookAt(nullptr))
	{
		readObject(*m_LookAt, chunks);
		const CControlLookAt *original = dynamic_cast<const CControlLookAt *>(from ? from->getReference(0) : m_Original);
		for (uint i = 0; original && i < 4; ++i)
			m_LookAt->setReference(i, (i >= 2 && !rollAndScale) ? nullptr : original->getReference(i));
		m_Node->setReference(0, m_LookAt);
	}
	~CSplicedLookAt()
	{
		m_Node->setReference(0, m_Original);
		delete m_LookAt;
	}
	CControlLookAt *lookAt() const { return m_LookAt; }

private:
	INode *m_Node;
	CReferenceMaker *m_Original;
	CControlLookAt *m_LookAt;
};

} // namespace

// The test scene's target camera given, in the loaded scene only, a Look At controller with other settings, as the probe P_lookat's
// file stores them: flipped, the program's flipped Z axis (the rows X and Z of its matrix negated, Y kept) toward the target;
// with the axis X, its rows (Z, Y, -X) of the unflipped matrix; with an own chunk after the settings that the reader does not
// know, a gap that says the settings are not stored as it knows them. Before, the flip (the empty chunk 0x0110) was left
// unread and the camera placed as if unflipped, without a word.
TEST(CUTMaxTransformReader, TheSettingsOfALookAtControllerTurnItsNodeOrAreSaid)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *camera = findNode(lm, "cam_target");
	ASSERT_TRUE(camera);
	// the program's matrix of the camera (TheLookAtNodesOfTheTestSceneArePlacedAsTheProgramPlacesThem)
	const uint32 programBits[12] = { 0x3f800000, 0x00000000, 0x80000000, 0x00000000, 0x3f0e00d5, 0x3f550140, 0x00000000, 0xbf550140, 0x3f0e00d5, 0x42860000,
		0x42700000, 0x40000000 };
	const MAXMATH::Matrix3M program = matrixOf(programBits);
	struct SCase
	{
		const char *What;
		uint32 Axis;
		bool Flip;
		// the rows of the program's unflipped matrix and their signs that make the node's rows X, Y and Z
		int Row[3];
		float Sign[3];
	};
	const SCase cases[] = { { "the flipped Z axis", 2, true, { 0, 1, 2 }, { -1.0f, 1.0f, -1.0f } }, { "the X axis", 0, false, { 2, 1, 0 }, { 1.0f, 1.0f, -1.0f } },
		{ "the flipped X axis", 0, true, { 2, 1, 0 }, { -1.0f, 1.0f, 1.0f } }, { "the Y axis", 1, false, { 0, 2, 1 }, { 1.0f, 1.0f, -1.0f } } };
	for (const SCase &c : cases)
	{
		CSplicedLookAt spliced(camera, lookAtChunks(c.Axis, c.Flip, 0));
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		EXPECT_TRUE(sink.Gaps.empty()) << c.What << ": " << MAXSCENE::transformGapText(sink.Gaps.front());
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				EXPECT_EQ(tm.m[i][j], c.Sign[i] * program.m[c.Row[i]][j]) << c.What << ": row " << i << " column " << j;
		EXPECT_EQ(tm.m[3][0], program.m[3][0]) << c.What;
	}
	{
		TBytes unknown = leaf(0x0120, TBytes(4, 0));
		CSplicedLookAt spliced(camera, lookAtChunks(2, false, 0, unknown));
		uint32 axis = 0;
		bool flip = false, upNode = false;
		EXPECT_FALSE(spliced.lookAt()->axisSettings(axis, flip, upNode));
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		ASSERT_EQ(sink.Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(sink.Gaps[0]),
		    "node 'cam_target': the axis settings of its Look At controller are not stored as the reader knows them; no rotation used");
		MAXMATH::Matrix3M placed = MAXMATH::Matrix3M::identity();
		placed.m[3][0] = 67.0f;
		placed.m[3][1] = 60.0f;
		placed.m[3][2] = 2.0f;
		EXPECT_EQ(matrixText(tm), matrixText(placed)) << "placed by its position";
	}
	freeLoaded(lm);
}

// A Look At controller without a target turns its node toward the origin, as the probe P_lookat's teapots without a target turned
// (they have no father): the test scene's target camera, at the top of the scene, without its target, looks at the origin as
// lookAtMatrix makes it for the origin. The same controller on a node under a father that is not at the origin of the world
// (dflt_child under dflt_dummy at (90, 0, 0)) is a gap: whether it turns toward the origin of the world or that of its father is
// not confirmed; the node is placed by its position under its father. Before, a Look At without a target was a gap wherever it
// was.
TEST(CUTMaxTransformReader, ALookAtWithoutATargetTurnsTowardTheOrigin)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *camera = findNode(lm, "cam_target");
	INode *child = findNode(lm, "dflt_child");
	ASSERT_TRUE(camera && child);
	ASSERT_EQ(SCENELIB::nodeName(*child->parent()), "dflt_dummy");
	{
		CSplicedLookAt spliced(camera, lookAtChunks(2, false, 0));
		spliced.lookAt()->setReference(0, nullptr);
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
		const MAXMATH::Point3M eye = { 67.0f, 60.0f, 2.0f }, origin = { 0.0f, 0.0f, 0.0f };
		const uint32 unitBits[3] = { 0x3f800000, 0x3f800000, 0x3f800000 };
		MAXMATH::Matrix3M expected;
		MAXSCENE::STransformGap::TKind why = MAXSCENE::STransformGap::Transform;
		ASSERT_TRUE(MAXSCENE::lookAtMatrix(eye, origin, 2, false, 0.0f, scaleOf(unitBits), expected, why));
		EXPECT_EQ(matrixText(tm), matrixText(expected));
		expectLooksAt(tm, MAXMATH::Matrix3M::identity(), 0.0f, "cam_target without its target");
	}
	{
		CSplicedLookAt spliced(child, lookAtChunks(2, false, 0), true, camera);
		spliced.lookAt()->setReference(0, nullptr);
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M father = MAXSCENE::getNodeTM(child->parent(), cache);
		ASSERT_EQ(father.m[3][0], 90.0f);
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(child, cache);
		ASSERT_EQ(sink.Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(sink.Gaps[0]),
		    "node 'dflt_child': its Look At controller has no target node, so it turns toward the origin, and its father is not at the origin of the "
		    "world (whether the origin of the world or that of its father is not confirmed); no rotation used");
		const MAXMATH::Point3M at = { 67.0f, 60.0f, 2.0f };
		const MAXMATH::Point3M eye = MAXMATH::transformPoint(at, father);
		EXPECT_EQ(tm.m[3][0], eye.x);
		EXPECT_EQ(tm.m[3][1], eye.y);
		EXPECT_EQ(tm.m[3][2], eye.z);
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				EXPECT_EQ(tm.m[i][j], father.m[i][j]) << "no rotation of its own: row " << i << " column " << j;
	}
	freeLoaded(lm);
}

// A Look At controller that takes its target as the up node turns its node as without it where the target is neither turned nor
// scaled, as the probe P_lookat's teapot A_upNode is turned (its target a Point): the test scene's target camera given the
// setting, in the loaded scene only, is placed as the program placed it, without a gap. With a turned and scaled target
// (dflt_box), whether the up axis follows the target is not confirmed, and without a target there is no node to take: both are
// gaps, the camera placed by its position. Before, the setting was read as the flip of the axis, a gap.
TEST(CUTMaxTransformReader, ALookAtThatTakesItsTargetAsTheUpNodeIsTurnedAsWithoutWhereTheTargetIsUnturned)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *camera = findNode(lm, "cam_target");
	INode *box = findNode(lm, "dflt_box");
	ASSERT_TRUE(camera && box);
	const uint32 programBits[12] = { 0x3f800000, 0x00000000, 0x80000000, 0x00000000, 0x3f0e00d5, 0x3f550140, 0x00000000, 0xbf550140, 0x3f0e00d5, 0x42860000,
		0x42700000, 0x40000000 };
	MAXMATH::Matrix3M placed = MAXMATH::Matrix3M::identity();
	placed.m[3][0] = 67.0f;
	placed.m[3][1] = 60.0f;
	placed.m[3][2] = 2.0f;
	{
		CSplicedLookAt spliced(camera, lookAtChunks(2, false, 1));
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		ASSERT_TRUE(spliced.lookAt()->targetNode());
		ASSERT_TRUE(MAXSCENE::lookAtUpNodeUnturned(MAXSCENE::getNodeTM(dynamic_cast<INode *>(spliced.lookAt()->targetNode()), cache)));
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
		EXPECT_EQ(matrixText(tm), matrixText(matrixOf(programBits)));
	}
	{
		CSplicedLookAt spliced(camera, lookAtChunks(2, false, 1));
		spliced.lookAt()->setReference(0, box);
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		ASSERT_FALSE(MAXSCENE::lookAtUpNodeUnturned(MAXSCENE::getNodeTM(box, cache)));
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		ASSERT_EQ(sink.Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(sink.Gaps[0]),
		    "node 'cam_target': its Look At controller takes its target 'dflt_box' as the up node, and the target is turned or scaled (whether the up "
		    "axis then follows the target is not confirmed); no rotation used");
		EXPECT_EQ(matrixText(tm), matrixText(placed));
	}
	{
		CSplicedLookAt spliced(camera, lookAtChunks(2, false, 1));
		spliced.lookAt()->setReference(0, nullptr);
		CCollectedGaps sink;
		MAXSCENE::SNodeTMCache cache;
		cache.Sink = &sink;
		const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
		ASSERT_EQ(sink.Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(sink.Gaps[0]),
		    "node 'cam_target': its Look At controller takes its target as the up node and has no target (what up axis it takes then is not confirmed); "
		    "no rotation used");
		EXPECT_EQ(matrixText(tm), matrixText(placed));
	}
	freeLoaded(lm);
}

// The settings of the Look At controller of the test scene's camera are those of every Look At of the graphics folders
// (axis 2, not flipped, the target not the up node). With an axis setting the reader does not know (3), the node is placed by
// its position and its scale (1 for this camera), and the gap says which setting it holds; the roll is not composed then.
TEST(CUTMaxTransformReader, ALookAtWithSettingsTheReaderDoesNotEvaluateIsPlacedByItsPositionAndSaid)
{
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(PIPELINE_MAX_TEST_SCENE, lm)) << PIPELINE_MAX_TEST_SCENE << ": the test scene is not read";
	INode *camera = findNode(lm, "cam_target");
	ASSERT_TRUE(camera);
	CControlLookAt *lookAt = dynamic_cast<CControlLookAt *>(camera->getReference(0));
	ASSERT_TRUE(lookAt);
	uint32 axis = 0;
	bool flip = true, upNode = true;
	ASSERT_TRUE(lookAt->axisSettings(axis, flip, upNode));
	EXPECT_EQ(axis, 2u);
	EXPECT_FALSE(flip);
	EXPECT_FALSE(upNode);
	// the axis setting made 3, in the loaded scene only
	std::vector<uint8> *setting = const_cast<std::vector<uint8> *>(lookAt->claimedLeaf(0x0100));
	ASSERT_TRUE(setting && setting->size() == 4);
	(*setting)[0] = 3;

	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(camera, MAXSCENE::KeyValueAtFileTime, prs, gaps);
	EXPECT_TRUE(prs.LookAt);
	EXPECT_FALSE(prs.LookAtRead);
	ASSERT_EQ(gaps.size(), 1u);
	EXPECT_EQ(MAXSCENE::transformGapText(gaps[0]),
	    "node 'cam_target': its Look At controller has the axis setting 3, which is not read (0, 1 and 2 are: the X, Y and Z axis); no rotation used");

	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(camera, cache);
	const MAXMATH::Matrix3M placed = MAXMATH::Matrix3M::identity();
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			EXPECT_EQ(tm.m[i][j], placed.m[i][j]) << "row " << i << " column " << j;
	EXPECT_EQ(tm.m[3][0], 67.0f);
	EXPECT_EQ(tm.m[3][1], 60.0f);
	EXPECT_EQ(tm.m[3][2], 2.0f);
	ASSERT_EQ(sink.Gaps.size(), 1u);
	EXPECT_EQ(sink.Gaps[0].Kind, MAXSCENE::STransformGap::LookAtSettings);
	freeLoaded(lm);
}

namespace {

/// A .max file of the graphics folder, or why the test is skipped
bool graphicsFile(const std::string &path, std::string &file, std::string &skip)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !*graphics)
	{
		skip = "NEL_GRAPHICS_DIR is not set";
		return false;
	}
	file = std::string(graphics) + "/" + path;
	if (!NLMISC::CFile::fileExists(file))
	{
		skip = file + " is not in the graphics folder";
		return false;
	}
	return true;
}

} // namespace

// A target spot rolled by 2.126 radians about its look axis, which is tilted 27 degrees from the vertical: its -Z axis looks
// at its target and its X axis is turned from the level axis by the roll, X toward Y (the sense the probe P_lookat's rolled
// cameras confirm; no output of the reference export holds the rotation of a rolled node). Before, the node was placed
// unturned.
TEST(CUTMaxTransformReader, ARolledLookAtTurnsAboutItsLookAxis)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/decors/constructions/before_clusterization_do_not_use_anymore/fy_cn_marie_int.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *spot = findNode(lm, "Spot02");
	ASSERT_TRUE(spot);
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(spot, MAXSCENE::KeyValueAtFileTime, prs, gaps);
	EXPECT_TRUE(gaps.empty()) << MAXSCENE::transformGapText(gaps.front());
	ASSERT_TRUE(prs.LookAtRead);
	EXPECT_NEAR(prs.Roll, 2.1257362f, 1.0e-6f);
	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(spot, cache);
	const MAXMATH::Matrix3M targetTM = MAXSCENE::getNodeTM(prs.Target, cache);
	expectLooksAt(tm, targetTM, prs.Roll, "Spot02");
	EXPECT_EQ(tm.m[3][0], prs.Pos.x);
	EXPECT_EQ(tm.m[3][1], prs.Pos.y);
	EXPECT_EQ(tm.m[3][2], prs.Pos.z);
	EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
	freeLoaded(lm);
}

// A target spot of a ligo brick whose Look At scale mirrors it (-1, 1, 1, on an axis system turned about X) and whose roll
// is 2.35 radians: the scale is composed, so the node's matrix is mirrored (its determinant -1) while its -Z axis still looks
// at the target. The reader puts the scale first, as in a Position/Rotation/Scale controller (the order the probe P_lookat's
// rolled and scaled camera confirms); this test does not tell the order of the scale and the roll: the mirror and the look
// axis hold whichever comes first. Before, the scale of a Look At node was left out.
TEST(CUTMaxTransformReader, AMirroredLookAtKeepsItsScale)
{
	std::string file, skip;
	if (!graphicsFile("landscape/ligo/primes_racines/max/zonematerial-solprimer-01_terres_95_aq.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *spot = findNode(lm, "Spot01");
	ASSERT_TRUE(spot);
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(spot, MAXSCENE::KeyValueAtFileTime, prs, gaps);
	ASSERT_TRUE(prs.LookAtRead);
	EXPECT_LT(prs.Scale.s.x, -0.99f);
	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(spot, cache);
	const MAXMATH::Matrix3M targetTM = MAXSCENE::getNodeTM(prs.Target, cache);
	const float *x = tm.m[0], *y = tm.m[1], *z = tm.m[2];
	const double det = x[0] * ((double)y[1] * z[2] - (double)y[2] * z[1]) - x[1] * ((double)y[0] * z[2] - (double)y[2] * z[0])
	    + x[2] * ((double)y[0] * z[1] - (double)y[1] * z[0]);
	EXPECT_NEAR(det, -1.0, 1.0e-5);
	float dir[3] = { targetTM.m[3][0] - tm.m[3][0], targetTM.m[3][1] - tm.m[3][1], targetTM.m[3][2] - tm.m[3][2] };
	const double len = sqrt(dot3(dir, dir));
	for (int i = 0; i < 3; ++i)
		dir[i] = (float)(dir[i] / len);
	const float minusZ[3] = { -z[0], -z[1], -z[2] };
	EXPECT_NEAR(dot3(minusZ, dir), 1.0, 1.0e-5) << "the -Z axis looks at the target";
	EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
	freeLoaded(lm);
}

// The same mirrored target spot with the axis setting of its Look At controller made X (in the loaded scene only), so that its
// rotation is not evaluated (a roll and a scale with the axis X are not confirmed): getNodeTM places it by its position and the
// scale of its scale controller, as the skeleton walk's reader takes it (no rotation, the scale), so the two readers give it the
// same local matrix, mirrored, and the gap says that no rotation is used. Before, getNodeTM left the scale out too
TEST(CUTMaxTransformReader, ALookAtWhoseRotationIsNotEvaluatedKeepsItsScaleAsTheWalkDoes)
{
	std::string file, skip;
	if (!graphicsFile("landscape/ligo/primes_racines/max/zonematerial-solprimer-01_terres_95_aq.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *spot = findNode(lm, "Spot01");
	ASSERT_TRUE(spot);
	CControlLookAt *lookAt = dynamic_cast<CControlLookAt *>(spot->getReference(0));
	ASSERT_TRUE(lookAt);
	std::vector<uint8> *setting = const_cast<std::vector<uint8> *>(lookAt->claimedLeaf(0x0100));
	ASSERT_TRUE(setting && setting->size() == 4);
	(*setting)[0] = 0;
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(spot, MAXSCENE::KeyValueAtFileTime, prs, gaps);
	ASSERT_FALSE(prs.LookAtRead);
	ASSERT_LT(prs.Scale.s.x, -0.99f);
	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(spot, cache);
	const float *x = tm.m[0], *y = tm.m[1], *z = tm.m[2];
	const double det = x[0] * ((double)y[1] * z[2] - (double)y[2] * z[1]) - x[1] * ((double)y[0] * z[2] - (double)y[2] * z[0])
	    + x[2] * ((double)y[0] * z[1] - (double)y[1] * z[0]);
	EXPECT_NEAR(det, -1.0, 1.0e-5) << "the mirror of the scale is left out";
	ASSERT_EQ(sink.Gaps.size(), 1u);
	EXPECT_EQ(sink.Gaps[0].Kind, MAXSCENE::STransformGap::LookAtAxisRoll);
	EXPECT_NE(MAXSCENE::transformGapText(sink.Gaps[0]).find("no rotation used"), std::string::npos);
	// the local matrix of each reader
	NLMISC::CMatrix byNodeTM;
	MAXSCENE::convertMatrix(byNodeTM, MAXSCENE::getLocalMatrix(*spot, cache));
	NLMISC::CVector pos;
	NLMISC::CQuat rot;
	MAXMATH::ScaleValueM stretch;
	std::vector<MAXSCENE::STransformGap> walkGaps;
	PMAX_RIG::getLocalTransform(spot, pos, rot, stretch, &walkGaps);
	const NLMISC::CMatrix byWalk = PMAX_RIG::makeLocalTM(pos, rot, stretch);
	const NLMISC::CVector a[4] = { byNodeTM.getI(), byNodeTM.getJ(), byNodeTM.getK(), byNodeTM.getPos() };
	const NLMISC::CVector b[4] = { byWalk.getI(), byWalk.getJ(), byWalk.getK(), byWalk.getPos() };
	for (int i = 0; i < 4; ++i)
		EXPECT_LT((a[i] - b[i]).norm(), 1.0e-4f) << "column " << i << ": getNodeTM (" << a[i].x << ", " << a[i].y << ", " << a[i].z << "), the walk ("
		                                         << b[i].x << ", " << b[i].y << ", " << b[i].z << ")";
	freeLoaded(lm);
}

// A target spot of a ligo brick under a Dummy turned -90 degrees about X, its target under the same Dummy: the father places
// the eye, the spot looks at the target's place in the world, its X axis level in the world (the up axis is the world's Z
// axis, not the father's, as the probe P_lookat's camera under a turned father confirms), and the father's rotation does not
// enter otherwise. Before, the spot had the father's rotation.
TEST(CUTMaxTransformReader, ALookAtUnderATurnedFatherLooksAtItsTargetLevelInTheWorld)
{
	std::string file, skip;
	if (!graphicsFile("landscape/ligo/primes_racines/max/zonematerial-solprimer-01_bagne_64_ah.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *spot = findNode(lm, "Spot01");
	ASSERT_TRUE(spot);
	ASSERT_TRUE(spot->parent());
	ASSERT_EQ(SCENELIB::nodeName(*spot->parent()), "Dummy01");
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(spot, MAXSCENE::KeyValueAtFileTime, prs, gaps);
	ASSERT_TRUE(prs.LookAtRead);
	EXPECT_EQ(prs.Roll, 0.0f);
	CCollectedGaps sink;
	MAXSCENE::SNodeTMCache cache;
	cache.Sink = &sink;
	const MAXMATH::Matrix3M father = MAXSCENE::getNodeTM(spot->parent(), cache);
	EXPECT_GT(fabs(father.m[1][2]), 0.9f) << "the father is turned";
	const MAXMATH::Matrix3M tm = MAXSCENE::getNodeTM(spot, cache);
	const MAXMATH::Matrix3M targetTM = MAXSCENE::getNodeTM(prs.Target, cache);
	ASSERT_EQ(prs.Target->parent(), spot->parent());
	expectLooksAt(tm, targetTM, 0.0f, "Spot01");
	EXPECT_NEAR(tm.m[0][2], 0.0f, 1.0e-6f) << "X is level in the world (its scale is 1 within a float step)";
	const MAXMATH::Point3M eye = MAXMATH::transformPoint(prs.Pos, father);
	EXPECT_EQ(tm.m[3][0], eye.x);
	EXPECT_EQ(tm.m[3][1], eye.y);
	EXPECT_EQ(tm.m[3][2], eye.z);
	EXPECT_TRUE(sink.Gaps.empty()) << MAXSCENE::transformGapText(sink.Gaps.front());
	freeLoaded(lm);
}

// The camera of an animation file hangs under Bip01 Head with a Look At controller, its target beside it under the head and
// its roll keyed: in the skeleton walk (stored values, the head placed by the biped reconstruction) it looks at the place
// the walk gives its target, with the roll of its stored value, and the walk says no gap for it. Before, it was the head's
// rotation and said "not evaluated".
TEST(CUTMaxTransformReader, ALookAtCameraOfASkeletonLooksAtItsTargetInTheWalk)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	std::vector<PMAX_RIG::Bone> bones;
	ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
	const PMAX_RIG::Bone *camera = nullptr, *target = nullptr;
	for (size_t i = 0; i < bones.size(); ++i)
	{
		if (bones[i].Name == "Camera01")
			camera = &bones[i];
		else if (bones[i].Name == "Camera01.Target")
			target = &bones[i];
	}
	ASSERT_TRUE(camera && target);
	ASSERT_GE(camera->FatherId, 0);
	ASSERT_LT((size_t)camera->FatherId, bones.size());
	ASSERT_EQ(bones[camera->FatherId].Name, "Bip01 Head");
	EXPECT_TRUE(camera->Gaps.empty()) << MAXSCENE::transformGapText(camera->Gaps.front());
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(camera->Node, MAXSCENE::KeyValueStored, prs, gaps);
	ASSERT_TRUE(prs.LookAtRead);
	// the world matrices of the walk as rows: X, Y, Z, the position
	MAXMATH::Matrix3M tm, targetTM;
	const NLMISC::CMatrix &w = camera->WorldTM, &tw = target->WorldTM;
	const NLMISC::CVector axes[4] = { w.getI(), w.getJ(), w.getK(), w.getPos() };
	for (int i = 0; i < 4; ++i)
	{
		tm.m[i][0] = axes[i].x;
		tm.m[i][1] = axes[i].y;
		tm.m[i][2] = axes[i].z;
	}
	targetTM = MAXMATH::Matrix3M::identity();
	targetTM.m[3][0] = tw.getPos().x;
	targetTM.m[3][1] = tw.getPos().y;
	targetTM.m[3][2] = tw.getPos().z;
	expectLooksAt(tm, targetTM, prs.Roll, "Camera01");
	freeLoaded(lm);
}

namespace {

/// The rows of a world matrix of the walk: X, Y, Z, the position
MAXMATH::Matrix3M rowsOf(const NLMISC::CMatrix &w)
{
	MAXMATH::Matrix3M tm;
	const NLMISC::CVector axes[4] = { w.getI(), w.getJ(), w.getK(), w.getPos() };
	for (int i = 0; i < 4; ++i)
	{
		tm.m[i][0] = axes[i].x;
		tm.m[i][1] = axes[i].y;
		tm.m[i][2] = axes[i].z;
	}
	return tm;
}

} // namespace

// The camera under Bip01 Head of a first-person animation file given, in the loaded scene only, a Look At controller whose Z axis is
// flipped, without its roll and its scale (0.99999994 on two axes, as the link left it: with the flip, it would not be evaluated):
// in the skeleton walk its positive Z axis looks at the place the walk gives its target, its X axis level, and the walk says no gap
// for it. Before, the flip was left unread and the camera's -Z axis looked at the target.
TEST(CUTMaxTransformReader, AFlippedLookAtCameraOfASkeletonLooksAtItsTargetWithItsPositiveSideInTheWalk)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *cameraNode = findNode(lm, "Camera01");
	ASSERT_TRUE(cameraNode);
	{
		CSplicedLookAt spliced(cameraNode, lookAtChunks(2, true, 0), false);
		std::vector<PMAX_RIG::Bone> bones;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
		const PMAX_RIG::Bone *camera = nullptr, *target = nullptr;
		for (size_t i = 0; i < bones.size(); ++i)
		{
			if (bones[i].Name == "Camera01")
				camera = &bones[i];
			else if (bones[i].Name == "Camera01.Target")
				target = &bones[i];
		}
		ASSERT_TRUE(camera && target);
		EXPECT_TRUE(camera->Gaps.empty()) << MAXSCENE::transformGapText(camera->Gaps.front());
		const MAXMATH::Matrix3M tm = rowsOf(camera->WorldTM);
		NLMISC::CVector dir = target->WorldTM.getPos() - camera->WorldTM.getPos();
		dir.normalize();
		const float toward[3] = { dir.x, dir.y, dir.z };
		EXPECT_NEAR(dot3(tm.m[2], toward), 1.0, 1.0e-5) << "the +Z axis looks at the target";
		EXPECT_NEAR(tm.m[0][2], 0.0f, 1.0e-5f) << "X is level";
	}
	freeLoaded(lm);
}

// The same camera without a target, in the loaded scene only: in the skeleton walk its father, Bip01 Head, is not at the origin of
// the world, so the walk does not turn it (whether toward the origin of the world or that of its father is not confirmed) and says
// why, as getNodeTM does. Before, the gap said only that it had no target.
TEST(CUTMaxTransformReader, ALookAtCameraOfASkeletonWithoutATargetIsSaidInTheWalk)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *cameraNode = findNode(lm, "Camera01");
	ASSERT_TRUE(cameraNode);
	{
		CSplicedLookAt spliced(cameraNode, lookAtChunks(2, false, 0));
		spliced.lookAt()->setReference(0, nullptr);
		std::vector<PMAX_RIG::Bone> bones;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
		const PMAX_RIG::Bone *camera = nullptr;
		for (size_t i = 0; i < bones.size(); ++i)
			if (bones[i].Name == "Camera01")
				camera = &bones[i];
		ASSERT_TRUE(camera);
		ASSERT_EQ(camera->Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(camera->Gaps[0]),
		    "node 'Camera01': its Look At controller has no target node, so it turns toward the origin, and its father is not at the origin of the "
		    "world (whether the origin of the world or that of its father is not confirmed); no rotation used");
	}
	freeLoaded(lm);
}

// The same camera taking its target as the up node, in the loaded scene only: the target hangs under Bip01 Head, so the walk places
// it turned with the head, and the walk does not turn the camera (whether the up axis follows a turned target is not confirmed)
// and says why, as getNodeTM does. Before, the setting was read as the flip of the axis.
TEST(CUTMaxTransformReader, ALookAtCameraOfASkeletonThatTakesItsTurnedTargetAsTheUpNodeIsSaidInTheWalk)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	INode *cameraNode = findNode(lm, "Camera01");
	ASSERT_TRUE(cameraNode);
	{
		CSplicedLookAt spliced(cameraNode, lookAtChunks(2, false, 1));
		std::vector<PMAX_RIG::Bone> bones;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
		const PMAX_RIG::Bone *camera = nullptr;
		for (size_t i = 0; i < bones.size(); ++i)
			if (bones[i].Name == "Camera01")
				camera = &bones[i];
		ASSERT_TRUE(camera);
		ASSERT_EQ(camera->Gaps.size(), 1u);
		EXPECT_EQ(MAXSCENE::transformGapText(camera->Gaps[0]),
		    "node 'Camera01': its Look At controller takes its target 'Camera01.Target' as the up node, and the target is turned or scaled (whether "
		    "the up axis then follows the target is not confirmed); no rotation used");
	}
	freeLoaded(lm);
}

// The camera under Bip01 Head of a first-person animation file given, in the loaded scene only, a target the skeleton walk reaches
// after it: a bone of the biped, which the biped reconstruction places (no position of its own does), and a node that is no part of
// the biped and whose father is walked after the camera too. The walk does not turn the camera then, and its gap says why and what to
// do, for the target it names. Before, the target bone was placed at its father's origin with a gap saying its controller was not
// read, and a target neither walked nor with a walked father gave the rotation gap without a reason
TEST(CUTMaxTransformReader, ALookAtTargetTheWalkReachesAfterTheNodeIsSaidWithWhy)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	std::vector<PMAX_RIG::Bone> bones;
	ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
	PMAX_RIG::clearRigState();
	size_t camera = bones.size();
	for (size_t i = 0; i < bones.size(); ++i)
		if (bones[i].Name == "Camera01")
			camera = i;
	ASSERT_LT(camera, bones.size());
	INode *cameraNode = bones[camera].Node;
	CControlLookAt *lookAt = dynamic_cast<CControlLookAt *>(cameraNode->getReference(0));
	ASSERT_TRUE(lookAt);
	// the targets: a bone of the biped, and a node of no part of it whose father is a bone, both walked after the camera
	INode *bone = nullptr, *later = nullptr;
	for (size_t i = camera + 1; i < bones.size(); ++i)
	{
		INode *n = bones[i].Node;
		if (!bone && PMAX_RIG::isBipedBoneNode(n))
			bone = n;
		if (!later && !PMAX_RIG::isBipedBoneNode(n) && !PMAX_RIG::isBipedComNode(n) && bones[i].FatherId > (sint32)camera)
			later = n;
	}
	ASSERT_TRUE(bone) << "no bone of the biped is walked after the camera";
	ASSERT_TRUE(later) << "no node of no part of the biped, under a node walked after the camera, is walked after it";
	const struct
	{
		INode *Target;
		MAXSCENE::STransformGap::TKind Kind;
		const char *Why;
	} cases[] = { { bone, MAXSCENE::STransformGap::LookAtTargetBiped, "is a part of the biped that the skeleton walk places after this node" },
		{ later, MAXSCENE::STransformGap::LookAtTargetLater, "nor its father is placed when the skeleton walk reads this node" } };
	for (size_t c = 0; c < 2; ++c)
	{
		const std::string target = SCENELIB::nodeName(*cases[c].Target);
		SCOPED_TRACE(target);
		lookAt->setReference(0, cases[c].Target);
		std::vector<PMAX_RIG::Bone> walked;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, walked));
		PMAX_RIG::clearRigState();
		ASSERT_LT(camera, walked.size());
		ASSERT_EQ(walked[camera].Node, cameraNode);
		ASSERT_EQ(walked[camera].Gaps.size(), 1u) << MAXSCENE::transformGapText(walked[camera].Gaps.front());
		const MAXSCENE::STransformGap &gap = walked[camera].Gaps[0];
		EXPECT_EQ(gap.Kind, cases[c].Kind) << MAXSCENE::transformGapText(gap);
		EXPECT_EQ(gap.Target, target);
		const std::string text = MAXSCENE::transformGapText(gap);
		EXPECT_NE(text.find("node 'Camera01': "), std::string::npos) << text;
		EXPECT_NE(text.find(cases[c].Why), std::string::npos) << text;
		EXPECT_NE(text.find("no rotation used. "), std::string::npos) << "the remedy: " << text;
		// unturned: the rotation of its father
		const NLMISC::CMatrix &w = walked[camera].WorldTM, &father = walked[walked[camera].FatherId].WorldTM;
		EXPECT_LT((w.getI() - father.getI()).norm(), 1.0e-5f);
		EXPECT_LT((w.getK() - father.getK()).norm(), 1.0e-5f);
	}
	freeLoaded(lm);
}

// The camera of a first-person animation file that hangs on the COM with a Look At controller, its target under the COM too
// (the child of a COM the walk reads apart: its stored rotation in the world's frame, which the rotation toward the target is
// not): in the walk it looks at the place the walk gives its target, with the roll of its stored value, and the walk says no
// gap for it
TEST(CUTMaxTransformReader, ALookAtCameraOnTheComLooksAtItsTargetInTheWalk)
{
	std::string file, skip;
	if (!graphicsFile("stuff/fyros/agents/actors/male/animation/anims/fy_hom_first_pioche_ramasse.max", file, skip))
		GTEST_SKIP() << skip;
	PMAXLOAD::SLoadedMax lm;
	ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
	std::vector<PMAX_RIG::Bone> bones;
	ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
	const PMAX_RIG::Bone *camera = nullptr, *target = nullptr;
	for (size_t i = 0; i < bones.size(); ++i)
	{
		if (bones[i].Name == "Camera01")
			camera = &bones[i];
		else if (bones[i].Name == "Camera01.Target")
			target = &bones[i];
	}
	ASSERT_TRUE(camera && target);
	ASSERT_GE(camera->FatherId, 0);
	ASSERT_LT((size_t)camera->FatherId, bones.size());
	ASSERT_TRUE(PMAX_RIG::isBipedComNode(bones[camera->FatherId].Node)) << bones[camera->FatherId].Name;
	EXPECT_TRUE(camera->Gaps.empty()) << MAXSCENE::transformGapText(camera->Gaps.front());
	MAXSCENE::SLocalPRS prs;
	std::vector<MAXSCENE::STransformGap> gaps;
	MAXSCENE::localPRS(camera->Node, MAXSCENE::KeyValueStored, prs, gaps);
	ASSERT_TRUE(prs.LookAtRead);
	MAXMATH::Matrix3M targetTM = MAXMATH::Matrix3M::identity();
	targetTM.m[3][0] = target->WorldTM.getPos().x;
	targetTM.m[3][1] = target->WorldTM.getPos().y;
	targetTM.m[3][2] = target->WorldTM.getPos().z;
	expectLooksAt(rowsOf(camera->WorldTM), targetTM, prs.Roll, "Camera01");
	PMAX_RIG::clearRigState();
	freeLoaded(lm);
}

#ifdef PMB_GLTF_CONVERTER
namespace {

/// The world matrix of a node of a glTF of the converter: the translation, rotation and scale of the node and of each node
/// above it, composed from the top as a viewer composes them
bool gltfNodeWorld(const NLGLTF::CJsonValue &doc, const std::string &name, NLMISC::CMatrix &world)
{
	const NLGLTF::CJsonValue *nodes = doc.get("nodes");
	if (!nodes || !nodes->isArray())
		return false;
	std::vector<sint> parent(nodes->size(), -1);
	sint found = -1;
	for (size_t i = 0; i < nodes->size(); ++i)
	{
		const NLGLTF::CJsonValue *children = nodes->at(i)->get("children");
		for (size_t c = 0; children && c < children->size(); ++c)
			if ((size_t)children->at(c)->asInt() < parent.size())
				parent[(size_t)children->at(c)->asInt()] = (sint)i;
		if (nodes->at(i)->getString("name", std::string()) == name)
			found = (sint)i;
	}
	if (found < 0)
		return false;
	world.identity();
	for (sint at = found; at >= 0; at = parent[at])
	{
		const NLGLTF::CJsonValue *n = nodes->at((size_t)at);
		const NLGLTF::CJsonValue *t = n->get("translation"), *r = n->get("rotation"), *s = n->get("scale");
		const NLMISC::CVector pos = t ? NLMISC::CVector(t->at(0)->asFloat(), t->at(1)->asFloat(), t->at(2)->asFloat()) : NLMISC::CVector::Null;
		const NLMISC::CQuat rot = r ? NLMISC::CQuat(r->at(0)->asFloat(), r->at(1)->asFloat(), r->at(2)->asFloat(), r->at(3)->asFloat()) : NLMISC::CQuat::Identity;
		const NLMISC::CVector scale = s ? NLMISC::CVector(s->at(0)->asFloat(), s->at(1)->asFloat(), s->at(2)->asFloat()) : NLMISC::CVector(1, 1, 1);
		world = PMAX_RIG::makeLocalTM(pos, rot, scale) * world;
	}
	return true;
}

} // namespace

// The Look At camera of a first-person animation file, under Bip01 Head or on the COM: in the converter's glTF the chain of its node
// composed is the bone of the skeleton walk (the skeleton the file's .skel and the glTF's embedded skeleton hold), so its -Z axis
// looks at its target and its X axis is level as the walk turns it. Before, the converter measured the camera under the head against
// the head as the identity (getNodeTM places no part of a biped), and the camera came out rolled 90 degrees about its look axis; the
// camera on the COM kept its unturned transform with a warning
TEST(CUTMaxTransformReader, TheGltfOfALookAtCameraOnABipedIsTheBoneOfTheWalk)
{
	const char *const files[] = { "stuff/fyros/agents/actors/female/animation/anims/fy_hof_first_peche_loop.max",
		"stuff/fyros/agents/actors/male/animation/anims/fy_hom_first_pioche_ramasse.max" };
	NLUTPIPELINE::CScratchDir scratch("transform_reader_gltf_lookat");
	for (size_t f = 0; f < sizeof(files) / sizeof(files[0]); ++f)
	{
		SCOPED_TRACE(files[f]);
		std::string file, skip;
		if (!graphicsFile(files[f], file, skip))
			GTEST_SKIP() << skip;
		const std::string dir = scratch.dir() + NLMISC::toString("f%u/", (uint)f);
		NLMISC::CFile::createDirectoryTree(dir);
		const char *graphics = getenv("NEL_GRAPHICS_DIR");
		std::string output;
		ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_GLTF_CONVERTER, "--db \"" + std::string(graphics) + "\" \"" + file + "\" \"" + dir + "\"", output)) << output;
		EXPECT_EQ(std::string::npos, output.find("node 'Camera01'")) << output;
		NLMISC::CIFile in;
		const std::string gltf = dir + NLMISC::CFile::getFilenameWithoutExtension(file) + ".gltf";
		ASSERT_TRUE(in.open(gltf)) << gltf;
		std::string text;
		text.resize(in.getFileSize());
		in.serialBuffer((uint8 *)&text[0], (uint)text.size());
		NLGLTF::CJsonValue doc;
		std::string error;
		ASSERT_TRUE(doc.parse(text, &error)) << error;

		PMAXLOAD::SLoadedMax lm;
		ASSERT_TRUE(PMAXLOAD::loadMaxFile(file, lm)) << file;
		std::vector<PMAX_RIG::Bone> bones;
		ASSERT_TRUE(PMAX_RIG::walkSkeleton(*lm.Scene, *lm.Cd, bones));
		const PMAX_RIG::Bone *camera = nullptr;
		for (size_t i = 0; i < bones.size(); ++i)
			if (bones[i].Name == "Camera01")
				camera = &bones[i];
		ASSERT_TRUE(camera);
		NLMISC::CMatrix world;
		ASSERT_TRUE(gltfNodeWorld(doc, "Camera01", world));
		const NLMISC::CVector walked[4] = { camera->WorldTM.getI(), camera->WorldTM.getJ(), camera->WorldTM.getK(), camera->WorldTM.getPos() };
		const NLMISC::CVector composed[4] = { world.getI(), world.getJ(), world.getK(), world.getPos() };
		const char *const what[4] = { "X axis", "Y axis", "Z axis", "position" };
		for (int a = 0; a < 4; ++a)
			EXPECT_LT((walked[a] - composed[a]).norm(), 1.0e-4f) << what[a] << ": the walk (" << walked[a].x << ", " << walked[a].y << ", " << walked[a].z
			                                                     << "), the glTF (" << composed[a].x << ", " << composed[a].y << ", " << composed[a].z << ")";
		PMAX_RIG::clearRigState();
		freeLoaded(lm);
	}
}
#endif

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
// The camera of an animation file hangs on the skeleton's tree under the COM with a Look At controller, its target beside
// it, both animated: the walk turns it toward its target (the stored values of both), so the skeleton tool says nothing of
// it and writes the skeleton. Before, it said the rotation was not evaluated.
TEST(CUTMaxTransformReader, ALookAtNodeOfASkeletonIsTurnedTowardItsTargetAndTheSkeletonIsWritten)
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
	EXPECT_EQ(output.find("node 'Camera01'"), std::string::npos) << output;
}

// The skeleton of an animation file of the mektoub with its saddle holds ten bone names twice (159 bones, 149 names): the
// tool writes it as NeL writes a skeleton, whose bone map holds a name once, for the later bone. It wrote as many entries
// as bones in the count of the map, which NeL did not read (the reader ran past the end of the file).
TEST(CUTMaxTransformReader, ASkeletonWithABoneNameTwiceIsWrittenAsNeLWritesIt)
{
	const char *graphics = getenv("NEL_GRAPHICS_DIR");
	if (!graphics || !*graphics)
		GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
	const std::string source = std::string(graphics) + "/stuff/tryker/agents/monsters/cheval/animation/anims/tr_mo_mektoub_selle_straf_droite.max";
	if (!NLMISC::CFile::fileExists(source))
		GTEST_SKIP() << source << " is not in the graphics folder";
	NLUTPIPELINE::CScratchDir scratch("transform_reader_skel_names");
	const std::string skel = scratch.dir() + "straf.skel";
	std::string output;
	ASSERT_EQ(0, NLUTPIPELINE::runProgram(PMB_SKEL_EXPORTER, "\"" + source + "\" \"" + skel + "\"", output)) << output;
	std::vector<uint8> bytes;
	{
		NLMISC::CIFile file;
		ASSERT_TRUE(file.open(skel));
		bytes.resize(file.getFileSize());
		file.serialBuffer(bytes.data(), (uint)bytes.size());
	}
	NL3D::registerSerial3d();
	NL3D::CShapeStream read;
	NLMISC::CMemStream in(true);
	in.fill(bytes.data(), (uint32)bytes.size());
	try
	{
		read.serial(in);
	}
	catch (const NLMISC::Exception &e)
	{
		FAIL() << "the skeleton does not read: " << e.what();
	}
	NLMISC::CSmartPtr<NL3D::IShape> shape = read.getShapePointer();
	EXPECT_EQ(bytes.size(), (size_t)in.getPos()) << "bytes follow the skeleton";
	NL3D::CSkeletonShape *skeleton = dynamic_cast<NL3D::CSkeletonShape *>(shape.getPtr());
	ASSERT_TRUE(skeleton);
	std::vector<NL3D::CBoneBase> bones;
	skeleton->retrieve(bones);
	EXPECT_EQ(159u, bones.size());
	std::set<std::string> names;
	for (const NL3D::CBoneBase &b : bones)
		names.insert(b.Name);
	EXPECT_EQ(149u, names.size());
	// NeL writes the skeleton it read as the file holds it
	NL3D::CShapeStream write(skeleton);
	NLMISC::CMemStream out(false);
	write.serial(out);
	EXPECT_TRUE(std::vector<uint8>(out.buffer(), out.buffer() + out.length()) == bytes);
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
