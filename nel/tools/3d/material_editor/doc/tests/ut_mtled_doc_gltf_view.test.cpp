/**
 * \file ut_mtled_doc_gltf_view.test.cpp
 * \brief A scene of the graphics folder (NEL_GRAPHICS_DIR; skipped without it) opened as its .max file and as the glTF the
 * .max converter of this build makes of it, as Save As glTF makes it: what the two documents give the window and the view
 * (doc_compare.h).
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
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

#include <algorithm>
#include <cstring>
#include <iostream>
#include <set>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/path.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/scene_export.h"
#include "doc/session.h"

#include "doc_compare.h"
#include "doc_test_util.h"

#if defined(NL_MTLED_WITH_MAX) && defined(NL_MTLED_WITH_ASSIMP)

using namespace NLMTLDOC;
using namespace MTLEDTEST;

namespace {

class CUTMtledDocGltfView : public testing::Test
{
protected:
	CUTMtledDocGltfView()
	    : m_Scratch("doc_gltf_view")
	{
	}

	void SetUp() override
	{
		m_Graphics = graphicsDir();
		if (m_Graphics.empty())
			GTEST_SKIP() << "NEL_GRAPHICS_DIR is not set";
		m_Root = NLPIPELINE::CAssetPaths::findProjectRoot(m_Graphics);
	}

	bool init(CSession &session)
	{
		session.setProbing(false);
		QString error;
		const bool ok = session.useProject(QString::fromStdString(m_Root), QString::fromStdString(m_Graphics), &error);
		EXPECT_TRUE(ok) << error.toStdString();
		return ok;
	}

	CDocument *open(CSession &session, const std::string &path)
	{
		CDocument *doc = session.open(QString::fromStdString(path), OpenBlocking);
		EXPECT_TRUE(doc && doc->isLoaded()) << path << ": " << (doc ? doc->lastMessage().toStdString() : std::string());
		return doc && doc->isLoaded() ? doc : nullptr;
	}

	/// The glTF the converter of this build makes of the file of a document, with the arguments Save As glTF gives it
	/// (gltfConverterSteps); empty, with the output of the converter, when it fails
	std::string convert(const CDocument &max, std::string &said)
	{
		SExportContent content;
		QString error;
		EXPECT_TRUE(exportContentOf(max, content, error)) << error.toStdString();
		QString converter;
		EXPECT_TRUE(findExportTool("pipeline_max_export_gltf", converter, error)) << error.toStdString();
		const std::vector<SToolStep> steps = gltfConverterSteps(content);
		if (steps.size() != 1)
			return std::string();
		const std::string stem = NLMISC::toLowerAscii(NLMISC::CFile::getFilenameWithoutExtension(toUtf8(max.path())));
		const std::string out = m_Scratch.mkdir(stem);
		QStringList args;
		for (const QString &a : steps[0].Arguments)
			args << (a == "{source}" ? max.path() : (a.startsWith("{stage:") ? QString::fromStdString(out) : a));
		QString output;
		const int code = runProgram(converter, args, &output, 900000);
		said = output.toStdString();
		const std::string gltf = out + stem + ".gltf";
		if (code != 0 || !NLMISC::CFile::fileExists(gltf))
			return std::string();
		return gltf;
	}

	/// The differences between the .max file of the graphics folder and its glTF, each opened in a session of the project
	bool compareScene(const std::string &rel, std::vector<SDocDifference> &differences, TDocFacts *maxFacts = nullptr, TDocFacts *gltfFacts = nullptr)
	{
		CSession session;
		if (!init(session))
			return false;
		CDocument *max = open(session, m_Graphics + rel);
		if (!max)
			return false;
		std::string said;
		const std::string gltf = convert(*max, said);
		EXPECT_FALSE(gltf.empty()) << rel << ": the converter failed:\n"
		                           << said;
		if (gltf.empty())
			return false;
		CDocument *converted = open(session, gltf);
		if (!converted)
			return false;
		const TDocFacts a = documentFacts(*max);
		const TDocFacts b = documentFacts(*converted);
		differences = compareFacts(a, b);
		if (maxFacts)
			*maxFacts = a;
		if (gltfFacts)
			*gltfFacts = b;
		session.close(converted);
		session.close(max);
		return true;
	}

	CScratchDir m_Scratch;
	std::string m_Graphics;
	std::string m_Root;
};

/// A scene of each kind, and the aspects of its two documents that still differ (doc_compare.h: the facts of these aspects are
/// printed, those of every other aspect are the same)
struct SScene
{
	const char *File;
	const char *Kind;
	std::vector<std::string> Open;
};

const std::vector<SScene> &scenes()
{
	using namespace DocAspect;
	static const std::vector<SScene> s_Scenes = {
		{ "stuff/jungle/decors/vegetations/fo_s2_spiketree.max", "a multi-LOD plant",
		    { Marker, Node, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams } },
		{ "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max", "a multi-LOD plant",
		    { Marker, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams } },
		{ "stuff/fyros/agents/actors/male/fy_hom_armor01.max", "a skinned character piece with its skeleton",
		    { Light, Marker, NodeAssign, NodeExport, NodeHelpers, NodeMaterials, NodeText, Scene, Shape, ShapeGeometry, ShapeMaterial, ShapePlace,
		        MaterialParams } },
		{ "stuff/fyros/decors/constructions/fy_cn_sheriff.max", "a building with lights, lightmaps, portals and clusters",
		    { Light, Marker, Node, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams } },
		{ "stuff/generique/decors/constructions/gen_bt_atelier.max", "a building with lights and lightmaps",
		    { Light, Marker, Node, NodeAssign, NodeExport, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams } },
		{ "stuff/fyros/decors/constructions/fy_cn_hall_reunion_vitrine/fy_hall_reunion.max", "a building with particle systems and flares",
		    { Light, Marker, Node, NodeAssign, NodeExport, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, ShapePlace, MaterialParams } },
		{ "landscape/water/meshes/desert/waterfyrosoasis.max", "water over zones", { NodeAssign, NodeExport, NodeMaterials, NodeText, Scene, Zone } },
		{ "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max", "a ligo brick with a waterfall and particle systems",
		    { Ligo, Marker, Node, NodeAssign, NodeExport, NodeHelpers, NodeLod, NodeMaterials, NodeProps, NodeShapes, NodeText, Scene, ShapeAnimation,
		        ShapeMaterial, Zone, MaterialParams } },
		{ "landscape/ligo/jungle/max/zonematerial-jungle-1.max", "a ligo brick",
		    { Ligo, Node, NodeAssign, NodeExport, NodeHelpers, NodeLod, NodeMaterials, NodeProps, NodeShapes, NodeText, Scene, Zone } },
		{ "sfx/3dsmax_projects/aura_divinity_growth.max", "an animated material", { Scene, ShapeAnimation, ShapeMaterial, MaterialParams } },
	};
	return s_Scenes;
}

/// The aspects the differences are of
std::set<std::string> aspectsOf(const std::vector<SDocDifference> &differences)
{
	std::set<std::string> out;
	for (const SDocDifference &d : differences)
		out.insert(d.Aspect);
	return out;
}

} // namespace

// The shapes of a plant whose node with a LOD list and its LOD node are one multi-LOD shape: the glTF gives the same shape, with the
// same levels (the same nodes, distances, coarse meshes), the same geometry, the same materials bound to its slots, at the same place;
// its nodes are what they are in the .max file to the export (a LOD of the node with the list, its words on the Export line, the mark
// of a level, the shape they are a part of)
TEST_F(CUTMtledDocGltfView, AMultiLodPlantIsOneShapeWithTheLevelsOfItsMaxFile)
{
	using namespace DocAspect;
	for (const char *file : { "stuff/jungle/decors/vegetations/fo_s2_spiketree.max", "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max" })
	{
		SCOPED_TRACE(file);
		std::vector<SDocDifference> differences;
		TDocFacts max;
		ASSERT_TRUE(compareScene(file, differences, &max));
		// (the plant has a multi-LOD shape of two levels)
		uint levels = 0;
		for (const std::pair<const std::string, std::string> &fact : max)
			levels += fact.first.compare(0, strlen(ShapeLevels) + 1, std::string(ShapeLevels) + " ") == 0 && fact.second != "-" ? 1 : 0;
		EXPECT_EQ(1u, levels);
		const std::vector<SDocDifference> shapes = differencesOf(differences, { Shape, ShapeLevels, ShapeGeometry, ShapeMaterials, ShapePlace, NodeLod, NodeShapes, NodeExport });
		EXPECT_TRUE(shapes.empty()) << differencesText(shapes);
		// the words and the mark of a node of a shape
		for (const SDocDifference &d : differencesOf(differences, { NodeText, NodeHelpers }))
		{
			const TDocFacts::const_iterator shapesOf = max.find(std::string(NodeShapes) + " " + d.Subject);
			const bool ofAShape = shapesOf != max.end() && shapesOf->second != "-";
			EXPECT_FALSE(ofAShape) << differencesText(std::vector<SDocDifference>(1, d));
		}
	}
}

// A scene of each kind opened both ways: the aspects of its documents the work on the view of a glTF has made alike are the same, and
// what still differs (the aspects of SScene::Open) is printed, for the table of what is left
TEST_F(CUTMtledDocGltfView, EachKindOfSceneDiffersOnlyInTheAspectsLeft)
{
	uint compared = 0;
	for (const SScene &scene : scenes())
	{
		SCOPED_TRACE(scene.File);
		std::vector<SDocDifference> differences;
		if (!compareScene(scene.File, differences))
			continue;
		++compared;
		const std::set<std::string> differing = aspectsOf(differences);
		for (const std::string &aspect : differing)
			EXPECT_TRUE(std::find(scene.Open.begin(), scene.Open.end(), aspect) != scene.Open.end())
			    << aspect << " differs, and is no aspect left to this scene:\n"
			    << differencesText(differencesOf(differences, std::vector<std::string>(1, aspect)));
		// (an aspect made alike leaves the list, so that it is held the same from then on)
		for (const std::string &aspect : scene.Open)
			EXPECT_TRUE(differing.count(aspect) != 0) << aspect << " is the same in both documents now: it is no aspect left to this scene";
		std::cout << "[ INFO     ] " << scene.File << " (" << scene.Kind << "): " << differences.size() << " facts differ\n"
		          << differencesText(differences, 400) << std::endl;
	}
	EXPECT_EQ(scenes().size(), compared);
}

#endif
