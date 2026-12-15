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
