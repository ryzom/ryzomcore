/**
 * \file scene_props.cpp
 * \brief The table of the NeL properties of a scene node, and the typed reads over it.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#include <nel/misc/types_nl.h>
#include "scene_props.h"

#include <cstdio>
#include <cstring>
#include <map>

#include <nel/misc/common.h>
#include <nel/misc/debug.h>
#include <nel/misc/string_common.h>

namespace NLSCENEPROPS {

// ---------------------------------------------------------------------------------------------
// Values

CPropValue CPropValue::fromBool(bool b)
{
	CPropValue v;
	v.m_Type = TypeBool;
	v.m_Bool = b;
	return v;
}

CPropValue CPropValue::fromInt(sint32 i)
{
	CPropValue v;
	v.m_Type = TypeInt;
	v.m_Int = i;
	return v;
}

CPropValue CPropValue::fromFloat(float f)
{
	CPropValue v;
	v.m_Type = TypeFloat;
	v.m_Float = f;
	return v;
}

CPropValue CPropValue::fromString(const std::string &s)
{
	CPropValue v;
	v.m_Type = TypeString;
	v.m_String = s;
	return v;
}

CPropValue CPropValue::fromColor(NLMISC::CRGBA c)
{
	CPropValue v;
	v.m_Type = TypeColor;
	v.m_Color = c;
	return v;
}

CPropValue CPropValue::fromStringList(const std::vector<std::string> &l)
{
	CPropValue v;
	v.m_Type = TypeStringList;
	v.m_List = l;
	return v;
}

bool CPropValue::operator==(const CPropValue &o) const
{
	if (m_Type != o.m_Type) return false;
	switch (m_Type)
	{
	case TypeNone: return true;
	case TypeBool: return m_Bool == o.m_Bool;
	case TypeInt: return m_Int == o.m_Int;
	case TypeFloat: return m_Float == o.m_Float;
	case TypeString: return m_String == o.m_String;
	case TypeColor: return m_Color == o.m_Color;
	case TypeStringList: return m_List == o.m_List;
	}
	return false;
}

std::string CPropValue::toString() const
{
	switch (m_Type)
	{
	case TypeNone: return "none";
	case TypeBool: return m_Bool ? "true" : "false";
	case TypeInt: return NLMISC::toString("%d", (int)m_Int);
	case TypeFloat: return NLMISC::toString("%.9g", (double)m_Float);
	case TypeString: return "\"" + m_String + "\"";
	case TypeColor: return NLMISC::toString("%u %u %u", (uint)m_Color.R, (uint)m_Color.G, (uint)m_Color.B);
	case TypeStringList: {
		std::string r = "[";
		for (size_t i = 0; i < m_List.size(); ++i)
			r += (i ? ", \"" : "\"") + m_List[i] + "\"";
		return r + "]";
	}
	}
	return std::string();
}

// ---------------------------------------------------------------------------------------------
// The table

namespace {

// The entries of the NeL scripts are numbered from this base; a few live elsewhere.
const uint32 B = 1423062000;

const uint32 G = KindGeometry;
const uint32 L = KindLight;
const uint32 H = KindHelper;
const uint32 BN = KindBone;
const uint32 N = KindNelObject;
const uint32 P = KindPatch;
// what an instance of an instance group can be
const uint32 I = KindGeometry | KindHelper | KindNelObject;

const char *const OcclusionModels = "no occlusion|SINGLEWINDOW|DOUBLEWINDOW|THINDOOR|THICKDOOR|WOODWALL|BRICKWALL|STONEWALL|CURTAIN";
const char *const EnvironmentFxs = "no fx|GENERIC|PADDEDCELL|ROOM|BATHROOM|LIVINGROOM|STONEROOM|AUDITORIUM|CONCERTHALL|CAVE|ARENA|HANGAR|CARPETEDHALLWAY|HALLWAY|"
                                   "STONECORRIDOR|ALLEY|FOREST|CITY|MOUNTAINS|QUARRY|PLAIN|PARKINGLOT|SEWERPIPE|UNDERWATER|DRUGGED|DIZZY|PSYCHOTIC";

// The largest number a range ends at when only its start matters.
const double Far = 1000000000.0;

// Id, key, type, default, range, .max entry, bits, rule, sidecar key, inverted there, kinds, rollout, group, caption, items.
// The defaults are those of the reference exporter plugin for an absent entry (export_appdata.h and the
// readers of nel_mesh_lib), not those its dialog shows.
const SNodePropDesc s_Table[] = {
	// LOD & MRM
	{ LodNames, "lod.names", PropStringList, "", 0, 0, B + 537, 0, MaxValue, NULL, false, G, RolloutLod, "LOD", "LOD meshes (from near to far)", "" },
	{ LodBlendIn, "lod.blend_in", PropBool, "1", 0, 0, B + 548, 0, MaxNonZero, NULL, false, G, RolloutLod, "LOD", "Blend in", "" },
	{ LodBlendOut, "lod.blend_out", PropBool, "1", 0, 0, B + 549, 0, MaxNonZero, NULL, false, G, RolloutLod, "LOD", "Blend out", "" },
	{ LodCoarseMesh, "lod.coarse_mesh", PropBool, "0", 0, 0, B + 550, 0, MaxNonZero, NULL, false, G, RolloutLod, "LOD", "Coarse mesh", "" },
	{ LodDynamicMesh, "lod.dynamic_mesh", PropBool, "0", 0, 0, B + 551, 0, MaxNonZero, NULL, false, G, RolloutLod, "LOD", "Dynamic mesh", "" },
	{ LodDistMax, "lod.dist_max", PropFloat, "1000", 0, Far, B + 552, 0, MaxValue, NULL, false, G, RolloutLod, "LOD", "Dist Max", "" },
	{ LodBlendLength, "lod.blend_length", PropFloat, "5", 0, Far, B + 553, 0, MaxValue, NULL, false, G, RolloutLod, "LOD", "Blend length", "" },
	{ MrmActive, "mrm.active", PropBool, "0", 0, 0, B + 554, 0, MaxNonZero, NULL, false, G, RolloutLod, "MRM", "Active MRM", "" },
	{ MrmSkinReduction, "mrm.skin_reduction", PropEnum, "1", 0, 2, B + 555, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Skin reduction", "Min|Max|Best" },
	{ MrmSteps, "mrm.steps", PropInt, "11", 0, 0, B + 556, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Steps count", "" },
	{ MrmDivisor, "mrm.divisor", PropInt, "20", 0, 0, B + 557, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Divisor poly", "" },
	{ MrmDistFinest, "mrm.dist_finest", PropFloat, "5", 0, 0, B + 558, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Dist Finest", "" },
	{ MrmDistMiddle, "mrm.dist_middle", PropFloat, "30", 0, 0, B + 559, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Dist middle", "" },
	{ MrmDistCoarsest, "mrm.dist_coarsest", PropFloat, "200", 0, 0, B + 560, 0, MaxValue, NULL, false, G, RolloutLod, "MRM", "Dist coarsest", "" },
	{ BoneLodDistance, "bone.lod_distance", PropFloat, "0", 0, Far, B + 615, 0, MaxValue, "nel_lodDisableDistance", false, BN, RolloutLod, "Bones",
	    "LOD Bones: disable distance (0 means always activated)", "" },
	{ CharacterLod, "lod.character", PropBool, "0", 0, 0, B + 618, 0, MaxEqualsOne, NULL, false, G, RolloutLod, "Character", "Export as Lod character (.clod)", "" },

	// Accelerator: the first five and the last three are the bits of one entry
	{ AccelType, "accel.type", PropEnum, "0", 0, 2, B + 561, 3, MaxValue, NULL, false, G, RolloutAccelerator, "", "Accelerator", "Not an accelerator|Portal|Cluster" },
	{ AccelClusterize, "accel.clusterize", PropBool, "1", 0, 0, B + 561, 32, MaxNonZero, NULL, false, I, RolloutAccelerator, "", "Clusterize", "" },
	{ AccelDynamicPortal, "accel.dynamic_portal", PropBool, "0", 0, 0, B + 561, 16, MaxNonZero, NULL, false, G, RolloutAccelerator, "", "Dynamic Portal", "" },
	{ AccelFatherVisible, "accel.father_visible", PropBool, "0", 0, 0, B + 561, 4, MaxNonZero, NULL, false, G, RolloutAccelerator, "", "Father visible", "" },
	{ AccelVisibleFromFather, "accel.visible_from_father", PropBool, "0", 0, 0, B + 561, 8, MaxNonZero, NULL, false, G, RolloutAccelerator, "", "Visible from father", "" },
	{ OcclusionModel, "accel.occlusion_model", PropString, "no occlusion", 0, 0, 84682540, 0, MaxValue, NULL, false, G, RolloutAccelerator, "Audio properties",
	    "Occlusion model", OcclusionModels },
	{ OpenOcclusionModel, "accel.open_occlusion_model", PropString, "no occlusion", 0, 0, 84682541, 0, MaxValue, NULL, false, G, RolloutAccelerator, "Audio properties",
	    "Open portal occlusion model", OcclusionModels },
	{ SoundGroup, "accel.sound_group", PropString, "no sound", 0, 0, 84682542, 0, MaxValue, NULL, false, G, RolloutAccelerator, "Audio properties", "Sound group", "" },
	{ EnvironmentFx, "accel.environment_fx", PropString, "no fx", 0, 0, 84682543, 0, MaxValue, NULL, false, G, RolloutAccelerator, "Audio properties", "Environment FX",
	    EnvironmentFxs },
	{ AccelAudibleLikeVisible, "accel.audible_like_visible", PropBool, "1", 0, 0, B + 561, 64, MaxInvertedBit, NULL, false, G, RolloutAccelerator, "Audio properties",
	    "Audible like visible", "" },
	{ AccelFatherAudible, "accel.father_audible", PropBool, "0", 0, 0, B + 561, 128, MaxNonZero, NULL, false, G, RolloutAccelerator, "Audio properties", "Father audible", "" },
	{ AccelAudibleFromFather, "accel.audible_from_father", PropBool, "0", 0, 0, B + 561, 256, MaxNonZero, NULL, false, G, RolloutAccelerator, "Audio properties",
	    "Audible from father", "" },

	// Instance
	{ InstanceShape, "instance.shape", PropString, "", 0, 0, 1970, 0, MaxValue, NULL, false, I, RolloutInstance, "Instance", "Instance shape", "" },
	{ InstanceName, "instance.name", PropString, "", 0, 0, B + 562, 0, MaxValue, "nel_instance_name", false, I, RolloutInstance, "Instance", "Instance name", "" },
	{ InstanceGroup, "instance.group", PropString, "", 0, 0, B + 564, 0, MaxValue, NULL, false, I | L, RolloutInstance, "Instance", "Instance group name", "" },
	{ DontAddToScene, "instance.dont_add_to_scene", PropBool, "0", 0, 0, B + 563, 0, MaxNonZero, NULL, false, I, RolloutInstance, "Instance", "Don't add to scene", "" },
	{ DontExport, "instance.dont_export", PropBool, "0", 0, 0, B + 565, 0, MaxNonZero, "nel_shape", true, G | N, RolloutInstance, "Instance", "Don't export the shape", "" },
	{ CameraCollision, "collision.camera", PropEnum, "0", 0, 3, B + 671, 0, MaxValue, NULL, false, G, RolloutInstance, "Collision", "Camera collision",
	    "Automatic|Disable|Forced|Camera collision only" },
	{ Collision, "collision.mesh", PropBool, "0", 0, 0, B + 613, 0, MaxEqualsOne, NULL, false, G, RolloutInstance, "Collision", "Collision mesh", "" },
	{ CollisionExterior, "collision.exterior", PropBool, "0", 0, 0, B + 614, 0, MaxNonZero, NULL, false, G, RolloutInstance, "Collision", "Collision mesh exterior", "" },

	// Lighting
	{ LumelSizeMul, "light.lumel_size_mul", PropFloat, "1", 0.0001, Far, B + 567, 0, MaxValue, NULL, false, G, RolloutLighting, "Lightmap", "Lumel size multiplier", "" },
	{ SoftShadowRadius, "light.soft_shadow_radius", PropFloat, "1.4", 0, Far, B + 568, 0, MaxValue, NULL, false, L, RolloutLighting, "Properties for lights",
	    "Soft shadow radius", "" },
	{ SoftShadowConeLength, "light.soft_shadow_cone_length", PropFloat, "15", 0, Far, B + 569, 0, MaxValue, NULL, false, L, RolloutLighting, "Properties for lights",
	    "Soft shadow cone length", "" },
	{ LightLocalAttenuation, "light.local_attenuation", PropBool, "0", 0, 0, B + 589, 0, MaxEqualsOne, NULL, false, G, RolloutLighting, "Realtime lighting",
	    "Use per vertex lighting attenuation", "" },
	{ DontCastShadowInterior, "light.dont_cast_shadow_interior", PropBool, "0", 0, 0, B + 636, 0, MaxNonZero, NULL, false, I, RolloutLighting, "Realtime lighting",
	    "Don't cast shadow for interior", "" },
	{ DontCastShadowExterior, "light.dont_cast_shadow_exterior", PropBool, "0", 0, 0, B + 637, 0, MaxNonZero, NULL, false, I, RolloutLighting, "Realtime lighting",
	    "Don't cast shadow for exterior", "" },
	{ RealtimeLight, "light.realtime", PropBool, "1", 0, 0, B + 588, 0, MaxEqualsOne, NULL, false, L, RolloutLighting, "Properties for lights", "RealTime light", "" },
	{ SunLight, "light.sun", PropBool, "0", 0, 0, B + 591, 0, MaxEqualsOne, NULL, false, L, RolloutLighting, "Properties for lights", "RealTime sun light", "" },
	{ LightmapLight, "light.lightmap", PropBool, "1", 0, 0, B + 590, 0, MaxEqualsOne, NULL, false, L, RolloutLighting, "Properties for lights", "LightMap light", "" },
	{ LightGroup, "light.group", PropEnum, "0", 0, 4, 41654687, 0, MaxValue, NULL, false, L, RolloutLighting, "Properties for lights", "Light group",
	    "Always on|Landscape diffuse (sun)|Night cycle|Day cycle|Landscape ambient" },
	{ AnimatedLightName, "light.animation_name", PropString, "", 0, 0, 41654685, 0, MaxValue, NULL, false, L, RolloutLighting, "Properties for lights",
	    "LightMap animation name", "" },
	{ AnimatedLight, "light.animated", PropBool, "0", 0, 0, 41654686, 0, MaxNonZero, NULL, false, L, RolloutLighting, "Properties for lights", "Animated dynamic light", "" },
	{ RealtimeAmbientAddSun, "light.ambient_add_sun", PropBool, "0", 0, 0, B + 672, 0, MaxEqualsOne, NULL, false, L, RolloutLighting, "Properties for lights",
	    "Add realtime ambient light with sun ambient", "" },

	// LMC: the compression terms of the 8 bits lightmaps, per light group
	{ LmcEnabled, "lmc.enabled", PropBool, "0", 0, 0, B + 638, 0, MaxEqualsOne, NULL, false, G, RolloutLmc, "", "Use 8 bits lightmaps", "" },
	{ LmcAmbientAlways, "lmc.ambient.always", PropColor, "0 0 0", 0, 0, B + 639, 0, MaxValue, NULL, false, G, RolloutLmc, "Always group", "Ambient", "" },
	{ LmcAmbientSun, "lmc.ambient.sun", PropColor, "0 0 0", 0, 0, B + 640, 0, MaxValue, NULL, false, G, RolloutLmc, "Sun group", "Ambient", "" },
	{ LmcAmbientNight, "lmc.ambient.night", PropColor, "0 0 0", 0, 0, B + 641, 0, MaxValue, NULL, false, G, RolloutLmc, "Night group", "Ambient", "" },
	{ LmcDiffuseAlways, "lmc.diffuse.always", PropColor, "255 255 255", 0, 0, B + 655, 0, MaxValue, NULL, false, G, RolloutLmc, "Always group", "Diffuse", "" },
	{ LmcDiffuseSun, "lmc.diffuse.sun", PropColor, "255 255 255", 0, 0, B + 656, 0, MaxValue, NULL, false, G, RolloutLmc, "Sun group", "Diffuse", "" },
	{ LmcDiffuseNight, "lmc.diffuse.night", PropColor, "255 255 255", 0, 0, B + 657, 0, MaxValue, NULL, false, G, RolloutLmc, "Night group", "Diffuse", "" },

	// Vegetable
	{ Vegetable, "vegetable.enabled", PropBool, "0", 0, 0, B + 580, 0, MaxEqualsOne, NULL, false, G, RolloutVegetable, "", "Vegetable", "" },
	{ VegetableAlphaBlend, "vegetable.alpha_blend", PropEnum, "0", 0, 1, B + 581, 0, MaxValue, NULL, false, G, RolloutVegetable, "", "Alpha blend",
	    "On (double sided)|Off" },
	{ VegetableAlphaBlendOnLighted, "vegetable.alpha_blend_on_lighting", PropEnum, "0", 0, 1, B + 582, 0, MaxValue, NULL, false, G, RolloutVegetable, "Alpha blend on",
	    "Lighting", "Lighted, precomputed|Unlighted" },
	{ VegetableAlphaBlendOffLighted, "vegetable.alpha_blend_off_lighting", PropEnum, "0", 0, 2, B + 583, 0, MaxValue, NULL, false, G, RolloutVegetable, "Alpha blend off",
	    "Lighting", "Lighted, precomputed|Lighted, dynamic|Unlighted" },
	{ VegetableAlphaBlendOffDoubleSided, "vegetable.alpha_blend_off_double_sided", PropBool, "0", 0, 0, B + 584, 0, MaxNonZero, NULL, false, G, RolloutVegetable,
	    "Alpha blend off", "Double sided", "" },
	{ VegetableForceBestSidedLighting, "vegetable.force_best_sided_lighting", PropBool, "0", 0, 0, B + 616, 0, MaxNonZero, NULL, false, G, RolloutVegetable, "",
	    "Force best sided lighting", "" },
	{ VegetableBendCenter, "vegetable.bend_center", PropEnum, "0", 0, 1, B + 585, 0, MaxValue, NULL, false, G, RolloutVegetable, "", "Bend center", "Center null|Center Z" },
	{ VegetableBendFactor, "vegetable.bend_factor", PropFloat, "1", 0, 1, B + 586, 0, MaxValue, NULL, false, G, RolloutVegetable, "", "Bend factor (0 to 1)", "" },

	// VertexProgram: the wind tree values are sliders of 0 to 100 and two scales
	{ VertexProgram, "vertex_program.type", PropEnum, "0", 0, 1, B + 592, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "", "Vertex program", "Disable|Wind Tree" },
	{ WindFrequencyScale, "wind_tree.frequency_scale", PropFloat, "2", 0, Far, B + 609, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Frequency scale", "" },
	{ WindDistanceScale, "wind_tree.distance_scale", PropFloat, "2", 0, Far, B + 610, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance scale", "" },
	{ WindFrequency0, "wind_tree.frequency.0", PropInt, "10", 0, 100, B + 593, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Frequency, level 0", "" },
	{ WindFrequency1, "wind_tree.frequency.1", PropInt, "0", 0, 100, B + 594, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Frequency, level 1", "" },
	{ WindFrequency2, "wind_tree.frequency.2", PropInt, "0", 0, 100, B + 595, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Frequency, level 2", "" },
	{ WindFrequencyWindFactor0, "wind_tree.frequency_wind_factor.0", PropInt, "0", 0, 100, B + 596, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree",
	    "Frequency wind factor, level 0", "" },
	{ WindFrequencyWindFactor1, "wind_tree.frequency_wind_factor.1", PropInt, "0", 0, 100, B + 597, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree",
	    "Frequency wind factor, level 1", "" },
	{ WindFrequencyWindFactor2, "wind_tree.frequency_wind_factor.2", PropInt, "0", 0, 100, B + 598, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree",
	    "Frequency wind factor, level 2", "" },
	{ WindDistXY0, "wind_tree.distance_xy.0", PropInt, "50", 0, 100, B + 599, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance XY, level 0", "" },
	{ WindDistXY1, "wind_tree.distance_xy.1", PropInt, "0", 0, 100, B + 600, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance XY, level 1", "" },
	{ WindDistXY2, "wind_tree.distance_xy.2", PropInt, "0", 0, 100, B + 601, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance XY, level 2", "" },
	{ WindDistZ0, "wind_tree.distance_z.0", PropInt, "0", 0, 100, B + 602, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance Z, level 0", "" },
	{ WindDistZ1, "wind_tree.distance_z.1", PropInt, "0", 0, 100, B + 603, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance Z, level 1", "" },
	{ WindDistZ2, "wind_tree.distance_z.2", PropInt, "0", 0, 100, B + 604, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Distance Z, level 2", "" },
	{ WindBias0, "wind_tree.bias.0", PropInt, "50", 0, 100, B + 605, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Bias, level 0", "" },
	{ WindBias1, "wind_tree.bias.1", PropInt, "50", 0, 100, B + 606, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Bias, level 1", "" },
	{ WindBias2, "wind_tree.bias.2", PropInt, "50", 0, 100, B + 607, 0, MaxValue, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Bias, level 2", "" },
	{ WindSpecular, "wind_tree.specular", PropBool, "0", 0, 0, B + 608, 0, MaxEqualsOne, NULL, false, G, RolloutVertexProgram, "Wind Tree", "Specular lighting", "" },

	// Misc
	{ FloatingObject, "misc.floating_object", PropBool, "0", 0, 0, B + 570, 0, MaxNonZero, NULL, false, 0, RolloutMisc, "", "Floating object", "" },
	{ ExportSwt, "skeleton.weight_template", PropBool, "0", 0, 0, B + 611, 0, MaxNonZero, NULL, false, BN, RolloutMisc, "Skeleton template weight", "Enable", "" },
	{ ExportSwtWeight, "skeleton.weight", PropFloat, "0", 0, 1, B + 612, 0, MaxValue, NULL, false, BN, RolloutMisc, "Skeleton template weight", "Weight (0 to 1)", "" },
	{ ZoneSymmetry, "ligo.symmetry", PropBool, "0", 0, 0, 1266703979, 0, MaxNonZero, NULL, false, P, RolloutMisc, "Ligoscape", "Symmetry", "" },
	{ ZoneRotate, "ligo.rotate", PropInt, "0", 0, 3, 1266703978, 0, MaxValue, NULL, false, P, RolloutMisc, "Ligoscape", "Rotation", "" },
	// (no control of the node properties dialog has it: the zone export and the ligo plugin read it, and take the
	// mask of the zone from its bounding box when it is on)
	{ ZoneUseBoundingBox, "ligo.use_bounding_box", PropBool, "0", 0, 0, 1342141818, 0, MaxNonZero, NULL, false, P, RolloutMisc, "Ligoscape", "Mask from the bounding box", "" },
	{ BoneScale, "bone.scale", PropBool, "0", 0, 0, B + 619, 0, MaxEqualsOne, NULL, false, BN, RolloutMisc, "Bone Scale", "Enable", "" },
	{ BoneScaleNameExt, "bone.scale_name_ext", PropString, "", 0, 0, B + 620, 0, MaxValue, NULL, false, BN, RolloutMisc, "Bone Scale", "Bone reference name extension", "" },
	// a model read through assimp only: a .max file finds the skeleton by the name Bip01 and takes the scale
	// rule of a bone from its transform
	{ SkeletonRoot, "skeleton.root", PropBool, "0", 0, 0, 0, 0, MaxValue, "nel_skeleton_root", false, BN, RolloutMisc, "Skeleton", "Skeleton root", "" },
	{ BoneUnheritScale, "bone.unherit_scale", PropBool, "0", 0, 0, 0, 0, MaxValue, "nel_unheritScale", false, BN, RolloutMisc, "Skeleton", "Unherit scale", "" },
	{ RadialNormal28, "radial_normal.29", PropString, "", 0, 0, 2089254647u, 0, MaxValue, NULL, false, G, RolloutMisc, "Radial Normals", "Smooth group 29", "" },
	{ RadialNormal29, "radial_normal.30", PropString, "", 0, 0, 2089254648u, 0, MaxValue, NULL, false, G, RolloutMisc, "Radial Normals", "Smooth group 30", "" },
	{ RadialNormal30, "radial_normal.31", PropString, "", 0, 0, 2089254649u, 0, MaxValue, NULL, false, G, RolloutMisc, "Radial Normals", "Smooth group 31", "" },
	{ RadialNormal31, "radial_normal.32", PropString, "", 0, 0, 2089254650u, 0, MaxValue, NULL, false, G, RolloutMisc, "Radial Normals", "Smooth group 32", "" },
	{ InterfaceFile, "interface.file", PropString, "", 0, 0, B + 700, 0, MaxValue, NULL, false, G, RolloutMisc, "Mesh interfaces", "Interface .max file", "" },
	{ InterfaceThreshold, "interface.threshold", PropFloat, "-1", 0, 0, B + 701, 0, MaxValue, NULL, false, G, RolloutMisc, "Mesh interfaces", "Interface weld threshold", "" },
	{ InterfaceNormalsFromScene, "interface.normals_from_scene", PropBool, "0", 0, 0, B + 702, 0, MaxNonZero, NULL, false, G, RolloutMisc, "Mesh interfaces",
	    "Get interface normals from scene objects", "" },
	{ Remanence, "remanence.enabled", PropBool, "0", 0, 0, B + 631, 0, MaxNonZero, NULL, false, G, RolloutMisc, "Remanence", "Use remanence", "" },
	{ RemanenceShiftingTexture, "remanence.shifting_texture", PropBool, "0", 0, 0, B + 634, 0, MaxNonZero, NULL, false, G, RolloutMisc, "Remanence",
	    "Shift texture at start of animation", "" },
	{ RemanenceSliceNumber, "remanence.slice_number", PropInt, "2", 2, 1000000, B + 632, 0, MaxValue, NULL, false, G, RolloutMisc, "Remanence", "Slice number", "" },
	{ RemanenceSamplingPeriod, "remanence.sampling_period", PropFloat, "0.02", 0.0001, Far, B + 633, 0, MaxValue, NULL, false, G, RolloutMisc, "Remanence", "Sampling period", "" },
	{ RemanenceRollupRatio, "remanence.rollup_ratio", PropFloat, "1", 0.0001, Far, B + 635, 0, MaxValue, NULL, false, G, RolloutMisc, "Remanence", "Rollup ratio", "" },

	// Animation
	{ ExportNodeAnimation, "animation.export_node", PropBool, "0", 0, 0, B + 800, 0, MaxEqualsOne, NULL, false, KindAny, RolloutAnimation, "", "Export node animation", "" },
	{ AnimationPrefixName, "animation.prefix_name", PropBool, "0", 0, 0, B + 801, 0, MaxNonZero, NULL, false, KindAny, RolloutAnimation, "",
	    "Prefix tracks with node name (instance name or, if empty, node name)", "" },
	{ AnimatedMaterials, "animation.materials", PropBool, "0", 0, 0, B + 587, 0, MaxNonZero, NULL, false, G, RolloutAnimation, "", "Export animated materials", "" },
	{ ExportNoteTrack, "animation.note_track", PropBool, "0", 0, 0, B + 566, 0, MaxNonZero, NULL, false, KindAny, RolloutAnimation, "", "Export note track", "" },
	{ AutomaticAnimation, "animation.automatic", PropBool, "0", 0, 0, B + 617, 0, MaxNonZero, NULL, false, G, RolloutAnimation, "",
	    "Allow automatic animation (a shape \"obj.shape\" binds \"obj.anim\")", "" },
	{ ExportSssTrack, "animation.sss_track", PropBool, "0", 0, 0, B + 802, 0, MaxNonZero, NULL, false, KindAny, RolloutAnimation, "",
	    "Export SSS track (Skeleton Spawn Script)", "" },
};

const uint s_TableSize = sizeof(s_Table) / sizeof(s_Table[0]);

const char *const s_RolloutNames[RolloutCount] = { "LOD & MRM", "Accelerator", "Instance", "Lighting", "LMC", "Vegetable", "VertexProgram", "Misc", "Animation" };

void split(const char *text, char separator, std::vector<std::string> &parts)
{
	parts.clear();
	if (!text || !*text) return;
	const char *start = text;
	for (const char *c = text;; ++c)
	{
		if (*c == separator || *c == '\0')
		{
			parts.push_back(std::string(start, c - start));
			if (*c == '\0') break;
			start = c + 1;
		}
	}
}

} /* anonymous namespace */

