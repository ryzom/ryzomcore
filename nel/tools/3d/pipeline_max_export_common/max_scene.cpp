/**
 * \file max_scene.cpp
 * \brief See max_scene.h.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 4.8 (1M context)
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

#include <nel/misc/types_nl.h>
#include <nel/misc/string_common.h>
#include "max_scene.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

#include "../pipeline_max/storage_object.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/control_transform.h"
#include "../pipeline_max/builtin/derived_object.h"
#include "../pipeline_max/builtin/nel_objects.h"
#include "../pipeline_max/builtin/root_node.h"

#include "export_ids.h"
#include "xref_resolve.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace MAXMATH;

namespace MAXSCENE {

// ---------------------------------------------------------------------------------------------
// Controller value in the mode. The evaluation lives in the library (CControlKeyFramerBase::
// {pos,rot,scale,float}Value at the time of the file and {pos,rot,scale,float}ValueAt at a time,
// which throw EValueAtTime where the file does not give the value, and the
// {pos,rot,scale,float}StoredValue of the default-value chunk alone); these wrap it
// into the MAXMATH value types. There is deliberately NO raw-chunk fallback for non-keyframer
// controllers: the corpus-wide 0x9008 inventory (design doc §10j-dix) established that no
// non-keyframer sub-controller carries a default-value chunk (0x2501/0x2503/0x2504/0x2505)
// anywhere, version 3 included — the historical fallback never fired, and a non-keyframer resolves
// to the default of its part (what the gap, when the caller asks for the gaps, says).
// The composite controllers that split a value into one float controller per component are
// evaluated through those: Position XYZ and Scale XYZ (references 0, 1, 2 are x, y, z) and Euler XYZ
// (three angles in radians, the axis order in chunk 0x1003). Any other controller that is not a
// keyframer is a gap: said by the caller that asked for the gaps, else warned once per class (the callers
// that hold a controller and no node: the gizmos).

static const NLMISC::CClassId CLASSID_POSITION_XYZ(0x118f7e02, 0xffee238a);
static const NLMISC::CClassId CLASSID_SCALE_XYZ(0x118f7c01, 0xfeee238b);
static const NLMISC::CClassId CLASSID_EULER_XYZ(0x00002012, 0x00000000);

// What a reading is asked for: the mode, and where its gaps go (NULL: the old once-per-class warning)
struct SReadCtx
{
	TKeyValue Mode;
	std::vector<STransformGap> *Gaps;
};

static STransformGap makeGap(STransformGap::TKind kind, CSceneClass *ctrl)
{
	STransformGap gap;
	gap.Kind = kind;
	if (ctrl)
	{
		gap.ClassId = ctrl->classDesc()->classId();
		gap.ClassName = ucstring(ctrl->classDesc()->displayName()).toUtf8();
	}
	return gap;
}

static void warnController(CSceneClass *ctrl, const char *what)
{
	static std::set<NLMISC::CClassId> s_Warned;
	const NLMISC::CClassId cid = ctrl->classDesc()->classId();
	if (s_Warned.insert(cid).second)
		fprintf(stderr, "WARNING: %s controller (0x%08x, 0x%08x) not supported; default used\n", what, cid.a(), cid.b());
}

// The value of a key controller in the mode: at the time of the file, at tick 0, or the skeleton's stored value (in a
// scene read at tick 0 the stored value, whatever the interval it holds over, as the skeleton export read it before it
// took the time of the file; elsewhere the value at the time the scene is read at, CScene::readTime)
static bool storedMode(const CControlKeyFramerBase *kf, TKeyValue mode)
{
	if (mode != KeyValueStored) return false;
	sint32 ticks = 0;
	std::string why;
	return kf->readTime(ticks, why) && ticks == 0;
}

static bool keyFloat(const CControlKeyFramerBase *kf, TKeyValue mode, float &v)
{
	if (mode == KeyValueAtTick0) return kf->floatValueAt(0, v);
	return storedMode(kf, mode) ? kf->floatStoredValue(v) : kf->floatValue(v);
}

static bool keyPos(const CControlKeyFramerBase *kf, TKeyValue mode, float v[3])
{
	if (mode == KeyValueAtTick0) return kf->posValueAt(0, v);
	return storedMode(kf, mode) ? kf->posStoredValue(v) : kf->posValue(v);
}

static bool keyRot(const CControlKeyFramerBase *kf, TKeyValue mode, float v[4])
{
	if (mode == KeyValueAtTick0) return kf->rotValueAt(0, v);
	return storedMode(kf, mode) ? kf->rotStoredValue(v) : kf->rotValue(v);
}

static bool keyScale(const CControlKeyFramerBase *kf, TKeyValue mode, float v[7])
{
	if (mode == KeyValueAtTick0) return kf->scaleValueAt(0, v);
	return storedMode(kf, mode) ? kf->scaleStoredValue(v) : kf->scaleValue(v);
}

// A controller that is read as nothing: its gap, or without a node to say it for the once-per-class warning
static void notRead(const SReadCtx &c, STransformGap::TKind kind, CSceneClass *ctrl, const char *what)
{
	if (c.Gaps)
		c.Gaps->push_back(makeGap(kind, ctrl));
	else
		warnController(ctrl, what);
}

// The component i (0, 1, 2) of an XYZ controller: the value of the key controller below it in the mode, else def
static float componentValue(CSceneClass *ctrl, uint i, float def, const SReadCtx &c, STransformGap::TKind part)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(ctrl);
	CSceneClass *sub = rm && i < rm->nbReferences() ? dynamic_cast<CSceneClass *>(rm->getReference(i)) : nullptr;
	if (!sub)
		return def;
	CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(sub);
	if (!kf)
	{
		if (c.Gaps)
		{
			STransformGap gap = makeGap(STransformGap::Component, ctrl);
			gap.Part = part;
			gap.Index = i;
			gap.ComponentClassId = sub->classDesc()->classId();
			gap.ComponentClassName = ucstring(sub->classDesc()->displayName()).toUtf8();
			c.Gaps->push_back(gap);
		}
		else
		{
			fprintf(stderr, "WARNING: controller (0x%08x, 0x%08x) under a component controller not supported; default "
			                "used\n",
			    sub->classDesc()->classId().a(), sub->classDesc()->classId().b());
		}
		return def;
	}
	float v = def;
	keyFloat(kf, c.Mode, v);
	return v;
}

static Point3M readPos(CSceneClass *ctrl, const SReadCtx &c)
{
	Point3M p = { 0.0f, 0.0f, 0.0f };
	if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
	{
		float v[3];
		if (keyPos(kf, c.Mode, v))
		{
			p.x = v[0];
			p.y = v[1];
			p.z = v[2];
		}
		else if (c.Gaps)
		{
			c.Gaps->push_back(makeGap(STransformGap::Position, ctrl));
		}
	}
	else if (ctrl && ctrl->classDesc()->classId() == CLASSID_POSITION_XYZ)
	{
		p.x = componentValue(ctrl, 0, 0.0f, c, STransformGap::Position);
		p.y = componentValue(ctrl, 1, 0.0f, c, STransformGap::Position);
		p.z = componentValue(ctrl, 2, 0.0f, c, STransformGap::Position);
	}
	else if (ctrl)
	{
		notRead(c, STransformGap::Position, ctrl, "position");
	}
	return p;
}

Matrix3M eulerMatrix(const SEulerRotation &euler)
{
	// The rotation axes of the first, second and third angle per axis order. The order is stored plus 100 (except order
	// 0) in newer files, where references 0, 1, 2 are the x, y and z angles and the six orders of three different axes
	// take their angles per axis; older files store the plain order with the references in angle order. The repeating
	// orders (XYX, YZY, ZXZ) use reference order in both.
	static const int s_Orders[9][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 2, 0 }, { 1, 0, 2 }, { 2, 0, 1 },
		{ 2, 1, 0 }, { 0, 1, 0 }, { 1, 2, 1 }, { 2, 0, 2 } };
	const bool perAxis = euler.Order >= 100;
	const sint32 order = euler.Order % 100;
	Matrix3M m = Matrix3M::identity();
	if (euler.Order < 0 || order > 8)
		return m;
	for (int i = 0; i < 3; ++i)
		m = rotateAxisM3(m, s_Orders[order][i], perAxis && order < 6 ? euler.Angles[s_Orders[order][i]] : euler.Angles[i]);
	return m;
}

Matrix3M prsMatrix(const SLocalPRS &prs, const Matrix3M &parentTM)
{
	if (prs.Euler.Read)
		return applyPRS(parentTM, prs.Pos, eulerMatrix(prs.Euler), prs.Scale);
	return applyPRS(parentTM, prs.Pos, prs.Rot, prs.Scale);
}

// read: the rotation is the value of a controller, not the identity of a gap or of a slot without controller
static QuatM readRot(CSceneClass *ctrl, const SReadCtx &c, bool &read, SEulerRotation *euler)
{
	QuatM q = { 0.0f, 0.0f, 0.0f, 1.0f };
	read = false;
	if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
	{
		float v[4];
		if (keyRot(kf, c.Mode, v))
		{
			q.x = v[0];
			q.y = v[1];
			q.z = v[2];
			q.w = v[3];
			read = true;
		}
		else if (c.Gaps)
		{
			c.Gaps->push_back(makeGap(STransformGap::Rotation, ctrl));
		}
	}
	else if (ctrl && ctrl->classDesc()->classId() == CLASSID_EULER_XYZ)
	{
		// The axis order as stored (see eulerMatrix)
		sint32 stored = 0;
		const CStorageContainer::TStorageObjectContainer &orphans = ctrl->orphanedChunks();
		for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
		{
			const CStorageRaw *raw = it->first == 0x1003 ? dynamic_cast<const CStorageRaw *>(it->second) : nullptr;
			if (raw && raw->Value.size() >= 4)
				memcpy(&stored, &raw->Value[0], 4);
		}
		if (stored < 0 || stored % 100 > 8)
		{
			if (c.Gaps)
			{
				STransformGap gap = makeGap(STransformGap::EulerOrder, ctrl);
				gap.AxisOrder = stored;
				c.Gaps->push_back(gap);
			}
			else
			{
				fprintf(stderr, "WARNING: Euler rotation controller with axis order %i not supported; no rotation used\n",
				    (int)stored);
			}
			return q;
		}
		SEulerRotation e;
		e.Read = true;
		e.Order = stored;
		e.Angles[0] = componentValue(ctrl, 0, 0.0f, c, STransformGap::Rotation);
		e.Angles[1] = componentValue(ctrl, 1, 0.0f, c, STransformGap::Rotation);
		e.Angles[2] = componentValue(ctrl, 2, 0.0f, c, STransformGap::Rotation);
		q = matrixToQuat(eulerMatrix(e));
		if (euler)
			*euler = e;
		read = true;
	}
	else if (ctrl)
	{
		notRead(c, STransformGap::Rotation, ctrl, "rotation");
	}
	return q;
}

static ScaleValueM readScale(CSceneClass *ctrl, const SReadCtx &c)
{
	ScaleValueM s;
	s.s.x = s.s.y = s.s.z = 1.0f;
	s.q.x = s.q.y = s.q.z = 0.0f;
	s.q.w = 1.0f;
	if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
	{
		float v[7];
		if (keyScale(kf, c.Mode, v))
		{
			s.s.x = v[0]; s.s.y = v[1]; s.s.z = v[2];
			s.q.x = v[3]; s.q.y = v[4]; s.q.z = v[5]; s.q.w = v[6];
		}
		else if (c.Gaps)
		{
			c.Gaps->push_back(makeGap(STransformGap::Scale, ctrl));
		}
	}
	else if (ctrl && ctrl->classDesc()->classId() == CLASSID_SCALE_XYZ)
	{
		// the scale axis stays the identity
		s.s.x = componentValue(ctrl, 0, 1.0f, c, STransformGap::Scale);
		s.s.y = componentValue(ctrl, 1, 1.0f, c, STransformGap::Scale);
		s.s.z = componentValue(ctrl, 2, 1.0f, c, STransformGap::Scale);
	}
	else if (ctrl)
	{
		notRead(c, STransformGap::Scale, ctrl, "scale");
	}
	return s;
}

Point3M posValueAtFileTime(CSceneClass *ctrl)
{
	SReadCtx c = { KeyValueAtFileTime, nullptr };
	return readPos(ctrl, c);
}

QuatM rotValueAtFileTime(CSceneClass *ctrl)
{
	SReadCtx c = { KeyValueAtFileTime, nullptr };
	bool read;
	return readRot(ctrl, c, read, nullptr);
}

ScaleValueM scaleValueAtFileTime(CSceneClass *ctrl)
{
	SReadCtx c = { KeyValueAtFileTime, nullptr };
	return readScale(ctrl, c);
}

Point3M posValue(CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps)
{
	SReadCtx c = { keyValue, &gaps };
	return readPos(ctrl, c);
}

QuatM rotValue(CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps)
{
	SReadCtx c = { keyValue, &gaps };
	bool read;
	return readRot(ctrl, c, read, nullptr);
}

ScaleValueM scaleValue(CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps)
{
	SReadCtx c = { keyValue, &gaps };
	return readScale(ctrl, c);
}

float floatValueAtFileTime(CSceneClass *ctrl, float def)
{
	float v = def;
	if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
	{
		float fv;
		if (kf->floatValue(fv)) v = fv;
	}
	return v;
}

bool readObjectOffset(INode *node, Point3M &pos, QuatM &rot, ScaleValueM &scale)
{
	pos.x = pos.y = pos.z = 0.0f;
	rot.x = rot.y = rot.z = 0.0f;
	rot.w = 1.0f;
	scale.s.x = scale.s.y = scale.s.z = 1.0f;
	scale.q.x = scale.q.y = scale.q.z = 0.0f;
	scale.q.w = 1.0f;
	// The typed CNodeImpl overlay decodes the offset chunks (0x096a/0x096b/0x096c) at parse —
	// one decode path, in the library (formerly a findRawChunk walk here).
	CNodeImpl *n = dynamic_cast<CNodeImpl *>(node);
	if (!n) return false;
	bool any = false;
	float p3[3], q4[4], s3[3];
	if (n->objectOffsetPos(p3)) { pos.x = p3[0]; pos.y = p3[1]; pos.z = p3[2]; any = true; }
	if (n->objectOffsetRot(q4)) { rot.x = q4[0]; rot.y = q4[1]; rot.z = q4[2]; rot.w = q4[3]; any = true; }
	if (n->objectOffsetScale(s3, q4))
	{
		scale.s.x = s3[0]; scale.s.y = s3[1]; scale.s.z = s3[2];
		scale.q.x = q4[0]; scale.q.y = q4[1]; scale.q.z = q4[2]; scale.q.w = q4[3];
		any = true;
	}
	return any;
}

// ---------------------------------------------------------------------------------------------
// The transform of a node.

// The axis a Look At controller turns toward its target, as a gap says it: "X axis", "flipped Z axis"
static std::string lookAtAxisName(const STransformGap &gap)
{
	static const char *const s_Names[] = { "X", "Y", "Z" };
	const char *axis = gap.AxisOrder >= 0 && gap.AxisOrder < 3 ? s_Names[gap.AxisOrder] : "?";
	return NLMISC::toString("%s%s axis", gap.Index ? "flipped " : "", axis);
}

std::string transformGapWhat(const STransformGap &gap)
{
	const unsigned a = gap.ClassId.a(), b = gap.ClassId.b();
	switch (gap.Kind)
	{
	case STransformGap::Transform:
		return NLMISC::toString("its transform controller %s (0x%08x, 0x%08x) is not read; no position, rotation or scale used",
		    gap.ClassName.c_str(), a, b);
	case STransformGap::Position:
		return NLMISC::toString("its position controller %s (0x%08x, 0x%08x) is not read; no position used", gap.ClassName.c_str(), a, b);
	case STransformGap::Rotation:
		return NLMISC::toString("its rotation controller %s (0x%08x, 0x%08x) is not read; no rotation used", gap.ClassName.c_str(), a, b);
	case STransformGap::Scale:
		return NLMISC::toString("its scale controller %s (0x%08x, 0x%08x) is not read; scale 1 used", gap.ClassName.c_str(), a, b);
	case STransformGap::Component: {
		const char *part = gap.Part == STransformGap::Position ? "position" : (gap.Part == STransformGap::Rotation ? "rotation" : "scale");
		const char *used = gap.Part == STransformGap::Scale ? "1" : "0";
		return NLMISC::toString("component %u of its %s controller %s (0x%08x, 0x%08x) is a %s (0x%08x, 0x%08x), which is not read; %s used",
		    (unsigned)gap.Index, part, gap.ClassName.c_str(), a, b, gap.ComponentClassName.c_str(), (unsigned)gap.ComponentClassId.a(),
		    (unsigned)gap.ComponentClassId.b(), used);
	}
	case STransformGap::EulerOrder:
		return NLMISC::toString("its rotation controller %s (0x%08x, 0x%08x) has the axis order %d, which is not read; no rotation used",
		    gap.ClassName.c_str(), a, b, (int)gap.AxisOrder);
	case STransformGap::LookAtRotation:
		return "its rotation follows the target of its Look At controller (the origin without one) and is not evaluated; no rotation used";
	case STransformGap::Footsteps:
		return "the transform of a biped's footsteps is not read; the node is placed at its COM";
	case STransformGap::LookAtTarget:
		if (!gap.ClassName.empty())
			return NLMISC::toString("the target of its Look At controller is a %s (0x%08x, 0x%08x), which is not a node; no rotation used",
			    gap.ClassName.c_str(), a, b);
		return "its Look At controller has no target node, so it turns toward the origin, and its father is not at the origin of the world "
		       "(whether the origin of the world or that of its father is not confirmed); no rotation used";
	case STransformGap::LookAtSettings:
		if (gap.AxisOrder < 0)
			return "the axis settings of its Look At controller are not stored as the reader knows them; no rotation used";
		return NLMISC::toString("its Look At controller has the axis setting %d, which is not read (0, 1 and 2 are: the X, Y and Z axis); no "
		                        "rotation used",
		    (int)gap.AxisOrder);
	case STransformGap::LookAtFlippedY:
		return "its Look At controller turns its flipped Y axis toward the target, which is not read (how its X and Z axes turn then is not "
		       "confirmed); no rotation used";
	case STransformGap::LookAtAxisRoll:
		return NLMISC::toString("its Look At controller turns its %s toward the target and has a roll or a scale, which are not read with that "
		                        "axis (whether they come before or after the axis is turned is not confirmed); no rotation used",
		    lookAtAxisName(gap).c_str());
	case STransformGap::LookAtAxisVertical:
		return NLMISC::toString("its Look At controller turns its %s toward the target, which is straight above or below the node (how the "
		                        "node is turned about that axis then is not confirmed); no rotation used",
		    lookAtAxisName(gap).c_str());
	case STransformGap::LookAtUpNode:
		if (gap.Target.empty())
			return "its Look At controller takes its target as the up node and has no target (what up axis it takes then is not confirmed); no "
			       "rotation used";
		return "its Look At controller takes its target '" + gap.Target
		    + "' as the up node, and the target is turned or scaled (whether the up axis then follows the target is not confirmed); no rotation "
		      "used";
	case STransformGap::LookAtCycle:
		return "the target '" + gap.Target + "' of its Look At controller is placed through the node itself; no rotation used";
	case STransformGap::LookAtDirection:
		if (gap.Target.empty())
			return "its Look At controller has no target node, so it turns toward the origin, and the node is at the origin, so it gives no "
			       "direction; no rotation used";
		return "the target '" + gap.Target + "' of its Look At controller is where the node is, so it gives no direction; no rotation used";
	case STransformGap::LookAtRoll:
		return NLMISC::toString("the roll controller %s (0x%08x, 0x%08x) of its Look At controller is not read; roll 0 used", gap.ClassName.c_str(), a, b);
	case STransformGap::LookAtTargetBiped:
		return "the target '" + gap.Target
		    + "' of its Look At controller is a part of the biped that the skeleton walk places after this node, so its place is not known when the "
		      "node is read; no rotation used. Give the node a target the walk places before it: a node linked under the node's own father, or under "
		      "a node above it";
	case STransformGap::LookAtTargetLater:
		return "neither the target '" + gap.Target
		    + "' of its Look At controller nor its father is placed when the skeleton walk reads this node (the walk reaches them after it); no "
		      "rotation used. Link the target under the node's own father, or under a node above it, which the walk places first";
	}
	return std::string();
}

std::string transformGapText(const STransformGap &gap)
{
	return "node '" + gap.Node + "': " + transformGapWhat(gap);
}

void sayTransformGaps(const std::vector<STransformGap> &gaps, ITransformGapSink *sink)
{
	static std::set<std::string> s_Said;
	for (size_t i = 0; i < gaps.size(); ++i)
	{
		if (sink)
		{
			sink->transformGap(gaps[i]);
			continue;
		}
		const std::string text = transformGapText(gaps[i]);
		if (s_Said.insert(text).second)
			fprintf(stderr, "WARNING: %s\n", text.c_str());
	}
}

// Whether lookAtMatrix evaluates the axis settings of a Look At controller with its roll and its scale; why not, as the kind of
// the gap. The probe P_lookat asked for the axes X, Y and Z, and the flipped X and Z, without a roll and a scale, and for the
// roll and the scale with the axis Z not flipped only.
static bool lookAtEvaluates(uint32 axis, bool flip, float roll, const ScaleValueM &scale, STransformGap::TKind &why)
{
	if (axis > 2)
	{
		why = STransformGap::LookAtSettings;
		return false;
	}
	if (axis == 1 && flip)
	{
		why = STransformGap::LookAtFlippedY;
		return false;
	}
	const bool scaled = scale.s.x != 1.0f || scale.s.y != 1.0f || scale.s.z != 1.0f;
	if ((axis != 2 || flip) && (roll != 0.0f || scaled))
	{
		why = STransformGap::LookAtAxisRoll;
		return false;
	}
	return true;
}

static void readLocalPRS(INode *node, TKeyValue keyValue, SLocalPRS &prs, std::vector<STransformGap> &gaps)
{
	prs = SLocalPRS();
	prs.Pos.x = prs.Pos.y = prs.Pos.z = 0.0f;
	prs.Rot.x = prs.Rot.y = prs.Rot.z = 0.0f;
	prs.Rot.w = 1.0f;
	prs.Scale.s.x = prs.Scale.s.y = prs.Scale.s.z = 1.0f;
	prs.Scale.q.x = prs.Scale.q.y = prs.Scale.q.z = 0.0f;
	prs.Scale.q.w = 1.0f;
	if (!node)
		return;

	const size_t first = gaps.size();
	SReadCtx c = { keyValue, &gaps };
	CReferenceMaker *tm = dynamic_cast<CReferenceMaker *>(node->getReference(0));
	if (CControlPRS *ctrl = dynamic_cast<CControlPRS *>(tm))
	{
		prs.Pos = readPos(dynamic_cast<CSceneClass *>(ctrl->positionController()), c);
		prs.Rot = readRot(dynamic_cast<CSceneClass *>(ctrl->rotationController()), c, prs.RotRead, &prs.Euler);
		prs.Scale = readScale(dynamic_cast<CSceneClass *>(ctrl->scaleController()), c);
	}
	else if (CControlLookAt *la = dynamic_cast<CControlLookAt *>(tm))
	{
		// Look At (target cameras, lights and tape measures): the position of its reference 1, the roll of its reference 2
		// and the scale of its reference 3; the rotation turns toward the target node of its reference 0, which the
		// callers that place the node and its target evaluate (lookAtMatrix)
		prs.LookAt = true;
		prs.Pos = readPos(dynamic_cast<CSceneClass *>(la->positionController()), c);
		prs.Scale = readScale(dynamic_cast<CSceneClass *>(la->scaleController()), c);
		CSceneClass *roll = dynamic_cast<CSceneClass *>(la->rollController());
		if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(roll))
		{
			float v = 0.0f;
			if (keyFloat(kf, keyValue, v))
				prs.Roll = v;
			else
				gaps.push_back(makeGap(STransformGap::LookAtRoll, roll));
		}
		else if (roll)
		{
			gaps.push_back(makeGap(STransformGap::LookAtRoll, roll));
		}
		bool understood = false;
		if (!la->axisSettings(prs.LookAtAxis, prs.LookAtFlip, prs.LookAtUpNode))
		{
			STransformGap gap = makeGap(STransformGap::LookAtSettings, la);
			gap.AxisOrder = -1;
			gaps.push_back(gap);
		}
		else
		{
			STransformGap gap = makeGap(STransformGap::LookAtSettings, la);
			gap.AxisOrder = (sint32)prs.LookAtAxis;
			gap.Index = prs.LookAtFlip ? 1 : 0;
			// (the target as the up node is evaluated by the callers, which place the target)
			if (!lookAtEvaluates(prs.LookAtAxis, prs.LookAtFlip, prs.Roll, prs.Scale, gap.Kind))
				gaps.push_back(gap);
			else
				understood = true;
		}
		// a node to look at, or none (the callers turn the node toward the origin then)
		prs.Target = dynamic_cast<INode *>(la->targetNode());
		CSceneClass *notNode = prs.Target ? nullptr : dynamic_cast<CSceneClass *>(la->targetNode());
		if (notNode)
			gaps.push_back(makeGap(STransformGap::LookAtTarget, notNode));
		prs.LookAtRead = understood && !notNode;
	}
	else if (CSceneClass *tmsc = dynamic_cast<CSceneClass *>(tm))
	{
		gaps.push_back(makeGap(STransformGap::Transform, tmsc));
	}

	const std::string name = ucstring(node->userName()).toUtf8();
	for (size_t i = first; i < gaps.size(); ++i)
		gaps[i].Node = name;
}

void localPRS(INode *node, TKeyValue keyValue, SLocalPRS &prs, std::vector<STransformGap> &gaps)
{
	try
	{
		readLocalPRS(node, keyValue, prs, gaps);
	}
	catch (EValueAtTime &e)
	{
		// a value of the node's transform that the file does not give at the time: the error names the node
		e.setNode(ucstring(node->userName()).toUtf8());
		throw;
	}
}

static QuatM unitRotation()
{
	QuatM q = { 0.0f, 0.0f, 0.0f, 1.0f };
	return q;
}

bool lookAtMatrix(const Point3M &eye, const Point3M &target, uint32 axis, bool flip, float roll, const ScaleValueM &scale, Matrix3M &out,
    STransformGap::TKind &why)
{
	if (!lookAtEvaluates(axis, flip, roll, scale, why))
		return false;
	// The Z axis points from the target to the eye. The length is taken and divided by in double, as the program's
	// arithmetic keeps it before it stores a float: in float the test scene's tilted light gets 0x3f3504f4 where the
	// program has 0x3f3504f3.
	const float d[3] = { eye.x - target.x, eye.y - target.y, eye.z - target.z };
	const double len = sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]);
	if (len == 0.0)
	{
		why = STransformGap::LookAtDirection;
		return false;
	}
	Point3M z;
	z.x = (float)(d[0] / len);
	z.y = (float)(d[1] / len);
	z.z = (float)(d[2] / len);
	// For a flipped axis the axes are made from the look turned around (Z from the eye toward the target): the rows of the
	// probe P_lookat's flipped nodes are those of the unflipped ones with X and Z negated, and the signs of their zeros are
	// those of axes made so, not of negated rows
	if (flip)
	{
		z.x = -z.x;
		z.y = -z.y;
		z.z = -z.z;
	}
	// The X axis is level: the world's Z axis crossed with the Z axis (written out, so that the signs of the zeros are the
	// program's: its target camera has X = (1, 0, -0)). Looking straight up or down, the program gives the world's X axis
	// (the test scene's two target lights above their targets, the probe P_lookat's nodes straight above and below their
	// targets); 1.1e-5 of the length off the vertical, it still gives the level axis of the tilt, so only a level axis of
	// length 0 is taken as vertical (the probe reaches no closer).
	const float upX = 0.0f, upY = 0.0f, upZ = 1.0f;
	const float c[3] = { upY * z.z - upZ * z.y, upZ * z.x - upX * z.z, upX * z.y - upY * z.x };
	const double clen = sqrt((double)c[0] * c[0] + (double)c[1] * c[1] + (double)c[2] * c[2]);
	Point3M x;
	if (clen == 0.0)
	{
		// the probe looked straight up and down with the axis Z, not flipped, only
		if (axis != 2 || flip)
		{
			why = STransformGap::LookAtAxisVertical;
			return false;
		}
		x.x = 1.0f;
		x.y = 0.0f;
		x.z = 0.0f;
	}
	else
	{
		x.x = (float)(c[0] / clen);
		x.y = (float)(c[1] / clen);
		x.z = (float)(c[2] / clen);
	}
	// Y = Z crossed with X, its length taken and divided by in double as for X: so the probe P_lookat's Y rows are the
	// program's bit for bit, where the cross product alone is a float step off in 7 of its 13 unrolled nodes
	const float yc[3] = { z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x };
	const double ylen = sqrt((double)yc[0] * yc[0] + (double)yc[1] * yc[1] + (double)yc[2] * yc[2]);
	Point3M y;
	y.x = (float)(yc[0] / ylen);
	y.y = (float)(yc[1] / ylen);
	y.z = (float)(yc[2] / ylen);
	// The axis setting names the axis of the node that these axes' Z stands for: the rows of the node are (X, Y, Z) for the
	// axis Z, (Z, Y, -X) for the axis X and (X, Z, -Y) for the axis Y, so that the negative side of the axis looks at the
	// target (its positive side when flipped), bit for bit with the probe P_lookat's nodes of each setting
	Point3M rows[3] = { x, y, z };
	if (axis != 2)
	{
		const Point3M minus = { -rows[axis].x, -rows[axis].y, -rows[axis].z };
		rows[axis] = z;
		rows[2] = minus;
	}
	Matrix3M m = Matrix3M::identity();
	for (int i = 0; i < 3; ++i)
	{
		m.m[i][0] = rows[i].x;
		m.m[i][1] = rows[i].y;
		m.m[i][2] = rows[i].z;
	}
	// the roll turns the node about its own Z axis (a rotation of its local frame: the roll before the look), X toward Y for a
	// positive roll; the scale of the node comes first, as in a Position/Rotation/Scale controller: S * Rz * R, as the probe
	// P_lookat's rolled and scaled nodes have it (Rz * S * R is 0.008 off on the one both rolled and scaled). A scale
	// whose axis system is turned (a Look At made under a turned father has one) is applied as a Position/Rotation/Scale
	// controller applies it (MAXMATH::applyScale)
	if (roll != 0.0f)
		m = rotateAxisM3(Matrix3M::identity(), 2, roll) * m;
	const bool scaled = scale.s.x != 1.0f || scale.s.y != 1.0f || scale.s.z != 1.0f;
	if (scaled && scaleAxisApplied(scale))
		m = composeWithTurnedScaleAxis(m, scale);
	else if (scaled)
		m = stretchM3(scale) * m;
	m.m[3][0] = eye.x;
	m.m[3][1] = eye.y;
	m.m[3][2] = eye.z;
	out = m;
	return true;
}

bool lookAtUpNodeUnturned(const Matrix3M &targetTM)
{
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			if (targetTM.m[i][j] != (i == j ? 1.0f : 0.0f))
				return false;
	return true;
}

Matrix3M getNodeTM(INode *node, SNodeTMCache &cache)
{
	if (!node || node == cache.SceneRoot) return Matrix3M::identity();
	if (!dynamic_cast<CNodeImpl *>(node)) return Matrix3M::identity(); // scene root / unknown node class
	std::map<INode *, Matrix3M>::iterator it = cache.TM.find(node);
	if (it != cache.TM.end()) return it->second;
	if (cache.Placing.count(node))
	{
		// the target of a Look At node being placed is placed through that node: the Look At node says it
		cache.CameBack.insert(node);
		return Matrix3M::identity();
	}

	SLocalPRS prs;
	std::vector<STransformGap> gaps;
	localPRS(node, cache.KeyValue, prs, gaps);
	Matrix3M world;
	bool markedWithoutScale = false;
	if (prs.LookAt && prs.LookAtRead)
	{
		// The Look At controller makes the whole matrix of its node: its position in the frame of the father is the eye,
		// the target node's place the point it looks at
		const Matrix3M parentTM = getNodeTM(node->parent(), cache);
		const Point3M eye = transformPoint(prs.Pos, parentTM);
		STransformGap gap;
		gap.Node = ucstring(node->userName()).toUtf8();
		Point3M at;
		at.x = at.y = at.z = 0.0f;
		bool aimed = true;
		if (prs.Target)
		{
			gap.Target = ucstring(prs.Target->userName()).toUtf8();
			cache.Placing.insert(node);
			Matrix3M targetTM;
			try
			{
				targetTM = getNodeTM(prs.Target, cache);
			}
			catch (const EValueAtTime &)
			{
				// (the target has no place at the time: the cache stays as it was for the next placement)
				cache.Placing.erase(node);
				cache.CameBack.erase(node);
				throw;
			}
			cache.Placing.erase(node);
			if (cache.CameBack.erase(node))
			{
				gap.Kind = STransformGap::LookAtCycle;
				gaps.push_back(gap);
				aimed = false;
			}
			else if (prs.LookAtUpNode && !lookAtUpNodeUnturned(targetTM))
			{
				gap.Kind = STransformGap::LookAtUpNode;
				gaps.push_back(gap);
				aimed = false;
			}
			at.x = targetTM.m[3][0];
			at.y = targetTM.m[3][1];
			at.z = targetTM.m[3][2];
		}
		else if (prs.LookAtUpNode)
		{
			gap.Kind = STransformGap::LookAtUpNode;
			gaps.push_back(gap);
			aimed = false;
		}
		else if (parentTM.m[3][0] != 0.0f || parentTM.m[3][1] != 0.0f || parentTM.m[3][2] != 0.0f)
		{
			// Without a target the node turns toward the origin (the probe P_lookat's nodes without a target, which have no
			// father): the origin of the world and that of the father are the same point only for a father at the former
			gap.Kind = STransformGap::LookAtTarget;
			gaps.push_back(gap);
			aimed = false;
		}
		bool placed = false;
		if (aimed)
		{
			placed = lookAtMatrix(eye, at, prs.LookAtAxis, prs.LookAtFlip, prs.Roll, prs.Scale, world, gap.Kind);
			if (!placed)
			{
				gap.AxisOrder = (sint32)prs.LookAtAxis;
				gap.Index = prs.LookAtFlip ? 1 : 0;
				gaps.push_back(gap);
			}
		}
		if (!placed)
			world = applyPRS(parentTM, prs.Pos, unitRotation(), prs.Scale); // by its position and its scale, as below
		if (!gaps.empty())
		{
			sayTransformGaps(gaps, cache.Sink);
			cache.Gaps[node] = gaps;
		}
	}
	else
	{
		if (prs.LookAt)
		{
			// a Look At node whose rotation is not evaluated is placed by its position and the scale of its scale controller,
			// as the skeleton walk places it: its rotation is left out
			prs.Rot = unitRotation();
		}
		if (!gaps.empty())
		{
			sayTransformGaps(gaps, cache.Sink);
			cache.Gaps[node] = gaps;
		}
		world = prsMatrix(prs, getNodeTM(node->parent(), cache));
		markedWithoutScale = withoutScale(prs, nodeTMWithoutScale(node->parent(), cache));
	}
	// a node placed while a placement came back to a Look At node being placed is not kept: it was placed with that node
	// at the identity
	if (cache.CameBack.empty())
	{
		cache.TM[node] = world;
		if (markedWithoutScale)
			cache.WithoutScale.insert(node);
	}
	return world;
}

bool withoutScale(const SLocalPRS &prs, bool fatherWithoutScale)
{
	return fatherWithoutScale && !prs.LookAt && prs.Euler.Read && prs.Scale.s.x == 1.0f && prs.Scale.s.y == 1.0f
	    && prs.Scale.s.z == 1.0f;
}

bool nodeTMWithoutScale(INode *node, SNodeTMCache &cache)
{
	if (!node || node == cache.SceneRoot || !dynamic_cast<CNodeImpl *>(node))
		return true; // the identity
	getNodeTM(node, cache);
	return cache.WithoutScale.count(node) != 0;
}

Matrix3M inverseNodeTM(INode *node, SNodeTMCache &cache)
{
	const Matrix3M tm = getNodeTM(node, cache);
	return inverseM3(tm, nodeTMWithoutScale(node, cache));
}

Matrix3M getLocalMatrix(INode &node, SNodeTMCache &cache)
{
	Matrix3M nodeTM = getNodeTM(&node, cache);
	return nodeTM * inverseNodeTM(node.parent(), cache);
}

void decompMatrix(NLMISC::CVector &nelScale, NLMISC::CQuat &nelRot, NLMISC::CVector &nelPos,
                  const Matrix3M &maxMatrix)
{
	AffinePartsM parts;
	decompAffine(maxMatrix, parts);
	nelPos.set(parts.t.x, parts.t.y, parts.t.z);
	nelRot.set(parts.q.x, parts.q.y, parts.q.z, -parts.q.w);
	Matrix3M srtm = quatToMatrix3(parts.u);
	Matrix3M stm = Matrix3M::identity();
	stm.m[0][0] = parts.k.x;
	stm.m[1][1] = parts.k.y;
	stm.m[2][2] = parts.k.z;
	Matrix3M smat = inverseM3(srtm) * stm * srtm;
	nelScale.set(parts.f * smat.m[0][0], parts.f * smat.m[1][1], parts.f * smat.m[2][2]);
}

void convertMatrix(NLMISC::CMatrix &nelMatrix, const Matrix3M &maxMatrix)
{
	// Exactly CExportNel::convertMatrix: identity() then setRot(I,J,K) then setPos(P), so the
	// CMatrix carries the same state bits the serializers rely on.
	NLMISC::CVector I(maxMatrix.m[0][0], maxMatrix.m[0][1], maxMatrix.m[0][2]);
	NLMISC::CVector J(maxMatrix.m[1][0], maxMatrix.m[1][1], maxMatrix.m[1][2]);
	NLMISC::CVector K(maxMatrix.m[2][0], maxMatrix.m[2][1], maxMatrix.m[2][2]);
	NLMISC::CVector P(maxMatrix.m[3][0], maxMatrix.m[3][1], maxMatrix.m[3][2]);
	nelMatrix.identity();
	nelMatrix.setRot(I, J, K);
	nelMatrix.setPos(P);
}

NLMISC::CVector pluginTransformPoint(const NLMISC::CMatrix &m, const NLMISC::CVector &v)
{
	// CMatrix::mulPoint: ret.x = a11*v.x + a12*v.y + a13*v.z, then ret.x += a14 when the matrix has a translation
	// (setPos keeps the flag only for a translation that is not zero); in the 32-bit build the products of floats are
	// exact and the sums double, the assignment rounds
	const NLMISC::CVector i = m.getI(), j = m.getJ(), k = m.getK(), p = m.getPos();
	NLMISC::CVector r;
	r.x = (float)((double)i.x * v.x + (double)j.x * v.y + (double)k.x * v.z);
	r.y = (float)((double)i.y * v.x + (double)j.y * v.y + (double)k.y * v.z);
	r.z = (float)((double)i.z * v.x + (double)j.z * v.y + (double)k.z * v.z);
	if (p.x != 0.f || p.y != 0.f || p.z != 0.f)
	{
		r.x = (float)((double)r.x + p.x);
		r.y = (float)((double)r.y + p.y);
		r.z = (float)((double)r.z + p.z);
	}
	return r;
}

void pluginInverse33(const NLMISC::CMatrix &m, SPluginInverse33 &inv)
{
	// CMatrix::slowInvert33: the cofactors (each a difference of two products, rounded once when stored), the
	// determinant and its reciprocal in double, each entry the cofactor times it, rounded
	const NLMISC::CVector i = m.getI(), j = m.getJ(), k = m.getK();
	const float invi[3] = { (float)((double)j.y * k.z - (double)k.y * j.z), (float)((double)j.z * k.x - (double)k.z * j.x),
		(float)((double)j.x * k.y - (double)k.x * j.y) };
	const float invj[3] = { (float)((double)k.y * i.z - (double)i.y * k.z), (float)((double)k.z * i.x - (double)i.z * k.x),
		(float)((double)k.x * i.y - (double)i.x * k.y) };
	const float invk[3] = { (float)((double)i.y * j.z - (double)j.y * i.z), (float)((double)i.z * j.x - (double)j.z * i.x),
		(float)((double)i.x * j.y - (double)j.x * i.y) };
	double s = (double)invi[0] * i.x + (double)invj[0] * j.x + (double)invk[0] * k.x;
	s = 1.0 / s;
	for (uint c = 0; c < 3; ++c)
	{
		inv.a[0][c] = (float)(invi[c] * s);
		inv.a[1][c] = (float)(invj[c] * s);
		inv.a[2][c] = (float)(invk[c] * s);
	}
}

NLMISC::CVector pluginTransformNormal(const SPluginInverse33 &inv, const float n[3])
{
	// CPlane * CMatrix: ret.a = p.a*m.a11 + p.b*m.a21 + p.c*m.a31 + p.d*m.a41 with p.d and m.a41 zero, in double and
	// rounded once; CVector::normalize: the sum of the squares rounded to float, its square root, the reciprocal of that
	// rounded to float, each coordinate times it
	NLMISC::CVector r;
	r.x = (float)((double)n[0] * inv.a[0][0] + (double)n[1] * inv.a[1][0] + (double)n[2] * inv.a[2][0] + 0.0);
	r.y = (float)((double)n[0] * inv.a[0][1] + (double)n[1] * inv.a[1][1] + (double)n[2] * inv.a[2][1] + 0.0);
	r.z = (float)((double)n[0] * inv.a[0][2] + (double)n[1] * inv.a[1][2] + (double)n[2] * inv.a[2][2] + 0.0);
	const float len = sqrtf((float)((double)r.x * r.x + (double)r.y * r.y + (double)r.z * r.z));
	if (len != 0.f)
	{
		const float f = (float)(1.0 / (double)len);
		r.x = (float)((double)r.x * f);
		r.y = (float)((double)r.y * f);
		r.z = (float)((double)r.z * f);
	}
	return r;
}

SPluginMatrix::SPluginMatrix()
    : State(0)
    , Scale33(1.f)
{
	for (uint r = 0; r < 3; ++r)
		for (uint c = 0; c < 4; ++c)
			a[r][c] = (r == c) ? 1.f : 0.f;
}

void SPluginMatrix::setRot(const NLMISC::CVector &i, const NLMISC::CVector &j, const NLMISC::CVector &k)
{
	State |= Rot | ScaleAny;
	a[0][0] = i.x;
	a[0][1] = j.x;
	a[0][2] = k.x;
	a[1][0] = i.y;
	a[1][1] = j.y;
	a[1][2] = k.y;
	a[2][0] = i.z;
	a[2][1] = j.z;
	a[2][2] = k.z;
	Scale33 = 1.f;
}

void SPluginMatrix::setRot(const NLMISC::CQuat &q)
{
	State &= ~(Rot | ScaleAny | ScaleUni);
	Scale33 = 1.f;
	if (q.isIdentity())
	{
		for (uint r = 0; r < 3; ++r)
			for (uint c = 0; c < 3; ++c)
				a[r][c] = (r == c) ? 1.f : 0.f;
		return;
	}
	State |= Rot;
	// each coefficient a float variable of the class's code; the diagonal one expression
	const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
	const float xx = q.x * x2, xy = q.x * y2, xz = q.x * z2;
	const float yy = q.y * y2, yz = q.y * z2, zz = q.z * z2;
	const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
	a[0][0] = (float)(1.0 - ((double)yy + zz));
	a[0][1] = xy - wz;
	a[0][2] = xz + wy;
	a[1][0] = xy + wz;
	a[1][1] = (float)(1.0 - ((double)xx + zz));
	a[1][2] = yz - wx;
	a[2][0] = xz - wy;
	a[2][1] = yz + wx;
	a[2][2] = (float)(1.0 - ((double)xx + yy));
}

void SPluginMatrix::scale(const NLMISC::CVector &v)
{
	if (v == NLMISC::CVector(1, 1, 1))
		return;
	if (!(State & ScaleAny) && v.x == v.y && v.x == v.z)
	{
		// CMatrix::scale(float)
		const float f = v.x;
		if (f == 1.f)
			return;
		State |= ScaleUni;
		Scale33 *= f;
		for (uint r = 0; r < 3; ++r)
			for (uint c = 0; c < 3; ++c)
				a[r][c] *= f;
		return;
	}
	State |= ScaleAny;
	for (uint r = 0; r < 3; ++r)
	{
		a[r][0] *= v.x;
		a[r][1] *= v.y;
		a[r][2] *= v.z;
	}
}

void SPluginMatrix::setPos(const NLMISC::CVector &v)
{
	a[0][3] = v.x;
	a[1][3] = v.y;
	a[2][3] = v.z;
	if (v.x != 0 || v.y != 0 || v.z != 0)
		State |= Trans;
	else
		State &= ~Trans;
}

NLMISC::CMatrix SPluginMatrix::toMatrix() const
{
	NLMISC::CMatrix m;
	m.identity();
	m.setRot(getI(), getJ(), getK());
	m.setPos(getPos());
	return m;
}

SPluginMatrix pluginMatrix(const Matrix3M &maxMatrix)
{
	SPluginMatrix m;
	m.setRot(NLMISC::CVector(maxMatrix.m[0][0], maxMatrix.m[0][1], maxMatrix.m[0][2]),
	    NLMISC::CVector(maxMatrix.m[1][0], maxMatrix.m[1][1], maxMatrix.m[1][2]),
	    NLMISC::CVector(maxMatrix.m[2][0], maxMatrix.m[2][1], maxMatrix.m[2][2]));
	m.setPos(NLMISC::CVector(maxMatrix.m[3][0], maxMatrix.m[3][1], maxMatrix.m[3][2]));
	return m;
}

SPluginMatrix pluginComposeMatrix(const NLMISC::CVector &scale, const NLMISC::CQuat &rot, const NLMISC::CVector &pos)
{
	SPluginMatrix scaleTM, rotTM, posTM;
	scaleTM.scale(scale);
	rotTM.setRot(rot);
	posTM.setPos(pos);
	return pluginMul(pluginMul(posTM, rotTM), scaleTM);
}

SPluginMatrix pluginMul(const SPluginMatrix &m1, const SPluginMatrix &m2)
{
	SPluginMatrix r;
	r.State = m1.State | m2.State;
	const bool m1Identity = !m1.hasRot();
	const bool m2Identity = !m2.hasRot();
	const bool m1ScaleOnly = !(m1.State & SPluginMatrix::Rot);
	const bool m2ScaleOnly = !(m2.State & SPluginMatrix::Rot);
	if (!m1Identity && !m2Identity && !m1ScaleOnly && !m2ScaleOnly)
	{
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = (float)((double)m1.a[i][0] * m2.a[0][j] + (double)m1.a[i][1] * m2.a[1][j] + (double)m1.a[i][2] * m2.a[2][j]);
	}
	else if (m1Identity || m2Identity)
	{
		// the entries of the identity, or a copy of the other
		const SPluginMatrix &c = m2Identity ? m1 : m2;
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = c.a[i][j];
	}
	else if (m1ScaleOnly && m2ScaleOnly)
	{
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = (i == j) ? m1.a[i][i] * m2.a[i][i] : 0.f;
	}
	else if (m1ScaleOnly)
	{
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = m1.a[i][i] * m2.a[i][j];
	}
	else
	{
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = m1.a[i][j] * m2.a[j][j];
	}
	if ((r.State & SPluginMatrix::ScaleUni) && !(r.State & SPluginMatrix::ScaleAny))
		r.Scale33 = m1.Scale33 * m2.Scale33;
	else
		r.Scale33 = 1.f;
	if (r.State & SPluginMatrix::Trans)
	{
		for (uint i = 0; i < 3; ++i)
		{
			if (m1Identity)
				r.a[i][3] = m2.a[i][3];
			else if (m1ScaleOnly)
				r.a[i][3] = m1.a[i][i] * m2.a[i][3];
			else
				r.a[i][3] = (float)((double)m1.a[i][0] * m2.a[0][3] + (double)m1.a[i][1] * m2.a[1][3] + (double)m1.a[i][2] * m2.a[2][3]);
			if (m1.State & SPluginMatrix::Trans)
				r.a[i][3] = r.a[i][3] + m1.a[i][3];
		}
	}
	return r;
}

SPluginMatrix pluginInverted(const SPluginMatrix &m)
{
	SPluginMatrix r;
	if (m.State & SPluginMatrix::ScaleAny)
	{
		// CMatrix::slowInvert33: the cofactors rounded once each, the determinant and its reciprocal in double
		const NLMISC::CVector i = m.getI(), j = m.getJ(), k = m.getK();
		const float invi[3] = { (float)((double)j.y * k.z - (double)k.y * j.z), (float)((double)j.z * k.x - (double)k.z * j.x),
			(float)((double)j.x * k.y - (double)k.x * j.y) };
		const float invj[3] = { (float)((double)k.y * i.z - (double)i.y * k.z), (float)((double)k.z * i.x - (double)i.z * k.x),
			(float)((double)k.x * i.y - (double)i.x * k.y) };
		const float invk[3] = { (float)((double)i.y * j.z - (double)j.y * i.z), (float)((double)i.z * j.x - (double)j.z * i.x),
			(float)((double)i.x * j.y - (double)j.x * i.y) };
		double s = (double)invi[0] * i.x + (double)invj[0] * j.x + (double)invk[0] * k.x;
		if (s == 0)
			return SPluginMatrix();
		s = 1.0 / s;
		for (uint c = 0; c < 3; ++c)
		{
			r.a[0][c] = (float)(invi[c] * s);
			r.a[1][c] = (float)(invj[c] * s);
			r.a[2][c] = (float)(invk[c] * s);
		}
	}
	else if (m.State & SPluginMatrix::ScaleUni)
	{
		// CMatrix::fastInvert33 of a uniform scale: the transpose divided by the square of the scale, in double
		if (m.Scale33 == 0.f)
			return SPluginMatrix();
		const double big = 1.0 / m.Scale33;
		r.Scale33 = (float)big;
		const double s = big * big;
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = (float)(m.a[j][i] * s);
	}
	else
	{
		r.Scale33 = 1.f;
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = m.a[j][i];
	}
	for (uint i = 0; i < 3; ++i)
	{
		if (m.State & SPluginMatrix::Trans)
			r.a[i][3] = (float)((double)r.a[i][0] * -m.a[0][3] + (double)r.a[i][1] * -m.a[1][3] + (double)r.a[i][2] * -m.a[2][3]);
		else
			r.a[i][3] = 0.f;
	}
	r.State = m.State;
	return r;
}

void pluginRows33(const SPluginMatrix &m, SPluginInverse33 &rows)
{
	for (uint i = 0; i < 3; ++i)
		for (uint j = 0; j < 3; ++j)
			rows.a[i][j] = m.a[i][j];
}

NLMISC::CVector pluginTransformVector(const SPluginMatrix &m, const NLMISC::CVector &v)
{
	if (!m.hasRot())
		return v;
	NLMISC::CVector r;
	r.x = (float)((double)m.a[0][0] * v.x + (double)m.a[0][1] * v.y + (double)m.a[0][2] * v.z);
	r.y = (float)((double)m.a[1][0] * v.x + (double)m.a[1][1] * v.y + (double)m.a[1][2] * v.z);
	r.z = (float)((double)m.a[2][0] * v.x + (double)m.a[2][1] * v.y + (double)m.a[2][2] * v.z);
	return r;
}

NLMISC::CVector pluginTransformPoint(const SPluginMatrix &m, const NLMISC::CVector &v)
{
	NLMISC::CVector r = pluginTransformVector(m, v);
	if (m.hasTrans())
	{
		r.x = r.x + m.a[0][3];
		r.y = r.y + m.a[1][3];
		r.z = r.z + m.a[2][3];
	}
	return r;
}

SPluginMatrix pluginWithoutPos(const SPluginMatrix &m)
{
	SPluginMatrix r = m;
	r.setPos(NLMISC::CVector::Null);
	return r;
}

SPluginMatrix pluginTransposed33(const SPluginMatrix &m)
{
	// CMatrix::transpose: the 3x3 swapped when the state has it; nothing else moves without a translation
	nlassert(!m.hasTrans());
	SPluginMatrix r = m;
	if (m.hasRot())
		for (uint i = 0; i < 3; ++i)
			for (uint j = 0; j < 3; ++j)
				r.a[i][j] = m.a[j][i];
	return r;
}

NLMISC::CVector pluginCross(const NLMISC::CVector &a, const NLMISC::CVector &b)
{
	return NLMISC::CVector((float)((double)a.y * b.z - (double)a.z * b.y), (float)((double)a.z * b.x - (double)a.x * b.z),
	    (float)((double)a.x * b.y - (double)a.y * b.x));
}

float pluginNorm(const NLMISC::CVector &v)
{
	return sqrtf((float)((double)v.x * v.x + (double)v.y * v.y + (double)v.z * v.z));
}

NLMISC::CVector pluginNormed(const NLMISC::CVector &v)
{
	const float n = pluginNorm(v);
	if (n == 0.f)
		return v;
	const float f = (float)(1.0 / (double)n);
	return NLMISC::CVector(v.x * f, v.y * f, v.z * f);
}

// CExportNel::getZRot (nel_mesh_lib/export_collision.cpp): the signed angle in [0, 2pi) from
// global X to the (Z-flattened, normalized) I axis.
static float getZRot(const NLMISC::CVector &i)
{
	NLMISC::CVector n = i;
	n.z = 0;
	n.normalize();
	float cosa = n * NLMISC::CVector::I;
	float sina = (NLMISC::CVector::I ^ n) * NLMISC::CVector::K;
	return (sina > 0) ? (float)acos(cosa) : (float)(2.0 * NLMISC::Pi - acos(cosa));
}

bool pacsPlacement(PIPELINE::MAX::BUILTIN::INode &node, SNodeTMCache &cache, SPacsPlacement &placement, std::string &err)
{
	using namespace PIPELINE::MAX;
	using namespace PIPELINE::MAX::BUILTIN;
	// The object of the node, read through the library's class of the PACS primitives
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node.getReference(1));
	if (!obj)
	{
		err = "node has no object reference";
		return false;
	}
	CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(obj);
	if (!prim)
	{
		err = "not a PACS primitive";
		return false;
	}
	placement.Box = prim->isBox();

	// The sizes of the primitive: a box 0 length, 1 width, 2 height; a cylinder 0 radius, 1 height. A size a controller
	// drives is read at the time of the file, the time the node's matrix below is read at (the exporter plugin reads
	// both at the time of the time slider of its session)
	float size[3];
	placement.SizeAnimated = false;
	if (!prim->sizeAtFileTime(size, err, &placement.SizeAnimated)) return false;

	NLMISC::CMatrix mt;
	MAXMATH::Matrix3M nodeTM = getNodeTM(&node, cache);
	convertMatrix(mt, nodeTM);
	if (placement.Box)
	{
		placement.Height = size[2];
		placement.Length[0] = size[1]; // box.width
		placement.Length[1] = size[0]; // box.length
		placement.Orientation = getZRot(mt.getI());
	}
	else
	{
		placement.Height = size[1];
		placement.Length[0] = size[0]; // cylinder.radius
		placement.Length[1] = 0.0f;
		placement.Orientation = 0.0f;
	}
	placement.Position = mt.getPos();
	return true;
}

bool isPacsPrimitiveNode(PIPELINE::MAX::BUILTIN::INode &node)
{
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node.getReference(1));
	if (!obj) return false;
	const NLMISC::CClassId cid = obj->classDesc()->classId();
	return cid == PMAX_EXPORT_IDS::CLASSID_PACS_BOX || cid == PMAX_EXPORT_IDS::CLASSID_PACS_CYL;
}

void pacsPrimitiveNodes(PIPELINE::MAX::CSceneClassContainer *container, std::vector<PIPELINE::MAX::BUILTIN::INode *> &nodes)
{
	nodes.clear();
	for (CStorageContainer::TStorageObjectConstIt it = container->chunks().begin(); it != container->chunks().end(); ++it)
	{
		CNodeImpl *node = dynamic_cast<CNodeImpl *>(it->second);
		if (node && isPacsPrimitiveNode(*node))
			nodes.push_back(node);
	}
}

bool pacsPrimitive(PIPELINE::MAX::BUILTIN::INode &node, SNodeTMCache &cache, SPacsPrimitive &primitive, std::string &err)
{
	// The object of the node, read through the library's class of the PACS primitives (CNelPacsPrimitive: the twelve
	// parameters of the script, the sizes of the primitive it extends)
	primitive.Stop = SPacsPrimitive::StopObject;
	CSceneClass *obj = dynamic_cast<CSceneClass *>(node.getReference(1));
	if (!obj)
	{
		err = "node has no object reference";
		return false;
	}
	CNelPacsPrimitive *prim = dynamic_cast<CNelPacsPrimitive *>(obj);
	if (!prim)
	{
		err = "not a PACS primitive";
		return false;
	}

	// (an Absorbtion ratio a controller drives: its value at the time of the file, as the sizes of the placement; a value
	// the file does not give there names the node)
	try
	{
		primitive.Stop = SPacsPrimitive::StopParameters;
		if (!prim->values(primitive.Values, err, true)) return false;

		// Where the primitive is and how large, at the time of the file
		primitive.Stop = SPacsPrimitive::StopPlacement;
		if (!pacsPlacement(node, cache, primitive.Placement, err)) return false;
	}
	catch (EValueAtTime &e)
	{
		e.setNode(ucstring(node.userName()).toUtf8());
		throw;
	}

	primitive.Stop = SPacsPrimitive::StopNone;
	return true;
}

// ---------------------------------------------------------------------------------------------
// The patches of a ligo brick

bool isLigoDebugMarker(PIPELINE::MAX::BUILTIN::INode &node)
{
	CNodeImpl *impl = dynamic_cast<CNodeImpl *>(&node);
	if (!impl || !dynamic_cast<CRootNode *>(impl->parent()))
		return false;
	const std::string name = ucstring(impl->userName()).toUtf8();
	return name.compare(0, 9, "[NELLIGO]") == 0;
}

bool stackGivesMesh(PIPELINE::MAX::BUILTIN::INode &node)
{
	CSceneClass *object = dynamic_cast<CSceneClass *>(node.getReference(1));
	std::set<CSceneClass *> seen;
	while (object && seen.insert(object).second)
	{
		CDerivedObject *derived = dynamic_cast<CDerivedObject *>(object);
		if (!derived)
			break;
		for (uint i = 0; i < derived->modifierCount(); ++i)
		{
			CSceneClass *modifier = derived->modifier(i);
			if (modifier && modifier->classDesc()->classId() == NLMISC::CClassId(0x00000050, 0x00000000))
				return true;
		}
		object = derived->baseObject();
	}
	return false;
}

bool ligoSelectsPatch(PIPELINE::MAX::BUILTIN::INode &node)
{
	CNodeImpl *impl = dynamic_cast<CNodeImpl *>(&node);
	return impl && !isLigoDebugMarker(node) && !impl->isFrozen() && !stackGivesMesh(node);
}

std::string valueNotReadText(const EValueAtTime &e, const std::string &node)
{
	EValueAtTime own = e;
	if (own.Node == node)
		own.Node.clear();
	return std::string("a value it is made of is not read at ") + (e.Given ? "the given frame" : "the time of the file") + " (" + own.text() + ")";
}

CReferenceMaker *morpherAmong(const std::vector<CSceneClass *> &mods)
{
	for (size_t i = 0; i < mods.size(); ++i)
	{
		if (mods[i] && mods[i]->classDesc()->classId() == PMAX_EXPORT_IDS::CLASSID_MORPHER)
			return dynamic_cast<CReferenceMaker *>(mods[i]);
	}
	return NULL;
}

CReferenceMaker *morpherOf(INode &node)
{
	std::vector<CSceneClass *> mods;
	XREFRESOLVE::geometryObjectOfObj(dynamic_cast<CSceneClass *>(node.getReference(1)), &node, &mods, NULL, NULL);
	return morpherAmong(mods);
}

INode *morphTarget(CReferenceMaker &morpher, uint channel)
{
	return channel < MorpherChannels ? dynamic_cast<INode *>(morpher.getReference(MorpherFirstTarget + channel)) : NULL;
}

CReferenceMaker *morphFactorBlock(CReferenceMaker &morpher, uint channel)
{
	return channel < MorpherChannels ? morpher.getReference(channel + 1) : NULL;
}

} /* namespace MAXSCENE */

/* end of file */
