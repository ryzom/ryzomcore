/**
 * \file ut_nel_scene_props.test.cpp
 * \brief The table of the NeL node properties: its shape, its defaults against the constants of
 * the reference exporter plugin, its entry numbers against the ones the exporters use, and the
 * typed reads.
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

#include <gtest/gtest.h>

#include <nel/misc/types_nl.h>
#include <nel/misc/common.h>
#include <nel/misc/file.h>

#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../scene_props.h"

using namespace NLSCENEPROPS;

namespace {

/// The #define lines of a header whose value is one number: name -> number.
std::map<std::string, double> numberDefines(const char *path)
{
	std::map<std::string, double> res;
	NLMISC::CIFile file;
	if (!file.open(path)) return res;
	std::string text;
	text.resize(file.getFileSize());
	if (!text.empty()) file.serialBuffer((uint8 *)&text[0], (uint)text.size());
	std::vector<std::string> lines;
	NLMISC::explode(text, std::string("\n"), lines, false);
	for (size_t i = 0; i < lines.size(); ++i)
	{
		std::vector<std::string> words;
		std::string line = lines[i];
		for (size_t c = 0; c < line.size(); ++c)
			if (line[c] == '\t' || line[c] == '\r' || line[c] == '(' || line[c] == ')') line[c] = ' ';
		NLMISC::explode(line, std::string(" "), words, true);
		if (words.size() < 3 || words[0] != "#define") continue;
		char *end = NULL;
		const double v = strtod(words[2].c_str(), &end);
		if (end == words[2].c_str()) continue;
		// "5.f", "1000.f", "1.4f": the number; an expression (a + b) is no number
		if (*end != '\0' && std::string(end) != "f" && std::string(end) != ".f") continue;
		if (words.size() > 3 && words[3].compare(0, 2, "//") != 0) continue;
		res[words[1]] = v;
	}
	return res;
}

/// A node that stores what the test gave it.
class CTestSource : public INodePropSource
{
public:
	std::map<TNodeProp, CPropValue> Values;
	virtual bool stored(TNodeProp prop, CPropValue &value) const
	{
		std::map<TNodeProp, CPropValue>::const_iterator it = Values.find(prop);
		if (it == Values.end()) return false;
		value = it->second;
		return true;
	}
};

} /* anonymous namespace */

TEST(NelSceneProps, TheTableIsWhole)
{
	std::set<std::string> keys;
	std::set<std::pair<uint32, uint32>> entries;
	for (uint i = 0; i < (uint)NodePropCount; ++i)
	{
		const SNodePropDesc &d = nodePropDesc((TNodeProp)i);
		EXPECT_EQ((uint)d.Id, i);
		ASSERT_TRUE(d.Key && *d.Key) << i;
		EXPECT_TRUE(keys.insert(d.Key).second) << "the key " << d.Key << " is there twice";
		EXPECT_EQ(findNodeProp(d.Key), d.Id);
		EXPECT_TRUE(d.Caption && *d.Caption) << d.Key;
		EXPECT_TRUE(d.Group != NULL) << d.Key;
		EXPECT_LT((uint)d.Rollout, (uint)RolloutCount) << d.Key;
		EXPECT_TRUE(d.Min <= d.Max) << d.Key;
		// a property is stored somewhere
		EXPECT_TRUE(d.MaxSubId != 0 || d.SidecarKey != NULL) << d.Key;
		if (d.MaxSubId)
			EXPECT_TRUE(entries.insert(std::make_pair(d.MaxSubId, d.MaxMask)).second) << "two properties in the entry of " << d.Key;
		// a switch of a .max file says how it is told from the number, and nothing else does
		if (d.MaxSubId && d.Type == PropBool)
			EXPECT_NE(d.MaxRule, MaxValue) << d.Key;
		else if (d.MaxSubId)
			EXPECT_EQ(d.MaxRule, MaxValue) << d.Key;
		// the default is a value of the type and one the property takes
		const CPropValue def = nodePropDefault(d.Id);
		std::string why;
		// the interface threshold says "nothing welded" with a number below the ones an edit gives
		if (d.Id != InterfaceThreshold) EXPECT_TRUE(nodePropAccepts(d.Id, def, why)) << d.Key << ": " << why;
		std::vector<std::string> items;
		nodePropItems(d.Id, items);
		if (d.Type == PropEnum)
		{
			EXPECT_EQ((sint)items.size(), (sint)d.Max + 1) << d.Key;
			EXPECT_EQ(d.Min, 0) << d.Key;
		}
		else if (d.Type != PropString)
			EXPECT_TRUE(items.empty()) << d.Key;
	}
	EXPECT_EQ(findNodeProp("no.such.key"), NodePropCount);
	EXPECT_STREQ(rolloutName(RolloutLod), "LOD & MRM");
	EXPECT_STREQ(rolloutName(RolloutAnimation), "Animation");
}

