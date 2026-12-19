/**
 * \file std_mat_2.h
 * \brief CStdMat2
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 * CStdMat2
 */

/*
 * Copyright (C) 2012  by authors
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

#ifndef PIPELINE_STD_MAT_2_H
#define PIPELINE_STD_MAT_2_H
#include <nel/misc/types_nl.h>

// STL includes
#include <string>
#include <utility>
#include <vector>

// NeL includes

// Project includes
#include "std_mat.h"
#include "param_block_2.h"

namespace PIPELINE {
namespace MAX {
namespace BUILTIN {

class CTexmapContainer;

/**
 * \brief CStdMat2
 * \date 2012-08-22 08:55GMT
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 *
 * The Standard material ("Standard", class (0x2, 0), material superclass 0xc00), as far as the
 * exporters and the NeL Material editor use it (the delegate of every NeL material is one).
 * Storage (corpus census of the graphics repository):
 * - reference 1 = the Texmaps object (CTexmapContainer), reference 2 = the shader (its first
 *   reference of the shader superclass 0x10b0; Blinn (0x38, 0) in the corpus), then its own
 *   parameter blocks, found by block id among its positional blocks: 0 std2_shader (2 =
 *   twoSided), 1 std2_extended (0 = opacityType, 1 = opacity), 3 std_maps (0 = mapEnables, a
 *   boolean tab; 1 = maps, a texmap tab of scene storage indices, one element per map slot; map
 *   slot 1 is the diffuse map, 2 the specular map, 6 the opacity map);
 * - the shader's first positional block (Blinn block 0): 0 ambient, 1 diffuse, 2 specular, 6
 *   useSelfIllumColor, 7 selfIllumAmount, 8 selfIllumColor, 9 specularLevel, 10 glossiness.
 *
 * The static readers take any material object, to read a material of another class the way a
 * Standard material is read (what the exporter's fallback for other classes does). Values are
 * written as inline constants only, and only into a Blinn shader.
 */
class CStdMat2 : public CStdMat
{
public:
	enum TBlock
	{
		BlockShader = 0,
		BlockExtended = 1,
		BlockMaps = 3
	};
	enum TValue
	{
		TwoSided,
		Opacity,
		Ambient,
		Diffuse,
		Specular,
		SpecularLevel,
		Glossiness,
		SelfIllumColor,
		SelfIllumAmount,
		UseSelfIllumColor,
		OpacityType,
		NumValues
	};
	enum TMapSlot
	{
		MapAmbient = 0,
		MapDiffuse = 1,
		MapSpecular = 2,
		MapOpacity = 6
	};

	CStdMat2(CScene *scene);
	virtual ~CStdMat2() NL_OVERRIDE;

	// class desc
	static const ucstring DisplayName;
	static const char *InternalName;
	static const NLMISC::CClassId ClassId;
	static const TSClassId SuperClassId;

