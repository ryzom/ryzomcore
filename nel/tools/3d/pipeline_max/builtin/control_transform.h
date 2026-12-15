/**
 * \file control_transform.h
 * \brief CControlPRS, CControlLookAt
 * \date 2026-07-17
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * Typed classes for the two builtin node-transform controllers (superclass 0x9008
 * ControlTransform): PRS (0x2005) and LookAt (0x2006).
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

#ifndef PIPELINE_CONTROL_TRANSFORM_H
#define PIPELINE_CONTROL_TRANSFORM_H
#include <nel/misc/types_nl.h>

// STL includes

// NeL includes

// Project includes
#include "reference_target.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

/**
 * \brief CControlTransformBase
 * \date 2026-07-17
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * Shared machinery for the typed node-transform controllers: claims the controller's known own
 * chunks head-first in file order (after CReferenceTarget's reference wiring), stopping at the
 * first unrecognized id so unknown chunks stay orphaned pass-through; all claimed chunks are
 * re-emitted verbatim in original order by build() — the CControlKeyFramerBase discipline. The
 * raw bytes stay authoritative (no authoring direction), so roundtrip is byte-exact by
 * construction.
 *
 * Corpus-established layout: PRS carries 0x7230 (4 B) + 0x7231 (4 B) on every instance,
 * 5 instances add a trailing 0x2535 (4 B); LookAt carries 0x7230 + 0x7231 then 0x0100 (4 B)
 * + 0x0201 (1 B), and an empty 0x0110 after them when its axis is flipped (none in the corpus).
 * Claimed verbatim; the LookAt's three are read by CControlLookAt::axisSettings, the others are
 * not decoded.
 */
class CControlTransformBase : public CReferenceTarget
{
public:
	CControlTransformBase(CScene *scene);
	virtual ~CControlTransformBase() NL_OVERRIDE;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual void toStringLocal(std::ostream &ostream, const std::string &pad = "", uint filter = 0) const NL_OVERRIDE;

	//! \name Sub-controller value at the time of the file
	//! Resolve a reference slot to a typed keyframer and evaluate it at the time of the file
	//! (CControlKeyFramerBase::{pos,rot,scale,float}Value, which throws EValueAtTime where the
	//! file does not give it). Returns false when the slot is empty or its controller
	//! is not a typed keyframer; no non-keyframer sub-controller carries a default-value chunk
	//! (0x2501/0x2503/0x2504/0x2505) anywhere in the corpus, so there is deliberately no
	//! raw-chunk fallback.
	//@{
	bool slotPosValue(uint slot, float out[3]) const;
	bool slotRotValue(uint slot, float out[4]) const;
	bool slotScaleValue(uint slot, float out[7]) const;
	bool slotFloatValue(uint slot, float &out) const;
	//@}

	/// An own chunk the controller claimed, NULL when it has none of that id
	const IStorageObject *claimedChunk(uint16 id) const;
	/// The bytes of an own chunk the controller claimed (a leaf), NULL when it has none of that id
	const std::vector<uint8> *claimedLeaf(uint16 id) const;

protected:
	/// Own chunk ids this controller class claims (claim loop stops at the first id not in the
	/// set — anything after stays orphaned verbatim).
	virtual bool isKnownChunkId(uint16 id) const = 0;

	// inherited
	virtual IStorageObject *createChunkById(uint16 id, bool container) NL_OVERRIDE;

private:
	/// Chunks claimed off the orphan list head, in original file order; re-emitted verbatim.
	TStorageObjectContainer m_Claimed;

}; /* class CControlTransformBase */

/**
 * \brief CControlPRS
 * \date 2026-07-17
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * "Position/Rotation/Scale" (0x2005, superclass 0x9008), the default node TM controller.
 * Reference slots (corpus-wide: always 3): 0 = position, 1 = rotation, 2 = scale
 * sub-controller. Rotation controller values are stored in the INVERSE convention relative to
 * the node-TM rotation (see max_scene.h for the consumer-side compose); that convention
 * belongs to the consumer's math, not to this class.
 */