TEST(NelSceneProps, TheAcceleratorEntryIsItsBits)
{
	std::vector<TNodeProp> props;
	nodePropsOfMaxEntry(1423062561, props);
	ASSERT_EQ(props.size(), 8u);
	uint32 bits = 0, defaults = 0;
	for (size_t i = 0; i < props.size(); ++i)
	{
		const SNodePropDesc &d = nodePropDesc(props[i]);
		EXPECT_EQ(bits & d.MaxMask, 0u) << d.Key;
		bits |= d.MaxMask;
		// the entry a node without one is read as, put together from the defaults of its parts
		const CPropValue def = nodePropDefault(props[i]);
		if (d.Type == PropEnum)
			defaults |= (uint32)def.asInt();
		else if ((d.MaxRule == MaxInvertedBit) != def.asBool())
			defaults |= d.MaxMask;
	}
	EXPECT_EQ(bits, 511u);
	// "not an accelerator, clusterized": NEL3D_APPDATA_ACCEL_DEFAULT
	EXPECT_EQ(defaults, 32u);
	EXPECT_EQ(nodePropOfMaxEntry(1423062561), NodePropCount);
	// the names of a LOD list are the list
	EXPECT_EQ(nodePropOfMaxEntry(1423062537), LodNames);
	EXPECT_EQ(nodePropOfMaxEntry(1423062538), LodNames);
	EXPECT_EQ(nodePropOfMaxEntry(1423062547), LodNames);
	EXPECT_EQ(nodePropOfMaxEntry(1423062548), LodBlendIn);
	EXPECT_EQ(nodePropOfMaxEntry(1970), InstanceShape);
	EXPECT_EQ(nodePropOfMaxEntry(12345), NodePropCount);
	EXPECT_EQ(nodePropOfMaxEntry(0), NodePropCount);
}