	// inherited
	virtual void parse(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void clean() NL_OVERRIDE;
	virtual void build(uint16 version, uint filter = 0) NL_OVERRIDE;
	virtual void disown() NL_OVERRIDE;
	virtual void init() NL_OVERRIDE;
	virtual bool inherits(const NLMISC::CClassId classId) const NL_OVERRIDE;
	virtual const ISceneClassDesc *classDesc() const NL_OVERRIDE;

	static const char *valueName(TValue v);

	//! \name Any material object read as a Standard material (valid between parse and clean/disown)
	//@{
	/// Its first positional block of that block id
	static CParamBlock2 *blockOf(const CReferenceMaker *mtl, uint16 blockId);
	/// Its first reference of the shader superclass
	static CReferenceMaker *shaderOf(const CReferenceMaker *mtl);
	/// The first positional block of its shader
	static CParamBlock2 *shaderParamsOf(const CReferenceMaker *mtl);
	/// The block and the record id of a value; NULL when the block is missing
	static CParamBlock2 *valueBlockOf(const CReferenceMaker *mtl, TValue v, uint16 &id);
	/// The record of a value, NULL when it is not stored
	static const CParamBlock2::SParam *valueParamOf(const CReferenceMaker *mtl, TValue v);
	/// The number of map slots both tabs of std_maps hold
	static uint mapCountOf(const CReferenceMaker *mtl);
	/// Map slot i: its enable (non-zero) and the texmap its maps element points at (NULL for none);
	/// false when the slot is not stored
	static bool mapOf(const CReferenceMaker *mtl, uint i, bool &enabled, CSceneClass *&texmap);
	/// The texmap of map slot i that the modelling program gives a reader of the material (its sub-texmap):
	/// the one its Texmaps object holds in that slot, NULL for none or when reference 1 is no Texmaps object.
	/// The maps element of the slot (mapOf) holds a texmap a second time, and in some files holds none where
	/// the Texmaps object holds one (the reference exports of those files have the map)
	static CSceneClass *subTexmapOf(const CReferenceMaker *mtl, uint i);
	//@}

	//! \name This material
	//@{
	inline CParamBlock2 *block(uint16 blockId) const { return blockOf(this, blockId); }
	inline CReferenceMaker *shader() const { return shaderOf(this); }
	inline CParamBlock2 *shaderParams() const { return shaderParamsOf(this); }
	bool shaderIsBlinn() const;
	/// The Texmaps object (reference 1), NULL when it is not one
	CTexmapContainer *texmaps() const;
	/// Whether a value is stored as a constant of a kind its setter takes, in a Blinn shader for
	/// the shader values; why otherwise
	bool canSetValue(TValue v, std::string &why) const;
	bool setBool(TValue v, bool value, std::string &err);
	bool setFloat(TValue v, float value, std::string &err);
	bool setColor(TValue v, const float rgb[3], std::string &err);
	/// The objects the writes touch, each with the one object that holds it: the material's blocks,
	/// the Texmaps object and the shader (held by the material), the shader's block (held by the
	/// shader)
	void writtenObjects(std::vector<std::pair<CSceneClass *, CSceneClass *> > &objectAndOwner) const;
	/// Whether map slot \a slot (TMapSlot) has the layout setMap writes: the scene's version, the
	/// Texmaps object with its mask, the enables and maps tabs of the maps block, complete and with the
	/// slot's elements stored, and to set a map the slot's amount controller and Texmaps reference;
	/// why otherwise
	bool canSetMap(uint slot, bool setMap, std::string &why) const;
	/// Map slot \a slot takes a texmap of the scene (NULL: none) and its enable, as the NeL Material
	/// script sets them on its delegate: the maps element (the storage index), the Texmaps reference,
	/// and the enable in both places that hold it, the enable element and the bit of the slot in the
	/// mask of the Texmaps object (CTexmapContainer: the bit is the enable, whether the slot holds a map
	/// or not)
	bool setMap(uint slot, CSceneClass *texmap, bool enabled, std::string &err);
	/// Whether the enable of map slot \a slot can be written alone: the scene's version, the enables tab
	/// of the maps block complete, with the slot's element stored, and the Texmaps object with its mask;
	/// why otherwise
	bool canSetMapEnabled(uint slot, std::string &why) const;
	/// The enable of map slot \a slot alone, in both places that hold it: its element of the enables tab
	/// and the bit of the slot in the mask of the Texmaps object. The map of the slot and its Texmaps
	/// reference stay as they are
	bool setMapEnabled(uint slot, bool enabled, std::string &err);
	/// Map slot \a slot as stored: its enable, the texmap of its maps element, the Texmaps reference and
	/// the mask bit; false when the slot is not stored in the layout canSetMap reads
	bool mapState(uint slot, bool &enabled, CSceneClass *&texmap, CReferenceMaker *&reference, bool &maskBit) const;
	static const char *mapName(uint slot);
	//@}

}; /* class CStdMat2 */

typedef CSceneClassDesc<CStdMat2> CStdMat2ClassDesc;
extern const CStdMat2ClassDesc StdMat2ClassDesc;

} /* namespace BUILTIN */
} /* namespace MAX */
} /* namespace PIPELINE */

#endif /* #ifndef PIPELINE_STD_MAT_2_H */

/* end of file */
