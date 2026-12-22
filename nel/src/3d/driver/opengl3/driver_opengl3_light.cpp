// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2013  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
// Copyright (C) 2014  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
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

#include "stdopengl3.h"

#include "driver_opengl3.h"
#include "driver_opengl3_uniform_buffer.h"
#include "nel/3d/light.h"

#include <cmath>

namespace NL3D {
namespace NLDRIVERGL3 {

// ***************************************************************************
uint	CDriverGL3::getMaxLight () const
{
	H_AUTO_OGL(CDriverGL3_getMaxLight)
	// return MaxLight=8.
	return MaxLight;
}


// ***************************************************************************
void	CDriverGL3::setLight (uint8 num, const CLight& light)
{
	H_AUTO_OGL(CDriverGL3_setLight)
	// bkup real light, for lightmap dynamic lighting purpose
	if (num==0)
	{
		_UserLight0= light;
		// because the GL setup change, must dirt lightmap rendering
		_LightMapDynamicLightDirty= true;
	}

	setLightInternal(num, light);
}


CLight	CDriverGL3::getLight (uint8 num)
{
	return _UserLight[ num ];
}


// ***************************************************************************
// The mode that the programs light a light with: a spot whose cutoff is a half turn or more has no cone, as a cutoff
// of 180 degrees in legacy OpenGL and in Direct3D (CDriverD3D::setLightInternal), and is lit as a point light, whose
// exponent does not matter
static CLight::TLightMode programLightMode(const CLight &light)
{
	const CLight::TLightMode mode = light.getMode();
	if (mode == CLight::SpotLight && light.getCutoff() >= (float)NLMISC::Pi)
		return CLight::PointLight;
	return mode;
}

// ***************************************************************************
float spotCutoffCos(const CLight &light)
{
	// The cutoff of a spot is the angle between its axis and the edge of its cone (CLight::setCutoff). One between a
	// quarter and a half turn is a half space: legacy OpenGL takes no such cutoff (GL_SPOT_CUTOFF is [0, 90] or 180
	// degrees, CDriverGL::setLightInternal clamps it to 90), and the widest cone of Direct3D is a half space
	// (CDriverD3D::setLightInternal). A half turn or more is no cone (programLightMode).
	return cosf(std::min(light.getCutoff(), (float)(NLMISC::Pi / 2)));
}

// ***************************************************************************
void	CDriverGL3::setLightInternal(uint8 num, const CLight& light)
{
	H_AUTO_OGL(CDriverGL3_setLightInternal)
	// Check light count is good
	// nlassert(num < MaxLight);

	// Set the light
	if (num < MaxLight)
	{
		// GL light number
		GLenum lightNum = (GLenum)(GL_LIGHT0+num);

		// Get light mode
		CLight::TLightMode mode = programLightMode(light);

		// Copy the mode
		_LightMode[num] = mode;
		_UserLight[num] = light;
		_UserLightUBODirty = true;
		touchLightVP(num);

		// Set the position
		if ((mode == CLight::DirectionalLight) || (mode == CLight::SpotLight))
		{
			// Get the direction of the light
			_WorldLightDirection[num] = light.getDirection();
		}

		if (mode != CLight::DirectionalLight)
		{
			// Get the position of the light
			_WorldLightPos[num] = light.getPosition();
		}

		if (mode == CLight::SpotLight)
		{
			// Get the exponent of the spot
			float exponent = light.getExponent();

			// Get the cutoff of the spot
			float cutoff = 180.f * (light.getCutoff() / (float)NLMISC::Pi);

		}

	}
}

// ***************************************************************************
void	CDriverGL3::enableLight(uint8 num, bool enable)
{
	H_AUTO_OGL(CDriverGL3_enableLight)

	// User call => set the User flag (preserved across setupLightMapDynamicLighting)
	if (num < MaxLight)
		_UserLightEnable[num] = enable;

	// enable the light internally
	enableLightInternal(num, enable);

	// because the GL setup has changed, must dirt lightmap rendering
	_LightMapDynamicLightDirty = true;
}

bool	CDriverGL3::isLightEnabled (uint8 num)
{
	if (num < MaxLight)
		return _UserLightEnable[num];

	return false;
}


// ***************************************************************************
void	CDriverGL3::enableLightInternal(uint8 num, bool enable)
{
	H_AUTO_OGL(CDriverGL3_enableLightInternal)
	// Check light count is good
	// nlassert(num < MaxLight);

	// Set internal/active light enable state (analogous to _DriverGLStates.enableLight in original GL driver).
	// Does NOT modify _UserLightEnable — that's only set by the public enableLight() API.
	if (num < MaxLight)
	{
		_LightEnable[num] = enable;
		_UserLightUBODirty = true;
		touchLightVP(num);
	}
}


// ***************************************************************************
uint	CDriverGL3::getMaxLightTableSize() const
{
	// Must match nlLights[] array size in GLSLBuiltinHeader (runtime-determined)
	return _MaxLightTableSize;
}

// ***************************************************************************
void	CDriverGL3::enableLightTableMode(bool enable)
{
	H_AUTO_OGL(CDriverGL3_enableLightTableMode)
	if (_LightTableMode != enable)
	{
		// Each mode has a light block of its own, which keeps its lights while the other
		// mode draws. The table mode sets user lights and their enable states for every
		// object (setLights): the block of the user lights is compared with them when
		// the mode without a table draws again.
		_UserLightUBODirty = true;
	}
	_LightTableMode = enable;
}

// ***************************************************************************
void	CDriverGL3::setLightTableSize(uint count)
{
	H_AUTO_OGL(CDriverGL3_setLightTableSize)
	_LightTable.resize(count);
	_LightTableDirty = true;
}

// ***************************************************************************
void	CDriverGL3::setLightTableEntry(uint index, const CLight &light)
{
	H_AUTO_OGL(CDriverGL3_setLightTableEntry)
	if (index < _LightTable.size())
	{
		_LightTable[index] = light;
		_LightTableDirty = true;
	}
}

// ***************************************************************************
void CDriverGL3::setLights(
    const sint16 *tableIndices,
    const uint8 *factors,
    uint numLights,
    uint numPerPixelLights,
    NLMISC::CRGBA ambient,
    bool attenuationInFactors)
{
	H_AUTO_OGL(CDriverGL3_setLights)

	// The user lights and their enable states are set below. In the table mode, which
	// this call belongs to, nothing reads the mark; a caller in the other mode gets the
	// block of the user lights brought up to date for it.
	_UserLightUBODirty = true;

	// The programs that read the table entries are told with the indices and factors
	m_LightTableAttenuationInFactors = attenuationInFactors;

	// Clear all lights
	for (uint i = 0; i < MaxLight; ++i)
	{
		_LightEnable[i] = false;
		_LightTableObjIndices[i] = -1;
		_LightTableObjFactors[i] = 0.0f;
	}

	// Process each light (up to MaxLight)
	uint count = std::min(numLights, (uint)MaxLight);
	_LightTableObjCount = count;
	_NumPerPixelLights = std::min(numPerPixelLights, count);
	for (uint i = 0; i < count; ++i)
	{
		sint16 tableIndex = tableIndices[i];
		if (tableIndex < 0 || tableIndex >= (sint16)_LightTable.size())
			continue;

		// Store raw index and factor for UBO path
		_LightTableObjIndices[i] = tableIndex;
		_LightTableObjFactors[i] = (float)(factors[i] + (factors[i] >> 7)) / 256.0f;

		// Get raw light from table
		const CLight &rawLight = _LightTable[tableIndex];

		// Apply factor modulation (for legacy uniform path)
		uint ufactor = factors[i];
		ufactor += ufactor >> 7; // expand 0..255 to 0..256

		// the colours are opaque, as the ones of CPointLight::setupDriverLight
		CRGBA slotAmbient(0, 0, 0, 255);
		CRGBA diffuse(0, 0, 0, 255), specular(0, 0, 0, 255);

		// the ambient of slot 0 is the one of the object, the other lights add their own: the combined
		// programs attenuate the ambient of a point or spot light with the light (uploadObjectUBO)
		if (i == 0)
			slotAmbient = ambient;
		else
			slotAmbient.modulateFromuiRGBOnly(rawLight.getAmbiant(), ufactor);

		diffuse.modulateFromuiRGBOnly(rawLight.getDiffuse(), ufactor);
		specular.modulateFromuiRGBOnly(rawLight.getSpecular(), ufactor);

		// Build modulated CLight. With the attenuation in the factor, a point or spot light is
		// a point light without attenuation, which also selects that mode in the programs
		// generated for each material
		CLight::TLightMode mode = programLightMode(rawLight);
		if (attenuationInFactors && mode != CLight::DirectionalLight)
			mode = CLight::PointLight;
		_LightMode[i] = mode;

		if (mode == CLight::DirectionalLight)
		{
			_UserLight[i].setupDirectional(slotAmbient, diffuse, specular, rawLight.getDirection());
			_WorldLightDirection[i] = rawLight.getDirection();
		}
		else if (attenuationInFactors)
		{
			_UserLight[i].setupPointLight(slotAmbient, diffuse, specular, rawLight.getPosition(), CVector::Null, 1, 0, 0);
			_WorldLightPos[i] = rawLight.getPosition();
		}
		else if (mode == CLight::SpotLight)
		{
			_UserLight[i].setupSpotLight(slotAmbient, diffuse, specular,
				rawLight.getPosition(), rawLight.getDirection(),
				rawLight.getExponent(), rawLight.getCutoff(),
				rawLight.getConstantAttenuation(),
				rawLight.getLinearAttenuation(),
				rawLight.getQuadraticAttenuation());
			_WorldLightPos[i] = rawLight.getPosition();
			_WorldLightDirection[i] = rawLight.getDirection();
		}
		else
		{
			_UserLight[i].setupPointLight(slotAmbient, diffuse, specular,
				rawLight.getPosition(), CVector::Null,
				rawLight.getConstantAttenuation(),
				rawLight.getLinearAttenuation(),
				rawLight.getQuadraticAttenuation());
			_WorldLightPos[i] = rawLight.getPosition();
		}

		_LightEnable[i] = true;
		touchLightVP(i);
	}

	// Touch remaining slots that were enabled before
	for (uint i = count; i < MaxLight; ++i)
	{
		touchLightVP(i);
	}

	// Synchronize user state for setupLightMapDynamicLighting restore
	for (uint i = 0; i < MaxLight; ++i)
		_UserLightEnable[i] = _LightEnable[i];
	if (count > 0)
		_UserLight0 = _UserLight[0];
	_LightMapDynamicLightDirty = true;
}


// ***************************************************************************

void	CDriverGL3::setAmbientColor (CRGBA color)
{
	H_AUTO_OGL(CDriverGL3_setAmbientColor)
	_AmbientGlobal = color;
}


static void packLightToEntry(CLightTableUBOEntry &e, const CLight &light)
{
	CLight::TLightMode lmode = programLightMode(light);
	e.mode = (sint32)lmode;

	if (lmode == CLight::DirectionalLight)
	{
		CVector dir = light.getDirection();
		e.dirOrPos[0] = dir.x;
		e.dirOrPos[1] = dir.y;
		e.dirOrPos[2] = dir.z;
	}
	else
	{
		CVector pos = light.getPosition();
		e.dirOrPos[0] = pos.x;
		e.dirOrPos[1] = pos.y;
		e.dirOrPos[2] = pos.z;
	}

	NLMISC::CRGBAF diff(light.getDiffuse());
	e.diffuse[0] = diff.R;
	e.diffuse[1] = diff.G;
	e.diffuse[2] = diff.B;
	e.diffuse[3] = diff.A;

	NLMISC::CRGBAF spec(light.getSpecular());
	e.specular[0] = spec.R;
	e.specular[1] = spec.G;
	e.specular[2] = spec.B;
	e.specular[3] = spec.A;

	e.constAttn = light.getConstantAttenuation();
	e.linAttn = light.getLinearAttenuation();
	e.quadAttn = light.getQuadraticAttenuation();
	e.spotExp = light.getExponent();

	CVector spotDir = light.getDirection();
	e.spotDir[0] = spotDir.x;
	e.spotDir[1] = spotDir.y;
	e.spotDir[2] = spotDir.z;
	e.spotCutoff = spotCutoffCos(light);

	NLMISC::CRGBAF amb(light.getAmbiant());
	e.ambient[0] = amb.R;
	e.ambient[1] = amb.G;
	e.ambient[2] = amb.B;
	e.ambient[3] = amb.A;
}

// ***************************************************************************
void			CDriverGL3::setLightMapDynamicLight (bool enable, const CLight& light)
{
	H_AUTO_OGL(CDriverGL3_setLightMapDynamicLight)
	// just store, for future setup in lightmap material rendering
	_LightMapDynamicLightEnabled= enable;
	_LightMapDynamicLight= light;
	_LightMapDynamicLightDirty= true;
}


// ***************************************************************************
void			CDriverGL3::setupLightMapDynamicLighting(bool enable)
{
	H_AUTO_OGL(CDriverGL3_setupLightMapDynamicLighting)

	// start lightmap dynamic lighting
	if (enable)
	{
		// disable all lights but the 0th.
		for (uint i = 1; i < MaxLight; ++i)
			enableLightInternal(i, false);

		// if the dynamic light is really enabled
		if (_LightMapDynamicLightEnabled)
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

		// Stage the dynamic light into the dedicated 1-light UBO.
		// During lightmap passes, uploadLightTableUBO() will bind this
		// instead of the main light table, avoiding pollution of _LightTable.
		// The per-object UBO references index 0 in this 1-entry table (getDrawLight),
		// and the lights of the object stay as setLights() gave them, for the
		// materials of the object drawn after the lightmap
		if (_LightMapDynamicLightEnabled)
			packLightToEntry(_LightMapDynUBOEntry, _LightMapDynamicLight);

		_LightMapDynUBODirty = true;
		_UseLightMapDynUBO = true;

		// ok it has been setup
		_LightMapDynamicLightDirty = false;
	}
	// restore old lighting
	else
	{
		// Stop using the dedicated lightmap UBO.
		// uploadLightTableUBO() always ensures the correct binding,
		// so no need to force a re-upload of unchanged data.
		_UseLightMapDynUBO = false;

		// restore the light 0
		setLightInternal(0, _UserLight0);

		// restore all standard light enable states from _UserLightEnable
		// (which is never modified by enableLightInternal, only by the public enableLight API)
		for (uint i = 0; i < MaxLight; ++i)
			enableLightInternal(i, _UserLightEnable[i]);
	}
}

// ***************************************************************************
void CDriverGL3::getDrawLight(uint slot, sint32 &index, float &factor) const
{
	if (_UseLightMapDynUBO)
	{
		// The passes of a lightmap: the lightmap light alone, the one entry of its block
		index = (slot == 0 && _LightMapDynamicLightEnabled) ? 0 : -1;
		factor = index < 0 ? 0.0f : 1.0f;
	}
	else if (_LightTableMode)
	{
		// The table mode: the lights of the object, as setLights() gave them, those that enableLight() did not disable
		// since (the engine disables all at the start of a traversal, for the models without lights)
		index = _LightEnable[slot] ? (sint32)_LightTableObjIndices[slot] : -1;
		factor = index < 0 ? 0.0f : _LightTableObjFactors[slot];
	}
	else
	{
		// The user lights are the entries of their own block, with their colours as they were set up
		index = _LightEnable[slot] ? (sint32)slot : -1;
		factor = 1.0f;
	}
}

// ***************************************************************************
bool CDriverGL3::vpLightAmbient(uint slot) const
{
	// The passes of a lightmap have a self illumination of their own, and add no ambient of the lights. The first
	// slot is the ambient of the object with the light table, which the self illumination has, as the object
	// block of the combined programs does (uploadObjectUBO)
	return !_LightMapUBOOverride.Active && slot > 0 && slot < NL_OPENGL3_MAX_LIGHT && _LightEnable[slot]
	    && slot >= m_VPBuiltinCurrent.NumPerPixelLights && _LightMode[slot] != CLight::DirectionalLight;
}

// ***************************************************************************
void CDriverGL3::getLightColors(uint slot, NLMISC::CRGBAF &ambient, NLMISC::CRGBAF &diffuse, NLMISC::CRGBAF &specular) const
{
	// A light of the table is lit with its colours times its factor in floating point, as the programs that read
	// the light block do (getDrawLight); the user light that setLights made of it has them in 8 bits, a step away
	// where the factor is not a whole one. The ambient of the first slot is the one of the object.
	sint32 index;
	float factor;
	getDrawLight(slot, index, factor);
	if (_LightTableMode && !_UseLightMapDynUBO && index >= 0 && (uint)index < _LightTable.size())
	{
		const CLight &light = _LightTable[index];
		diffuse = NLMISC::CRGBAF(light.getDiffuse()) * factor;
		specular = NLMISC::CRGBAF(light.getSpecular()) * factor;
		ambient = slot == 0 ? NLMISC::CRGBAF(_UserLight[slot].getAmbiant()) : NLMISC::CRGBAF(light.getAmbiant()) * factor;
	}
	else
	{
		diffuse = NLMISC::CRGBAF(_UserLight[slot].getDiffuse());
		specular = NLMISC::CRGBAF(_UserLight[slot].getSpecular());
		ambient = NLMISC::CRGBAF(_UserLight[slot].getAmbiant());
	}
}

// ***************************************************************************
uint CDriverGL3::drawNumPerPixelLights() const
{
	// The lights that setLights gives to be lit per pixel are lights of the table mode: the user lights, which
	// setLight and enableLight set up once the mode is left, are lit per vertex, as before the mode
	return _LightTableMode ? _NumPerPixelLights : 0;
}

// ***************************************************************************
bool CDriverGL3::drawLightAttenuationInFactors() const
{
	// The lightmap light and the user lights are entries with the attenuation they are lit with
	return _LightTableMode && !_UseLightMapDynUBO && m_LightTableAttenuationInFactors;
}

void CDriverGL3::uploadLightTableUBO()
{
	H_AUTO_OGL(CDriverGL3_uploadLightTableUBO)

	// The shader declares the light table with _MaxLightTableSize entries, so a range
	// of that size is reserved and bound whatever the number of entries that are
	// written. The entries behind the written ones hold undefined bytes; the shaders
	// read the table through the light indices of the object, which name written entries.
	const uint32 blockSize = (uint32)(_MaxLightTableSize * sizeof(CLightTableUBOEntry));

	// During lightmap passes, bind the dedicated 1-light block instead of the main table.
	if (_UseLightMapDynUBO)
	{
		// The light is staged again for every lightmapped draw, and seldom differs
		// from the one before: only a light that changed is written
		bool changed = _LightMapDynUBODirty
		    && memcmp(&_LightMapDynUBOEntry, &_LightMapDynUBOWritten, sizeof(CLightTableUBOEntry)) != 0;
		if (useUniformBlock(NL_BUILTIN_LIGHT_TABLE_BINDING, _LightMapDynUBOBlock,
		        &_LightMapDynUBOEntry, sizeof(CLightTableUBOEntry), blockSize, changed))
		{
			_LightMapDynUBOWritten = _LightMapDynUBOEntry;
			++m_NbSetupLightCall;
		}
		_LightMapDynUBODirty = false;
		return;
	}

	// The block of the mode of the draw is bound: the binding point has the block of the
	// other mode, or the one of the lightmap light, when one of those drew last. A block
	// that the driver no longer has is written again from the lights as they are now.
	if (_LightTableMode)
	{
		// Light table mode: upload from _LightTable[]
		sint count = (sint)_LightTable.size();
		const sint maxLights = _MaxLightTableSize;
		if (count > maxLights)
			count = maxLights;

		if (_LightTableDirty || isUniformBlockStale(_LightTableUBOBlock))
		{
			for (sint i = 0; i < count; ++i)
				packLightToEntry(_LightTableUBOStaging[i], _LightTable[i]);
			useLightTableBlock(_LightTableUBOBlock, _LightTableUBOWritten, _LightTableUBOWrittenCount,
			    _LightTableUBOStaging, (uint)count, blockSize);
		}
		else
		{
			useUniformBlock(NL_BUILTIN_LIGHT_TABLE_BINDING, _LightTableUBOBlock, nullptr, 0, blockSize, false);
		}
		_LightTableDirty = false;
	}
	else
	{
		// Non-table mode: the user lights as the first MaxLight entries of their block
		if (_UserLightUBODirty || isUniformBlockStale(_UserLightUBOBlock))
		{
			// The object block of a draw names the lights that are enabled, and the shaders
			// read no other entry. The entry of a light that is not enabled is zero, whatever
			// the light was set to last (setLights of the table mode sets user lights for
			// every object it draws): the block is not written again for a light that no
			// draw reads.
			CLightTableUBOEntry entries[MaxLight];
			for (uint i = 0; i < MaxLight; ++i)
			{
				if (_LightEnable[i])
					packLightToEntry(entries[i], _UserLight[i]);
				else
					memset(&entries[i], 0, sizeof(CLightTableUBOEntry));
			}
			useLightTableBlock(_UserLightUBOBlock, _UserLightUBOWritten, _UserLightUBOWrittenCount,
			    entries, MaxLight, blockSize);
		}
		else
		{
			useUniformBlock(NL_BUILTIN_LIGHT_TABLE_BINDING, _UserLightUBOBlock, nullptr, 0, blockSize, false);
		}
		_UserLightUBODirty = false;
	}
}

// ***************************************************************************
void CDriverGL3::useLightTableBlock(CUniformBlockGL3 &block, CLightTableUBOEntry *written, uint &writtenCount,
    const CLightTableUBOEntry *entries, uint count, uint32 blockSize)
{
	H_AUTO_OGL(CDriverGL3_useLightTableBlock)

	const uint32 entrySize = (uint32)sizeof(CLightTableUBOEntry);

	// The block has writtenCount entries, with the bytes of written, unless the driver
	// no longer has it. Three cases:
	// - An entry that the block has is to change: the whole table is written, to a new
	//   range of the uniform stream. The draws that were issued read the entries as
	//   they were.
	// - The entries that the block has stay and there are more now, which is what the
	//   render traversal does when it meets a light it has not met yet: the new entries
	//   are written behind the others, where the block is. The block was reserved with
	//   room for the whole table, so this takes no new range and changes no binding.
	//   It is a write to a range that issued draws are bound to, and it is right because
	//   none of them reads the bytes that are written: a draw reads the table through the
	//   light indices of its object block, those were below the number of entries the
	//   table had when the draw was issued (setLights refuses others; the lightmap light
	//   and the mode without a table have blocks of their own), and that number is never
	//   above the number of entries the block has had since it got this range.
	// - The table has the entries of the block, or the first of them: nothing is written.
	//   An entry that is in the block and no longer in the table costs nothing; when the
	//   table grows again with other lights than the block has there, that is the first
	//   case.
	// An empty table writes nothing either, the block keeps the lights it has.
	// The block of the user lights always has the same number of entries: it is the
	// first case or the third.
	bool write = isUniformBlockStale(block);
	if (!write)
	{
		const uint common = std::min(count, writtenCount);
		if (common && memcmp(entries, written, common * entrySize) != 0)
		{
			write = true;
		}
		else if (count > writtenCount)
		{
#if NL3D_GL3_LIGHT_TABLE_IN_PLACE
			if (_StreamMode)
			{
				const uint first = writtenCount;
				_UniformStream.writePart(block.Handle, first * entrySize, entries + first, (count - first) * entrySize);
				memcpy(written + first, entries + first, (count - first) * entrySize);
				writtenCount = count;
				m_NbSetupLightCall += count - first;
#if NL3D_GL3_STREAM_STATS
				++_StreamStats.LightTableAppends;
				_StreamStats.LightTableAppendBytes += (count - first) * entrySize;
#endif
			}
			else
#endif
			{
				// Per-buffer mode: a write gives the buffer of the block new storage with the
				// whole table, so that nothing waits for the draws that read the old one
				write = true;
			}
		}
	}

	// A block that the driver does not have is reserved also for an empty table, to have something to bind
	if (useUniformBlock(NL_BUILTIN_LIGHT_TABLE_BINDING, block, entries, count * entrySize, blockSize, write))
	{
		if (count)
			memcpy(written, entries, count * entrySize);
		writtenCount = count;
		m_NbSetupLightCall += count;
	}
}

} // NLDRIVERGL3
} // NL3D