TEST(NelSceneProps, EntryNumbersAreTheExportersNumbers)
{
	const std::map<std::string, double> ids = numberDefines(NEL_SCENE_PROPS_EXPORT_IDS);
	ASSERT_GT(ids.size(), 60u) << "export_ids.h was not read";
	struct SPair
	{
		const char *Define;
		TNodeProp Prop;
	};
	const SPair pairs[] = {
		{ "NEL3D_APPDATA_LOD_NAME_COUNT", LodNames }, { "NEL3D_APPDATA_LOD_BLEND_IN", LodBlendIn }, { "NEL3D_APPDATA_LOD_BLEND_OUT", LodBlendOut },
		{ "NEL3D_APPDATA_LOD_COARSE_MESH", LodCoarseMesh }, { "NEL3D_APPDATA_LOD_DYNAMIC_MESH", LodDynamicMesh }, { "NEL3D_APPDATA_LOD_DIST_MAX", LodDistMax },
		{ "NEL3D_APPDATA_LOD_BLEND_LENGTH", LodBlendLength }, { "NEL3D_APPDATA_LOD_MRM", MrmActive }, { "NEL3D_APPDATA_LOD_SKIN_REDUCTION", MrmSkinReduction },
		{ "NEL3D_APPDATA_LOD_NB_LOD", MrmSteps }, { "NEL3D_APPDATA_LOD_DIVISOR", MrmDivisor }, { "NEL3D_APPDATA_LOD_DISTANCE_FINEST", MrmDistFinest },
		{ "NEL3D_APPDATA_LOD_DISTANCE_MIDDLE", MrmDistMiddle }, { "NEL3D_APPDATA_LOD_DISTANCE_COARSEST", MrmDistCoarsest }, { "NEL3D_APPDATA_ACCEL", AccelType },
		{ "NEL3D_APPDATA_INSTANCE_NAME", InstanceName }, { "NEL3D_APPDATA_DONT_ADD_TO_SCENE", DontAddToScene }, { "NEL3D_APPDATA_IGNAME", InstanceGroup },
		{ "NEL3D_APPDATA_DONOTEXPORT", DontExport }, { "NEL3D_APPDATA_EXPORT_NOTE_TRACK", ExportNoteTrack }, { "NEL3D_APPDATA_LUMELSIZEMUL", LumelSizeMul },
		{ "NEL3D_APPDATA_SOFTSHADOW_RADIUS", SoftShadowRadius }, { "NEL3D_APPDATA_SOFTSHADOW_CONELENGTH", SoftShadowConeLength }, { "NEL3D_APPDATA_VEGETABLE", Vegetable },
		{ "NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND", VegetableAlphaBlend }, { "NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_ON_LIGHTED", VegetableAlphaBlendOnLighted },
		{ "NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_OFF_LIGHTED", VegetableAlphaBlendOffLighted },
		{ "NEL3D_APPDATA_VEGETABLE_ALPHA_BLEND_OFF_DOUBLE_SIDED", VegetableAlphaBlendOffDoubleSided }, { "NEL3D_APPDATA_BEND_CENTER", VegetableBendCenter },
		{ "NEL3D_APPDATA_BEND_FACTOR", VegetableBendFactor }, { "NEL3D_APPDATA_VEGETABLE_FORCE_BEST_SIDED_LIGHTING", VegetableForceBestSidedLighting },
		{ "NEL3D_APPDATA_EXPORT_ANIMATED_MATERIALS", AnimatedMaterials }, { "NEL3D_APPDATA_EXPORT_REALTIME_LIGHT", RealtimeLight },
		{ "NEL3D_APPDATA_USE_LIGHT_LOCAL_ATTENUATION", LightLocalAttenuation }, { "NEL3D_APPDATA_EXPORT_LIGHTMAP_LIGHT", LightmapLight },
		{ "NEL3D_APPDATA_EXPORT_AS_SUN_LIGHT", SunLight }, { "NEL3D_APPDATA_VERTEXPROGRAM_ID", VertexProgram },
		{ "NEL3D_APPDATA_LIGHT_DONT_CAST_SHADOW_INTERIOR", DontCastShadowInterior }, { "NEL3D_APPDATA_LIGHT_DONT_CAST_SHADOW_EXTERIOR", DontCastShadowExterior },
		{ "NEL3D_APPDATA_EXPORT_LMC_ENABLED", LmcEnabled }, { "NEL3D_APPDATA_EXPORT_LMC_AMBIENT_START", LmcAmbientAlways },
		{ "NEL3D_APPDATA_REALTIME_AMBIENT_ADD_SUN", RealtimeAmbientAddSun }, { "NEL3D_APPDATA_COLLISION", Collision },
		{ "NEL3D_APPDATA_COLLISION_EXTERIOR", CollisionExterior }, { "NEL3D_APPDATA_CAMERA_COLLISION_MESH_GENERATION", CameraCollision },
		{ "NEL3D_APPDATA_EXPORT_SWT", ExportSwt }, { "NEL3D_APPDATA_EXPORT_SWT_WEIGHT", ExportSwtWeight }, { "NEL3D_APPDATA_BONE_LOD_DISTANCE", BoneLodDistance },
		{ "NEL3D_APPDATA_AUTOMATIC_ANIMATION", AutomaticAnimation }, { "NEL3D_APPDATA_CHARACTER_LOD", CharacterLod }, { "NEL3D_APPDATA_USE_REMANENCE", Remanence },
		{ "NEL3D_APPDATA_REMANENCE_SLICE_NUMBER", RemanenceSliceNumber }, { "NEL3D_APPDATA_REMANENCE_SAMPLING_PERIOD", RemanenceSamplingPeriod },
		{ "NEL3D_APPDATA_REMANENCE_SHIFTING_TEXTURE", RemanenceShiftingTexture }, { "NEL3D_APPDATA_REMANENCE_ROLLUP_RATIO", RemanenceRollupRatio },
		{ "NEL3D_APPDATA_INTERFACE_FILE", InterfaceFile }, { "NEL3D_APPDATA_INTERFACE_THRESHOLD", InterfaceThreshold },
		{ "NEL3D_APPDATA_GET_INTERFACE_NORMAL_FROM_SCENE_OBJECTS", InterfaceNormalsFromScene }, { "NEL3D_APPDATA_EXPORT_NODE_ANIMATION", ExportNodeAnimation },
		{ "NEL3D_APPDATA_EXPORT_ANIMATION_PREFIXE_NAME", AnimationPrefixName }, { "NEL3D_APPDATA_EXPORT_SSS_TRACK", ExportSssTrack },
		{ "NEL3D_APPDATA_INSTANCE_SHAPE", InstanceShape }, { "NEL3D_APPDATA_OCC_MODEL", OcclusionModel }, { "NEL3D_APPDATA_OPEN_OCC_MODEL", OpenOcclusionModel },
		{ "NEL3D_APPDATA_SOUND_GROUP", SoundGroup }, { "NEL3D_APPDATA_ENV_FX", EnvironmentFx }, { "NEL3D_APPDATA_LM_ANIMATED_LIGHT", AnimatedLightName },
		{ "NEL3D_APPDATA_LM_ANIMATED", AnimatedLight }, { "NEL3D_APPDATA_LM_LIGHT_GROUP", LightGroup }, { "NEL3D_APPDATA_ZONE_ROTATE", ZoneRotate },
		{ "NEL3D_APPDATA_ZONE_SYMMETRY", ZoneSymmetry }
	};
	for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i)
	{
		std::map<std::string, double>::const_iterator it = ids.find(pairs[i].Define);
		ASSERT_TRUE(it != ids.end()) << pairs[i].Define << " is not in export_ids.h";
		EXPECT_EQ((double)nodePropDesc(pairs[i].Prop).MaxSubId, it->second) << pairs[i].Define;
	}
	// the rows of a family follow each other
	EXPECT_EQ(nodePropDesc(LmcAmbientNight).MaxSubId, nodePropDesc(LmcAmbientAlways).MaxSubId + 2);
	EXPECT_EQ(nodePropDesc(LmcDiffuseAlways).MaxSubId, nodePropDesc(LmcAmbientAlways).MaxSubId + 16);
	EXPECT_EQ(nodePropDesc(LmcDiffuseNight).MaxSubId, nodePropDesc(LmcDiffuseAlways).MaxSubId + 2);
	EXPECT_EQ(nodePropDesc(WindBias2).MaxSubId, nodePropDesc(WindFrequency0).MaxSubId + 14);
	EXPECT_EQ(nodePropDesc(RadialNormal31).MaxSubId, nodePropDesc(RadialNormal28).MaxSubId + 3);
}