const SNodePropDesc &nodePropDesc(TNodeProp prop)
{
	nlassert(s_TableSize == (uint)NodePropCount);
	nlassert((uint)prop < s_TableSize);
	nlassert(s_Table[prop].Id == prop);
	return s_Table[prop];
}

TNodeProp findNodeProp(const std::string &key)
{
	for (uint i = 0; i < s_TableSize; ++i)
		if (key == s_Table[i].Key) return s_Table[i].Id;
	return NodePropCount;
}

TNodeProp nodePropOfMaxEntry(uint32 subId)
{
	if (subId == 0) return NodePropCount;
	const SNodePropDesc &names = nodePropDesc(LodNames);
	if (subId > names.MaxSubId && subId <= names.MaxSubId + LodNamesMax) return LodNames;
	TNodeProp found = NodePropCount;
	for (uint i = 0; i < s_TableSize; ++i)
	{
		if (s_Table[i].MaxSubId != subId) continue;
		// an entry of several properties is no single one
		if (s_Table[i].MaxMask != 0) return NodePropCount;
		found = s_Table[i].Id;
	}
	return found;
}

void nodePropsOfMaxEntry(uint32 subId, std::vector<TNodeProp> &props)
{
	props.clear();
	if (subId == 0) return;
	const SNodePropDesc &names = nodePropDesc(LodNames);
	if (subId > names.MaxSubId && subId <= names.MaxSubId + LodNamesMax)
	{
		props.push_back(LodNames);
		return;
	}
	for (uint i = 0; i < s_TableSize; ++i)
		if (s_Table[i].MaxSubId == subId) props.push_back(s_Table[i].Id);
}

