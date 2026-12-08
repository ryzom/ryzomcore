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

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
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
		{ "NEL3D_APPDATA_ZONE_SYMMETRY", ZoneSymmetry }, { "NEL3D_APPDATA_LIGO_USE_BOUNDINGBOX", ZoneUseBoundingBox }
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
	// a number that is none, or infinite, is no value of a row with a range or without one
	for (TNodeProp prop : { LodDistMax, MrmDistFinest, InterfaceThreshold })
	{
		for (float v : { std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
		{
			EXPECT_FALSE(nodePropAccepts(prop, CPropValue::fromFloat(v), why)) << nodePropDesc(prop).Key << " " << v;
			EXPECT_NE(why.find("finite"), std::string::npos) << why;
		}
	}
	EXPECT_TRUE(nodePropAccepts(MrmDistFinest, CPropValue::fromFloat(std::numeric_limits<float>::max()), why)) << why;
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

/// The text of a source file.
std::string textOf(const std::string &path)
{
	std::string text;
	NLMISC::CIFile file;
	if (!file.open(path)) return text;
	text.resize(file.getFileSize());
	if (!text.empty()) file.serialBuffer((uint8 *)&text[0], (uint)text.size());
	return text;
}

/// Every word of a text that starts with a prefix, the prefix left out (a word: letters, digits, '_').
void wordsAfter(const std::string &text, const char *prefix, std::set<std::string> &words)
{
	const size_t length = strlen(prefix);
	for (size_t at = text.find(prefix); at != std::string::npos; at = text.find(prefix, at + 1))
	{
		size_t end = at + length;
		while (end < text.size() && (isalnum((unsigned char)text[end]) || text[end] == '_'))
			++end;
		words.insert(text.substr(at + length, end - at - length));
	}
}

TEST(NelSceneProps, ARowTheShapeProcessDoesNotReadIsInNoneOfItsSources)
{
	// The shape process: the shape exporter's library and what it shares with the other exporters. The header of
	// the entry numbers and the reader of the table name every row.
	std::vector<std::string> files;
	const char *const folders[] = { "/pipeline_max_export_shape", "/pipeline_max_export_common" };
	for (size_t d = 0; d < sizeof(folders) / sizeof(folders[0]); ++d)
	{
		std::error_code ec;
		for (std::filesystem::directory_iterator it(std::string(NEL_SCENE_PROPS_TOOLS_DIR) + folders[d], ec), end; !ec && it != end; it.increment(ec))
			files.push_back(it->path().generic_string());
	}
	std::set<std::string> defines, names;
	uint sources = 0;
	for (size_t f = 0; f < files.size(); ++f)
	{
		const std::string name = std::filesystem::path(files[f]).filename().generic_string();
		const std::string ext = std::filesystem::path(files[f]).extension().generic_string();
		if ((ext != ".cpp" && ext != ".h") || name == "export_ids.h" || name == "node_props.h" || name == "node_props.cpp")
			continue;
		// (the lightmap scene and the default animations are outputs of their own, held by the test of the kept outputs)
		if (name.compare(0, 15, "lm_scene_build.") == 0 || name.compare(0, 11, "anim_build.") == 0)
			continue;
		// (and the instances of an instance group are the instance group export's, which the editor asks of the same file)
		if (name == "max_scene_instances.cpp")
			continue;
		const std::string text = textOf(files[f]);
		ASSERT_FALSE(text.empty()) << files[f];
		wordsAfter(text, "NEL3D_APPDATA_", defines);
		wordsAfter(text, "NLSCENEPROPS::", names);
		++sources;
	}
	ASSERT_GT(sources, 20u) << "the sources of the shape process were not found under " << NEL_SCENE_PROPS_TOOLS_DIR;
	ASSERT_GT(defines.size(), 15u);
	// by the entry: a source that names the entry of a row reads the row (and every row of the same entry)
	const std::map<std::string, double> ids = numberDefines(NEL_SCENE_PROPS_EXPORT_IDS);
	std::set<uint32> entries;
	for (std::set<std::string>::const_iterator it = defines.begin(); it != defines.end(); ++it)
	{
		std::map<std::string, double>::const_iterator id = ids.find("NEL3D_APPDATA_" + *it);
		if (id != ids.end())
			entries.insert((uint32)id->second);
	}
	// by the name: the rows that are said not to be read, with their names
#define NL_ROW(x) { #x, x }
	const struct
	{
		const char *Name;
		TNodeProp Prop;
	} notRead[] = {
		NL_ROW(CharacterLod), NL_ROW(OcclusionModel), NL_ROW(OpenOcclusionModel), NL_ROW(SoundGroup), NL_ROW(EnvironmentFx), NL_ROW(InstanceShape),
		NL_ROW(InstanceName), NL_ROW(InstanceGroup), NL_ROW(DontAddToScene), NL_ROW(DontCastShadowInterior), NL_ROW(DontCastShadowExterior),
		NL_ROW(Vegetable), NL_ROW(VegetableAlphaBlend), NL_ROW(VegetableAlphaBlendOnLighted), NL_ROW(VegetableAlphaBlendOffLighted),
		NL_ROW(VegetableAlphaBlendOffDoubleSided), NL_ROW(VegetableForceBestSidedLighting), NL_ROW(VegetableBendCenter), NL_ROW(VegetableBendFactor),
		NL_ROW(FloatingObject), NL_ROW(ExportSwt), NL_ROW(ExportSwtWeight), NL_ROW(ZoneSymmetry), NL_ROW(ZoneRotate), NL_ROW(ZoneUseBoundingBox),
		NL_ROW(BoneScale), NL_ROW(BoneScaleNameExt), NL_ROW(SkeletonRoot), NL_ROW(BoneUnheritScale), NL_ROW(ExportNodeAnimation),
		NL_ROW(AnimationPrefixName), NL_ROW(ExportNoteTrack), NL_ROW(ExportSssTrack), NL_ROW(WindFrequencyScale), NL_ROW(WindDistanceScale),
		NL_ROW(WindFrequency0), NL_ROW(WindFrequency1), NL_ROW(WindFrequency2), NL_ROW(WindFrequencyWindFactor0), NL_ROW(WindFrequencyWindFactor1),
		NL_ROW(WindFrequencyWindFactor2), NL_ROW(WindDistXY0), NL_ROW(WindDistXY1), NL_ROW(WindDistXY2), NL_ROW(WindDistZ0), NL_ROW(WindDistZ1),
		NL_ROW(WindDistZ2), NL_ROW(WindBias0), NL_ROW(WindBias1), NL_ROW(WindBias2), NL_ROW(WindSpecular), NL_ROW(RadialNormal28), NL_ROW(RadialNormal29),
		NL_ROW(RadialNormal30), NL_ROW(RadialNormal31), NL_ROW(LumelSizeMul), NL_ROW(SoftShadowRadius), NL_ROW(SoftShadowConeLength),
		NL_ROW(RealtimeLight), NL_ROW(SunLight), NL_ROW(LightmapLight), NL_ROW(LightGroup), NL_ROW(RealtimeAmbientAddSun), NL_ROW(LmcEnabled),
		NL_ROW(LmcAmbientAlways), NL_ROW(LmcAmbientSun), NL_ROW(LmcAmbientNight), NL_ROW(LmcDiffuseAlways), NL_ROW(LmcDiffuseSun),
		NL_ROW(LmcDiffuseNight), NL_ROW(AnimatedLight), NL_ROW(AnimatedLightName)
	};
#undef NL_ROW
	std::set<int> listed;
	for (size_t i = 0; i < sizeof(notRead) / sizeof(notRead[0]); ++i)
	{
		const SNodePropDesc &d = nodePropDesc(notRead[i].Prop);
		EXPECT_FALSE(nodePropReadByShapeProcess(notRead[i].Prop)) << d.Key;
		EXPECT_FALSE(names.count(notRead[i].Name)) << "a source of the shape process names the row " << notRead[i].Name << " (" << d.Key
		                                           << "): the shape process reads it";
		EXPECT_FALSE(d.MaxSubId && entries.count(d.MaxSubId)) << "a source of the shape process names the entry " << d.MaxSubId << " of the row "
		                                                      << d.Key << ": the shape process reads it";
		listed.insert((int)notRead[i].Prop);
	}
	uint read = 0;
	for (int p = 0; p < (int)NodePropCount; ++p)
	{
		// a row that is not read is one of this list: a row that leaves the readers is checked here
		if (!nodePropReadByShapeProcess((TNodeProp)p))
			EXPECT_TRUE(listed.count(p)) << nodePropDesc((TNodeProp)p).Key << " is said not to be read, and is not in the list of this test";
		else
			++read;
		// what the build from a glTF reads from the node is what the shape process reads
		if (nodePropBuiltFromGltf((TNodeProp)p))
			EXPECT_TRUE(nodePropReadByShapeProcess((TNodeProp)p)) << nodePropDesc((TNodeProp)p).Key;
	}
	EXPECT_EQ(read + listed.size(), (size_t)NodePropCount);
	std::cout << sources << " sources, " << entries.size() << " entries named; " << read << " rows read, " << listed.size() << " not" << std::endl;
}

TEST(NelSceneProps, ARowAProcessReadsHasThatProcessInItsKeptOutputs)
{
	// The sources of each process that writes an output a converted glTF holds as bytes: the folder of its
	// exporter, or the files of the shape library that build it. A row whose entry or name they name has that
	// output in its mask (nodePropKeptOutputs): a change of it in the glTF must not pass that output as current.
	struct SProcess
	{
		const char *Path;
		// (a file name must start with it; NULL: every source of the folder)
		const char *Prefix;
		uint32 Kind;
	};
	const SProcess processes[] = {
		{ "/pipeline_max_export_anim", NULL, KeptAnimation }, { "/pipeline_max_export_ig", NULL, KeptInstanceGroups },
		{ "/pipeline_max_export_cmb", NULL, KeptCollision }, { "/pipeline_max_export_skel", NULL, KeptSkeleton },
		{ "/pipeline_max_export_swt", NULL, KeptSkeletonWeights }, { "/pipeline_max_export_veget", NULL, KeptVegetables },
		{ "/pipeline_max_export_clod", NULL, KeptCharacterLods }, { "/pipeline_max_export_zone", NULL, KeptZones },
		{ "/pipeline_max_export_pacs_prim", NULL, KeptPacsPrimitives }, { "/pipeline_max_export_shape", "lm_scene_build.", KeptLightmapScene },
		{ "/pipeline_max_export_shape", "anim_build.", KeptShapeAnimations }, { "/pipeline_max_export_common", "biped_rig.", KeptSkeleton }
	};
	const std::map<std::string, double> ids = numberDefines(NEL_SCENE_PROPS_EXPORT_IDS);
#define NL_ROW(x) { #x, x }
	// the rows these sources name by their names
	const struct
	{
		const char *Name;
		TNodeProp Prop;
	} named[] = { NL_ROW(DontExport), NL_ROW(Collision), NL_ROW(CollisionExterior), NL_ROW(CharacterLod), NL_ROW(Vegetable),
		NL_ROW(LmcAmbientAlways), NL_ROW(LmcDiffuseAlways), NL_ROW(LodCoarseMesh) };
#undef NL_ROW
	uint checked = 0;
	for (size_t p = 0; p < sizeof(processes) / sizeof(processes[0]); ++p)
	{
		std::set<std::string> defines, names;
		uint sources = 0;
		std::error_code ec;
		const std::string folder = std::string(NEL_SCENE_PROPS_TOOLS_DIR) + processes[p].Path;
		std::vector<std::string> files;
		for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
		{
			const std::string name = it->path().filename().generic_string();
			const std::string ext = it->path().extension().generic_string();
			if ((ext != ".cpp" && ext != ".h") || (processes[p].Prefix && name.compare(0, strlen(processes[p].Prefix), processes[p].Prefix) != 0))
				continue;
			files.push_back(it->path().generic_string());
		}
		// An exporter builds with sources of other folders too (the vegetable and character LOD exporters with the
		// mesh build of the shape library): what its CMakeLists.txt names of them, "../<folder>/<file>", is read with
		// its own. (Not for a process that is a part of a folder: that one is named by its files above.)
		if (!processes[p].Prefix)
		{
			const std::string cmake = textOf(folder + "/CMakeLists.txt");
			ASSERT_FALSE(cmake.empty()) << folder << "/CMakeLists.txt";
			for (size_t at = cmake.find("../"); at != std::string::npos; at = cmake.find("../", at + 3))
			{
				size_t last = at + 3;
				while (last < cmake.size() && (isalnum((unsigned char)cmake[last]) || cmake[last] == '_' || cmake[last] == '/' || cmake[last] == '.'))
					++last;
				const std::string rel = cmake.substr(at, last - at);
				const bool source = rel.size() > 4 && (rel.compare(rel.size() - 4, 4, ".cpp") == 0 || rel.compare(rel.size() - 2, 2, ".h") == 0);
				if (source && rel.find("..", 3) == std::string::npos)
					files.push_back(folder + "/" + rel);
			}
		}
		for (size_t f = 0; f < files.size(); ++f)
		{
			const std::string text = textOf(files[f]);
			ASSERT_FALSE(text.empty()) << files[f];
			wordsAfter(text, "NEL3D_APPDATA_", defines);
			wordsAfter(text, "NLSCENEPROPS::", names);
			++sources;
		}
		ASSERT_GT(sources, 0u) << processes[p].Path << " has no sources: the test checks nothing of it";
		for (std::set<std::string>::const_iterator it = defines.begin(); it != defines.end(); ++it)
		{
			std::map<std::string, double>::const_iterator id = ids.find("NEL3D_APPDATA_" + *it);
			if (id == ids.end())
				continue;
			for (int r = 0; r < (int)NodePropCount; ++r)
			{
				const SNodePropDesc &d = nodePropDesc((TNodeProp)r);
				// (the names of a LOD list are the entries after its count)
				const bool ofTheEntry = d.MaxSubId == (uint32)id->second || (r == (int)LodNames && *it == "LOD_NAME");
				if (!ofTheEntry)
					continue;
				EXPECT_TRUE((nodePropKeptOutputs((TNodeProp)r) & processes[p].Kind) != 0)
				    << "the sources of " << processes[p].Path << " name the entry NEL3D_APPDATA_" << *it << " of the row " << d.Key
				    << ", and the row has not their output in its mask";
				++checked;
			}
		}
		for (std::set<std::string>::const_iterator it = names.begin(); it != names.end(); ++it)
		{
			// (the types, functions and other enumerations of the table are no rows: a function starts with a small
			// letter)
			static const char *const others[] = { "TNodeProp", "NodePropCount", "CPropValue", "INodePropSource", "SNodePropDesc",
				"SNodeNameReference", "TKeptOutput", "TRollout", "TPropType" };
			bool other = it->empty() || islower((unsigned char)(*it)[0]) || it->compare(0, 4, "Prop") == 0 || it->compare(0, 7, "Rollout") == 0
			    || it->compare(0, 4, "Kept") == 0 || (it->compare(0, 3, "Max") == 0 && it->size() > 3 && isupper((unsigned char)(*it)[3]));
			for (size_t o = 0; o < sizeof(others) / sizeof(others[0]); ++o)
				other = other || *it == others[o];
			// (what nodeShapeSwitch answers is no row either: the sources of the shape library ask it)
			static const char *const switches[] = { "TNodeShapeSwitch", "NodeGivesShape", "NodeFlaggedOff", "NodeCollisionMesh",
				"NodeCollisionMeshExterior", "NodeAccelerator" };
			for (size_t o = 0; o < sizeof(switches) / sizeof(switches[0]); ++o)
				other = other || *it == switches[o];
			if (other)
				continue;
			bool known = false;
			for (size_t n = 0; n < sizeof(named) / sizeof(named[0]); ++n)
			{
				if (*it != named[n].Name)
					continue;
				known = true;
				EXPECT_TRUE((nodePropKeptOutputs(named[n].Prop) & processes[p].Kind) != 0)
				    << "the sources of " << processes[p].Path << " name the row " << *it << ", and the row has not their output in its mask";
				++checked;
			}
			EXPECT_TRUE(known) << "the sources of " << processes[p].Path << " name NLSCENEPROPS::" << *it << ": add it to the rows of this test";
		}
	}
	EXPECT_GT(checked, 40u);
	std::cout << checked << " rows held against the sources of the processes" << std::endl;
}

TEST(NelSceneProps, APropertyThatNamesANodeIsFoundWithTheNodesOfThatName)
{
	// tree: a LOD list of three names (one node, no node, two nodes of any case); leaf: a pivot of a radial normal
	// group that two nodes have; bone: its scale from the node of its name with the extension; other: nothing
	const char *const sceneNames[] = { "tree", "tree_lod1", "Dup", "dup", "leaf", "Bip01 Head", "Bip01 HeadScale", "other" };
	std::vector<std::string> names(sceneNames, sceneNames + sizeof(sceneNames) / sizeof(sceneNames[0]));
	std::vector<CTestSource> sources(names.size());
	std::vector<std::string> lods;
	lods.push_back("tree_lod1");
	lods.push_back("tree_lod2");
	lods.push_back("DUP");
	sources[0].Values[LodNames] = CPropValue::fromStringList(lods);
	sources[4].Values[RadialNormal29] = CPropValue::fromString("dup");
	sources[5].Values[BoneScale] = CPropValue::fromBool(true);
	sources[5].Values[BoneScaleNameExt] = CPropValue::fromString("Scale");
	// (an extension without the switch names nothing)
	sources[7].Values[BoneScaleNameExt] = CPropValue::fromString("Scale");
	std::vector<const INodePropSource *> props;
	for (size_t i = 0; i < sources.size(); ++i)
		props.push_back(&sources[i]);
	props[1] = NULL;
	std::vector<SNodeNameReference> refs;
	nodeNameReferences(names, props, refs);
	ASSERT_EQ(refs.size(), 5u);
	EXPECT_EQ(refs[0].Node, 0u);
	EXPECT_EQ(refs[0].Prop, LodNames);
	EXPECT_EQ(refs[0].Name, "tree_lod1");
	ASSERT_EQ(refs[0].Named.size(), 1u);
	EXPECT_EQ(refs[0].Named[0], 1u);
	EXPECT_EQ(refs[1].Name, "tree_lod2");
	EXPECT_TRUE(refs[1].Named.empty());
	EXPECT_EQ(refs[2].Name, "DUP");
	ASSERT_EQ(refs[2].Named.size(), 2u);
	EXPECT_EQ(refs[2].Named[0], 2u);
	EXPECT_EQ(refs[2].Named[1], 3u);
	EXPECT_EQ(refs[3].Node, 4u);
	EXPECT_EQ(refs[3].Prop, RadialNormal29);
	EXPECT_EQ(refs[3].Named.size(), 2u);
	EXPECT_EQ(refs[4].Node, 5u);
	EXPECT_EQ(refs[4].Prop, BoneScaleNameExt);
	EXPECT_EQ(refs[4].Name, "Bip01 HeadScale");
	ASSERT_EQ(refs[4].Named.size(), 1u);
	EXPECT_EQ(refs[4].Named[0], 6u);
	// the message of a name several nodes have: the node, the property, the name, and each node of the name with
	// what tells it from the others
	std::vector<std::string> where(names.size());
	where[2] = "at the top of the scene";
	where[3] = "under 'tree'";
	EXPECT_EQ(ambiguousNodeReferenceText(names, where, refs[2]),
	    "ASSET ERROR: the node 'tree' names the node 'DUP' (LOD: LOD meshes (from near to far), lod.names), and 2 nodes of the scene have that "
	    "name ('Dup' at the top of the scene; 'dup' under 'tree'). Which of them is meant is in nothing the file stores, and no export follows "
	    "the reference: give each of these nodes a name of its own");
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