TEST(NelSceneProps, DefaultsAreTheReferenceExportersDefaults)
{
	const std::map<std::string, double> ref = numberDefines(NEL_SCENE_PROPS_REFERENCE_IDS);
	ASSERT_GT(ref.size(), 30u) << "export_appdata.h was not read";
	struct SPair
	{
		const char *Define;
		TNodeProp Prop;
	};
	const SPair pairs[] = {
		{ "NEL3D_APPDATA_LOD_BLEND_IN_DEFAULT", LodBlendIn }, { "NEL3D_APPDATA_LOD_BLEND_OUT_DEFAULT", LodBlendOut },
		{ "NEL3D_APPDATA_LOD_COARSE_MESH_DEFAULT", LodCoarseMesh }, { "NEL3D_APPDATA_LOD_DYNAMIC_MESH_DEFAULT", LodDynamicMesh },
		{ "NEL3D_APPDATA_LOD_DIST_MAX_DEFAULT", LodDistMax }, { "NEL3D_APPDATA_LOD_BLEND_LENGTH_DEFAULT", LodBlendLength },
		{ "NEL3D_APPDATA_LOD_SKIN_REDUCTION_DEFAULT", MrmSkinReduction }, { "NEL3D_APPDATA_LOD_NB_LOD_DEFAULT", MrmSteps },
		{ "NEL3D_APPDATA_LOD_DIVISOR_DEFAULT", MrmDivisor }, { "NEL3D_APPDATA_LOD_DISTANCE_FINEST_DEFAULT", MrmDistFinest },
		{ "NEL3D_APPDATA_LOD_DISTANCE_MIDDLE_DEFAULT", MrmDistMiddle }, { "NEL3D_APPDATA_LOD_DISTANCE_COARSEST_DEFAULT", MrmDistCoarsest },
		{ "NEL3D_APPDATA_SOFTSHADOW_RADIUS_DEFAULT", SoftShadowRadius }, { "NEL3D_APPDATA_SOFTSHADOW_CONELENGTH_DEFAULT", SoftShadowConeLength },
		{ "NEL3D_APPDATA_BEND_FACTOR_DEFAULT", VegetableBendFactor }
	};
	for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i)
	{
		std::map<std::string, double>::const_iterator it = ref.find(pairs[i].Define);
		ASSERT_TRUE(it != ref.end()) << pairs[i].Define << " is not in export_appdata.h";
		const CPropValue def = nodePropDefault(pairs[i].Prop);
		double value = 0;
		switch (def.type())
		{
		case CPropValue::TypeBool: value = def.asBool() ? 1 : 0; break;
		case CPropValue::TypeInt: value = def.asInt(); break;
		case CPropValue::TypeFloat: value = def.asFloat(); break;
		default: FAIL() << pairs[i].Define;
		}
		EXPECT_FLOAT_EQ((float)value, (float)it->second) << pairs[i].Define;
	}
	// the defaults the reference reads without a constant of its own (export_script.cpp, export_scene.cpp,
	// export_remanence.cpp, export_mesh_interface.cpp)
	EXPECT_EQ(nodePropDefault(WindFrequency0).asInt(), 10);
	EXPECT_EQ(nodePropDefault(WindFrequency1).asInt(), 0);
	EXPECT_EQ(nodePropDefault(WindDistXY0).asInt(), 50);
	EXPECT_EQ(nodePropDefault(WindBias2).asInt(), 50);
	EXPECT_EQ(nodePropDefault(WindFrequencyScale).asFloat(), 2.f);
	EXPECT_TRUE(nodePropDefault(RealtimeLight).asBool());
	EXPECT_TRUE(nodePropDefault(LightmapLight).asBool());
	EXPECT_FALSE(nodePropDefault(SunLight).asBool());
	EXPECT_EQ(nodePropDefault(OcclusionModel).asString(), "no occlusion");
	EXPECT_EQ(nodePropDefault(SoundGroup).asString(), "no sound");
	EXPECT_EQ(nodePropDefault(EnvironmentFx).asString(), "no fx");
	EXPECT_EQ(nodePropDefault(RemanenceSliceNumber).asInt(), 2);
	EXPECT_EQ(nodePropDefault(InterfaceThreshold).asFloat(), -1.f);
	EXPECT_EQ(nodePropDefault(LmcAmbientSun).asColor(), NLMISC::CRGBA(0, 0, 0));
	EXPECT_EQ(nodePropDefault(LmcDiffuseNight).asColor(), NLMISC::CRGBA(255, 255, 255));
	EXPECT_TRUE(nodePropDefault(LodNames).asStringList().empty());
}