const char *rolloutName(TRollout rollout)
{
	nlassert((uint)rollout < (uint)RolloutCount);
	return s_RolloutNames[rollout];
}

void nodePropItems(TNodeProp prop, std::vector<std::string> &items)
{
	split(nodePropDesc(prop).Items, '|', items);
}

void nodeNameReferences(const std::vector<std::string> &names, const std::vector<const INodePropSource *> &props, std::vector<SNodeNameReference> &refs)
{
	refs.clear();
	std::map<std::string, std::vector<size_t> > nodesOfName;
	for (size_t i = 0; i < names.size(); ++i)
		nodesOfName[NLMISC::toLowerAscii(names[i])].push_back(i);
	static const TNodeProp pivots[] = { RadialNormal28, RadialNormal29, RadialNormal30, RadialNormal31 };
	for (size_t i = 0; i < names.size() && i < props.size(); ++i)
	{
		if (!props[i])
			continue;
		std::vector<std::pair<TNodeProp, std::string> > named;
		std::vector<std::string> lods;
		nodePropStringList(*props[i], LodNames, lods);
		for (size_t l = 0; l < lods.size(); ++l)
			if (!lods[l].empty())
				named.push_back(std::make_pair(LodNames, lods[l]));
		for (size_t p = 0; p < sizeof(pivots) / sizeof(pivots[0]); ++p)
		{
			const std::string pivot = nodePropString(*props[i], pivots[p]);
			if (!pivot.empty())
				named.push_back(std::make_pair(pivots[p], pivot));
		}
		if (nodePropBool(*props[i], BoneScale) && !nodePropString(*props[i], BoneScaleNameExt).empty())
			named.push_back(std::make_pair(BoneScaleNameExt, names[i] + nodePropString(*props[i], BoneScaleNameExt)));
		for (size_t n = 0; n < named.size(); ++n)
		{
			SNodeNameReference ref;
			ref.Node = i;
			ref.Prop = named[n].first;
			ref.Name = named[n].second;
			std::map<std::string, std::vector<size_t> >::const_iterator it = nodesOfName.find(NLMISC::toLowerAscii(ref.Name));
			if (it != nodesOfName.end())
				ref.Named = it->second;
			refs.push_back(ref);
		}
	}
}

