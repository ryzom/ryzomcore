// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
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





#include "stdpch.h"
#include "dir_light_setup.h"
#include "nel/georges/u_form_elm.h"


//-----------------------------------------------
CDirLightSetup::CDirLightSetup() :
							Ambiant(0, 0, 0),
							Diffuse(255, 255, 255),
							Specular(0, 0, 0),
							Direction(1.f, 0.f, 0.f)
{
}

//-----------------------------------------------
void CDirLightSetup::blend(const CDirLightSetup &setup0, const CDirLightSetup &setup1, float blendFactor)
{
	uint uiFactor = (uint) (256.f * blendFactor);
	Ambiant.blendFromui(setup0.Ambiant, setup1.Ambiant, uiFactor);
	Diffuse.blendFromui(setup0.Diffuse, setup1.Diffuse, uiFactor);
	Specular.blendFromui(setup0.Specular, setup1.Specular, uiFactor);
	Direction = (blendFactor * setup0.Direction + (1.f - blendFactor) * setup1.Direction).normed();
}

//-----------------------------------------------
void CDirLightSetup::modulate(float level)
{
	uint uiLevel = (uint) (256.f * level);
	Ambiant.modulateFromui(Ambiant, uiLevel);
	Diffuse.modulateFromui(Diffuse, uiLevel);
	Specular.modulateFromui(Specular, uiLevel);
}

//-----------------------------------------------
static bool buildLightColor(const NLGEORGES::UFormElm &item, const std::string &name, NLMISC::CRGBA &dest)
{
	return item.getValueByName(dest.R, name + ".R")
	    && item.getValueByName(dest.G, name + ".G")
	    && item.getValueByName(dest.B, name + ".B")
	    && item.getValueByName(dest.A, name + ".A");
}

//-----------------------------------------------
bool CDirLightSetup::build(const NLGEORGES::UFormElm &item)
{
	// Values are read by path, so a part that no form of the chain holds takes the default of its type,
	// as for any other value of a sheet.
	CDirLightSetup setup;
	if (!item.getValueByName(setup.Direction.x, "Direction.X")
	    || !item.getValueByName(setup.Direction.y, "Direction.Y")
	    || !item.getValueByName(setup.Direction.z, "Direction.Z")
	    || !buildLightColor(item, "Ambiant", setup.Ambiant)
	    || !buildLightColor(item, "Diffuse", setup.Diffuse)
	    || !buildLightColor(item, "Specular", setup.Specular))
		return false;

	*this = setup;
	return true;
}
