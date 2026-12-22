/**
 * \file ut_mtled_doc_assimp.test.cpp
 * \brief Model files read through assimp, with their sidecar: loading without a sidecar, editing,
 * saving and loading again; the written sidecar read by the shape process's loader and by mesh_export
 * --materials; sidecars with built keys only; damaged sidecars; unnamed and duplicate names; a glTF
 * of the .max converter; files changed on disk; revert; shape rebuilds.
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

#include <QFile>
#include <QStringList>
#include <QUndoStack>

#include <gtest/gtest.h>

#include <nel/misc/common.h>
#include <nel/misc/file.h>
#include <nel/misc/mem_stream.h>
#include <nel/3d/material.h>
#include <nel/3d/mesh_base.h>
#include <nel/3d/shape.h>
#include <nel/3d/texture_file.h>
#include <nel/pipeline/project_config.h>
#include <nel/pipeline/tool_logger.h>

#include "doc/backend.h"
#include "doc/document.h"
#include "doc/session.h"
#include "doc/sidecar.h"

#include "../../../mesh_utils/material_sidecar.h"
#include "../../../mesh_utils/mesh_utils.h"
#include "../../../nel_gltf/json_value.h"
#include "../../../nel_material/material_logic.h"

#include "doc_test_util.h"

#include <cstring>

using namespace NLMTL;
using namespace NLMTLDOC;
using namespace MTLEDTEST;

#ifdef NL_MTLED_WITH_ASSIMP

namespace {

class CUTMtledDocAssimp : public testing::Test
{
protected:
	CUTMtledDocAssimp()
	    : m_Project("doc_assimp")
	{
	}

	void SetUp() override
	{
		m_Model = m_Project.write("props/model.obj", objText(false));
		m_Project.write("props/model.mtl", mtlText(false));
		m_Project.write("props/wood.png", "not really a png");
		m_Sidecar = sidecarPathOf(m_Model);
	}

	CDocument *open(CSession &session)
	{
		if (!session.initialised())
			EXPECT_TRUE(m_Project.initSession(session));
		CDocument *doc = session.open(QString::fromStdString(m_Model), OpenBlocking);
		EXPECT_TRUE(doc);
		if (doc)
			EXPECT_TRUE(doc->isLoaded()) << doc->lastMessage().toStdString();
		return doc;
	}

	static TNodeId named(const CDocument *doc, const char *name)
	{
		const std::vector<TNodeId> ids = doc->nodeIds();
		for (size_t i = 0; i < ids.size(); ++i)
			if (doc->node(ids[i])->name() == QString(name))
				return ids[i];
		return NoNode;
	}

	static std::string exportedMaterial(CDocument *doc, TNodeId id)
	{
		NL3D::CMaterial m;
		QString error;
		EXPECT_TRUE(doc->buildMaterial(id, TexturesAsExported, m, &error)) << error.toStdString();
		return materialBytes(m);
	}

	CScratchProject m_Project;
	std::string m_Model;
	std::string m_Sidecar;
};

const SDocShape *shapeNamed(const CDocument *doc, const char *name)
{
	for (size_t i = 0; i < doc->shapes().size(); ++i)
		if (doc->shapes()[i].Name == QString(name))
			return &doc->shapes()[i];
	return nullptr;
}

NLMISC::CSmartPtr<NL3D::IShape> readShape(const std::string &path)
{
	NLMISC::CIFile f;
	if (!f.open(path))
		return nullptr;
	NL3D::CShapeStream stream;
	stream.serial(f);
	return stream.getShapePointer();
}

/// The materials a mesh uses
size_t usedMaterials(const CDocument *doc)
{
	size_t used = 0;
	for (size_t i = 0; i < doc->topLevel().size(); ++i)
		if (!doc->shapesUsing(doc->topLevel()[i]).empty())
			++used;
	return used;
}

bool hasProblem(const std::vector<SProblem> &problems, const char *text)
{
	for (size_t i = 0; i < problems.size(); ++i)
		if (problems[i].Text.contains(text))
			return true;
	return false;
}

} // namespace

TEST_F(CUTMtledDocAssimp, LoadsWithoutASidecar)
{
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_EQ(DocumentAssimp, doc->kind());
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	EXPECT_EQ(QString::fromStdString(m_Sidecar), doc->sidecarPath());
	// Every material of the model, also the default one assimp adds and no mesh uses
	ASSERT_EQ(2u, usedMaterials(doc));
	const TNodeId wood = named(doc, "Wood");
	const TNodeId stone = named(doc, "Stone");
	ASSERT_NE(NoNode, wood);
	ASSERT_NE(NoNode, stone);
	EXPECT_EQ(BindingConverted, doc->node(wood)->binding());
	EXPECT_TRUE(doc->canEdit(wood));
	// Seeded from assimp's conversion: the diffuse colour and the texture
	const CMaterialParams &p = doc->node(wood)->params();
	EXPECT_EQ(CColorF(204.f / 255.f, 153.f / 255.f, 102.f / 255.f), p.cDiffuse);
	EXPECT_TRUE(p.Slots[0].Enabled);
	EXPECT_EQ(TexMapBitmap, p.Slots[0].Kind);
	EXPECT_EQ("wood.png", p.Slots[0].File);
	// The texture is beside the model
	for (size_t i = 0; i < doc->node(wood)->problems().size(); ++i)
		EXPECT_NE(SeverityError, doc->node(wood)->problems()[i].Severity) << doc->node(wood)->problems()[i].Text.toStdString();
	NL3D::CMaterial preview;
	ASSERT_TRUE(doc->buildMaterial(wood, TexturesForPreview, preview));
	NL3D::CTextureFile *tex = dynamic_cast<NL3D::CTextureFile *>(preview.getTexture(0));
	ASSERT_TRUE(tex);
	EXPECT_NE(std::string::npos, tex->getFileName().find("props/wood.png")) << tex->getFileName();
	// The shapes carry the materials the parameters build
	const SDocShape *box = shapeNamed(doc, "Box");
	ASSERT_TRUE(box && box->Shape);
	ASSERT_EQ(2u, box->Materials.size());
	EXPECT_EQ(wood, box->Materials[0]);
	EXPECT_EQ(stone, box->Materials[1]);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(box->Shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_EQ(exportedMaterial(doc, wood), materialBytes(mesh->getMaterial(0)));
	EXPECT_EQ(exportedMaterial(doc, stone), materialBytes(mesh->getMaterial(1)));
	std::vector<SMaterialPlace> places = doc->places(stone);
	EXPECT_EQ(2u, places.size());
	// Nothing was written
	EXPECT_FALSE(NLMISC::CFile::fileExists(m_Sidecar));
	EXPECT_FALSE(doc->isDirty());
	// Renaming and the structure do not apply to a model file
	QString error;
	EXPECT_FALSE(doc->rename(wood, "Oak", &error));
	EXPECT_TRUE(error.contains("bound to its sidecar entry by its name")) << error.toStdString();
	// the name of another material, or that name in another letter case, alike: the backend binds by name
	EXPECT_FALSE(doc->rename(wood, "Stone", &error));
	EXPECT_FALSE(doc->rename(wood, "stone", &error));
	EXPECT_TRUE(error.contains("bound to its sidecar entry by its name")) << error.toStdString();
	EXPECT_EQ(NoNode, doc->newMaterial("New", &error));
}

TEST_F(CUTMtledDocAssimp, EditSaveAndLoadAgain)
{
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	const TNodeId stone = named(doc, "Stone");
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(10.f / 255.f, 20.f / 255.f, 30.f / 255.f))));
	ASSERT_TRUE(doc->applyAlphaPreset(wood, AlphaPresetAdditive));
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bAlphaBlend), CParamValue::fromBool(true)));
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 0.f));
	track.Keys.push_back(CTrackKey(9600, 0.5f));
	ASSERT_TRUE(doc->setTrack(wood, 0, TexMatVOffset, track));
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->setShaderType(stone, ShaderSpecular));
	ASSERT_TRUE(doc->setParam(stone, CParamKey(textureParam(1), TexFieldFile), CParamValue::fromString("env.png")));
	ASSERT_TRUE(doc->setTexMapKind(stone, 1, TexMapBitmap));
	ASSERT_TRUE(doc->setParam(stone, CParamKey(enableSlotParam(1)), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->isDirty());
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_FALSE(doc->isDirty());
	EXPECT_EQ(BindingScript, doc->node(wood)->binding());
	ASSERT_TRUE(NLMISC::CFile::fileExists(m_Sidecar));
	const std::string text = fileText(m_Sidecar);
	EXPECT_EQ(std::string::npos, text.find('\r'));
	// A second save of the same state writes the same bytes
	ASSERT_TRUE(doc->backend()->save(*doc, error)) << error.toStdString();
	EXPECT_EQ(text, fileText(m_Sidecar));

	// Loaded again: the same model, every material from its script object
	{
		CSession other;
		CDocument *again = open(other);
		ASSERT_TRUE(again && again->isLoaded());
		QString difference;
		EXPECT_TRUE(again->contentEquals(*doc, &difference)) << difference.toStdString();
		EXPECT_EQ(BindingScript, again->node(named(again, "Stone"))->binding());
		EXPECT_TRUE(again->changesSinceLoad().empty());
		EXPECT_EQ(track, again->node(named(again, "Wood"))->params().Slots[0].Tracks[TexMatVOffset]);
		// Its shapes are what mesh_export builds with the sidecar
#ifdef MTLED_MESH_EXPORT_EXE
		const std::string out = m_Project.scratch().mkdir("mesh_export");
		QString output;
		ASSERT_EQ(0, runProgram(MTLED_MESH_EXPORT_EXE, QStringList() << "-d" << QString::fromStdString(out) << "--materials" << QString::fromStdString(m_Sidecar) << QString::fromStdString(m_Model), &output))
		    << output.toStdString();
		const char *names[] = { "Box", "Plane" };
		for (size_t i = 0; i < 2; ++i)
		{
			SCOPED_TRACE(names[i]);
			const SDocShape *shape = shapeNamed(again, names[i]);
			ASSERT_TRUE(shape && shape->Shape);
			const std::string file = out + names[i] + ".shape";
			ASSERT_TRUE(NLMISC::CFile::fileExists(file));
			EXPECT_TRUE(fileText(file) == shapeBytes(shape->Shape)) << "the exported shape differs from the document's";
			NLMISC::CSmartPtr<NL3D::IShape> exported = readShape(file);
			NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(exported.getPtr());
			ASSERT_TRUE(mesh);
			ASSERT_EQ(shape->Materials.size(), (size_t)mesh->getNbMaterial());
			for (uint m = 0; m < mesh->getNbMaterial(); ++m)
				EXPECT_EQ(exportedMaterial(doc, shape->Materials[m]), materialBytes(mesh->getMaterial(m))) << "material " << m;
		}
#endif
	}

	// The shape process's loader binds it, with the edited values
	TMaterialMap loaded;
	NLPIPELINE::CToolLogger logger;
	ASSERT_TRUE(loadMaterialSidecars(std::vector<std::string>(1, m_Sidecar), loaded, logger, m_Model));
	// the two edited materials; the default material assimp adds, which nobody edited, has no entry
	ASSERT_EQ(2u, loaded.size());
	TMaterialMap::const_iterator w = loaded.find("Wood");
	ASSERT_TRUE(w != loaded.end());
	EXPECT_EQ(exportedMaterial(doc, wood), materialBytes(*w->second));
	EXPECT_TRUE(w->second->getDoubleSided());
	EXPECT_EQ(NLMISC::CRGBA(10, 20, 30), NLMISC::CRGBA(w->second->getDiffuse().R, w->second->getDiffuse().G, w->second->getDiffuse().B));
	EXPECT_EQ(NL3D::CMaterial::one, w->second->getSrcBlend());
	EXPECT_TRUE(w->second->isUserTexMatEnabled(0));
	TMaterialMap::const_iterator s = loaded.find("Stone");
	ASSERT_TRUE(s != loaded.end());
	EXPECT_EQ(NL3D::CMaterial::Specular, s->second->getShader());
	EXPECT_EQ(exportedMaterial(doc, stone), materialBytes(*s->second));
}

TEST_F(CUTMtledDocAssimp, ATwoMaterialGltf)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	m_Model = m_Project.write("props/pair.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}",
	        "{\"name\":\"Red\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1.0,0.0,0.0,1.0]},\"doubleSided\":true},{\"name\":\"Blue\"}",
	        meshMaterials, "0,1"));
	m_Sidecar = sidecarPathOf(m_Model);
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	ASSERT_EQ(2u, usedMaterials(doc));
	const TNodeId red = named(doc, "Red");
	ASSERT_NE(NoNode, red);
	EXPECT_EQ(CColorF(1.f, 0.f, 0.f), doc->node(red)->params().cDiffuse);
	EXPECT_TRUE(doc->node(red)->params().bTwoSided);
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	// Unlighted rebuilds the shapes of the material (the mesh takes whether it is lit)
	ASSERT_TRUE(doc->rebuildPending());
	ASSERT_TRUE(doc->flushRebuild());
	const SDocShape *a = shapeNamed(doc, "A");
	ASSERT_TRUE(a && a->Shape);
	EXPECT_EQ(1u, a->Revision);
	EXPECT_EQ(0u, shapeNamed(doc, "B")->Revision);
	NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(a->Shape.getPtr());
	ASSERT_TRUE(mesh);
	EXPECT_FALSE(mesh->getMaterial(0).isLighted());
	EXPECT_EQ(exportedMaterial(doc, red), materialBytes(mesh->getMaterial(0)));
	// A colour is the material only
	ASSERT_TRUE(doc->setParam(red, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(0.f, 1.f, 0.f))));
	EXPECT_FALSE(doc->rebuildPending());
	ASSERT_EQ(SaveOk, doc->save());
	CSession other;
	CDocument *again = open(other);
	ASSERT_TRUE(again && again->isLoaded());
	QString difference;
	EXPECT_TRUE(again->contentEquals(*doc, &difference)) << difference.toStdString();
}

TEST_F(CUTMtledDocAssimp, UnnamedAndDuplicateNames)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	meshMaterials.push_back(2);
	meshMaterials.push_back(3);
	m_Model = m_Project.write("props/names.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1},{\"name\":\"C\",\"mesh\":2},{\"name\":\"D\",\"mesh\":3}",
	        "{},{\"name\":\"Dup\"},{\"name\":\"Dup\"},{\"name\":\"Plain\"}", meshMaterials, "0,1,2,3"));
	m_Sidecar = sidecarPathOf(m_Model);
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	ASSERT_EQ(4u, usedMaterials(doc));
	const CMaterialNode *unnamed = nullptr;
	for (size_t i = 0; i < doc->topLevel().size(); ++i)
		if (doc->node(doc->topLevel()[i])->binding() == BindingUnnamed)
			unnamed = doc->node(doc->topLevel()[i]);
	ASSERT_TRUE(unnamed);
	EXPECT_EQ(BindingUnnamed, unnamed->binding());
	EXPECT_TRUE(unnamed->name().isEmpty());
	QString reason;
	EXPECT_FALSE(doc->canEdit(unnamed->id(), &reason));
	EXPECT_TRUE(reason.contains("no name"));
	// the same name exactly: the second is a duplicate of the first
	std::vector<TNodeId> dups;
	for (const TNodeId id : doc->topLevel())
		if (doc->node(id)->name() == QString("Dup"))
			dups.push_back(id);
	ASSERT_EQ(2u, dups.size());
	const TNodeId first = doc->node(dups[0])->binding() == BindingDuplicate ? dups[1] : dups[0];
	const TNodeId second = first == dups[0] ? dups[1] : dups[0];
	EXPECT_EQ(BindingConverted, doc->node(first)->binding());
	EXPECT_EQ(BindingDuplicate, doc->node(second)->binding());
	EXPECT_FALSE(doc->canEdit(second, &reason));
	EXPECT_TRUE(reason.contains("Dup"));
	// The duplicate's slot gets the first material: it is a place of the first
	std::vector<SMaterialPlace> places = doc->places(first);
	ASSERT_EQ(2u, places.size());
	EXPECT_TRUE(doc->places(second).empty());
	// An edit of the first reaches both slots after a rebuild
	ASSERT_TRUE(doc->setParam(first, CParamKey(P_bUnlighted), CParamValue::fromBool(true)));
	ASSERT_TRUE(doc->flushRebuild());
	for (size_t i = 0; i < places.size(); ++i)
	{
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(doc->shapes()[places[i].Shape].Shape.getPtr());
		ASSERT_TRUE(mesh);
		EXPECT_FALSE(mesh->getMaterial(places[i].Material).isLighted());
	}
	// Saved: the edited material a name binds; Plain, which nobody edited, gets no entry
	ASSERT_EQ(SaveOk, doc->save());
	SSidecarContent content;
	readSidecarFile(m_Sidecar, content);
	EXPECT_TRUE(content.clean());
	ASSERT_EQ(1u, content.Entries.size());
	ASSERT_TRUE(content.find("Dup"));
	EXPECT_EQ("Dup", content.find("Dup")->Name);
	EXPECT_FALSE(content.find("Plain"));
	EXPECT_EQ(BindingScript, doc->node(first)->binding());
	EXPECT_EQ(BindingConverted, doc->node(named(doc, "Plain"))->binding());
}

/// Names bind exactly as written: two materials whose names differ only by letter case are two materials, each
/// with its own slots; a sidecar cannot hold both, so a save of both into it is refused with the reason.
TEST_F(CUTMtledDocAssimp, NamesThatDifferOnlyByLetterCase)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(1);
	m_Model = m_Project.write("props/case.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"B\",\"mesh\":1}", "{\"name\":\"Pair\"},{\"name\":\"pair\"}", meshMaterials, "0,1"));
	m_Sidecar = sidecarPathOf(m_Model);
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId upper = named(doc, "Pair"), lower = named(doc, "pair");
	ASSERT_NE(NoNode, upper);
	ASSERT_NE(NoNode, lower);
	ASSERT_NE(upper, lower);
	EXPECT_EQ(BindingConverted, doc->node(upper)->binding());
	EXPECT_EQ(BindingConverted, doc->node(lower)->binding());
	QString reason;
	EXPECT_TRUE(doc->canEdit(upper, &reason)) << reason.toStdString();
	EXPECT_TRUE(doc->canEdit(lower, &reason)) << reason.toStdString();
	EXPECT_EQ(1u, doc->places(upper).size());
	EXPECT_EQ(1u, doc->places(lower).size());
	EXPECT_TRUE(hasProblem(doc->messages(), "differ only by letter case"));
	// one of them into the sidecar: saved
	QString error;
	ASSERT_TRUE(doc->setParam(upper, CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	SSidecarContent content;
	readSidecarFile(m_Sidecar, content);
	EXPECT_TRUE(content.clean());
	EXPECT_TRUE(content.find("Pair"));
	EXPECT_FALSE(content.find("pair")) << "an entry binds exactly as written";
	// both: refused, the sidecar as it was
	const std::string before = fileText(m_Sidecar);
	ASSERT_TRUE(doc->setParam(lower, CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	EXPECT_EQ(SaveFailed, doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_TRUE(error.contains("differ only by letter case")) << error.toStdString();
	EXPECT_EQ(before, fileText(m_Sidecar));
}

/// A node with meshes the import cannot build (here a name that cannot name its shape file) gives no shape: the scene
/// node says why, and the load messages list it; the other node builds.
TEST_F(CUTMtledDocAssimp, ANodeThatGivesNoShapeSaysWhy)
{
	std::vector<int> meshMaterials;
	meshMaterials.push_back(0);
	meshMaterials.push_back(0);
	m_Model = m_Project.write("props/issues.gltf",
	    gltfText("{\"name\":\"A\",\"mesh\":0},{\"name\":\"CON\",\"mesh\":1}", "{\"name\":\"Wood\"}", meshMaterials, "0,1"));
	m_Sidecar = sidecarPathOf(m_Model);
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded()) << doc->lastMessage().toStdString();
	const SSceneNode *built = nullptr;
	const SSceneNode *refused = nullptr;
	for (const TSceneNodeId id : doc->sceneNodeIds())
	{
		const SSceneNode *s = doc->sceneNode(id);
		if (s->Name == QString("A"))
			built = s;
		else if (s->Name == QString("CON"))
			refused = s;
	}
	ASSERT_TRUE(built);
	ASSERT_TRUE(refused);
	EXPECT_TRUE(built->Problem.isEmpty()) << built->Problem.toStdString();
	EXPECT_FALSE(built->Shapes.empty());
	EXPECT_TRUE(refused->Shapes.empty());
	EXPECT_TRUE(refused->Problem.contains("gives no shape")) << refused->Problem.toStdString();
	EXPECT_TRUE(refused->Problem.contains("CON")) << refused->Problem.toStdString();
	EXPECT_EQ(refused->ExportText, QString("no shape"));
	EXPECT_TRUE(hasProblem(doc->messages(), "gives no shape"));
}

TEST_F(CUTMtledDocAssimp, SidecarWithBuiltKeysOnly)
{
	m_Project.write("props/model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Stone\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":4,\"nel_lighted\":false}},"
	    "{\"name\":\"Library\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":20,\"nel_lighted\":true}}]}");
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	const TNodeId stone = named(doc, "Stone");
	EXPECT_EQ(BindingImported, doc->node(stone)->binding());
	EXPECT_TRUE(doc->node(stone)->params().bUnlighted);
	EXPECT_EQ(BindingConverted, doc->node(named(doc, "Wood"))->binding());
	EXPECT_TRUE(hasProblem(doc->messages(), "Library"));
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	ASSERT_EQ(SaveOk, doc->save());
	// The edited entry has its script object now, the entry of no material is kept, Wood (converted,
	// not edited) has none
	SSidecarContent content;
	readSidecarFile(m_Sidecar, content);
	EXPECT_TRUE(content.clean());
	ASSERT_EQ(2u, content.Entries.size());
	EXPECT_TRUE(content.find("Stone")->HasScript);
	EXPECT_FALSE(content.find("Wood"));
	EXPECT_FALSE(content.find("Library")->HasScript);
	EXPECT_EQ(BindingScript, doc->node(stone)->binding());
	EXPECT_EQ(BindingConverted, doc->node(named(doc, "Wood"))->binding());
	CSession other;
	CDocument *again = open(other);
	ASSERT_TRUE(again && again->isLoaded());
	EXPECT_EQ(BindingScript, again->node(named(again, "Stone"))->binding());
	EXPECT_TRUE(again->node(named(again, "Stone"))->params().bUnlighted);
	EXPECT_TRUE(again->node(named(again, "Stone"))->params().bTwoSided);
}

namespace {

/// The entry of a material in the JSON of a sidecar, to change it
NLGLTF::CJsonValue *entryNamed(NLGLTF::CJsonValue &root, const char *name)
{
	const NLGLTF::CJsonValue *materials = root.get("materials");
	for (size_t i = 0; materials && i < materials->size(); ++i)
		if (materials->at(i)->getString("name", "") == name)
			return const_cast<NLGLTF::CJsonValue *>(materials->at(i));
	return nullptr;
}

/// The problems of a material that are about what a save replaces in its sidecar entry
QStringList replacedProblems(const CDocument *doc, TNodeId id)
{
	QStringList texts;
	for (const SProblem &p : doc->node(id)->problems())
		if (p.Text.contains("sidecar entry"))
			texts << p.Text;
	return texts;
}

} // namespace

// The save of a sidecar writes the entry of every material bound by a NeL Material record again from the record, edited
// or not: a value a hand gave such an entry that the record does not give is replaced by the next save, whatever is
// edited. The load says each such value (the member, the value in the file, the value a save writes), the storage note
// says them before the save, and the save is not refused. A number written with other digits that reads as the same
// float, and a member with the value glTF takes without it, are no difference.
TEST_F(CUTMtledDocAssimp, TheLoadSaysWhatASaveReplacesInAnEntryNobodyEdited)
{
	// a sidecar the editor wrote, with an entry for both materials
	{
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setParam(named(doc, "Wood"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_TRUE(doc->setParam(named(doc, "Stone"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	}
	const std::string asWritten = fileText(m_Sidecar);
	// as the editor wrote it: a load has nothing to say of it
	{
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(doc && doc->isLoaded());
		EXPECT_EQ(BindingScript, doc->node(named(doc, "Wood"))->binding());
		EXPECT_TRUE(replacedProblems(doc, named(doc, "Wood")).isEmpty()) << replacedProblems(doc, named(doc, "Wood")).join("\n").toStdString();
		EXPECT_TRUE(replacedProblems(doc, named(doc, "Stone")).isEmpty());
		EXPECT_TRUE(doc->metadataStorage().Note.isEmpty()) << doc->metadataStorage().Note.toStdString();
	}

	// by hand, in the entry of Wood: a metallic factor and an alpha cutoff the editor does not write, another shininess
	// in the built keys; and what is no other value: the base color with the digits a hand writes, an alpha mode that is
	// the one glTF takes without it, the diffuse color in capital letters. In the entry of Stone only such things.
	double shininess = 0.0;
	{
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(asWritten));
		NLGLTF::CJsonValue *wood = entryNamed(root, "Wood"), *stone = entryNamed(root, "Stone");
		ASSERT_TRUE(wood && stone);
		NLGLTF::CJsonValue *view = wood->getMutable("pbrMetallicRoughness");
		ASSERT_TRUE(view);
		view->setDouble("metallicFactor", 0.5);
		// (numbers a float holds, which are written as they are, stand in for the digits of a hand below)
		NLGLTF::CJsonValue *color = view->setArray("baseColorFactor");
		color->pushDouble(0.125);
		color->pushDouble(0.25);
		color->pushDouble(0.375);
		color->pushInt(1);
		wood->setString("alphaMode", "OPAQUE");
		wood->setDouble("alphaCutoff", 0.75);
		NLGLTF::CJsonValue *extras = wood->getMutable("extras");
		ASSERT_TRUE(extras && extras->get("nel_shininess") && extras->get("nel_diffuse"));
		shininess = extras->getDouble("nel_shininess", 0.0);
		extras->setDouble("nel_shininess", shininess + 2.5);
		extras->setString("nel_diffuse", NLMISC::toUpperAscii(extras->getString("nel_diffuse", "")));
		NLGLTF::CJsonValue *stoneView = stone->getMutable("pbrMetallicRoughness");
		ASSERT_TRUE(stoneView);
		stoneView->setInt("metallicFactor", 0);
		stoneView->setInt("roughnessFactor", 1);
		std::string text;
		root.writePretty(text, "  ");
		const char *typed[2][2] = { { "[0.125, 0.25, 0.375, 1]", "[0.8, 0.6, 0.4, 1]" }, { "\"alphaCutoff\": 0.75", "\"alphaCutoff\": 0.33" } };
		for (size_t i = 0; i < 2; ++i)
		{
			const std::string::size_type at = text.find(typed[i][0]);
			ASSERT_NE(std::string::npos, at) << typed[i][0] << " is not in " << text;
			text.replace(at, strlen(typed[i][0]), typed[i][1]);
		}
		m_Project.write("props/model.obj.nel.gltf", text + "\n");
	}
	const QString shininessInFile = fromUtf8(NLGLTF::formatJsonDouble(shininess + 2.5)), shininessWritten = fromUtf8(NLGLTF::formatJsonDouble(shininess));

	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	const TNodeId wood = named(doc, "Wood"), stone = named(doc, "Stone");
	// the load: the members of Wood, each once, with both values
	const QStringList said = replacedProblems(doc, wood);
	ASSERT_EQ(2, said.size()) << said.join("\n").toStdString();
	const QString view = said[0].contains("standard glTF members") ? said[0] : said[1];
	const QString built = said[0].contains("standard glTF members") ? said[1] : said[0];
	EXPECT_TRUE(view.contains("pbrMetallicRoughness.metallicFactor is 0.5 in the file and 0.0 when saved")) << view.toStdString();
	EXPECT_TRUE(view.contains("alphaCutoff is 0.33 in the file and is taken out when saved")) << view.toStdString();
	EXPECT_TRUE(view.contains("The next save of the sidecar replaces them, whether this material was edited or not")) << view.toStdString();
	EXPECT_FALSE(view.contains("baseColorFactor")) << "precision alone: " << view.toStdString();
	EXPECT_FALSE(view.contains("alphaMode")) << "the value glTF takes without the member: " << view.toStdString();
	EXPECT_TRUE(built.startsWith("The built material of the sidecar entry (its nel_* keys) differs from what its NeL Material record builds")) << built.toStdString();
	EXPECT_TRUE(built.contains(QString("extras.nel_shininess is %1 in the file and %2 when saved").arg(shininessInFile, shininessWritten))) << built.toStdString();
	EXPECT_TRUE(built.contains("the next save of the sidecar writes the keys from the record, whether this material was edited or not")) << built.toStdString();
	EXPECT_FALSE(built.contains("nel_diffuse")) << "the same color in other letters: " << built.toStdString();
	EXPECT_FALSE(hasProblem(doc->node(wood)->problems(), "saving an edit writes the built material from it")) << "the keys that differ are said once";
	EXPECT_TRUE(replacedProblems(doc, stone).isEmpty()) << replacedProblems(doc, stone).join("\n").toStdString();
	// the note of the save, before the save
	const QString note = doc->metadataStorage().Note;
	EXPECT_TRUE(note.contains("Saving writes the sidecar entry of every material with a NeL Material record again from the record, edited or not"))
	    << note.toStdString();
	EXPECT_TRUE(note.contains("'Wood' (")) << note.toStdString();
	EXPECT_TRUE(note.contains("pbrMetallicRoughness.metallicFactor 0.5 becomes 0.0")) << note.toStdString();
	EXPECT_TRUE(note.contains("alphaCutoff 0.33 is taken out")) << note.toStdString();
	EXPECT_TRUE(note.contains(QString("extras.nel_shininess %1 becomes %2").arg(shininessInFile, shininessWritten))) << note.toStdString();
	EXPECT_FALSE(note.contains("'Stone'")) << note.toStdString();
	// (the tooltip of Save points at it)
	EXPECT_EQ(QString("Saving replaces values the sidecar 'model.obj.nel.gltf' holds in the entry of a material nobody edited: the note under \"NeL data\" "
	                  "lists them."),
	    doc->metadataStorage().Targets);

	// an edit of Stone, saved: not refused, and the entry of Wood has what the record gives
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
	EXPECT_FALSE(doc->isEditedSinceLoad(wood));
	EXPECT_TRUE(doc->metadataStorage().Note.contains("'Wood' (")) << "until the save has done it";
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	{
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(fileText(m_Sidecar)));
		const NLGLTF::CJsonValue *saved = entryNamed(root, "Wood");
		ASSERT_TRUE(saved);
		EXPECT_EQ(0.0, saved->get("pbrMetallicRoughness")->getDouble("metallicFactor", -1.0));
		EXPECT_FALSE(saved->get("alphaCutoff"));
		EXPECT_FALSE(saved->get("alphaMode"));
		EXPECT_EQ(shininess, saved->get("extras")->getDouble("nel_shininess", -1.0));
	}
	EXPECT_TRUE(doc->metadataStorage().Note.isEmpty()) << doc->metadataStorage().Note.toStdString();
	EXPECT_TRUE(doc->metadataStorage().Targets.isEmpty()) << doc->metadataStorage().Targets.toStdString();
	// loaded again: nothing to say
	CSession other;
	CDocument *again = open(other);
	ASSERT_TRUE(again && again->isLoaded());
	EXPECT_TRUE(replacedProblems(again, named(again, "Wood")).isEmpty());
	EXPECT_TRUE(again->metadataStorage().Note.isEmpty());
}

// An entry with a NeL Material record and no built keys: the export passes it by and converts the model's material,
// until a save of the sidecar, of any edit, writes the keys. The load and the storage note say so.
TEST_F(CUTMtledDocAssimp, AnEntryWithARecordAndNoBuiltKeysSaysThatASaveWritesThem)
{
	{
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(doc && doc->isLoaded());
		ASSERT_TRUE(doc->setParam(named(doc, "Wood"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_TRUE(doc->setParam(named(doc, "Stone"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_EQ(SaveOk, doc->save());
	}
	{
		NLGLTF::CJsonValue root;
		ASSERT_TRUE(root.parse(fileText(m_Sidecar)));
		NLGLTF::CJsonValue *wood = entryNamed(root, "Wood");
		ASSERT_TRUE(wood);
		std::string script;
		wood->get("extras")->get(NLMTL::ScriptJsonKey)->write(script);
		wood->setObject("extras")->set(NLMTL::ScriptJsonKey)->parse(script);
		std::string text;
		root.writePretty(text, "  ");
		m_Project.write("props/model.obj.nel.gltf", text + "\n");
	}
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood"), stone = named(doc, "Stone");
	EXPECT_EQ(BindingScript, doc->node(wood)->binding());
	const QStringList said = replacedProblems(doc, wood);
	ASSERT_EQ(1, said.size()) << said.join("\n").toStdString();
	EXPECT_TRUE(said[0].contains("has a NeL Material record and no built keys")) << said[0].toStdString();
	EXPECT_TRUE(said[0].contains("the export passes the entry by and converts the model's material itself")) << said[0].toStdString();
	EXPECT_TRUE(doc->metadataStorage().Note.contains("'Wood' (its built keys are added, which the export then builds the material from)"))
	    << doc->metadataStorage().Note.toStdString();
	// the export as the file is: no material from the entry of Wood
	{
		TMaterialMap loaded;
		NLPIPELINE::CToolLogger logger;
		ASSERT_TRUE(loadMaterialSidecars(std::vector<std::string>(1, m_Sidecar), loaded, logger, m_Model));
		EXPECT_TRUE(loaded.find("Wood") == loaded.end());
		EXPECT_TRUE(loaded.find("Stone") != loaded.end());
	}
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	EXPECT_TRUE(doc->metadataStorage().Note.isEmpty()) << doc->metadataStorage().Note.toStdString();
	{
		TMaterialMap loaded;
		NLPIPELINE::CToolLogger logger;
		ASSERT_TRUE(loadMaterialSidecars(std::vector<std::string>(1, m_Sidecar), loaded, logger, m_Model));
		EXPECT_TRUE(loaded.find("Wood") != loaded.end()) << "the save wrote the built keys of the entry nobody edited";
	}
}

TEST_F(CUTMtledDocAssimp, DamagedSidecarsOpenReadOnly)
{
	struct SCase
	{
		const char *Text;
		const char *Expected;
	};
	const SCase cases[] = {
		{ "{ not json", "not valid JSON" },
		{ "{\"materials\":[{\"name\":\"Wood\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":12345,\"nel_lighted\":true}}]}", "do not decode" },
		{ "{\"materials\":[{\"name\":\"Wood\",\"extras\":{\"nel_material_script\":{\"version\":15,\"pOpacity\":\"half\"}}}]}", "pOpacity" },
		{ "{\"materials\":[{\"name\":\"Wood\"},{\"name\":\"WOOD\"}]}", "only by letter case" },
		// a key twice in an object: the shared reader refuses the text
		{ "{\"materials\":[{\"name\":\"Wood\",\"name\":\"Oak\"}]}", "not valid JSON" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
	{
		SCOPED_TRACE(cases[i].Text);
		m_Project.write("props/model.obj.nel.gltf", cases[i].Text);
		const std::string before = fileText(m_Sidecar);
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(doc && doc->isLoaded());
		EXPECT_TRUE(doc->readOnly());
		EXPECT_TRUE(hasProblem(doc->messages(), cases[i].Expected)) << doc->lastMessage().toStdString();
		QString error;
		EXPECT_FALSE(doc->setParam(named(doc, "Wood"), CParamKey(P_bTwoSided), CParamValue::fromBool(true), 0, &error));
		EXPECT_EQ(SaveUnavailable, doc->save(SaveOverwrite, &error));
		EXPECT_EQ(before, fileText(m_Sidecar));
	}
	// a model read-only for its damaged sidecar is not offered a reload when its file becomes writable: the reload
	// would leave it read-only
	{
		m_Project.write("props/model.obj.nel.gltf", "{ not json");
		const QString model = QString::fromStdString(m_Model);
		const QFile::Permissions writable = QFile::permissions(model);
		ASSERT_TRUE(QFile::setPermissions(model, QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther));
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(QFile::setPermissions(model, writable | QFile::WriteOwner | QFile::WriteUser));
		ASSERT_TRUE(doc && doc->isLoaded());
		EXPECT_TRUE(doc->readOnly());
		EXPECT_FALSE(doc->writableAgain());
	}
	// Missing keys in a script object take the defaults, and the model stays editable
	m_Project.write("props/model.obj.nel.gltf",
	    "{\"materials\":[{\"name\":\"Wood\",\"extras\":{\"nel_material_script\":{\"version\":15,\"bTwoSided\":true}}}]}");
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	EXPECT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	const TNodeId wood = named(doc, "Wood");
	EXPECT_EQ(BindingScript, doc->node(wood)->binding());
	EXPECT_TRUE(doc->node(wood)->params().bTwoSided);
	EXPECT_TRUE(hasProblem(doc->node(wood)->problems(), "the default is used"));
}

TEST_F(CUTMtledDocAssimp, FilesChangedOnDisk)
{
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	// The sidecar appears meanwhile: not written over unless asked
	m_Project.write("props/model.obj.nel.gltf", "{\"materials\":[{\"name\":\"Other\"}]}");
	QString what;
	EXPECT_TRUE(doc->changedOnDisk(&what));
	EXPECT_TRUE(what.contains("appeared"));
	QString error;
	EXPECT_EQ(SaveConflict, doc->save(SaveIfUnchangedOnDisk, &error));
	EXPECT_EQ("{\"materials\":[{\"name\":\"Other\"}]}", fileText(m_Sidecar));
	ASSERT_EQ(SaveOk, doc->save(SaveOverwrite, &error)) << error.toStdString();
	EXPECT_FALSE(doc->changedOnDisk());
	// Changed again after the save
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
	const std::string saved = fileText(m_Sidecar);
	m_Project.write("props/model.obj.nel.gltf", saved + " ");
	EXPECT_EQ(SaveConflict, doc->save(SaveIfUnchangedOnDisk, &error));
	// Revert: the file as it is on disk, the stack cleared
	ASSERT_TRUE(doc->revert(&error)) << error.toStdString();
	EXPECT_EQ(0, doc->undoStack()->count());
	EXPECT_TRUE(doc->node(named(doc, "Wood"))->params().bTwoSided);
	EXPECT_FALSE(doc->changedOnDisk());
}

TEST_F(CUTMtledDocAssimp, ASaveKeepsWhatTheEditorDoesNotOwn)
{
	// a sidecar that also holds node properties, scene properties and an extension
	const std::string original = "{\"asset\":{\"version\":\"2.0\",\"extras\":{\"scene_fog\":0.25}},"
	                             "\"extensionsUsed\":[\"EXT_example\"],"
	                             "\"nodes\":[{\"name\":\"Box\",\"extras\":{\"nel_collision\":true}}],"
	                             "\"materials\":[{\"name\":\"Wood\",\"extensions\":{\"EXT_example\":{\"k\":1}},"
	                             "\"extras\":{\"author_note\":\"keep me\"}}]}";
	m_Project.write("props/model.obj.nel.gltf", original);
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	ASSERT_NE(NoNode, wood);
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_cDiffuse), CParamValue::fromColor(CColorF(10.f / 255.f, 20.f / 255.f, 30.f / 255.f))));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	const std::string saved = fileText(m_Sidecar);
	NLGLTF::CJsonValue before, after;
	ASSERT_TRUE(before.parse(original));
	ASSERT_TRUE(after.parse(saved));
	std::string a, b;
	before.get("nodes")->write(a);
	after.get("nodes")->write(b);
	EXPECT_EQ(a, b);
	before.get("extensionsUsed")->write(a);
	after.get("extensionsUsed")->write(b);
	EXPECT_EQ(a, b);
	before.get("asset")->get("extras")->write(a);
	after.get("asset")->get("extras")->write(b);
	EXPECT_EQ(a, b);
	const NLGLTF::CJsonValue *entry = nullptr;
	for (size_t i = 0; i < after.get("materials")->size(); ++i)
		if (after.get("materials")->at(i)->getString("name", "") == "Wood")
			entry = after.get("materials")->at(i);
	ASSERT_TRUE(entry);
	before.get("materials")->at(0)->get("extensions")->write(a);
	ASSERT_TRUE(entry->get("extensions"));
	entry->get("extensions")->write(b);
	EXPECT_EQ(a, b);
	EXPECT_EQ("keep me", entry->get("extras")->getString("author_note", ""));
	EXPECT_EQ("0a141eff", entry->get("extras")->getString("nel_diffuse", ""));

	// saved again: the same bytes
	ASSERT_TRUE(doc->backend()->save(*doc, error)) << error.toStdString();
	EXPECT_EQ(saved, fileText(m_Sidecar));
	// loaded again, a null edit saved: the same bytes
	{
		CSession other;
		CDocument *again = open(other);
		ASSERT_TRUE(again && again->isLoaded());
		const TNodeId w = named(again, "Wood");
		ASSERT_TRUE(again->setParam(w, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_TRUE(again->setParam(w, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
		ASSERT_TRUE(again->isDirty());
		ASSERT_EQ(SaveOk, again->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
		EXPECT_EQ(saved, fileText(m_Sidecar));
	}
}

namespace {

/// The serial bytes of the shape materials an import of the model builds for a scene material name
std::vector<std::string> exportedMaterials(const std::string &model, const std::string &name, bool sidecar)
{
	std::vector<std::string> res;
	CMeshUtilsSettings settings;
	settings.SourceFilePath = model;
	settings.ModelSidecar = sidecar;
	CMeshUtilsScene scene;
	if (!importScene(scene, settings) || !buildScene(scene))
		return res;
	NLPIPELINE::CProjectConfig::release();
	for (size_t s = 0; s < scene.shapes().size(); ++s)
	{
		const CMeshUtilsShape &shape = scene.shapes()[s];
		NL3D::CMeshBase *mesh = dynamic_cast<NL3D::CMeshBase *>(shape.Shape.getPtr());
		for (size_t i = 0; mesh && i < shape.Slots.size(); ++i)
		{
			if (shape.Slots[i].MaterialName != name)
				continue;
			NL3D::CMaterial copy = mesh->getMaterial((uint)i);
			NLMISC::CMemStream stream(false);
			copy.serial(stream);
			res.push_back(std::string((const char *)stream.buffer(), stream.length()));
		}
	}
	return res;
}

} // namespace

TEST_F(CUTMtledDocAssimp, OnlyWhatIsEditedSinceTheLoadGetsAnEntry)
{
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	const TNodeId stone = named(doc, "Stone");
	const std::vector<std::string> woodBefore = exportedMaterials(m_Model, "Wood", true);
	ASSERT_FALSE(woodBefore.empty());
	// an edit undone back to what was loaded is no edit
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	doc->undoStack()->undo();
	EXPECT_FALSE(doc->isEditedSinceLoad(wood));
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	SSidecarContent content;
	readSidecarFile(m_Sidecar, content);
	ASSERT_EQ(1u, content.Entries.size());
	ASSERT_TRUE(content.find("Stone"));
	EXPECT_TRUE(content.find("Stone")->HasScript);
	EXPECT_FALSE(content.find("Wood"));
	// the shape process builds the untouched material as it did without the sidecar
	EXPECT_EQ(woodBefore, exportedMaterials(m_Model, "Wood", true));

	// after the save the entry is the material's: an edit undone back to it keeps the entry
	ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(false)));
	doc->undoStack()->undo();
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	readSidecarFile(m_Sidecar, content);
	EXPECT_EQ(2u, content.Entries.size());
	ASSERT_TRUE(content.find("Stone") && content.find("Wood"));
	EXPECT_TRUE(content.find("Stone")->HasScript);
	EXPECT_TRUE(content.find("Wood")->HasScript);
	EXPECT_NE(woodBefore, exportedMaterials(m_Model, "Wood", true)) << "the edited material is the sidecar's now";
}

TEST_F(CUTMtledDocAssimp, AnEntryThatDoesNotBuildIsKeptAndTheOthersAreSaved)
{
	// an alpha argument that takes RGB: the script object reads, the material does not build
	const std::string broken = "{\"name\":\"Stone\",\"extras\":{\"nel_material_script\":{\"version\":15,\"iAlphaArg0Operand_1\":1}}}";
	m_Project.write("props/model.obj.nel.gltf", "{\"asset\":{\"version\":\"2.0\"},\"materials\":[" + broken + "]}");
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	ASSERT_FALSE(doc->readOnly()) << doc->readOnlyReason().toStdString();
	// Stone, keyed by its script object, is written from it on a save: it cannot be
	ASSERT_TRUE(doc->setParam(named(doc, "Wood"), CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
	// the notes of the save come through the backend's one list, once, before saved()
	QList<QStringList> told;
	int savedAfterNotes = -1;
	QObject::connect(doc, &CDocument::saveNotesChanged, [&told](const QStringList &notes) { told.append(notes); });
	QObject::connect(doc, &CDocument::saved, [&told, &savedAfterNotes]() { savedAfterNotes = told.size(); });
	QString error;
	ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	SSidecarContent content;
	readSidecarFile(m_Sidecar, content);
	ASSERT_TRUE(content.find("Wood"));
	EXPECT_TRUE(content.find("Wood")->HasScript);
	ASSERT_TRUE(content.find("Stone"));
	NLGLTF::CJsonValue expected;
	ASSERT_TRUE(expected.parse(broken));
	std::string expectedText;
	expected.write(expectedText);
	EXPECT_EQ(expectedText, content.find("Stone")->Json) << "the entry is as it was";
	EXPECT_TRUE(doc->saveNotes() == doc->backend()->saveNotes().all());
	EXPECT_TRUE(doc->saveWarnings().join(" ").contains("'Stone' was not written")) << doc->saveWarnings().join("\n").toStdString();
	bool stone = false;
	for (int i = 0; i < doc->saveNotes().size(); ++i)
		stone = stone || doc->saveNotes()[i].contains("'Stone' was not written");
	EXPECT_TRUE(stone) << doc->saveNotes().join("\n").toStdString();
	ASSERT_EQ(1, told.size());
	EXPECT_TRUE(told[0] == doc->saveNotes());
	EXPECT_EQ(1, savedAfterNotes);
	// a revert ends them
	ASSERT_TRUE(doc->revert(&error)) << error.toStdString();
	EXPECT_TRUE(doc->saveNotes().isEmpty());
	ASSERT_EQ(2, told.size());
	EXPECT_TRUE(told[1].isEmpty());
}

namespace {

/// What the mesh build of a model file does not take from the parameters is refused, with what to do
/// instead; the rest of the material takes edits
void expectTheMeshIsTheFiles(CDocument *doc, TNodeId id)
{
	const CParamKey baked[] = { CParamKey(textureParam(0), TexFieldMapChannel), CParamKey(textureParam(1), TexFieldMapChannel),
		CParamKey(textureParam(0), TexFieldCropApply), CParamKey(textureParam(0), TexFieldCropU), CParamKey(textureParam(0), TexFieldCropH),
		CParamKey(P_bColorVertex), CParamKey(P_bAlphaVertex), CParamKey(P_iAlphaVertexChannel), CParamKey(P_iLightMapChannel) };
	for (size_t i = 0; i < sizeof(baked) / sizeof(baked[0]); ++i)
	{
		QString reason;
		EXPECT_FALSE(doc->canEditParam(id, baked[i], &reason)) << i;
		EXPECT_TRUE(reason.contains("This is part of the mesh") && reason.contains("change it in the modelling tool and export again")) << reason.toStdString();
	}
	// the export takes the UVs of a model of another tool as they are: neither the crop nor the placement is baked into them
	{
		QString reason;
		EXPECT_FALSE(doc->canEditParam(id, CParamKey(textureParam(0), TexFieldCropU), &reason));
		EXPECT_TRUE(reason.contains("is applied to no UVs: the mesh has the UVs of the model file")) << reason.toStdString();
		EXPECT_FALSE(reason.contains("baked")) << reason.toStdString();
	}
	const int steps = doc->undoStack()->count();
	QString error;
	EXPECT_FALSE(doc->setParam(id, CParamKey(textureParam(0), TexFieldMapChannel), CParamValue::fromInt(2), 0, &error));
	EXPECT_TRUE(error.contains("map channel")) << error.toStdString();
	EXPECT_FALSE(doc->setParam(id, CParamKey(P_bColorVertex), CParamValue::fromBool(!doc->node(id)->params().bColorVertex), 0, &error));
	EXPECT_EQ(steps, doc->undoStack()->count());
	// what builds the material is edited
	EXPECT_TRUE(doc->canEditParam(id, CParamKey(P_bTwoSided)));
	EXPECT_TRUE(doc->canEditParam(id, CParamKey(P_cDiffuse)));
	EXPECT_TRUE(doc->canEditParam(id, CParamKey(textureParam(0), TexFieldWrapU)));
	EXPECT_TRUE(doc->canEditParam(id, CParamKey(P_bExportTextureMatrix)));
	// the placement is applied to no UVs without the texture matrix, a texture matrix with it
	ASSERT_FALSE(doc->node(id)->params().bExportTextureMatrix);
	if (doc->node(id)->params().Slots[0].Kind == TexMapNone)
		ASSERT_TRUE(doc->setTexMapKind(id, 0, TexMapBitmap, &error)) << error.toStdString();
	EXPECT_FALSE(doc->canEditParam(id, CParamKey(textureParam(0), TexFieldUOffset), &error));
	EXPECT_TRUE(error.contains("Export texture matrix")) << error.toStdString();
	EXPECT_TRUE(error.contains("are applied to no UVs: the mesh has the UVs of the model file")) << error.toStdString();
	EXPECT_FALSE(error.contains("baked")) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(true), 0, &error)) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUOffset), CParamValue::fromFloat(0.25f), 0, &error)) << error.toStdString();
	EXPECT_FALSE(doc->setParam(id, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(false), 0, &error));
	EXPECT_TRUE(error.contains("back to their defaults")) << error.toStdString();
	ASSERT_TRUE(doc->setParam(id, CParamKey(textureParam(0), TexFieldUOffset), CParamValue::fromFloat(0.f), 0, &error)) << error.toStdString();
	EXPECT_TRUE(doc->setParam(id, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(false), 0, &error)) << error.toStdString();
	// the tracks of a generic model are its sidecar's
	EXPECT_TRUE(doc->canEditTrack(id, 0, TexMatUOffset));
	// as it was
	doc->undoStack()->setIndex(steps);
}

} // namespace

TEST_F(CUTMtledDocAssimp, ThePartsOfTheMeshAreNotEditable)
{
	// converted (no NeL data) and imported (built keys only): the mesh of the shapes comes from the model
	// file whatever the binding
	m_Project.write("props/model.obj.nel.gltf",
	    "{\"asset\":{\"version\":\"2.0\"},\"materials\":[{\"name\":\"Stone\",\"extras\":{\"nel_mtl\":1,\"nel_flags\":4,\"nel_lighted\":false}}]}");
	{
		CSession session;
		CDocument *doc = open(session);
		ASSERT_TRUE(doc && doc->isLoaded());
		const TNodeId wood = named(doc, "Wood");
		const TNodeId stone = named(doc, "Stone");
		ASSERT_EQ(BindingConverted, doc->node(wood)->binding());
		ASSERT_EQ(BindingImported, doc->node(stone)->binding());
		{
			SCOPED_TRACE("converted");
			expectTheMeshIsTheFiles(doc, wood);
		}
		{
			SCOPED_TRACE("imported");
			expectTheMeshIsTheFiles(doc, stone);
		}
		// saved, the two have their authoring record
		ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		ASSERT_TRUE(doc->setParam(stone, CParamKey(P_bTwoSided), CParamValue::fromBool(true)));
		QString error;
		ASSERT_EQ(SaveOk, doc->save(SaveIfUnchangedOnDisk, &error)) << error.toStdString();
	}
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	ASSERT_EQ(BindingScript, doc->node(wood)->binding());
	SCOPED_TRACE("script");
	expectTheMeshIsTheFiles(doc, wood);
}

TEST_F(CUTMtledDocAssimp, ATrackOfAGenericModelIsKeptButNotPlayed)
{
	// The shape process builds the materials of a model assimp reads without animated materials (only
	// the glTF files of the .max converter carry them): a texture matrix track is stored in the sidecar,
	// and the shapes, as mesh_export builds them, have no default animation to play it.
	CSession session;
	CDocument *doc = open(session);
	ASSERT_TRUE(doc && doc->isLoaded());
	const TNodeId wood = named(doc, "Wood");
	CParamTrack track;
	track.Keys.push_back(CTrackKey(0, 0.f));
	track.Keys.push_back(CTrackKey(9600, -1.f));
	ASSERT_TRUE(doc->setTrack(wood, 0, TexMatVOffset, track));
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(true)));
	doc->flushRebuild();
	for (size_t s = 0; s < doc->shapes().size(); ++s)
	{
		EXPECT_FALSE(doc->shapes()[s].HasAnimation) << doc->shapes()[s].Name.toStdString();
		EXPECT_EQ(nullptr, doc->buildDefaultAnimation((int)s));
	}
	EXPECT_EQ(track, doc->node(wood)->params().Slots[0].Tracks[TexMatVOffset]);
	// the rows of the placement say so for a model file: the value at frame 0 in the texture matrix, and no animation of a material
	// in the export; without the texture matrix the value is applied nowhere (the UVs are the model's). Never the reading of a .max
	// file (the switches of the nodes, the value in the texture coordinates)
	const std::string matrix = doc->placementNote(wood, 0);
	EXPECT_NE(std::string::npos, matrix.find("Animated in the file: V offset")) << matrix;
	EXPECT_NE(std::string::npos, matrix.find("The texture matrix of the material takes the value at frame 0. The export of a model file writes no animation of "
	                                         "its materials"))
	    << matrix;
	EXPECT_EQ(std::string::npos, matrix.find("on a node with Export animated materials")) << "the reading of a .max file: " << matrix;
	ASSERT_TRUE(doc->setParam(wood, CParamKey(P_bExportTextureMatrix), CParamValue::fromBool(false)));
	const std::string none = doc->placementNote(wood, 0);
	EXPECT_NE(std::string::npos, none.find("applies the offset, tiling and angles of a map to no texture coordinates")) << none;
	EXPECT_NE(std::string::npos, none.find("the value at frame 0 is applied nowhere")) << none;
	EXPECT_EQ(std::string::npos, none.find("the export puts the value at frame 0 into the texture coordinates")) << "the reading of a .max file: " << none;
}

TEST_F(CUTMtledDocAssimp, TheSessionOpensModelFilesOnly)
{
	CSession session;
	ASSERT_TRUE(m_Project.initSession(session));
	QString error;
	EXPECT_FALSE(session.open(QString::fromStdString(m_Project.write("props/notes.txt", "x")), OpenBlocking, &error));
	EXPECT_FALSE(error.isEmpty());
	EXPECT_FALSE(session.open(QString::fromStdString(m_Project.write("props/x.obj.nel.gltf", "{}")), OpenBlocking, &error));
	EXPECT_TRUE(CSession::isModelFile("a/b.max"));
	EXPECT_TRUE(CSession::isModelFile("a/b.OBJ"));
	EXPECT_FALSE(CSession::isModelFile("a/b.obj.nel.gltf"));
	// The same file twice is one document
	CDocument *a = session.open(QString::fromStdString(m_Model), OpenBlocking);
	CDocument *b = session.open(QString::fromStdString(m_Model), OpenBlocking);
	EXPECT_EQ(a, b);
	EXPECT_EQ(1u, session.documents().size());
	session.close(a);
	EXPECT_TRUE(session.documents().empty());
	// A missing model fails to load
	CDocument *missing = session.open(QString::fromStdString(m_Project.graphics() + "/props/missing.obj"), OpenBlocking);
	ASSERT_TRUE(missing);
	EXPECT_EQ(LoadFailed, missing->loadState());
	EXPECT_TRUE(missing->lastMessage().contains("does not exist"));
}

TEST_F(CUTMtledDocAssimp, AConfigurationWithoutIdentifierStillOpensModels)
{
	// nel.cfg with its texture folders and no Identifier: the folders are used, what is missing is said
	// once by the session and with the model, and the model opens
	m_Project.write("nel.cfg", "DatabaseTextureSearchPaths = { \"textures\" };\n");
	m_Project.write("textures/ut_noid.png", "x");
	CSession session;
	ASSERT_TRUE(m_Project.initSession(session));
	ASSERT_EQ(1, session.textureFolders().size());
	EXPECT_TRUE(session.textureFolders()[0].endsWith("graphics/textures/")) << session.textureFolders()[0].toStdString();
	ASSERT_FALSE(session.textureFolderErrors().isEmpty());
	EXPECT_TRUE(session.textureFolderErrors()[0].contains("nel.cfg' has no Identifier")) << session.textureFolderErrors()[0].toStdString();
	CDocument *doc = session.open(QString::fromStdString(m_Model), OpenBlocking);
	ASSERT_TRUE(doc);
	ASSERT_TRUE(doc->isLoaded()) << doc->lastMessage().toStdString();
	EXPECT_FALSE(doc->readOnly());
	EXPECT_TRUE(hasProblem(doc->messages(), "nel.cfg' has no Identifier"));
	EXPECT_NE(NoNode, named(doc, "Wood"));

	// a configuration its reader refuses: the model opens without it, and says so
	m_Project.write("nel.cfg", "Identifier = \"NL_MTLED_BROKEN\"\nDatabaseTextureSearchPaths = { \"textures\" ;\n");
	CSession broken;
	ASSERT_TRUE(m_Project.initSession(broken));
	EXPECT_TRUE(broken.textureFolders().isEmpty());
	ASSERT_FALSE(broken.textureFolderErrors().isEmpty());
	EXPECT_TRUE(broken.textureFolderErrors()[0].contains("cannot be read")) << broken.textureFolderErrors()[0].toStdString();
	CDocument *again = broken.open(QString::fromStdString(m_Model), OpenBlocking);
	ASSERT_TRUE(again);
	ASSERT_TRUE(again->isLoaded()) << again->lastMessage().toStdString();
	EXPECT_TRUE(hasProblem(again->messages(), "graphics/nel.cfg cannot be read"));
}

TEST(CUTMtledDocSession, AGraphicsFolderWithoutConfigurationReadsNoOtherOne)
{
	// --graphics names a folder without nel.cfg inside another project's graphics folder: the other
	// project's configuration is not read
	CScratchDir scratch("mtled_doc_session_graphics");
	scratch.mkdir("other/.nel");
	scratch.write("other/graphics/nel.cfg", "Identifier = \"NL_MTLED_OTHER\";\nDatabaseTextureSearchPaths = { \"textures\" };\n");
	scratch.write("other/graphics/textures/other.png", "x");
	const std::string inner = scratch.mkdir("other/graphics/checkout");
	CSession session;
	session.setProbing(false);
	QString error;
	ASSERT_TRUE(session.useProject(QString(), QString::fromStdString(inner), &error)) << error.toStdString();
	EXPECT_TRUE(session.textureFolders().isEmpty()) << session.textureFolders().join(", ").toStdString();
	ASSERT_EQ(1, session.textureFolderErrors().size());
	EXPECT_TRUE(session.textureFolderErrors()[0].contains("checkout/nel.cfg' does not exist")) << session.textureFolderErrors()[0].toStdString();
	// the project's own graphics folder reads its own
	CSession own;
	own.setProbing(false);
	ASSERT_TRUE(own.useProject(QString::fromStdString(scratch.dir() + "other"), QString(), &error)) << error.toStdString();
	EXPECT_EQ(1, own.textureFolders().size());
	EXPECT_TRUE(own.textureFolderErrors().isEmpty()) << own.textureFolderErrors().join(", ").toStdString();
}

TEST(CUTMtledDocSession, TheGraphicsFolderOfARootAtTheTopOfADrive)
{
	// A drive mapped to the project root (R: at NeL level; a letter no drive of this machine has here):
	// its graphics folder is 'Q:/graphics', which init compares with the folder it is given to take
	// the root's rules (not the ones of a bare graphics folder). Nothing here looks at the disk.
#ifdef Q_OS_WIN
	EXPECT_EQ(QString("Q:/graphics"), CSession::graphicsOfRoot("Q:/"));
	EXPECT_EQ(QString("X:/projects/ryzom/graphics"), CSession::graphicsOfRoot("X:/projects/ryzom/"));
	EXPECT_EQ(QString("X:/projects/ryzom/graphics"), CSession::graphicsOfRoot("X:/projects/ryzom"));
#else
	// on a system without drives the top of the file system is the root of the project (with drives, '/' is the top
	// of the drive of the current folder, and the answer has the letter of that drive)
	EXPECT_EQ(QString("/graphics"), CSession::graphicsOfRoot("/"));
#endif
	EXPECT_TRUE(CSession::graphicsOfRoot(QString()).isEmpty());
}

#endif