class CControlPRS : public CControlTransformBase
{
public:
	CControlPRS(CScene *scene);
	virtual ~CControlPRS() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;

	//! \name Sub-controller slots (refs 0/1/2)
	//@{
	CReferenceMaker *positionController() const { return getReference(0); }
	CReferenceMaker *rotationController() const { return getReference(1); }
	CReferenceMaker *scaleController() const { return getReference(2); }
	//@}

	//! \name Values at the time of the file (typed keyframer eval; false when a slot is not a typed keyframer)
	//@{
	bool posValue(float out[3]) const { return slotPosValue(0, out); }
	bool rotValue(float out[4]) const { return slotRotValue(1, out); }
	bool scaleValue(float out[7]) const { return slotScaleValue(2, out); }
	//@}

protected:
	virtual bool isKnownChunkId(uint16 id) const NL_OVERRIDE;

}; /* class CControlPRS */

typedef CSceneClassDesc<CControlPRS> CControlPRSClassDesc;
extern const CControlPRSClassDesc ControlPRSClassDesc;

/**
 * \brief CControlLookAt
 * \date 2026-07-17
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * "Look At" (0x2006, superclass 0x9008) — the target-following node TM controller (target
 * lights/cameras). Reference slots (corpus-wide: always 4): 0 = target NODE, 1 = position,
 * 2 = roll (float), 3 = scale sub-controller. The rotation is computed from the target at
 * evaluation time (the SDK's GetRotationController is NULL) — there is no rotation slot.
 */
class CControlLookAt : public CControlTransformBase
{
public:
	CControlLookAt(CScene *scene);
	virtual ~CControlLookAt() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;

	//! \name Sub-controller slots (refs 0/1/2/3)
	//@{
	/// The target node (dynamic_cast to INode at the consumer; always a Node in the corpus).
	CReferenceMaker *targetNode() const { return getReference(0); }
	CReferenceMaker *positionController() const { return getReference(1); }
	CReferenceMaker *rollController() const { return getReference(2); }
	CReferenceMaker *scaleController() const { return getReference(3); }
	//@}

	//! \name Values at the time of the file (typed keyframer eval; false when a slot is not a typed keyframer)
	//@{
	bool posValue(float out[3]) const { return slotPosValue(1, out); }
	bool rollValue(float &out) const { return slotFloatValue(2, out); }
	bool scaleValue(float out[7]) const { return slotScaleValue(3, out); }
	//@}

	/// The settings of the controller, as the probe P_lookat found them stored for each value it set: chunk 0x0100 (4 bytes)
	/// the axis that turns toward the target (0 X, 1 Y, 2 Z); chunk 0x0201 (1 byte, 0 or 1) whether the target is also the
	/// up node; and whether the axis is flipped (its positive side toward the target, else its negative side): an empty
	/// chunk 0x0110 after them, which the controller holds only when it is. Every Look At of the graphics folders holds axis
	/// 2, not flipped, the target not the up node: the settings the modelling program gives the controller of a target
	/// camera, a target light and a tape measure, whose -Z axis turns toward the target. False when chunk 0x0100 or 0x0201 is
	/// missing or has another size, 0x0201 holds another value, 0x0110 is not empty, or the controller holds a chunk of its
	/// own that the class does not know (the claim stopped at it: it could hold a setting).
	bool axisSettings(uint32 &axis, bool &flip, bool &upNode) const;

protected:
	virtual bool isKnownChunkId(uint16 id) const NL_OVERRIDE;

}; /* class CControlLookAt */

typedef CSceneClassDesc<CControlLookAt> CControlLookAtClassDesc;
extern const CControlLookAtClassDesc ControlLookAtClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_CONTROL_TRANSFORM_H */

/* end of file */