bool nodePropIsRadialPivot(TNodeProp prop)
{
	return prop >= RadialNormal28 && prop <= RadialNormal31;
}

std::string ambiguousNodeReferenceText(const std::vector<std::string> &names, const std::vector<std::string> &where, const SNodeNameReference &ref)
{
	const SNodePropDesc &d = nodePropDesc(ref.Prop);
	std::string nodes;
	for (size_t i = 0; i < ref.Named.size(); ++i)
	{
		if (i)
			nodes += "; ";
		nodes += "'" + (ref.Named[i] < names.size() ? names[ref.Named[i]] : std::string()) + "'";
		if (ref.Named[i] < where.size() && !where[ref.Named[i]].empty())
			nodes += " " + where[ref.Named[i]];
	}
	if (nodePropIsRadialPivot(ref.Prop))
		return NLMISC::toString("the node '%s' names the node '%s' (%s: %s, %s), and %u nodes of the scene have that name (%s). The export takes the "
		                        "nearest of them to the node as the pivot (the first the file stores when two are as near): give each of these nodes a name of "
		                        "its own",
		    ref.Node < names.size() ? names[ref.Node].c_str() : "", ref.Name.c_str(), d.Group, d.Caption, d.Key, (uint)ref.Named.size(), nodes.c_str());
	return NLMISC::toString("ASSET ERROR: the node '%s' names the node '%s' (%s: %s, %s), and %u nodes of the scene have that name (%s). Which of "
	                        "them is meant is in nothing the file stores, and no export follows the reference: give each of these nodes a name "
	                        "of its own",
	    ref.Node < names.size() ? names[ref.Node].c_str() : "", ref.Name.c_str(), d.Group, d.Caption, d.Key, (uint)ref.Named.size(), nodes.c_str());
}

