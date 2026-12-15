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
#include "nel/3d/ps_attrib_maker_helper.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

namespace NL3D
{

// ***********************************************************************************
void CPSInputType::serial(NLMISC::IStream &f)
{
	f.serialEnum(InputType);
	if (f.isReading())
		checkPSReadEnum(f, (uint32)InputType, (uint32)attrClampedSquareLOD + 1, "an input of an attribute");
	switch (InputType)
	{
	case attrUserParam:
		f.serial(UserParamNum);
		// (the running system reads the user parameter of the index: CParticleSystem::getUserParam)
		if (f.isReading() && UserParamNum >= MaxPSUserParam)
			throw NLMISC::EStream(f, NLMISC::toString("particle system: an input of an attribute reads the user parameter %u, and a system has %u", UserParamNum, MaxPSUserParam));
		break;
	default: break;
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<uint32>::serial(NLMISC::IStream &f)
{
	CPSAttribMakerMemoryBase<uint32>::serial(f);
	if (f.isReading())
	{
		if (_T.getSize() != 0)
		{
			_MinValue = _MaxValue = _T[0];
			for(uint k = 1; k < _T.getSize(); ++k)
			{
				_MinValue = std::min(_MinValue, _T[k]);
				_MaxValue = std::max(_MaxValue, _T[k]);
			}
		}
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<uint32>::newElement(const CPSEmitterInfo &info)
{
	CPSAttribMakerMemoryBase<uint32>::newElement(info);
	if (_T.getSize() > 1)
	{
		_MinValue = std::min(_MinValue, _T.back());
		_MaxValue = std::max(_MaxValue, _T.back());
	}
	else
	{
		_MinValue = _MaxValue = _T[0];
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<sint32>::serial(NLMISC::IStream &f)
{
	CPSAttribMakerMemoryBase<sint32>::serial(f);
	if (f.isReading())
	{
		if (_T.getSize() != 0)
		{
			_MinValue = _MaxValue = _T[0];
			for(uint k = 1; k < _T.getSize(); ++k)
			{
				_MinValue = std::min(_MinValue, _T[k]);
				_MaxValue = std::max(_MaxValue, _T[k]);
			}
		}
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<sint32>::newElement(const CPSEmitterInfo &info)
{
	CPSAttribMakerMemoryBase<sint32>::newElement(info);
	if (_T.getSize() > 1)
	{
		_MinValue = std::min(_MinValue, _T.back());
		_MaxValue = std::max(_MaxValue, _T.back());
	}
	else
	{
		_MinValue = _MaxValue = _T[0];
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<float>::serial(NLMISC::IStream &f)
{
	CPSAttribMakerMemoryBase<float>::serial(f);
	if (f.isReading())
	{
		if (_T.getSize() != 0)
		{
			_MinValue = _MaxValue = _T[0];
			for(uint k = 1; k < _T.getSize(); ++k)
			{
				_MinValue = std::min(_MinValue, _T[k]);
				_MaxValue = std::max(_MaxValue, _T[k]);
			}
		}
	}
}

// ***********************************************************************************
void CPSAttribMakerMemory<float>::newElement(const CPSEmitterInfo &info)
{
	CPSAttribMakerMemoryBase<float>::newElement(info);
	if (_T.getSize() > 1)
	{
		_MinValue = std::min(_MinValue, _T.back());
		_MaxValue = std::max(_MaxValue, _T.back());
	}
	else
	{
		_MinValue = _MaxValue = _T[0];
	}
}


} // NL3D
