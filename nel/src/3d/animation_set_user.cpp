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

#include "nel/3d/animation_set_user.h"
#include "nel/3d/driver_user.h"

#include "nel/misc/class_registry.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{

// ***************************************************************************

CAnimationSetUser::CAnimationSetUser(CDriverUser *owner, NLMISC::IStream &f)
{
	nlassert(owner);
	_Owner = owner;

	nlassert((uint)UAnimationSet::NotFound == (uint)CAnimationSet::NotFound);

	// create a smartptred animation set. DO NOT Allow header compression, cause serial()
	_AnimationSet = new CAnimationSet(false);

	// A stream the animation set refuses (damaged, or not written by the build of NeL), or with a track of a class this build
	// does not have, gives a set of no animation, as an empty file, rather than ending the program
	std::string reason;
	try
	{
		_AnimationSet->serial(f);
	}
	catch (const NLMISC::EStream &e)
	{
		reason = e.what();
	}
	catch (const NLMISC::ERegistry &e)
	{
		reason = e.what();
	}
	if (!reason.empty())
	{
		nlwarning("ASSET ERROR: the animation set file '%s' does not read and is not loaded: %s", f.getStreamName().c_str(), reason.c_str());
		_AnimationSet = new CAnimationSet(false);
	}
}

// ***************************************************************************

uint CAnimationSetUser::addSkeletonWeight(const char *fileName, const char *skelName)
{
	CUniquePtr<CSkeletonWeight> skeletonWeight(new CSkeletonWeight);

	// Read it (the file as addAnimation finds it)
	NLMISC::CIFile file;
	std::string path = NLMISC::CPath::lookup(fileName, false);
	if (path.empty())
		path = fileName;
	if (!file.open(path))
		return UAnimationSet::NotFound;
	// A file the skeleton weight refuses (damaged) is not added, as one that cannot be opened
	try
	{
		file.serial(*skeletonWeight);
	}
	catch (const NLMISC::EStream &e)
	{
		nlwarning("ASSET ERROR: the skeleton weight file '%s' does not read and is not loaded: %s", path.c_str(), e.what());
		return UAnimationSet::NotFound;
	}
	return _AnimationSet->addSkeletonWeight(skelName, skeletonWeight.release());
}

// ***************************************************************************

uint CAnimationSetUser::addAnimation(const char *fileName, const char *animName, bool displayMissingFileWarning)
{
	// Allocate an animation
	CUniquePtr<CAnimation> anim(new CAnimation);

	// Read it
	NLMISC::CIFile file;
	std::string path = NLMISC::CPath::lookup(fileName, false, displayMissingFileWarning);
	if (path.empty())
		path = fileName;
	if (file.open(path))
	{
		// A file its animation refuses (damaged, or not written by the build of NeL), or with a track of a class this build
		// does not have, is not added, as one that cannot be opened, rather than ending the program
		std::string reason;
		try
		{
			// Serial the animation
			file.serial(*anim);
		}
		catch (const NLMISC::EStream &e)
		{
			reason = e.what();
		}
		catch (const NLMISC::ERegistry &e)
		{
			reason = e.what();
		}
		if (!reason.empty())
		{
			nlwarning("ASSET ERROR: the animation file '%s' does not read and is not loaded: %s", path.c_str(), reason.c_str());
			return UAnimationSet::NotFound;
		}

		// Add the animation
		uint id = _AnimationSet->addAnimation(animName, anim.release());

		// Return id
		return id;
	}
	else return UAnimationSet::NotFound;
}

// ***************************************************************************

UAnimation *CAnimationSetUser::getAnimation (uint animationId)
{

	return _AnimationSet->getAnimation (animationId);
}

// ***************************************************************************

const CAnimationSet* CAnimationSetUser::getAnimationSet () const
{

	return _AnimationSet;
}

// ***************************************************************************
void CAnimationSetUser::setAnimationSampleDivisor(uint sampleDivisor)
{
	_AnimationSet->setAnimationSampleDivisor(sampleDivisor);
}

// ***************************************************************************
uint CAnimationSetUser::getAnimationSampleDivisor() const
{
	return _AnimationSet->getAnimationSampleDivisor();
}

// ***************************************************************************
void CAnimationSetUser::build ()
{

	// build
	_AnimationSet->build ();

	// and preload all SSS shapes that can be spawned during animation
	nlassert(_Owner->getDriver() && _Owner->getShapeBank());
	_AnimationSet->preloadSSSShapes(*_Owner->getDriver(), ((CShapeBankUser*)_Owner->getShapeBank())->_ShapeBank);
}


} // NL3D