bool nodePropReadByShapeProcess(TNodeProp prop)
{
	switch (prop)
	{
	// read by the processes of other outputs alone
	case CharacterLod:
	case OcclusionModel:
	case OpenOcclusionModel:
	case SoundGroup:
	case EnvironmentFx:
	case InstanceShape:
	case InstanceName:
	case InstanceGroup:
	case DontAddToScene:
	case DontCastShadowInterior:
	case DontCastShadowExterior:
	case Vegetable:
	case VegetableAlphaBlend:
	case VegetableAlphaBlendOnLighted:
	case VegetableAlphaBlendOffLighted:
	case VegetableAlphaBlendOffDoubleSided:
	case VegetableForceBestSidedLighting:
	case VegetableBendCenter:
	case VegetableBendFactor:
	case FloatingObject:
	case ExportSwt:
	case ExportSwtWeight:
	case ZoneSymmetry:
	case ZoneRotate:
	case ZoneUseBoundingBox:
	case BoneScale:
	case BoneScaleNameExt:
	case SkeletonRoot:
	case BoneUnheritScale:
	case ExportNodeAnimation:
	case AnimationPrefixName:
	case ExportNoteTrack:
	case ExportSssTrack:
	// read for the lightmap scene alone (the receivers, the lights, the compensation colors): the shape the shape
	// process writes is the one before its lightmaps
	case LumelSizeMul:
	case SoftShadowRadius:
	case SoftShadowConeLength:
	case RealtimeLight:
	case SunLight:
	case LightmapLight:
	case LightGroup:
	case RealtimeAmbientAddSun:
	case LmcEnabled:
	case LmcAmbientAlways:
	case LmcAmbientSun:
	case LmcAmbientNight:
	case LmcDiffuseAlways:
	case LmcDiffuseSun:
	case LmcDiffuseNight:
	// read for the default animation of a node alone
	case AnimatedLight:
	case AnimatedLightName:
		return false;
	default:
		return true;
	}
}

