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
#include <cfloat>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <set>

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/misc/path.h>
#include <nel/3d/animation.h>
#include <nel/3d/register_3d.h>
#include <nel/3d/texture_file.h>
#include <nel/3d/track.h>
#include <nel/pipeline/asset_paths.h>

#include "doc/document.h"
#include "doc/export_tools.h"
#include "doc/particle_system.h"
#include "doc/scene_export.h"
#include "doc/session.h"

#include "doc_compare.h"
#include "doc_test_util.h"

#include "../../../nel_gltf/hex_blob.h"
#include "../../../nel_gltf/json_value.h"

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

/// A scene of each kind, the aspects of its two documents that still differ (doc_compare.h: the facts of these aspects are
/// printed, those of every other aspect are the same), and the aspects such a scene has, which each document must say something
/// of (so that two documents that say nothing of an aspect do not compare equal)
struct SScene
{
	const char *File;
	const char *Kind;
	std::vector<std::string> Open;
	std::vector<std::string> Present;
};

const std::vector<SScene> &scenes()
{
	using namespace DocAspect;
	static const std::vector<SScene> s_Scenes = {
		{ "stuff/jungle/decors/vegetations/fo_s2_spiketree.max", "a multi-LOD plant",
		    { Marker, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams },
		    { Node, NodeText, Shape, ShapeLevels, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace } },
		{ "stuff/fyros/decors/vegetations/fy_s2_papaleaf_a.max", "a multi-LOD plant",
		    { Marker, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams },
		    { Node, NodeText, Shape, ShapeLevels, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace } },
		{ "stuff/fyros/agents/actors/male/fy_hom_armor01.max", "a skinned character piece with its skeleton",
		    { Light, Marker, NodeAssign, NodeExport, NodeHelpers, NodeMaterials, NodeText, Scene, Shape, ShapeGeometry, ShapeMaterial, ShapePlace,
		        MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace } },
		{ "stuff/fyros/decors/constructions/fy_cn_sheriff.max", "a building with lights, lightmaps, portals and clusters",
		    { Light, Marker, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace, Light } },
		{ "stuff/generique/decors/constructions/gen_bt_atelier.max", "a building with lights, lightmaps and a particle system",
		    { Light, Marker, NodeAssign, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace, Light, Particles } },
		{ "stuff/fyros/decors/constructions/fy_cn_hall_reunion_vitrine/fy_hall_reunion.max", "a building with particle systems and flares",
		    { Light, Marker, Node, NodeAssign, NodeExport, NodeHelpers, NodeMaterials, NodeText, Scene, ShapeMaterial, ShapePlace, MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace, Light, Particles } },
		// (the water of a glTF is held by the parameters of its node, nel_water_*, which its export builds it of: its document builds
		// it of no material, where that of the .max file builds it of the NeL Material of the water, shape.water_material; what the
		// view draws of it, shape.water, is the same)
		{ "landscape/water/meshes/desert/waterfyrosoasis.max", "water over zones",
		    { NodeAssign, NodeExport, NodeMaterials, NodeText, Scene, ShapeWaterMaterial, Zone },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeWater, ShapePlace, Zone } },
		{ "landscape/ligo/jungle/max/zonematerial-jungle-2_waterfall.max", "a ligo brick with a waterfall and particle systems",
		    { Ligo, Marker, Node, NodeAssign, NodeExport, NodeHelpers, NodeLod, NodeMaterials, NodeProps, NodeShapes, NodeText, Scene, ShapeMaterial,
		        ShapeWaterMaterial, Zone, MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapeWater, ShapePlace, Zone, Ligo, Particles } },
		{ "landscape/ligo/jungle/max/zonematerial-jungle-1.max", "a ligo brick",
		    { Ligo, Node, NodeAssign, NodeExport, NodeHelpers, NodeLod, NodeMaterials, NodeProps, NodeShapes, NodeText, Scene, Zone },
		    { Node, NodeText, Zone, Ligo } },
		{ "sfx/3dsmax_projects/aura_divinity_growth.max", "an animated material", { Scene, ShapeMaterial, MaterialParams },
		    { Node, NodeText, Shape, ShapeGeometry, ShapeMaterials, ShapeMaterial, MaterialParams, ShapePlace, ShapeAnimation } },
	};
	return s_Scenes;
}

