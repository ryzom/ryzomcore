/**
 * \file biped_anim.h
 * \brief Biped animation-key decode + evaluation, for the animation export, and the pose of the bipeds of a scene at a time
 * (bipedPoseAt), for what has to be placed under one.
 *
 * The biped stores its animation on the Biped (0x9155) system object as per-keytrack chunk
 * pairs (data chunk, time chunk). Decoded 2026-07-06 against direct-reference .anim exports;
 * see pipeline_max_design.md §10c for the full keytrack chunk map, record layouts and the
 * evaluation model. Summary:
 *
 *   0x012c/d horizontal  (COM xy; rec 10 floats: pos Y-up at [0..2])
 *   0x012e/f turn        (COM rot; hdr 3, rec 13: quat Y-up Max-conv at [4..7])
 *   0x0130/1 vertical    (COM z; TWO banks, hdr 1 each, rec 13: z at [2])
 *   0x0132/3 pelvis      (hdr 3, rec 7: quat at [0..3]; world = COM * Rx(pi)*conj(s)*(-.5,-.5,.5,-.5))
 *   0x0134/5 R arm       (hdr 4, rec 110)   0x0136/7 L arm
 *   0x0138/9 R leg       (hdr 4, rec 110)   0x013a/b L leg
 *   0x013c/d spine       (hdr 4, rec 10: 9*, 9 angles)
 *   0x013e/f head        (hdr 3, rec 12: quat4, 0,0,0, 3*, neck a1,a2,a3)
 *   0x0142/3 tail        (hdr 4, rec 10: 9*, 9 angles)
 *   0x0147/8 pony1       (hdr 4, rec 7: 6*, 6 angles)
 *   0x0149/a pony2       (like pony1)
 *
 * Limb record (110 floats): [0] hinge angle (elbow/knee), [1] ballistic tension, [2..5] upper
 * quat (COM-relative), [9]/[10] clavicle (a, b-delta) on arms, [11] pivot int, [12] IK blend,
 * [14..16]+1 end-effector pos body(COM Y-up), [18..20]+1 end-effector pos WORLD (Y-up),
 * [22..24] unit pole vector (Y-up; mid-bone direction ⊥ upper→end — decoded 2026-07-09),
 * [28..31] foot/hand quat, [46+10k..49+10k] finger/toe base delta quat,
 * [54+10k],[55+10k] bend angles, [109] ikAnkleTension (0..1; last float — pinned 2026-07-09
 * via version 9 residual-probe --diff-rig on c_ankle_t0/t05/t1; +legShift on 4-link legs).
 * ([50+10k..53+10k] etc are caches — ignore.)
 *
 * Time chunk: hdr 7 dwords (count, ?, ?, ?, ?, trackType, ?), then count x 10 dwords:
 * (time_ticks, index, p0..p4, tens, cont, bias) — TCB in the modelling program's UI units (25 = default);
 * tail/pony time recs are 26 dwords (per-link TCB param sets), times still at [0].
 *
 * Interpolation: per-channel TCB in STORED space (Max/NeL TCB formulas — see NeL track_tcb.h —
 * with the biped boundary rule tanFrom(first) = (1-t)(v1-v0), tanTo(last) = (1-t)(vlast-vprev)),
 * quats via squad on the raw stored key quats, then per-frame conversion with the time-varying
 * frames (COM/pelvis/parent).
 *
 * IK in-betweens (legs): planted intervals (ikBlend 1 at BOTH interval keys) evaluate through the
 * PIVOT-CONSTRAINED model decoded 2026-07-08 against the fy_hof_a_course direct reference (see
 * pipeline_max_design.md §10r): the record tail carries per-key foot-pivot state — [98] = the
 * 0-based ikPivotIndex, [101..103] = the active pivot's world position at this key's pose (Y-up),
 * [105..107] = the PREVIOUS key's pivot re-expressed at this key's pose (equal to [101..103] when
 * the pivot didn't change); [12] = IK blend, [11] = the Body/Object space flag (2 = object/world
 * on the corpus plants), [25] = join-to-previous-IK-key. Per contiguous run of same-pivot planted
 * intervals (a "session"), the pivot's world position follows a TCB vec3 spline through its
 * per-key positions (the biped boundary rule at session ends; a 2-knot session degenerates to
 * lerp), and the ankle is slaved to the foot rotation channel through the rigid pivot arm:
 * ankle(t) = W(t) - R_foot(t)·pLocal. A hard 2-bone thigh/calf solve places the ankle there
 * (exact no-op at keys by construction — the knots are computed from the channel state at key
 * times). The per-interval coverage gate (the D-window), the session release-break, the terminal
 * pB-handoff knot, and the in-plant foot rotation rule are documented at their implementation
 * sites and in §10r; the rule set was corpus-arbitrated over six full sweeps. Blend transitions
 * (0->1, 1->0) evaluate pure channel-FK (corpus-verified). Data-gated: keys without recorded
 * pivot positions (scripted / body-space keys, the version 9 datasets) keep the previous behavior.
 * The residual open item is the true in-plant foot rotation (solver-derived in the reference;
 * the key-yaw composition here is the measured best interpolation). PMB_BIPED_IK=0 forces pure
 * FK for A/B; 1/2 are the older superseded experiments; PMB_BIPED_IK_ROT / PMB_BIPED_IK_ARMS
 * select rotation-rule and arm-pin variants. Arm-pin is default ON (§10s-quat/cinq): palm-pivot
 * + space + stored-pA path gate + correction + static-plant-drop + COM-yaw-session-drop;
 * small-D uses single-fold + midFlip/locFlip; large-path (stored pA travel > 10 cm + ≥4 knots
 * — coup_fort weapon plants) uses dual-fold reach-first with FK hand rotation when FK wrist
 * miss > 6.5 cm (moderate-miss holds stay on the stored upper/hinge path — residual last-plant
 * coup_fort_03); Full world squad is A/B-only via PMB_BIPED_IK_ROT=full. Pole vector [22..24]
 * twists the solved chain onto the stored elbow/knee plane (env-gated). ikAnkleTension
 * ([109]) is decoded into m_ChAnkleTension but not yet applied (corpus ≈0; Max GT for
 * Object-space plant × tension still pending). PMB_BIPED_IK_ARMS=0 forces legs-only for A/B.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Grok 4.5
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

#ifndef PIPELINE_MAX_EXPORT_COMMON_BIPED_ANIM_H
#define PIPELINE_MAX_EXPORT_COMMON_BIPED_ANIM_H

#include <nel/misc/types_nl.h>
#include <nel/misc/vector.h>
#include <nel/misc/vectord.h>
#include <nel/misc/quat.h>

#include <map>
#include <string>
#include <vector>

#include "biped_rig.h"
#include "biped_frames.h"

namespace BIPANIM {

// Double-precision quaternion (x,y,z,w), standard column-vector convention.
struct QuatD
{
	double x, y, z, w;
	QuatD() : x(0), y(0), z(0), w(1) { }
	QuatD(double x_, double y_, double z_, double w_) : x(x_), y(y_), z(z_), w(w_) { }
	QuatD(const NLMISC::CQuat &q) : x(q.x), y(q.y), z(q.z), w(q.w) { }
	NLMISC::CQuat toFloat() const { return NLMISC::CQuat((float)x, (float)y, (float)z, (float)w); }
};

QuatD qMul(const QuatD &a, const QuatD &b);
QuatD qConj(const QuatD &q);
QuatD qNorm(const QuatD &q);
NLMISC::CVectorD qRotate(const QuatD &q, const NLMISC::CVectorD &v);
QuatD qAxisAngle(const NLMISC::CVectorD &axis, double angle);

// The operations of QuatD for the helpers of biped_frames.h
struct SQuatDOps
{
	typedef QuatD TQuat;
	typedef double TScalar;
	static QuatD make(double x, double y, double z, double w) { return QuatD(x, y, z, w); }
	static QuatD axisAngle(double x, double y, double z, double angle) { return qAxisAngle(NLMISC::CVectorD(x, y, z), angle); }
	static QuatD mul(const QuatD &a, const QuatD &b) { return qMul(a, b); }
	static QuatD norm(const QuatD &q) { return qNorm(q); }
};

// One keyframe channel with Max-style TCB interpolation (see header comment).
struct TCBScalarKey { sint32 Time; double Value; float Tens, Cont, Bias, EaseTo, EaseFrom; };
struct TCBScalarChannel
{
	std::vector<TCBScalarKey> Keys;
	std::vector<double> TanFrom, TanTo;
	// Toe BEND channels cosine-ease like the toe base quats (b_fk_toebend) — see TCBQuatChannel.
	bool CosineEase;
	TCBScalarChannel() : CosineEase(false) { }
	void compile();
	double eval(double timeTicks) const;
	bool empty() const { return Keys.empty(); }
	sint32 firstTime() const { return Keys.front().Time; }
	sint32 lastTime() const { return Keys.back().Time; }
};

struct TCBQuatKey { sint32 Time; QuatD Quat; float Tens, Cont, Bias, EaseTo, EaseFrom; };
struct TCBQuatChannel
{
	std::vector<TCBQuatKey> Keys;
	std::vector<QuatD> A, B; // squad control points
	// Finger/toe BASE delta channels interpolate with per-segment cosine ease + slerp, ignoring
	// the TCB params entirely (zero slope through every key) — pinned by the differential anim
	// dataset's a_fk_toe (angle = 25 deg * sin^2(pi*u/2) exact at every quarter frame).
	bool CosineEase;
	TCBQuatChannel() : CosineEase(false) { }
	void compile();
	QuatD eval(double timeTicks) const;
	bool empty() const { return Keys.empty(); }
};

// Vector channel = 3 scalar channels sharing times/params.
struct TCBVec3Channel
{
	TCBScalarChannel X, Y, Z;
	void compile() { X.compile(); Y.compile(); Z.compile(); }
	NLMISC::CVectorD eval(double t) const { return NLMISC::CVectorD(X.eval(t), Y.eval(t), Z.eval(t)); }
	bool empty() const { return X.empty(); }
};

// One parsed keytrack: raw records + times + TCB params.
struct SBipKeyTrack
{
	std::vector<sint32> Times;
	std::vector<std::vector<float> > Recs;   // rec_size floats per key
	std::vector<float> Tens, Cont, Bias;     // internal units (-1..1)
	std::vector<float> EaseTo, EaseFrom;     // 0..1 (UI 0..50 / 50)
	bool empty() const { return Times.empty(); }
};

// All keytracks of one biped system object.
struct SBipAnimKeys
{
	SBipKeyTrack Horizontal, Turn, Vertical, Pelvis;
	SBipKeyTrack ArmR, ArmL, LegR, LegL;
	SBipKeyTrack Spine, Head, Tail, Pony1, Pony2;
	// Union of key ranges (ticks) over the keytracks of the EXISTING BipDriven bones — the COM
	// (BIPBODY) controller contributes nothing, matching the reference's buildBipedInformation
	// (its h/v/t keys are invisible to IKeyControl; verified against fy_hof_co_fus_tir, whose
	// turn/vertical tracks run past every limb track yet the reference range stops at the
	// limbs). false when no track has keys.
	bool HasRange;
	sint32 RangeMin, RangeMax;
	SBipAnimKeys() : HasRange(false), RangeMin(0), RangeMax(0) { }
};

// Parse the keytracks off a rig's system object. g_rig-independent (reads sys directly).
void parseBipAnimKeys(PIPELINE::MAX::CSceneClass *sys, SBipAnimKeys &out);

// Evaluated transform of one node at one time.
struct SBipNodeState
{
	QuatD WorldRot;
	NLMISC::CVectorD WorldPos; // only valid when HasPos
	bool HasPos;
	SBipNodeState() : HasPos(false) { }
};

// Per-rig animation evaluator. Built from the figure-time bone walk (PMAX_RIG) + parsed keys.
class CBipedAnimEval
{
public:
	// bones: figure-time walk output (Bone::Node / Bone::WorldTM set). rigSys: the 0x9155 object.
	// overrideKeys: evaluate these keys instead of parsing the system object's keytracks — the
	// animation-authoring passes (biped_author.cpp) iterate candidate key sets against the same
	// evaluator math without touching the scene. NULL = parse from rigSys (the export path).
	// The evaluator keeps rigSys, the nodes of bones and rig by address (every evalAt reads rig): they must outlive
	// it (bones and boneOfNode themselves are read in the constructor only). The rigs of
	// PMAX_RIG::g_bipedRigs do not outlive a later figure-time walk, which clears that map: an evaluator used after
	// another walk is built on a rig of its own.
	CBipedAnimEval(PIPELINE::MAX::CSceneClass *rigSys, PMAX_RIG::SBipedRig &rig,
	               const std::vector<PMAX_RIG::Bone> &bones,
	               const std::map<PIPELINE::MAX::BUILTIN::INode *, size_t> &boneOfNode,
	               const SBipAnimKeys *overrideKeys = nullptr);

	// Evaluate every biped node of this rig at the given time (ticks). Results keyed by INode*.
	// Nodes without animation keys stay at their figure pose.
	void evalAt(double timeTicks, std::map<PIPELINE::MAX::BUILTIN::INode *, SBipNodeState> &out);

	const SBipAnimKeys &keys() const { return m_Keys; }

	// One contiguous run of planted leg intervals sharing an active pivot (see header comment).
	// Intervals whose in-between behavior the model can't claim revert to channel-FK by simply
	// not being covered: the RELEASE interval (a small vertically-dominant pivot ascent on the
	// run's final same-pivot interval — zo_hof_marche's stride release evaluates near-FK in the
	// reference) and the pB-unrecorded HANDOFF interval (idx changes but the old pivot's motion
	// into the change key isn't recorded — fy_hom_strafe_gauche's landing; the reference is
	// near-FK there too, and any target error explodes through the knee near full extension).
	struct SPivotInterval
	{
		sint32 T0, T1;               // covered tick span (one keyframe interval)
		NLMISC::CVectorD M0, M1;     // endpoint feather (ankle-FK minus model; ~0 normally)
		// Arms only (§10s-cinq): true when the STORED pivot (pA) travels > 10 cm across the
		// interval — a deliberate multi-key weapon path (coup_fort 0.3–2 m). Distinct from
		// W-channel D (can exceed 5 cm on hand-rot holds / locomotion even when pA is fixed)
		// and from borderline 5–10 cm slides (l2m_to_walk). Legs leave this false.
		bool LargePath;
		SPivotInterval() : T0(0), T1(0), LargePath(false) { }
	};
	struct SPivotSession
	{
		TCBVec3Channel W;            // the active pivot's world-position channel (NeL space)
		NLMISC::CVectorD PLocal;     // pivot offset in the foot frame
		std::vector<SPivotInterval> Intervals;
	};
	// Per-side foot rotation channels for planted intervals. The stored foot quats are COM-relative
	// snapshots; the FK rule (interpolate stored, compose with the time-varying COM(t)) is exact on
	// FK intervals but drags a planted foot along with the moving body (fy_hof_co_l2m_coup_fort's
	// 32-frame plant: the FK-composed foot swings 0.30 rad while the reference stays put;
	// fy_hom_emot_a_cheer 0.45 -> 0.013 under a world-space channel). A pure WORLD-space
	// interpolation over-corrects the opposite way on net turns: the planted foot genuinely swivels
	// with a half-turn (fy_hom_a_demitour_go: world-squad 0.75 off). The shipped default therefore
	// interpolates BOTH parts from the keys: the COM's yaw (world-Z twist) as its own key channel,
	// composed with the yaw-frame foot residual channel — R(t) = yawKeys(t)·yawFrame(t). At keys
	// exact; between keys the foot follows the KEY-interpolated body turn but none of the live COM
	// wobble (the live-yaw variant injected the gait/gesture pelvis twist into planted feet). The
	// true in-plant foot rotation is solver-derived (the reference's mid-plant foot passes OUTSIDE
	// the geodesic of its own keys — Character Studio's loose-ankle response to the leg state),
	// left as the documented open item; see pipeline_max_design.md §10r.
	// PMB_BIPED_IK_ROT: yaw (default: key-yaw composition) | full | run | off.
	struct SFootWorldRot
	{
		TCBQuatChannel Yaw;                   // yaw-frame residual, knots at every key (default)
		// The COM yaw itself as an UNWRAPPED ANGLE channel (default composition): interpolating
		// the yaw as quats hits the double cover on large per-key turn steps (a >90° step's
		// shorter arc goes the wrong way around — fy_hof_co_mn_demitourgauche's half-turn put the
		// planted foot 0.69 off); the unwrapped scalar follows the turn's actual direction.
		TCBScalarChannel YawAngle;
		TCBQuatChannel Full;                  // knots at every key (world quats)
		std::vector<TCBQuatChannel> Runs;     // knots per planted run (world quats)
		std::vector<sint32> RunT0, RunT1;     // run spans
	};

private:
	struct SNodeInfo
	{
		PIPELINE::MAX::BUILTIN::INode *Node;
		PIPELINE::MAX::BUILTIN::INode *Parent;
		bool IsCom;
		bool HasIdLink;
		uint32 Id, Link;
		// figure-time data
		QuatD FigWorldRot;
		NLMISC::CVectorD FigWorldPos;
		QuatD FigLocalRot;
		NLMISC::CVectorD FigLocalPos;
	};

	PIPELINE::MAX::CSceneClass *m_Sys;
	PMAX_RIG::SBipedRig *m_Rig;
	SBipAnimKeys m_Keys;
	std::vector<SNodeInfo> m_Nodes; // walk order (parents before children)
	std::map<PIPELINE::MAX::BUILTIN::INode *, size_t> m_NodeIdx;

	// figure-frame constants
	QuatD m_FigComRot;
	NLMISC::CVectorD m_FigComPos;
	std::string m_ComNodeName; // for multi-biped-file diagnostics (PMB_ANIM_DUMP_VERTFALLBACK/HORZFALLBACK)
	// figure pelvis state — thigh positions anchor to the pelvis frame (the node hierarchy
	// differs by era: fresh version 9 rigs parent thighs to the lowest spine link).
	QuatD m_FigPelvisRot;
	NLMISC::CVectorD m_FigPelvisPos;
	bool m_HaveFigPelvis;

	// compiled channels (lazy)
	TCBVec3Channel m_ChHorizontal;    // Y-up stored (x, y_up, z_up)
	TCBScalarChannel m_ChVertical;    // z (Y-up [2])
	// The COM turn: the stored record carries BOTH the quat [4..7] and the SIGNED TURN ANGLE [1]
	// (s_k == AxisAngle(Y-up, -angle_k) exactly on pure turns). Interpolating the quat alone is
	// wrong for large per-segment turns: the angle is the authoritative winding (a >150° segment
	// interpolates through the angle's own TCB — fy_hof_demitour_go's 162° swing put the exported
	// COM 0.73 off mid-segment under the quat squad — and the stored angle wraps at ±180°, so the
	// channel unwraps it). Decomposition: s(t) = AxisAngle(Y, -angleCh(t)) · residCh(t), with the
	// residual (the non-pure-turn part, identity on flat rigs) still a quat channel.
	TCBScalarChannel m_ChTurnAngle;
	TCBQuatChannel m_ChTurnResid;
	bool m_HaveTurn;             // decomposition active (else m_ChTurn quat squad)
	TCBQuatChannel m_ChTurn;     // plain quat squad (the ordinary-step default)
	TCBQuatChannel m_ChPelvis;
	TCBQuatChannel m_ChUpper[2];      // [0]=R, [1]=L  (limb rec [2..5])
	TCBScalarChannel m_ChHinge[2];    // elbow
	TCBQuatChannel m_ChEnd[2];        // hand
	TCBScalarChannel m_ChClavA[2], m_ChClavB[2];
	TCBQuatChannel m_ChLegUpper[2];   // thigh
	TCBScalarChannel m_ChLegHinge[2]; // knee
	TCBScalarChannel m_ChLegAnkle[2]; // horse ankle (4-link legs)
	TCBQuatChannel m_ChLegEnd[2];     // foot
	TCBScalarChannel m_ChIkBlend[2][2];   // [arm/leg][side]
	TCBVec3Channel m_ChIkTarget[2][2];    // world end-effector pos (Y-up stored)
	// Limb pole / elbow-knee plane direction from record [22..24] (unit, Y-up stored → NeL in
	// the channel). Corpus-validated as the mid-bone pole vector (⊥ shoulder/hip→end), not the
	// plane normal — ~0.95·pole on plant keys. Used to twist the 2-bone solve about the reach
	// axis so the mid bone tracks Character Studio's swivel, not just the FK-inherited plane.
	TCBVec3Channel m_ChPole[2][2];        // [arm/leg][side], NeL space unit vectors
	// ikAnkleTension limb record [109] (+legShift). Decoded; not applied to the solve yet —
	// residual-probe body-space plants showed zero eval effect; Object-space re-run pending.
	TCBScalarChannel m_ChAnkleTension[2]; // [0]=R leg, [1]=L leg
	std::vector<TCBScalarChannel> m_ChSpineAng, m_ChTailAng, m_ChPony1Ang, m_ChPony2Ang, m_ChNeckAng;
	TCBQuatChannel m_ChHead;
	std::vector<TCBQuatChannel> m_ChFingerBase[2], m_ChToeBase[2];
	std::vector<TCBScalarChannel> m_ChFingerBend[2], m_ChToeBend[2];

	// pivot-constrained end-effector IK (see header comment); built lazily on first evalAt.
	// [limb][side]: limb 0 = arm (wrist-pin case only, pLocal ~ 0 — the stored arm end-effector
	// space varies per file and is undecoded, but a zero pivot arm is space-independent),
	// limb 1 = leg (the full pivot model). Side 0 = R, 1 = L.
	std::vector<SPivotSession> m_PivotSessions[2][2];
	SFootWorldRot m_FootWorldRot[2]; // legs only
	SFootWorldRot m_HandWorldRot[2]; // arms (PMB_BIPED_IK_ARMS): same yaw-frame decomposition as
	                                 // the legs, applied to the planted hand so it does not ride
	                                 // the moving COM (the §10r item-7 leg fix generalized).
	bool m_PivotSessionsBuilt;

	void buildChannels();
	// The pure channel-FK evaluation (everything except the IK pass).
	void evalFkAt(double timeTicks, std::map<PIPELINE::MAX::BUILTIN::INode *, SBipNodeState> &out);
	// The IK pass over the FK result (mode-dependent; see PMB_BIPED_IK).
	void applyIk(double timeTicks, std::map<PIPELINE::MAX::BUILTIN::INode *, SBipNodeState> &out);
	void buildPivotSessions();
	void applyPivotIk(double timeTicks, std::map<PIPELINE::MAX::BUILTIN::INode *, SBipNodeState> &out);
	static void quatChannelFrom(const SBipKeyTrack &tr, int off, TCBQuatChannel &out);
	static void scalarChannelFrom(const SBipKeyTrack &tr, int off, TCBScalarChannel &out);
};

/// The bipeds of a scene as they stand at a time (in ticks): the world matrix of every part, from the keys of the biped as the
/// animation export evaluates them, or from its figure where it has none, as the modelling program's node matrices (rows, a
/// scale of one). For a reader that has to place a node linked under a part. Not in world: a biped whose center of mass is
/// linked under a node of the scene, which rides that node (sampleBipedSubtree of the animation export), and the footsteps.
/// The rig state of PMAX_RIG is put aside for the walk it needs, and is as it was afterwards.
void bipedPoseAt(PIPELINE::MAX::CSceneClassContainer *ssc, sint32 ticks, std::map<PIPELINE::MAX::BUILTIN::INode *, MAXMATH::Matrix3M> &world);

} /* namespace BIPANIM */

#endif /* PIPELINE_MAX_EXPORT_COMMON_BIPED_ANIM_H */

/* end of file */