bool nodePropBuiltFromGltf(TNodeProp prop)
{
	switch (prop)
	{
	// the switches that select a node for a shape
	case DontExport:
	case AccelType:
	case Collision:
	case CollisionExterior:
		return true;
	case LodBlendIn:
	case LodBlendOut:
	case LodDynamicMesh:
	case LodDistMax:
	case LodBlendLength:
	case AnimatedMaterials:
	case AutomaticAnimation:
		return true;
	// read from the node once they differ from what the file was converted with (the numbers of an MRM, which is
	// built from the mesh the file holds; the camera collision of the shape)
	case MrmSkinReduction:
	case MrmSteps:
	case MrmDivisor:
	case MrmDistFinest:
	case MrmDistMiddle:
	case MrmDistCoarsest:
	case CameraCollision:
		return true;
	// the parameters of the wind tree program, which the build makes from the node as the build of the .max file does
	// (NLGLTF::nodeVertexProgram). The program itself is not: the vertex colors of the mesh, which it puts into the data
	// of the conversion, come with it.
	case WindFrequencyScale:
	case WindDistanceScale:
	case WindFrequency0:
	case WindFrequency1:
	case WindFrequency2:
	case WindFrequencyWindFactor0:
	case WindFrequencyWindFactor1:
	case WindFrequencyWindFactor2:
	case WindDistXY0:
	case WindDistXY1:
	case WindDistXY2:
	case WindDistZ0:
	case WindDistZ1:
	case WindDistZ2:
	case WindBias0:
	case WindBias1:
	case WindBias2:
	case WindSpecular:
		return true;
	default:
		return false;
	}
}