TEST(NelSceneProps, ValuesAndWhatAPropertyTakes)
{
	std::string why;
	EXPECT_TRUE(nodePropAccepts(LodDistMax, CPropValue::fromFloat(250.5f), why));
	EXPECT_FALSE(nodePropAccepts(LodDistMax, CPropValue::fromFloat(-1.f), why));
	EXPECT_NE(why.find("lod.dist_max"), std::string::npos) << why;
	EXPECT_FALSE(nodePropAccepts(LodDistMax, CPropValue::fromInt(250), why));
	EXPECT_FALSE(nodePropAccepts(LodBlendIn, CPropValue::fromInt(1), why));
	EXPECT_TRUE(nodePropAccepts(LodBlendIn, CPropValue::fromBool(true), why));
	EXPECT_TRUE(nodePropAccepts(LightGroup, CPropValue::fromInt(4), why));
	EXPECT_FALSE(nodePropAccepts(LightGroup, CPropValue::fromInt(5), why));
	EXPECT_FALSE(nodePropAccepts(WindBias0, CPropValue::fromInt(101), why));
	EXPECT_TRUE(nodePropAccepts(MrmSteps, CPropValue::fromInt(4000), why));
	EXPECT_FALSE(nodePropAccepts(RemanenceSliceNumber, CPropValue::fromInt(1), why));
	EXPECT_FALSE(nodePropAccepts(RemanenceSamplingPeriod, CPropValue::fromFloat(0.f), why));
	EXPECT_TRUE(nodePropAccepts(InstanceGroup, CPropValue::fromString("fy_inn"), why));
	EXPECT_FALSE(nodePropAccepts(InstanceGroup, CPropValue::fromString(std::string("a\0b", 3)), why));
	std::vector<std::string> names(LodNamesMax, "lod");
	EXPECT_TRUE(nodePropAccepts(LodNames, CPropValue::fromStringList(names), why));
	names.push_back("one more");
	EXPECT_FALSE(nodePropAccepts(LodNames, CPropValue::fromStringList(names), why));
	EXPECT_TRUE(nodePropAccepts(LmcAmbientSun, CPropValue::fromColor(NLMISC::CRGBA(1, 2, 3)), why));

	EXPECT_EQ(CPropValue::fromBool(true).toString(), "true");
	EXPECT_EQ(CPropValue::fromInt(-3).toString(), "-3");
	EXPECT_EQ(CPropValue::fromFloat(0.5f).toString(), "0.5");
	EXPECT_EQ(CPropValue::fromString("a").toString(), "\"a\"");
	EXPECT_EQ(CPropValue::fromColor(NLMISC::CRGBA(255, 128, 0)).toString(), "255 128 0");
	names.resize(2);
	EXPECT_EQ(CPropValue::fromStringList(names).toString(), "[\"lod\", \"lod\"]");
	EXPECT_TRUE(CPropValue::fromInt(1) != CPropValue::fromBool(true));
	EXPECT_TRUE(CPropValue::fromFloat(1.f) == CPropValue::fromFloat(1.f));
}

