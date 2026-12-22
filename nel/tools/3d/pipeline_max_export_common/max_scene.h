/**
 * \file max_scene.h
 * \brief Shared Max scene-graph transform helpers for the headless exporters: the node world-TM
 * accumulation the reference plugin gets from the modelling program's GetNodeTM (PRS / LookAt controllers
 * evaluated at the time of the file, composed through the Max Matrix3 math in max_math.h), the getLocalMatrix /
 * decompMatrix / convertMatrix operations of CExportNel, and the readers of controller values at the time of the file.
 * These were duplicated across pipeline_max_export_ig / _shape (and now _skel); consolidated here
 * so the copies stop drifting — see pipeline_max_design.md's note on the max_math/db_path
 * consolidation. Governed by the same T3-epsilon bit-exactness contract as max_math.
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_MAX_SCENE_H
#define PIPELINE_MAX_EXPORT_COMMON_MAX_SCENE_H

#include <nel/misc/types_nl.h>
#include <nel/misc/vector.h>
#include <nel/misc/quat.h>
#include <nel/misc/matrix.h>
#include <nel/misc/class_id.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "max_math.h"

#include "../pipeline_max/scene.h"
#include "../pipeline_max/scene_class.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/i_node.h"
#include "../pipeline_max/builtin/nel_objects.h"

namespace MAXSCENE {

// The two transform-controller classes whose value we can evaluate are the typed
// CControlPRS (0x2005) / CControlLookAt (0x2006) — see pipeline_max/builtin/control_transform.h;
// identity lives on the typed classes (dynamic_cast), not on exported ClassId constants.

// ---------------------------------------------------------------------------------------------
// Controller value at the time of the file.
//
// A transform sub-controller's value at the time its file was saved at, the time slider the artist saved
// with (CSceneClass::fileTime) (CControlKeyFramerBase::{pos,rot,scale,float}Value: in a file saved at tick
// 0 the value of the keys at tick 0, else the default-value chunk 0x2503 pos / 0x2504 rot /
// 0x2505 scale / 0x2501 float; in a file saved at another time the value the file stores where it holds
// there, else that of the keys, or EValueAtTime thrown for one that is not evaluated). A controller
// that is not a typed keyframer yields the identity/zero default: the corpus-wide 0x9008
// inventory (design doc §10j-dix) established that no non-keyframer sub-controller carries a
// default-value chunk anywhere, so the historical raw-chunk fallback never fired and is gone.
// The rotation is returned in the Max STORED convention
// (the inverse of the node-TM rotation); feed it straight to MAXMATH::composePRS, whose
// quatToMatrix3 (= Max Quat::MakeMatrix) already bakes in the transpose.

MAXMATH::Point3M     posValueAtFileTime(PIPELINE::MAX::CSceneClass *ctrl);
MAXMATH::QuatM       rotValueAtFileTime(PIPELINE::MAX::CSceneClass *ctrl);
MAXMATH::ScaleValueM scaleValueAtFileTime(PIPELINE::MAX::CSceneClass *ctrl);
float                floatValueAtFileTime(PIPELINE::MAX::CSceneClass *ctrl, float def);

// Read an object-offset PRS (chunks 0x096a pos / 0x096b rot / 0x096c scale on the node), the
// GetObjOffset{Pos,Rot,Scale} the reference applies to build objectTM = offsetTM * nodeTM.
// Defaults to identity when a chunk is absent. \a node may be NULL (→ identity). Returns true if
// any offset chunk was present (the caller uses this to skip the offset composition entirely).
bool readObjectOffset(PIPELINE::MAX::BUILTIN::INode *node,
                      MAXMATH::Point3M &pos, MAXMATH::QuatM &rot, MAXMATH::ScaleValueM &scale);

// ---------------------------------------------------------------------------------------------
// One reader of a node's transform: the controllers of the position, the rotation and the scale of its transform
// controller, in the value the caller asks for, and what it did not read.

// Which value of a key controller the reader takes. KeyValueAtFileTime is the value at the time the file was saved at,
// the time slider the artist saved with (CSceneClass::fileTime, which says how that differs from the export plugin's
// scripted build) (CControlKeyFramerBase::posValue and the others: in a file saved at tick
// 0 the value of the keys at tick 0, else the stored value; in a file saved at another time the value the file stores
// where it holds there, else that of the keys, or EValueAtTime thrown for one that is not evaluated). KeyValueAtTick0 is the
// value at tick 0 whatever the time of the file, for what the export plugin evaluates at a literal 0 (the instances of an
// instance group). KeyValueStored is the skeleton export's: in a file saved at tick 0 the value the controller stores of its
// own, whatever its keys, which the reference skeletons hold (the stored value is the program's evaluation at the last time
// it evaluated the controller before the save); in a file saved at another time the value at that time, as
// KeyValueAtFileTime. The Position XYZ, Euler XYZ and Scale XYZ controllers give the value of their components in the same
// mode.
enum TKeyValue
{
	KeyValueAtFileTime,
	KeyValueAtTick0,
	KeyValueStored
};

// A controller the reader did not read, with the value it used for it: the position none, the rotation none, the scale 1.
struct STransformGap
{
	enum TKind
	{
		// The transform controller of the node is neither a Position/Rotation/Scale nor a Look At controller: no position,
		// rotation or scale
		Transform,
		// The controller of the position, the rotation or the scale is not a key controller, a Position XYZ, an Euler XYZ
		// or a Scale XYZ (or holds no value)
		Position,
		Rotation,
		Scale,
		// A component of a Position XYZ, Euler XYZ or Scale XYZ controller is not a key controller: Part says which
		// controller, Index which of its three components
		Component,
		// The Euler XYZ rotation controller has an axis order the reader does not know
		EulerOrder,
		// The rotation of a Look At node follows its target node, which this reader does not place: a caller that reads the
		// local transform alone (getLocalTransform without the walk's places). A walk says why it cannot place the target
		// (LookAtTargetBiped, LookAtTargetLater)
		LookAtRotation,
		// The transform of the footsteps node of a biped is not read: the converter places the node at its COM (said by the
		// converter, which does not hand the node to the reader)
		Footsteps,
		// The target of the Look At controller is not a node (ClassId, ClassName: what it is); or it has no target, toward the
		// origin then, and the father of the node is not at the origin of the world (ClassName empty): which origin is not
		// confirmed. No rotation
		LookAtTarget,
		// The Look At controller has settings the reader does not know (AxisOrder: its axis setting, other than 0, 1 and 2; -1
		// when the settings are not stored as the reader knows them): no rotation
		LookAtSettings,
		// The target of the Look At controller (Target) is placed through the node itself: no rotation
		LookAtCycle,
		// The target of the Look At controller (Target) is where the node is: no direction, no rotation
		LookAtDirection,
		// The roll controller of the Look At controller is not a key controller, or holds no value: roll 0
		LookAtRoll,
		// In a walk: the target of the Look At controller (Target) is a part of the biped that the walk places after the node
		// (by the biped reconstruction, which no position of the target's own gives): no rotation
		LookAtTargetBiped,
		// In a walk: neither the target of the Look At controller (Target) nor its father is placed when the walk reads the
		// node, the walk reaching them after it: no rotation
		LookAtTargetLater,
		// The Look At controller turns its Y axis toward the target, flipped: how its other axes turn then is not confirmed,
		// no rotation
		LookAtFlippedY,
		// The Look At controller turns its X or Y axis, or its flipped Z or X axis, toward the target (AxisOrder: the axis,
		// Index: 1 when flipped) and has a roll or a scale: in what order they come with the axis is not confirmed, no rotation
		LookAtAxisRoll,
		// The same axis settings, and the target straight above or below the node: how the node is turned about the axis
		// toward the target then is not confirmed, no rotation
		LookAtAxisVertical,
		// The Look At controller takes its target (Target) as the up node, and the target is turned or scaled, or it has none:
		// what up axis it gives then is not confirmed, no rotation
		LookAtUpNode
	};

	TKind Kind;
	// The name of the node (set by localPRS)
	std::string Node;
	// A component: the part the XYZ controller drives (Position, Rotation or Scale) and the index of the component; Index is
	// also 1 for a flipped axis of a Look At controller (LookAtAxisRoll, LookAtAxisVertical)
	TKind Part;
	uint Index;
	// The controller that was not read (a component: the XYZ controller, and the component's own controller below)
	NLMISC::CClassId ClassId;
	std::string ClassName;
	NLMISC::CClassId ComponentClassId;
	std::string ComponentClassName;
	// The axis order of an Euler XYZ controller (EulerOrder), the axis setting of a Look At controller (LookAtSettings,
	// LookAtAxisRoll, LookAtAxisVertical)
	sint32 AxisOrder;
	// The name of the target node of a Look At controller (LookAtCycle, LookAtDirection, LookAtTargetBiped, LookAtTargetLater)
	std::string Target;

	STransformGap()
	    : Kind(Transform)
	    , Part(Position)
	    , Index(0)
	    , AxisOrder(0)
	{
	}
};

// The line that says a gap, without the name of the node: "its rotation controller Noise Rotation (0x.., 0x..) is not
// read; no rotation used". transformGapText has the node in front ("node 'NAME': ...").
std::string transformGapWhat(const STransformGap &gap);
std::string transformGapText(const STransformGap &gap);

// Where the gaps are said: a program that shows them (the NeL Material Editor) gives a sink, the others the standard
// error, one WARNING line per text.
class ITransformGapSink
{
public:
	virtual ~ITransformGapSink() { }
	virtual void transformGap(const STransformGap &gap) = 0;
};

// Says the gaps: to the sink, else to the standard error as WARNING lines, each text once in the run of the program.
void sayTransformGaps(const std::vector<STransformGap> &gaps, ITransformGapSink *sink);

// The rotation of an Euler XYZ controller: the axis order as the controller stores it (plus 100 in newer files) and its
// three angles in radians, as references 0, 1 and 2 give them
struct SEulerRotation
{
	bool Read;
	sint32 Order;
	float Angles[3];
	SEulerRotation()
	    : Read(false)
	    , Order(0)
	{
		Angles[0] = Angles[1] = Angles[2] = 0.0f;
	}
};

// The local position, rotation and scale of the transform controller of a node.
struct SLocalPRS
{
	MAXMATH::Point3M Pos;
	// The rotation in the stored convention (the inverse of the node matrix's rotation), the identity where it was not read
	MAXMATH::QuatM Rot;
	MAXMATH::ScaleValueM Scale;
	// Rot is the value of a controller (a Look At node has none)
	bool RotRead;
	// The rotation controller is an Euler XYZ controller: its angles. The program turns the node by the matrix of the angles
	// (eulerMatrix), not by the matrix of the quaternion Rot made of it (prsMatrix)
	SEulerRotation Euler;
	// The transform controller is a Look At controller: Pos and Scale are the ones of its position and its scale
	// controller, Rot is the identity and stands for the rotation toward the target, which a caller that places the node
	// and its target evaluates (lookAtMatrix)
	bool LookAt;
	// A Look At node: the node it looks at (NULL: none, the node turns toward the origin), the roll about the look axis
	// (radians, the value of its roll controller in the mode, 0 where it is not read), the settings of the controller
	// (CControlLookAt::axisSettings: the axis toward the target, whether it is flipped, whether the target is the up node),
	// and whether its rotation can be evaluated (settings, a roll and a scale lookAtMatrix evaluates, and a target that is a
	// node or none)
	PIPELINE::MAX::BUILTIN::INode *Target;
	float Roll;
	uint32 LookAtAxis;
	bool LookAtFlip;
	bool LookAtUpNode;
	bool LookAtRead;

	SLocalPRS()
	    : RotRead(false)
	    , LookAt(false)
	    , Target(nullptr)
	    , Roll(0.0f)
	    , LookAtAxis(2)
	    , LookAtFlip(false)
	    , LookAtUpNode(false)
	    , LookAtRead(false)
	{
	}
};

// The rotation matrix of the angles of an Euler XYZ controller: the turns about the axes in its order, each the matrix of
// the angle's cosine and sine rounded to single precision, multiplied onto the identity in turn (rotateAxisM3), every
// operation in single precision. The program's node matrix of such a controller turns by this matrix (for the axis order
// XYZ, Rx * Ry * Rz), not by the matrix of its quaternion: to the bit on the 23 Euler XYZ nodes without a turned scale
// axis it printed, where the quaternion's matrix is a float step off in some entries of most of them.
MAXMATH::Matrix3M eulerMatrix(const SEulerRotation &euler);

// The matrix of a node's position, rotation and scale on the matrix of its father (applyPRS), the rotation the matrix of
// the angles of an Euler XYZ controller where the node has one, else the matrix of the quaternion Rot.
MAXMATH::Matrix3M prsMatrix(const SLocalPRS &prs, const MAXMATH::Matrix3M &parentTM);

// Reads the transform controller of a node: a Position/Rotation/Scale controller through its three, a Look At controller
// through its position, its roll and its scale controller, its settings and its target. What it does not read gives the
// identity of its part and is appended to gaps, with the name of the node: a transform controller of another class, a
// controller of a part that is no key controller and no XYZ controller, a component of an XYZ controller that is no key
// controller, an Euler XYZ with an axis order it does not know; of a Look At controller a roll controller that is no key
// controller (roll 0), settings, a roll or a scale lookAtMatrix does not evaluate, and a target that is not a node (no
// rotation). The rotation of a Look At node needs the places of the node and its target: getNodeTM and the skeleton walk
// evaluate it, toward the origin of the world for a node without a target (as the probe P_lookat's nodes without a target
// turn) where its father is at that origin, a gap otherwise (whether the origin of the world or that of the father is not
// confirmed). With the target as the up node they evaluate it as without, where the target is neither turned nor scaled (as
// the probe's node with an unturned target is placed), a gap otherwise (LookAtUpNode). A node without a transform controller
// reads as the identity, without a gap.
void localPRS(PIPELINE::MAX::BUILTIN::INode *node, TKeyValue keyValue, SLocalPRS &prs, std::vector<STransformGap> &gaps);

// The matrix of a Look At node, as the Look At controller of the modelling program makes it. For the settings of every Look
// At of the graphics folders (axis Z, not flipped: the controller of target cameras, lights and tape measures): the node at
// eye, its -Z axis toward target, its X axis level (the world's Z axis crossed with its Z axis; the world's X axis when it
// looks straight up or down), its Y axis Z crossed with X, turned about its Z axis by the roll (X toward Y), the scale of its
// scale controller first: S * Rz * R for row vectors. The rotation and the scale of the father do not enter (the father
// places only the eye). Confirmed by the program's matrices of the test scene's target camera and target lights and of the
// probe P_lookat (rolled, scaled, under a turned and under a scaled father, straight up and down and near it, a tape
// measure) and of a second probe's target cameras whose targets are under turned fathers: bit for bit on 21 of the first
// probe's 24 nodes and on all six of the second's (fathers turned by TCB and by Euler XYZ rotations; the father's matrix of
// an Euler XYZ controller the matrix of its angles, see eulerMatrix). A Look At made under a turned father has a scale
// whose axis system is turned and whose factors are a float step from one; that scale is applied as a Position/Rotation/
// Scale controller applies it (MAXMATH::applyScale): bit for bit then on 5 of the second probe's 6 cameras under turned
// fathers (off: E_tcb_general_under, in the arithmetic of the axis system's quaternion matrices, see
// composeWithTurnedScaleAxis), whose eye is the father's matrix applied to the position (transformPoint) on all six. The
// first probe's nodes under a turned and under a scaled father (rows up to 2 float steps off, the eye under the scaled
// father a float step off in z) and the node whose target has a turned scale axis were not measured again since.
// The other axis settings (axis 0 X, 1 Y, 2 Z; flip: the positive side of the axis toward the target) as the probe found
// them, bit for bit: the axes are made as above from the look turned around for a flipped axis, and the rows of the node
// are, with Xb, Yb, Zb those axes, (Zb, Yb, -Xb) for the X axis and (Xb, Zb, -Yb) for the Y axis. Not evaluated (false,
// out untouched, why the gap): the flipped Y axis (LookAtFlippedY), a roll or a scale with any setting but Z not flipped
// (LookAtAxisRoll), such a setting looking straight up or down (LookAtAxisVertical), an axis setting other than 0, 1 and 2
// (LookAtSettings), and a target at the eye (LookAtDirection).
bool lookAtMatrix(const MAXMATH::Point3M &eye, const MAXMATH::Point3M &target, uint32 axis, bool flip, float roll, const MAXMATH::ScaleValueM &scale,
    MAXMATH::Matrix3M &out, STransformGap::TKind &why);

// Whether the target of a Look At controller that takes it as the up node is neither turned nor scaled (the rows X, Y and Z of
// its matrix those of the identity). The node is turned as without the up node then, as the probe P_lookat's node with such a
// target is, bit for bit; for a turned or scaled target, whether the up axis follows the target is not confirmed (LookAtUpNode).
bool lookAtUpNodeUnturned(const MAXMATH::Matrix3M &targetTM);

// The value of the controller of a part, in the mode, for the callers that hold the controller and no node. The gaps the
// controller has are appended without a node name.
MAXMATH::Point3M posValue(PIPELINE::MAX::CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps);
MAXMATH::QuatM rotValue(PIPELINE::MAX::CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps);
MAXMATH::ScaleValueM scaleValue(PIPELINE::MAX::CSceneClass *ctrl, TKeyValue keyValue, std::vector<STransformGap> &gaps);

// ---------------------------------------------------------------------------------------------
// Node transforms.

// Per-run memoization of getNodeTM. Construct one per file; SceneRoot may be left NULL (a node
// whose class is not CNodeImpl — e.g. the scene root — already resolves to identity). Gaps holds what each node's
// transform was not read of (getNodeTM says it when it computes the node, to Sink, else to the standard error).
struct SNodeTMCache
{
	PIPELINE::MAX::BUILTIN::INode *SceneRoot;
	std::map<PIPELINE::MAX::BUILTIN::INode *, MAXMATH::Matrix3M> TM;
	std::map<PIPELINE::MAX::BUILTIN::INode *, std::vector<STransformGap> > Gaps;
	ITransformGapSink *Sink;
	// The Look At nodes whose target is being placed, and those of them a placement came back to (the target is placed
	// through the node): what is placed while one came back is not kept
	std::set<PIPELINE::MAX::BUILTIN::INode *> Placing;
	std::set<PIPELINE::MAX::BUILTIN::INode *> CameBack;
	// The nodes in TM whose matrix the program marks as without scale (nodeTMWithoutScale)
	std::set<PIPELINE::MAX::BUILTIN::INode *> WithoutScale;
	// When the transforms are evaluated: at the time of the file (CSceneClass::fileTime), or at tick 0 for what the
	// export plugin evaluates at a literal 0 (KeyValueAtTick0)
	TKeyValue KeyValue;
	SNodeTMCache()
	    : SceneRoot(nullptr)
	    , Sink(nullptr)
	    , KeyValue(KeyValueAtFileTime)
	{
	}
};

// The node's world TM at the time of the file (or at tick 0, by the cache's KeyValue) — the modelling program's
// GetNodeTM(time) reproduced by composing the node's PRS
// controller (composePRS) with its parent's world TM (Max Matrix3 order: local * parent),
// recursively and memoized. A controller whose value the file does not give at that time throws
// EValueAtTime, which names the node (localPRS). Nodes that are not CNodeImpl (the scene root) return identity. A Look At node is placed by
// lookAtMatrix: the eye its position in the frame of its father, the target where getNodeTM places the target node (the
// origin of the world for a node without a target, under no father or a father at that origin; with the target as the up
// node, a target neither turned nor scaled); a Look At node whose
// rotation cannot be evaluated is placed by its position and the scale of its scale controller, as a node without rotation
// under its father (as the skeleton walk places such a node). What the transform controller of a node does not give is said
// once per node and per controller (localPRS).
MAXMATH::Matrix3M getNodeTM(PIPELINE::MAX::BUILTIN::INode *node, SNodeTMCache &cache);

// Whether the program's matrix of a node is marked as without scale, which decides how it inverts it (see
// MAXMATH::inverseM3): withoutScale for a node of these values under a father whose matrix has the mark (the identity of
// no father has it), nodeTMWithoutScale for a node of the scene as getNodeTM places it, and inverseNodeTM the inverse the
// program makes of that matrix. The mark is kept by a node of an Euler XYZ rotation controller and a scale of one (the
// three factors one), dropped by any other rotation, a Look At and a scale.
bool withoutScale(const SLocalPRS &prs, bool fatherWithoutScale);
bool nodeTMWithoutScale(PIPELINE::MAX::BUILTIN::INode *node, SNodeTMCache &cache);
MAXMATH::Matrix3M inverseNodeTM(PIPELINE::MAX::BUILTIN::INode *node, SNodeTMCache &cache);

// CExportNel::getLocalMatrix: nodeTM * Inverse(parentTM) in the modelling program's Matrix3 math.
MAXMATH::Matrix3M getLocalMatrix(PIPELINE::MAX::BUILTIN::INode &node, SNodeTMCache &cache);

// CExportNel::decompMatrix: decomp_affine (max_math) into the NeL default-track convention —
// nelPos = t, nelRot = (q.x,q.y,q.z,-q.w), nelScale = f·diag(Inverse(srtm)·stm·srtm).
void decompMatrix(NLMISC::CVector &nelScale, NLMISC::CQuat &nelRot, NLMISC::CVector &nelPos,
                  const MAXMATH::Matrix3M &maxMatrix);

// CExportNel::convertMatrix: a Max row-vector Matrix3 into a NeL column CMatrix, built exactly as
// the reference does — identity() then setRot(I,J,K) then setPos(P) — so the CMatrix carries the
// same state bits (MAT_ROT|MAT_SCALEANY, MAT_TRANS when |P|>0) the .skel/.shape serializers key on.
void convertMatrix(NLMISC::CMatrix &nelMatrix, const MAXMATH::Matrix3M &maxMatrix);

// The point and normal transforms of the export plugin's 32-bit build, in which the reference exports were made: the
// NeL functions it calls (NLMISC::CMatrix * CVector, CMatrix::invert through CMatrix::slowInvert33, CPlane * CMatrix,
// CVector::normalize) compiled with their expressions evaluated in double precision and each assignment to a float
// rounding once, where the same NeL code built for 64 bits rounds every operation. NeL is not changed: these follow
// it in the arithmetic of that build.

// The plugin's CMatrix * CVector of a matrix that has a rotation part: each coordinate the dot product of the point
// with a row of the 3x3 in double precision, rounded, then plus the translation when the matrix has one, rounded
NLMISC::CVector pluginTransformPoint(const NLMISC::CMatrix &m, const NLMISC::CVector &v);

// The 3x3 of the inverse of a matrix as the plugin's CMatrix::slowInvert33 makes it: a[i][j] is the entry a(i+1)(j+1)
struct SPluginInverse33
{
	float a[3][3];
};
void pluginInverse33(const NLMISC::CMatrix &m, SPluginInverse33 &inv);

// A normal through the inverse as the plugin turns it: CPlane(n, 0) * inverse, getNormal, normalize
NLMISC::CVector pluginTransformNormal(const SPluginInverse33 &inv, const float n[3]);

// A NLMISC::CMatrix as the plugin's 32-bit build holds and computes it, for the products and inverses the plugin makes of
// its matrices: the export space of a mesh with the basis of a level of a multi-LOD shape, and the matrices of a mesh
// interface. It keeps the entries and the state bits of the class (translation, rotation, uniform scale with its factor,
// any scale), which choose how a product and an inverse are computed; the entries of the 3x3 are those of the identity
// where the state has no rotation nor scale. None of these matrices has a projection part.
struct SPluginMatrix
{
	enum TState
	{
		Trans = 1,
		Rot = 2,
		ScaleUni = 4,
		ScaleAny = 8
	};
	// a[r][c]: the entry a(r+1)(c+1) of NLMISC::CMatrix; the column 3 is the translation
	float a[3][4];
	uint32 State;
	float Scale33;

	// CMatrix::identity
	SPluginMatrix();
	bool hasRot() const { return (State & (Rot | ScaleUni | ScaleAny)) != 0; }
	bool hasTrans() const { return (State & Trans) != 0; }
	// CMatrix::setRot(I, J, K): the columns; rotation and any scale
	void setRot(const NLMISC::CVector &i, const NLMISC::CVector &j, const NLMISC::CVector &k);
	// CMatrix::setRot(const CQuat &): the diagonal 1 - (yy + zz) in double, rounded once
	void setRot(const NLMISC::CQuat &q);
	// CMatrix::scale(const CVector &): a uniform scale keeps its factor (Scale33), another is any scale
	void scale(const NLMISC::CVector &v);
	// CMatrix::setPos: the translation is in the state when it is not zero
	void setPos(const NLMISC::CVector &v);
	NLMISC::CVector getI() const { return NLMISC::CVector(a[0][0], a[1][0], a[2][0]); }
	NLMISC::CVector getJ() const { return NLMISC::CVector(a[0][1], a[1][1], a[2][1]); }
	NLMISC::CVector getK() const { return NLMISC::CVector(a[0][2], a[1][2], a[2][2]); }
	NLMISC::CVector getPos() const { return NLMISC::CVector(a[0][3], a[1][3], a[2][3]); }
	// the same entries as a NLMISC::CMatrix (identity, setRot of the columns, setPos)
	NLMISC::CMatrix toMatrix() const;
};

// CExportNel::convertMatrix into the plugin's matrix: identity, setRot of the rows of the program's matrix, setPos
SPluginMatrix pluginMatrix(const MAXMATH::Matrix3M &maxMatrix);
// The plugin's buildNeLMatrix: position * rotation * scale, each a CMatrix made of one of them
SPluginMatrix pluginComposeMatrix(const NLMISC::CVector &scale, const NLMISC::CQuat &rot, const NLMISC::CVector &pos);
// m1 * m2 as CMatrix::setMulMatrix computes it in the plugin's 32-bit build: each entry of a product of two rotations the
// sum of three products in double, rounded once; the translation that sum rounded, then plus the translation of m1,
// rounded; the products by a scale alone or by the identity as the class makes them
SPluginMatrix pluginMul(const SPluginMatrix &m1, const SPluginMatrix &m2);
// CMatrix::inverted in the plugin's 32-bit build: the 3x3 by slowInvert33 for any scale (pluginInverse33), else by the
// transpose divided by the square of the uniform scale (fastInvert33); the translation -T times the inverse, each
// coordinate the sum in double, rounded once. A matrix whose 3x3 has no inverse gives the identity, as the class does
SPluginMatrix pluginInverted(const SPluginMatrix &m);
// The 3x3 of a matrix of the plugin, to turn normals through it with pluginTransformNormal
void pluginRows33(const SPluginMatrix &m, SPluginInverse33 &rows);
// CMatrix::mulPoint (CMatrix * CVector) and CMatrix::mulVector in the plugin's 32-bit build: each coordinate the dot
// product in double, rounded; then plus the translation, rounded, when the state has one
NLMISC::CVector pluginTransformPoint(const SPluginMatrix &m, const NLMISC::CVector &v);
NLMISC::CVector pluginTransformVector(const SPluginMatrix &m, const NLMISC::CVector &v);
// CMatrix::setPos(CVector::Null) then CMatrix::transpose of a matrix without translation: the 3x3 transposed
SPluginMatrix pluginWithoutPos(const SPluginMatrix &m);
SPluginMatrix pluginTransposed33(const SPluginMatrix &m);

// The CVector operations of the plugin's 32-bit build that round otherwise than NeL's own float arithmetic: the cross
// product (each coordinate the difference of its two products in double, rounded once), the norm (the sum of the squares
// in double, rounded to float, its square root) and the normalisation (each coordinate times the reciprocal of the norm
// rounded to float; a vector of norm zero is left as it is). A sum, a difference or a product by a float rounds once in
// both and is written as the float operation it is.
NLMISC::CVector pluginCross(const NLMISC::CVector &a, const NLMISC::CVector &b);
float pluginNorm(const NLMISC::CVector &v);
NLMISC::CVector pluginNormed(const NLMISC::CVector &v);

// Where a PACS primitive of the scene is and how large, as the collision takes it (NLPACS::CPrimitiveDesc): a
// primitive is upright whatever its node is turned by, a box is turned about Z by the angle of the I axis of its
// node, and the height goes up from the position. The sizes are those of the time of the file, the time the matrix of the node is
// read at.
struct SPacsPlacement
{
	// A box (NLPACS::UMovePrimitive::_2DOrientedBox), else a cylinder (_2DOrientedCylinder)
	bool Box;
	// A box: its width and its length (the size along its own X and Y once turned by Orientation); a cylinder: its
	// radius, and 0
	float Length[2];
	float Height;
	// The turn about Z in [0, 2pi); 0 for a cylinder
	float Orientation;
	NLMISC::CVector Position;
	// A controller drives a size: Length and Height are its values at the time of the file
	bool SizeAnimated;

	SPacsPlacement()
	    : Box(false)
	    , Height(0.f)
	    , Orientation(0.f)
	    , Position(NLMISC::CVector::Null)
	    , SizeAnimated(false)
	{
		Length[0] = Length[1] = 0.f;
	}
};

// The placement of the PACS primitive a node holds. False with the reason for a node whose object is no PACS
// primitive, or whose sizes cannot be read. The PACS primitive export and the view of the Material Editor both take
// it from here, so that what is drawn is what is written.
bool pacsPlacement(PIPELINE::MAX::BUILTIN::INode &node, SNodeTMCache &cache, SPacsPlacement &placement, std::string &err);

// What the PACS primitive export writes of the PACS primitive a node holds: the twelve parameters of the primitive as
// the export reads them (an Absorbtion ratio a controller drives: its value at the time of the file) and its placement.
struct SPacsPrimitive
{
	// What the export could not read of a primitive it stops on
	enum TStop
	{
		// Nothing: the export writes the primitive
		StopNone,
		// The node has no object, or one that does not read as a PACS primitive
		StopObject,
		// One of the twelve parameters is missing, or is no stored value
		StopParameters,
		// A size of the primitive (pacsPlacement)
		StopPlacement
	};

	PIPELINE::MAX::BUILTIN::CNelPacsPrimitive::SValues Values;
	SPacsPlacement Placement;
	TStop Stop;

	SPacsPrimitive()
	    : Stop(StopNone)
	{
	}
};

// Whether the PACS primitive export takes a node: one whose own object is a PACS box or a PACS cylinder. A primitive
// under a modifier is not the object of its node, and the export passes that node by.
bool isPacsPrimitiveNode(PIPELINE::MAX::BUILTIN::INode &node);

// The nodes of a scene the PACS primitive export takes (isPacsPrimitiveNode), in the order it writes their primitives:
// the order of the scene container.
void pacsPrimitiveNodes(PIPELINE::MAX::CSceneClassContainer *container, std::vector<PIPELINE::MAX::BUILTIN::INode *> &nodes);

// What the PACS primitive export writes of the primitive of such a node, read in the order the export reads it: the
// object of the node, its twelve parameters, its placement. False with the reason, and with what could not be read in
// primitive.Stop, for a primitive the export cannot read: the export stops at the first such node of a file, in the
// order of pacsPrimitiveNodes, and writes no primitive of that file. The PACS primitive export and the Material Editor
// both ask this function, so that what the editor says the export does with a node is what the export does.
bool pacsPrimitive(PIPELINE::MAX::BUILTIN::INode &node, SNodeTMCache &cache, SPacsPrimitive &primitive, std::string &err);

// ---------------------------------------------------------------------------------------------
// The patches of a ligo brick, as the ligo export script selects them (selectAllPatch, after it deletes its debug
// markers): the zone export builds its bricks from them, and the instance group export checks that a transition brick
// places each of them on the transition scheme. Both ask ligoSelectsPatch, so that the two take the same nodes.

// The node is a debug marker of the ligo export, which the script deletes before it selects: a child of the root node
// whose name starts with "[NELLIGO]". The script (DeleteDebugMarkersFn of nel_ligo_export.ms) goes through the children
// of the root node alone, so a node of that name under another node is kept, and selected as any other patch.
bool isLigoDebugMarker(PIPELINE::MAX::BUILTIN::INode &node);

// A modifier of the node's stack gives a mesh: an Edit Mesh (class (0x50, 0)), which gives a mesh whatever its input.
// The script selects by the class of what the stack gives (classof node == RklPatch), so a patch under an Edit Mesh is
// not selected: the reference export builds the zone of zonematerial-converted-202_dy.max from its patch 202_DY, not
// from the copy 202_DY01 under an Edit Mesh. Of the other modifiers above a patch object in the graphics folder, NeL Edit
// Patch, NeL Patch Painter, Noise and Spherify give a patch (the reference export holds the zones of the bricks whose
// one patch is under a Noise or a Spherify); UVW Map occurs only on a stack that has an Edit Mesh, and no other class
// occurs. Another class is taken as giving a patch until a file shows otherwise.
bool stackGivesMesh(PIPELINE::MAX::BUILTIN::INode &node);

// The script selects the node, whose object is a NeL patch object, as a patch of its brick: it is no debug marker, it is
// not frozen (CNodeImpl::isFrozen), and its stack gives a patch (stackGivesMesh is false).
bool ligoSelectsPatch(PIPELINE::MAX::BUILTIN::INode &node);

// ---------------------------------------------------------------------------------------------
// The instances of an instance group, as the instance group export takes them (CExportNel::buildInstanceGroup and
// getNelObjectName of the reference plugin). The object of a node is its base object through the derived objects and
// the XRef objects (XREFRESOLVE::baseObjectOf: XREFRESOLVE::configure is called first). The plugin evaluates the object
// at tick 0 for these (EvalWorldState(0) in getNelObjectName, and in the rule of getModifier), whatever the
// time it exports at: these read the classes and the stored values of the objects, which are those of every time. The
// instance group export and
// the Material Editor both ask these, so that what the editor shows as an instance is what the export writes. They are
// defined in max_scene_instances.cpp, apart from the sources of the shape process, which reads none of the rows they read.

// The object of the node is the NeL patch object of a landscape zone (CExportNel::isZone).
bool isZone(PIPELINE::MAX::BUILTIN::INode &node);

// CExportNel::isMesh: the object of the node converts to a mesh. Headless: a geometry object that is not the target of
// a light or a camera (the one geometry object of the graphics folder that converts to no mesh); with excludeCollision,
// not a node flagged as a collision mesh.
bool isMesh(PIPELINE::MAX::BUILTIN::INode &node, bool excludeCollision = true);

// The object of the node is the Dummy helper.
bool isDummy(PIPELINE::MAX::BUILTIN::INode &node);

// The object is the NeL particle system object (matched on the first part of its class id: the second part changes with
// every edit of the script).
bool isParticleSystemObject(PIPELINE::MAX::CSceneClass *object);

// The parameter block of a NeL particle system object: the first reference of the object that is a ParamBlock2, which
// the library decodes whatever the second part of the object's class id (CNelParticleSystem is registered with one of
// them); NULL when the object has none.
PIPELINE::MAX::BUILTIN::CParamBlock2 *particleSystemBlock(PIPELINE::MAX::CSceneClass *object);

// The file of the particle system an object holds: the constant text parameter 0 (CNelParticleSystem::ParamFileName) of
// its parameter block, as UTF-8 (CParamBlock2::getText: the stored 8-bit characters read as Windows-1252). False when
// the object has no such parameter, or one a controller drives.
bool particleSystemFile(PIPELINE::MAX::CSceneClass *object, std::string &file);

// The instance group export writes the node as an instance of the group it names (the test it makes in each of its
// passes over the nodes of a group): no accelerator (the two bits of the Accelerator are 0), no landscape patch, a mesh
// or a Dummy.
bool isInstanceGroupInstance(PIPELINE::MAX::BUILTIN::INode &node);

// CExportNel::getNelObjectName: the name of the shape of the instance the export writes for the node: of a particle
// system the file it holds without its folder; else the node's Instance shape (the node's name when it is empty); else
// the Instance shape of its object without its folder (the node's name when it is empty); else the node's name.
std::string instanceShapeName(PIPELINE::MAX::BUILTIN::INode &node);

// What an export says of a node it leaves out for a value it does not read at the time of the file (EValueAtTime thrown
// while the node is read): "a value it is made of is not read at the time of the file (<the reader's words>)", at the
// given frame when the scene was given one (--frame); the reader's words name a node only when it is another than the one
// said, node (a parent, a target), as the shape export says it of a node whose shape is not built.
std::string valueNotReadText(const PIPELINE::MAX::BUILTIN::EValueAtTime &e, const std::string &node);

// The Morpher modifier (PMAX_EXPORT_IDS::CLASSID_MORPHER): channel i (0 to MorpherChannels - 1) has its target node at
// reference MorpherFirstTarget + i and the controller of its factor at reference 0 of its reference i + 1 (a parameter
// block). The shape names a blend shape after the target node, the animations name the factor's track after it.
const uint MorpherChannels = 100;
const uint MorpherFirstTarget = 101;

// The first Morpher among modifiers (in the order of XREFRESOLVE::geometryObjectOfObj), NULL when none
PIPELINE::MAX::BUILTIN::CReferenceMaker *morpherAmong(const std::vector<PIPELINE::MAX::CSceneClass *> &mods);

// The Morpher of a node: the first among the modifiers of its object chain walked to the geometry (through its derived
// objects and the sources of XRef objects, as the shape build reads the node), NULL when none
PIPELINE::MAX::BUILTIN::CReferenceMaker *morpherOf(PIPELINE::MAX::BUILTIN::INode &node);

// The target node of a channel of a Morpher, NULL when the channel has none
PIPELINE::MAX::BUILTIN::INode *morphTarget(PIPELINE::MAX::BUILTIN::CReferenceMaker &morpher, uint channel);

// The parameter block of a channel of a Morpher (its reference 0 is the controller of the factor), NULL when none
PIPELINE::MAX::BUILTIN::CReferenceMaker *morphFactorBlock(PIPELINE::MAX::BUILTIN::CReferenceMaker &morpher, uint channel);

} /* namespace MAXSCENE */

#endif /* PIPELINE_MAX_EXPORT_COMMON_MAX_SCENE_H */

/* end of file */