TNodeShapeSwitch nodeShapeSwitch(const INodePropSource &source)
{
	// (a portal or a cluster: the kind is two bits of the entry, and its other bits are options)
	if (nodePropInt(source, AccelType) != 0)
		return NodeAccelerator;
	if (nodePropBool(source, CollisionExterior))
		return NodeCollisionMeshExterior;
	if (nodePropBool(source, Collision))
		return NodeCollisionMesh;
	if (nodePropBool(source, DontExport))
		return NodeFlaggedOff;
	return NodeGivesShape;
}

bool nodePropSelectsShape(TNodeProp prop)
{
	return prop == DontExport || prop == AccelType || prop == Collision || prop == CollisionExterior;
}

uint32 nodePropKeptOutputs(TNodeProp prop)
{
	switch (prop)
	{
	// the skeleton export reads the bones and nothing else of the table
	case BoneLodDistance:
	case BoneScale:
	case BoneScaleNameExt:
	case SkeletonRoot:
	case BoneUnheritScale:
		return KeptSkeleton | KeptAnimation;
	case ExportSwt:
	case ExportSwtWeight:
		return KeptSkeletonWeights;
	case ZoneSymmetry:
	case ZoneRotate:
	case ZoneUseBoundingBox:
		return KeptZones;
	// (the vegetable process leaves a character LOD out)
	case CharacterLod:
		return KeptCharacterLods | KeptVegetables;
	case Vegetable:
	case VegetableAlphaBlend:
	case VegetableAlphaBlendOnLighted:
	case VegetableAlphaBlendOffLighted:
	case VegetableAlphaBlendOffDoubleSided:
	case VegetableForceBestSidedLighting:
	case VegetableBendCenter:
	case VegetableBendFactor:
		return KeptVegetables;
	case ExportNodeAnimation:
	case AnimationPrefixName:
	case ExportNoteTrack:
	case ExportSssTrack:
		return KeptAnimation;
	// the node is a vegetable, a character LOD or a zone only when it is not flagged off; a receiver and an
	// occluder of the lightmaps only as a shape; its default animation is written only then. (The instance group
	// process does not read the switch: a node with a group name is an instance of it either way.)
	case DontExport:
		return KeptLightmapScene | KeptVegetables | KeptCharacterLods | KeptZones | KeptShapeAnimations;
	// a collision mesh is no instance and no shape, its file is named after the instance group, and it has no
	// default animation
	case Collision:
	case CollisionExterior:
		return KeptInstanceGroups | KeptLightmapScene | KeptCollision | KeptShapeAnimations;
	case InstanceGroup:
		return KeptInstanceGroups | KeptLightmapScene | KeptCollision;
	// the animation process prefixes the tracks of a node with its instance name
	case InstanceName:
		return KeptInstanceGroups | KeptLightmapScene | KeptAnimation;
	// the material tracks of the animation and of the default animation of a shape
	case AnimatedMaterials:
		return KeptInstanceGroups | KeptLightmapScene | KeptAnimation | KeptShapeAnimations;
	case AutomaticAnimation:
		return KeptInstanceGroups | KeptLightmapScene | KeptShapeAnimations;
	// the light tracks of the default animation
	case AnimatedLight:
	case AnimatedLightName:
		return KeptInstanceGroups | KeptLightmapScene | KeptShapeAnimations;
	// the radial normals are normals of the mesh build: of the meshes of the lightmap scene, of the vegetables and of the
	// character LODs (the instance groups hold no mesh)
	case RadialNormal28:
	case RadialNormal29:
	case RadialNormal30:
	case RadialNormal31:
		return KeptLightmapScene | KeptVegetables | KeptCharacterLods;
	default:
		break;
	}
	if (prop >= NodePropCount)
		return KeptAll;
	// what the mesh build of the shape library reads (buildBaseMeshInterface, buildMeshInterface, buildMRMParameters):
	// the vegetable and character LOD exporters build their meshes with it too. The vertex program type puts the
	// vertex colors into the mesh, from which a vegetable takes its bend weights; the others are named in the same
	// sources, and what the two builds make of them is not sorted.
	switch (prop)
	{
	case VertexProgram:
	case CameraCollision:
	case LightLocalAttenuation:
	case LodCoarseMesh:
	case MrmSteps:
	case MrmDivisor:
	case MrmSkinReduction:
	case MrmDistFinest:
	case MrmDistMiddle:
	case MrmDistCoarsest:
		return KeptInstanceGroups | KeptLightmapScene | KeptVegetables | KeptCharacterLods;
	default:
		break;
	}
	// every other row that is sorted: read by the shape process, the instance group process or the lightmaps
	switch (nodePropDesc(prop).Rollout)
	{
	case RolloutLod:
	case RolloutAccelerator:
	case RolloutInstance:
	case RolloutLighting:
	case RolloutLmc:
	case RolloutVertexProgram:
		return KeptInstanceGroups | KeptLightmapScene;
	default:
		break;
	}
	switch (prop)
	{
	case InterfaceFile:
	case InterfaceThreshold:
	case InterfaceNormalsFromScene:
	case Remanence:
	case RemanenceShiftingTexture:
	case RemanenceSliceNumber:
	case RemanenceSamplingPeriod:
	case RemanenceRollupRatio:
	case FloatingObject:
		return KeptInstanceGroups | KeptLightmapScene;
	default:
		return KeptAll;
	}
}