TEST(NelSceneProps, ANodeIsReadWithTheDefaultsOfTheExport)
{
	CTestSource node;
	// nothing stored: what the export uses
	EXPECT_TRUE(nodePropBool(node, LodBlendIn));
	EXPECT_EQ(nodePropFloat(node, LodBlendLength), 5.f);
	EXPECT_EQ(nodePropFloat(node, LodDistMax), 1000.f);
	EXPECT_EQ(nodePropInt(node, AccelType), 0);
	EXPECT_TRUE(nodePropBool(node, AccelClusterize));
	EXPECT_TRUE(nodePropBool(node, AccelAudibleLikeVisible));
	EXPECT_EQ(nodePropString(node, InstanceGroup), "");
	EXPECT_EQ(nodePropColor(node, LmcDiffuseAlways), NLMISC::CRGBA(255, 255, 255));
	std::vector<std::string> names(1, "kept");
	nodePropStringList(node, LodNames, names);
	EXPECT_TRUE(names.empty());
	// stored values come first
	node.Values[LodBlendIn] = CPropValue::fromBool(false);
	node.Values[LodDistMax] = CPropValue::fromFloat(80.f);
	node.Values[InstanceGroup] = CPropValue::fromString("fy_inn");
	names.assign(2, "a");
	node.Values[LodNames] = CPropValue::fromStringList(names);
	EXPECT_FALSE(nodePropBool(node, LodBlendIn));
	EXPECT_EQ(nodePropFloat(node, LodDistMax), 80.f);
	EXPECT_EQ(nodePropString(node, InstanceGroup), "fy_inn");
	std::vector<std::string> read;
	nodePropStringList(node, LodNames, read);
	EXPECT_EQ(read, names);
	EXPECT_EQ(nodePropValue(node, LodBlendOut), CPropValue::fromBool(true));
}
