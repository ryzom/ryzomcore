// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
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

#ifndef NL_TARGET_ANIM_CTRL_H
#define NL_TARGET_ANIM_CTRL_H

#include "nel/misc/types_nl.h"
#include "nel/misc/matrix.h"
#include "nel/misc/quat.h"
#include "nel/3d/anim_ctrl.h"


namespace NL3D {


// ***************************************************************************
/**
 * AnimCtrl used to constraint a bone to follow a target, either given by Position or Direction. Typical use for Head control
 *	Use TargetMode is better than computing Direction from Previous rendered Bone WorldMatrix (one frame late).
 *	The ctrl support AngleBlocking, and MaxBoneAngularSpeed (avoid strange head pop).
 *	The Bone must be in RotQuat mode, else the ctrl does nothing.
 * \author Lionel Berenguier
 * \author Nevrax France
 * \date 2003
 */
class CTargetAnimCtrl : public IAnimCtrl
{
public:

	enum TMode	{TargetMode=0, DirectionMode, NumMode};

public:
	/// Target controled or direction controled. Default to DirectionMode
	TMode				Mode;

	/// \name Target and Direction specific
	// @{
	/// For TargetMode, the world Position of the target.
	NLMISC::CVector		WorldTarget;
	/// For TargetMode only, the Pos of eyes relative to the bone controlled. Default to (0,0,0)
	NLMISC::CVector		EyePos;
	/// For DirectionMode, the WorldRotation to apply to the bone. NB: modified in execute() if TargetMode
	NLMISC::CQuat		CurrentWorldDirection;
	// @}

	/// \name Common
	// @{
	/** This enable or disable the ctrl. When disabled or enabled, the ctrl ensure
	 *	that the movement does not "pop", respecting MaxAngularVelocity. Default to true.
	 */
	bool				Enabled;
	/// This give The World Orientation when the Mesh is in bind Pos (default to "LookBack").
	NLMISC::CQuat		DefaultWorldDirection;
	///	The Maximum angle of rotation that can be performed between the Default Direction and Current Direction. Default to Pi/3
	float				MaxAngle;
	/// For TargetMode, the Maximum angle down, from the horizontal. MaxAngle limits it too. Default to Pi/2 (no other limit)
	float				MaxDownAngle;
	/** For SmoothTime only: if not 0, the Maximum angle between the bone and its father, in place of MaxAngle. The animation of
	 *	the bone can go over it, and the ctrl can then go as far. The bone does not follow each move of the father at the
	 *	limit: it goes back quickly towards the animation, and returns slowly. Default to 0.
	 */
	float				MaxFatherAngle;
	/// The Maximum Angular Velocity the ctrl can perform. Default to 2*Pi per second.
	float				MaxAngularVelocity;
	/** If not 0, the ctrl does not turn at MaxAngularVelocity: it blends with the animation of the bone in this time (sec), with
	 *	a slow start and a slow end, and goes from one target to another in the same way (see newTarget). Between the changes it
	 *	follows the target without a delay, whatever the skeleton does. Default to 0.
	 */
	float				SmoothTime;
	// @}


public:
	/// Constructor
	CTargetAnimCtrl();
	virtual ~CTargetAnimCtrl() NL_OVERRIDE;

	/// Called at compute() time.
	virtual	void		execute(CSkeletonModel *model, CBone *bone) NL_OVERRIDE;

	/// For SmoothTime: to call when the target or the mode changes, to go smoothly to the new one.
	void				newTarget() { _NewTarget= true; }


private:

	/// The last rotation computed (in LocalSkeleton Space). Used to smooth transition
	NLMISC::CQuat		_LastLSRotation;

	/// Last frame id when rotation was accumulated (avoid double-accumulation in stereo)
	uint64				_LastFrameId;

	/// This tells that a Enable/Disable transition is in progress.
	bool				_LastEnabled;
	bool				_EnableToDisableTransition;

	/// For SmoothTime: the blend with the animation (0 to 1), after one and two low pass filters.
	float				_SmoothWeight[2];
	/// For SmoothTime: the blend from MaxAngle (0) to MaxFatherAngle (1), and the last MaxFatherAngle.
	float				_FatherAngleWeight;
	float				_LastFatherAngle;
	/// For SmoothTime: the part of the way from the animation to the target allowed by MaxFatherAngle.
	float				_FatherAnglePart;
	/// For SmoothTime: the last world direction, and what is left (1 to 0) of the angle between the last target and this one.
	NLMISC::CQuat		_SmoothDirection;
	NLMISC::CQuat		_TargetChange;
	float				_TargetChangeWeight[2];
	bool				_NewTarget;

	NLMISC::CQuat		getCurrentLSRotationFromBone(CSkeletonModel *model, CBone *bone);

	/// The direction of the target in the world, for TargetMode.
	void				computeTargetDirection(CBone *bone);
	/// execute() with SmoothTime.
	void				executeSmooth(CSkeletonModel *model, CBone *bone);
};


} // NL3D


#endif // NL_TARGET_ANIM_CTRL_H

/* End of target_anim_ctrl.h */
