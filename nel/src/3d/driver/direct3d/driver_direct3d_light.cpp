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

#include "stddirect3d.h"

#include "nel/3d/vertex_buffer.h"
#include "nel/3d/light.h"
#include "nel/3d/index_buffer.h"
#include "nel/misc/rect.h"
#include "nel/3d/viewport.h"
#include "nel/3d/scissor.h"
#include "nel/3d/u_driver.h"

#include "driver_direct3d.h"

#ifdef DEBUG_NEW
#define new DEBUG_NEW
#endif

using namespace std;
using namespace NLMISC;

namespace NL3D
{

// ***************************************************************************
const D3DLIGHTTYPE  RemapLightTypeNeL2D3D[3]=
{
	D3DLIGHT_DIRECTIONAL,	// CLight::DirectionalLight
	D3DLIGHT_POINT,			// CLight::PointLight
	D3DLIGHT_SPOT,			// CLight::SpotLight
};


// ***************************************************************************
void CDriverD3D::setLight (uint8 index, const CLight &light)
{
	H_AUTO_D3D(CDriverD3D_setLight);
	// bkup real light, for lightmap dynamic lighting purpose
	if(index==0)
	{
		_UserLight0= light;
		// because the D3D setup change, must dirt lightmap rendering
		_LightMapDynamicLightDirty= true;
		// _UserLight0 is no longer a light of the table
		m_UserLight0Slot.Valid = false;
	}

	setLightInternal(index, light);
}


// ***************************************************************************
void CDriverD3D::enableLight (uint8 index, bool enable)
{
	H_AUTO_D3D(CDriverD3D_enableLight);
	// User call => set the User flag
	if(index<MaxLight)
	{
		_UserLightEnable[index]= enable;
	}

	// enable the light in D3D
	enableLightInternal(index, enable);

	// because the D3D setup has changed, must dirt lightmap rendering
	_LightMapDynamicLightDirty= true;
}

static const float sqrtFLT_MAX = (float) sqrtf(FLT_MAX);

// ***************************************************************************
void CDriverD3D::setLightInternal (uint8 index, const CLight &light)
{
	H_AUTO_D3D(CDriverD3D_setLightInternal);
	nlassert (_DeviceInterface);
	if (index<MaxLight)
	{
		// The slot no longer holds what setLights() set it up with, unless setLights() is the caller
		m_LightTableSlot[index].Valid = false;
		++m_NbSetupLightCall;

		// Ref on the state
		D3DLIGHT9 &lightRef = _LightCache[index].Light;
		lightRef.Type = RemapLightTypeNeL2D3D[light.getMode ()];
		// A spot whose cutoff is a half turn or more has no cone, as a cutoff of 180 degrees in legacy OpenGL: a
		// point light, whose exponent does not matter
		if (light.getMode() == CLight::SpotLight && light.getCutoff() >= (float)NLMISC::Pi)
			lightRef.Type = D3DLIGHT_POINT;
		NL_D3DCOLORVALUE_RGBA(lightRef.Diffuse, light.getDiffuse());
		NL_D3DCOLORVALUE_RGBA(lightRef.Specular, light.getSpecular());
		NL_D3DCOLORVALUE_RGBA(lightRef.Ambient, light.getAmbiant());
		CVector vect = light.getPosition();
		NL_D3DVECTOR_VECTOR (lightRef.Position, vect);
		vect = light.getDirection();
		NL_D3DVECTOR_VECTOR (lightRef.Direction, vect);
		lightRef.Range = sqrtFLT_MAX;
		lightRef.Falloff = 1;
		lightRef.Attenuation0 = light.getConstantAttenuation();
		lightRef.Attenuation1 = light.getLinearAttenuation();
		lightRef.Attenuation2 = light.getQuadraticAttenuation();
		if (lightRef.Type == D3DLIGHT_SPOT)
		{
			// The cutoff of CLight is the angle between the axis of the spot and the edge of its cone, as OpenGL's;
			// Phi and Theta are the whole angles of the cones of D3DLIGHT9, and the light falls off between them
			// as the power Falloff of (cos - cos(Phi / 2)) / (cos(Theta / 2) - cos(Phi / 2))
			const float cutoff = light.getCutoff();
			const float exponent = light.getExponent();
			if (cutoff >= (float)(NLMISC::Pi / 2))
			{
				// A cone of a half space with no inner cone falls off as cos to the power Falloff: the spot exponent
				// of OpenGL, exactly. The spots of a scene are such (CPointLight::setupDriverLight).
				lightRef.Phi = (float)NLMISC::Pi;
				lightRef.Theta = 0.f;
				lightRef.Falloff = exponent;
			}
			else if (exponent <= 0.f)
			{
				// No falloff, as an exponent of 0 in OpenGL: the whole light up to the edge of the cone. Falloff 0 makes
				// the light between the two cones the whole one (an inner cone as wide as the outer one has no light
				// between them to give)
				lightRef.Phi = 2.f * cutoff;
				lightRef.Theta = 0.f;
				lightRef.Falloff = 0.f;
			}
			else
			{
				// The cone of OpenGL, with an inner cone where its light is still 0.9 of the one on the axis and a
				// linear falloff to the edge, where the light of OpenGL ends at once. This comes near the spot of
				// OpenGL and is not the same: Direct3D 9 falls off between two cones, OpenGL as the cosine to the power
				// of the exponent up to one cone, and no Falloff of Direct3D gives that curve with an edge (the driver
				// test bounds the difference, see caseBound)
				lightRef.Phi = 2.f * cutoff;
				const float hotSpotAngle = (float)acos(exp(log(0.9) / exponent));
				lightRef.Theta = std::min(2.f * hotSpotAngle, lightRef.Phi);
			}
		}
		else
		{
			lightRef.Phi = (float) NLMISC::Pi * 0.5f;
			lightRef.Theta = (float) NLMISC::Pi * 0.25f;
		}

		// Settings touched
		_LightCache[index].SettingsTouched = true;
		_LightCache[index].FollowsCamera = true;

		// Touch only if enabled
		if (_LightCache[index].Enabled)
			touchRenderVariable (&_LightCache[index]);
	}
}

// ***************************************************************************
void CDriverD3D::lightsFollowCamera()
{
	H_AUTO_D3D(CDriverD3D_lightsFollowCamera);
	// A light keeps its position in the world, the device has it relative to the camera position: as a
	// light set up again, which the device gets at the next draw when the light is enabled
	for (uint i = 0; i < MaxLight; ++i)
	{
		CLightState &light = _LightCache[i];
		if (light.FollowsCamera && !light.SettingsTouched)
		{
			light.SettingsTouched = true;
			if (light.Enabled)
				touchRenderVariable(&light);
		}
	}
}

// ***************************************************************************
void CDriverD3D::enableLightInternal (uint8 index, bool enable)
{
	H_AUTO_D3D(CDriverD3D_enableLightInternal);
	nlassert (_DeviceInterface);
	if (index<MaxLight)
	{
		if (_LightCache[index].Enabled != enable)
		{
			_LightCache[index].Enabled = enable;
			_LightCache[index].EnabledTouched = true;
			touchRenderVariable (&_LightCache[index]);
		}
	}
}

// ***************************************************************************
uint32 CDriverD3D::setDiagnostics(uint32 options)
{
	const uint32 supported = DiagnosticFewerLights | DiagnosticNoPixelShaders | DiagnosticLateOcclusionQueries | DiagnosticRefuseVertexPrograms;
	m_Diagnostics = options & supported;
	return supported;
}

// ***************************************************************************
uint CDriverD3D::getMaxLight () const
{
	H_AUTO_D3D(CDriverD3D_getMaxLight);
	return _MaxLight;
}

// ***************************************************************************
void CDriverD3D::enableLightTableMode(bool enable)
{
	H_AUTO_D3D(CDriverD3D_enableLightTableMode);
	_LightTableMode = enable;
}

// ***************************************************************************
void CDriverD3D::setLightTableSize(uint count)
{
	H_AUTO_D3D(CDriverD3D_setLightTableSize);
	_LightTable.resize(count);
	// An entry that is added again later may be another light
	forgetLightTableEntries(count, ~0u);
}

// ***************************************************************************
void CDriverD3D::setLightTableEntry(uint index, const CLight &light)
{
	H_AUTO_D3D(CDriverD3D_setLightTableEntry);
	if (index < _LightTable.size())
	{
		_LightTable[index] = light;
		forgetLightTableEntries(index, index + 1);
	}
}

// ***************************************************************************
void CDriverD3D::forgetLightTableEntries(uint first, uint end)
{
	for (uint i = 0; i < MaxLight; ++i)
	{
		CLightTableSlot &slot = m_LightTableSlot[i];
		if (slot.Valid && (uint)slot.TableIndex >= first && (uint)slot.TableIndex < end)
			slot.Valid = false;
	}
	if (m_UserLight0Slot.Valid && (uint)m_UserLight0Slot.TableIndex >= first && (uint)m_UserLight0Slot.TableIndex < end)
		m_UserLight0Slot.Valid = false;
}

// ***************************************************************************
void CDriverD3D::forgetLightTableSlots()
{
	for (uint i = 0; i < MaxLight; ++i)
		m_LightTableSlot[i].Valid = false;
	m_UserLight0Slot.Valid = false;
}

// ***************************************************************************
void CDriverD3D::setLights(
    const sint16 *tableIndices,
    const uint8 *factors,
    uint numLights,
    uint numPerPixelLights,
    NLMISC::CRGBA ambient,
    bool attenuationInFactors)
{
	H_AUTO_D3D(CDriverD3D_setLights);

	// A slot that holds what it would be set up with is left as it is: a model with the lights of the model
	// before costs comparisons only. Whatever else sets up a slot (setLightInternal, the effects) or changes
	// an entry of the table it holds (setLightTableEntry, setLightTableSize) clears its Valid. The enable
	// states are compared with those of the render state cache, which other calls also change.
	bool changed = false;
	// the lights of the device, which getMaxLight() tells the engine: the slots after them are never enabled
	const uint maxLight = _MaxLight;
	const uint count = min(numLights, maxLight);

	for (uint i = 0; i < count; ++i)
	{
		sint16 tableIndex = tableIndices[i];
		if (tableIndex < 0 || tableIndex >= (sint16)_LightTable.size())
		{
			if (_UserLightEnable[i] || _LightCache[i].Enabled)
			{
				enableLightInternal(uint8(i), false);
				_UserLightEnable[i] = false;
				changed = true;
			}
			continue;
		}

		if (!_UserLightEnable[i] || !_LightCache[i].Enabled)
		{
			_UserLightEnable[i] = true;
			enableLightInternal(uint8(i), true);
			changed = true;
		}

		CLightTableSlot &slot = m_LightTableSlot[i];
		if (slot.Valid && slot.TableIndex == tableIndex && slot.Factor == factors[i] && slot.AttenuationInFactors == attenuationInFactors
		    && (i != 0 || slot.Ambient == ambient))
			continue;

		// Get raw light from table
		const CLight &rawLight = _LightTable[tableIndex];

		// Apply factor modulation
		uint ufactor = factors[i];
		ufactor += ufactor >> 7; // expand 0..255 to 0..256

		// the colours are opaque, as the ones of CPointLight::setupDriverLight
		CRGBA slotAmbient(0, 0, 0, 255);
		CRGBA diffuse(0, 0, 0, 255);
		CRGBA specular(0, 0, 0, 255);

		// the ambient of slot 0 is the one of the object, the other lights add their own
		if (i == 0)
			slotAmbient = ambient;
		else
			slotAmbient.modulateFromuiRGBOnly(rawLight.getAmbiant(), ufactor);

		diffuse.modulateFromuiRGBOnly(rawLight.getDiffuse(), ufactor);
		specular.modulateFromuiRGBOnly(rawLight.getSpecular(), ufactor);

		// Build modulated CLight
		CLight modLight;
		CLight::TLightMode mode = rawLight.getMode();

		if (mode == CLight::DirectionalLight)
		{
			modLight.setupDirectional(slotAmbient, diffuse, specular, rawLight.getDirection());
		}
		else if (attenuationInFactors)
		{
			// the factor holds the attenuation by distance and cone: a point light without attenuation
			modLight.setupPointLight(slotAmbient, diffuse, specular, rawLight.getPosition(), CVector::Null, 1, 0, 0);
		}
		else if (mode == CLight::SpotLight)
		{
			modLight.setupSpotLight(slotAmbient, diffuse, specular,
				rawLight.getPosition(), rawLight.getDirection(),
				rawLight.getExponent(), rawLight.getCutoff(),
				rawLight.getConstantAttenuation(),
				rawLight.getLinearAttenuation(),
				rawLight.getQuadraticAttenuation());
		}
		else
		{
			modLight.setupPointLight(slotAmbient, diffuse, specular,
				rawLight.getPosition(), CVector::Null,
				rawLight.getConstantAttenuation(),
				rawLight.getLinearAttenuation(),
				rawLight.getQuadraticAttenuation());
		}

		setLightInternal(uint8(i), modLight);
		slot.Valid = true;
		slot.TableIndex = tableIndex;
		slot.Factor = factors[i];
		slot.AttenuationInFactors = attenuationInFactors;
		slot.Ambient = ambient;
		changed = true;

		// Track user state for setupLightMapDynamicLighting restore
		if (i == 0)
		{
			_UserLight0 = modLight;
			m_UserLight0Slot = slot;
		}
	}

	// Disable remaining lights
	for (uint i = count; i < maxLight; ++i)
	{
		if (_UserLightEnable[i] || _LightCache[i].Enabled)
		{
			_UserLightEnable[i] = false;
			enableLightInternal(uint8(i), false);
			changed = true;
		}
	}

	// The lightmap lighting sets its light up again over a setup that changed
	if (changed)
		_LightMapDynamicLightDirty = true;
}

// ***************************************************************************
void CDriverD3D::setAmbientColor (CRGBA color)
{
	H_AUTO_D3D(CDriverD3D_setAmbientColor);
	setRenderState(D3DRS_AMBIENT, NL_D3DCOLOR_RGBA(color));
}


// ***************************************************************************
void CDriverD3D::setLightMapDynamicLight (bool enable, const CLight& light)
{
	H_AUTO_D3D(CDriverD3D_setLightMapDynamicLight);
	// just store, for future setup in lightmap material rendering
	_LightMapDynamicLightEnabled= enable;
	_LightMapDynamicLight= light;
	_LightMapDynamicLightDirty= true;
}


// ***************************************************************************
void			CDriverD3D::setupLightMapDynamicLighting(bool enable)
{
 H_AUTO_D3D(CDriverD3D_setupLightMapDynamicLighting);
	// start lightmap dynamic lighting
	if(enable)
	{
		// disable all lights but the 0th.
		for(uint i=1;i<_MaxLight;++i)
			enableLightInternal(uint8(i), false);

		// if the dynamic light is really enabled
		if(_LightMapDynamicLightEnabled)
		{
			// then setup and enable
			setLightInternal(0, _LightMapDynamicLight);
			enableLightInternal(0, true);
		}
		// else just disable also the light 0
		else
		{
			enableLightInternal(0, false);
		}

		// ok it has been setup
		_LightMapDynamicLightDirty= false;
	}
	// restore old lighting
	else
	{
		// restore the light 0
		setLightInternal(0, _UserLight0);
		// which is again the light of the table that setLights() set it up with, if it was one
		m_LightTableSlot[0] = m_UserLight0Slot;

		// restore all standard light enable states
		for(uint i=0;i<_MaxLight;++i)
			enableLightInternal(uint8(i), _UserLightEnable[i]);
	}
}

// ***************************************************************************
uint32 CDriverD3D::profileSetupedLights() const
{
	return m_NbSetupLightCall;
}



} // NL3D