CPropValue nodePropDefault(TNodeProp prop)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	switch (desc.Type)
	{
	case PropBool:
		return CPropValue::fromBool(desc.Default[0] == '1');
	case PropInt:
	case PropEnum: {
		sint32 v = 0;
		NLMISC::fromString(std::string(desc.Default), v);
		return CPropValue::fromInt(v);
	}
	case PropFloat: {
		float v = 0.f;
		NLMISC::fromString(std::string(desc.Default), v);
		return CPropValue::fromFloat(v);
	}
	case PropString:
		return CPropValue::fromString(desc.Default);
	case PropColor: {
		int r = 0, g = 0, b = 0;
		sscanf(desc.Default, "%d %d %d", &r, &g, &b);
		return CPropValue::fromColor(NLMISC::CRGBA((uint8)r, (uint8)g, (uint8)b));
	}
	case PropStringList:
		return CPropValue::fromStringList(std::vector<std::string>());
	}
	return CPropValue();
}

bool nodePropAccepts(TNodeProp prop, const CPropValue &value, std::string &why)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	const bool ranged = desc.Min != 0 || desc.Max != 0;
	switch (desc.Type)
	{
	case PropBool:
		if (value.type() != CPropValue::TypeBool)
		{
			why = NLMISC::toString("%s is a switch: it takes true or false.", desc.Key);
			return false;
		}
		return true;
	case PropInt:
	case PropEnum:
		if (value.type() != CPropValue::TypeInt)
		{
			why = NLMISC::toString("%s takes a whole number.", desc.Key);
			return false;
		}
		if (ranged && (value.asInt() < desc.Min || value.asInt() > desc.Max))
		{
			why = NLMISC::toString("%s takes %d to %d, not %d.", desc.Key, (int)desc.Min, (int)desc.Max, (int)value.asInt());
			return false;
		}
		return true;
	case PropFloat:
		if (value.type() != CPropValue::TypeFloat)
		{
			why = NLMISC::toString("%s takes a number.", desc.Key);
			return false;
		}
		// a number that is none (the result of 0 / 0) or infinite is no value a file stores and reads back
		if (!NLMISC::isValidDouble((double)value.asFloat()))
		{
			why = NLMISC::toString("%s takes a finite number.", desc.Key);
			return false;
		}
		if (ranged && (value.asFloat() < desc.Min || value.asFloat() > desc.Max))
		{
			if (desc.Max >= Far)
				why = NLMISC::toString("%s takes %g or more, not %g.", desc.Key, desc.Min, (double)value.asFloat());
			else
				why = NLMISC::toString("%s takes %g to %g, not %g.", desc.Key, desc.Min, desc.Max, (double)value.asFloat());
			return false;
		}
		return true;
	case PropString:
		if (value.type() != CPropValue::TypeString)
		{
			why = NLMISC::toString("%s takes a text.", desc.Key);
			return false;
		}
		if (value.asString().find('\0') != std::string::npos)
		{
			why = NLMISC::toString("%s takes a text without a NUL character.", desc.Key);
			return false;
		}
		return true;
	case PropColor:
		if (value.type() != CPropValue::TypeColor)
		{
			why = NLMISC::toString("%s takes a color.", desc.Key);
			return false;
		}
		return true;
	case PropStringList:
		if (value.type() != CPropValue::TypeStringList)
		{
			why = NLMISC::toString("%s takes a list of names.", desc.Key);
			return false;
		}
		if (value.asStringList().size() > LodNamesMax)
		{
			why = NLMISC::toString("%s takes at most %u names, not %u.", desc.Key, LodNamesMax, (uint)value.asStringList().size());
			return false;
		}
		for (size_t i = 0; i < value.asStringList().size(); ++i)
		{
			if (value.asStringList()[i].find('\0') != std::string::npos)
			{
				why = NLMISC::toString("%s takes names without a NUL character.", desc.Key);
				return false;
			}
		}
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// Reading

CPropValue nodePropValue(const INodePropSource &source, TNodeProp prop)
{
	CPropValue value;
	if (source.stored(prop, value)) return value;
	return nodePropDefault(prop);
}

bool nodePropBool(const INodePropSource &source, TNodeProp prop)
{
	nlassert(nodePropDesc(prop).Type == PropBool);
	return nodePropValue(source, prop).asBool();
}

sint32 nodePropInt(const INodePropSource &source, TNodeProp prop)
{
	nlassert(nodePropDesc(prop).Type == PropInt || nodePropDesc(prop).Type == PropEnum);
	return nodePropValue(source, prop).asInt();
}

float nodePropFloat(const INodePropSource &source, TNodeProp prop)
{
	nlassert(nodePropDesc(prop).Type == PropFloat);
	return nodePropValue(source, prop).asFloat();
}

std::string nodePropString(const INodePropSource &source, TNodeProp prop)
{
	nlassert(nodePropDesc(prop).Type == PropString);
	return nodePropValue(source, prop).asString();
}

NLMISC::CRGBA nodePropColor(const INodePropSource &source, TNodeProp prop)
{
	nlassert(nodePropDesc(prop).Type == PropColor);
	return nodePropValue(source, prop).asColor();
}

void nodePropStringList(const INodePropSource &source, TNodeProp prop, std::vector<std::string> &list)
{
	nlassert(nodePropDesc(prop).Type == PropStringList);
	list = nodePropValue(source, prop).asStringList();
}

} /* namespace NLSCENEPROPS */

/* end of file */