/// Whether the facts say something of an aspect: a fact of it whose value is not "-" nor "(none)"
bool says(const TDocFacts &facts, const std::string &aspect)
{
	const std::string prefix = aspect + " ";
	for (TDocFacts::const_iterator it = facts.lower_bound(prefix); it != facts.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
		if (!it->second.empty() && it->second != "-" && it->second != "(none)")
			return true;
	return false;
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
		TDocFacts maxFacts, gltfFacts;
		if (!compareScene(scene.File, differences, &maxFacts, &gltfFacts))
			continue;
		++compared;
		// (what such a scene has, the document of the .max file says, and so does that of the glTF where the aspect is held the same;
		// an aspect left may be one the glTF's document does not say)
		for (const std::string &aspect : scene.Present)
		{
			EXPECT_TRUE(says(maxFacts, aspect)) << aspect << ": the document of the .max file says nothing of it";
			if (std::find(scene.Open.begin(), scene.Open.end(), aspect) == scene.Open.end())
				EXPECT_TRUE(says(gltfFacts, aspect)) << aspect << ": the document of the glTF says nothing of it";
		}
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

// The particle system of a table, whose file changes on disk while the .max file and the glTF the converter makes of it are open, in
// a project whose workspace lists two particle folders: at the load and after each reading of the file, the glTF's document holds
// the system as the .max file's does (the file as it was when read among it, which the watch of the view starts from), and its node
// and the load say it the same way (particleSystemState): no particle folder has
// the file, which appears with a system that does not load, then whole, broken again (the system read last stays drawn), gone while
// another file of its name is in the other particle folder (that one is read), and gone
TEST_F(CUTMtledDocGltfView, TheParticleSystemOfAConvertedFileFollowsItsFileAsThatOfItsMaxFile)
{
	using namespace DocAspect;
	CScratchProject project("doc_gltf_view_ps");
	{
		const QString workspace = QString::fromStdString(project.root()) + "/leveldesign/workspace/common/sfx/directories.py";
		QDir().mkpath(QFileInfo(workspace).absolutePath());
		QFile file(workspace);
		ASSERT_TRUE(file.open(QIODevice::WriteOnly));
		file.write("PsSourceDirectories = [ ]\nPsSourceDirectories += [ \"sfx/aaa\" ]\nPsSourceDirectories += [ \"sfx/bbb\" ]\n");
	}
	const QString graphics = QString::fromStdString(project.graphics());
	QDir().mkpath(graphics + "/sfx/aaa");
	QDir().mkpath(graphics + "/sfx/bbb");
	const std::string table = project.write("stuff/table.max", fileText(m_Graphics + "stuff/fyros/decors/constructions/fy_acc_table_b.max"));
	const std::string candle = fileText(m_Graphics + "sfx/buildings/fy_candle_flame.ps");
	ASSERT_FALSE(candle.empty());
	CSession session;
	ASSERT_TRUE(project.initSession(session));
	CDocument *max = open(session, table);
	ASSERT_TRUE(max);
	std::string said;
	const std::string converted = convert(*max, said);
	ASSERT_FALSE(converted.empty()) << said;
	CDocument *gltf = open(session, converted);
	ASSERT_TRUE(gltf);
	ASSERT_EQ(1u, max->particleSystems().size());
	ASSERT_EQ(1u, gltf->particleSystems().size());
	const std::string name = NLMISC::CFile::getFilename(NLMISC::CPath::standardizePath(gltf->particleSystems()[0].Authored, false));
	const QString ps = graphics + "/sfx/aaa/" + QString::fromStdString(name);
	const QString other = graphics + "/sfx/bbb/" + QString::fromStdString(name);

	// what the two documents say of the system: its facts, the words and the marks of its node, the messages of the load; and the file
	// as it was when each read it, which the watch of the view starts from
	const auto same = [&]() {
		const std::string node = toUtf8(max->sceneNode((TSceneNodeId)max->particleSystems()[0].SceneNode)->Name);
		std::vector<SDocDifference> differences;
		for (const SDocDifference &d : compareFacts(documentFacts(*max), documentFacts(*gltf)))
			if (d.Aspect == Particles || d.Aspect == ParticleMessages || ((d.Aspect == NodeText || d.Aspect == NodeHelpers) && d.Subject == node))
				differences.push_back(d);
		EXPECT_TRUE(differences.empty()) << differencesText(differences);
		EXPECT_TRUE(max->particleSystems()[0].Found.Read == gltf->particleSystems()[0].Found.Read) << "the stamps the watch starts from";
	};
	const auto node = [&]() { return gltf->sceneNode((TSceneNodeId)gltf->particleSystems()[0].SceneNode); };
	const auto messages = [&]() {
		QStringList lines;
		for (const SProblem &message : gltf->messages())
			if (message.Text.contains("particle system"))
				lines << message.Text;
		return lines;
	};
	// a file of the folders read again by both documents, as the watch of the view gives it to them
	const auto reread = [&](const QString &file) {
		std::vector<SParticleFileNote> maxNotes, gltfNotes;
		const bool maxRead = max->rereadParticleSystems(QStringList() << file, maxNotes);
		const bool gltfRead = gltf->rereadParticleSystems(QStringList() << file, gltfNotes);
		EXPECT_EQ(maxRead, gltfRead);
		EXPECT_EQ(maxNotes, gltfNotes);
		return gltfRead;
	};
	ASSERT_TRUE(node());

	// no particle folder has the file
	EXPECT_TRUE(gltf->particleSystems()[0].Found.File.isEmpty());
	EXPECT_NE(0u, node()->HelperProblems & SceneHelperParticles);
	EXPECT_TRUE(node()->ExportText.contains("that file is in none of the 2 folders of PsSourceDirectories")) << toUtf8(node()->ExportText);
	EXPECT_EQ(1, messages().size()) << toUtf8(messages().join("\n"));
	same();

	// it appears, its system does not load
	ASSERT_FALSE(writeParticleFile(ps, 2, new NL3D::CTextureFile("r26.tga")).isEmpty());
	EXPECT_TRUE(reread(ps));
	EXPECT_TRUE(gltf->particleSystems()[0].SystemError.contains("zones that collide")) << toUtf8(gltf->particleSystems()[0].SystemError);
	EXPECT_FALSE(particleSystemState(gltf->particleSystems()[0]).Drawn);
	EXPECT_NE(0u, node()->HelperProblems & SceneHelperParticles);
	EXPECT_TRUE(node()->ExportText.contains("whose system does not load (")) << toUtf8(node()->ExportText);
	EXPECT_EQ(1, messages().size()) << toUtf8(messages().join("\n"));
	same();

	// whole: drawn, nothing said
	project.write("sfx/aaa/" + name, candle);
	EXPECT_TRUE(reread(ps));
	EXPECT_TRUE(particleSystemState(gltf->particleSystems()[0]).Drawn);
	EXPECT_EQ(0u, node()->HelperProblems & SceneHelperParticles);
	EXPECT_TRUE(node()->ExportText.contains("the view shows")) << toUtf8(node()->ExportText);
	EXPECT_TRUE(messages().isEmpty()) << toUtf8(messages().join("\n"));
	same();

	// broken: the system read last stays drawn, and what the file is now is said
	project.write("sfx/aaa/" + name, candle.substr(0, candle.size() / 3));
	EXPECT_FALSE(reread(ps));
	EXPECT_FALSE(gltf->particleSystems()[0].Stale.isEmpty());
	EXPECT_TRUE(particleSystemState(gltf->particleSystems()[0]).Drawn);
	EXPECT_EQ(0u, node()->HelperProblems & SceneHelperParticles);
	EXPECT_TRUE(node()->ExportText.contains("the view keeps the particle system it read last")) << toUtf8(node()->ExportText);
	EXPECT_EQ(1, messages().size()) << toUtf8(messages().join("\n"));
	same();

	// gone, while the other particle folder has a file of its name: that one is read
	project.write("sfx/bbb/" + name, candle);
	ASSERT_TRUE(QFile::remove(ps));
	EXPECT_TRUE(reread(ps));
	EXPECT_EQ(QDir::cleanPath(other).toLower(), gltf->particleSystems()[0].Found.File.toLower());
	EXPECT_TRUE(gltf->particleSystems()[0].Stale.isEmpty()) << toUtf8(gltf->particleSystems()[0].Stale);
	EXPECT_TRUE(messages().isEmpty()) << toUtf8(messages().join("\n"));
	same();

	// gone: the system read last stays, and the node says the file is no longer on disk
	ASSERT_TRUE(QFile::remove(other));
	EXPECT_FALSE(reread(other));
	EXPECT_TRUE(node()->ExportText.contains("which is no longer on disk")) << toUtf8(node()->ExportText);
	EXPECT_EQ(1, messages().size()) << toUtf8(messages().join("\n"));
	same();
	session.close(gltf);
	session.close(max);
}

namespace {

/// The bytes of an animation as CAnimation::serial writes them, with the ids of the names and the objects of the tracks as given
std::vector<uint8> animationBytes(const std::map<std::string, uint32> &ids, std::vector<NLMISC::IStreamable *> objects)
{
	NLMISC::CMemStream f(false);
	f.serialCheck(NELID("_LEN"));
	f.serialCheck(NELID("MINA"));
	f.serialVersion(2);
	std::string name("damaged");
	f.serial(name);
	std::map<std::string, uint32> map(ids);
	f.serialCont(map);
	f.serialContPolyPtr(objects);
	float minEnd = -FLT_MAX;
	f.serial(minEnd);
	std::vector<std::string> shapes;
	f.serialCont(shapes);
	return std::vector<uint8>(f.buffer(), f.buffer() + f.length());
}

} // namespace

// The default animation of a shape that a glTF of the converter holds (nel_shape_anims, here the animated material of an aura), its
// bytes damaged in the file: cut in half, followed by more bytes, an animation whose name of a track has the number of no track, one
// whose track holds no object, one whose track of the place of the node gives a number. The load says that the animation of the
// shape does not load, naming the file and the shape, with why, and the view plays none on the shape; the shapes and the file are
// shown as they are. The file as the converter wrote it plays its animation.
TEST_F(CUTMtledDocGltfView, ADefaultAnimationThatDoesNotLoadIsSaidAndNotPlayed)
{
	NL3D::registerSerial3d();
	CSession session;
	ASSERT_TRUE(init(session));
	CDocument *max = open(session, m_Graphics + "sfx/3dsmax_projects/aura_divinity_growth.max");
	ASSERT_TRUE(max);
	std::string said;
	const std::string converted = convert(*max, said);
	ASSERT_FALSE(converted.empty()) << said;
	session.close(max);
	const std::string text = fileText(converted);
	std::string name, data;
	{
		NLGLTF::CJsonValue root;
		std::string err;
		ASSERT_TRUE(root.parse(text, &err)) << err;
		const NLGLTF::CJsonValue *asset = root.get("asset");
		const NLGLTF::CJsonValue *extras = asset ? asset->get("extras") : nullptr;
		const NLGLTF::CJsonValue *anims = extras ? extras->get("nel_shape_anims") : nullptr;
		ASSERT_TRUE(anims && anims->isArray() && anims->size() == 1u) << "the file holds one default animation";
		name = anims->at(0)->getString("name", std::string());
		data = anims->at(0)->getString("data", std::string());
	}
	ASSERT_FALSE(data.empty());
	ASSERT_NE(text.find(data), std::string::npos);
	std::vector<uint8> bytes;
	ASSERT_TRUE(NLGLTF::hexToBytes(data, bytes));
	const auto shapeOf = [&name](const CDocument &doc) -> const SDocShape * {
		for (const SDocShape &shape : doc.shapes())
			if (toUtf8(shape.Name) == name)
				return &shape;
		return nullptr;
	};
	const std::string file = NLMISC::CFile::getFilename(converted);
	const std::string message = "The default animation of '" + name + "' that '" + file + "' holds (nel_shape_anims) does not load (";
	const auto saidOf = [&message](const CDocument &doc) {
		std::string lines;
		for (const SProblem &problem : doc.messages())
			if (toUtf8(problem.Text).find(message) == 0)
				lines += toUtf8(problem.Text) + " " + toUtf8(problem.Remedy) + "\n";
		return lines;
	};
	{
		CDocument *whole = open(session, converted);
		ASSERT_TRUE(whole);
		const SDocShape *shape = shapeOf(*whole);
		ASSERT_TRUE(shape) << name;
		EXPECT_TRUE(shape->HasAnimation);
		std::unique_ptr<NL3D::CAnimation> played(whole->buildDefaultAnimation((int)(shape - &whole->shapes()[0])));
		EXPECT_TRUE(played) << "the animation the converter wrote plays";
		EXPECT_TRUE(saidOf(*whole).empty()) << saidOf(*whole);
		session.close(whole);
	}

	NL3D::CTrackDefaultVector *pos = new NL3D::CTrackDefaultVector();
	std::vector<uint8> cut(bytes.begin(), bytes.begin() + bytes.size() / 2), more(bytes);
	more.insert(more.end(), 4, 0);
	std::vector<uint8> numbered;
	{
		NL3D::CAnimation animation;
		animation.addTrack("pos", new NL3D::CTrackDefaultFloat());
		NLMISC::CMemStream f(false);
		animation.serial(f);
		numbered.assign(f.buffer(), f.buffer() + f.length());
	}
	const struct
	{
		const char *Case;
		std::vector<uint8> Bytes;
		const char *Why;
	} cases[] = {
		{ "cut", cut, "" },
		{ "followed", more, "4 bytes follow the animation" },
		{ "no such track", animationBytes({ { "pos", 3 } }, { pos }), "the track 'pos' is number 3 of 1 tracks" },
		{ "no object", animationBytes({ { "pos", 0 } }, { nullptr }), "track 0 holds no object" },
		{ "another type", numbered, "its track 'pos' gives a value of another type than the channel of its name" },
	};
	delete pos;
	for (const auto &c : cases)
	{
		SCOPED_TRACE(c.Case);
		// the file with the bytes of the case in place of those of the animation, beside the buffers of the file
		const std::string folder = m_Scratch.mkdir(std::string("anim_") + c.Case);
		for (const std::string &other : { std::string(".bin") })
		{
			const std::string buffer = NLMISC::CFile::getPath(converted) + NLMISC::CFile::getFilenameWithoutExtension(converted) + other;
			if (NLMISC::CFile::fileExists(buffer))
				ASSERT_TRUE(NLMISC::CFile::copyFile(folder + NLMISC::CFile::getFilename(buffer), buffer));
		}
		std::string damaged = text;
		damaged.replace(damaged.find(data), data.size(), NLGLTF::bytesToHex(c.Bytes));
		const std::string path = folder + file;
		{
			QFile out(QString::fromStdString(path));
			ASSERT_TRUE(out.open(QIODevice::WriteOnly));
			out.write(damaged.c_str(), (qint64)damaged.size());
		}
		CDocument *doc = open(session, path);
		ASSERT_TRUE(doc);
		const std::string lines = saidOf(*doc);
		EXPECT_NE(lines.find(message), std::string::npos) << lines;
		EXPECT_NE(lines.find(c.Why), std::string::npos) << lines;
		EXPECT_NE(lines.find("Save the .max file as glTF again."), std::string::npos) << lines;
		const SDocShape *shape = shapeOf(*doc);
		ASSERT_TRUE(shape) << name;
		EXPECT_TRUE(shape->Shape) << "the shape is shown";
		EXPECT_FALSE(shape->HasAnimation);
		EXPECT_FALSE(std::unique_ptr<NL3D::CAnimation>(doc->buildDefaultAnimation((int)(shape - &doc->shapes()[0]))));
		session.close(doc);
	}
}

#endif
