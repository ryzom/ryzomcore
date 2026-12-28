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

#include "std3d.h"
#include "nel/misc/common.h"
#include "nel/3d/target_anim_ctrl.h"
#include "nel/3d/bone.h"
#include "nel/3d/skeleton_model.h"
#include "nel/3d/scene.h"

using namespace std;
using namespace NLMISC;

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D {


// ***************************************************************************
CTargetAnimCtrl::CTargetAnimCtrl()
{
	Mode= DirectionMode;
	WorldTarget= CVector::Null;
	EyePos= CVector::Null;
	// Default Direction to "LookBack".
	DefaultWorldDirection.set(0,0,1,0);
	MaxAngle= (float)Pi/3;
	MaxDownAngle= (float)Pi/2;
	MaxFatherAngle= 0.f;
	MaxAngularVelocity= (float)(2*Pi);
	SmoothTime= 0.f;
	_SmoothWeight[0]= _SmoothWeight[1]= 0.f;
	_FatherAngleWeight= 0.f;
	_LastFatherAngle= 0.f;
	_FatherAnglePart= 1.f;
	_TargetChangeWeight[0]= _TargetChangeWeight[1]= 0.f;
	_NewTarget= false;
	Enabled= true;
	_EnableToDisableTransition= false;
	_LastEnabled= true;
	_LastFrameId= 0;
}


// ***************************************************************************
CTargetAnimCtrl::~CTargetAnimCtrl()
{
}


// ***************************************************************************
void	CTargetAnimCtrl::computeTargetDirection(CBone *bone)
{
	// get the eye pos in world.
	CVector	worldEye= bone->getWorldMatrix()*EyePos;
	// get the world dir
	CVector	worldDir= (WorldTarget - worldEye).normed();
	// not too far down
	const float	horizontal= sqrtf(worldDir.x*worldDir.x + worldDir.y*worldDir.y);
	if(horizontal>0.f && atan2f(-worldDir.z, horizontal)>MaxDownAngle)
	{
		worldDir.z= -horizontal*tanf(MaxDownAngle);
		worldDir.normalize();
	}
	// get the associated quat
	CMatrix	mat;
	mat.setRot(CVector::I, worldDir, CVector::K);
	mat.normalize(CMatrix::YZX);
	CurrentWorldDirection= mat.getRot();
}


// ***************************************************************************
static CQuat	slerpClosest(const CQuat &from, CQuat to, float factor)
{
	to.makeClosest(from);
	CQuat	result= CQuat::slerp(from, to, factor);
	result.normalize();
	return result;
}


// ***************************************************************************
static float	shortestAngle(CQuat rotation)
{
	rotation.normalize();
	rotation.makeClosest(CQuat::Identity);
	return rotation.getAngle();
}


// ***************************************************************************
void	CTargetAnimCtrl::executeSmooth(CSkeletonModel *model, CBone *bone)
{
	// Only once per real frame, see execute()
	CScene	*scene= model->getOwnerScene();
	float	sceneDt= 0.f;
	if(scene->getFrameId() != _LastFrameId)
	{
		sceneDt= scene->getEllapsedTime();
		_LastFrameId= scene->getFrameId();
	}

	// Two low pass filters, one after the other: 95% is done after SmoothTime, with a slow start and a slow end.
	const float	factor= 1.f - expf(-4.744f*sceneDt/SmoothTime);

	if(Enabled)
	{
		if(Mode==TargetMode)
			computeTargetDirection(bone);
		// Nothing to see of the last direction: start with the new one.
		if(_SmoothWeight[1]<0.01f)
			_TargetChangeWeight[0]= _TargetChangeWeight[1]= 0.f;
		// Start from the last direction. It did not follow the target while the ctrl was disabled.
		else if(_NewTarget || !_LastEnabled)
		{
			_TargetChange= _SmoothDirection * CurrentWorldDirection.conjugate();
			_TargetChangeWeight[0]= _TargetChangeWeight[1]= 1.f;
		}
		_NewTarget= false;
		_TargetChangeWeight[0]-= _TargetChangeWeight[0]*factor;
		_TargetChangeWeight[1]+= (_TargetChangeWeight[0] - _TargetChangeWeight[1])*factor;
		_SmoothDirection= CurrentWorldDirection;
		if(_TargetChangeWeight[1]>0.001f)
			_SmoothDirection= slerpClosest(CQuat::Identity, _TargetChange, _TargetChangeWeight[1]) * CurrentWorldDirection;
	}
	_LastEnabled= Enabled;
	if(MaxFatherAngle>0.f)
		_LastFatherAngle= MaxFatherAngle;
	_FatherAngleWeight+= ((MaxFatherAngle>0.f ? 1.f : 0.f) - _FatherAngleWeight)*factor;

	_SmoothWeight[0]+= ((Enabled ? 1.f : 0.f) - _SmoothWeight[0])*factor;
	_SmoothWeight[1]+= (_SmoothWeight[0] - _SmoothWeight[1])*factor;
	if(!Enabled && _SmoothWeight[1]<0.001f)
		return;

	// The rotation from the bind pos in LocalSkeleton space, see execute()
	const CQuat	rootInvBP= model->Bones[0].getBoneBase().InvBindPos.getRot();
	const CQuat	defaultLSDirection= rootInvBP * DefaultWorldDirection;
	CQuat		wantedLSDirection= model->getWorldMatrix().getRot().conjugate() * _SmoothDirection;
	wantedLSDirection.makeClosest(defaultLSDirection);
	const CQuat	freeLSRotation= wantedLSDirection * defaultLSDirection.conjugate();
	CAngleAxis	angleAxis= freeLSRotation.getAngleAxis();
	clamp(angleAxis.Angle, -MaxAngle, MaxAngle);
	CQuat		wantedLSRotation;
	wantedLSRotation.setAngleAxis(angleAxis);

	CBone		*boneParent= bone->getFatherId()==-1 ? nullptr : &model->Bones[bone->getFatherId()];
	const CQuat	animLSRotation= getCurrentLSRotationFromBone(model, bone);

	// The limit from the father, which the animation can turn far from the skeleton
	if(boneParent && _FatherAngleWeight>0.001f)
	{
		const CQuat	invParentLSRotation= getCurrentLSRotationFromBone(model, boneParent).conjugate();
		const float	maxAngle= std::max(_LastFatherAngle, shortestAngle(animLSRotation * invParentLSRotation));
		// How far can it go from the animation to the target ?
		float	part= 1.f;
		if(shortestAngle(freeLSRotation * invParentLSRotation)>maxAngle)
		{
			part= 0.f;
			for(float step= 0.5f; step>0.005f; step*= 0.5f)
			{
				if(shortestAngle(slerpClosest(animLSRotation, freeLSRotation, part+step) * invParentLSRotation)<=maxAngle)
					part+= step;
			}
		}
		// Much faster to go back than to return: the bone is quiet when the father goes from side to side.
		const float	speed= part<_FatherAnglePart ? 2.f : 0.15f;
		_FatherAnglePart+= (part - _FatherAnglePart)*(1.f - expf(-4.744f*speed*sceneDt/SmoothTime));
		wantedLSRotation= slerpClosest(wantedLSRotation, slerpClosest(animLSRotation, freeLSRotation, _FatherAnglePart), _FatherAngleWeight);
	}

	// Blend with the animation
	const CQuat	rotation= slerpClosest(animLSRotation, wantedLSRotation, _SmoothWeight[1]);

	// get it in bone local space.
	const CQuat	boneBindPosInLS= rootInvBP * bone->getBoneBase().InvBindPos.getRot().conjugate();
	CQuat		localRot= rotation * boneBindPosInLS;
	if(boneParent)
		localRot= boneParent->getLocalSkeletonMatrix().getRot().conjugate() * localRot;
	localRot.normalize();

	// Compute the bone with it, then give back the rotation of the animation: the bone can be computed again before the
	// animation sets it.
	const CQuat	animRot= bone->getRotQuat();
	bone->setRotQuat(localRot);
	bone->compute(boneParent, model->getWorldMatrix(), nullptr);
	bone->setRotQuat(animRot);
}


// ***************************************************************************
void	CTargetAnimCtrl::execute(CSkeletonModel *model, CBone *bone)
{
	// no op if req not met
	if(!bone || !model || bone->getTransformMode()!=ITransformable::RotQuat)
		return;

	if(SmoothTime>0.f)
	{
		executeSmooth(model, bone);
		return;
	}

	// If the user changed the Enabled state, must do a transition.
	if(_LastEnabled!=Enabled)
	{
		_LastEnabled= Enabled;
		// if re-enable the control while completely disabled before
		if(Enabled && !_EnableToDisableTransition)
		{
			// set the LastLSRotation so that it match the current anim ones.
			_LastLSRotation= getCurrentLSRotationFromBone(model, bone);
		}
		// if disable the ctrl, then do a transition first
		if(!Enabled)
		{
			_EnableToDisableTransition= true;
		}
	}

	// If not enabled, and not in transition, no op.
	if( !Enabled && !_EnableToDisableTransition)
		return;

	// If Target mode, compute CurrentWorldDirection
	// ***********
	// NB: does need to compute direction if disabled (even if in transition)
	if(Mode==TargetMode && Enabled)
		computeTargetDirection(bone);


	// compute rotation to apply In LocalSkeleton Space
	// ***********
	CQuat		currentLSRotation;

	/* Get the Skeleton default WorldMatrix (bind pos). used later
		TRICK: to get the default Skeleton WorldMatrix, get it from Bone[0] (ie "Bip01")
		We cannot use the Default Pos/Rot of the skeleton model because of export bug (not exported...)
		So, since Bip01 as no Local Rot (yes, its true, exporter report all Bip01 rots on Skeleton),
		we are sure that Bip01 BindPos is the default Skeleton World Matrix.
	*/
	CQuat		rootInvBP= model->Bones[0].getBoneBase().InvBindPos.getRot();

	// If ctrl not enabled, take the LSRotation from the animation
	if(!Enabled)
	{
		currentLSRotation= getCurrentLSRotationFromBone(model, bone);
	}
	else
	{
		// Get the wanted direction in LocalSkeleton Space.
		CQuat		currentLSDirection;

		// Get the current wanted WorldDirection into LocalSkeleton space (hence using current skeleton WorldMatrix).
		CMatrix		toLSSpace= model->getWorldMatrix();
		currentLSDirection= toLSSpace.getRot().conjugate() * CurrentWorldDirection;

		// Get the default WorldDirection into LocalSkeleton space (hence using default skeleton WorldMatrix).
		CQuat		defaultLSDirection= rootInvBP * DefaultWorldDirection;

		/* get the rotation to apply to the bone when it is in bind Pos. If this quat is identity,
			then the bone will be in default (or bind) pos.
			It is in essence the "rotation to apply to defaultDirection in LS space, in order to get
			the wanted current direction in LS space".
			The makeClosest() is here just to ensure that the resulting angle<Pi (for clamp direction later)
		*/
		currentLSDirection.makeClosest(defaultLSDirection);
		currentLSRotation= currentLSDirection * defaultLSDirection.conjugate();
	}


	// Clamp direction, and smooth direction changes.
	// ***********
	// if not enabled, then LSRotation comes from the animation => do not clamp
	if(Enabled)
	{
		// to AngleAxis.
		CAngleAxis	angleAxis= currentLSRotation.getAngleAxis();
		// Clamp the angle
		clamp(angleAxis.Angle, -MaxAngle, MaxAngle);
		// back To Quat.
		currentLSRotation.setAngleAxis(angleAxis);
	}

	// get the dt of the scene. Only accumulate once per real frame (avoid double in stereo).
	// The scene's own time, whatever kinds of animation its animate() names: the controller turns the bone toward the
	// direction its owner gives, with the skeleton that its owner animates
	CScene	*scene= model->getOwnerScene();
	float	sceneDt;
	if(scene->getFrameId() != _LastFrameId)
	{
		sceneDt= scene->getEllapsedTime();
		_LastFrameId= scene->getFrameId();
	}
	else
	{
		sceneDt= 0.f;
	}
	float	maxDeltaAngle= MaxAngularVelocity*sceneDt;
	// get the quat that change from LastRotation to CurrentRotation
	CQuat	rotMod= _LastLSRotation.conjugate() * currentLSRotation;
	// compute how many rotation we are allowed to do.
	float	rotModAngle= (float)fabs(rotMod.getAngle());
	bool	rotSpeedClamped= false;
	if(rotModAngle)
	{
		float	factor= (float)fabs(maxDeltaAngle) / rotModAngle;
		// If cannot do all the rotation this frame
		if(factor<1)
		{
			// then slerp between last and current rotation
			currentLSRotation.makeClosest(_LastLSRotation);
			currentLSRotation= CQuat::slerp(_LastLSRotation, currentLSRotation, factor);
			rotSpeedClamped= true;
		}
	}

	// if the rotation has not been clamped for speed consideration, and if !Enabed, it's mean we have ended
	// the transition => no more compute next time
	if(!Enabled && !rotSpeedClamped)
		_EnableToDisableTransition= false;

	// bkup last rotation
	_LastLSRotation= currentLSRotation;

	// Apply the weighted Rotation to the bone
	// ***********
	// Get the bone Bind Pos in LocalSkeleton space (hence using Default Skeleton WorldMatrix)
	CQuat	boneBindPosInWorld= bone->getBoneBase().InvBindPos.getRot().conjugate();
	CQuat	boneBindPosInLS= rootInvBP * boneBindPosInWorld;
	// rotate it to match our wanted direction.
	boneBindPosInLS= currentLSRotation * boneBindPosInLS;

	// get it in bone local space.
	// get the Bone Parent LocalSkeletonMatrix
	CBone	*boneParent= bone->getFatherId()==-1 ? nullptr : &model->Bones[bone->getFatherId()];
	CQuat	currentLocalQuat;
	if(!boneParent)
		currentLocalQuat= boneBindPosInLS;
	else
	{
		// compute the rotation to apply, in local space
		CQuat		qp= boneParent->getLocalSkeletonMatrix().getRot();
		currentLocalQuat= qp.conjugate() * boneBindPosInLS;
	}

	// set the new LocalRotQuat
	bone->setRotQuat(currentLocalQuat);
	// and recompute the bone (but without AnimCtrl of course :) )
	bone->compute(boneParent, model->getWorldMatrix(), nullptr);

}


// ***************************************************************************
CQuat	CTargetAnimCtrl::getCurrentLSRotationFromBone(CSkeletonModel *model, CBone *bone)
{
	// get the current rotation matrix (qmat) of this bone, in LS space
	CQuat	currentLSRot= bone->getLocalSkeletonMatrix().getRot();

	// get the default bindPos (qb) rotation of this bone, in LS space.
	CQuat	boneBindPosInWorld= bone->getBoneBase().InvBindPos.getRot().conjugate();
	CQuat	rootInvBP= model->Bones[0].getBoneBase().InvBindPos.getRot();
	CQuat	boneBindPosInLS= rootInvBP * boneBindPosInWorld;

	// The rotation (qrot) is computed such that qmat= qrot * qb
	currentLSRot.makeClosest(boneBindPosInLS);
	return currentLSRot * boneBindPosInLS.conjugate();
}



} // NL3D
