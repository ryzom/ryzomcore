/**
 * \file material_build.cpp
 * \brief See material_build.h.
 *
 * How the objects are stored is the .max library's: the NeL Material (BUILTIN::CNelMaterial:
 * the script version, the blocks a reader by position finds), the NeL Multi Bitmap
 * (CNelMultiBitmap), the bitmap texmap (CBitmapTex: path, crop, placement), the Reflect/Refract
 * texmap (CReflectRefract: source, bitmap names), the placement
 * (CStdUVGen), the On/Off controller (COnOffController), the Standard material (CStdMat2) and the
 * Multi/Sub-Object (CMultiMtl). What this file holds is what the values mean for NeL: the
 * parameter ids of each script version come from the nel_material catalogue (v15 inserted five
 * water parameters in the middle of the main block, so every main id from bColorVertex on is 5
 * higher than in v14), and the material is built from them.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5
 * \author Claude Opus 4.8
 * \author Claude Opus 5.5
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

#include <nel/misc/types_nl.h>
#include "material_build.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <set>

#include <nel/misc/mutex.h>
#include <nel/misc/path.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/texture_multi_file.h>
#include <nel/3d/texture_cube.h>

#include "../pipeline_max/config.h"
#include "../pipeline_max/builtin/node_impl.h"
#include "../pipeline_max/builtin/reference_maker.h"
#include "../pipeline_max/builtin/mtl_base.h"
#include "../pipeline_max/builtin/multi_mtl.h"
#include "../pipeline_max/builtin/param_block.h"
#include "../pipeline_max/builtin/control_keyframer.h"
#include "../pipeline_max/builtin/control_on_off.h"
#include "../pipeline_max/builtin/bitmap_tex.h"
#include "../pipeline_max/builtin/reflect_refract.h"
#include "../pipeline_max/builtin/std_uv_gen.h"
#include "../pipeline_max/builtin/std_mat_2.h"
#include "../pipeline_max/builtin/nel_mtl.h"
#include "../pipeline_max/builtin/nel_multi_bitmap.h"

#include "../nel_material/material_catalogue.h"

using namespace PIPELINE::MAX;
using namespace PIPELINE::MAX::BUILTIN;
using namespace NLMISC;
using namespace NL3D;
using namespace MAXMATH;
using namespace SCENELIB;

namespace MATBUILD {

// ---------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------

std::string materialName(CSceneClass *mtl)
{
	// Every material and texmap is a BUILTIN::CMtlBase (superclasses 0xc00 and 0xc10)
	CMtlBase *mb = dynamic_cast<CMtlBase *>(mtl);
	return mb ? mb->name() : std::string();
}

static bool isNelMaterial(CSceneClass *mtl)
{
	return dynamic_cast<CNelMaterial *>(mtl) != nullptr;
}

bool isNelMaterialObject(CSceneClass *mtl)
{
	return isNelMaterial(mtl);
}

uint32 nelMaterialScriptVersion(CSceneClass *mtl)
{
	CNelMaterial *nel = dynamic_cast<CNelMaterial *>(mtl);
	return nel && nel->hasScriptVersion() ? nel->scriptVersion() : 0;
}

bool nelMaterialHasParamTable(CSceneClass *mtl)
{
	return isNelMaterial(mtl) && NLMTL::hasParamTable(nelMaterialScriptVersion(mtl));
}

uint16 nelParamIdFor(CSceneClass *mtl, NLMTL::TParamId id)
{
	sint pid = NLMTL::scriptParamId(id, nelMaterialScriptVersion(mtl));
	return pid < 0 ? (uint16)0xffff : (uint16)pid;
}

// ---------------------------------------------------------------------------------------------
// The NeL Material definition the file stores, to check the blocks of its materials against

namespace {

struct CStoredNelDefinition
{
	const CConfig *Config;
	bool Have;
	SScriptClassDef Def;

	CStoredNelDefinition()
	    : Config(nullptr)
	    , Have(false)
	{
	}
};

CStoredNelDefinition s_StoredNel;

} // namespace

void setMaterialConfig(const CConfig *config)
{
	s_StoredNel.Config = config;
	s_StoredNel.Def = SScriptClassDef();
	std::string err;
	// a file that stores no definition of the script: nothing to check against
	s_StoredNel.Have = config && CNelMaterial::definition(*config, s_StoredNel.Def, err);
}

const CConfig *materialConfig()
{
	return s_StoredNel.Config;
}

CMaterialConfigScope::CMaterialConfigScope(const CConfig *config)
    : m_Previous(materialConfig())
{
	setMaterialConfig(config);
}

CMaterialConfigScope::~CMaterialConfigScope()
{
	setMaterialConfig(m_Previous);
}

bool nelMaterialBlocksMismatch(CSceneClass *mtl, std::string &why)
{
	CNelMaterial *nel = dynamic_cast<CNelMaterial *>(mtl);
	if (!nel || !s_StoredNel.Have || !NLMTL::hasParamTable(nelMaterialScriptVersion(mtl)))
		return false;
	// the blocks the definition declares, at its references, with its parameters and their stored types; then
	// the blocks the reader by position takes for the catalogue's are those same ones
	if (!nel->checkBlocks(s_StoredNel.Def, why))
		return true;
	if (!nel->checkPositionalBlocks(s_StoredNel.Def, (uint)NLMTL::NumBlocks, why))
		return true;
	return false;
}

bool nodeMaterialBlocksMismatch(INode &node, std::string &material, std::string &why)
{
	CSceneClass *mtl = materialOf(node);
	if (!mtl)
		return false;
	// the sub-materials the build uses (buildMaterials), the material itself for any other
	std::vector<CSceneClass *> subs;
	if (isMultiMaterial(mtl))
		compactSubMaterials(mtl, subs, nullptr);
	if (subs.empty())
		subs.push_back(mtl);
	for (size_t i = 0; i < subs.size(); ++i)
	{
		if (nelMaterialBlocksMismatch(subs[i], why))
		{
			material = materialName(subs[i]);
			return true;
		}
	}
	return false;
}

std::string unreadMaterialText(const std::string &material, const std::string &why)
{
	return "its material '" + material + "' is not read: its stored data does not match the NeL Material definition stored in the file (" + why
	    + "). Open the file in the modelling program and save it, which rewrites the material";
}

bool isMultiMaterial(CSceneClass *mtl)
{
	return dynamic_cast<CMultiMtl *>(mtl) != nullptr;
}

uint compactSubMaterials(CSceneClass *multi, std::vector<CSceneClass *> &subs, std::vector<sint> *slots)
{
	subs.clear();
	if (slots)
		slots->clear();
	CMultiMtl *mm = dynamic_cast<CMultiMtl *>(multi);
	if (!mm)
		return 0;
	std::vector<CMtlBase *> used;
	std::vector<uint> usedSlots;
	mm->usedSubMaterials(used, &usedSlots);
	for (size_t i = 0; i < used.size(); ++i)
	{
		subs.push_back(used[i]);
		if (slots)
			slots->push_back((sint)usedSlots[i]);
	}
	return mm->numSubMaterials();
}

// The sub-materials of a Multi/Sub-Object for the build, with the warning about missing ones
static void getSubMaterials(CSceneClass *mtl, std::vector<CSceneClass *> &subs)
{
	if (!dynamic_cast<CReferenceMaker *>(mtl))
	{
		subs.clear();
		return;
	}
	uint count = compactSubMaterials(mtl, subs, nullptr);
	if (subs.size() != count)
		fprintf(stderr, "WARNING: multi material '%s' with %u/%u sub materials\n",
		        materialName(mtl).c_str(), (uint)subs.size(), count);
}

static std::string s_MessageSource;
// What was said of materials since the file was named: a material is built for every node that has it and in every
// pass of a tool, and each of its messages is said once per file. Guarded, as the editor builds the shapes of its
// files in threads of their own
static std::set<std::string> s_MessagesSaid;
static NLMISC::CMutex s_MessagesMutex;

// True the first time a message is given since the file was named
bool firstSaid(const std::string &message)
{
	NLMISC::CAutoMutex<NLMISC::CMutex> lock(s_MessagesMutex);
	return s_MessagesSaid.insert(message).second;
}

void setMessageSource(const std::string &file)
{
	NLMISC::CAutoMutex<NLMISC::CMutex> lock(s_MessagesMutex);
	// (a tool that runs the flows of other tools on its file, as the converter does, names the file in each flow)
	if (file != s_MessageSource)
		s_MessagesSaid.clear();
	s_MessageSource = file;
}

const std::string &messageSource()
{
	return s_MessageSource;
}

// " in <file>" for a warning about a material, or nothing when no tool named the file
static std::string inSource()
{
	return s_MessageSource.empty() ? std::string() : " in " + s_MessageSource;
}

// level: "WARNING" where the export differs from the file, "NOTE" for information only (NLMTL::CBuildReport::Notes)
static void printMessages(const char *level, const std::string &mtlName, const std::vector<std::string> &messages)
{
	for (uint i = 0; i < messages.size(); ++i)
	{
		const std::string line = std::string(level) + ": material '" + mtlName + "'" + inSource() + ": " + messages[i];
		if (firstSaid(line))
			fprintf(stderr, "%s\n", line.c_str());
	}
}

// ---------------------------------------------------------------------------------------------
// Texmaps

static void addToList(std::string &list, const std::string &text)
{
	if (!list.empty()) list += ", ";
	list += text;
}

// The placement: its map channel, its wrap flags and its coordinates. A coordinate a controller drives is taken at
// its value at the time of the file where the library evaluates the controller (a Linear Float or Bezier Float
// controller, with or without keys), as the headless exporters read every animated value at that time (the node
// matrices, the sizes of a PACS primitive). The exporter plugin takes the placement at the time of the time slider of
// its session, which is frame 0 in its scripted build (a file opened from a script comes up at frame 0, whatever time
// it stores); the time a file was saved at is frame 0 in every file of the graphics folder but two animation sources.
// For a file saved at frame 0 the two give
// the same for every animated placement of the corpus on a material that does not export its texture matrix: there
// are four, each with a key at frame 0 (both roots, by the placement scan of the material editor tests); two are on
// nodes the shape process writes (flashmask.max), whose shapes in the shipped client have the texture coordinates of
// the value at frame 0, and two on no such node. That value is what is baked into the UVs of a material that does
// not export its texture matrix, and the static matrix of one that does (its keys go to the track, which drives the
// matrix at run time from that start). Where the slot has a track for the coordinate and the controller has keys,
// in a file saved at tick 0 the slot keeps its stored value and the build takes the value at frame 0 from the keys of
// the track; in a file saved at another time the value there is read into the slot and the track says so
// (CParamTrack::AtTime: the keys do not give it), as at tick 0 where that is not the value of a key or of a line between
// two (a curve, or keys that repeat out of their range); else it is read into the slot here. A coordinate another controller
// drives keeps its default (0 for an offset or an angle, 1 for a tiling). slot.Facts names both kinds, and the settings
// beside the coordinates that are not exported; the build says them per map. W Offset is not read: no corpus asset
// exercises it.
//
// The original exports had a defect here. The reference exporter plugin asked the slot's map for its UV transform
// without evaluating the map first, and the modelling program gives the identity for a map that nothing has
// evaluated. A map the Standard material under the NeL Material holds as well was evaluated with that material,
// and was placed. So an export of a file as it is opened left out the placement of a map held by the slot alone,
// while an export from a session in which that map had been rendered wrote it: the shipped shapes are without it
// (the bone rings of the barge, the ceiling of the jungle trade module, the energy circle). This exporter reads
// the placement the file has, for every map; who holds the map (markMapHolder) is a fact for the counts and the
// comparisons, and decides nothing.
static void readUVGen(CStdUVGen *uvgen, NLMTL::CTextureSlot &slot)
{
	if (!uvgen) return;
	sint32 chan;
	if (uvgen->mapChannel(chan)) slot.MapChannel = chan;
	uint32 flags;
	if (uvgen->flags(flags))
	{
		slot.WrapU = uvgen->wrapU();
		slot.WrapV = uvgen->wrapV();
	}
	float *values[CStdUVGen::NumCoords] = { &slot.UOffset, &slot.VOffset, &slot.UTiling, &slot.VTiling, &slot.UAngle, &slot.VAngle, &slot.WAngle };
	static const char *const coordNames[CStdUVGen::NumCoords] = { "U offset", "V offset", "U tiling", "V tiling", "U angle", "V angle", "W angle" };
	for (uint c = 0; c < CStdUVGen::NumCoords; ++c)
	{
		float v;
		if (uvgen->value((CStdUVGen::TCoord)c, v))
		{
			*values[c] = v;
			continue;
		}
		if (!uvgen->isAnimated((CStdUVGen::TCoord)c))
			continue;
		CReferenceMaker *ctrl = uvgen->controller((CStdUVGen::TCoord)c);
		const std::string ctrlClass = ctrl ? ucstring(ctrl->classDesc()->displayName()).toUtf8() : std::string("no controller");
		const CControlKeyFramerBase *kf = dynamic_cast<const CControlKeyFramerBase *>(ctrl);
		bool read = false;
		if (kf && (dynamic_cast<const CControlFloatLinear *>(kf) || dynamic_cast<const CControlFloatBezier *>(kf)))
		{
			try
			{
				read = kf->floatValue(v);
			}
			catch (EValueAtTime &e)
			{
				// (a value of the map: its callers name what holds it, the slot and the material)
				e.qualifyParameter(coordNames[c]);
				throw;
			}
		}
		if (read)
		{
			// A coordinate with keys that the slot has a track for, in a file saved at tick 0: the keys go to the track
			// below, and the build takes the value at frame 0 from them (NLMTL::placementAtFileTime), so that the slot
			// stores nothing its keys decide. The others are read here, and the track of one is marked below
			bool hasTrack = false;
			for (uint t = 0; t < NLMTL::NumTexMatCoords; ++t)
				hasTrack = hasTrack || CStdUVGen::animatableCoord(t) == (CStdUVGen::TCoord)c;
			sint32 ticks = 0;
			std::string noTime;
			const bool atTick0 = kf->readTime(ticks, noTime) && ticks == 0;
			if (hasTrack && kf->keyCount() > 0 && atTick0)
				continue;
			*values[c] = v;
			// (a controller without keys holds one value: nothing is animated)
			if (kf->keyCount() > 0)
				addToList(slot.Facts.AnimatedRead, std::string(coordNames[c]) + " (" + ctrlClass + NLMISC::toString(", %g at ", v) + kf->timeText(ticks) + ")");
		}
		else
		{
			addToList(slot.Facts.AnimatedNotRead, std::string(coordNames[c]) + " (" + ctrlClass + ")");
		}
	}
	// The settings beside the coordinates, by what the reference exporter plugin makes of each (measured on planes
	// exported with one setting each): it exports a mirrored map as an unmirrored one (the texture clamps on that
	// axis, the modelling program having switched its tile off: WrapU and WrapV above), an Environ map as a map of
	// its map channel with its placement, whatever its mapping and its axes, and a Texture map on another mapping
	// than its map channel as one of its map channel: as this export does. It puts the UVW axes of a Texture map
	// and the real-world scale (the tiling about 0 in place of the middle) into the texture coordinates: this
	// export does not, and no map of the corpus has either. Noise, show map on back and bit 29 of the flags were
	// not exported for the measure.
	{
		std::string text;
		const bool environMap = uvgen->setting(CStdUVGen::SettingEnviron, text);
		for (uint s = 0; s < CStdUVGen::NumSettings; ++s)
		{
			if (!uvgen->setting((CStdUVGen::TSetting)s, text))
				continue;
			switch (s)
			{
			case CStdUVGen::SettingRealWorldScale:
				addToList(slot.Facts.UnreadUnlikeReference, text);
				break;
			case CStdUVGen::SettingAxes:
				addToList(environMap ? slot.Facts.UnreadPlacement : slot.Facts.UnreadUnlikeReference, text);
				break;
			case CStdUVGen::SettingNoise:
			case CStdUVGen::SettingShowOnBackOff:
			case CStdUVGen::SettingFlagBit29:
				addToList(slot.Facts.UnreadNotKnown, text);
				break;
			default:
				addToList(slot.Facts.UnreadPlacement, text);
				break;
			}
		}
	}

	// The animated coordinates: keys of their controllers.
	{
		for (uint c = 0; c < NLMTL::NumTexMatCoords; ++c)
		{
			CReferenceMaker *ctrl = uvgen->controller(CStdUVGen::animatableCoord(c));
			if (!ctrl) continue;
			NLMTL::CParamTrack &t = slot.Tracks[c];
			if (CControlFloatLinear *lin = dynamic_cast<CControlFloatLinear *>(ctrl))
			{
				t.Interpolation = NLMTL::CParamTrack::Linear;
				for (uint k = 0; k < lin->keyCount(); ++k)
					t.Keys.push_back(NLMTL::CTrackKey(lin->keys()[k].Time, lin->keys()[k].Val));
			}
			else if (CControlFloatBezier *bez = dynamic_cast<CControlFloatBezier *>(ctrl))
			{
				t.Interpolation = NLMTL::CParamTrack::Bezier;
				for (uint k = 0; k < bez->keyCount(); ++k)
					t.Keys.push_back(NLMTL::CTrackKey(bez->keys()[k].Time, bez->keys()[k].Val));
			}
			else
			{
				t.Interpolation = NLMTL::CParamTrack::Other;
				t.ControllerClass = ctrl->classDesc()->classId().toString() + " '" + ucstring(ctrl->classDesc()->displayName()).toUtf8() + "'";
			}
			if (CControlKeyFramerBase *kf = dynamic_cast<CControlKeyFramerBase *>(ctrl))
			{
				t.HasRange = kf->range(t.RangeBegin, t.RangeEnd);
				// In a scene read at another time than tick 0, the slot holds the value at that time (read above),
				// which the keys do not give
				sint32 ticks = 0;
				std::string noTime;
				const bool atTick0 = kf->readTime(ticks, noTime) && ticks == 0;
				const bool keyed = !t.Keys.empty() && (t.Interpolation == NLMTL::CParamTrack::Linear || t.Interpolation == NLMTL::CParamTrack::Bezier);
				t.AtTime = keyed && !atTick0;
				float v, ofKeys;
				if (keyed && atTick0 && kf->floatValue(v) && NLMTL::trackValueAtFileTime(t, ofKeys) && v != ofKeys)
				{
					const CStdUVGen::TCoord coord = CStdUVGen::animatableCoord(c);
					*values[coord] = v;
					t.AtTime = true;
					addToList(slot.Facts.AnimatedRead,
					    std::string(coordNames[coord]) + " (" + ucstring(kf->classDesc()->displayName()).toUtf8() + NLMISC::toString(", %g at ", v) + kf->timeText(ticks) + ")");
				}
			}
		}
	}
}

// The path of a bitmap texmap, false when it holds none (or an empty one)
static bool bitmapFileName(CBitmapTex *bitmap, std::string &out)
{
	std::string err;
	return bitmap && bitmap->path(out, err) && !out.empty();
}

// The texmap of a texture slot that is a Reflect/Refract: a cube of the bitmap names it stores (the reading half of
// buildTextureCubeFromReflectRefract). The reference exporter plugin reads these names alone, whatever the source and the
// other settings of the texmap: name i goes to face i of up, down, left, right, front, back (+z, -z, -x, +x, -y, +y), a
// name past the sixth is not read, and an empty name is a file texture without one. The null names of a texmap as made stop
// that plugin in a fatal exception, which it catches: it writes no shape of the node. Here a null name is an empty one. The
// texmap has no placement: the map channel, the UV transform and the tiles are those of any texmap (channel 1, the
// identity, both tiles on), which the slot keeps.
static void extractReflectRefract(CReflectRefract *cube, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages)
{
	std::vector<std::string> names;
	std::string why;
	if (!cube->bitmapNames(names, why))
	{
		messages.push_back("the Reflect/Refract of a texture slot is not read (" + why + "): no texture is built for the slot");
		slot.Kind = NLMTL::TexMapUnsupported;
		slot.ClassName = cube->classDesc()->classId().toString();
		return;
	}
	static const CTextureCube::TFace s_Faces[NLMTL::NumCubeFaces] = { CTextureCube::positive_z, CTextureCube::negative_z, CTextureCube::negative_x,
		CTextureCube::positive_x, CTextureCube::negative_y, CTextureCube::positive_y };
	slot.Kind = NLMTL::TexMapCube;
	for (uint i = 0; i < names.size() && i < NLMTL::NumCubeFaces; ++i)
		slot.CubeFiles[s_Faces[i]] = names[i];
	// (the cube the modelling program renders from the scene is not the reference exporter plugin's either)
	sint32 source;
	if (cube->source(source) && source == CReflectRefract::SourceAutomatic)
		messages.push_back("the Reflect/Refract of a texture slot takes its cube from the scene (source Automatic), which is not exported: the cube is "
		                   "built from the bitmap names the texmap stores; set its source to From File with six bitmaps");
}

// The texmap of a texture slot (the reading half of buildATexture).
static void extractTexMap(CSceneClass *texmap, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages)
{
	slot.resetTexMap();
	if (!texmap) return;
	slot.Name = materialName(texmap);
	if (CReflectRefract *cube = dynamic_cast<CReflectRefract *>(texmap))
	{
		extractReflectRefract(cube, slot, messages);
		return;
	}
	CNelMultiBitmap *multi = dynamic_cast<CNelMultiBitmap *>(texmap);
	CBitmapTex *bitmap = multi ? multi->bitmap() : dynamic_cast<CBitmapTex *>(texmap);
	if (!multi && !bitmap)
	{
		// Not built (the Composite cube map is not decoded yet)
		slot.Kind = NLMTL::TexMapUnsupported;
		slot.ClassName = texmap->classDesc()->classId().toString();
		return;
	}

	// Crop values come from the bitmap (the one a NeL Multi Bitmap extends).
	bool apply;
	if (bitmap && bitmap->cropApply(apply)) slot.CropApply = apply;
	else messages.push_back("a bitmap of a texture slot stores no crop Apply switch: its crop is not applied");
	if (bitmap)
	{
		bitmap->cropValue(CBitmapTex::CropU, slot.CropU);
		bitmap->cropValue(CBitmapTex::CropV, slot.CropV);
		bitmap->cropValue(CBitmapTex::CropW, slot.CropW);
		bitmap->cropValue(CBitmapTex::CropH, slot.CropH);
	}

	if (multi)
	{
		slot.Kind = NLMTL::TexMapMultiBitmap;
		for (uint k = 0; k < NLMTL::NumMultiBitmapFiles; ++k)
			multi->fileName(k, slot.MultiFiles[k]);
		// The bitmap's own file is the viewport preview only.
		bitmapFileName(bitmap, slot.File);
	}
	else
	{
		slot.Kind = NLMTL::TexMapBitmap;
		if (!bitmapFileName(bitmap, slot.File))
			slot.File.clear();
	}

	// UV channel + matrix from the placement
	readUVGen(bitmap ? bitmap->placement() : nullptr, slot);
}

void extractTexMapObject(CSceneClass *texmap, NLMTL::CTextureSlot &slot, std::vector<std::string> &messages)
{
	extractTexMap(texmap, slot, messages);
}

// The placement object a map's coordinates are read from: that of a Bitmap, or of the Bitmap a NeL Multi Bitmap
// extends; NULL for another map
static CStdUVGen *placementOfMap(CSceneClass *texmap)
{
	CNelMultiBitmap *multi = dynamic_cast<CNelMultiBitmap *>(texmap);
	CBitmapTex *bitmap = multi ? multi->bitmap() : dynamic_cast<CBitmapTex *>(texmap);
	return bitmap ? bitmap->placement() : nullptr;
}

// Who holds the map a slot's placement was read from: the Standard material given (the one under the NeL Material)
// has, in its map list, the same map or a map with the same placement object (a Bitmap of its own that shares the
// Coordinates of the slot's map), or the slot holds its placement alone. Left unknown where the Standard material's
// map list cannot be read. A fact for the counts and the comparisons that decides nothing: the defect of the
// original exports it names is told at readUVGen.
static void markMapHolder(NLMTL::CTextureSlot &slot, CSceneClass *texmap, CSceneClass *standard)
{
	if (!texmap || (slot.Kind != NLMTL::TexMapBitmap && slot.Kind != NLMTL::TexMapMultiBitmap))
		return;
	const CReferenceMaker *holder = dynamic_cast<const CReferenceMaker *>(standard);
	const uint count = holder ? CStdMat2::mapCountOf(holder) : 0;
	if (count == 0)
		return;
	const CStdUVGen *placement = placementOfMap(texmap);
	slot.Facts.MapHolder = NLMTL::MapHolderSlotAlone;
	bool on = false;
	for (uint i = 0; i < count; ++i)
	{
		bool enabled = false;
		CSceneClass *held = nullptr;
		if (!CStdMat2::mapOf(holder, i, enabled, held) || !held)
			continue;
		if (held == texmap || (placement && placementOfMap(held) == placement))
		{
			slot.Facts.MapHolder = NLMTL::MapHolderStandardToo;
			on = on || enabled;
		}
	}
	slot.Facts.StandardMapOff = slot.Facts.MapHolder == NLMTL::MapHolderStandardToo && !on;
}

// ---------------------------------------------------------------------------------------------
// NeL material extraction

bool nelControllerValueAtFileTime(NLMTL::TParamId id, CSceneClass *controller, NLMTL::CParamValue &value)
{
	if (!controller || (uint)id >= (uint)NLMTL::ParamCount) return false;
	const NLMTL::CParamInfo &r = NLMTL::paramInfo(id);
	if (r.Flags & NLMTL::FlagDerived) return false;
	switch (r.Type)
	{
	case NLMTL::ParamBool: {
		COnOffController *onOff = dynamic_cast<COnOffController *>(controller);
		bool state;
		if (!onOff || !onOff->stateAtFileTime(state)) return false;
		value = NLMTL::CParamValue::fromBool(state);
		return true;
	}
	case NLMTL::ParamInt:
	case NLMTL::ParamFloat:
	case NLMTL::ParamPercent: {
		if (!dynamic_cast<CControlFloatLinear *>(controller) && !dynamic_cast<CControlFloatBezier *>(controller)) return false;
		float f;
		if (!dynamic_cast<CControlKeyFramerBase *>(controller)->floatValue(f)) return false;
		value = r.Type == NLMTL::ParamInt ? NLMTL::CParamValue::fromInt((sint32)floor(f + 0.5f)) : NLMTL::CParamValue::fromFloat(f);
		return true;
	}
	default:
		return false;
	}
}

static void readScalarParam(const std::vector<SPB2Block> &blocks, uint32 version, NLMTL::TParamId id, NLMTL::CMaterialParams &params,
    std::vector<std::string> &messages)
{
	const NLMTL::CParamInfo &r = NLMTL::paramInfo(id);
	sint pid = NLMTL::scriptParamId(id, version);
	if (pid < 0) return; // not in this script version: the catalogue default stays
	const SPB2Param *p = findPB2Param(blocks, (uint)r.Block, (uint16)pid);
	if (p && !p->HasConstant && p->RefBacked)
	{
		// Driven by a controller: its value at the time of the file (the export plugin reads every parameter at the
		// time slider of its session), where the controller is one that is evaluated here.
		CSceneClass *controller = pb2RefValue(blocks[r.Block], *p);
		NLMTL::CParamValue v;
		bool read;
		try
		{
			read = nelControllerValueAtFileTime(id, controller, v);
		}
		catch (EValueAtTime &e)
		{
			// (a value of a parameter of the material, which extractNelMaterial names)
			e.qualifyParameter(r.Name);
			throw;
		}
		if (read)
		{
			NLMTL::setParam(params, id, v);
			// "a Bezier Float controller", "an On/Off controller"
			const std::string name = ucstring(controller->classDesc()->displayName()).toUtf8();
			const bool vowel = !name.empty() && std::strchr("AEIOUaeiou", name[0]) != NULL;
			sint32 ticks = 0;
			std::string noTime;
			const std::string at = controller->readTime(ticks, noTime) ? controller->timeText(ticks) : std::string("the time of the file");
			params.addNote(id, std::string(vowel ? "driven by an " : "driven by a ") + name + " controller: its value at " + at + " is used",
			    NLMTL::NoteControllerRead);
			return;
		}
		const COnOffController *onOff = dynamic_cast<const COnOffController *>(controller);
		if (onOff && !onOff->valid())
			messages.push_back(r.Name + " is driven by an On/Off controller that is not read (" + onOff->layoutError() + "): the exporter uses " + r.ExportFallback.toString());
	}
	if (!p || !p->HasConstant)
	{
		// Anything else takes the fallback the material builder always used.
		NLMTL::setParam(params, id, r.ExportFallback);
		params.addNote(id, std::string(p ? "driven by a controller that is not read: the exporter uses " : "not stored in the file: the exporter uses ") + r.ExportFallback.toString(),
		    p ? NLMTL::NoteControllerNotRead : NLMTL::NoteNotStored);
		return;
	}
	switch (r.Type)
	{
	case NLMTL::ParamBool: NLMTL::setParam(params, id, NLMTL::CParamValue::fromBool(p->I != 0)); break;
	case NLMTL::ParamInt: NLMTL::setParam(params, id, NLMTL::CParamValue::fromInt(p->I)); break;
	case NLMTL::ParamFloat:
	case NLMTL::ParamPercent: NLMTL::setParam(params, id, NLMTL::CParamValue::fromFloat(p->F[0])); break;
	case NLMTL::ParamColor: NLMTL::setParam(params, id, NLMTL::CParamValue::fromColor(NLMTL::CColorF(p->F[0], p->F[1], p->F[2]))); break;
	case NLMTL::ParamTexMap: break;
	}
}

bool extractNelMaterialBlocks(const std::vector<SPB2Block> &blocks, uint32 version, NLMTL::CMaterialParams &params,
    std::vector<std::string> &messages)
{
	if (!NLMTL::hasParamTable(version))
	{
		messages.push_back(NLMISC::toString("NeL Material script version %u is not one the exporter reads (it reads versions 14 and 15)", version));
		return false;
	}
	params = NLMTL::CMaterialParams();
	params.Kind = NLMTL::MaterialNel;
	params.Version = version;

	// bExportTextureMatrix is keyed with an On/Off controller on some materials (combes_plateaux
	// waterfalls): its state at the time the scene is read at, as the value of every other
	// controller-backed parameter.
	// Otherwise enableUserTexMat is skipped and the material carries no user texture matrix for the
	// anim to drive (the "waterfall not moving" class).
	const std::vector<NLMTL::CParamInfo> &rows = NLMTL::paramCatalogue();
	for (uint i = 0; i < rows.size(); ++i)
		if (rows[i].Type != NLMTL::ParamTexMap)
			readScalarParam(blocks, version, rows[i].Id, params, messages);

	// Texmaps of the eight slots
	for (uint i = 0; i < NLMTL::NumTextureSlots; ++i)
	{
		sint pid = NLMTL::scriptParamId(NLMTL::textureParam(i), version);
		const SPB2Param *p = pid < 0 ? nullptr : findPB2Param(blocks, NLMTL::BlockTextures, (uint16)pid);
		CSceneClass *texmap = p ? pb2RefValue(blocks[NLMTL::BlockTextures], *p) : nullptr;
		try
		{
			extractTexMap(texmap, params.Slots[i], messages);
		}
		catch (EValueAtTime &e)
		{
			e.qualifyParameter(NLMISC::toString("texture slot %u", i + 1));
			throw;
		}
	}
	return true;
}

bool extractNelMaterial(CSceneClass *mtl, NLMTL::CMaterialParams &params, std::vector<std::string> &messages)
{
	if (!isNelMaterial(mtl))
	{
		messages.push_back("not a NeL Material");
		return false;
	}
	// blocks that do not match the definition the file stores would be decoded into other values than the modelling
	// program reads from them: none is read
	std::string mismatch;
	if (nelMaterialBlocksMismatch(mtl, mismatch))
	{
		messages.push_back("its stored data does not match the NeL Material definition stored in the file (" + mismatch + "), so its values are not read");
		return false;
	}
	std::vector<SPB2Block> blocks;
	readObjectPB2Blocks(mtl, blocks);
	const uint32 version = nelMaterialScriptVersion(mtl);
	try
	{
		if (!extractNelMaterialBlocks(blocks, version, params, messages))
			return false;
	}
	catch (EValueAtTime &e)
	{
		// (a value of the material, not of the node that uses it, which the reader of the node names)
		e.setMaterial(materialName(mtl));
		throw;
	}
	params.Name = materialName(mtl);
	// Who holds the map of each slot: the Standard material under this NeL Material too, or the slot alone
	if (blocks.size() > NLMTL::BlockTextures)
	{
		const CNelMaterial *nel = dynamic_cast<const CNelMaterial *>(mtl);
		CSceneClass *standard = nel ? nel->delegate() : nullptr;
		for (uint i = 0; i < NLMTL::NumTextureSlots; ++i)
		{
			sint pid = NLMTL::scriptParamId(NLMTL::textureParam(i), version);
			const SPB2Param *p = pid < 0 ? nullptr : findPB2Param(blocks, NLMTL::BlockTextures, (uint16)pid);
			markMapHolder(params.Slots[i], p ? pb2RefValue(blocks[NLMTL::BlockTextures], *p) : nullptr, standard);
		}
	}
	return true;
}

// ---------------------------------------------------------------------------------------------
// Non-NeL material fallback: only the Standard-material path of the reference exporter's else
// branch matters in the corpus (one instance). No texture (the diffuse texmap of a StdMat2
// rides its Texmaps container — decoded when the corpus needs it), colors from the delegate
// blocks by name.
static CRGBA convertColorF(const float c[3])
{
	float fR = c[0] * 255.f + 0.5f;
	float fG = c[1] * 255.f + 0.5f;
	float fB = c[2] * 255.f + 0.5f;
	clamp(fR, 0.f, 255.f);
	clamp(fG, 0.f, 255.f);
	clamp(fB, 0.f, 255.f);
	return CRGBA((uint8)fR, (uint8)fG, (uint8)fB);
}

static void dumpMaterialStructure(CSceneClass *mtl)
{
	CReferenceMaker *rm = dynamic_cast<CReferenceMaker *>(mtl);
	fprintf(stderr, "MTLDUMP '%s' class %s, %u refs\n", materialName(mtl).c_str(),
	        mtl->classDesc()->classId().toString().c_str(), rm ? rm->nbReferences() : 0);
	for (uint i = 0; rm && i < rm->nbReferences(); ++i)
	{
		CSceneClass *r = dynamic_cast<CSceneClass *>(rm->getReference(i));
		if (!r) { fprintf(stderr, "  ref %u: null\n", i); continue; }
		fprintf(stderr, "  ref %u: class %s sclass 0x%x '%s'\n", i,
		        r->classDesc()->classId().toString().c_str(),
		        (uint)r->classDesc()->superClassId(),
		        ucstring(r->classDesc()->displayName()).toUtf8().c_str());
		if (r->classDesc()->superClassId() == SCLASS_PBLOCK2)
		{
			std::vector<SPB2Block> blocks;
			// hack: wrap the single pblock via its owner walk — read it directly
			SPB2Block blk;
			if (readPB2Block(r, blk))
			{
				fprintf(stderr, "    pb2 blockId %u, %u params\n", blk.BlockId, (uint)blk.Params.size());
				for (uint k = 0; k < blk.Params.size(); ++k)
				{
					const SPB2Param &pp = blk.Params[k];
					fprintf(stderr, "      id %u type 0x%x %s F(%g %g %g %g) I=%d S='%s'",
					        pp.Id, pp.Type, pp.HasConstant ? "const" : "ctrl/ref",
					        pp.F[0], pp.F[1], pp.F[2], pp.F[3], pp.I, pp.S.c_str());
					if (pp.IsTab)
					{
						fprintf(stderr, " tab[");
						for (uint e = 0; e < pp.TabI.size(); ++e)
							fprintf(stderr, "%s%d", e ? " " : "", pp.TabI[e]);
						fprintf(stderr, "]");
					}
					fprintf(stderr, "\n");
				}
			}
		}
		// raw chunks of this ref
		{
			const CStorageContainer::TStorageObjectContainer &orphans = r->orphanedChunks();
			for (CStorageContainer::TStorageObjectConstIt it = orphans.begin(); it != orphans.end(); ++it)
			{
				CStorageRaw *raw = dynamic_cast<CStorageRaw *>(it->second);
				fprintf(stderr, "    chunk 0x%04x sz %d:", it->first, raw ? (int)raw->Value.size() : -1);
				if (raw)
					for (uint b = 0; b < raw->Value.size() && b < 32; ++b)
						fprintf(stderr, " %02x", raw->Value[b]);
				fprintf(stderr, "\n");
			}
		}
		if (r->classDesc()->superClassId() != SCLASS_PBLOCK2)
		{
			// second level (shader/texmaps): show its refs + pblocks
			CReferenceMaker *rm2 = dynamic_cast<CReferenceMaker *>(r);
			for (uint j = 0; rm2 && j < rm2->nbReferences(); ++j)
			{
				CSceneClass *r2 = dynamic_cast<CSceneClass *>(rm2->getReference(j));
				if (!r2) { fprintf(stderr, "    ref %u.%u: null\n", i, j); continue; }
				fprintf(stderr, "    ref %u.%u: class %s sclass 0x%x '%s'\n", i, j,
				        r2->classDesc()->classId().toString().c_str(),
				        (uint)r2->classDesc()->superClassId(),
				        ucstring(r2->classDesc()->displayName()).toUtf8().c_str());
				if (r2->classDesc()->superClassId() == SCLASS_PBLOCK2)
				{
					SPB2Block blk;
					if (readPB2Block(r2, blk))
					{
						fprintf(stderr, "      pb2 blockId %u, %u params\n", blk.BlockId, (uint)blk.Params.size());
						for (uint k = 0; k < blk.Params.size(); ++k)
						{
							const SPB2Param &pp = blk.Params[k];
							fprintf(stderr, "        id %u type 0x%x %s F(%g %g %g %g) I=%d S='%s'\n",
							        pp.Id, pp.Type, pp.HasConstant ? "const" : "ctrl/ref",
							        pp.F[0], pp.F[1], pp.F[2], pp.F[3], pp.I, pp.S.c_str());
						}
					}
				}
			}
		}
	}
}

// Standard material (StdMat/StdMat2, (0x2,0)) — the reference's "not a nel material" branch.
// The values are read where the library's CStdMat2 finds them (any material object read as a
// Standard material: a material of another class gives what its blocks of those ids hold, as the
// reference resolves the names through live ParamDefs; the (blockId, paramId) pairs are
// serialization-stable, values cross-checked against the corpus references).

// A constant read as stored, NULL when the value is not stored as a constant
static const CParamBlock2::SParam *stdConstant(CSceneClass *mtl, CStdMat2::TValue v)
{
	const CParamBlock2::SParam *p = CStdMat2::valueParamOf(dynamic_cast<CReferenceMaker *>(mtl), v);
	return p && p->HasConstant ? p : nullptr;
}

static void buildAStdMaterial(CMaterial &material, SMaterialInfo &materialInfo, CSceneClass *mtl, bool exportLighting)
{
	std::string mtlName = materialName(mtl);
	if (getenv("PMB_DUMP_MTL"))
		dumpMaterialStructure(mtl);

	bool isStdMat = mtl->classDesc()->classId() == CLASSID_STDMAT
		|| mtl->classDesc()->classId() == NLMISC::CClassId(0x00000001, 0x00000000);
	if (!isStdMat)
		fprintf(stderr, "WARNING: material '%s': unhandled material class %s (std fallback)\n",
		        mtlName.c_str(), mtl->classDesc()->classId().toString().c_str());

	CReferenceMaker *mrm = dynamic_cast<CReferenceMaker *>(mtl);
	const bool haveShaderParams = CStdMat2::shaderParamsOf(mrm) != nullptr;

	material.initLighted();

	// Enabled texmaps in the diffuse/opacity/specular slots: the texmaps the reference exporter gets from the material
	// (the program's sub-texmaps, those of its Texmaps object), whatever the maps elements hold
	CSceneClass *pDifTexmap = nullptr, *pOpaTexmap = nullptr, *pSpeTexmap = nullptr;
	for (uint slot = 0; slot < CStdMat2::mapCountOf(mrm); ++slot)
	{
		bool enabled;
		CSceneClass *element;
		if (!CStdMat2::mapOf(mrm, slot, enabled, element) || !enabled) continue;
		CSceneClass *tex = CStdMat2::subTexmapOf(mrm, slot);
		if (!tex) continue;
		if (getenv("PMB_DUMP_MTL"))
			fprintf(stderr, "  map slot %u -> class %s\n", slot, tex->classDesc()->classId().toString().c_str());
		if (slot == CStdMat2::MapDiffuse) pDifTexmap = tex;
		else if (slot == CStdMat2::MapOpacity) pOpaTexmap = tex;
		else if (slot == CStdMat2::MapSpecular) pSpeTexmap = tex;
	}

	// NeL-scripted flags don't exist on standard materials: reference defaults apply
	// (bLightMap 0, bAlphaTest stays 1, force-z flags 0, bUnlighted/alpha/color vertex 0).
	const int bAlphaTest = 1;

	if (pSpeTexmap)
		material.setShader(CMaterial::Specular);
	else
		material.setShader(CMaterial::Normal);

	material.setStainedGlassWindow(false);
	material.setAlphaTest(false);
	material.setBlend(false);

	if (pDifTexmap)
	{
		NLMISC::CClassId tcid = pDifTexmap->classDesc()->classId();
		if (dynamic_cast<CBitmapTex *>(pDifTexmap) || dynamic_cast<CNelMultiBitmap *>(pDifTexmap))
		{
			NLMTL::CTextureSlot slot;
			std::vector<std::string> messages;
			try
			{
				extractTexMap(pDifTexmap, slot, messages);
			}
			catch (EValueAtTime &e)
			{
				e.qualifyParameter("the Diffuse map");
				e.setMaterial(mtlName);
				throw;
			}
			// (the Diffuse map of the Standard material itself: a map a Standard material holds)
			slot.Facts.MapHolder = NLMTL::MapHolderStandardToo;
			NLMTL::CBuildReport report;
			SMaterialDesc texChannel;
			ITexture *pTexture = NLMTL::buildSlotTexture(slot, texChannel, false, NLMTL::CBaseNameResolver(), &report);
			if (texChannel.IndexInMaxMaterial >= 0)
				NLMTL::placementFactsOfSlot(slot, NLMTL::slotLabel(0, slot), false, &report);
			printMessages("WARNING", mtlName, messages);
			printMessages("WARNING", mtlName, report.Warnings);
			printMessages("NOTE", mtlName, report.Notes);
			materialInfo.RemapChannel.resize(1);
			if (texChannel.IndexInMaxMaterial < 0)
			{
				materialInfo.RemapChannel[0].IndexInMaxMaterial = NLMTL::UVGenMissing;
				materialInfo.RemapChannel[0].UVMatrix = NLMTL::CUVMatrix::identity();
			}
			else
				materialInfo.RemapChannel[0] = texChannel;
			material.setTexture(0, pTexture);

			if (pOpaTexmap)
			{
				if (bAlphaTest)
				{
					material.setAlphaTest(true);
					material.setZWrite(true);
				}
				else
				{
					material.setBlend(true);
					material.setZWrite(false);
				}
			}

			if (texChannel.IndexInMaxMaterial >= 0)
				materialInfo.UVRouting[0] = 0;
		}
		else
		{
			fprintf(stderr, "WARNING: material '%s': diffuse texmap class %s not supported\n",
			        mtlName.c_str(), tcid.toString().c_str());
		}
	}

	if (pSpeTexmap)
		fprintf(stderr, "WARNING: material '%s': specular texture cube not implemented\n", mtlName.c_str());

	// Blend mode from opacityType
	{
		int opacityType = 0;
		if (const CParamBlock2::SParam *p = stdConstant(mtl, CStdMat2::OpacityType)) opacityType = p->I;
		if (opacityType == 0)
			material.setBlendFunc(CMaterial::srcalpha, CMaterial::invsrcalpha);
		else
			material.setBlendFunc(CMaterial::srcalpha, CMaterial::one);
	}

	material.setZFunc(CMaterial::lessequal);
	material.setZBias(0.f);

	if (isStdMat && haveShaderParams)
	{
		// Colors, self illumination and opacity from the shader's pblock
		const CParamBlock2::SParam *p;
		float dif[3] = { 0.5f, 0.5f, 0.5f };
		if ((p = stdConstant(mtl, CStdMat2::Diffuse)))
			memcpy(dif, p->F, 12);
		CRGBA nelDiffuse = convertColorF(dif);
		float fOp = 0.0f;
		if ((p = stdConstant(mtl, CStdMat2::Opacity)))
			fOp = p->F[0];
		float fA = fOp * 255.f + 0.5f;
		clamp(fA, 0.f, 255.f);
		nelDiffuse.A = (uint8)fA;
		material.setColor(nelDiffuse);

		if (fOp < 0.99f)
		{
			if (bAlphaTest)
			{
				material.setAlphaTest(true);
				material.setZWrite(true);
			}
			else
			{
				material.setBlend(true);
				material.setZWrite(false);
			}
		}

		CRGBA nelEmissive;
		int bSelfIllumColorOn = 0;
		if ((p = stdConstant(mtl, CStdMat2::UseSelfIllumColor)))
			bSelfIllumColorOn = p->I;
		if (bSelfIllumColorOn)
		{
			float c[3] = { 0, 0, 0 };
			if ((p = stdConstant(mtl, CStdMat2::SelfIllumColor)))
				memcpy(c, p->F, 12);
			nelEmissive = convertColorF(c);
		}
		else
		{
			float amount = 0.0f;
			if ((p = stdConstant(mtl, CStdMat2::SelfIllumAmount)))
				amount = p->F[0];
			float c[3] = { dif[0] * amount, dif[1] * amount, dif[2] * amount };
			nelEmissive = convertColorF(c);
		}

		float amb[3] = { 0, 0, 0 };
		if ((p = stdConstant(mtl, CStdMat2::Ambient)))
			memcpy(amb, p->F, 12);
		CRGBA nelAmbient = convertColorF(amb);

		float spe[3] = { 0, 0, 0 };
		if ((p = stdConstant(mtl, CStdMat2::Specular)))
			memcpy(spe, p->F, 12);
		CRGBA nelSpecular = convertColorF(spe);

		float shininess = 0.0f;
		if ((p = stdConstant(mtl, CStdMat2::SpecularLevel)))
			shininess = p->F[0];
		CRGBAF fColor = nelSpecular;
		fColor *= shininess;
		nelSpecular = fColor;

		shininess = 0.0f;
		if ((p = stdConstant(mtl, CStdMat2::Glossiness)))
			shininess = p->F[0];
		shininess = (float)pow(2.0, shininess * 10.0) * 4.f;

		material.setLighting(true, nelEmissive, nelAmbient, nelDiffuse, nelSpecular, shininess);

		int bDoubleSided = 0;
		if ((p = stdConstant(mtl, CStdMat2::TwoSided)))
			bDoubleSided = p->I;
		material.setDoubleSided(bDoubleSided != 0);
	}

	(void)exportLighting;
	materialInfo.MaterialName = mtlName;
}

// The material of a node without one (CExportNel's default), also what a material that cannot be
// read is exported as.
static void buildDefaultMaterial(CMaterial &material, SMaterialInfo &materialInfo, const std::string &name)
{
	material.initLighted();
	material.setLighting(true, CRGBA::Black, CRGBA::White, CRGBA::White, CRGBA::Black);
	materialInfo.MaterialName = name;
}

static const IMaterialParamsSource *s_ParamsSource = nullptr;

void setMaterialParamsSource(const IMaterialParamsSource *source)
{
	s_ParamsSource = source;
}

const IMaterialParamsSource *materialParamsSource()
{
	return s_ParamsSource;
}

// The parameters the caller holds for a NeL material object, NULL when it holds none.
static const NLMTL::CMaterialParams *sourceParams(CSceneClass *mtl)
{
	return s_ParamsSource && isNelMaterial(mtl) ? s_ParamsSource->materialParams(mtl) : nullptr;
}

static bool s_ValueCheck = false;

void setMaterialValueCheck(bool check)
{
	s_ValueCheck = check;
}

bool materialValueCheck()
{
	return s_ValueCheck;
}

// Builds a NeL material from its parameters; with the value check on, a material whose values NeL would stop on
// is built as the default material instead, and the values are told on standard error
static void buildNelParams(const NLMTL::CMaterialParams &params, const std::string &name, bool exportLighting, CMaterial &material,
    SMaterialInfo &materialInfo)
{
	NLMTL::CBuildOptions options;
	options.ExportLighting = exportLighting;
	// Without the check, the material reaches NL3D as it always did, its asserts included
	options.CheckValues = s_ValueCheck;
	NLMTL::CBuildReport report;
	if (!NLMTL::buildMaterial(params, NLMTL::CBaseNameResolver(), options, material, materialInfo, &report))
	{
		for (size_t i = 0; i < report.Errors.size(); ++i)
			fprintf(stderr, "ERROR: material '%s': %s; the material is built as the default material\n", name.c_str(), report.Errors[i].c_str());
		material = CMaterial();
		materialInfo = SMaterialInfo();
		buildDefaultMaterial(material, materialInfo, name);
		return;
	}
	printMessages("WARNING", name, report.Warnings);
	printMessages("NOTE", name, report.Notes);
}

void buildSceneMaterial(CMaterial &material, SMaterialInfo &materialInfo, CSceneClass *mtl, bool exportLighting)
{
	if (!isNelMaterial(mtl))
	{
		buildAStdMaterial(material, materialInfo, mtl, exportLighting);
		return;
	}

	if (const NLMTL::CMaterialParams *held = sourceParams(mtl))
	{
		// Built as the parameters read from the object would be
		buildNelParams(*held, held->Name, exportLighting, material, materialInfo);
		return;
	}

	uint32 version = nelMaterialScriptVersion(mtl);
	// version 3-era NeL Material (script version 2, snowballs / early NeL): a thin wrapper over a
	// Standard material (ref 0) plus one NeL-flag ParamBlock2 (ref 1). Colors and textures live on
	// the Standard delegate — same structure the live Max exporter resolves via
	// getValueByNameUsingParamBlock2 sub-anim recursion. Script version 14+ (the Ryzom corpus)
	// carries the multi-block nlbp/main/textures/slots table instead.
	if (version > 0 && version < 14)
	{
		CSceneClass *delegate = dynamic_cast<CNelMaterial *>(mtl)->delegate();
		if (delegate && (delegate->classDesc()->classId() == CLASSID_STDMAT || delegate->classDesc()->classId() == NLMISC::CClassId(0x00000001, 0x00000000) || delegate->classDesc()->classId() == NLMISC::CClassId(0x00000002, 0x00000000)))
		{
			buildAStdMaterial(material, materialInfo, delegate, exportLighting);
			// Prefer the NeL material's own name when present.
			std::string n = materialName(mtl);
			if (!n.empty()) materialInfo.MaterialName = n;
			return;
		}
	}

	std::string mtlName = materialName(mtl);
	NLMTL::CMaterialParams params;
	std::vector<std::string> messages;
	if (!extractNelMaterial(mtl, params, messages))
	{
		std::string mismatch;
		if (nelMaterialBlocksMismatch(mtl, mismatch))
		{
			// (the exporters export no file of a node with such a material: MATBUILD::nodeMaterialBlocksMismatch)
			fprintf(stderr, "ERROR: material '%s': %s; the material is built as the default material. Open the file in the modelling "
			                "program and save it, which rewrites the material\n",
			    mtlName.c_str(), messages.back().c_str());
			buildDefaultMaterial(material, materialInfo, mtlName);
			return;
		}
		// The parameter ids of a NeL Material depend on its script version; reading a version
		// without a table with another version's ids gives wrong values (v15 materials were read
		// with the v14 ids before the tables were split).
		fprintf(stderr, "ERROR: material '%s': %s; the material is exported as the default material. Open the file in "
		                "the modelling program with the current NeL Material script and save it to upgrade the material\n",
		    mtlName.c_str(), messages.empty() ? "cannot read the NeL Material" : messages.back().c_str());
		buildDefaultMaterial(material, materialInfo, mtlName);
		return;
	}
	printMessages("WARNING", mtlName, messages);
	buildNelParams(params, mtlName, exportLighting, material, materialInfo);
}

// ---------------------------------------------------------------------------------------------

bool nelMaterialParamsAtFileTime(CSceneClass *mtl, NLMTL::CMaterialParams &params)
{
	if (!nelMaterialHasParamTable(mtl)) return false;
	std::vector<std::string> messages;
	return extractNelMaterial(mtl, params, messages);
}

// An integer or flag of a NeL Material of a script version with a parameter table (the others are not
// built from their blocks: see buildSceneMaterial) as the extraction reads it, def otherwise.
static int nelIntParam(CSceneClass *mtl, NLMTL::TParamId id, int def)
{
	NLMTL::CMaterialParams params;
	if (!nelMaterialParamsAtFileTime(mtl, params)) return def;
	const NLMTL::CParamValue v = NLMTL::getParam(params, id);
	return v.type() == NLMTL::CParamValue::TypeBool ? (v.asBool() ? 1 : 0) : v.asInt();
}

bool hasWaterMaterial(INode &node)
{
	CSceneClass *mtl = materialOf(node);
	if (!mtl) return false;
	if (isMultiMaterial(mtl)) return false; // sub-materials not supported for water
	if (!isNelMaterial(mtl)) return false;
	if (const NLMTL::CMaterialParams *held = sourceParams(mtl)) return held->bWater;
	return nelIntParam(mtl, NLMTL::P_bWater, 0) != 0;
}

static bool needVP(CSceneClass *mtl, NL3D::CMaterial::TShader &shader)
{
	if (!mtl) return false;
	if (isMultiMaterial(mtl))
	{
		std::vector<CSceneClass *> subs;
		getSubMaterials(mtl, subs);
		for (uint i = 0; i < subs.size(); ++i)
			if (needVP(subs[i], shader)) return true;
		return false;
	}
	if (!isNelMaterial(mtl)) return false;
	const NLMTL::CMaterialParams *held = sourceParams(mtl);
	switch (held ? held->iShaderType : nelIntParam(mtl, NLMTL::P_iShaderType, 0))
	{
	case NLMTL::ShaderPerPixelLighting:
		shader = CMaterial::PerPixelLighting;
		return true;
	case NLMTL::ShaderPerPixelLightingNoSpec:
		shader = CMaterial::PerPixelLightingNoSpec;
		return true;
	}
	return false;
}

bool hasMaterialWithShaderForVP(INode &node, NL3D::CMaterial::TShader &shader)
{
	return needVP(materialOf(node), shader);
}

void buildMaterials(std::vector<NL3D::CMaterial> &materials, SMaxMeshBaseBuild &maxBaseBuild, INode &node,
                    bool exportLighting)
{
	maxBaseBuild.FirstMaterial = (uint)materials.size();
	uint nMaterialCount = 0;

	CSceneClass *pNodeMat = materialOf(node);
	if (pNodeMat)
	{
		std::vector<CSceneClass *> subs;
		if (isMultiMaterial(pNodeMat))
			getSubMaterials(pNodeMat, subs);
		if (!subs.empty())
		{
			nMaterialCount = (uint)subs.size();
			materials.resize(materials.size() + nMaterialCount);
			maxBaseBuild.MaterialInfo.resize(nMaterialCount);
			for (uint nSub = 0; nSub < nMaterialCount; nSub++)
			{
				buildSceneMaterial(materials[maxBaseBuild.FirstMaterial + nSub], maxBaseBuild.MaterialInfo[nSub], subs[nSub], exportLighting);
				maxBaseBuild.NeedVertexColor |= maxBaseBuild.MaterialInfo[nSub].AlphaVertex | maxBaseBuild.MaterialInfo[nSub].ColorVertex;
			}
		}
		else
		{
			nMaterialCount = 1;
			materials.resize(materials.size() + 1);
			maxBaseBuild.MaterialInfo.resize(1);
			buildSceneMaterial(materials[maxBaseBuild.FirstMaterial], maxBaseBuild.MaterialInfo[0], pNodeMat, exportLighting);
			maxBaseBuild.NeedVertexColor |= maxBaseBuild.MaterialInfo[0].AlphaVertex | maxBaseBuild.MaterialInfo[0].ColorVertex;
		}
	}

	// Normalize UVRouting
	for (uint i = 0; i < maxBaseBuild.MaterialInfo.size(); i++)
	{
		for (uint j = 0; j < MAX_MAX_TEXTURE; j++)
		{
			uint8 routing = maxBaseBuild.MaterialInfo[i].UVRouting[j];
			if (maxBaseBuild.UVRouting[j] == 0xff)
			{
				maxBaseBuild.UVRouting[j] = routing;
			}
			else
			{
				if (routing != 0xff && routing != maxBaseBuild.UVRouting[j])
				{
					// Active the channel because someone needs it
					maxBaseBuild.UVRouting[j] = (uint8)j;
				}
			}
		}
	}

	// A stage whose map has the map channel of an earlier stage and that this node gives the UV set of that stage:
	// the mesh stores the set once, placed as the earlier map, and the later map's own placement reaches nothing.
	// Said once per map and file, with the first node that routes it so (the same choice as the reference exporter
	// plugin's, which does not say it)
	for (uint i = 0; i < maxBaseBuild.MaterialInfo.size(); i++)
	{
		const SMaterialInfo &info = maxBaseBuild.MaterialInfo[i];
		for (uint k = 0; k < info.RoutedPlacementStages.size() && k < info.RoutedPlacementNotes.size(); k++)
		{
			const uint stage = info.RoutedPlacementStages[k];
			if (stage < MAX_MAX_TEXTURE && maxBaseBuild.UVRouting[stage] != (uint8)stage
			    && firstSaid("routed\n" + info.MaterialName + "\n" + info.RoutedPlacementNotes[k]))
				fprintf(stderr, "WARNING: material '%s'%s, on node '%s': %s\n", info.MaterialName.c_str(), inSource().c_str(), nodeName(node).c_str(),
				    info.RoutedPlacementNotes[k].c_str());
		}
	}

	// If no material exported
	if (nMaterialCount == 0)
	{
		materials.resize(materials.size() + 1);
		nMaterialCount = 1;
		maxBaseBuild.MaterialInfo.resize(1);
		buildDefaultMaterial(materials[maxBaseBuild.FirstMaterial], maxBaseBuild.MaterialInfo[0], "Default");
	}

	maxBaseBuild.NumMaterials = nMaterialCount;
}

} /* namespace MATBUILD */

/* end of file */
